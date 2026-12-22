/* See pe_hd_pack.h and docs/HD_PACKS.md. */
#include "pe_hd_pack.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pe_imp_json.h"

/* strdup is POSIX, not C11 (MSVC names it _strdup) */
static char *hd_strdup(const char *s) {
    size_t n = strlen(s) + 1;
    char *d = malloc(n);
    if (d) memcpy(d, s, n);
    return d;
}

/* ---- kinds ---- */

static const char *const kind_names[PE_HD_KIND_COUNT] = {
    "background", "texture", "model_texture", "picture", "icon", "font", "movie",
};
static const char *const picture_exts[] = {"webp", "png", "bmp", NULL};
static const char *const movie_exts[] = {"mp4", "webm", "mkv", "avi", NULL};

const char *pe_hd_kind_name(PeHdKind kind) {
    return (unsigned)kind < PE_HD_KIND_COUNT ? kind_names[kind] : NULL;
}

int pe_hd_kind_from_name(const char *name) {
    if (!name) return -1;
    for (int k = 0; k < PE_HD_KIND_COUNT; k++)
        if (!strcmp(name, kind_names[k])) return k;
    return -1;
}

const char *const *pe_hd_kind_extensions(PeHdKind kind) {
    if ((unsigned)kind >= PE_HD_KIND_COUNT) return NULL;
    return kind == PE_HD_MOVIE ? movie_exts : picture_exts;
}

static int ext_rank(PeHdKind kind, const char *ext) {
    const char *const *list = pe_hd_kind_extensions(kind);
    for (int i = 0; list && list[i]; i++) {
        const char *a = list[i], *b = ext;
        while (*a && *b && tolower((unsigned char)*b) == *a) a++, b++;
        if (!*a && !*b) return i;
    }
    return -1;
}

/* ---- keys and paths ---- */

int pe_hd_key_ok(const char *key) {
    if (!key || !*key) return 0;
    size_t len = strlen(key);
    if (len >= PE_HD_KEY_MAX || key[0] == '/' || key[len - 1] == '/') return 0;
    const char *part = key;
    for (const char *p = key;; p++) {
        char c = *p;
        if (c == '/' || !c) {
            size_t n = (size_t)(p - part);
            if (!n || (n == 2 && part[0] == '.' && part[1] == '.') || (n == 1 && part[0] == '.')) return 0;
            if (!c) break;
            part = p + 1;
            continue;
        }
        if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '-' || c == '.')) return 0;
    }
    return 1;
}

/* A path under a pack: no leading '/', no backslash, no "." or ".." part, no empty part. */
static int rel_path_ok(const char *path) {
    if (!path || !*path || path[0] == '/' || strchr(path, '\\') || strlen(path) >= PE_HD_PATH_MAX) return 0;
    if (strchr(path, ':')) return 0;   /* a drive letter or a stream name */
    const char *part = path;
    for (const char *p = path;; p++) {
        if (*p == '/' || !*p) {
            size_t n = (size_t)(p - part);
            if (!n || (n == 1 && part[0] == '.') || (n == 2 && part[0] == '.' && part[1] == '.')) return 0;
            if (!*p) break;
            part = p + 1;
        }
    }
    return 1;
}

static int join(char *out, size_t n, const char *a, const char *b) {
    size_t la = strlen(a);
    int w = (la && a[la - 1] == '/') ? snprintf(out, n, "%s%s", a, b) : snprintf(out, n, "%s/%s", a, b);
    return (w < 0 || (size_t)w >= n) ? -1 : 0;
}

int pe_hd_key_room_camera(char *out, size_t n, const char *room, int camera) {
    if (!out || !n || !room || !*room || camera < 0 || camera > 999) return -1;
    char clean[64];
    size_t j = 0;
    for (const char *p = room; *p && j + 1 < sizeof clean; p++) {
        char c = (char)tolower((unsigned char)*p);
        if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '-') clean[j++] = c;
    }
    clean[j] = 0;
    if (!j) return -1;
    int w = snprintf(out, n, "room/%s/camera-%02d", clean, camera);
    if (w < 0 || (size_t)w >= n || !pe_hd_key_ok(out)) return -1;
    return 0;
}

int pe_hd_dump_path(char *out, size_t n, const char *dir, const char *game, PeHdKind kind, const char *key,
                    const char *ext) {
    const char *kn = pe_hd_kind_name(kind);
    if (!out || !n || !dir || !*dir || !game || !pe_hd_key_ok(game) || strchr(game, '/') || !kn ||
        !pe_hd_key_ok(key) || !ext || ext_rank(kind, ext) < 0)
        return -1;
    size_t ld = strlen(dir);
    const char *sep = (ld && dir[ld - 1] == '/') ? "" : "/";
    int w = snprintf(out, n, "%s%s%s/%s/%s.%s", dir, sep, game, kn, key, ext);
    return (w < 0 || (size_t)w >= n) ? -1 : 0;
}

/* ---- packs ---- */

typedef struct Entry {
    unsigned char kind, rank;   /* rank: the file ending's place in the kind's list (folders layout) */
    char *key;
    char *path;                 /* under the pack's base */
} Entry;

typedef struct Pack {
    PeHdPackInfo info;
    int order;                  /* discovery order */
    Entry *entries;
    unsigned count, cap;
} Pack;

#define LAYOUTS_MAX 10
static PeHdLayout s_layouts[LAYOUTS_MAX];
static int s_layout_count;
static int s_builtin_done;

static Pack *s_packs[PE_HD_PACKS_MAX];
static int s_pack_count;
static unsigned s_entry_total;
static char *s_problems[PE_HD_PACKS_MAX];
static int s_problem_count;

static void note_problem(const char *fmt, const char *a) {
    if (s_problem_count >= PE_HD_PACKS_MAX) return;
    char buf[PE_HD_PATH_MAX + 160];
    snprintf(buf, sizeof buf, fmt, a);
    s_problems[s_problem_count] = hd_strdup(buf);
    if (s_problems[s_problem_count]) s_problem_count++;
}

typedef struct AddCtx {
    Pack *pack;
    int failed;
    char why[160];
} AddCtx;

static int add_entry(void *ctx_, PeHdKind kind, const char *key, const char *path) {
    AddCtx *ctx = ctx_;
    Pack *p = ctx->pack;
    if ((unsigned)kind >= PE_HD_KIND_COUNT || !pe_hd_key_ok(key) || !rel_path_ok(path)) return 0;   /* skipped */
    if (s_entry_total >= PE_HD_ENTRIES_MAX) {
        if (!ctx->failed) snprintf(ctx->why, sizeof ctx->why, "more than %u files in all packs", PE_HD_ENTRIES_MAX);
        ctx->failed = 1;
        return -1;
    }
    if (p->count == p->cap) {
        unsigned cap = p->cap ? p->cap * 2 : 64;
        Entry *e = realloc(p->entries, cap * sizeof *e);
        if (!e) {
            ctx->failed = 1;
            snprintf(ctx->why, sizeof ctx->why, "out of memory");
            return -1;
        }
        p->entries = e;
        p->cap = cap;
    }
    const char *dot = strrchr(path, '.');
    int rank = dot ? ext_rank(kind, dot + 1) : -1;
    Entry *e = &p->entries[p->count];
    e->kind = (unsigned char)kind;
    e->rank = (unsigned char)(rank < 0 ? 255 : rank);
    e->key = hd_strdup(key);
    e->path = hd_strdup(path);
    if (!e->key || !e->path) {
        free(e->key);
        free(e->path);
        ctx->failed = 1;
        snprintf(ctx->why, sizeof ctx->why, "out of memory");
        return -1;
    }
    p->count++;
    s_entry_total++;
    return 0;
}

static int entry_cmp(const void *a_, const void *b_) {
    const Entry *a = a_, *b = b_;
    if (a->kind != b->kind) return a->kind < b->kind ? -1 : 1;
    int c = strcmp(a->key, b->key);
    if (c) return c;
    return a->rank < b->rank ? -1 : a->rank > b->rank;
}

static void free_pack(Pack *p) {
    if (!p) return;
    for (unsigned i = 0; i < p->count; i++) free(p->entries[i].key), free(p->entries[i].path);
    free(p->entries);
    free(p);
}

/* Sort, then keep one entry per kind and key: the best file ending (folders), the first line (map). */
static void finish_entries(Pack *p) {
    if (!p->count) return;
    /* a stable order for equal ranks: the map's first line wins */
    for (unsigned i = 0; i < p->count; i++)
        if (p->entries[i].rank == 255) p->entries[i].rank = 254;
    qsort(p->entries, p->count, sizeof *p->entries, entry_cmp);
    unsigned w = 0;
    for (unsigned r = 0; r < p->count; r++) {
        if (w && p->entries[w - 1].kind == p->entries[r].kind && !strcmp(p->entries[w - 1].key, p->entries[r].key)) {
            free(p->entries[r].key), free(p->entries[r].path);
            s_entry_total--;
            continue;
        }
        p->entries[w++] = p->entries[r];
    }
    p->count = w;
}

/* ---- dir listing ---- */

typedef struct Names {
    char **name;
    unsigned char *is_dir;
    int count, cap, failed;
} Names;

static void names_add(void *ctx, const char *name, int is_dir) {
    Names *n = ctx;
    if (n->failed || !name || !*name || !strcmp(name, ".") || !strcmp(name, "..")) return;
    if (n->count == n->cap) {
        int cap = n->cap ? n->cap * 2 : 32;
        if (cap > 1 << 20) { n->failed = 1; return; }
        char **nm = realloc(n->name, (size_t)cap * sizeof *nm);
        if (!nm) { n->failed = 1; return; }
        n->name = nm;
        unsigned char *d = realloc(n->is_dir, (size_t)cap);
        if (!d) { n->failed = 1; return; }
        n->is_dir = d;
        n->cap = cap;
    }
    n->name[n->count] = hd_strdup(name);
    if (!n->name[n->count]) { n->failed = 1; return; }
    n->is_dir[n->count++] = is_dir ? 1 : 0;
}

static void names_free(Names *n) {
    for (int i = 0; i < n->count; i++) free(n->name[i]);
    free(n->name);
    free(n->is_dir);
    memset(n, 0, sizeof *n);
}

static int names_list(const PeHdFs *fs, const char *dir, Names *out) {
    memset(out, 0, sizeof *out);
    if (fs->list(fs->user, dir, names_add, out) != 0 || out->failed) {
        names_free(out);
        return -1;
    }
    /* name order, so a pack's contents and a folder of packs read the same on every system */
    for (int i = 1; i < out->count; i++)
        for (int j = i; j > 0 && strcmp(out->name[j - 1], out->name[j]) > 0; j--) {
            char *t = out->name[j]; out->name[j] = out->name[j - 1]; out->name[j - 1] = t;
            unsigned char d = out->is_dir[j]; out->is_dir[j] = out->is_dir[j - 1]; out->is_dir[j - 1] = d;
        }
    return 0;
}

/* ---- built-in layouts ---- */

typedef struct Walk {
    const PeHdFs *fs;
    PeHdKind kind;
    PeHdAdd add;
    void *ctx;
    int stop;
} Walk;

static void walk_dir(Walk *w, const char *abs, const char *rel, int depth) {
    Names names;
    if (w->stop || depth > PE_HD_DEPTH_MAX || names_list(w->fs, abs, &names) != 0) return;
    for (int i = 0; i < names.count && !w->stop; i++) {
        const char *name = names.name[i];
        if (name[0] == '.') continue;   /* hidden files, "._" copies */
        char sub_abs[PE_HD_PATH_MAX], sub_rel[PE_HD_PATH_MAX];
        if (join(sub_abs, sizeof sub_abs, abs, name)) continue;
        if (*rel ? join(sub_rel, sizeof sub_rel, rel, name) : (snprintf(sub_rel, sizeof sub_rel, "%s", name) < 0)) continue;
        if (names.is_dir[i]) {
            walk_dir(w, sub_abs, sub_rel, depth + 1);
            continue;
        }
        const char *dot = strrchr(name, '.');
        if (!dot || ext_rank(w->kind, dot + 1) < 0) continue;
        /* key: the path under the kind's folder, lowercased, without the ending */
        char key[PE_HD_KEY_MAX + 8];
        size_t klen = strlen(sub_rel) - strlen(dot);
        if (klen >= PE_HD_KEY_MAX) continue;
        for (size_t k = 0; k < klen; k++) key[k] = (char)tolower((unsigned char)sub_rel[k]);
        key[klen] = 0;
        if (klen >= 4 && !strcmp(key + klen - 4, ".ref")) continue;   /* a reference image, not a replacement */
        char path[PE_HD_PATH_MAX];
        if (join(path, sizeof path, kind_names[w->kind], sub_rel)) continue;
        if (w->add(w->ctx, w->kind, key, path) < 0) w->stop = 1;
    }
    names_free(&names);
}

static int index_folders(const PeHdPackInfo *pack, const PeHdFs *fs, PeHdAdd add, void *ctx, char *why, size_t n) {
    (void)why, (void)n;
    for (int k = 0; k < PE_HD_KIND_COUNT; k++) {
        char dir[PE_HD_PATH_MAX];
        if (join(dir, sizeof dir, pack->base, kind_names[k])) continue;
        Walk w = {fs, (PeHdKind)k, add, ctx, 0};
        walk_dir(&w, dir, "", 0);
        if (w.stop) return -1;
    }
    return 0;
}

static int index_map(const PeHdPackInfo *pack, const PeHdFs *fs, PeHdAdd add, void *ctx, char *why, size_t n) {
    /* the map lives with the manifest, in the pack's own folder; its paths are under base */
    const char *map_name = pack->map[0] ? pack->map : "map.tsv";
    char path[PE_HD_PATH_MAX];
    if (join(path, sizeof path, pack->root, map_name)) {
        snprintf(why, n, "map path too long");
        return -1;
    }
    size_t len = 0;
    char *text = fs->read(fs->user, path, PE_HD_MAP_MAX, &len);
    if (!text) {
        snprintf(why, n, "no %s (or over %u MB)", map_name, PE_HD_MAP_MAX >> 20);
        return -1;
    }
    int line_no = 0, bad = 0;
    char *save = text;
    while (save && *save) {
        char *line = save;
        char *nl = strchr(line, '\n');
        if (nl) *nl = 0, save = nl + 1;
        else save = NULL;
        line_no++;
        size_t ll = strlen(line);
        if (ll && line[ll - 1] == '\r') line[--ll] = 0;
        if (!ll || line[0] == '#') continue;
        char *t1 = strchr(line, '\t');
        char *t2 = t1 ? strchr(t1 + 1, '\t') : NULL;
        if (!t1 || !t2) { bad++; continue; }
        *t1 = 0, *t2 = 0;
        int kind = pe_hd_kind_from_name(line);
        if (kind < 0 || !pe_hd_key_ok(t1 + 1) || !rel_path_ok(t2 + 1)) { bad++; continue; }
        if (add(ctx, (PeHdKind)kind, t1 + 1, t2 + 1) < 0) {
            free(text);
            return -1;
        }
    }
    (void)line_no;
    free(text);
    if (bad) fprintf(stderr, "[hd-pack] %s: %d map line(s) skipped (kind, key or path not allowed)\n", pack->id, bad);
    return 0;
}

static void builtin_layouts(void) {
    if (s_builtin_done) return;
    s_builtin_done = 1;
    s_layouts[s_layout_count++] = (PeHdLayout){"folders", index_folders};
    s_layouts[s_layout_count++] = (PeHdLayout){"map", index_map};
}

int pe_hd_layout_register(const PeHdLayout *layout) {
    builtin_layouts();
    if (!layout || !layout->name || !*layout->name || !layout->index || s_layout_count >= LAYOUTS_MAX) return -1;
    for (int i = 0; i < s_layout_count; i++)
        if (!strcmp(s_layouts[i].name, layout->name)) return -1;
    s_layouts[s_layout_count++] = *layout;
    return 0;
}

static const PeHdLayout *find_layout(const char *name) {
    builtin_layouts();
    for (int i = 0; i < s_layout_count; i++)
        if (!strcmp(s_layouts[i].name, name)) return &s_layouts[i];
    return NULL;
}

/* ---- opening ---- */

static void copy(char *dst, size_t n, const char *src) {
    snprintf(dst, n, "%s", src ? src : "");
}

/* Folders made for another program: an emulator's texture dumps and replacements. */
static int looks_foreign(const PeHdFs *fs, const char *dir) {
    Names names;
    if (names_list(fs, dir, &names) != 0) return 0;
    int hits = 0;
    for (int i = 0; i < names.count && !hits; i++) {
        const char *nm = names.name[i];
        if (names.is_dir[i] && (!strcmp(nm, "replacements") || !strcmp(nm, "dumps"))) hits = 1;
        if (!strncmp(nm, "vram-write-", 11) || !strncmp(nm, "texupload-", 10) || !strncmp(nm, "texpage-", 8) ||
            !strncmp(nm, "tex1_", 5))
            hits = 1;
    }
    names_free(&names);
    return hits;
}

static int read_pack(const PeHdFs *fs, const char *dir, int order) {
    char mpath[PE_HD_PATH_MAX];
    if (join(mpath, sizeof mpath, dir, "hd-pack.json")) return 0;
    size_t len = 0;
    char *text = fs->read(fs->user, mpath, PE_HD_MANIFEST_MAX, &len);
    if (!text) return 0;
    if (s_pack_count >= PE_HD_PACKS_MAX) {
        free(text);
        note_problem("%s: more than 64 HD packs; this one is left out", dir);
        return 1;
    }
    Pack *p = calloc(1, sizeof *p);
    if (!p) {
        free(text);
        return 1;
    }
    p->order = order;
    PeHdPackInfo *in = &p->info;
    copy(in->root, sizeof in->root, dir);
    copy(in->base, sizeof in->base, dir);
    in->enabled = 1;
    char why[160] = "";
    PjNode *root = pj_parse(text, len, why, sizeof why);
    free(text);
    const char *slash = strrchr(dir, '/');
    copy(in->id, sizeof in->id, slash && slash[1] ? slash + 1 : dir);
    if (!root || root->kind != PJ_OBJECT) {
        snprintf(in->problem, sizeof in->problem, "hd-pack.json: %s", *why ? why : "not an object");
        goto done;
    }
    if (pj_int(pj_get(root, "format"), 0) != 1) {
        snprintf(in->problem, sizeof in->problem, "hd-pack.json: format must be 1");
        goto done;
    }
    const char *id = pj_str(pj_get(root, "id"), NULL);
    if (id && *id) copy(in->id, sizeof in->id, id);
    copy(in->name, sizeof in->name, pj_str(pj_get(root, "name"), in->id));
    copy(in->author, sizeof in->author, pj_str(pj_get(root, "author"), ""));
    copy(in->version, sizeof in->version, pj_str(pj_get(root, "version"), ""));
    in->priority = (int)pj_int(pj_get(root, "priority"), 0);
    const char *layout = pj_str(pj_get(root, "layout"), "folders");
    copy(in->layout, sizeof in->layout, layout);
    const PjNode *games = pj_get(root, "games");
    if (games && games->kind == PJ_STRING) {
        copy(in->games[0], sizeof in->games[0], games->s);
        in->game_count = 1;
    } else if (games && games->kind == PJ_ARRAY) {
        for (const PjNode *g = games->child; g && in->game_count < PE_HD_GAMES_MAX; g = g->next)
            if (g->kind == PJ_STRING && *g->s) copy(in->games[in->game_count++], sizeof in->games[0], g->s);
    }
    for (int g = 0; g < in->game_count; g++)
        for (char *c = in->games[g]; *c; c++) *c = (char)tolower((unsigned char)*c);
    if (!in->game_count) {
        snprintf(in->problem, sizeof in->problem, "hd-pack.json: no games");
        goto done;
    }
    const char *base = pj_str(pj_get(root, "base"), NULL);
    if (base && *base) {
        int absolute = base[0] == '/' || (isalpha((unsigned char)base[0]) && base[1] == ':');
        if (absolute) copy(in->base, sizeof in->base, base);
        else if (!rel_path_ok(base) || join(in->base, sizeof in->base, dir, base)) {
            snprintf(in->problem, sizeof in->problem, "hd-pack.json: base not allowed");
            goto done;
        }
    }
    const PeHdLayout *lay = find_layout(in->layout);
    if (!lay) {
        snprintf(in->problem, sizeof in->problem, "unknown layout \"%s\"", in->layout);
        goto done;
    }
    const char *map = pj_str(pj_get(root, "map"), "map.tsv");
    if (!rel_path_ok(map) || strlen(map) >= sizeof in->map) {
        snprintf(in->problem, sizeof in->problem, "hd-pack.json: map path not allowed");
        goto done;
    }
    copy(in->map, sizeof in->map, map);
    AddCtx ctx = {p, 0, ""};
    char lwhy[160] = "";
    if (lay->index(in, fs, add_entry, &ctx, lwhy, sizeof lwhy) != 0 || ctx.failed) {
        snprintf(in->problem, sizeof in->problem, "%s", ctx.failed ? ctx.why : (*lwhy ? lwhy : "its files couldn't be listed"));
        for (unsigned i = 0; i < p->count; i++) free(p->entries[i].key), free(p->entries[i].path);
        s_entry_total -= p->count;
        p->count = 0;
        goto done;
    }
    finish_entries(p);
    in->entries = p->count;
    if (!p->count) snprintf(in->problem, sizeof in->problem, "no replacement files found");
done:
    pj_free(root);
    s_packs[s_pack_count++] = p;
    return 1;
}

static int pack_order(const void *a_, const void *b_) {
    const Pack *a = *(Pack *const *)a_, *b = *(Pack *const *)b_;
    if (a->info.priority != b->info.priority) return a->info.priority > b->info.priority ? -1 : 1;
    return a->order < b->order ? -1 : a->order > b->order;
}

void pe_hd_close(void) {
    for (int i = 0; i < s_pack_count; i++) free_pack(s_packs[i]);
    for (int i = 0; i < s_problem_count; i++) free(s_problems[i]);
    s_pack_count = s_problem_count = 0;
    s_entry_total = 0;
}

int pe_hd_open(const PeHdFs *fs, const char *const *roots, int root_count) {
    pe_hd_close();
    if (!fs || !fs->list || !fs->read || !roots) return 0;
    int order = 0;
    for (int r = 0; r < root_count; r++) {
        const char *root = roots[r];
        if (!root || !*root) continue;
        if (read_pack(fs, root, order)) {
            order++;
            continue;
        }
        Names names;
        if (names_list(fs, root, &names) != 0) continue;
        int found = 0;
        for (int i = 0; i < names.count; i++) {
            if (!names.is_dir[i] || names.name[i][0] == '.') continue;
            char sub[PE_HD_PATH_MAX];
            if (join(sub, sizeof sub, root, names.name[i])) continue;
            if (read_pack(fs, sub, order)) {
                order++, found++;
            } else if (looks_foreign(fs, sub)) {
                note_problem("%s: HD files made for another program; map them with tools/hd_pack_map.py "
                             "(docs/HD_PACKS.md)", sub);
            }
        }
        names_free(&names);
        if (!found && looks_foreign(fs, root))
            note_problem("%s: HD files made for another program; map them with tools/hd_pack_map.py "
                         "(docs/HD_PACKS.md)", root);
    }
    qsort(s_packs, (size_t)s_pack_count, sizeof *s_packs, pack_order);
    int serving = 0;
    for (int i = 0; i < s_pack_count; i++) serving += s_packs[i]->info.entries > 0;
    return serving;
}

int pe_hd_pack_count(void) { return s_pack_count; }

const PeHdPackInfo *pe_hd_pack_at(int i) {
    return (i >= 0 && i < s_pack_count) ? &s_packs[i]->info : NULL;
}

int pe_hd_set_pack_enabled(const char *id, int on) {
    for (int i = 0; id && i < s_pack_count; i++)
        if (!strcmp(s_packs[i]->info.id, id)) {
            s_packs[i]->info.enabled = on ? 1 : 0;
            return 0;
        }
    return -1;
}

int pe_hd_problem_count(void) { return s_problem_count; }
const char *pe_hd_problem_at(int i) { return (i >= 0 && i < s_problem_count) ? s_problems[i] : NULL; }

static int serves_game(const PeHdPackInfo *in, const char *game) {
    for (int g = 0; g < in->game_count; g++) {
        const char *a = in->games[g], *b = game;
        while (*a && *b && *a == tolower((unsigned char)*b)) a++, b++;
        if (!*a && !*b) return 1;
    }
    return 0;
}

int pe_hd_serves(const char *game) {
    for (int i = 0; game && i < s_pack_count; i++)
        if (s_packs[i]->info.enabled && s_packs[i]->info.entries && serves_game(&s_packs[i]->info, game)) return 1;
    return 0;
}

int pe_hd_find(const char *game, PeHdKind kind, const char *key, PeHdHit *out) {
    if (!game || (unsigned)kind >= PE_HD_KIND_COUNT || !pe_hd_key_ok(key)) return 0;
    for (int i = 0; i < s_pack_count; i++) {
        Pack *p = s_packs[i];
        if (!p->info.enabled || !p->count || !serves_game(&p->info, game)) continue;
        unsigned lo = 0, hi = p->count;
        while (lo < hi) {
            unsigned mid = lo + (hi - lo) / 2;
            const Entry *e = &p->entries[mid];
            int c = e->kind != kind ? (e->kind < kind ? -1 : 1) : strcmp(e->key, key);
            if (!c) {
                if (out) {
                    if (join(out->path, sizeof out->path, p->info.base, e->path)) return 0;
                    out->pack = &p->info;
                }
                return 1;
            }
            if (c < 0) lo = mid + 1;
            else hi = mid;
        }
    }
    return 0;
}
