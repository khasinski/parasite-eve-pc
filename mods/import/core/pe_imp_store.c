/* The disc-backed catalog and on-demand loader (with legacy extracted-store fallback).
 *
 *   <root>/<game>/discs.json    {"<disc label>": "<full path to disc image or rofs1.dat>"}
 *   <root>/<game>/sources.json  {"<sha256>": {"platform", "reader", "reader_version", "schema", "items": [...]}}
 *   <root>/<game>/catalog.json  {"<game>:<id>": {"name", "type", "tags", "sources": [...]}}
 *
 * Scanning indexes each disc into those three small JSON files without copying or unpacking asset
 * payloads onto disk. At load time (pe_imp_catalog_*), the matching PeImpReader decodes the
 * requested asset directly from the pooled PeImpDisc* handle (with a bounded per-thread raw-file
 * cache for hot room/sound lookups). Pre-existing extracted <root>/<game>/<sha>/<dir> folders
 * remain supported as a transparent fallback.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#ifdef _WIN32
#include <direct.h>
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#define MKDIR(p) _mkdir(p)
#else
#include <sys/stat.h>
#define MKDIR(p) mkdir(p, 0755)
#endif

#include "pe_imp_disc_pool.h"
#include "pe_imp_internal.h"
#include "pe_imp_logic.h"
#include "pe_imp_pictures.h"
#include "pe_imp_scan_mt.h"

#define MAX_ITEMS 4096
#define MAX_ENTRIES 20000
#define MAX_SOURCES 16
#define RAW_CACHE_SLOTS 4
#define RAW_CACHE_MAX_BYTES (2u << 20)

int pe_imp_mkdirs(const char *path) {
    char p[PE_IMP_PATH_MAX];
    if (snprintf(p, sizeof p, "%s", path) >= (int)sizeof p) return -1;
    for (char *s = p + 1; *s; s++) {
        if (*s != '/' && *s != '\\') continue;
        char c = *s;
        *s = 0;
        if (!(s > p && s[-1] == ':')) MKDIR(p);
        *s = c;
    }
    MKDIR(p);
    FILE *probe;
    char test[PE_IMP_PATH_MAX];
    snprintf(test, sizeof test, "%s/.probe", p);
    if (!(probe = fopen(test, "wb"))) return -1;
    fclose(probe);
    remove(test);
    return 0;
}

/* ---- the sink a reader emits into ---- */
typedef struct { uint32_t type; char id[PE_IMP_ID_MAX], name[PE_IMP_NAME_MAX]; void *obj; int storage; } Item;
struct PeImpSink { Item item[MAX_ITEMS]; int items, objects, index_only; };

static unsigned schema_version(uint32_t type) {
    switch (type) {
    case PE_IMP_MODEL: return PE_IMP_MODEL_VERSION;
    case PE_IMP_SOUND: return PE_IMP_SOUND_VERSION;
    case PE_IMP_SONG: return PE_IMP_SONG_VERSION;
    case PE_IMP_IMAGESET: return PE_IMP_IMAGESET_VERSION;
    case PE_IMP_ANIMATION: return PE_IMP_ANIMATION_VERSION;
    case PE_IMP_ROOMLOGIC: return PE_IMP_ROOMLOGIC_VERSION;
    case PE_IMP_DOORSCENE: return PE_IMP_DOORSCENE_VERSION;
    case PE_IMP_ITEMTABLE: return PE_IMP_ITEMTABLE_VERSION;
    case PE_IMP_MOVIE: return PE_IMP_MOVIE_VERSION;
    case PE_IMP_PICTURES: return PE_IMP_PICTURES_VERSION;
    default: return 0;
    }
}

static unsigned schema_stamp(uint32_t types) {
    if (types == PE_IMP_MODEL || types == PE_IMP_SOUND || types == PE_IMP_SONG || types == PE_IMP_IMAGESET) return schema_version(types);
    unsigned stamp = 0;
    for (uint32_t type = PE_IMP_MODEL; type <= PE_IMP_PICTURES; type <<= 1)
        if (types & type) stamp = (stamp * 31 + type + schema_version(type)) & 0x7fffffff;
    return stamp;
}

static uint32_t stored_type(const char *name) {
    for (uint32_t type = PE_IMP_MODEL; type <= PE_IMP_PICTURES; type <<= 1)
        if (schema_version(type) && !strcmp(name, pe_imp_type_name(type))) return type;
    return 0;
}

static void free_obj(uint32_t type, void *obj) {
    if (!obj) return;
    if (type == PE_IMP_MODEL) pe_imp_model_free(obj);
    if (type == PE_IMP_ANIMATION) pe_imp_animation_free(obj);
    if (type == PE_IMP_MOVIE) { pe_imp_movie_free(obj); return; }
    free(obj);
}

static int local_id_ok(const char *s) {          /* "player/pl01": lower case, at least one '/' */
    int slash = 0;
    if (!*s || *s == '/' || strlen(s) >= PE_IMP_ID_MAX - 17) return 0;
    for (const char *c = s; *c; c++) {
        if (*c == '/') { if (c[1] == '/' || !c[1]) return 0; slash = 1; continue; }
        if (!((*c >= 'a' && *c <= 'z') || (*c >= '0' && *c <= '9') || *c == '_' || *c == '-' || *c == '.' || *c == '$'))
            return 0;
        if (*c == '.' && c[1] == '.') return 0;
    }
    return slash;
}

int pe_imp_sink_indexing(const PeImpSink *s) {
    return s ? s->index_only : 0;
}

int pe_imp_emit(PeImpSink *s, uint32_t type, const char *proposed, const char *name, void *obj) {
    if (!s || s->items == MAX_ITEMS || !proposed || !local_id_ok(proposed) ||
        (!obj && !s->index_only) || !schema_version(type)) {
        free_obj(type, obj);
        return -1;
    }
    Item *it = &s->item[s->items++];
    if (s->index_only) {
        free_obj(type, obj);
        it->obj = NULL;
    } else {
        it->obj = obj;
    }
    it->type = type;
    it->storage = s->objects++;
    snprintf(it->id, sizeof it->id, "%s", proposed);
    snprintf(it->name, sizeof it->name, "%s", name ? name : proposed);
    return 0;
}

int pe_imp_emit_alias(PeImpSink *s, const char *proposed, const char *name) {
    if (!s || !s->items || s->items == MAX_ITEMS || !proposed || !local_id_ok(proposed)) return -1;
    Item *previous = &s->item[s->items - 1];
    Item *alias = &s->item[s->items++];
    alias->type = previous->type;
    alias->storage = previous->storage;
    snprintf(alias->id, sizeof alias->id, "%s", proposed);
    snprintf(alias->name, sizeof alias->name, "%s", name ? name : proposed);
    return 0;
}

static void sink_free(PeImpSink *s) {
    for (int i = 0; i < s->items; i++) free_obj(s->item[i].type, s->item[i].obj);
    s->items = 0;
}

/* ---- atomic file replacement ---- */
static int replace_file(const char *from, const char *to) {
#ifdef _WIN32
    for (int tries = 0; tries < 100; tries++) {
        if (MoveFileExA(from, to, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) return 0;
        Sleep(20);
    }
    return -1;
#else
    return rename(from, to);
#endif
}

static uint32_t str_hash(const char *s) {
    uint32_t h = 2166136261u;
    for (; *s; s++) h = (h ^ (uint8_t)*s) * 16777619u;
    return h;
}

/* ---- disc registry: <root>/<game>/discs.json ---- */
typedef struct { char label[128], file[PE_IMP_PATH_MAX]; } DiscRef;
typedef struct { DiscRef *d; int n, cap; } DiscMap;

static void discmap_free(DiscMap *m) {
    free(m->d);
    memset(m, 0, sizeof *m);
}

static const char *discmap_find(const DiscMap *m, const char *label) {
    if (!m || !label || !*label) return NULL;
    for (int i = 0; i < m->n; i++)
        if (!strcmp(m->d[i].label, label)) return m->d[i].file;
    return NULL;
}

static void discmap_put(DiscMap *m, const char *label, const char *file) {
    if (!label || !*label || !file || !*file) return;
    for (int i = 0; i < m->n; i++)
        if (!strcmp(m->d[i].label, label)) {
            snprintf(m->d[i].file, sizeof m->d[i].file, "%s", file);
            return;
        }
    if (m->n == m->cap) {
        int cap = m->cap ? m->cap * 2 : 8;
        DiscRef *g = realloc(m->d, (size_t)cap * sizeof *g);
        if (!g) return;
        m->d = g, m->cap = cap;
    }
    snprintf(m->d[m->n].label, sizeof m->d[m->n].label, "%s", label);
    snprintf(m->d[m->n].file, sizeof m->d[m->n].file, "%s", file);
    m->n++;
}

static void discmap_load(DiscMap *m, const char *path) {
    memset(m, 0, sizeof *m);
    PjNode *root = pj_load(path, NULL, 0);
    if (!root || root->kind != PJ_OBJECT) { pj_free(root); return; }
    for (const PjNode *x = root->child; x; x = x->next)
        if (x->kind == PJ_STRING && x->key) discmap_put(m, x->key, pj_str(x, ""));
    pj_free(root);
}

static int discmap_save(const DiscMap *m, const char *path) {
    char tmp[PE_IMP_PATH_MAX];
    snprintf(tmp, sizeof tmp, "%s.tmp", path);
    FILE *f = fopen(tmp, "wb");
    if (!f) return -1;
    fputs("{\n", f);
    for (int i = 0; i < m->n; i++) {
        fputs(i ? ",\n " : " ", f);
        pj_write_string(f, m->d[i].label);
        fputs(": ", f);
        pj_write_string(f, m->d[i].file);
    }
    fputs(m->n ? "\n}\n" : "}\n", f);
    if (fclose(f)) return -1;
    return replace_file(tmp, path);
}

/* ---- lightweight scanned-source index: <root>/<game>/sources.json ---- */
typedef struct { char id[PE_IMP_ID_MAX], name[PE_IMP_NAME_MAX], type[16], dir[8]; } SrcItem;
typedef struct {
    char sha[65], platform[16], reader[32];
    uint32_t reader_version, schema;
    SrcItem *items;
    int nitems;
} SrcMeta;
typedef struct { SrcMeta *m; int n, cap; int *hash; int hcap; } SourceIndex;

static void srcidx_free(SourceIndex *si) {
    for (int i = 0; i < si->n; i++) free(si->m[i].items);
    free(si->m), free(si->hash);
    memset(si, 0, sizeof *si);
}

static void srcidx_hash_put(SourceIndex *si, int i) {
    for (uint32_t k = str_hash(si->m[i].sha) & (uint32_t)(si->hcap - 1);; k = (k + 1) & (uint32_t)(si->hcap - 1))
        if (!si->hash[k]) { si->hash[k] = i + 1; return; }
}

static void srcidx_hash_build(SourceIndex *si) {
    int cap = 256;
    while (cap < si->n * 2 + 2) cap *= 2;
    int *h = calloc((size_t)cap, sizeof *h);
    free(si->hash);
    si->hash = h, si->hcap = h ? cap : 0;
    if (h) for (int i = 0; i < si->n; i++) srcidx_hash_put(si, i);
}

static SrcMeta *srcidx_find(SourceIndex *si, const char *sha) {
    if (!si->hash) {
        for (int i = 0; i < si->n; i++) if (!strcmp(si->m[i].sha, sha)) return &si->m[i];
        return NULL;
    }
    for (uint32_t k = str_hash(sha) & (uint32_t)(si->hcap - 1); si->hash[k]; k = (k + 1) & (uint32_t)(si->hcap - 1))
        if (!strcmp(si->m[si->hash[k] - 1].sha, sha)) return &si->m[si->hash[k] - 1];
    return NULL;
}

static SrcMeta *srcidx_upsert(SourceIndex *si, const char *sha) {
    SrcMeta *m = srcidx_find(si, sha);
    if (m) { free(m->items); m->items = NULL; m->nitems = 0; return m; }
    if (si->n == si->cap) {
        int cap = si->cap ? si->cap * 2 : 64;
        SrcMeta *g = realloc(si->m, (size_t)cap * sizeof *g);
        if (!g) return NULL;
        si->m = g, si->cap = cap;
    }
    m = &si->m[si->n++];
    memset(m, 0, sizeof *m);
    snprintf(m->sha, sizeof m->sha, "%s", sha);
    if (!si->hash || si->n * 2 + 2 > si->hcap) srcidx_hash_build(si);
    else srcidx_hash_put(si, si->n - 1);
    return m;
}

static void srcidx_load(SourceIndex *si, const char *path) {
    memset(si, 0, sizeof *si);
    PjNode *root = pj_load(path, NULL, 0);
    if (!root || root->kind != PJ_OBJECT) { pj_free(root); return; }
    for (const PjNode *x = root->child; x; x = x->next) {
        if (!x->key || strlen(x->key) != 64 || x->kind != PJ_OBJECT) continue;
        SrcMeta *m = srcidx_upsert(si, x->key);
        if (!m) break;
        snprintf(m->platform, sizeof m->platform, "%s", pj_str(pj_get(x, "platform"), ""));
        snprintf(m->reader, sizeof m->reader, "%s", pj_str(pj_get(x, "reader"), ""));
        m->reader_version = (uint32_t)pj_int(pj_get(x, "reader_version"), 0);
        m->schema = (uint32_t)pj_int(pj_get(x, "schema"), 0);
        const PjNode *arr = pj_get(x, "items");
        int count = 0;
        for (const PjNode *it = arr && arr->kind == PJ_ARRAY ? arr->child : NULL; it; it = it->next) count++;
        if (count > 0 && (m->items = calloc((size_t)count, sizeof *m->items))) {
            int k = 0;
            for (const PjNode *it = arr->child; it; it = it->next) {
                snprintf(m->items[k].id, sizeof m->items[k].id, "%s", pj_str(pj_get(it, "id"), ""));
                snprintf(m->items[k].name, sizeof m->items[k].name, "%s", pj_str(pj_get(it, "name"), ""));
                snprintf(m->items[k].type, sizeof m->items[k].type, "%s", pj_str(pj_get(it, "type"), ""));
                snprintf(m->items[k].dir, sizeof m->items[k].dir, "%s", pj_str(pj_get(it, "dir"), ""));
                k++;
            }
            m->nitems = k;
        }
    }
    pj_free(root);
}

static int srcidx_save(const SourceIndex *si, const char *path) {
    char tmp[PE_IMP_PATH_MAX];
    snprintf(tmp, sizeof tmp, "%s.tmp", path);
    FILE *f = fopen(tmp, "wb");
    if (!f) return -1;
    fputs("{\n", f);
    for (int i = 0; i < si->n; i++) {
        const SrcMeta *m = &si->m[i];
        fputs(i ? ",\n " : " ", f);
        pj_write_string(f, m->sha);
        fputs(": {\"platform\": ", f), pj_write_string(f, m->platform);
        fputs(", \"reader\": ", f), pj_write_string(f, m->reader);
        fprintf(f, ", \"reader_version\": %u, \"schema\": %u, \"items\": [", m->reader_version, m->schema);
        for (int k = 0; k < m->nitems; k++) {
            fputs(k ? ", {\"id\": " : "{\"id\": ", f), pj_write_string(f, m->items[k].id);
            fputs(", \"name\": ", f), pj_write_string(f, m->items[k].name);
            fputs(", \"type\": ", f), pj_write_string(f, m->items[k].type);
            fputs(", \"dir\": ", f), pj_write_string(f, m->items[k].dir), fputs("}", f);
        }
        fputs("]}", f);
    }
    fputs(si->n ? "\n}\n" : "}\n", f);
    if (fclose(f)) return -1;
    return replace_file(tmp, path);
}

/* ---- the catalog, in memory ---- */
typedef struct { char sha[65], dir[8], platform[16], image[128], path[128], reader[32]; } Source;
typedef struct {
    char id[PE_IMP_ID_MAX], name[PE_IMP_NAME_MAX], type[16], tags[64];
    Source *src;                                  /* srcs of them (up to MAX_SOURCES), grown as noted */
    int srcs, scap;
} Entry;

static Source *src_add(Entry *e) {
    if (e->srcs >= MAX_SOURCES) return NULL;
    if (e->srcs == e->scap) {
        int cap = e->scap ? e->scap * 2 : 2;
        Source *g = realloc(e->src, (size_t)cap * sizeof *g);
        if (!g) return NULL;
        e->src = g, e->scap = cap;
    }
    return &e->src[e->srcs++];
}

typedef struct { Entry *e; int n, cap; int *hash; int hcap; } Catalog;

static void hash_put(Catalog *c, int i) {
    for (uint32_t k = str_hash(c->e[i].id) & (uint32_t)(c->hcap - 1);; k = (k + 1) & (uint32_t)(c->hcap - 1))
        if (!c->hash[k]) { c->hash[k] = i + 1; return; }
}

static void hash_build(Catalog *c) {
    int cap = 1024;
    while (cap < c->n * 2 + 2) cap *= 2;
    int *h = calloc((size_t)cap, sizeof *h);
    free(c->hash);
    c->hash = h, c->hcap = h ? cap : 0;
    if (h) for (int i = 0; i < c->n; i++) hash_put(c, i);
}

static Entry *cat_find(Catalog *c, const char *id) {
    if (!c->hash) {
        for (int i = 0; i < c->n; i++) if (!strcmp(c->e[i].id, id)) return &c->e[i];
        return NULL;
    }
    for (uint32_t k = str_hash(id) & (uint32_t)(c->hcap - 1); c->hash[k]; k = (k + 1) & (uint32_t)(c->hcap - 1))
        if (!strcmp(c->e[c->hash[k] - 1].id, id)) return &c->e[c->hash[k] - 1];
    return NULL;
}

static void cat_free(Catalog *c) {
    for (int i = 0; i < c->n; i++) free(c->e[i].src);
    free(c->e), free(c->hash);
    memset(c, 0, sizeof *c);
}

static void cat_sort(Catalog *c);

static Entry *cat_add(Catalog *c, const char *id) {
    Entry *e = cat_find(c, id);
    if (e) return e;
    if (c->n >= MAX_ENTRIES) return NULL;
    if (c->n == c->cap) {
        int cap = c->cap ? c->cap * 2 : 64;
        Entry *g = realloc(c->e, (size_t)cap * sizeof *g);
        if (!g) return NULL;
        c->e = g, c->cap = cap;
    }
    e = &c->e[c->n++];
    memset(e, 0, sizeof *e);
    snprintf(e->id, sizeof e->id, "%s", id);
    if (!c->hash || c->n * 2 + 2 > c->hcap) hash_build(c);
    else hash_put(c, c->n - 1);
    return e;
}

static void cat_load(Catalog *c, const char *path) {
    memset(c, 0, sizeof *c);
    PjNode *root = pj_load(path, NULL, 0);
    if (!root || root->kind != PJ_OBJECT) { pj_free(root); return; }
    for (const PjNode *x = root->child; x; x = x->next) {
        Entry *e = cat_add(c, x->key);
        if (!e) break;
        snprintf(e->name, sizeof e->name, "%s", pj_str(pj_get(x, "name"), ""));
        snprintf(e->type, sizeof e->type, "%s", pj_str(pj_get(x, "type"), ""));
        snprintf(e->tags, sizeof e->tags, "%s", pj_str(pj_get(x, "tags"), ""));
        const PjNode *ss = pj_get(x, "sources");
        for (int i = 0; i < MAX_SOURCES && pj_at(ss, i); i++) {
            const PjNode *s = pj_at(ss, i);
            Source *d = src_add(e);
            if (!d) break;
            snprintf(d->sha, sizeof d->sha, "%s", pj_str(pj_get(s, "sha256"), ""));
            snprintf(d->dir, sizeof d->dir, "%s", pj_str(pj_get(s, "item"), ""));
            snprintf(d->platform, sizeof d->platform, "%s", pj_str(pj_get(s, "platform"), ""));
            snprintf(d->image, sizeof d->image, "%s", pj_str(pj_get(s, "image"), ""));
            snprintf(d->path, sizeof d->path, "%s", pj_str(pj_get(s, "path"), ""));
            snprintf(d->reader, sizeof d->reader, "%s", pj_str(pj_get(s, "reader"), ""));
        }
    }
    pj_free(root);
}

static int plat_rank(const char *p) { return !strcmp(p, "ps1") ? 0 : !strcmp(p, "pc") ? 1 : 2; }

static int src_cmp(const void *a, const void *b) {
    const Source *x = a, *y = b;
    int r = plat_rank(x->platform) - plat_rank(y->platform);
    if (!r) r = strcmp(x->image, y->image);
    if (!r) r = strcmp(x->path, y->path);
    if (!r) r = strcmp(x->dir, y->dir);
    return r;
}

static int entry_cmp(const void *a, const void *b) { return strcmp(((const Entry *)a)->id, ((const Entry *)b)->id); }

static void cat_sort(Catalog *c) {
    qsort(c->e, (size_t)c->n, sizeof *c->e, entry_cmp);
    if (c->hash) hash_build(c);
}

static volatile unsigned s_catalog_saves;

static int cat_save(Catalog *c, const char *path) {
    char tmp[PE_IMP_PATH_MAX];
    snprintf(tmp, sizeof tmp, "%s.tmp", path);
    FILE *f = fopen(tmp, "wb");
    if (!f) return -1;
    cat_sort(c);
    fputs("{\n", f);
    int first = 1;
    for (int i = 0; i < c->n; i++) {
        Entry *e = &c->e[i];
        if (!e->srcs) continue;
        fputs(first ? "" : ",\n", f), first = 0;
        qsort(e->src, (size_t)e->srcs, sizeof *e->src, src_cmp);
        fputs(" ", f), pj_write_string(f, e->id), fputs(": {\"name\": ", f), pj_write_string(f, e->name);
        fputs(", \"type\": ", f), pj_write_string(f, e->type), fputs(", \"tags\": ", f), pj_write_string(f, e->tags);
        fputs(", \"sources\": [", f);
        for (int s = 0; s < e->srcs; s++) {
            Source *d = &e->src[s];
            fputs(s ? ", {\"sha256\": " : "{\"sha256\": ", f), pj_write_string(f, d->sha);
            fputs(", \"item\": ", f), pj_write_string(f, d->dir);
            fputs(", \"platform\": ", f), pj_write_string(f, d->platform);
            fputs(", \"image\": ", f), pj_write_string(f, d->image);
            fputs(", \"path\": ", f), pj_write_string(f, d->path);
            if (d->reader[0]) fputs(", \"reader\": ", f), pj_write_string(f, d->reader);
            fputs("}", f);
        }
        fputs("]}", f);
    }
    fputs(first ? "}\n" : "\n}\n", f);
    if (fclose(f)) return -1;
    if (replace_file(tmp, path)) return -1;
    s_catalog_saves++;
    return 0;
}

static void cat_note(Catalog *c, const char *game, const char *proposed, const char *name, uint32_t type,
                     const char *tags, const Source *src) {
    const char *local = proposed, *nm = name;
    pe_imp_rename(game, proposed, &local, &nm);
    if (!local_id_ok(local)) local = proposed;
    char id[PE_IMP_ID_MAX];
    snprintf(id, sizeof id, "%s:%s", game, local);
    Entry *e = cat_add(c, id);
    if (!e) return;
    snprintf(e->name, sizeof e->name, "%s", nm);
    snprintf(e->type, sizeof e->type, "%s", pe_imp_type_name(type));
    snprintf(e->tags, sizeof e->tags, "%s", tags ? tags : "");
    for (int s = 0; s < e->srcs; s++)
        if (!strcmp(e->src[s].sha, src->sha) && !strcmp(e->src[s].dir, src->dir)) { e->src[s] = *src; return; }
    Source *d = src_add(e);
    if (d) *d = *src;
}

/* ---- reading one file (and optional companion) from an open PeImpDisc* ---- */
static int read_disc_inputs(PeImpDisc *d, int i, const PeImpReader *rd,
                            uint8_t **data_out, uint32_t *size_out,
                            uint8_t **comp_out, uint32_t *comp_size_out,
                            char *why, size_t n) {
    const char *path = pe_imp_disc_name(d, i);
    uint8_t *data = NULL, *companion = NULL;
    uint32_t size = 0, companion_size = 0;
    int read_error;

    *data_out = *comp_out = NULL;
    *size_out = *comp_size_out = 0;

    if (rd->xa == PE_IMP_XA_BOTH)
        read_error = pe_imp_disc_str(d, i, &data, &size, &companion, &companion_size, why, n);
    else if (rd->xa == PE_IMP_XA_INDEXED)
        read_error = pe_imp_disc_xa_indexed(d, i, &data, &size, why, n);
    else if (rd->xa == 1)
        read_error = pe_imp_disc_xa(d, i, &data, &size, why, n);
    else
        read_error = pe_imp_disc_read(d, i, &data, &size, why, n);
    if (read_error) return -1;

    if (rd->xa != PE_IMP_XA_BOTH && rd->find_companion) {
        int index = rd->find_companion(d, path);
        if (index >= 0 && pe_imp_disc_read(d, index, &companion, &companion_size, why, n)) {
            free(data);
            return -1;
        }
    } else if (rd->xa != PE_IMP_XA_BOTH && rd->companion) {
        char sibling[PE_IMP_PATH_MAX];
        const char *name = rd->companion;
        if (name[0] == '.') {
            const char *dot = strrchr(path, '.');
            const char *slash = strrchr(path, '/');
            if (!dot || (slash && dot < slash) ||
                snprintf(sibling, sizeof sibling, "%.*s%s", (int)(dot - path), path, name) >= (int)sizeof sibling)
                sibling[0] = 0;
            name = sibling;
        }
        int index = pe_imp_disc_find(d, name);
        if (index < 0 || pe_imp_disc_size(d, index) == 0 ||
            pe_imp_disc_read(d, index, &companion, &companion_size, why, n)) {
            if (why && n) snprintf(why, n, "can't read companion %s", name);
            free(data);
            return -1;
        }
    }
    *data_out = data, *size_out = size;
    *comp_out = companion, *comp_size_out = companion_size;
    return 0;
}

/* ---- indexing a disc image (no bulk asset extraction to disk) ---- */
static void note_meta_items(Catalog *c, const PeImpReader *rd, const char *image, const char *path,
                            const SrcMeta *m) {
    for (int i = 0; i < m->nitems; i++) {
        uint32_t type = stored_type(m->items[i].type);
        if (!type || !(rd->produces & type) || !local_id_ok(m->items[i].id)) continue;
        Source src = {{0}};
        snprintf(src.sha, sizeof src.sha, "%s", m->sha);
        snprintf(src.dir, sizeof src.dir, "%s", m->items[i].dir);
        snprintf(src.platform, sizeof src.platform, "%s", rd->platform);
        snprintf(src.image, sizeof src.image, "%s", image);
        snprintf(src.path, sizeof src.path, "%s", path);
        snprintf(src.reader, sizeof src.reader, "%s", rd->format);
        cat_note(c, rd->game, m->items[i].id, m->items[i].name, type, rd->tags, &src);
    }
}

static int srcidx_cache_match(const SourceIndex *si, const PeImpReader *rd, const char *sha) {
    const SrcMeta *m = srcidx_find((SourceIndex *)si, sha);
    return m && !strcmp(m->reader, rd->format) && !strcmp(m->platform, rd->platform) &&
           m->reader_version == rd->version && m->schema == schema_stamp(rd->produces);
}

static int index_cached_hit(Catalog *c, SourceIndex *si, const PeImpReader *rd, const char *image,
                            const char *path, const char *sha) {
    SrcMeta *m = srcidx_find(si, sha);
    if (!m || strcmp(m->reader, rd->format) != 0 || strcmp(m->platform, rd->platform) != 0 ||
        m->reader_version != rd->version || m->schema != schema_stamp(rd->produces))
        return 0;
    note_meta_items(c, rd, image, path, m);
    return 1;
}

typedef struct {
    int xa_mode;
    int failed;
    uint8_t *data;
    uint32_t size;
    char sha[65];
    char why[200];
} ScanFileCache;

static int reader_for(const char *game, const char *path) {
    for (int r = 0; r < pe_imp_readers(); r++) {
        const PeImpReader *rd = pe_imp_reader(r);
        if ((!game || !strcmp(rd->game, game)) && pe_imp_match(rd->match, path)) return r;
    }
    return -1;
}

static const PeImpReader *find_reader_by_format(const char *game, const char *platform, const char *format) {
    if (!game || !format || !*format) return NULL;
    for (int r = 0; r < pe_imp_readers(); r++) {
        const PeImpReader *rd = pe_imp_reader(r);
        if (!strcmp(rd->game, game) && !strcmp(rd->format, format) &&
            (!platform || !*platform || !strcmp(rd->platform, platform)))
            return rd;
    }
    return NULL;
}

static const char *pick_game(PeImpDisc *d) {
    const char *best = NULL;
    int best_n = 0;
    for (int r = 0; r < pe_imp_readers(); r++) {
        const char *g = pe_imp_reader(r)->game;
        int seen = 0;
        for (int i = 0; i < r; i++)
            if (!strcmp(g, pe_imp_reader(i)->game)) { seen = 1; break; }
        if (seen) continue;
        int n = 0, ids = pe_imp_disc_id_count(g), have = !ids;
        for (int k = 0; k < ids && !have; k++)
            for (int i = 0; i < pe_imp_disc_files(d) && !have; i++) have = pe_imp_match(pe_imp_disc_id(g, k), pe_imp_disc_name(d, i));
        if (!have) continue;
        for (int i = 0; i < pe_imp_disc_files(d); i++) n += reader_for(g, pe_imp_disc_name(d, i)) >= 0;
        if (n > best_n) best = g, best_n = n;
    }
    return best;
}

typedef enum {
    SCAN_RES_EMPTY = 0,
    SCAN_RES_CACHED,
    SCAN_RES_INDEXED,
    SCAN_RES_REFUSED
} ScanResultKind;

typedef struct {
    ScanResultKind kind;
    int files_read;
    char sha[65];
    char why[200];
    SrcItem *items;
    int nitems;
} ScanReaderResult;

enum { SCAN_JOB_MAX_READERS = 32 };
typedef struct {
    int file_idx;
    int readers[SCAN_JOB_MAX_READERS];
    int nreaders;
} ScanJob;

typedef struct {
    ScanReaderResult *out;
    int count;
} ScanJobResult;

typedef struct {
    const char *image;
    PeImpDisc *main_disc;
    const SourceIndex *readonly_si;
    const ScanJob *jobs;
    ScanJobResult *results;
} ScanParallelCtx;

static int compute_final_sha(const PeImpReader *rd, const char *path, const char primary_sha[65],
                             const char *companion_sha, const uint8_t *companion, uint32_t companion_size,
                             char out_sha[65]) {
    memcpy(out_sha, primary_sha, 65);
    if (rd->read_pair) {
        char pair[192], secondary[65], logical_path[65];
        if (companion_sha && companion_sha[0]) memcpy(secondary, companion_sha, 65);
        else pe_imp_sha256_hex(companion ? companion : (const uint8_t *)"", companion_size, secondary);
        pe_imp_sha256_hex((const uint8_t *)path, strlen(path), logical_path);
        memcpy(pair, out_sha, 64);
        memcpy(pair + 64, secondary, 64);
        memcpy(pair + 128, logical_path, 64);
        pe_imp_sha256_hex((const uint8_t *)pair, sizeof pair, out_sha);
    } else if (rd->path_key) {
        char key[64 + PE_IMP_PATH_MAX];
        memcpy(key, out_sha, 64);
        int len = snprintf(key + 64, sizeof key - 64, "%s/%s/%s", rd->platform, rd->format, path);
        if (len < 0 || (size_t)len >= sizeof key - 64) return -1;
        pe_imp_sha256_hex((const uint8_t *)key, 64 + (size_t)len, out_sha);
    }
    return 0;
}

static int find_companion_index(PeImpDisc *d, const char *path, const PeImpReader *rd,
                                char *missing_name, size_t mn) {
    if (rd->xa == PE_IMP_XA_BOTH) return -2;
    if (rd->find_companion) return rd->find_companion(d, path);
    if (rd->companion) {
        char sibling[PE_IMP_PATH_MAX];
        const char *name = rd->companion;
        if (name[0] == '.') {
            const char *dot = strrchr(path, '.');
            const char *slash = strrchr(path, '/');
            if (!dot || (slash && dot < slash) ||
                snprintf(sibling, sizeof sibling, "%.*s%s", (int)(dot - path), path, name) >= (int)sizeof sibling)
                sibling[0] = 0;
            name = sibling;
        }
        int index = pe_imp_disc_find(d, name);
        if (index < 0 || pe_imp_disc_size(d, index) == 0) {
            if (missing_name && mn) snprintf(missing_name, mn, "%s", name);
            return -3;
        }
        return index;
    }
    return -2;
}

static void run_reader_job(PeImpDisc *d, const SourceIndex *readonly_si, int file_idx,
                           const PeImpReader *rd, ScanFileCache *cache, ScanReaderResult *res) {
    const char *path = pe_imp_disc_name(d, file_idx);
    char why[200] = "";

    /* Fast path for STR movies: probe at most 64 sectors. */
    if (rd->produces == PE_IMP_MOVIE && rd->xa == PE_IMP_XA_BOTH) {
        int has_video = 0;
        char sha[65] = "";
        if (pe_imp_disc_probe_str(d, file_idx, &has_video, sha, why, sizeof why)) {
            res->kind = SCAN_RES_REFUSED;
            snprintf(res->why, sizeof res->why, "%s: %s", path, why);
            return;
        }
        res->files_read = 1;
        if (!has_video) { res->kind = SCAN_RES_EMPTY; return; }
        memcpy(res->sha, sha, sizeof res->sha);
        if (srcidx_cache_match(readonly_si, rd, sha)) {
            res->kind = SCAN_RES_CACHED;
            return;
        }
        const char *base = strrchr(path, '/');
        base = base ? base + 1 : path;
        char stem[32] = "", id[PE_IMP_ID_MAX], name[PE_IMP_NAME_MAX];
        size_t k = 0;
        for (const char *ch = base; *ch && *ch != '.' && k + 1 < sizeof stem; ch++)
            stem[k++] = (char)(*ch >= 'A' && *ch <= 'Z' ? *ch + 32 : *ch);
        stem[k] = 0;
        if (!k) { res->kind = SCAN_RES_EMPTY; return; }
        snprintf(id, sizeof id, "movie/%s", stem);
        snprintf(name, sizeof name, "Movie %.*s",
                 (int)(strchr(base, '.') ? strchr(base, '.') - base : (long)strlen(base)), base);
        if (!local_id_ok(id)) { res->kind = SCAN_RES_EMPTY; return; }
        res->items = calloc(1, sizeof *res->items);
        if (!res->items) {
            res->kind = SCAN_RES_REFUSED;
            snprintf(res->why, sizeof res->why, "%s: out of memory", path);
            return;
        }
        snprintf(res->items[0].id, sizeof res->items[0].id, "%s", id);
        snprintf(res->items[0].name, sizeof res->items[0].name, "%s", name);
        snprintf(res->items[0].type, sizeof res->items[0].type, "%s", pe_imp_type_name(PE_IMP_MOVIE));
        snprintf(res->items[0].dir, sizeof res->items[0].dir, "0");
        res->nitems = 1;
        res->kind = SCAN_RES_INDEXED;
        return;
    }

    /* Non-movie XA_BOTH readers (uncommon): read directly. */
    if (rd->xa == PE_IMP_XA_BOTH) {
        uint8_t *data = NULL, *companion = NULL;
        uint32_t size = 0, companion_size = 0;
        if (read_disc_inputs(d, file_idx, rd, &data, &size, &companion, &companion_size, why, sizeof why)) {
            res->kind = SCAN_RES_REFUSED;
            snprintf(res->why, sizeof res->why, "%s: %s", path, why);
            return;
        }
        res->files_read = companion ? 2 : 1;
        char psha[65], sha[65];
        pe_imp_sha256_hex(data, size, psha);
        if (compute_final_sha(rd, path, psha, NULL, companion, companion_size, sha)) {
            free(companion);
            free(data);
            res->kind = SCAN_RES_REFUSED;
            snprintf(res->why, sizeof res->why, "%s: key too long", path);
            return;
        }
        memcpy(res->sha, sha, sizeof res->sha);
        if (srcidx_cache_match(readonly_si, rd, sha)) {
            free(companion);
            free(data);
            res->kind = SCAN_RES_CACHED;
            return;
        }
        PeImpSink *sink = calloc(1, sizeof *sink);
        if (!sink) {
            free(companion);
            free(data);
            res->kind = SCAN_RES_REFUSED;
            snprintf(res->why, sizeof res->why, "%s: out of memory", path);
            return;
        }
        sink->index_only = 1;
        int rc = rd->read_pair
            ? rd->read_pair(data, size, companion, companion_size, path, sink, why, sizeof why)
            : rd->read(data, size, path, sink, why, sizeof why);
        free(companion);
        free(data);
        if (!rc && sink->items) {
            res->items = calloc((size_t)sink->items, sizeof *res->items);
            if (!res->items) rc = -1, snprintf(why, sizeof why, "out of memory");
            else {
                res->nitems = sink->items;
                for (int i = 0; i < sink->items; i++) {
                    snprintf(res->items[i].id, sizeof res->items[i].id, "%s", sink->item[i].id);
                    snprintf(res->items[i].name, sizeof res->items[i].name, "%s", sink->item[i].name);
                    snprintf(res->items[i].type, sizeof res->items[i].type, "%s", pe_imp_type_name(sink->item[i].type));
                    snprintf(res->items[i].dir, sizeof res->items[i].dir, "%d", sink->item[i].storage);
                }
            }
        }
        sink_free(sink);
        free(sink);
        if (rc) {
            free(res->items);
            res->items = NULL;
            res->nitems = 0;
            res->kind = SCAN_RES_REFUSED;
            snprintf(res->why, sizeof res->why, "%s: %s", path, why[0] ? why : "index failed");
        } else {
            res->kind = SCAN_RES_INDEXED;
        }
        return;
    }

    /* Fast O(1) fingerprint check for large files (>256 KB, e.g. raw XA voices / large BSS):
     * on warm re-scans, this hits SourceIndex without reading multi-megabyte files at all. */
    char fp_sha[65] = "";
    int fp_rc = pe_imp_disc_fingerprint(d, file_idx, rd->xa, fp_sha, why, sizeof why);
    if (fp_rc < 0) {
        res->kind = SCAN_RES_REFUSED;
        snprintf(res->why, sizeof res->why, "%s: %s", path, why);
        return;
    }
    if (fp_rc == 1 && !rd->read_pair) {
        char sha[65];
        if (!compute_final_sha(rd, path, fp_sha, NULL, NULL, 0, sha) &&
            srcidx_cache_match(readonly_si, rd, sha)) {
            memcpy(res->sha, sha, sizeof res->sha);
            res->files_read = 1;
            res->kind = SCAN_RES_CACHED;
            return;
        }
    }

    /* Load primary file once per (file_idx, xa_mode) across all matching readers. */
    if (cache->xa_mode != rd->xa) {
        free(cache->data);
        cache->data = NULL;
        cache->size = 0;
        cache->sha[0] = 0;
        cache->why[0] = 0;
        cache->failed = 0;
        cache->xa_mode = rd->xa;
        int read_error;
        if (rd->xa == PE_IMP_XA_INDEXED)
            read_error = pe_imp_disc_xa_indexed(d, file_idx, &cache->data, &cache->size, cache->why, sizeof cache->why);
        else if (rd->xa == 1)
            read_error = pe_imp_disc_xa(d, file_idx, &cache->data, &cache->size, cache->why, sizeof cache->why);
        else
            read_error = pe_imp_disc_read(d, file_idx, &cache->data, &cache->size, cache->why, sizeof cache->why);
        if (read_error) {
            cache->failed = 1;
        } else {
            if (fp_rc == 1) memcpy(cache->sha, fp_sha, sizeof cache->sha);
            else pe_imp_sha256_hex(cache->data, cache->size, cache->sha);
            res->files_read++;
        }
    }
    if (cache->failed) {
        res->kind = SCAN_RES_REFUSED;
        snprintf(res->why, sizeof res->why, "%s: %s", path, cache->why);
        return;
    }

    /* Companion handling: check fast fingerprint on large companions too. */
    uint8_t *companion = NULL;
    uint32_t companion_size = 0;
    char comp_fp_sha[65] = "";
    char missing_comp[PE_IMP_PATH_MAX] = "";
    int comp_idx = find_companion_index(d, path, rd, missing_comp, sizeof missing_comp);
    if (comp_idx == -3) {
        res->kind = SCAN_RES_REFUSED;
        snprintf(res->why, sizeof res->why, "%s: can't read companion %s", path, missing_comp);
        return;
    }
    if (comp_idx >= 0) {
        int cfp = pe_imp_disc_fingerprint(d, comp_idx, 0, comp_fp_sha, why, sizeof why);
        if (cfp < 0) {
            res->kind = SCAN_RES_REFUSED;
            snprintf(res->why, sizeof res->why, "%s: %s", path, why);
            return;
        }
        if (cfp == 1 && rd->read_pair) {
            char sha[65];
            if (!compute_final_sha(rd, path, cache->sha, comp_fp_sha, NULL, 0, sha) &&
                srcidx_cache_match(readonly_si, rd, sha)) {
                memcpy(res->sha, sha, sizeof res->sha);
                res->files_read++;
                res->kind = SCAN_RES_CACHED;
                return;
            }
        }
        if (pe_imp_disc_read(d, comp_idx, &companion, &companion_size, why, sizeof why)) {
            res->kind = SCAN_RES_REFUSED;
            snprintf(res->why, sizeof res->why, "%s: %s", path, why);
            return;
        }
        res->files_read++;
    }

    char sha[65];
    if (compute_final_sha(rd, path, cache->sha, comp_fp_sha[0] ? comp_fp_sha : NULL,
                          companion, companion_size, sha)) {
        free(companion);
        res->kind = SCAN_RES_REFUSED;
        snprintf(res->why, sizeof res->why, "%s: key too long", path);
        return;
    }
    memcpy(res->sha, sha, sizeof res->sha);
    if (srcidx_cache_match(readonly_si, rd, sha)) {
        free(companion);
        res->kind = SCAN_RES_CACHED;
        return;
    }

    PeImpSink *sink = calloc(1, sizeof *sink);
    if (!sink) {
        free(companion);
        res->kind = SCAN_RES_REFUSED;
        snprintf(res->why, sizeof res->why, "%s: out of memory", path);
        return;
    }
    sink->index_only = 1;
    int rc = rd->read_pair
        ? rd->read_pair(cache->data, cache->size, companion, companion_size, path, sink, why, sizeof why)
        : rd->read(cache->data, cache->size, path, sink, why, sizeof why);
    free(companion);
    if (!rc && sink->items) {
        res->items = calloc((size_t)sink->items, sizeof *res->items);
        if (!res->items) rc = -1, snprintf(why, sizeof why, "out of memory");
        else {
            res->nitems = sink->items;
            for (int i = 0; i < sink->items; i++) {
                snprintf(res->items[i].id, sizeof res->items[i].id, "%s", sink->item[i].id);
                snprintf(res->items[i].name, sizeof res->items[i].name, "%s", sink->item[i].name);
                snprintf(res->items[i].type, sizeof res->items[i].type, "%s", pe_imp_type_name(sink->item[i].type));
                snprintf(res->items[i].dir, sizeof res->items[i].dir, "%d", sink->item[i].storage);
            }
        }
    }
    sink_free(sink);
    free(sink);
    if (rc) {
        free(res->items);
        res->items = NULL;
        res->nitems = 0;
        res->kind = SCAN_RES_REFUSED;
        snprintf(res->why, sizeof res->why, "%s: %s", path, why[0] ? why : "index failed");
    } else {
        res->kind = SCAN_RES_INDEXED;
    }
}

static void *scan_worker_init(int worker_id, void *shared_ctx) {
    ScanParallelCtx *ctx = (ScanParallelCtx *)shared_ctx;
    if (worker_id == 0) return ctx->main_disc;
    return pe_imp_disc_open(ctx->image, NULL, 0);
}

static void scan_worker_free(int worker_id, void *worker_ctx, void *shared_ctx) {
    (void)shared_ctx;
    if (worker_id != 0 && worker_ctx) pe_imp_disc_close((PeImpDisc *)worker_ctx);
}

static void scan_worker_run(int worker_id, int job_index, void *worker_ctx, void *shared_ctx) {
    (void)worker_id;
    ScanParallelCtx *ctx = (ScanParallelCtx *)shared_ctx;
    const ScanJob *job = &ctx->jobs[job_index];
    ScanJobResult *jr = &ctx->results[job_index];
    PeImpDisc *d = (PeImpDisc *)worker_ctx;
    jr->out = calloc((size_t)job->nreaders, sizeof *jr->out);
    jr->count = jr->out ? job->nreaders : 0;
    if (!jr->out) return;
    if (!d) {
        for (int k = 0; k < job->nreaders; k++) {
            jr->out[k].kind = SCAN_RES_REFUSED;
            snprintf(jr->out[k].why, sizeof jr->out[k].why, "worker could not open disc image");
        }
        return;
    }
    ScanFileCache cache = {.xa_mode = -1};
    for (int k = 0; k < job->nreaders; k++)
        run_reader_job(d, ctx->readonly_si, job->file_idx, pe_imp_reader(job->readers[k]), &cache, &jr->out[k]);
    free(cache.data);
}

static int scan_disc(const char *root, const char *image, const char *game, const char *selected, PeImpScan *out) {
    memset(out, 0, sizeof *out);
    char why[200] = "";
    PeImpDisc *d = pe_imp_disc_open(image, why, sizeof why);
    if (!d) { snprintf(out->last_error, sizeof out->last_error, "%s", why); return -1; }
    if (!game) game = pick_game(d);
    if (!game) {
        snprintf(out->last_error, sizeof out->last_error, "%s: no reader recognises this disc", pe_imp_disc_label(d));
        pe_imp_disc_close(d);
        return -1;
    }
    if (selected && strcmp(game, selected)) {
        pe_imp_disc_close(d);
        return 1;
    }
    snprintf(out->game, sizeof out->game, "%s", game);
    char cat_path[PE_IMP_PATH_MAX], discs_path[PE_IMP_PATH_MAX], src_path[PE_IMP_PATH_MAX], gdir[PE_IMP_PATH_MAX];
    snprintf(gdir, sizeof gdir, "%s/%s", root, game);
    snprintf(cat_path, sizeof cat_path, "%s/catalog.json", gdir);
    snprintf(discs_path, sizeof discs_path, "%s/discs.json", gdir);
    snprintf(src_path, sizeof src_path, "%s/sources.json", gdir);
    if (pe_imp_mkdirs(gdir)) {
        snprintf(out->last_error, sizeof out->last_error, "can't create %s", gdir);
        pe_imp_disc_close(d);
        return -1;
    }

    struct stat cat_st;
    const int have_catalog = stat(cat_path, &cat_st) == 0;

    Catalog cat;
    DiscMap dm;
    SourceIndex si;
    cat_load(&cat, cat_path);
    discmap_load(&dm, discs_path);
    if (have_catalog) srcidx_load(&si, src_path);
    else memset(&si, 0, sizeof si);

    const char *label = pe_imp_disc_label(d);
    discmap_put(&dm, label, image);
    for (int k = 0; k < cat.n; k++) {
        Entry *e = &cat.e[k];
        int kept = 0;
        for (int s = 0; s < e->srcs; s++)
            if (strcmp(e->src[s].image, label)) e->src[kept++] = e->src[s];
        e->srcs = kept;
    }

    /* Phase 1 (main thread): collect all matching (file_idx, readers[]) jobs. */
    const int nfiles = pe_imp_disc_files(d);
    ScanJob *jobs = nfiles > 0 ? calloc((size_t)nfiles, sizeof *jobs) : NULL;
    int njobs = 0;
    for (int i = 0; jobs && i < nfiles; i++) {
        const char *path = pe_imp_disc_name(d, i);
        ScanJob job = {.file_idx = i};
        for (int r = 0; r < pe_imp_readers() && job.nreaders < SCAN_JOB_MAX_READERS; r++) {
            const PeImpReader *rd = pe_imp_reader(r);
            if ((!game || !strcmp(rd->game, game)) && pe_imp_match(rd->match, path))
                job.readers[job.nreaders++] = r;
        }
        if (job.nreaders > 0) jobs[njobs++] = job;
    }

    /* Phase 2 (parallel workers): each worker uses its own PeImpDisc* and writes only to results[j]. */
    ScanJobResult *results = njobs > 0 ? calloc((size_t)njobs, sizeof *results) : NULL;
    if (jobs && results && njobs > 0) {
        ScanParallelCtx pctx = {
            .image = image,
            .main_disc = d,
            .readonly_si = &si,
            .jobs = jobs,
            .results = results
        };
        pe_imp_parallel_for(njobs, 0, scan_worker_init, scan_worker_run, scan_worker_free, &pctx);

        /* Phase 3 (main thread): deterministic sequential merge in exact disc+reader order. */
        for (int j = 0; j < njobs; j++) {
            const ScanJob *job = &jobs[j];
            const char *path = pe_imp_disc_name(d, job->file_idx);
            ScanJobResult *jr = &results[j];
            for (int k = 0; k < jr->count; k++) {
                const PeImpReader *rd = pe_imp_reader(job->readers[k]);
                ScanReaderResult *res = &jr->out[k];
                out->files_read += res->files_read;
                if (res->kind == SCAN_RES_REFUSED) {
                    out->refused++;
                    snprintf(out->last_error, sizeof out->last_error, "%s", res->why);
                } else if (res->kind == SCAN_RES_CACHED) {
                    if (index_cached_hit(&cat, &si, rd, label, path, res->sha)) out->skipped++;
                } else if (res->kind == SCAN_RES_INDEXED) {
                    if (index_cached_hit(&cat, &si, rd, label, path, res->sha)) {
                        out->skipped++;
                        free(res->items);
                        res->items = NULL;
                    } else {
                        SrcMeta *m = srcidx_upsert(&si, res->sha);
                        if (!m) {
                            out->refused++;
                            snprintf(out->last_error, sizeof out->last_error, "%s: out of memory", path);
                            free(res->items);
                            res->items = NULL;
                        } else {
                            snprintf(m->platform, sizeof m->platform, "%s", rd->platform);
                            snprintf(m->reader, sizeof m->reader, "%s", rd->format);
                            m->reader_version = rd->version;
                            m->schema = schema_stamp(rd->produces);
                            m->nitems = res->nitems;
                            m->items = res->items;
                            res->items = NULL;
                            note_meta_items(&cat, rd, label, path, m);
                            out->items += m->nitems;
                        }
                    }
                }
                free(res->items);
            }
            free(jr->out);
        }
    }
    free(results);
    free(jobs);

    int rc = discmap_save(&dm, discs_path);
    if (!rc) rc = srcidx_save(&si, src_path);
    if (!rc) rc = cat_save(&cat, cat_path);
    srcidx_free(&si);
    discmap_free(&dm);
    cat_free(&cat);
    pe_imp_disc_close(d);
    if (rc) snprintf(out->last_error, sizeof out->last_error, "can't write %s", cat_path);
    return rc;
}

int pe_imp_scan(const char *root, const char *image, const char *game, PeImpScan *out) {
    return scan_disc(root, image, game, NULL, out);
}

int pe_imp_scan_selected(const char *root, const char *image, const char *game, PeImpScan *out) {
    return scan_disc(root, image, NULL, game, out);
}

int pe_imp_catalog_assets(const char *root, const char *game, PeImpAsset **out) {
    char path[PE_IMP_PATH_MAX];
    *out = NULL;
    snprintf(path, sizeof path, "%s/%s/catalog.json", root, game);
    Catalog cat;
    cat_load(&cat, path);
    PeImpAsset *a = calloc((size_t)(cat.n ? cat.n : 1), sizeof *a);
    if (!a) { cat_free(&cat); return -1; }
    cat_sort(&cat);
    for (int i = 0; i < cat.n; i++) {
        Entry *e = &cat.e[i];
        qsort(e->src, (size_t)e->srcs, sizeof *e->src, src_cmp);
        snprintf(a[i].id, sizeof a[i].id, "%s", e->id);
        snprintf(a[i].name, sizeof a[i].name, "%s", e->name);
        snprintf(a[i].type, sizeof a[i].type, "%s", e->type);
        snprintf(a[i].tags, sizeof a[i].tags, "%s", e->tags);
        if (e->srcs) {
            snprintf(a[i].sha256, sizeof a[i].sha256, "%s", e->src[0].sha);
            snprintf(a[i].platform, sizeof a[i].platform, "%s", e->src[0].platform);
            snprintf(a[i].path, sizeof a[i].path, "%s", e->src[0].path);
        }
    }
    int n = cat.n;
    cat_free(&cat);
    *out = a;
    return n;
}

/* ---- per-thread catalog, disc-map, and bounded hot-file raw cache ---- */
typedef struct {
    char disc_file[PE_IMP_PATH_MAX];
    char iso_path[128];
    char reader[32];
    unsigned saves;
    uint64_t tick;
    uint8_t *data, *comp;
    uint32_t size, comp_size;
} RawSlot;

static _Thread_local struct {
    char path[PE_IMP_PATH_MAX];
    long long size, mtime;
    long long dsize, dmtime;
    unsigned saves;
    int kept;
    Catalog cat;
    DiscMap discs;
    RawSlot raw[RAW_CACHE_SLOTS];
    uint64_t raw_tick;
} s_cached;

static void raw_slot_clear(RawSlot *r) {
    free(r->data);
    free(r->comp);
    memset(r, 0, sizeof *r);
}

static void raw_cache_clear(void) {
    for (int i = 0; i < RAW_CACHE_SLOTS; i++) raw_slot_clear(&s_cached.raw[i]);
}

static int raw_cache_get(const char *disc_file, const char *iso_path, const char *reader,
                         const uint8_t **data, uint32_t *size,
                         const uint8_t **comp, uint32_t *comp_size) {
    for (int i = 0; i < RAW_CACHE_SLOTS; i++) {
        RawSlot *r = &s_cached.raw[i];
        if (r->data && r->saves == s_catalog_saves &&
            !strcmp(r->disc_file, disc_file) && !strcmp(r->iso_path, iso_path) && !strcmp(r->reader, reader)) {
            r->tick = ++s_cached.raw_tick;
            *data = r->data, *size = r->size;
            *comp = r->comp, *comp_size = r->comp_size;
            return 1;
        }
    }
    return 0;
}

static void raw_cache_put(const char *disc_file, const char *iso_path, const char *reader,
                          uint8_t *data, uint32_t size, uint8_t *comp, uint32_t comp_size) {
    int slot = 0;
    for (int i = 0; i < RAW_CACHE_SLOTS; i++) {
        if (!s_cached.raw[i].data) { slot = i; break; }
        if (s_cached.raw[i].tick < s_cached.raw[slot].tick) slot = i;
    }
    raw_slot_clear(&s_cached.raw[slot]);
    snprintf(s_cached.raw[slot].disc_file, sizeof s_cached.raw[slot].disc_file, "%s", disc_file);
    snprintf(s_cached.raw[slot].iso_path, sizeof s_cached.raw[slot].iso_path, "%s", iso_path);
    snprintf(s_cached.raw[slot].reader, sizeof s_cached.raw[slot].reader, "%s", reader);
    s_cached.raw[slot].saves = s_catalog_saves;
    s_cached.raw[slot].tick = ++s_cached.raw_tick;
    s_cached.raw[slot].data = data, s_cached.raw[slot].size = size;
    s_cached.raw[slot].comp = comp, s_cached.raw[slot].comp_size = comp_size;
}

static Catalog *catalog_cached(const char *root, const char *game, char cat_path[PE_IMP_PATH_MAX]) {
    char discs_path[PE_IMP_PATH_MAX];
    struct stat st, dst;
    snprintf(cat_path, PE_IMP_PATH_MAX, "%s/%s/catalog.json", root, game);
    snprintf(discs_path, sizeof discs_path, "%s/%s/discs.json", root, game);
    const int found = !stat(cat_path, &st), dfound = !stat(discs_path, &dst);
    const long long size = found ? (long long)st.st_size : -1, mtime = found ? (long long)st.st_mtime : -1;
    const long long dsize = dfound ? (long long)dst.st_size : -1, dmtime = dfound ? (long long)dst.st_mtime : -1;
    if (s_cached.kept && !strcmp(s_cached.path, cat_path) &&
        s_cached.size == size && s_cached.mtime == mtime &&
        s_cached.dsize == dsize && s_cached.dmtime == dmtime &&
        s_cached.saves == s_catalog_saves)
        return &s_cached.cat;
    cat_free(&s_cached.cat);
    discmap_free(&s_cached.discs);
    raw_cache_clear();
    cat_load(&s_cached.cat, cat_path);
    discmap_load(&s_cached.discs, discs_path);
    snprintf(s_cached.path, sizeof s_cached.path, "%s", cat_path);
    s_cached.size = size, s_cached.mtime = mtime;
    s_cached.dsize = dsize, s_cached.dmtime = dmtime;
    s_cached.saves = s_catalog_saves, s_cached.kept = 1;
    return &s_cached.cat;
}

void pe_imp_catalog_release(void) {
    cat_free(&s_cached.cat);
    discmap_free(&s_cached.discs);
    raw_cache_clear();
    s_cached.kept = 0;
    pe_imp_disc_pool_release();
}

/* ---- on-demand disc decoding & legacy extracted-folder fallback ---- */
static int decode_from_disc(const char *game, const Source *src, uint32_t expected_type,
                            void **obj_out, char *why, size_t n) {
    *obj_out = NULL;
    if (!src->reader[0] || !src->image[0] || !src->path[0]) return -1;
    const char *disc_file = discmap_find(&s_cached.discs, src->image);
    if (!disc_file) return -1;
    const PeImpReader *rd = find_reader_by_format(game, src->platform, src->reader);
    if (!rd) {
        if (why && n) snprintf(why, n, "reader %s/%s not registered", game, src->reader);
        return -1;
    }

    const uint8_t *data_view = NULL, *comp_view = NULL;
    uint8_t *owned_data = NULL, *owned_comp = NULL;
    uint32_t size = 0, comp_size = 0;

    if (!raw_cache_get(disc_file, src->path, src->reader, &data_view, &size, &comp_view, &comp_size)) {
        PeImpDisc *d = pe_imp_disc_pool_get(disc_file, s_catalog_saves, why, n);
        if (!d) return -1;
        int file_idx = pe_imp_disc_find(d, src->path);
        if (file_idx < 0) {
            if (why && n) snprintf(why, n, "%s not found on %s", src->path, src->image);
            return -1;
        }
        if (read_disc_inputs(d, file_idx, rd, &owned_data, &size, &owned_comp, &comp_size, why, n))
            return -1;
        if (owned_data && (uint64_t)size + comp_size <= RAW_CACHE_MAX_BYTES) {
            raw_cache_put(disc_file, src->path, src->reader, owned_data, size, owned_comp, comp_size);
            data_view = owned_data, comp_view = owned_comp;
            owned_data = owned_comp = NULL;
        } else {
            data_view = owned_data, comp_view = owned_comp;
        }
    }

    PeImpSink *sink = calloc(1, sizeof *sink);
    if (!sink) { free(owned_data); free(owned_comp); return -1; }
    int rc = rd->read_pair
        ? rd->read_pair(data_view, size, comp_view, comp_size, src->path, sink, why, n)
        : rd->read(data_view, size, src->path, sink, why, n);
    free(owned_data);
    free(owned_comp);

    int target = atoi(src->dir);
    if (!rc) {
        rc = -1;
        for (int i = 0; i < sink->items; i++) {
            if (sink->item[i].storage == target && sink->item[i].type == expected_type && sink->item[i].obj) {
                *obj_out = sink->item[i].obj;
                sink->item[i].obj = NULL;
                rc = 0;
                break;
            }
        }
        if (rc && why && n) snprintf(why, n, "%s item %s not emitted by %s", src->path, src->dir, src->reader);
    }
    sink_free(sink);
    free(sink);
    return rc;
}

static int load_legacy_folder(const char *root, const char *game, const Source *src,
                              uint32_t type, void **obj_out, char *why, size_t n) {
    char folder[PE_IMP_PATH_MAX];
    *obj_out = NULL;
    if (strlen(src->sha) != 64 || strspn(src->sha, "0123456789abcdef") != 64 ||
        !*src->dir || strspn(src->dir, "0123456789") != strlen(src->dir) ||
        snprintf(folder, sizeof folder, "%s/%s/%s/%s", root, game, src->sha, src->dir) >= (int)sizeof folder) {
        if (why && n) snprintf(why, n, "invalid catalog location");
        return -1;
    }
    switch (type) {
    case PE_IMP_MODEL: {
        PeImpModel *m = calloc(1, sizeof *m);
        if (!m) return -1;
        if (pe_imp_model_load(folder, m, why, n)) { free(m); return -1; }
        *obj_out = m;
        return 0;
    }
    case PE_IMP_ANIMATION: {
        PeImpAnimation *a = calloc(1, sizeof *a);
        if (!a) return -1;
        if (pe_imp_animation_load(folder, a, why, n)) { free(a); return -1; }
        *obj_out = a;
        return 0;
    }
    case PE_IMP_SOUND: return pe_imp_sound_load(folder, (PeImpSound **)obj_out, why, n);
    case PE_IMP_SONG: return pe_imp_song_load(folder, (PeImpSong **)obj_out, why, n);
    case PE_IMP_IMAGESET: return pe_imp_imageset_load(folder, (PeImpImageSet **)obj_out, why, n);
    case PE_IMP_ROOMLOGIC: return pe_imp_logic_load(folder, (PeImpRoomLogic **)obj_out, why, n);
    case PE_IMP_DOORSCENE: return pe_imp_door_load(folder, (PeImpRoomLogic **)obj_out, why, n);
    case PE_IMP_ITEMTABLE: return pe_imp_items_load(folder, (PeImpRoomLogic **)obj_out, why, n);
    case PE_IMP_MOVIE: return pe_imp_movie_load(folder, (PeImpMovie **)obj_out, why, n);
    case PE_IMP_PICTURES: return pe_imp_pictures_load(folder, (PeImpRoomLogic **)obj_out, why, n);
    default: return -1;
    }
}

static int catalog_load_obj(const char *root, const char *asset_id, uint32_t type,
                            void **obj_out, char *why, size_t n) {
    char game[16] = "", cat_path[PE_IMP_PATH_MAX];
    const char *colon = strchr(asset_id, ':');
    *obj_out = NULL;
    if (!colon || colon == asset_id || (size_t)(colon - asset_id) >= sizeof game) {
        if (why && n) snprintf(why, n, "%s is not a <game>:<id> asset ID", asset_id);
        return -1;
    }
    memcpy(game, asset_id, (size_t)(colon - asset_id));
    if (strspn(game, "abcdefghijklmnopqrstuvwxyz0123456789-_") != strlen(game) ||
        !local_id_ok(colon + 1) ||
        snprintf(cat_path, sizeof cat_path, "%s/%s/catalog.json", root, game) >= (int)sizeof cat_path) {
        if (why && n) snprintf(why, n, "invalid catalog asset ID or path");
        return -1;
    }
    Entry *e = cat_find(catalog_cached(root, game, cat_path), asset_id);
    if (!e || !e->srcs) {
        if (why && n) snprintf(why, n, "%s is not in the catalog: scan its disc first", asset_id);
        return -1;
    }
    if (strcmp(e->type, pe_imp_type_name(type))) {
        if (why && n) snprintf(why, n, "%s is a %s, expected %s", asset_id, e->type, pe_imp_type_name(type));
        return -1;
    }

    qsort(e->src, (size_t)e->srcs, sizeof *e->src, src_cmp);
    if (type != PE_IMP_MOVIE) {
        for (int i = 0; i < e->srcs; i++) {
            const Source *src = &e->src[i];
            if (!decode_from_disc(game, src, type, obj_out, i == 0 ? why : NULL, i == 0 ? n : 0))
                return 0;
            if (!load_legacy_folder(root, game, src, type, obj_out, i == 0 ? why : NULL, i == 0 ? n : 0))
                return 0;
        }
        return -1;
    }

    /* Movies: check all sources and prefer one with STR frame numbers / timed audio sectors. */
    PeImpMovie *best = NULL;
    int rc = -1;
    for (int i = 0; i < e->srcs; i++) {
        const Source *src = &e->src[i];
        void *raw = NULL;
        if (decode_from_disc(game, src, PE_IMP_MOVIE, &raw, rc ? why : NULL, rc ? n : 0) &&
            load_legacy_folder(root, game, src, PE_IMP_MOVIE, &raw, rc ? why : NULL, rc ? n : 0))
            continue;
        PeImpMovie *candidate = (PeImpMovie *)raw;
        if (!best || candidate->frame_number || (candidate->frame_sector && !best->frame_sector)) {
            pe_imp_movie_free(best);
            best = candidate;
        } else {
            pe_imp_movie_free(candidate);
        }
        rc = 0;
        if (best->frame_number) break;
    }
    *obj_out = best;
    return rc;
}

int pe_imp_catalog_model(const char *root, const char *id, PeImpModel *model, char *why, size_t n) {
    void *obj = NULL;
    memset(model, 0, sizeof *model);
    if (catalog_load_obj(root, id, PE_IMP_MODEL, &obj, why, n)) return -1;
    *model = *(PeImpModel *)obj;
    free(obj);
    return 0;
}

int pe_imp_catalog_animation(const char *root, const char *id, PeImpAnimation *a, char *why, size_t n) {
    void *obj = NULL;
    memset(a, 0, sizeof *a);
    if (catalog_load_obj(root, id, PE_IMP_ANIMATION, &obj, why, n)) return -1;
    *a = *(PeImpAnimation *)obj;
    free(obj);
    return 0;
}

int pe_imp_catalog_sound(const char *root, const char *id, PeImpSound **out, char *why, size_t n) {
    void *obj = NULL;
    *out = NULL;
    if (catalog_load_obj(root, id, PE_IMP_SOUND, &obj, why, n)) return -1;
    *out = (PeImpSound *)obj;
    return 0;
}

int pe_imp_catalog_song(const char *root, const char *id, PeImpSong **out, char *why, size_t n) {
    void *obj = NULL;
    *out = NULL;
    if (catalog_load_obj(root, id, PE_IMP_SONG, &obj, why, n)) return -1;
    *out = (PeImpSong *)obj;
    return 0;
}

int pe_imp_catalog_imageset(const char *root, const char *id, PeImpImageSet **out, char *why, size_t n) {
    void *obj = NULL;
    *out = NULL;
    if (catalog_load_obj(root, id, PE_IMP_IMAGESET, &obj, why, n)) return -1;
    *out = (PeImpImageSet *)obj;
    return 0;
}

int pe_imp_catalog_roomlogic(const char *root, const char *id, PeImpRoomLogic **out, char *why, size_t n) {
    void *obj = NULL;
    *out = NULL;
    if (catalog_load_obj(root, id, PE_IMP_ROOMLOGIC, &obj, why, n)) return -1;
    *out = (PeImpRoomLogic *)obj;
    return 0;
}

int pe_imp_catalog_doorscene(const char *root, const char *id, PeImpRoomLogic **out, char *why, size_t n) {
    void *obj = NULL;
    *out = NULL;
    if (catalog_load_obj(root, id, PE_IMP_DOORSCENE, &obj, why, n)) return -1;
    *out = (PeImpRoomLogic *)obj;
    return 0;
}

int pe_imp_catalog_itemtable(const char *root, const char *id, PeImpRoomLogic **out, char *why, size_t n) {
    void *obj = NULL;
    *out = NULL;
    if (catalog_load_obj(root, id, PE_IMP_ITEMTABLE, &obj, why, n)) return -1;
    *out = (PeImpRoomLogic *)obj;
    return 0;
}

int pe_imp_catalog_movie(const char *root, const char *id, PeImpMovie **out, char *why, size_t n) {
    void *obj = NULL;
    *out = NULL;
    if (catalog_load_obj(root, id, PE_IMP_MOVIE, &obj, why, n)) return -1;
    *out = (PeImpMovie *)obj;
    return 0;
}

int pe_imp_catalog_movie_open(const char *root, const char *asset_id,
                              uint32_t start_sector, uint32_t last_number,
                              unsigned xa_file, unsigned xa_channel,
                              PeImpMovieStream **out, char *why, size_t n) {
    *out = NULL;
    if (!root || !asset_id) {
        if (why && n) snprintf(why, n, "invalid catalog movie request");
        return -1;
    }
    char game[16] = "", cat_path[PE_IMP_PATH_MAX];
    const char *colon = strchr(asset_id, ':');
    if (!colon || colon == asset_id || (size_t)(colon - asset_id) >= sizeof game) {
        if (why && n) snprintf(why, n, "%s is not a <game>:<id> asset ID", asset_id);
        return -1;
    }
    memcpy(game, asset_id, (size_t)(colon - asset_id));
    if (strspn(game, "abcdefghijklmnopqrstuvwxyz0123456789-_") != strlen(game) ||
        !local_id_ok(colon + 1) ||
        snprintf(cat_path, sizeof cat_path, "%s/%s/catalog.json", root, game) >= (int)sizeof cat_path) {
        if (why && n) snprintf(why, n, "invalid catalog asset ID or path");
        return -1;
    }
    Entry *e = cat_find(catalog_cached(root, game, cat_path), asset_id);
    if (!e || !e->srcs) {
        if (why && n) snprintf(why, n, "%s is not in the catalog: scan its disc first", asset_id);
        return -1;
    }
    if (strcmp(e->type, pe_imp_type_name(PE_IMP_MOVIE))) {
        if (why && n) snprintf(why, n, "%s is a %s, expected Movie", asset_id, e->type);
        return -1;
    }
    qsort(e->src, (size_t)e->srcs, sizeof *e->src, src_cmp);

    int tried_disc_str = 0;
    for (int i = 0; i < e->srcs; i++) {
        const Source *src = &e->src[i];
        if (!src->image[0] || !src->path[0]) continue;
        const char *disc_file = discmap_find(&s_cached.discs, src->image);
        if (!disc_file) continue;
        PeImpDisc *d = pe_imp_disc_open(disc_file, NULL, 0);
        if (!d) continue;
        int file_idx = pe_imp_disc_find(d, src->path);
        PeImpDiscStrInfo info;
        if (file_idx < 0 || pe_imp_disc_str_info(d, file_idx, &info, NULL, 0)) {
            pe_imp_disc_close(d);
            continue;
        }
        tried_disc_str = 1;
        PeImpMovieStream *s = pe_imp_movie_stream_from_disc(d, &info, start_sector, last_number,
                                                            xa_file, xa_channel, why, n);
        if (s) {
            *out = s;
            return 0;
        }
        pe_imp_disc_close(d);
    }
    if (tried_disc_str) return -1;

    PeImpMovie *legacy = NULL;
    if (pe_imp_catalog_movie(root, asset_id, &legacy, why, n)) return -1;
    PeImpMovieStream *s = pe_imp_movie_stream_from_movie(legacy, start_sector, last_number,
                                                         xa_file, xa_channel, why, n);
    if (!s) {
        pe_imp_movie_free(legacy);
        return -1;
    }
    *out = s;
    return 0;
}

int pe_imp_catalog_pictures(const char *root, const char *id, PeImpRoomLogic **out, char *why, size_t n) {
    void *obj = NULL;
    *out = NULL;
    if (catalog_load_obj(root, id, PE_IMP_PICTURES, &obj, why, n)) return -1;
    *out = (PeImpRoomLogic *)obj;
    return 0;
}
