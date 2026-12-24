/* Import add-ons: see pe_imp_addon.h. */
#include <SDL3/SDL.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pe_imp.h"
#include "pe_imp_addon.h"
#include "pe_imp_enemy.h"
#include "pe_imp_json.h"
#include "pe_imp_rig.h"
#include "pe_imp_weapon.h"
#if PE_IMPORT_WORLD
#include "pe_imp_logic.h"
#include "pe_imp_world.h"
#endif
#include "wasm_export.h"

enum {
    ADDONS_MAX = 8, READERS_MAX = 128, WEAPONS_MAX = 16,
    ADDON_FILE_MAX = 16 << 20, STACK = 256 << 10,
    READ_KEEP = 32 << 20                         /* after a larger file the instance is dropped with its memory */
};

/* One running copy of an add-on. Readers and weapon descriptions have one each, so a menu that lists
 * weapons never waits for an import. */
typedef struct {
    SDL_Mutex *lock;
    wasm_module_inst_t inst;
    wasm_exec_env_t env;
} Box;
typedef struct { wasm_module_t module; Box read, describe; } Addon;
/* What the call in progress may touch: the add-on names neither, it only asks. */
typedef struct { PeImpSink *sink; PeImpDisc *disc; uint32_t types; } Call;

static Addon s_addon[ADDONS_MAX];
static int s_addons;
static struct { Addon *addon; int index; PeImpReader reader; } s_reader[READERS_MAX];
static int s_readers;
static struct { Addon *addon; int index; PeImpWeaponSource source; } s_weapon[WEAPONS_MAX];
static int s_weapons;

static int refuse(char *why, size_t n, const char *text) {
    if (why && n) snprintf(why, n, "%s", text);
    return -1;
}

/* ---- items from the add-on: sizes are checked before anything is allocated ---- */
typedef struct { const uint8_t *b; size_t n, at; int bad; } In;
static void get(In *i, void *out, size_t n) {
    if (i->bad || n > i->n - i->at) { i->bad = 1; return; }
    if (n) memcpy(out, i->b + i->at, n);
    i->at += n;
}
static uint32_t g32(In *i) { uint32_t v = 0; get(i, &v, 4); return v; }
static void *take(In *i, uint64_t count, size_t each) {
    if (i->bad || count > (i->n - i->at) / each) { i->bad = 1; return NULL; }
    void *p = malloc(count ? (size_t)count * each : 1);
    if (!p) i->bad = 1;
    else get(i, p, (size_t)count * each);
    return p;
}
static PeImpModel *model_in(In *i) {
    PeImpModel *m = calloc(1, sizeof *m);
    if (!m) return NULL;
    char why[160];
    const uint32_t bones = g32(i);
    if (bones > PE_IMP_MODEL_BONES_MAX) goto bad;
    m->bones = bones, m->parent = take(i, bones, sizeof *m->parent), m->rel = take(i, bones, sizeof *m->rel), m->pos = take(i, bones, sizeof *m->pos);
    const uint32_t parts = g32(i);
    if (i->bad || parts > PE_IMP_MODEL_PARTS_MAX || !(m->part = calloc(parts ? parts : 1, sizeof *m->part))) goto bad;
    m->parts = parts;
    for (uint32_t p = 0; p < parts && !i->bad; p++) {
        PeImpPart *q = &m->part[p];
        const uint32_t tris = g32(i), quads = g32(i), skin = g32(i);
        if (tris > PE_IMP_MODEL_FACES_MAX || quads > PE_IMP_MODEL_FACES_MAX || skin > 3) goto bad;
        q->tri = take(i, tris, sizeof *q->tri), q->tris = q->tri ? tris : 0;
        q->quad = take(i, quads, sizeof *q->quad), q->quads = q->quad ? quads : 0;
        if (skin & 1) q->tri_skin = take(i, tris, sizeof *q->tri_skin);
        if (skin & 2) q->quad_skin = take(i, quads, sizeof *q->quad_skin);
    }
    m->pal_rows = g32(i), m->pal = take(i, m->pal_rows, 512);
    m->w = g32(i), m->h = g32(i), m->image = take(i, (uint64_t)m->w * m->h, 1);
    if (!i->bad && i->at == i->n && !pe_imp_model_check(m, why, sizeof why)) return m;
bad:
    pe_imp_model_free(m), free(m);
    return NULL;
}
static PeImpAnimation *animation_in(In *i) {
    PeImpAnimation *a = calloc(1, sizeof *a);
    if (!a) return NULL;
    char why[160];
    a->bones = g32(i), a->fps = g32(i);
    const uint32_t moves = g32(i);
    if (i->bad || a->bones > PE_IMP_MODEL_BONES_MAX || moves > PE_IMP_ANIM_MOVES_MAX ||
        !(a->move = calloc(moves ? moves : 1, sizeof *a->move))) goto bad;
    a->moves = moves;
    for (uint32_t k = 0; k < moves && !i->bad; k++) {
        PeImpMove *m = &a->move[k];
        const uint32_t frames = g32(i), speed = g32(i);
        if (frames > PE_IMP_ANIM_FRAMES_MAX) goto bad;
        m->data = take(i, (uint64_t)frames * (3 + 3 * a->bones), sizeof *m->data), m->event = take(i, frames, sizeof *m->event);
        if (speed) m->speed = take(i, frames, 6);
        m->frames = i->bad ? 0 : frames;
    }
    if (!i->bad && i->at == i->n && !pe_imp_animation_check(a, why, sizeof why)) return a;
bad:
    pe_imp_animation_free(a), free(a);
    return NULL;
}

static PeImpSound *sound_in(In *i) {
    const uint32_t rate = g32(i), frames = g32(i);
    if (i->bad || (i->n - i->at) / 2 != frames || (i->n - i->at) % 2) return NULL;
    PeImpSound *s = pe_imp_sound_alloc(rate, frames);
    if (s) get(i, s->pcm, 2 * (size_t)frames);
    return s;
}
static PeImpSong *song_in(In *i) {
    uint32_t v[5];
    for (int k = 0; k < 5; k++) v[k] = g32(i);
    PeImpSong *s = i->bad ? NULL : pe_imp_song_alloc(v[0], v[1], v[2], v[3], v[4]);     /* bounds their sum */
    if (!s) return NULL;
    get(i, s->payload, (size_t)v[1] + v[2] + v[3] + v[4]);
    if (!i->bad && i->at == i->n && !pe_imp_song_check(s)) return s;
    free(s);
    return NULL;
}
static PeImpImageSet *pictures_in(In *i) {
    uint32_t size[PE_IMP_IMAGESET_VIEWS], extra[PE_IMP_IMAGESET_VIEWS];
    const uint32_t format = g32(i), w = g32(i), h = g32(i), count = g32(i);
    if (i->bad || count > PE_IMP_IMAGESET_VIEWS) return NULL;
    get(i, size, 4 * (size_t)count), get(i, extra, 4 * (size_t)count);
    PeImpImageSet *s = i->bad ? NULL : pe_imp_imageset_alloc_extra(format, w, h, count, size, extra);
    if (!s) return NULL;
    size_t bytes = 0;
    for (uint32_t k = 0; k < count; k++) bytes += (size_t)size[k] + extra[k];
    get(i, s->payload, bytes);
    if (!i->bad && i->at == i->n && !pe_imp_imageset_check(s)) return s;
    free(s);
    return NULL;
}
#if PE_IMPORT_WORLD
enum { ROOM_RECORDS = PE_IMP_ROOMLOGIC | PE_IMP_DOORSCENE | PE_IMP_ITEMTABLE | PE_IMP_PICTURES };
static PeImpRoomLogic *records_in(In *i) {
    if (i->n < 16 || i->n - 16 > PE_IMP_ROOMLOGIC_MAX) return NULL;
    PeImpRoomLogic *l = malloc(sizeof *l + i->n - 16 + 4);
    if (!l) return NULL;
    l->game = g32(i), l->player = g32(i), l->stage = g32(i), l->room = g32(i), l->size = (uint32_t)(i->n - 16);
    get(i, l->payload, l->size);
    if (!pe_imp_logic_check(l)) return l;
    free(l);
    return NULL;
}
#endif
static void *item_in(uint32_t type, In *i) {
    switch (type) {
    case PE_IMP_MODEL: return model_in(i);
    case PE_IMP_ANIMATION: return animation_in(i);
    case PE_IMP_SOUND: return sound_in(i);
    case PE_IMP_SONG: return song_in(i);
    case PE_IMP_IMAGESET: return pictures_in(i);
#if PE_IMPORT_WORLD
    case PE_IMP_ROOMLOGIC: case PE_IMP_DOORSCENE: case PE_IMP_ITEMTABLE: case PE_IMP_PICTURES: return records_in(i);
#endif
    default: return NULL;
    }
}

/* ---- the functions offered; WAMR has checked every pointer and length ("$", "*~") ---- */
static Call *call_of(wasm_exec_env_t e) {
    static Call none;
    Call *c = wasm_runtime_get_custom_data(wasm_runtime_get_module_inst(e));
    return c ? c : &none;
}
static int32_t offer_emit(wasm_exec_env_t e, uint32_t type, const char *id, const char *name, const uint8_t *data, uint32_t size) {
    Call *c = call_of(e);
    if (!c->sink || !(type & c->types) || (type & (type - 1))) return -1;
    if (!size && pe_imp_sink_indexing(c->sink)) return pe_imp_emit(c->sink, type, id, name, NULL);
    In in = {data, size, 0, 0};
    void *obj = item_in(type, &in);
    return obj ? pe_imp_emit(c->sink, type, id, name, obj) : -1;
}
/* Interface 1.1: bytes the add-on's own code reads, stored and handed back as they are (pe_imp.h, Record) */
static int32_t offer_record(wasm_exec_env_t e, const char *id, const char *name, const char *schema, uint32_t version,
                            const uint8_t *data, uint32_t size) {
    Call *c = call_of(e);
    if (!c->sink || !(c->types & PE_IMP_RECORD) || !pe_imp_record_schema_ok(schema)) return -1;
    if (!size && pe_imp_sink_indexing(c->sink)) return pe_imp_emit(c->sink, PE_IMP_RECORD, id, name, NULL);
    PeImpRecord *r = pe_imp_record_new(schema, version, data, size);
    return r ? pe_imp_emit(c->sink, PE_IMP_RECORD, id, name, r) : -1;
}
static int32_t offer_alias(wasm_exec_env_t e, const char *id, const char *name) {
    Call *c = call_of(e);
    return c->sink ? pe_imp_emit_alias(c->sink, id, name) : -1;
}
static int32_t offer_indexing(wasm_exec_env_t e) { Call *c = call_of(e); return c->sink && pe_imp_sink_indexing(c->sink); }
static int32_t offer_files(wasm_exec_env_t e) { Call *c = call_of(e); return c->disc ? pe_imp_disc_files(c->disc) : 0; }
static int on_disc(const Call *c, int32_t i) { return c->disc && i >= 0 && i < pe_imp_disc_files(c->disc); }
static int32_t offer_name(wasm_exec_env_t e, int32_t i, char *out, uint32_t cap) {
    Call *c = call_of(e);
    const char *s = on_disc(c, i) ? pe_imp_disc_name(c->disc, i) : NULL;
    if (!s || strlen(s) >= cap) return -1;
    memcpy(out, s, strlen(s) + 1);
    return 0;
}
static int32_t offer_size(wasm_exec_env_t e, int32_t i) {
    Call *c = call_of(e);
    return on_disc(c, i) ? (int32_t)pe_imp_disc_size(c->disc, i) : 0;
}
static int32_t offer_read(wasm_exec_env_t e, int32_t i, uint8_t *out, uint32_t size) {
    Call *c = call_of(e);
    char why[160];
    uint8_t *data = NULL;
    uint32_t got = 0;
    if (!on_disc(c, i) || pe_imp_disc_size(c->disc, i) != size || pe_imp_disc_read(c->disc, i, &data, &got, why, sizeof why)) return -1;
    const int rc = got == size ? 0 : -1;
    if (!rc && size) memcpy(out, data, size);
    free(data);
    return rc;
}
static NativeSymbol k_offered[] = {
    {"emit", (void *)offer_emit, "(i$$*~)i", NULL},  {"emit_alias", (void *)offer_alias, "($$)i", NULL},
    {"emit_record", (void *)offer_record, "($$$i*~)i", NULL},
    {"indexing", (void *)offer_indexing, "()i", NULL},
    {"disc_files", (void *)offer_files, "()i", NULL}, {"disc_name", (void *)offer_name, "(i*~)i", NULL},
    {"disc_size", (void *)offer_size, "(i)i", NULL},  {"disc_read", (void *)offer_read, "(i*~)i", NULL},
};

/* ---- calling in ---- */
static void box_close(Box *b) {
    if (b->env) wasm_runtime_destroy_exec_env(b->env);
    if (b->inst) wasm_runtime_deinstantiate(b->inst);
    b->env = NULL, b->inst = NULL;
}
/* 0, or -1 with the reason: the add-on broke off (a bad pointer, an endless loop) and its copy is closed;
 * the next call starts a new one. */
static int run(Box *b, const char *fn, uint32_t argc, uint32_t *argv, char *why, size_t n) {
    wasm_function_inst_t f = b->inst ? wasm_runtime_lookup_function(b->inst, fn) : NULL;
    if (!f) return refuse(why, n, "the add-on lacks a function");
    wasm_runtime_set_instruction_count_limit(b->env, INT_MAX);        /* a few seconds */
    if (wasm_runtime_call_wasm(b->env, f, argc, argv)) return 0;
    const char *x = wasm_runtime_get_exception(b->inst);
    if (why && n) snprintf(why, n, "the add-on stopped: %s", x ? x : "no reason given");
    box_close(b);
    return -1;
}
static const char *text_at(Box *b, uint32_t at) {
    return at && wasm_runtime_validate_app_str_addr(b->inst, at) ? wasm_runtime_addr_app_to_native(b->inst, at) : NULL;
}
/* Start a copy: its manifest call sets it up. *manifest: the add-on's own text, valid until the next call. */
static int box_open(Addon *a, Box *b, const char **manifest, char *why, size_t n) {
    char err[128] = "";
    uint32_t v[1] = {0};
    if (b->inst) return 0;
    if (!(b->inst = wasm_runtime_instantiate(a->module, STACK, 0, err, sizeof err)) || !(b->env = wasm_runtime_create_exec_env(b->inst, STACK))) {
        box_close(b);
        if (why && n) snprintf(why, n, "the add-on doesn't start: %s", err);
        return -1;
    }
    if (wasm_runtime_lookup_function(b->inst, "_initialize") && run(b, "_initialize", 0, v, why, n)) return -1;
    if (run(b, "pe_addon_abi", 0, v, why, n)) { box_close(b); return -1; }
    if (v[0] != 1) { box_close(b); return refuse(why, n, "the add-on is for another version of the game"); }
    if (run(b, "pe_addon_manifest", 0, v, why, n)) { box_close(b); return -1; }
    const char *t = text_at(b, v[0]);
    if (!t) { box_close(b); return refuse(why, n, "the add-on has no manifest"); }
    if (manifest) *manifest = t;
    return 0;
}
/* A copy of `size` bytes in the add-on's memory; 0 if there's no room (or no bytes to give) */
static uint32_t give(Box *b, const void *p, uint32_t size) {
    uint32_t v[1] = {size};
    if (!p || run(b, "pe_addon_alloc", 1, v, NULL, 0) || !v[0] || !wasm_runtime_validate_app_addr(b->inst, v[0], size)) return 0;
    if (size) memcpy(wasm_runtime_addr_app_to_native(b->inst, v[0]), p, size);
    return v[0];
}
static void take_back(Box *b, uint32_t at) {
    uint32_t v[1] = {at};
    if (at && b->inst) run(b, "pe_addon_free", 1, v, NULL, 0);
}

static int slot_read(int slot, const uint8_t *data, uint32_t size, const uint8_t *more, uint32_t more_size, const char *path, PeImpSink *sink,
                     char *why, size_t n) {
    Addon *a = s_reader[slot].addon;
    Box *b = &a->read;
    Call c = {sink, NULL, s_reader[slot].reader.produces};
    int rc = -1;
    SDL_LockMutex(b->lock);
    if (!box_open(a, b, NULL, why, n)) {
        const uint32_t d = give(b, data, size), m = give(b, more, more_size), p = give(b, path, (uint32_t)strlen(path) + 1);
        if (!b->inst || !d || !p || (more && !m)) refuse(why, n, "the file is too large for the add-on");
        else {
            uint32_t v[6] = {(uint32_t)s_reader[slot].index, d, size, m, more_size, p};
            wasm_runtime_set_custom_data(b->inst, &c);
            if (!run(b, "pe_addon_read", 6, v, why, n) && (rc = (int32_t)v[0]) != 0) {
                uint32_t w[1] = {0};
                const char *t = run(b, "pe_addon_why", 0, w, NULL, 0) ? NULL : text_at(b, w[0]);
                refuse(why, n, t && *t ? t : "the add-on couldn't read the file");
            }
            if (b->inst) wasm_runtime_set_custom_data(b->inst, NULL);
        }
        take_back(b, d), take_back(b, m), take_back(b, p);
        if (size > READ_KEEP || more_size > READ_KEEP) box_close(b);
    }
    SDL_UnlockMutex(b->lock);
    return rc;
}
static int slot_find(int slot, PeImpDisc *disc, const char *path) {
    Addon *a = s_reader[slot].addon;
    Box *b = &a->read;
    Call c = {NULL, disc, 0};
    int found = -1;
    SDL_LockMutex(b->lock);
    if (!box_open(a, b, NULL, NULL, 0)) {
        uint32_t v[2] = {(uint32_t)s_reader[slot].index, give(b, path, (uint32_t)strlen(path) + 1)};
        const uint32_t p = v[1];
        if (p) {
            wasm_runtime_set_custom_data(b->inst, &c);
            if (!run(b, "pe_addon_companion", 2, v, NULL, 0) && on_disc(&c, (int32_t)v[0])) found = (int32_t)v[0];
            if (b->inst) wasm_runtime_set_custom_data(b->inst, NULL);
        }
        take_back(b, p);
    }
    SDL_UnlockMutex(b->lock);
    return found;
}
static int slot_describe(int slot, const char *id, PeImpWeaponInfo *out) {
    Addon *a = s_weapon[slot].addon;
    Box *b = &a->describe;
    int rc = -1;
    SDL_LockMutex(b->lock);
    if (!box_open(a, b, NULL, NULL, 0)) {
        const int32_t zero[9] = {0};
        const uint32_t i = give(b, id, (uint32_t)strlen(id) + 1), o = give(b, zero, sizeof zero);
        uint32_t v[3] = {(uint32_t)s_weapon[slot].index, i, o};
        if (i && o && !run(b, "pe_addon_weapon", 3, v, NULL, 0) && !v[0] && wasm_runtime_validate_app_addr(b->inst, o, sizeof zero)) {
            int32_t r[9];
            memcpy(r, wasm_runtime_addr_app_to_native(b->inst, o), sizeof r);
            if (r[2] >= -1 && r[2] < PE_IMP_MODEL_PARTS_MAX && (r[3] == 1 || r[3] == 2)) {
                *out = (PeImpWeaponInfo){.uses = (uint32_t)r[0], .traits = (uint32_t)r[1], .part = r[2], .hands = r[3],
                                         .owner_height = r[4], .grip = {r[5], r[6], r[7]}, .droop = r[8]};
                rc = 0;
            }
        }
        take_back(b, i), take_back(b, o);
    }
    SDL_UnlockMutex(b->lock);
    return rc;
}

/* The importer calls a reader through a plain function pointer: one set of functions for every slot. */
#define SLOT(i) \
    static int read_##i(const uint8_t *d, uint32_t n, const char *path, PeImpSink *s, char *why, size_t w) { return slot_read(0x##i, d, n, NULL, 0, path, s, why, w); } \
    static int pair_##i(const uint8_t *d, uint32_t n, const uint8_t *c, uint32_t cn, const char *path, PeImpSink *s, char *why, size_t w) { return slot_read(0x##i, d, n, c, cn, path, s, why, w); } \
    static int find_##i(PeImpDisc *d, const char *path) { return slot_find(0x##i, d, path); }
#define EACH8(X, r) X(r##0) X(r##1) X(r##2) X(r##3) X(r##4) X(r##5) X(r##6) X(r##7)
#define EACH16(X, r) EACH8(X, r) X(r##8) X(r##9) X(r##a) X(r##b) X(r##c) X(r##d) X(r##e) X(r##f)
#define EACH128(X) EACH16(X, 0) EACH16(X, 1) EACH16(X, 2) EACH16(X, 3) EACH16(X, 4) EACH16(X, 5) EACH16(X, 6) EACH16(X, 7)
EACH128(SLOT)
#define ROW(i) {read_##i, pair_##i, find_##i},
static const struct { PeImpReadFn read; PeImpReadPairFn pair; PeImpFindCompanionFn find; } k_slot[READERS_MAX] = {EACH128(ROW)};
#define WEAPON(i) static int weapon_##i(const char *id, PeImpWeaponInfo *out) { return slot_describe(0x##i, id, out); }
#define WEAPON_ROW(i) weapon_##i,
EACH16(WEAPON, 0)
static int (*const k_weapon[WEAPONS_MAX])(const char *, PeImpWeaponInfo *) = {EACH16(WEAPON_ROW, 0)};

/* ---- the manifest: rows in the order the add-on registered them ----
 * The registry keeps pointers to texts and tables, so the parsed manifest and what is made from it here
 * stay for the rest of the run. */
static const char *str(const PjNode *row, const char *key) { return pj_str(pj_get(row, key), NULL); }
static const char *str_or(const PjNode *row, const char *key) { return pj_str(pj_get(row, key), ""); }
static int num(const PjNode *row, const char *key, int fallback) {
    const long long v = pj_int(pj_get(row, key), fallback);
    return v < INT_MIN || v > INT_MAX ? fallback : (int)v;
}
/* exactly `count` whole numbers */
static int nums(const PjNode *list, int *out, int count) {
    if (!list || list->kind != PJ_ARRAY || list->count != count) return -1;
    for (const PjNode *e = list->child; e; e = e->next) {
        if (e->kind != PJ_INT || e->i < INT_MIN || e->i > INT_MAX) return -1;
        *out++ = (int)e->i;
    }
    return 0;
}
#if PE_IMPORT_WORLD
/* STR movies are the PS1's format, not a game's: the game decodes them, the add-on says where they are. */
static int read_movie(const uint8_t *str, uint32_t size, const uint8_t *xa, uint32_t xa_size, const char *path, PeImpSink *sink, char *why, size_t n) {
    return pe_imp_emit_str(sink, str, size, xa, xa_size, path, why, n);
}
#endif
static int add_reader(Addon *a, const PjNode *r) {
    const uint32_t always = PE_IMP_MODEL | PE_IMP_ANIMATION | PE_IMP_RECORD, makes = (uint32_t)num(r, "produces", 0);
    const int movie = makes == PE_IMP_MOVIE;
#if PE_IMPORT_WORLD
    if (!movie && (makes & ~(always | PE_IMP_SOUND | PE_IMP_SONG | PE_IMP_IMAGESET | ROOM_RECORDS))) return -1;
#else
    if (makes & ~always) return 0;                             /* rooms, sounds and movies: not in this build */
#endif
    if (s_readers == READERS_MAX) return -1;
    const int slot = s_readers, pair = num(r, "pair", 0) != 0;
    s_reader[slot].addon = a, s_reader[slot].index = num(r, "n", -1);
    s_reader[slot].reader = (PeImpReader){
        .api = {PE_IMP_API_VERSION, sizeof(PeImpReader)},
        .game = str_or(r, "game"), .platform = str_or(r, "platform"), .format = str_or(r, "format"), .tags = str_or(r, "tags"),
        .match = str(r, "match"), .companion = str(r, "companion"), .path_key = num(r, "path_key", 0), .xa = num(r, "xa", 0),
        .version = (uint32_t)num(r, "version", 0) + 1000,      /* never taken for what a built-in reader stored */
        .produces = makes,
        .read = pair ? NULL : k_slot[slot].read, .read_pair = pair ? k_slot[slot].pair : NULL,
        .find_companion = num(r, "find", 0) ? k_slot[slot].find : NULL,
    };
    if (movie != (s_reader[slot].reader.xa == PE_IMP_XA_BOTH)) return -1;
#if PE_IMPORT_WORLD
    if (movie) s_reader[slot].reader.read = NULL, s_reader[slot].reader.read_pair = read_movie;
#endif
    if (pe_imp_add_reader(&s_reader[slot].reader)) return -1;
    s_readers++;
    return 0;
}
static int add_weapons(Addon *a, const PjNode *r) {
    if (s_weapons == WEAPONS_MAX) return -1;
    s_weapon[s_weapons].addon = a, s_weapon[s_weapons].index = num(r, "n", -1);
    s_weapon[s_weapons].source = (PeImpWeaponSource){{PE_IMP_API_VERSION, sizeof(PeImpWeaponSource)}, str_or(r, "game"), k_weapon[s_weapons]};
    if (pe_imp_add_weapons(&s_weapon[s_weapons].source)) return -1;
    s_weapons++;
    return 0;
}
static int add_naming(const PjNode *r) {
    const char *t = str(r, "names");
    char why[160];
    PjNode *names = t ? pj_parse(t, strlen(t), why, sizeof why) : NULL;
    int bad = !names || names->kind != PJ_OBJECT;
    for (const PjNode *e = bad ? NULL : names->child; e; e = e->next) {
        const char *id = pj_str(pj_get(e, "id"), "x");
        bad |= !*id || strlen(id) >= PE_IMP_ID_MAX - 16 || strstr(id, "..") || *id == '/' || id[strspn(id, "abcdefghijklmnopqrstuvwxyz0123456789_-./")];
    }
    pj_free(names);
    return bad ? -1 : pe_imp_set_naming(str_or(r, "game"), t);
}
static int add_rig(const PjNode *r) {
    PeImpRig *g = calloc(1, sizeof *g);
    int part[PE_RIG_PARTS * 13], foot[PE_RIG_PARTS], tail[11];
    const PjNode *torso = pj_get(r, "torso");
    if (!g || !str(r, "name") || nums(pj_get(r, "part"), part, PE_RIG_PARTS * 13) || nums(pj_get(r, "foot"), foot, PE_RIG_PARTS) ||
        nums(pj_get(r, "tail"), tail, 11) || nums(pj_get(r, "swap"), g->swap, PE_RIG_PARTS) || nums(pj_get(r, "end_piece"), g->end_piece, PE_RIG_PARTS) ||
        !torso || torso->kind != PJ_ARRAY || torso->count != 3 || nums(pj_at(torso, 0), g->torso, 2)) goto bad;
    g->name = str(r, "name"), g->parts = num(r, "parts", -1), g->slim_min = pj_real(pj_get(r, "slim_min"), 1);
    for (int i = 0; i < PE_RIG_PARTS; i++) {
        const int *v = part + 13 * i;
        g->part[i].bone = *v++, g->foot[i] = foot[i] != 0;
        for (int k = 0; k < 4; k++, v += 3) (k < 2 ? g->part[i].src : g->part[i].dst)[k & 1] = (PeImpSeg){v[0], v[1], v[2]};
    }
    for (int k = 0; k < 2; k++) {
        int v[6];
        if (nums(pj_at(torso, 1 + k), v, 6)) goto bad;
        for (int j = 0; j < 2; j++) (k ? g->torso_dst : g->torso_src)[j] = (PeImpSeg){v[3 * j], v[3 * j + 1], v[3 * j + 2]};
    }
    g->hips_part = tail[0], g->hip_ring = tail[1], g->hip_lift = tail[2], g->ref_foot = tail[3], g->ref_thigh_l = tail[4], g->ref_thigh_r = tail[5];
    g->chest_part = tail[6], g->bury_lids = tail[7], memcpy(g->faces, tail + 8, sizeof g->faces);
    if (!pe_imp_rig_fits(g, PE_IMP_MODEL_BONES_MAX, PE_IMP_MODEL_PARTS_MAX) || pe_imp_add_rig(str_or(r, "game"), str_or(r, "prefix"), g)) goto bad;
    return 0;
bad:
    free(g);
    return -1;
}
static int add_enemy(const PjNode *r, PeImpEnemyProfile **made) {
    int v[9];
    PeImpEnemyProfile *p = calloc(1, sizeof *p);
    if (!p || !str(r, "name") || nums(pj_get(r, "body"), v, 9)) { free(p); return -1; }
    p->name = str(r, "name"), p->moves = str(r, "moves"), p->sounds = str(r, "sounds"), p->next_form = str(r, "next_form");
    p->sound_count = num(r, "sound_count", 0);
    p->hp = v[0], p->exp = v[1], p->defense = v[2], p->height = v[3], p->yaw = v[4], p->speed = v[5], p->charge = v[6], p->radius = v[7], p->stagger = v[8];
    if (p->sound_count < 0 || p->sound_count > 99 || pe_imp_add_enemy(str_or(r, "game"), str_or(r, "id"), p)) { free(p); return -1; }
    *made = p;
    return 0;
}
static int same(const PjNode *a, const PjNode *b) {
    return b && !strcmp(str_or(b, "is"), "enemy_start") && !strcmp(str_or(a, "game"), str_or(b, "game")) && num(a, "kind", -1) == num(b, "kind", -2);
}
static int move_ok(int m) { return m >= -2 && m < PE_IMP_ANIM_MOVES_MAX; }
/* A clip's or a bank's name: it becomes part of a file name or an ID, so 1 to 23 of a-z, 0-9 and _ only. */
static int part_ok(const char *s) {
    const size_t len = s ? strspn(s, "abcdefghijklmnopqrstuvwxyz0123456789_") : 0;
    return len && len < 24 && !s[len];
}

/* The rest of an "enemy_moves" row, each optional (a missing one is none): "more" the further attacks, the
 * flinches from behind and a second from the front, and the idle move + 1; "named" up to six clips by name and
 * [move, use, from, to]; "bank" the moves' animation; "windows" [move, from, to] per attack; "touch" the
 * attacks that land on touch. None of these is ever guessed, so no -1 or -2: 0 is none. */
static int more_hints(const PjNode *r, PeImpEnemyMoveHints *h) {
    int m[3 * PE_IMP_ENEMY_ATTACKS];
    const PjNode *more = pj_get(r, "more"), *named = pj_get(r, "named"), *windows = pj_get(r, "windows"), *touch = pj_get(r, "touch");
    if (more) {
        if (nums(more, m, 6)) return -1;
        for (int i = 0; i < 6; i++) if (m[i] < 0 || m[i] >= PE_IMP_ANIM_MOVES_MAX + (i == 5)) return -1;
        h->more_attacks[0] = m[0], h->more_attacks[1] = m[1], h->more_attacks[2] = m[2];
        h->hurt_back = m[3], h->hurt_alt = m[4], h->idle_move_plus_one = (unsigned)m[5];
    }
    if (named) {
        if (named->kind != PJ_ARRAY || named->count > PE_IMP_ENEMY_NAMED) return -1;
        int i = 0;
        for (const PjNode *e = named->child; e; e = e->next, i++) {
            const char *name = str(e, "name");
            if (!part_ok(name) || nums(pj_get(e, "clip"), m, 4) || m[0] < 1 || m[0] >= PE_IMP_ANIM_MOVES_MAX ||
                m[1] < PE_IMP_CLIP_UNSAID || m[1] > PE_IMP_CLIP_DEATH || m[2] < 0) return -1;
            h->named[i].name = name, h->named[i].move = m[0], h->named[i].use = m[1], h->named[i].from = m[2], h->named[i].to = m[3];
        }
    }
    if (pj_get(r, "bank") && !part_ok(h->bank = str(r, "bank"))) return -1;
    if (windows) {
        if (nums(windows, m, 3 * PE_IMP_ENEMY_ATTACKS)) return -1;
        for (int i = 0; i < PE_IMP_ENEMY_ATTACKS; i++) {
            const int *w = m + 3 * i;
            if (w[0] < 0 || w[0] >= PE_IMP_ANIM_MOVES_MAX || w[1] < 0 || w[2] < w[1]) return -1;
            h->hit_window[i].move = w[0], h->hit_window[i].from = w[1], h->hit_window[i].to = w[2];
        }
    }
    if (touch) {
        if (nums(touch, h->touch, PE_IMP_ENEMY_ATTACKS)) return -1;
        for (int i = 0; i < PE_IMP_ENEMY_ATTACKS; i++) if (h->touch[i] < 0 || h->touch[i] >= PE_IMP_ANIM_MOVES_MAX) return -1;
    }
    return 0;
}

static int add_row(Addon *a, const PjNode **at, PeImpEnemyProfile **enemy) {
    const PjNode *r = *at;
    const char *is = str_or(r, "is"), *game = str_or(r, "game"), *asset = str_or(r, "asset");
    const unsigned kind = (unsigned)num(r, "kind", 0);
    int v[7];
    if (!strcmp(is, "addon")) return 0;
    if (!strcmp(is, "game")) return str(r, "title") && str(r, "group") ? pe_imp_add_game(game, str(r, "title"), str(r, "group")) : -1;
    if (!strcmp(is, "disc_id")) return pe_imp_add_disc_id(game, str(r, "pattern"));
    if (!strcmp(is, "reader")) return add_reader(a, r);
    if (!strcmp(is, "weapons")) return add_weapons(a, r);
    if (!strcmp(is, "naming")) return add_naming(r);
    if (!strcmp(is, "rig")) return add_rig(r);
    if (!strcmp(is, "auto")) {
        PeImpAuto *t = calloc(1, sizeof *t);
        if (!t) return -1;
        *t = (PeImpAuto){asset, str(r, "module"), str(r, "disc")};
        if (pe_imp_add_auto(t)) { free(t); return -1; }
        return 0;
    }
    if (!strcmp(is, "enemy")) return add_enemy(r, enemy);
    if (!strcmp(is, "enemy_anim")) {
        for (int i = 0; *enemy && i < PE_IMP_ENEMY_ANIMS; i++)
            if (!(*enemy)->anim[i].name) {
                (*enemy)->anim[i].name = str(r, "name"), (*enemy)->anim[i].move = num(r, "move", 0);
                return str(r, "name") && move_ok((*enemy)->anim[i].move) ? 0 : -1;
            }
        return -1;
    }
    if (!strcmp(is, "enemy_attack")) {
        for (int i = 0; *enemy && i < PE_IMP_ENEMY_ATTACKS; i++)
            if (!(*enemy)->attack[i].anim) {
                (*enemy)->attack[i].anim = str(r, "anim"), (*enemy)->attack[i].power = num(r, "power", 0);
                (*enemy)->attack[i].range = num(r, "range", 0), (*enemy)->attack[i].hit = num(r, "hit", 0);
                return str(r, "anim") ? 0 : -1;
            }
        return -1;
    }
    if (!strcmp(is, "enemy_cues")) {
        PeImpEnemyCues *c = calloc(1, sizeof *c);
        if (!c) return -1;
        c->sound[PE_IMP_CUE_ATTACK] = str(r, "attack"), c->sound[PE_IMP_CUE_HURT] = str(r, "hurt"), c->sound[PE_IMP_CUE_DIE] = str(r, "die");
        if (pe_imp_add_enemy_cues(asset, c)) { free(c); return -1; }
        return 0;
    }
    if (!strcmp(is, "enemy_frame")) return pe_imp_set_enemy_frame(game, num(r, "yaw", 0), num(r, "person", 0));
    if (!strcmp(is, "enemy_strength")) return pe_imp_add_enemy_strength(asset, num(r, "life", 0), num(r, "power", 0));
    if (!strcmp(is, "enemy_kind")) return pe_imp_add_enemy_kind(game, kind, str(r, "id"));
    if (!strcmp(is, "enemy_next")) return pe_imp_set_enemy_next_form(game, kind, (unsigned)num(r, "next", 0));
    if (!strcmp(is, "enemy_body")) return pe_imp_set_enemy_body(game, kind, (PeImpEnemyBody)num(r, "body", -1));
    if (!strcmp(is, "enemy_moves")) {
        if (nums(pj_get(r, "moves"), v, 7) || !move_ok(v[0]) || !move_ok(v[1]) || !move_ok(v[2]) || !move_ok(v[3]) || v[4] < 0) return -1;
        PeImpEnemyMoveHints h = {v[0], v[1], v[2], v[3], (unsigned)v[4], v[5], v[6]};
        if (more_hints(r, &h)) return -1;
        return pe_imp_set_enemy_move_hints(game, kind, h);
    }
    if (!strcmp(is, "enemy_start")) {                /* one creature's poses follow one another */
        int count = 1;
        for (const PjNode *e = r; same(r, e->next); e = e->next) count++;
        PeImpEnemyStart *s = calloc((size_t)count + 1, sizeof *s);
        if (!s) return -1;
        int bad = 0;
        for (int i = 0; i < count; i++, r = r->next) {
            s[i] = (PeImpEnemyStart){str(r, "name"), (uint16_t)num(r, "mask", 0), (uint16_t)num(r, "value", 0), num(r, "move", -1), num(r, "wake", -1)};
            bad |= !s[i].name || !move_ok(s[i].move) || !move_ok(s[i].wake_move);
            *at = r;
        }
        if (bad || pe_imp_set_enemy_starts(game, kind, s)) { free(s); return -1; }
        return 0;
    }
    return -1;
}

int pe_imp_addon_load(const char *path, PeImpAddonInfo *info, char *why, size_t n) {
    static int s_runtime;
    char err[128] = "";
    size_t size = 0;
    SDL_PathInfo pi;
    memset(info, 0, sizeof *info);
    if (s_addons == ADDONS_MAX) return refuse(why, n, "too many add-ons");
    if (!SDL_GetPathInfo(path, &pi) || pi.type != SDL_PATHTYPE_FILE || pi.size > ADDON_FILE_MAX) return refuse(why, n, "not an add-on file");
    if (!s_runtime) {
        if (!wasm_runtime_init()) return refuse(why, n, "the add-on runtime didn't start");
        if (!wasm_runtime_register_natives("pe", k_offered, sizeof k_offered / sizeof *k_offered)) { wasm_runtime_destroy(); return refuse(why, n, "the add-on runtime didn't start"); }
        s_runtime = 1;
    }
    uint8_t *file = SDL_LoadFile(path, &size);            /* the module points into it */
    if (!file) return refuse(why, n, "can't read the file");
    Addon *a = &s_addon[s_addons];
    memset(a, 0, sizeof *a);
    if (!(a->module = wasm_runtime_load(file, (uint32_t)size, err, sizeof err))) {
        SDL_free(file);
        if (why && n) snprintf(why, n, "not an add-on: %s", err);
        return -1;
    }
    PjNode *root = NULL;
    const char *text = NULL;
    for (int i = 0; i < wasm_runtime_get_import_count(a->module); i++) {
        wasm_import_t im;
        wasm_runtime_get_import_type(a->module, i, &im);
        int known = 0;
        for (size_t k = 0; k < sizeof k_offered / sizeof *k_offered; k++) known |= !strcmp(im.module_name, "pe") && !strcmp(im.name, k_offered[k].symbol);
        if (!known) {
            if (why && n) snprintf(why, n, "it asks for %.40s.%.40s, which the game doesn't offer", im.module_name, im.name);
            goto bad;
        }
    }
    if (!(a->read.lock = SDL_CreateMutex()) || !(a->describe.lock = SDL_CreateMutex())) { refuse(why, n, "out of memory"); goto bad; }
    if (box_open(a, &a->read, &text, why, n)) goto bad;
    root = pj_parse_real(text, strlen(text), err, sizeof err);
    if (!root || root->kind != PJ_ARRAY || strcmp(str_or(pj_at(root, 0), "is"), "addon")) { refuse(why, n, "its manifest is damaged"); goto bad; }
    snprintf(info->name, sizeof info->name, "%s", str_or(root->child, "name"));
    snprintf(info->version, sizeof info->version, "%s", str_or(root->child, "version"));
    for (const PjNode *r = root->child; r; r = r->next)      /* before anything is registered: one of its games is there already */
        if (!strcmp(str_or(r, "is"), "game") && pe_imp_game_added(str_or(r, "game"))) {
            if (why && n) snprintf(why, n, "another add-on already brings %.40s", str_or(r, "title"));
            goto bad;
        }
#if PE_IMPORT_WORLD
    if (pe_imp_world_types_register()) { refuse(why, n, "asset types refused by the store"); goto bad; }
#endif
    s_addons++;
    PeImpEnemyProfile *enemy = NULL;
    const int before = s_readers;
    for (const PjNode *r = root->child; r; r = r->next)
        if (add_row(a, &r, &enemy)) {
            if (why && n) snprintf(why, n, "the importer refused its %.20s for %.40s; what came before it works", str_or(r, "is"),
                                   *str_or(r, "game") ? str_or(r, "game") : str_or(r, "asset"));
            info->readers = s_readers - before;
            return -1;                                       /* registered parts point into it: it stays loaded */
        }
    info->readers = s_readers - before;
    return 0;
bad:
    pj_free(root);
    box_close(&a->read);
    SDL_DestroyMutex(a->read.lock), SDL_DestroyMutex(a->describe.lock);
    wasm_runtime_unload(a->module), SDL_free(file);
    memset(a, 0, sizeof *a);
    return -1;
}
