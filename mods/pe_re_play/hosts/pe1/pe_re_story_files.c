/* Story packs on disk (pe_re_story_files.h). */
#include <SDL3/SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pe_mod_api.h"
#include "../../pe_re_game_pack.h"
#include "../../pe_re_story.h"
#include "../../pe_re_story_list.h"
#include "pe_re_story_files.h"

enum { STORY_FILE_MAX = 1 << 20,                   /* a pack file is text: this much is a mistake */
       PACKS_MAX = 256 };
#define TURNED_OFF "turned_off.txt"
#define CHECKED "check.txt"
#define NAMES "names_"

typedef struct {
    char folder[128], name[64], author[48];
    int off, problems;
    char first[320];                               /* the first of them */
} Pack;
static Pack s_pack[PACKS_MAX];
static int s_packs, s_problems, s_chosen;
static int (*s_drawable)(const PeImpModel *);
static char s_root[1100], s_store[1100];

typedef struct { char *text; size_t size, cap; } Text;
static Text s_found;                               /* every problem, a line each, for check.txt */
static void append(void *user, const char *text) {
    Text *t = user;
    const size_t n = strlen(text);
    if (t->size + n + 1 > t->cap) {
        const size_t cap = (t->size + n + 1) * 2;
        char *more = realloc(t->text, cap);
        if (!more) return;
        t->text = more, t->cap = cap;
    }
    memcpy(t->text + t->size, text, n + 1);
    t->size += n;
}

/* The pack a problem's file ("<folder>/<file>") is in */
static Pack *pack_of(const char *file) {
    const char *slash = strchr(file, '/');
    for (int i = 0; slash && i < s_packs; i++)
        if (strlen(s_pack[i].folder) == (size_t)(slash - file) && !strncmp(s_pack[i].folder, file, (size_t)(slash - file))) return &s_pack[i];
    return NULL;
}

static void problem(void *user, const char *file, int line, const char *what) {
    char text[800], at[32] = "";
    Pack *p = pack_of(file);
    (void)user;
    if (line) snprintf(at, sizeof at, " line %d", line);
    snprintf(text, sizeof text, "%s%s: %s\n", file, at, what);
    append(&s_found, text);
    pe_mod_log("pe_re_play", "story pack %s%s: %s", file, at, what);
    if (p && !p->problems++) snprintf(p->first, sizeof p->first, "%s%s: %s", strchr(file, '/') + 1, at, what);
    s_problems++;
}

static int by_name(const void *a, const void *b) { return strcmp(*(const char *const *)a, *(const char *const *)b); }

static char **list(const char *folder, const char *pattern, int *count) {
    char **names = SDL_GlobDirectory(folder, pattern, SDL_GLOB_CASEINSENSITIVE, count);
    if (names) qsort(names, (size_t)*count, sizeof *names, by_name);
    else *count = 0;
    return names;
}

/* Whether `folder` is a line of turned_off.txt's text */
static int listed(const char *text, const char *folder) {
    const size_t n = strlen(folder);
    while (text && *text) {
        size_t len = strcspn(text, "\r\n");
        if (len == n && !strncmp(text, folder, n)) return 1;
        text += len, text += strspn(text, "\r\n");
    }
    return 0;
}

static void read_pack(Pack *pack) {
    char folder[1400], path[1700], shown[300];
    SDL_PathInfo info;
    int files = 0, texts = 0;
    snprintf(folder, sizeof folder, "%s/%s", s_root, pack->folder);
    char **file = list(folder, "*.txt", &files);
    for (int f = 0; f < files; f++) {
        size_t size = 0;
        snprintf(shown, sizeof shown, "%s/%s", pack->folder, file[f]);
        snprintf(path, sizeof path, "%s/%s", folder, file[f]);
        if (!SDL_GetPathInfo(path, &info) || info.type != SDL_PATHTYPE_FILE) continue;
        texts++;
        if (info.size > STORY_FILE_MAX) { problem(NULL, shown, 0, "this file is too large to be a pack"); continue; }
        char *text = SDL_LoadFile(path, &size), name[64], author[48];
        if (!text) { problem(NULL, shown, 0, "it can't be read"); continue; }
        pe_re_story_about(text, size, name, sizeof name, author, sizeof author);
        if (name[0] && !strcmp(pack->name, pack->folder)) snprintf(pack->name, sizeof pack->name, "%s", name);
        if (author[0] && !pack->author[0]) snprintf(pack->author, sizeof pack->author, "%s", author);
        if (!pack->off) pe_re_story_add(pack->folder, shown, text, size, problem, NULL);
        SDL_free(text);
    }
    SDL_free(file);
    snprintf(shown, sizeof shown, "%s/", pack->folder);
    if (!texts && !pack->off) problem(NULL, shown, 0, "there is no .txt file right in this folder, so it changes nothing");
}

void pe_re_story_files_load(void) {
    char path[1700];
    int names = 0, used = 0;
    s_packs = s_problems = 0;
    s_found.size = 0;
    pe_re_story_begin();
    s_root[0] = 0;
    if (pe_mod_path(s_root, sizeof s_root, "re_story") || pe_mod_path(s_store, sizeof s_store, "import/store")) { s_root[0] = 0; return; }
    pe_re_story_folder(s_root);
    snprintf(path, sizeof path, "%s/" TURNED_OFF, s_root);
    char *off = SDL_LoadFile(path, NULL), **name = list(s_root, "*", &names);
    for (int i = 0; i < names; i++) {
        SDL_PathInfo info;
        const size_t n = strlen(name[i]);
        if (strchr(name[i], '/') || name[i][0] == '.') continue;
        snprintf(path, sizeof path, "%s/%s", s_root, name[i]);
        if (!SDL_GetPathInfo(path, &info)) continue;
        if (info.type != SDL_PATHTYPE_DIRECTORY) {
            if (n > 4 && !SDL_strcasecmp(name[i] + n - 4, ".txt") && strcmp(name[i], TURNED_OFF) && strcmp(name[i], CHECKED) &&
                strncmp(name[i], NAMES, sizeof NAMES - 1)) problem(NULL, name[i], 0, "a pack's files go in a folder of their own inside re_story");
            continue;
        }
        if (s_packs == PACKS_MAX || n >= sizeof s_pack->folder) { problem(NULL, name[i], 0, "too many packs, or too long a folder name"); continue; }
        Pack *p = &s_pack[s_packs++];
        memset(p, 0, sizeof *p);
        snprintf(p->folder, sizeof p->folder, "%s", name[i]);
        snprintf(p->name, sizeof p->name, "%.63s", name[i]);
        p->off = listed(off, name[i]);
        used += !p->off;
        read_pack(p);
    }
    SDL_free(name);
    SDL_free(off);
    pe_re_story_end(s_store, problem, NULL);
    if (s_packs || s_problems)
        pe_mod_log("pe_re_play", "story packs: %d read, %d changes in use, %d problems", used, pe_re_story_rules(), s_problems);
}

static const char *plural(int n) { return n == 1 ? "" : "s"; }

void pe_re_story_files_text(char *out, unsigned size) {
    const int rules = pe_re_story_rules();
    if (!s_packs && !s_problems) snprintf(out, size, "None: a pack is a folder in re_story");
    else snprintf(out, size, "%d pack%s, %d change%s, %d mistake%s", s_packs, plural(s_packs), rules, plural(rules), s_problems, plural(s_problems));
}

/* ---- the menu's page ---- */
static Pack *chosen(void) { return s_chosen >= 0 && s_chosen < s_packs ? &s_pack[s_chosen] : NULL; }
unsigned pe_re_story_files_count(void) { return (unsigned)s_packs; }
const char *pe_re_story_files_name(unsigned pack) { return pack < (unsigned)s_packs ? s_pack[pack].name : ""; }
int *pe_re_story_files_chosen(void) { return &s_chosen; }
int pe_re_story_files_used(void) { return chosen() && !chosen()->off; }

int pe_re_story_files_use(int on) {
    Pack *p = chosen();
    char path[1300];
    Text text = {0};
    if (!p || p->off == !on) return p != NULL;
    p->off = !on;
    append(&text, "");
    for (int i = 0; i < s_packs; i++) if (s_pack[i].off) append(&text, s_pack[i].folder), append(&text, "\n");
    snprintf(path, sizeof path, "%s/" TURNED_OFF, s_root);
    if (!text.text || !SDL_SaveFile(path, text.text, text.size)) {
        p->off = on;
        pe_toast("Story packs: couldn't save the choice in the re_story folder");
    } else pe_re_story_files_load();
    free(text.text);
    return pe_re_story_files_used() == (on != 0);
}

void pe_re_story_files_about(char *out, unsigned size) {
    const Pack *p = chosen();
    if (!p) { snprintf(out, size, "-"); return; }
    const int n = pe_re_story_pack_rules(p->folder);
    if (p->off) snprintf(out, size, "Off%s%s", p->author[0] ? ", by " : "", p->author);
    else snprintf(out, size, "%d change%s, %d mistake%s%s%s", n, plural(n), p->problems, plural(p->problems), p->author[0] ? ", by " : "", p->author);
}

void pe_re_story_files_mistake(char *out, unsigned size) {
    const Pack *p = chosen();
    snprintf(out, size, "%s", p && p->problems ? p->first : "None");
}

void pe_re_story_files_check_with(int (*drawable)(const PeImpModel *)) { s_drawable = drawable; }

static int save(const char *name, const Text *text) {
    char path[1300];
    if (!s_root[0] || !text->text) return -1;
    SDL_CreateDirectory(s_root);
    snprintf(path, sizeof path, "%s/%s", s_root, name);
    return SDL_SaveFile(path, text->text, text->size) ? 0 : -1;
}

void pe_re_story_files_check(void) {
    char line[400];
    Text report = {0};
    pe_re_story_files_load();
    if (!s_packs && !s_problems) { pe_toast("Story packs: there is nothing in the re_story folder to check"); return; }
    if (s_root[0]) pe_re_story_check(s_store, s_drawable, problem, NULL);
    append(&report, "What the last \"Check the packs\" found. Mistakes name the file and line.\n\n");
    for (int i = 0; i < s_packs; i++) {
        const Pack *p = &s_pack[i];
        const int n = pe_re_story_pack_rules(p->folder);
        if (p->off) snprintf(line, sizeof line, "%s (%s): turned off, not checked\n", p->name, p->folder);
        else snprintf(line, sizeof line, "%s (%s): %d change%s, %d mistake%s\n", p->name, p->folder, n, plural(n), p->problems, plural(p->problems));
        append(&report, line);
    }
    append(&report, "\n");
    append(&report, s_found.size ? s_found.text : "No mistakes.\n");
    const int saved = !save(CHECKED, &report);
    if (!s_problems) snprintf(line, sizeof line, "Story packs: no mistakes");
    else snprintf(line, sizeof line, "Story packs: %d mistake%s%s", s_problems, plural(s_problems), saved ? ", listed in re_story/" CHECKED : "");
    pe_toast(line);
    free(report.text);
}

void pe_re_story_files_names(void) {
    char like[PE_IMP_ID_MAX], file[64], done[160] = "";
    const PeReGamePack *played = pe_re_game_pack_first();
    const char *game;
    if (!s_root[0] || !played) return;
    snprintf(like, sizeof like, "%s:%s", played->game, played->player_assets[0] ? played->player_assets[0] : "");
    for (int k = 0; (game = pe_re_story_list_game(k)); k++) {
        Text text = {0};
        snprintf(file, sizeof file, NAMES "%s.txt", game);
        if (!pe_re_story_list(s_store, game, like, 0, append, &text) && !save(file, &text)) {
            const size_t n = strlen(done);
            snprintf(done + n, sizeof done - n, "%s%s", n ? ", " : "", file);
        }
        free(text.text);
    }
    snprintf(like, sizeof like, done[0] ? "Written in re_story: %.120s" : "No list written: import a Resident Evil game first", done);
    pe_mod_log("pe_re_play", "story packs: %s", like);
    pe_toast(like);
}

void pe_re_story_files_open(void) {
    char url[3400] = "file://";
    size_t n = strlen(url);
    if (!s_root[0]) return;
    SDL_CreateDirectory(s_root);
    if (s_root[0] != '/') url[n++] = '/';          /* a drive letter's path */
    for (const char *c = s_root; *c && n + 4 < sizeof url; c++) {
        if (*c == '\\') url[n++] = '/';
        else if (*c == ' ' || *c == '%' || *c == '#' || *c == '?') n += (size_t)snprintf(url + n, 4, "%%%02X", (unsigned)*c);
        else url[n++] = *c;
    }
    url[n] = 0;
    if (!SDL_OpenURL(url)) pe_toast("Story packs: couldn't open the re_story folder");
}
