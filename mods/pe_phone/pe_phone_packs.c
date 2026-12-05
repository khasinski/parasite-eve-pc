/* Call files: the calls players and modders can read, change and add to (the design's 4.8-4.11,
 * 12.3 and 12.4).
 *
 * The game's own calls are the pe1 pack, the .txt files in mods/pe_phone/calls/pe1/, built into the game as a
 * table (g_pe_calls_pe1, made by CMake). At start, in the "pe_calls" folder beside the preferences:
 *   - README.txt is written from the settings table (how calls are written);
 *   - pe1/ gets a copy of the game's pack to edit. A newer release updates it call by call: a call
 *     the player hasn't changed takes the release's version, one they changed is kept (and when the
 *     release changed it too, the release's version goes in <file>.new). .base/pe1/ is the release
 *     the copy was last updated to, .backup/<time>/ the files as they were before an update (the
 *     last three), update-report.txt what happened. "updates = no" in pe1/pack.txt stops this;
 *     deleting the pe1 folder gets the game's calls back;
 *   - every folder is a pack (except lang/ and folders starting with . or _): pack.txt first, then
 *     places.txt, then its other .txt files by name. A .txt file directly in pe_calls is read too;
 *   - an old pe1.txt from before the pe1 folder: unedited, it is moved to .backup; edited, it takes
 *     the place of the game's calls as before (pe1/pack.txt and places.txt still load), until
 *     F1 > Writing calls > Upgrade call files moves its calls into the pe1 folder.
 * A mistake is logged with the file and line and that call is left out; if it is one of the game's
 * own calls (or phones, areas, pools...), the game's version is used until the player fixes theirs.
 * F1 > Phone Calls > Reload calls reads everything again. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include <SDL3/SDL.h>

#include "pe_localize.h"
#include "pe_mod_host.h"
#include "pe_phone.h"

#define PE_CALLS_DIR   "pe_calls"
#define PE_PACK        "pe1"
#define PE_OLD_PE1     "pe1.txt"
#define PE_FILE_LIMIT  (512u * 1024u)
#define PE_BACKUPS     3

extern const PePhoneText g_pe_calls_builtin[];    /* generated from calls/<PE_PHONE_GAME>/ */
extern const int g_pe_calls_builtin_count;

/* The pools the game always has, read before every file (a file can add to them; the design's 5.4).
 * The crossover pool's switch is the F1 row "Crossover calls" had before it was a pool. */
static const char k_builtin_pools[] =
    "format = 2\n"
    "[pool crossover]\n"
    "switch = Crossover calls\n"
    "switch_default = on\n"
    "switch_help = Calls to characters from other games: Raccoon City, Final Fantasy. Off: only Parasite Eve's own people.\n";

static PePhoneStore s_store;

/* The packs that ship as text: the game's pe1 (built in) and those mods add (phonecalls v2
 * add_file). Each is copied to pe_calls/<pack>/ to edit and kept up to date the same way. */
#define PE_SHIPPED       9
#define PE_SHIPPED_FILES 32
typedef struct PeShipped {
    char name[32];
    PePhoneText *own;                                 /* a mod's files (copies); NULL for pe1 */
    const PePhoneText *f;
    int count;
} PeShipped;
static PeShipped s_shipped[PE_SHIPPED];
static int s_shipped_count, s_shipped_new;

static void pe_shipped_init(void) {
    if (s_shipped_count) return;
    snprintf(s_shipped[0].name, sizeof s_shipped[0].name, "%s", pe_phone_default_game());
    s_shipped[0].f = g_pe_calls_builtin;
    s_shipped[0].count = g_pe_calls_builtin_count;
    s_shipped_count = 1;
}
static int s_problems, s_files, s_fallbacks, s_old_pe1;
static char s_dir[1100];
static char s_update[160];                        /* what the last release update did, for F1 */

static void pe_problem(void *user, const char *file, int line, const char *what) {
    (void)user;
    pe_mod_log(PE_PHONE_MOD_ID, "%s line %d: %s", file, line, what);
    ++s_problems;
}

static int pe_cmp(const void *a, const void *b) { return strcmp(*(const char *const *)a, *(const char *const *)b); }

static int pe_ends(const char *s, const char *tail) {
    const size_t n = strlen(s), t = strlen(tail);
    return n > t && SDL_strcasecmp(s + n - t, tail) == 0;
}

static int pe_is_dir(const char *path) {
    SDL_PathInfo info;
    return SDL_GetPathInfo(path, &info) && info.type == SDL_PATHTYPE_DIRECTORY;
}

static int pe_is_file(const char *path) {
    SDL_PathInfo info;
    return SDL_GetPathInfo(path, &info) && info.type == SDL_PATHTYPE_FILE;
}

static int pe_write(const char *path, const char *data, size_t size) {
    if (SDL_SaveFile(path, data, size)) return 1;
    pe_mod_log(PE_PHONE_MOD_ID, "can't write %s", path);
    return 0;
}

/* A folder's entries, sorted (the same order on every system). Free with SDL_free. */
static char **pe_list(const char *dir, int *count) {
    char **list = SDL_GlobDirectory(dir, "*", 0, count);
    if (list) qsort(list, (size_t)*count, sizeof *list, pe_cmp);
    else *count = 0;
    return list;
}

/* Files the game writes in pe_calls that aren't call files. */
static int pe_not_calls(const char *name) {
    return name[0] == '.' || !pe_ends(name, ".txt") || !SDL_strcasecmp(name, "README.txt") ||
           !SDL_strcasecmp(name, "update-report.txt") || !SDL_strcasecmp(name, "upgrade-report.txt");
}

/* ---- a folder of .txt files as texts ---- */

typedef struct PeFiles {
    PePhoneText f[PE_PHONE_STORE_FILES];
    char name[PE_PHONE_STORE_FILES][64];
    int count;
} PeFiles;

static void pe_files_free(PeFiles *fs) {
    int i;
    for (i = 0; i < fs->count; ++i) SDL_free((void *)fs->f[i].text);
    fs->count = 0;
}

/* Reads every .txt in `dir`; 0 when the folder isn't there. */
static int pe_files_read(PeFiles *fs, const char *dir) {
    char path[1400];
    char **list;
    int count, i;
    fs->count = 0;
    if (!pe_is_dir(dir)) return 0;
    list = pe_list(dir, &count);
    for (i = 0; list && i < count && fs->count < PE_PHONE_STORE_FILES; ++i) {
        size_t size = 0;
        char *data;
        if (!pe_ends(list[i], ".txt") || strlen(list[i]) >= sizeof fs->name[0]) continue;
        snprintf(path, sizeof path, "%s/%s", dir, list[i]);
        if (!pe_is_file(path) || !(data = (char *)SDL_LoadFile(path, &size))) continue;
        snprintf(fs->name[fs->count], sizeof fs->name[0], "%s", list[i]);
        fs->f[fs->count].name = fs->name[fs->count];
        fs->f[fs->count].text = data;
        fs->f[fs->count].size = (unsigned)size;
        ++fs->count;
    }
    SDL_free(list);
    return 1;
}

static const PePhoneText *pe_files_find(const PePhoneText *f, int count, const char *name) {
    int i;
    for (i = 0; i < count; ++i) if (!strcmp(f[i].name, name)) return &f[i];
    return NULL;
}

/* Removes every file in a folder, then the folder (and the same for folders inside, two deep). */
static void pe_remove_tree(const char *dir, int depth) {
    char path[1400];
    char **list;
    int count, i;
    list = pe_list(dir, &count);
    for (i = 0; list && i < count; ++i) {
        snprintf(path, sizeof path, "%s/%s", dir, list[i]);
        if (pe_is_dir(path) && depth < 2) pe_remove_tree(path, depth + 1);
        else (void)SDL_RemovePath(path);
    }
    SDL_free(list);
    (void)SDL_RemovePath(dir);
}

/* .backup/<time>: this start's folder for backups; older ones beyond the last three go. */
static int pe_backup_dir(char *out, size_t cap) {
    static char made[1300];
    char root[1200], path[1400];
    char **list;
    int count, i, kept = 0;
    time_t now;
    struct tm *t;
    if (made[0] && pe_is_dir(made)) { snprintf(out, cap, "%s", made); return 1; }
    now = time(NULL);
    t = localtime(&now);
    snprintf(root, sizeof root, "%s/.backup", s_dir);
    (void)SDL_CreateDirectory(root);
    snprintf(made, sizeof made, "%s/%04d%02d%02d-%02d%02d%02d", root, t ? t->tm_year + 1900 : 0, t ? t->tm_mon + 1 : 0,
             t ? t->tm_mday : 0, t ? t->tm_hour : 0, t ? t->tm_min : 0, t ? t->tm_sec : 0);
    if (!SDL_CreateDirectory(made)) { made[0] = 0; return 0; }
    list = pe_list(root, &count);
    for (i = count - 1; list && i >= 0; --i) {                /* newest first: keep three */
        snprintf(path, sizeof path, "%s/%s", root, list[i]);
        if (!pe_is_dir(path)) continue;
        if (++kept > PE_BACKUPS) pe_remove_tree(path, 0);
    }
    SDL_free(list);
    snprintf(out, cap, "%s", made);
    return 1;
}

/* Copies a file into this start's backup folder (under `sub`, "" for the top). */
static void pe_backup(const char *sub, const char *name, const char *data, size_t size) {
    char dir[1300], path[1500];
    if (!pe_backup_dir(dir, sizeof dir)) return;
    if (*sub) {
        snprintf(path, sizeof path, "%s/%s", dir, sub);
        (void)SDL_CreateDirectory(path);
        snprintf(path, sizeof path, "%s/%s/%s", dir, sub, name);
    } else {
        snprintf(path, sizeof path, "%s/%s", dir, name);
    }
    (void)pe_write(path, data, size);
}

/* ---- the game's own pack: written, kept up to date ---- */

/* "updates = no" in the player's pe1/pack.txt. */
static int pe_updates_off(const PeFiles *mine) {
    const PePhoneText *pack = pe_files_find(mine->f, mine->count, "pack.txt");
    unsigned at = 0;
    if (!pack) return 0;
    while (at < pack->size) {
        char line[128], name[16], value[16];
        unsigned end = at, n;
        while (end < pack->size && pack->text[end] != '\n') ++end;
        n = end - at < sizeof line - 1 ? end - at : (unsigned)sizeof line - 1;
        memcpy(line, pack->text + at, n);
        line[n] = 0;
        if (sscanf(line, " %15[a-zA-Z_] = %15s", name, value) == 2 && !SDL_strcasecmp(name, "updates") &&
            (!SDL_strcasecmp(value, "no") || !SDL_strcasecmp(value, "off")))
            return 1;
        at = end + 1;
    }
    return 0;
}

static void pe_write_base(const PeShipped *sp) {
    char dir[1200], path[1400];
    PeFiles old;
    int i;
    snprintf(dir, sizeof dir, "%s/.base", s_dir);
    (void)SDL_CreateDirectory(dir);
    snprintf(dir, sizeof dir, "%s/.base/%s", s_dir, sp->name);
    (void)SDL_CreateDirectory(dir);
    if (pe_files_read(&old, dir)) {                           /* files the release no longer has */
        for (i = 0; i < old.count; ++i)
            if (!pe_files_find(sp->f, sp->count, old.f[i].name)) {
                snprintf(path, sizeof path, "%s/%s", dir, old.f[i].name);
                (void)SDL_RemovePath(path);
            }
        pe_files_free(&old);
    }
    for (i = 0; i < sp->count; ++i) {
        snprintf(path, sizeof path, "%s/%s", dir, sp->f[i].name);
        (void)pe_write(path, sp->f[i].text, sp->f[i].size);
    }
}

static int pe_same_release(const PeShipped *sp, const PeFiles *base) {
    int i;
    if (base->count != sp->count) return 0;
    for (i = 0; i < base->count; ++i) {
        const PePhoneText *s = pe_files_find(sp->f, sp->count, base->f[i].name);
        if (!s || s->size != base->f[i].size || memcmp(s->text, base->f[i].text, s->size)) return 0;
    }
    return 1;
}

/* A header line, then the text. */
static void pe_write_with(const char *path, const char *head, const char *text, size_t size) {
    const size_t h = strlen(head);
    char *all = (char *)SDL_malloc(h + size + 1);
    if (!all) return;
    memcpy(all, head, h);
    if (size) memcpy(all + h, text, size);
    (void)pe_write(path, all, h + size);
    SDL_free(all);
}

/* pe_calls/<pack>: made the first time, brought up to the release after that (the design's 4.11).
 * The game's pe1 reports on F1 and in update-report.txt; a mod's pack in update-report-<pack>.txt. */
static void pe_sync_pack(const PeShipped *sp) {
    char dir[1200], path[1400];
    PeFiles base, mine;
    PePhoneUpdate *u;
    const int ours = !strcmp(sp->name, PE_PACK);
    int i;
    if (ours) s_update[0] = 0;
    snprintf(dir, sizeof dir, "%s/%s", s_dir, sp->name);
    if (!pe_is_dir(dir)) {                                    /* first time, or the player deleted it */
        if (!SDL_CreateDirectory(dir)) { pe_mod_log(PE_PHONE_MOD_ID, "can't make %s", dir); return; }
        for (i = 0; i < sp->count; ++i) {
            snprintf(path, sizeof path, "%s/%s", dir, sp->f[i].name);
            (void)pe_write(path, sp->f[i].text, sp->f[i].size);
        }
        pe_write_base(sp);
        pe_mod_log(PE_PHONE_MOD_ID, "wrote %s: %s calls, to edit", dir, ours ? "the game's" : "a mod's");
        return;
    }
    snprintf(path, sizeof path, "%s/.base/%s", s_dir, sp->name);
    (void)pe_files_read(&base, path);
    if (pe_same_release(sp, &base)) { pe_files_free(&base); return; }     /* nothing new */
    (void)pe_files_read(&mine, dir);
    if (pe_updates_off(&mine)) {
        pe_mod_log(PE_PHONE_MOD_ID, "%s/pack.txt says updates = no: the newer calls aren't copied in", sp->name);
        if (ours) snprintf(s_update, sizeof s_update, "Updates off (pe1/pack.txt)");
        pe_files_free(&base);
        pe_files_free(&mine);
        return;
    }
    u = (PePhoneUpdate *)SDL_malloc(sizeof *u);
    if (!u || !pe_phone_update(base.f, base.count, mine.f, mine.count, sp->f, sp->count, sp->name, u)) {
        pe_mod_log(PE_PHONE_MOD_ID, "updating %s: out of memory, left as it was", dir);
        SDL_free(u);
        pe_files_free(&base);
        pe_files_free(&mine);
        return;
    }
    for (i = 0; i < u->file_count; ++i) {
        const PePhoneUpdateFile *f = &u->files[i];
        const PePhoneText *was = pe_files_find(mine.f, mine.count, f->name);
        snprintf(path, sizeof path, "%s/%s", dir, f->name);
        if (f->action != PE_UPDATE_SAME && was) pe_backup(sp->name, f->name, was->text, was->size);
        if (f->action == PE_UPDATE_WRITE) (void)pe_write(path, f->text, f->size);
        else if (f->action == PE_UPDATE_REMOVE) (void)SDL_RemovePath(path);
        if (f->conflicts) {
            char newer[1420];
            snprintf(newer, sizeof newer, "%s.new", path);
            pe_write_with(newer, "# The release's version of calls you changed too (not loaded: copy over what you want).\n\n",
                          f->conflicts, f->conflicts_size);
        }
    }
    {
        char what[160];
        snprintf(what, sizeof what, "Updated %d call(s), added %d, removed %d, %d conflict(s)", u->updated + u->moved,
                 u->added, u->removed, u->conflicts);
        if (ours) snprintf(s_update, sizeof s_update, "%s", what);
        if (ours) snprintf(path, sizeof path, "%s/update-report.txt", s_dir);
        else snprintf(path, sizeof path, "%s/update-report-%s.txt", s_dir, sp->name);
        pe_write_with(path,
                      "# What the last release changed in this pack, call by call. Calls you changed are kept;\n"
                      "# a conflict means the release changed one of them too: its version is in <file>.new.\n\n",
                      u->report, u->report_size);
        pe_mod_log(PE_PHONE_MOD_ID, "%s: %s (%s)", sp->name, what, path);
    }
    pe_phone_update_free(u);
    SDL_free(u);
    pe_write_base(sp);
    pe_files_free(&base);
    pe_files_free(&mine);
}

/* An old pe_calls/pe1.txt (before the pe1 folder): unedited, it's moved out of the way; edited, it
 * takes the place of the game's calls (s_old_pe1). */
static void pe_check_old_pe1(void) {
    char path[1300];
    size_t size = 0;
    char *data;
    snprintf(path, sizeof path, "%s/%s", s_dir, PE_OLD_PE1);
    s_old_pe1 = 0;
    if (!(data = (char *)SDL_LoadFile(path, &size))) return;
    if (pe_phone_copy_state(data, (unsigned)size, "", 0) == PE_COPY_UPDATE) {   /* its stamp: unedited */
        pe_backup("", PE_OLD_PE1, data, size);
        (void)SDL_RemovePath(path);
        pe_mod_log(PE_PHONE_MOD_ID, "%s: unchanged by you, so the pe1 folder takes its place (a copy is in .backup)", PE_OLD_PE1);
    } else {
        s_old_pe1 = 1;
        pe_mod_log(PE_PHONE_MOD_ID, "%s: changed by you, so it plays instead of the game's calls in pe1/. "
                   "F1 > Phone Calls > Writing calls > Upgrade call files moves your calls into pe1/", PE_OLD_PE1);
    }
    SDL_free(data);
}

/* ---- reading ---- */

static void pe_read_text(const char *name, const char *pack, const char *data, unsigned size) {
    const int n = pe_phone_parse_file(&s_store, name, pack, data, size, pe_problem, NULL);
    pe_mod_log(PE_PHONE_MOD_ID, "%s: %d calls", name, n);
    ++s_files;
}

static void pe_read_path(const char *path, const char *name, const char *pack) {
    size_t size = 0;
    char *data = (char *)SDL_LoadFile(path, &size);
    if (!data) { pe_mod_log(PE_PHONE_MOD_ID, "%s: can't read it", name); ++s_problems; return; }
    if (size > PE_FILE_LIMIT) { pe_mod_log(PE_PHONE_MOD_ID, "%s: over 512 KB, left out", name); ++s_problems; }
    else pe_read_text(name, pack, data, (unsigned)size);
    SDL_free(data);
}

/* lang/ (translations, later), and folders starting with . or _: never packs. */
static int pe_reserved(const char *name) {
    return name[0] == '.' || name[0] == '_' || !SDL_strcasecmp(name, "lang");
}

/* pack.txt, places.txt, then the others by name. */
static int pe_rank(const char *name) {
    if (!SDL_strcasecmp(name, "pack.txt")) return 0;
    if (!SDL_strcasecmp(name, "places.txt")) return 1;
    return 2;
}

static void pe_read_pack(const char *dir, const char *pack) {
    char path[1400], shown[200];
    char **list;
    int count, i, rank;
    list = pe_list(dir, &count);
    for (rank = 0; rank < 3; ++rank)
        for (i = 0; list && i < count; ++i) {
            if (!pe_ends(list[i], ".txt") || pe_rank(list[i]) != rank) continue;
            if (s_old_pe1 && !strcmp(pack, PE_PACK) && rank == 2) continue;   /* the old pe1.txt plays instead */
            snprintf(path, sizeof path, "%s/%s", dir, list[i]);
            snprintf(shown, sizeof shown, "%s/%s", pack, list[i]);
            if (pe_is_file(path)) pe_read_path(path, shown, pack);
        }
    SDL_free(list);
}

/* No pe_calls/<pack> folder: the pack straight from its table. */
static void pe_read_builtin(const PeShipped *sp) {
    char shown[200];
    int i, rank;
    const int ours = !strcmp(sp->name, PE_PACK);
    for (rank = 0; rank < 3; ++rank)
        for (i = 0; i < sp->count; ++i) {
            if (pe_rank(sp->f[i].name) != rank) continue;
            if (ours && s_old_pe1 && rank == 2) continue;
            snprintf(shown, sizeof shown, "%s/%s (built in)", sp->name, sp->f[i].name);
            pe_read_text(shown, sp->name, sp->f[i].text, sp->f[i].size);
        }
}

/* ---- a broken edit of the game's own call: the game's version instead (the design's 4.11) ---- */

static int pe_from_pack(int file, const char *pack) {
    const PePhoneFile *f = file >= 0 && file < s_store.file_count ? &s_store.files[file] : NULL;
    return f && f->pack && !strcmp(f->pack, pack);
}

/* A call key ("pe1/x") in `pack`. */
static int pe_key_in(const char *key, const char *pack) {
    const size_t n = strlen(pack);
    return !strncmp(key, pack, n) && key[n] == '/';
}

static int pe_fall_back_pack(const PeShipped *sp, int broken_count) {
    int i, k, added = 0;
    char shown[200];
    for (i = 0; i < broken_count; ++i) {
        const PePhoneBroken b = s_store.broken[i];
        const int is_call = strchr(b.what, '/') && !strchr(b.what, ' ');
        if (is_call ? !pe_key_in(b.what, sp->name) : !pe_from_pack(b.file, sp->name)) continue;
        if (b.file >= 0 && strstr(s_store.files[b.file].name, "(built in)")) continue;   /* it is the shipped one */
        for (k = 0; k < sp->count; ++k) {
            unsigned size = 0;
            char *alone = pe_phone_block_alone(sp->f[k].text, sp->f[k].size, sp->name, b.what, &size);
            if (!alone) continue;
            snprintf(shown, sizeof shown, "%s/%s (built in)", sp->name, sp->f[k].name);
            (void)pe_phone_parse_file(&s_store, shown, sp->name, alone, size, pe_problem, NULL);
            free(alone);
            pe_mod_log(PE_PHONE_MOD_ID, "%s: yours has a mistake (above), so the shipped version plays until you fix it", b.what);
            ++added;
            break;
        }
    }
    /* a file of the pack the game couldn't read at all (a newer format): the shipped file instead */
    for (i = 0; i < s_store.file_count; ++i) {
        const PePhoneFile *f = &s_store.files[i];
        const char *slash = f->name ? strchr(f->name, '/') : NULL;
        const PePhoneText *s;
        if (!f->stopped || !pe_from_pack(i, sp->name) || !slash || strstr(f->name, "(built in)")) continue;
        if (!(s = pe_files_find(sp->f, sp->count, slash + 1))) continue;
        snprintf(shown, sizeof shown, "%s/%s (built in)", sp->name, s->name);
        pe_read_text(shown, sp->name, s->text, s->size);
        pe_mod_log(PE_PHONE_MOD_ID, "%s: the shipped version is read instead", f->name);
        ++added;
    }
    return added;
}

static int pe_fall_back(void) {
    const int n = s_store.broken_count;
    int i, added = 0;
    for (i = 0; i < s_shipped_count; ++i) added += pe_fall_back_pack(&s_shipped[i], n);
    return added;
}

/* ---- loading ---- */

static PePhoneLangOverlay s_lang;

static void pe_read_lang_dir(const char *dir, const char *pack) {
    char path[1400], shown[160];
    char **list;
    int count = 0, i;
    list = pe_list(dir, &count);
    for (i = 0; list && i < count; ++i) {
        size_t size = 0;
        char *data;
        if (!pe_ends(list[i], ".txt")) continue;
        snprintf(path, sizeof path, "%s/%s", dir, list[i]);
        if (!pe_is_file(path) || !(data = (char *)SDL_LoadFile(path, &size))) continue;
        snprintf(shown, sizeof shown, "%s%s%s", pack ? pack : "", pack ? "/" : "", list[i]);
        (void)pe_phone_lang_parse(&s_lang, shown, pack, data, (unsigned)size, pe_problem, NULL);
        SDL_free(data);
    }
    SDL_free(list);
}

static void pe_apply_language(void) {
    const char *code = pe_l10n_language();
    char root[1300], sub[1400];
    char **list;
    int count = 0, i, applied;
    pe_phone_lang_clear(&s_lang);
    if (!code || !*code || !s_dir[0]) return;
    snprintf(root, sizeof root, "%s/lang/%s", s_dir, code);
    if (!pe_is_dir(root)) return;
    pe_read_lang_dir(root, NULL);
    list = pe_list(root, &count);
    for (i = 0; list && i < count; ++i) {
        snprintf(sub, sizeof sub, "%s/%s", root, list[i]);
        if (list[i][0] != '.' && pe_is_dir(sub)) pe_read_lang_dir(sub, list[i]);
    }
    SDL_free(list);
    applied = pe_phone_lang_apply(&s_store, &s_lang, pe_problem, NULL);
    if (applied > 0) pe_mod_log(PE_PHONE_MOD_ID, "language %s: applied %d translated call(s)", code, applied);
}

static void pe_write_readme(void) {
    char path[1300];
    unsigned size = 0;
    char *text = pe_phone_readme(&size), *old;
    size_t old_size = 0;
    if (!text) return;
    snprintf(path, sizeof path, "%s/README.txt", s_dir);
    old = (char *)SDL_LoadFile(path, &old_size);
    if (!old || old_size != size || memcmp(old, text, size)) (void)pe_write(path, text, size);
    SDL_free(old);
    free(text);
}

int pe_phone_packs_load(void) {
    char path[1300];
    char **list = NULL;
    int count = 0, i, added = 0;
    pe_shipped_init();
    s_shipped_new = 0;
    pe_phone_calls_drop_loaded();
    pe_phone_store_clear(&s_store);
    s_problems = s_files = s_fallbacks = 0;
    (void)pe_phone_parse_file(&s_store, "pools (built in)", NULL, k_builtin_pools, (unsigned)sizeof k_builtin_pools - 1,
                              pe_problem, NULL);
    if (pe_mod_path(s_dir, sizeof s_dir, PE_CALLS_DIR) == 0 && (pe_is_dir(s_dir) || SDL_CreateDirectory(s_dir))) {
        pe_write_readme();
        pe_check_old_pe1();
        for (i = 0; i < s_shipped_count; ++i) pe_sync_pack(&s_shipped[i]);
        list = pe_list(s_dir, &count);
        for (i = 0; i < s_shipped_count; ++i) {
            snprintf(path, sizeof path, "%s/%s", s_dir, s_shipped[i].name);
            if (!pe_is_dir(path)) pe_read_builtin(&s_shipped[i]);   /* couldn't make it: as shipped */
        }
        for (i = 0; list && i < count; ++i) {                 /* packs */
            snprintf(path, sizeof path, "%s/%s", s_dir, list[i]);
            if (!pe_reserved(list[i]) && pe_is_dir(path)) pe_read_pack(path, list[i]);
        }
        for (i = 0; list && i < count; ++i) {                 /* loose files */
            if (pe_not_calls(list[i])) continue;
            snprintf(path, sizeof path, "%s/%s", s_dir, list[i]);
            if (pe_is_file(path)) pe_read_path(path, list[i], NULL);
        }
        SDL_free(list);
    } else {
        s_dir[0] = 0;
        s_old_pe1 = 0;
        for (i = 0; i < s_shipped_count; ++i) pe_read_builtin(&s_shipped[i]);
    }
    (void)pe_phone_store_resolve(&s_store, pe_problem, NULL);     /* names across every file */
    if ((s_fallbacks = pe_fall_back()) > 0) (void)pe_phone_store_resolve(&s_store, pe_problem, NULL);
    pe_apply_language();
    {
        static PePhonePickPool pools[PE_PHONE_STORE_POOLS];
        static const char *names[PE_PHONE_STORE_POOLS];
        int prefer, boost[PE_LEVEL_COUNT];
        const int n = pe_phone_store_pick_pools(&s_store, pools, PE_PHONE_STORE_POOLS, &prefer, boost);
        for (i = 0; i < n; ++i) names[i] = s_store.pools[i].name;
        pe_phone_calls_set_pools(pools, names, n, prefer, boost);
    }
    for (i = 0; i < pe_phone_store_call_count(&s_store); ++i) {
        const PePhoneMsg *m = &s_store.calls[i];
        if (!pe_phone_store_call(&s_store, i)) continue;
        if (pe_phone_calls_add_loaded(&m->call, m->pool, m->level, m->translated) == 0) ++added;
        else ++s_problems;
    }
    pe_mod_log(PE_PHONE_MOD_ID, "calls: %d loaded from %d file(s), %d problem(s), %d of the game's own in place of broken ones",
               added, s_files, s_problems, s_fallbacks);
    return s_problems;
}

int pe_phone_packs_problems(void) { return s_problems; }
int pe_phone_packs_fallbacks(void) { return s_fallbacks; }
const char *pe_phone_packs_update_status(void) { return s_update[0] ? s_update : "Up to date"; }
int pe_phone_packs_old_pe1(void) { return s_old_pe1; }
const PePhoneStore *pe_phone_packs_store(void) { return &s_store; }

/* ---- packs mods ship (phonecalls v2 add_file) ---- */

static int pe_pack_name_ok(const char *s) {
    int n = 0;
    for (; s && s[n]; ++n)
        if (!((s[n] >= 'a' && s[n] <= 'z') || (s[n] >= '0' && s[n] <= '9') || s[n] == '_' || s[n] == '-') || n >= 31) return 0;
    return n > 0 && s[0] != '_' && strcmp(s, "lang");
}

static int pe_file_name_ok(const char *s) {
    int n = 0;
    for (; s && s[n]; ++n)
        if (!((s[n] >= 'a' && s[n] <= 'z') || (s[n] >= 'A' && s[n] <= 'Z') || (s[n] >= '0' && s[n] <= '9') ||
              s[n] == '_' || s[n] == '-' || s[n] == '.') || n >= 60) return 0;
    return n > 4 && s[0] != '.' && pe_ends(s, ".txt");
}

int pe_phone_packs_add_file(const char *pack, const char *file, const char *text, const char *who) {
    PeShipped *sp = NULL;
    PePhoneText *t;
    size_t size;
    int i;
    pe_shipped_init();
    if (!pe_pack_name_ok(pack) || !strcmp(pack, PE_PACK) || !pe_file_name_ok(file) || !text) {
        pe_mod_log(who, "phone file %s/%s refused: pack names are a-z 0-9 _ - (not pe1), files end in .txt",
                   pack ? pack : "?", file ? file : "?");
        return -1;
    }
    size = strlen(text);
    if (size > PE_FILE_LIMIT) { pe_mod_log(who, "phone file %s/%s refused: over 512 KB", pack, file); return -1; }
    for (i = 0; i < s_shipped_count; ++i) if (!strcmp(s_shipped[i].name, pack)) sp = &s_shipped[i];
    if (!sp) {
        if (s_shipped_count >= PE_SHIPPED) { pe_mod_log(who, "phone file %s/%s refused: too many packs", pack, file); return -1; }
        sp = &s_shipped[s_shipped_count++];
        memset(sp, 0, sizeof *sp);
        snprintf(sp->name, sizeof sp->name, "%s", pack);
        sp->own = (PePhoneText *)SDL_calloc(PE_SHIPPED_FILES, sizeof *sp->own);
        sp->f = sp->own;
        if (!sp->own) { --s_shipped_count; return -1; }
    }
    if (!sp->own) return -1;
    if (pe_files_find(sp->f, sp->count, file) || sp->count >= PE_SHIPPED_FILES) {
        pe_mod_log(who, "phone file %s/%s refused: already added, or the pack is full (%d files)", pack, file, PE_SHIPPED_FILES);
        return -1;
    }
    t = &sp->own[sp->count];
    t->name = SDL_strdup(file);
    t->text = SDL_strdup(text);
    t->size = (unsigned)size;
    if (!t->name || !t->text) return -1;
    ++sp->count;
    s_shipped_new = 1;
    pe_mod_log(who, "phone file %s/%s added (%u bytes)", pack, file, (unsigned)size);
    return 0;
}

int pe_phone_packs_pending(void) { return s_shipped_new; }

/* ---- Upgrade call files (the design's 12.4) ---- */

typedef struct PeBuf { char *s; size_t n, cap; } PeBuf;

static void pe_buf_put(PeBuf *b, const char *s, size_t n) {
    if (b->n + n + 1 > b->cap) {
        size_t cap = b->cap ? b->cap * 2 : 4096;
        char *more;
        while (b->n + n + 1 > cap) cap *= 2;
        if (!(more = (char *)realloc(b->s, cap))) return;
        b->s = more;
        b->cap = cap;
    }
    memcpy(b->s + b->n, s, n);
    b->n += n;
    b->s[b->n] = 0;
}
static void pe_buf_puts(PeBuf *b, const char *s) { pe_buf_put(b, s, strlen(s)); }

/* Puts one call (upgraded) in place of the call with its key in the player's pe1 files, fitted to
 * that file's [defaults]. 1 when it found the call. */
static int pe_replace_call(PeFiles *mine, const char *dir, const char *call, unsigned size, const char *key, PeBuf *report) {
    static PePhoneBlock theirs[PE_PHONE_STORE_CALLS + 8];
    char path[1400], line[300];
    int f, k;
    for (f = 0; f < mine->count; ++f) {
        const int m = pe_phone_blocks(mine->f[f].text, mine->f[f].size, PE_PACK, theirs, (int)(sizeof theirs / sizeof theirs[0]));
        const PePhoneBlock *defaults = NULL;
        for (k = 0; k < m; ++k) if (!strcmp(theirs[k].id, "defaults")) defaults = &theirs[k];
        for (k = 0; k < m; ++k) {
            const PePhoneBlock hit = theirs[k];
            const PePhoneText was = mine->f[f];
            unsigned fit_size = 0;
            char *fit;
            PeBuf out = {0, 0, 0};
            if (strcmp(hit.id, key)) continue;
            fit = pe_phone_upgrade_fit(call, size, defaults ? was.text + defaults->at : "", defaults ? defaults->size : 0, &fit_size);
            if (!fit) return 0;
            pe_buf_put(&out, was.text, hit.at);
            pe_buf_put(&out, fit, fit_size);
            pe_buf_put(&out, was.text + hit.at + hit.size, was.size - hit.at - hit.size);
            free(fit);
            if (!out.s) return 0;
            snprintf(path, sizeof path, "%s/%s", dir, was.name);
            pe_backup(PE_PACK, was.name, was.text, was.size);
            if (pe_write(path, out.s, out.n)) {
                char *copy = (char *)SDL_malloc(out.n);           /* the next call sees this version */
                if (copy) {
                    memcpy(copy, out.s, out.n);
                    SDL_free((void *)was.text);
                    mine->f[f].text = copy;
                    mine->f[f].size = (unsigned)out.n;
                }
                snprintf(line, sizeof line, "  [%s]: your version is now in pe1/%s\n", key, was.name);
                pe_buf_puts(report, line);
            }
            free(out.s);
            return 1;
        }
    }
    return 0;
}

/* The edited old pe1.txt, upgraded, into the pe1 folder call by call; calls the game doesn't have
 * go to pe1/your_calls.txt. From then on, release updates keep these calls as the player's. */
static void pe_move_into_pack(const char *text, unsigned size, PeBuf *report) {
    static PePhoneBlock blocks[PE_PHONE_STORE_CALLS + 8];
    char dir[1200], path[1400], line[300];
    PeFiles mine;
    PeBuf extra = {0, 0, 0};
    int n, i;
    snprintf(dir, sizeof dir, "%s/%s", s_dir, PE_PACK);
    if (!pe_files_read(&mine, dir)) return;
    n = pe_phone_blocks(text, size, NULL, blocks, (int)(sizeof blocks / sizeof blocks[0]));
    for (i = 0; i < n; ++i) {
        const PePhoneBlock *b = &blocks[i];
        if (!strchr(b->id, '/') || strchr(b->id, ' ')) continue;        /* calls only */
        if (pe_replace_call(&mine, dir, text + b->at, b->size, b->id, report)) continue;
        if (!extra.n) pe_buf_puts(&extra, "format = 2\n\n# Your own calls, moved here from your old pe1.txt.\n");
        pe_buf_puts(&extra, "\n");
        pe_buf_put(&extra, text + b->at, b->size);
        snprintf(line, sizeof line, "  [%s]: not one of the game's calls: moved to pe1/your_calls.txt\n", b->id);
        pe_buf_puts(report, line);
    }
    if (extra.s) {
        snprintf(path, sizeof path, "%s/your_calls.txt", dir);
        for (i = 2; pe_is_file(path) && i < 100; ++i) snprintf(path, sizeof path, "%s/your_calls%d.txt", dir, i);
        (void)pe_write(path, extra.s, extra.n);
        free(extra.s);
    }
    pe_buf_puts(report, "  The game's calls your pe1.txt didn't have are kept as the game ships them.\n");
    pe_files_free(&mine);
}

int pe_phone_packs_upgrade(int *upgraded) {
    static PePhoneRoomSet sets[PE_PHONE_STORE_POINTS + PE_PHONE_STORE_AREAS];
    char path[1400], bak[1420];
    char **list;
    int count, i, n = 0, nsets;
    PeBuf report = {0, 0, 0};
    *upgraded = 0;
    if (!s_dir[0]) return -1;
    nsets = pe_phone_store_room_sets(&s_store, sets, (int)(sizeof sets / sizeof sets[0]));
    pe_buf_puts(&report, "# Upgrade call files: what changed in each file. Each original is kept as <name>.v1.bak.\n");
    list = pe_list(s_dir, &count);
    for (i = 0; list && i < count; ++i) {
        size_t size = 0;
        unsigned out_size = 0;
        char *data, *text, *changes = NULL;
        if (pe_not_calls(list[i])) continue;
        snprintf(path, sizeof path, "%s/%s", s_dir, list[i]);
        if (!pe_is_file(path) || !(data = (char *)SDL_LoadFile(path, &size))) continue;
        ++n;
        text = pe_phone_upgrade(data, (unsigned)size, sets, nsets, &changes, &out_size);
        if (text) {
            snprintf(bak, sizeof bak, "%s.v1.bak", path);
            pe_buf_puts(&report, "\n---- ");
            pe_buf_puts(&report, list[i]);
            pe_buf_puts(&report, " ----\n");
            if (changes) pe_buf_puts(&report, changes);
            if (pe_write(bak, data, size)) {
                if (!SDL_strcasecmp(list[i], PE_OLD_PE1)) {   /* into the pe1 folder, call by call */
                    pe_move_into_pack(text, out_size, &report);
                    (void)SDL_RemovePath(path);
                } else {
                    (void)pe_write(path, text, out_size);
                }
                ++*upgraded;
            }
            free(text);
            free(changes);
        }
        SDL_free(data);
    }
    SDL_free(list);
    if (!*upgraded) pe_buf_puts(&report, "\nEvery file was format 2 already: nothing to do.\n");
    snprintf(path, sizeof path, "%s/upgrade-report.txt", s_dir);
    if (report.s) (void)pe_write(path, report.s, report.n);
    free(report.s);
    pe_mod_log(PE_PHONE_MOD_ID, "Upgrade call files: %d of %d file(s) upgraded (upgrade-report.txt)", *upgraded, n);
    return n;
}

int pe_phone_packs_write_report(void) {
    char path[1400], *text;
    unsigned size = 0;
    int ok;
    if (!s_dir[0]) return 0;
    if (!pe_is_dir(s_dir)) (void)SDL_CreateDirectory(s_dir);
    text = pe_phone_report_build(&s_store, &size);
    if (!text) return 0;
    snprintf(path, sizeof path, "%s/report.txt", s_dir);
    ok = pe_write(path, text, size);
    free(text);
    if (ok) pe_mod_log(PE_PHONE_MOD_ID, "wrote %s (%u bytes)", path, size);
    return ok;
}

int pe_phone_packs_open_folder(void) {
    char url[1400];
    unsigned i, n = 0;
    if (!s_dir[0]) return 0;
    if (!pe_is_dir(s_dir)) (void)SDL_CreateDirectory(s_dir);
    n = (unsigned)snprintf(url, sizeof url, "file:///");
    for (i = 0; s_dir[i] && n + 4 < sizeof url; ++i) {
        const char c = s_dir[i];
        if (c == '\\') url[n++] = '/';
        else if (c == ' ') { memcpy(url + n, "%20", 3); n += 3; }
        else url[n++] = c;
    }
    url[n] = 0;
    return SDL_OpenURL(url);
}
