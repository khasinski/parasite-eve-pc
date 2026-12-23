/* Story packs (pe_re_story.h). */
#include "pe_re_story.h"

#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pe_imp_logic.h"
#include "pe_re_docs.h"
#include "pe_re_game_pack.h"
#include "pe_re_rules.h"

enum { STORY_TEXT = sizeof ((PeReSession *)0)->said, STORY_RULES_MAX = 8192, STORY_NAME = 48,
       BOTH_PLAYERS = 2, STORY_PAGES_MAX = 64, STORY_PAGE_LINES = 12, CAPTION_FRAMES = 40, CAPTION_FRAMES_A_LETTER = 2 };
typedef enum { RULE_NONE, RULE_TEXT, RULE_VOICE, RULE_PERSON, RULE_NOTE } RuleKind;
typedef struct {
    RuleKind kind;
    int line, off;                                 /* off: it can't be used, or a later one replaced it */
    char pack[STORY_NAME], file[STORY_NAME], game[16];
    unsigned at[3];                                /* text: stage, room, message; voice: player, group, track; note: item */
    char person[STORY_NAME];                       /* or note: as the pack names them */
    char asset[PE_IMP_ID_MAX];                     /* person: their model */
    char look[PE_IMP_ID_MAX];
    char say[STORY_TEXT];                          /* text: the words; voice: the subtitle; note: its name */
    int mute;
    char *recording;                               /* voice: the file to play */
    char *pages;                                   /* note: its pages one after another, each with its NUL */
    size_t pages_size, page_at;                    /* all of them; where the last one starts */
    int page_count, page_lost;                     /* lost: the page being read was refused, its lines go with it */
} Rule;

static Rule *s_rule;
static int s_count, s_cap, s_on = 1;
static unsigned s_version;
static char s_folder[1100];

typedef struct { PeReStoryProblem say; void *user; const char *file; int line; } Report;
#if defined(__GNUC__)
__attribute__((format(printf, 2, 3)))
#endif
static void problem(const Report *r, const char *fmt, ...) {
    char text[320];
    va_list args;
    va_start(args, fmt);
    vsnprintf(text, sizeof text, fmt, args);
    va_end(args);
    if (r->say) r->say(r->user, r->file, r->line, text);
}

void pe_re_story_begin(void) {
    for (int i = 0; i < s_count; i++) free(s_rule[i].pages), free(s_rule[i].recording);
    free(s_rule);
    s_rule = NULL;
    s_count = s_cap = 0;
    s_version++;
}
void pe_re_story_folder(const char *path) { snprintf(s_folder, sizeof s_folder, "%s", path ? path : ""); }
int *pe_re_story_switch(void) { return &s_on; }
unsigned pe_re_story_version(void) { return s_version << 1 | (s_on != 0); }
int pe_re_story_rules(void) {
    int n = 0;
    for (int i = 0; i < s_count; i++) n += !s_rule[i].off;
    return n;
}

int pe_re_story_pack_rules(const char *pack) {
    int n = 0;
    for (int i = 0; i < s_count; i++) n += !s_rule[i].off && !strncmp(s_rule[i].pack, pack, STORY_NAME - 1);
    return n;
}

void pe_re_story_slug(const char *name, char *out, size_t n) {
    size_t w = 0;
    for (; *name && w + 1 < n; name++)
        if (isalnum((unsigned char)*name)) out[w++] = (char)tolower((unsigned char)*name);
        else if (w && out[w - 1] != '_') out[w++] = '_';
    while (w && out[w - 1] == '_') w--;
    out[w] = 0;
}

static char *trim(char *s) {
    while (*s == ' ' || *s == '\t') s++;
    size_t n = strlen(s);
    while (n && (s[n - 1] == ' ' || s[n - 1] == '\t' || s[n - 1] == '\r')) s[--n] = 0;
    return s;
}

static int player_named(const char *game, const char *name, unsigned *out) {
    const PeReGamePack *pack = pe_re_game_pack(game);
    char is[STORY_NAME];
    if (!strcmp(name, "both")) return *out = BOTH_PLAYERS, 0;
    for (unsigned p = 0; pack && p < 2; p++) {
        if (!pack->player_names[p]) continue;
        pe_re_story_slug(pack->player_names[p], is, sizeof is);
        if (!strcmp(is, name)) return *out = p, 0;
    }
    return -1;
}

/* "[kind key]" into `r`: 0, or -1 (reported). */
static int section(Rule *r, const char *kind, const char *key, const Report *rep) {
    char who[STORY_NAME];
    int used = 0;
    if (!strcmp(kind, "text")) {
        if (sscanf(key, "%x-%x/%u%n", &r->at[0], &r->at[1], &r->at[2], &used) != 3 || key[used] || !r->at[0])
            return problem(rep, "[text %s]: a message is named like [text 1-01/13]", key), -1;
        r->at[0]--;                                /* rooms are counted from stage 0 inside */
        r->kind = RULE_TEXT;
    } else if (!strcmp(kind, "voice")) {
        if (sscanf(key, "%47[^/]/%u/%u%n", who, &r->at[1], &r->at[2], &used) != 3 || key[used])
            return problem(rep, "[voice %s]: a voice is named like [voice both/1/3]", key), -1;
        if (player_named(r->game, who, &r->at[0]))
            return problem(rep, "[voice %s]: %s doesn't play %s. Use a player's name or \"both\"", key, who, r->game), -1;
        r->kind = RULE_VOICE;
    } else if (!strcmp(kind, "person")) {
        pe_re_story_slug(key, r->person, sizeof r->person);
        if (!r->person[0]) return problem(rep, "[person] needs a name, like [person kendo]"), -1;
        r->kind = RULE_PERSON;
    } else if (!strcmp(kind, "note")) {
        pe_re_story_slug(key, r->person, sizeof r->person);
        if (!r->person[0]) return problem(rep, "[note] needs a name, like [note chris_diary]"), -1;
        r->kind = RULE_NOTE;
    } else return problem(rep, "[%s] isn't something a pack can change yet", kind), -1;
    return 0;
}

/* A new page of a note, or one more line on its last. */
static void write_page(Rule *r, int line, const char *value, const Report *rep) {
    if (line && r->page_lost) return;
    r->page_lost = !line;                          /* until it is in */
    if (line && !r->page_count) { problem(rep, "line goes under a page, so \"page = ...\" comes first"); return; }
    if (!line && r->page_count == STORY_PAGES_MAX) { problem(rep, "a note has at most %d pages", STORY_PAGES_MAX); return; }
    const size_t start = line ? r->page_at : r->pages_size, had = r->pages_size - start, more = strlen(value) + 1;
    if (had + more > PE_RE_DOC_WORDS) {
        problem(rep, "page %d is %u bytes long; the most is %d", r->page_count + !line, (unsigned)(had + more - 1), PE_RE_DOC_WORDS - 1);
        return;
    }
    if (line) {
        int lines = 2;                             /* with this one */
        for (const char *c = r->pages + start; *c; c++) lines += *c == '\n';
        if (lines > STORY_PAGE_LINES) { problem(rep, "page %d has more than %d lines", r->page_count, STORY_PAGE_LINES); return; }
    }
    char *pages = realloc(r->pages, r->pages_size + more);
    if (!pages) return;
    if (line) pages[r->pages_size - 1] = '\n';
    memcpy(pages + r->pages_size, value, more);
    r->pages = pages, r->pages_size += more, r->page_at = start, r->page_count += !line, r->page_lost = 0;
}

/* `name` in the pack's own folder, for a voice: nothing above or beside it, and only what looks like a WAV file. */
static void record(Rule *r, const char *pack, const char *name, const Report *rep) {
    const size_t n = strlen(name);
    char path[1500];
    uint8_t head[12] = {0};
    if (n < 5 || name[n - 4] != '.' || tolower((unsigned char)name[n - 3]) != 'w' || tolower((unsigned char)name[n - 2]) != 'a' ||
        tolower((unsigned char)name[n - 1]) != 'v') {
        problem(rep, "play = %s: use \"off\", or a .wav file in the pack's folder", name);
        return;
    }
    if (strpbrk(name, "/\\:") || name[0] == '.') { problem(rep, "play = %s: the file has to be in the pack's own folder", name); return; }
    if (!s_folder[0] || snprintf(path, sizeof path, "%s/%s/%s", s_folder, pack, name) >= (int)sizeof path) path[0] = 0;
    FILE *f = path[0] ? fopen(path, "rb") : NULL;
    const size_t got = f ? fread(head, 1, sizeof head, f) : 0;
    if (f) fclose(f);
    if (!f) { problem(rep, "play = %s: there is no such file in the pack's folder, so the original plays", name); return; }
    if (got != sizeof head || memcmp(head, "RIFF", 4) || memcmp(head + 8, "WAVE", 4)) {
        problem(rep, "play = %s: it isn't a WAV file inside, so the original plays", name);
        return;
    }
    char *own = malloc(strlen(path) + 1);
    if (!own) return;
    free(r->recording);
    r->recording = strcpy(own, path);
    r->mute = 0;
}

static void setting(Rule *r, const char *pack, const char *key, const char *value, const Report *rep) {
    const int words = (r->kind == RULE_TEXT && !strcmp(key, "say")) || (r->kind == RULE_VOICE && !strcmp(key, "subtitle"));
    if (words) {
        if (strlen(value) >= sizeof r->say) problem(rep, "%s is %u bytes long; the most is %u", key, (unsigned)strlen(value), (unsigned)sizeof r->say - 1);
        else snprintf(r->say, sizeof r->say, "%s", value);
    } else if (r->kind == RULE_VOICE && !strcmp(key, "play")) {
        if (strcmp(value, "off")) record(r, pack, value, rep);
        else r->mute = 1, free(r->recording), r->recording = NULL;
    } else if (r->kind == RULE_PERSON && !strcmp(key, "look")) {
        if (strlen(value) >= sizeof r->look || !strchr(value, ':')) problem(rep, "look = %s: a look is named like re1:barry", value);
        else snprintf(r->look, sizeof r->look, "%s", value);
    } else if (r->kind == RULE_NOTE && !strcmp(key, "title")) {
        if (strlen(value) >= STORY_NAME) problem(rep, "title is %u bytes long; the most is %d", (unsigned)strlen(value), STORY_NAME - 1);
        else snprintf(r->say, sizeof r->say, "%s", value);
    } else if (r->kind == RULE_NOTE && (!strcmp(key, "page") || !strcmp(key, "line"))) {
        write_page(r, *key == 'l', value, rep);
    } else problem(rep, "%s isn't a setting here", key);
}

static int changes(const Rule *r) { return r->say[0] || r->mute || r->look[0] || r->page_count || r->recording; }

static Rule *new_rule(void) {
    if (s_count == s_cap) {
        const int cap = s_cap ? s_cap * 2 : 64;
        Rule *more = realloc(s_rule, (size_t)cap * sizeof *more);
        if (!more) return NULL;
        s_rule = more, s_cap = cap;
    }
    return memset(&s_rule[s_count], 0, sizeof *s_rule);
}

/* The section being read has ended: 1 when its rule is kept. A rule that changes nothing isn't. */
static int close_rule(int open, Report rep) {
    if (!open) return 0;
    if (changes(&s_rule[s_count - 1])) return 1;
    rep.line = s_rule[--s_count].line;
    problem(&rep, "this changes nothing, so the original stays");
    return 0;
}

int pe_re_story_add(const char *pack, const char *file, const char *text, size_t size, PeReStoryProblem say, void *user) {
    Report rep = {say, user, file, 0};
    char game[16] = "", line[1024];
    int format = 0, took = 0;
    int open = 0, skipping = 0;                    /* the last rule is being read; a bad section is being passed over */
    if (size >= 2 && (!memcmp(text, "\xFF\xFE", 2) || !memcmp(text, "\xFE\xFF", 2))) {
        rep.line = 1;
        problem(&rep, "this file is saved as UTF-16. Save it again as UTF-8; nothing in it is used");
        return 0;
    }
    if (size >= 3 && !memcmp(text, "\xEF\xBB\xBF", 3)) text += 3, size -= 3;
    for (size_t at = 0; at < size;) {
        size_t n = 0;
        while (at + n < size && text[at + n] != '\n') n++;
        rep.line++;
        const size_t keep = n < sizeof line ? n : 0;
        if (keep != n) problem(&rep, "this line is too long to read");
        memcpy(line, text + at, keep);
        line[keep] = 0;
        at += n + 1;
        char *s = trim(line);
        if (!*s || *s == ';' || *s == '#') continue;
        if (*s == '[') {
            took += close_rule(open, rep);
            open = 0, skipping = 1;
            if (format != 1 || !game[0]) {
                problem(&rep, "a pack file starts with \"format = 1\" and \"game = ...\"; nothing below is used");
                return took;
            }
            char *close = strchr(s, ']');
            if (!close) { problem(&rep, "this [ has no ]"); continue; }
            const char *rest = trim(close + 1);
            if (*rest && *rest != ';' && *rest != '#') problem(&rep, "\"%s\" after the ] is ignored", rest);
            *close = 0;
            char *kind = trim(s + 1), *key = kind + strcspn(kind, " \t");
            if (*key) *key++ = 0;
            Rule *r = s_count < STORY_RULES_MAX ? new_rule() : NULL;
            if (!r) { problem(&rep, "too many changes; the rest is ignored"); return took; }
            r->line = rep.line;
            snprintf(r->pack, sizeof r->pack, "%s", pack);
            snprintf(r->file, sizeof r->file, "%s", file);
            snprintf(r->game, sizeof r->game, "%s", game);
            if (!section(r, kind, trim(key), &rep)) s_count++, open = 1, skipping = 0;
            continue;
        }
        if (skipping) continue;
        char *eq = strchr(s, '=');
        if (!eq) { problem(&rep, "expected \"name = value\""); continue; }
        *eq = 0;
        const char *key = trim(s), *value = trim(eq + 1);
        if (open) setting(&s_rule[s_count - 1], pack, key, value, &rep);
        else if (!strcmp(key, "format")) {
            format = atoi(value);
            if (format != 1) problem(&rep, "format = %s isn't one this version reads", value);
        } else if (!strcmp(key, "game")) {
            if (!pe_re_game_pack(value)) problem(&rep, "game = %s isn't a game packs can change", value);
            else snprintf(game, sizeof game, "%s", value);
        } else if (strcmp(key, "name") && strcmp(key, "author")) problem(&rep, "%s isn't a setting here", key);
    }
    return took + close_rule(open, rep);
}

/* ---- finding people ---- */
static const char *tail(const char *id) {
    const char *slash = strrchr(id, '/');
    return slash ? slash + 1 : id;
}
int pe_re_story_find_model(const PeImpAsset *a, int n, const char *name, const char *group, char *out) {
    char is[STORY_NAME];
    const size_t glen = group ? strlen(group) : 0;
    for (int pass = 0; pass < 3; pass++)
        for (int i = 0; i < n; i++) {
            const char *id = strchr(a[i].id, ':');
            if (!id++ || strcmp(a[i].type, "Model") || (group && strncmp(id, group, glen)) ||
                (!group && strncmp(id, "player/", 7) && strncmp(id, "enemy/", 6))) continue;
            if (pass == 2) pe_re_story_slug(a[i].name, is, sizeof is);
            if (strcmp(pass == 0 ? id : pass == 1 ? tail(id) : is, name)) continue;
            snprintf(out, PE_IMP_ID_MAX, "%s", a[i].id);
            return 0;
        }
    return -1;
}

/* The item of the note a pack calls `name`: its name in the item list, or its item number. */
static int find_note(const PeReDocs *docs, const PeImpRoomLogic *items, const char *name, unsigned *item) {
    char is[STORY_NAME], own[STORY_NAME];
    for (int i = 0; i < docs->count; i++) {
        pe_re_item_own_name(items, docs->doc[i].item, own, sizeof own);
        pe_re_story_slug(own, is, sizeof is);
        snprintf(own, sizeof own, "%u", (unsigned)docs->doc[i].item);
        if (!strcmp(is, name) || !strcmp(own, name)) return *item = docs->doc[i].item, 0;
    }
    return -1;
}

static void find_notes(const char *store, PeReStoryProblem say, void *user) {
    static PeReDocs docs;
    PeImpRoomLogic *items = NULL;
    char listed[16] = "", id[PE_IMP_ID_MAX];
    for (int i = 0; i < s_count; i++) {
        Rule *r = &s_rule[i];
        if (r->kind != RULE_NOTE) continue;
        const Report rep = {say, user, r->file, r->line};
        if (strcmp(listed, r->game)) {
            snprintf(listed, sizeof listed, "%s", r->game);
            free(items), items = NULL;
            snprintf(id, sizeof id, "%s:items/all", r->game);
            if (pe_re_docs_read(&docs, store, r->game) && pe_imp_catalog_itemtable(store, id, &items, NULL, 0)) items = NULL;
        }
        if (!find_note(&docs, items, r->person, &r->at[0])) continue;
        if (!docs.count) problem(&rep, "%s's notes aren't imported, so the original stays", r->game);
        else problem(&rep, "%s has no note called %s, so the original stays", r->game, r->person);
        r->off = 1;
    }
    free(items);
}

static int same_target(const Rule *a, const Rule *b) {
    if (a->kind != b->kind || strcmp(a->game, b->game)) return 0;
    return a->kind == RULE_PERSON ? !strcmp(a->asset, b->asset) : !memcmp(a->at, b->at, sizeof a->at);
}

void pe_re_story_end(const char *store, PeReStoryProblem say, void *user) {
    PeImpAsset *list = NULL;
    char listed[16] = "";
    int n = 0;
    for (int i = 0; i < s_count; i++) {
        Rule *r = &s_rule[i];
        if (r->kind != RULE_PERSON) continue;
        const Report rep = {say, user, r->file, r->line};
        for (int side = 0; side < 2 && !r->off; side++) {   /* the person, then the look */
            char game[16] = "", wanted[PE_IMP_ID_MAX];
            const char *name = r->person;
            snprintf(game, sizeof game, "%s", r->game);
            if (side) {
                snprintf(game, sizeof game, "%.*s", (int)(strchr(r->look, ':') - r->look), r->look);
                name = strchr(r->look, ':') + 1;
            }
            snprintf(wanted, sizeof wanted, "%s", name);
            if (strcmp(listed, game)) {
                free(list), list = NULL;
                n = store ? pe_imp_catalog_assets(store, game, &list) : 0;
                snprintf(listed, sizeof listed, "%s", game);
            }
            if (pe_re_story_find_model(list, n, wanted, side ? NULL : "enemy/", side ? r->look : r->asset)) {
                if (n <= 0) problem(&rep, "%s isn't imported, so the original stays", game);
                else problem(&rep, "%s has no person called %s, so the original stays", game, wanted);
                r->off = 1;
            }
        }
    }
    free(list);
    find_notes(store, say, user);
    for (int i = 0; i < s_count; i++)
        for (int k = i + 1; k < s_count && !s_rule[i].off; k++) {
            if (s_rule[k].off || !same_target(&s_rule[i], &s_rule[k])) continue;
            const Report rep = {say, user, s_rule[i].file, s_rule[i].line};
            problem(&rep, "pack %s changes this too, at %s line %d, and wins", s_rule[k].pack, s_rule[k].file, s_rule[k].line);
            s_rule[i].off = 1;
        }
    s_version++;
}

void pe_re_story_about(const char *text, size_t size, char *name, size_t name_size, char *author, size_t author_size) {
    char line[256];
    *name = *author = 0;
    if (size >= 3 && !memcmp(text, "\xEF\xBB\xBF", 3)) text += 3, size -= 3;
    for (size_t at = 0; at < size;) {
        size_t n = 0;
        while (at + n < size && text[at + n] != '\n') n++;
        const size_t keep = n < sizeof line ? n : 0;
        memcpy(line, text + at, keep);
        line[keep] = 0;
        at += n + 1;
        char *s = trim(line), *eq = strchr(s, '=');
        if (*s == '[') return;
        if (!eq || *s == ';' || *s == '#') continue;
        *eq = 0;
        const char *key = trim(s), *value = trim(eq + 1);
        if (!strcmp(key, "name")) snprintf(name, name_size, "%s", value);
        else if (!strcmp(key, "author")) snprintf(author, author_size, "%s", value);
    }
}

/* ---- checking ---- */
static void check_text(const Rule *r, const char *store, const Report *rep) {
    int rooms = 0, blank = 0;
    uint32_t most = 0;
    for (const char *c = r->say; *c; c++)
        if ((unsigned char)*c >= 0x80 || (unsigned char)*c < 0x20) {
            problem(rep, "a message can only use plain letters, digits and signs, so an accent or a curly quote shows wrong. Subtitles and notes can");
            break;
        }
    for (uint32_t player = 0; player < 2; player++) {
        char id[PE_IMP_ID_MAX], words[1024];
        PeImpRoomLogic *l = NULL;
        uint32_t n = 0;
        pe_re_logic_id(r->game, r->at[0], r->at[1], player, id, sizeof id);
        if (pe_imp_catalog_roomlogic(store, id, &l, NULL, 0) || !l) continue;
        rooms++;
        pe_imp_logic_section(l, PE_IMP_LOGIC_TEXT, &n, NULL);
        if (n > most) most = n;
        const int shows = !pe_re_message(l, r->at[2], words, sizeof words);
        blank |= !shows && r->at[2] < n;
        free(l);
        if (shows) return;
    }
    if (!rooms) problem(rep, "%s has no room %X-%02X here (rooms are named as in the list)", r->game, r->at[0] + 1, r->at[1]);
    else if (blank) problem(rep, "message %u of room %X-%02X is empty on your disc, so nothing shows. A spoken line's words go in its [voice]", r->at[2], r->at[0] + 1, r->at[1]);
    else if (!most) problem(rep, "room %X-%02X has no messages", r->at[0] + 1, r->at[1]);
    else problem(rep, "room %X-%02X has no message %u: they are 0 to %u", r->at[0] + 1, r->at[1], r->at[2], most - 1);
}

static void check_look(const Rule *r, const char *store, int (*drawable)(const PeImpModel *), const Report *rep) {
    PeImpModel person = {0}, look = {0};
    char why[160] = "";
    if (pe_imp_catalog_model(store, r->asset, &person, why, sizeof why) || pe_imp_catalog_model(store, r->look, &look, why, sizeof why) ||
        pe_re_story_fits(&person, &look, why, sizeof why) || (drawable && !drawable(&look) && snprintf(why, sizeof why, "its picture is too large")))
        problem(rep, "%s can't look like %s: %s. The original stays", r->person, r->look, why);
    pe_imp_model_free(&person);
    pe_imp_model_free(&look);
}

typedef struct { PeReStoryProblem say; void *user; int count; } Counted;
static void counted(void *user, const char *file, int line, const char *what) {
    Counted *c = user;
    c->count++;
    if (c->say) c->say(c->user, file, line, what);
}

int pe_re_story_check(const char *store, int (*drawable)(const PeImpModel *), PeReStoryProblem say, void *user) {
    Counted found = {say, user, 0};
    PeImpAsset *list = NULL;
    char listed[16] = "";
    int n = 0;
    for (int i = 0; i < s_count; i++) {
        const Rule *r = &s_rule[i];
        const Report rep = {counted, &found, r->file, r->line};
        if (r->off || r->kind == RULE_NOTE) continue;
        if (strcmp(listed, r->game)) {
            free(list), list = NULL;
            n = store ? pe_imp_catalog_assets(store, r->game, &list) : 0;
            snprintf(listed, sizeof listed, "%s", r->game);
        }
        if (n <= 0) problem(&rep, "%s isn't imported, so this can't be checked", r->game);
        else if (r->kind == RULE_TEXT) check_text(r, store, &rep);
        else if (r->kind == RULE_PERSON) check_look(r, store, drawable, &rep);
        else {
            int is = 0;
            for (unsigned p = 0; p < 2 && !is; p++) {
                char id[PE_IMP_ID_MAX];
                if (r->at[0] != BOTH_PLAYERS && r->at[0] != p) continue;
                snprintf(id, sizeof id, "%s:voice/%u/%u/%u", r->game, p, r->at[1], r->at[2]);
                for (int k = 0; k < n && !is; k++) is = !strcmp(list[k].id, id);
            }
            if (!is) problem(&rep, "%s has no voice line %u/%u for this player", r->game, r->at[1], r->at[2]);
        }
    }
    free(list);
    return found.count;
}

/* ---- the answers ---- */
int pe_re_story_text(const PeReSession *s, uint32_t index, char *out, size_t n) {
    for (int i = 0; s_on && s && s->game && i < s_count; i++) {
        const Rule *r = &s_rule[i];
        if (r->off || r->kind != RULE_TEXT || r->at[0] != s->stage || r->at[1] != s->room || r->at[2] != index ||
            strcmp(r->game, s->game->game)) continue;
        snprintf(out, n, "%s", r->say);
        return 0;
    }
    return -1;
}

static const Rule *note(const char *game, uint16_t item) {
    for (int i = 0; s_on && i < s_count; i++)
        if (!s_rule[i].off && s_rule[i].kind == RULE_NOTE && s_rule[i].at[0] == item && !strcmp(s_rule[i].game, game)) return &s_rule[i];
    return NULL;
}

const char *pe_re_story_note(const PeReSession *s, uint16_t item, int page, int *pages) {
    const Rule *r = s && s->game ? note(s->game->game, item) : NULL;
    if (!r || page < 0 || page >= r->page_count) return NULL;
    const char *at = r->pages;
    while (page--) at += strlen(at) + 1;
    *pages = r->page_count;
    return at;
}

int pe_re_story_note_title(const char *game, uint16_t item, char *out, size_t n) {
    const Rule *r = note(game, item);
    if (!r || !r->say[0]) return -1;
    snprintf(out, n, "%s", r->say);
    return 0;
}

int pe_re_story_voice(const char *id, PeReStoryVoice *out) {
    char game[16];
    unsigned player, group, track;
    const Rule *found = NULL;
    if (!s_on || !s_count || sscanf(id, "%15[^:]:voice/%u/%u/%u", game, &player, &group, &track) != 4) return -1;
    for (int i = 0; i < s_count; i++) {
        const Rule *r = &s_rule[i];
        if (r->off || r->kind != RULE_VOICE || r->at[1] != group || r->at[2] != track || strcmp(r->game, game)) continue;
        if (r->at[0] == player || (r->at[0] == BOTH_PLAYERS && (!found || found->at[0] == BOTH_PLAYERS))) found = r;
    }
    if (!found) return -1;
    *out = (PeReStoryVoice){found->mute, found->say, found->recording};
    return 0;
}

const char *pe_re_story_look(const char *id) {
    for (int i = 0; s_on && i < s_count; i++)
        if (!s_rule[i].off && s_rule[i].kind == RULE_PERSON && !strcmp(s_rule[i].asset, id)) return s_rule[i].look;
    return NULL;
}

int pe_re_story_fits(const PeImpModel *person, const PeImpModel *look, char *why, size_t n) {
    if (!person->bones || person->bones != look->bones)
        return snprintf(why, n, "it has %u bones, not %u", (unsigned)look->bones, (unsigned)person->bones), -1;
    for (uint32_t b = 0; b < look->bones; b++)
        if (look->parent[b] != person->parent[b]) return snprintf(why, n, "its bones are joined another way"), -1;
    for (uint32_t p = 0; p < look->parts; p++)
        if (look->part[p].tri_skin || look->part[p].quad_skin) return snprintf(why, n, "its body bends between bones, which isn't drawn here yet"), -1;
    return 0;
}

/* How far below the hips bone `b` hangs, standing straight (y down) */
static int32_t drop(const PeImpModel *m, int b) {
    int32_t sum = 0;
    for (; b > 0; b = m->parent[b]) sum += m->rel[b][1];
    return sum;
}
/* and the lowest point of what is on it */
static int32_t sole(const PeImpModel *m, int b) {
    int low = 0;
    for (int quad = 0; quad < 2 && (uint32_t)b < m->parts; quad++) {
        const PeImpFace *f = quad ? m->part[b].quad : m->part[b].tri;
        const uint32_t n = quad ? m->part[b].quads : m->part[b].tris;
        for (uint32_t i = 0; i < n; i++)
            for (int k = 0; k < 3 + quad; k++) if (f[i].v[k][1] > low) low = f[i].v[k][1];
    }
    return drop(m, b) + low;
}

void pe_re_story_legs(const PeImpModel *person, const PeImpModel *look, int32_t *own, int32_t *worn) {
    int foot = 0;
    for (uint32_t b = 1; b < person->bones; b++) if (drop(person, (int)b) > drop(person, foot)) foot = (int)b;
    *own = sole(person, foot), *worn = sole(look, foot);
    if (*own <= 0 || *worn <= 0) *own = *worn = 1;  /* no legs to speak of: the moves stay as they are */
}

void pe_re_story_fit_moves(PeImpAnimation *moves, int32_t from, int32_t to) {
    if (!from || from == to) return;
    for (uint32_t m = 0; m < moves->moves; m++)
        for (uint32_t f = 0; f < moves->move[m].frames; f++) {
            int16_t *y = &moves->move[m].data[(size_t)f * (3 + 3 * moves->bones) + 1];
            const int64_t v = (int64_t)*y * to / from;
            *y = (int16_t)(v < INT16_MIN ? INT16_MIN : v > INT16_MAX ? INT16_MAX : v);
        }
}

void pe_re_caption_start(PeReCaption *c, const char *text) {
    snprintf(c->text, sizeof c->text, "%s", text ? text : "");
    c->left = c->text[0] ? CAPTION_FRAMES + CAPTION_FRAMES_A_LETTER * (unsigned)strlen(c->text) : 0;
}

void pe_re_caption_tick(PeReCaption *c, int voice_busy) {
    if (c->left) c->left--;
    if (!c->left && !voice_busy) c->text[0] = 0;
}
