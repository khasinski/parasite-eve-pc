/* Model decode and model view, on a synthetic room (no disc, no game): one textured quad standing in
 * the z-y plane, a 16-bit texture half red and half see-through, an idle row. */
#include <assert.h>
#include <SDL3/SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "pe_disc_assets.h"
#include "pe_model.h"
#include "pe_model_view.h"
#include "pe_skin_pages.h"

void pe_mod_log(const char *mod, const char *fmt, ...) { (void)mod; (void)fmt; }
int pe_disc_room(int map, PeRoomBlobs *out) { (void)map; memset(out, 0, sizeof *out); return 0; }
static int player_reads;
int pe_disc_player(int bank, PeRoomBlobs *r) { (void)bank; ++player_reads; memset(r, 0, sizeof *r); return 0; }
void pe_disc_room_free(PeRoomBlobs *r) { free(r->data); free(r->texture); free(r->scratch); memset(r,0,sizeof *r); }
static int real_assets;
int pe_mod_path(char *out, size_t size, const char *file) {
    const char *root = getenv(real_assets ? "PE_MODEL_SKIN_ROOT" : "PE_MODEL_TEST_DIR");
    if (!root) return -1;
    if (real_assets) return snprintf(out,size,"%s/%s",root,file) < (int)size ? 0 : -1;
    return snprintf(out,size,"%s/model-fixture/%s",root,file) < (int)size ? 0 : -1;
}

/* A character pack's files ("@" folders), as the Wardrobe's pack reader hands them over. */
static const uint8_t *s_pack_model, *s_pack_tex;
static unsigned s_pack_model_size, s_pack_tex_size;
static int pack_read(const char *folder, const char *name, unsigned char **data, unsigned *size, unsigned max) {
    const uint8_t *src = !strcmp(name, "model.bin") ? s_pack_model : !strcmp(name, "texture.bin") ? s_pack_tex : NULL;
    const unsigned n = src == s_pack_model ? s_pack_model_size : s_pack_tex_size;
    if (strcmp(folder, "@pack/aya.test") || !src || n > max || !(*data = malloc(n))) return 0;
    memcpy(*data, src, n);
    *size = n;
    return 1;
}

static void w16(uint8_t *b, unsigned at, unsigned v) { b[at] = (uint8_t)v; b[at + 1] = (uint8_t)(v >> 8); }
static void w32(uint8_t *b, unsigned at, unsigned v) { w16(b, at, v & 0xFFFF); w16(b, at + 2, v >> 16); }

enum { SLOT = 3, MODEL = 0x200, ROW = 0x400 };

static void build_data(uint8_t *d) {
    static const short v[4][3] = {{0, -10, -10}, {0, -10, 10}, {0, 10, -10}, {0, 10, 10}};
    unsigned at = MODEL + 0x1C, i, k;
    w32(d, 4, 0x100);                                         /* directory */
    w32(d, 0x100 + 0x0C, 0x140 | 1u << 22);                   /* one model record */
    w32(d, 0x100 + 0x10, 0x160 | 1u << 22);                   /* one animation row */
    w32(d, 0x140 + 4, MODEL | (unsigned)SLOT << 24);
    w32(d, 0x160 + 4, ROW | 0x15u << 24); d[0x160 + 11] = SLOT;
    d[MODEL + 2] = 1; w16(d, MODEL + 6, 4); w16(d, MODEL + 8, 1); w16(d, MODEL + 0x18, 1);
    w16(d, at, 0); w16(d, at + 2, 4); d[at + 4] = 1; at += 12;              /* the part */
    for (i = 0; i < 4; ++i, at += 8) for (k = 0; k < 3; ++k) w16(d, at + 2 * k, (unsigned)(v[i][k] & 0xFFFF));
    at += 4 * 4;
    for (k = 0; k < 4; ++k) w16(d, at + 4 + 2 * k, k);                      /* the quad: 0 1 2 3 */
    at += 12 + (2 + 2 * 1 + 1) * 8;
    d[at] = 0; at += 4;                                                      /* hierarchy: part 0 */
    d[at] = 0; d[at + 1] = 0; w16(d, at + 2, 480u << 6);                     /* uv 0,0, a palette */
    d[at + 4] = 15; d[at + 5] = 0; w16(d, at + 6, 2u << 7 | 10u);            /* 16-bit page at x 640 */
    d[at + 8] = 0; d[at + 9] = 15; d[at + 12] = 15; d[at + 13] = 15;
    d[ROW] = 0; d[ROW + 1] = 0; d[ROW + 2] = 1;                              /* byte angles, 1 part, 1 frame */
    for (i = 0; i < 6; ++i) { d[ROW + 12 + 4 * i] = 1; d[ROW + 13 + 4 * i] = 0; }   /* all constant, 0 */
}

static void build_texture(uint8_t *t) {
    unsigned x, y;
    w32(t, 4, 0x40);
    w32(t, 0x40 + 0x28, 0x80 | 1u << 22);                     /* one TIM record */
    w32(t, 0x80 + 4, 0x100 | 16u << 24);                       /* pixels at 0x100, 16 rows */
    w32(t, 0x80 + 8, 16u | 640u << 10 | 0u << 21);             /* 16 wide at 640, 0 */
    for (y = 0; y < 16; ++y) for (x = 0; x < 16; ++x) w16(t, 0x100 + 2 * (y * 16 + x), x < 8 ? 0x001F : 0);
}

/* Every animation of an enemy, not only its idle (Bestiary animation switching): the slot's group
 * only, idle first, then by row id; a row identical to one kept is left out. Row ids differ per
 * creature on the disc, so only their order and the idle are relied on. */
static void test_all_animations(uint8_t *data, unsigned size, uint8_t *tex, unsigned tex_size) {
    static const struct { unsigned off, id, group, frames, mark; } rows[] = {
        {0x400, 4, SLOT, 3, 9}, {0x440, 2, SLOT, 1, 0}, {0x480, 0, SLOT, 1, 5},
        {0x4C0, 7, SLOT, 1, 0},          /* the same bytes as the idle: left out */
        {0x500, 1, SLOT + 1, 1, 3},      /* another slot's */
    };
    PeRoomBlobs room = {NULL, tex, data, 0, tex_size, size};
    PeModel m;
    int tr[3], i;
    uint16_t ang[1][3];
    memset(data, 0, size);
    build_data(data);
    w32(data, 0x100 + 0x10, 0x160 | 5u << 22);
    for (i = 0; i < 5; ++i) {
        const unsigned o = rows[i].off;
        w32(data, 0x160 + 12 * (unsigned)i + 4, o | rows[i].id << 24);
        data[0x160 + 12 * i + 11] = (uint8_t)rows[i].group;
        memcpy(data + o, data + ROW, 36);
        data[o + 2] = (uint8_t)rows[i].frames;
        data[o + 25] = (uint8_t)rows[i].mark;          /* part 0's first angle, a constant channel */
    }
    assert(pe_model_decode(&room, SLOT, &m));
    assert(m.anims && m.anim_count == 3 && pe_model_anim_count(&m) == 3);
    assert(pe_model_anim_id(&m, 0) == 2 && pe_model_anim_id(&m, 1) == 0 && pe_model_anim_id(&m, 2) == 4);
    assert(pe_model_anim_id(&m, 3) == -1 && pe_model_anim_id(&m, -1) == -1);
    assert(m.anim == m.anims[0].data && m.anim_size == m.anims[0].size && pe_model_frames(&m) == 1);
    assert(pe_model_frames_of(&m, 2) == 3 && pe_model_frames_of(&m, 0) == 1 && pe_model_frames_of(&m, 9) == 1);
    pe_model_frame_of(&m, 1, 0, tr, ang); assert(ang[0][0] == 5 * 16);
    pe_model_frame_of(&m, 2, 2, tr, ang); assert(ang[0][0] == 9 * 16);
    pe_model_frame_of(&m, 9, 0, tr, ang); assert(ang[0][0] == 0);    /* out of range: the idle */
    pe_model_free(&m);
    {   /* Drawing another animation: row id 0 (index 1) unturned but stepped 6 along x and z. Index 0
         * draws as before; index 1 moves the quad; in place, it stands where the idle does. */
        static uint8_t idle[32 * 32 * 4], other[32 * 32 * 4], placed[32 * 32 * 4];
        PeViewFit fit;
        PeImage a = {32, 32, idle}, b = {32, 32, other}, c = {32, 32, placed};
        PeView v = {0};
        data[0x480 + 25] = 0;
        w16(data, 0x480 + 14, 6); w16(data, 0x480 + 22, 6);
        w32(data, 0x140 + 4, MODEL | (unsigned)SLOT << 24);
        assert(pe_model_decode(&room, SLOT, &m) && pe_model_fit(&m, &fit));
        v.w = v.h = 32;
        assert(pe_model_render(&m, &fit, &v, &a));
        v.anim = 1; assert(pe_model_render(&m, &fit, &v, &b));
        v.in_place = 1; assert(pe_model_render(&m, &fit, &v, &c));
        assert(memcmp(idle, other, sizeof idle) != 0);
        assert(memcmp(idle, placed, sizeof idle) == 0);
        v.anim = 9; v.in_place = 0; assert(pe_model_render(&m, &fit, &v, &b));   /* out of range: the idle */
        assert(memcmp(idle, other, sizeof idle) == 0);
        pe_model_free(&m);
    }
    assert(!m.anims && !m.anim);
    /* The other slot's only row is its idle-less lowest. */
    w32(data, 0x140 + 4, MODEL | (unsigned)(SLOT + 1) << 24);
    assert(pe_model_decode(&room, SLOT + 1, &m));
    assert(m.anim_count == 1 && pe_model_anim_id(&m, 0) == 1 && m.anim[25] == 3);
    pe_model_free(&m);
    /* Players (bank slot 0) keep every row of the bundle, whatever its group: no 0x15 idle here, so
     * by id 0, 1, 2, 4 (row 7 is row 2's bytes again: left out). */
    w32(data, 0x140 + 4, MODEL);
    assert(pe_model_decode_player(&room, &m));
    assert(m.anims && pe_model_anim_count(&m) == 4);
    assert(pe_model_anim_id(&m, 0) == 0 && pe_model_anim_id(&m, 1) == 1 && pe_model_anim_id(&m, 2) == 2 && pe_model_anim_id(&m, 3) == 4);
    assert(pe_model_frames_of(&m, 3) == 3);
    pe_model_free(&m);
    /* No rows at all: still a model, with the one (rest) animation. */
    w32(data, 0x100 + 0x10, 0);
    assert(pe_model_decode(&room, 0, &m));
    assert(!m.anim && !m.anims && pe_model_anim_count(&m) == 1 && pe_model_frames_of(&m, 0) == 1);
    pe_model_free(&m);
}

/* A costume whose texture has a second page: its picture and colours go where its faces name them, for a
 * player only, and one whose ending lies about its size is read as having none. */
static void test_second_page(uint8_t *data, unsigned size, const uint8_t *tex, unsigned tex_size) {
    const unsigned total = tex_size + PE_SKIN_PAGE_BYTES + PE_SKIN_PAGES_END;
    uint8_t *file = calloc(total, 1);
    PeRoomBlobs room = {NULL, file, data, 0, total, size};
    PeModel m;
    unsigned i;
    assert(file);
    memcpy(file, tex, tex_size);
    for (i = 0; i < PE_SKIN_PAGE_HALFWORDS; ++i) w16(file, tex_size + 2 * i, i & 0xFFFF);
    for (i = 0; i < PE_SKIN_PAGE_COLOURS; ++i) w16(file, tex_size + 2 * (PE_SKIN_PAGE_HALFWORDS + i), 0x4000 + i);
    memcpy(file + total - 8, "PEXT", 4); w32(file, total - 4, 1);
    assert(pe_skin_pages(file, total) == 2);
    assert(pe_model_decode_player(&room, &m));
    for (i = 0; i < PE_SKIN_PAGE_HALFWORDS; ++i) assert(m.vram[(256 + i / 64) * 1024 + 896 + i % 64] == (i & 0xFFFF));
    for (i = 0; i < PE_SKIN_PAGE_COLOURS; ++i) assert(m.vram[(450 + i / 256) * 1024 + i % 256] == 0x4000 + i);
    assert(m.vram[640] == 0x001F);                                      /* the file's own picture too */
    pe_model_free(&m);
    assert(pe_model_decode(&room, 0, &m) && !m.vram[450 * 1024 + 1]);   /* an enemy's file has no pages */
    pe_model_free(&m);
    w32(file, total - 4, 7);
    assert(pe_skin_pages(file, total) == 0);
    assert(pe_model_decode_player(&room, &m) && !m.vram[450 * 1024 + 1]);
    pe_model_free(&m);
    free(file);
}

/* A held object (a gun) stored upright, as the hand holds it, is drawn laid level with its grip down;
 * other models, and a held one already level, are drawn as they are. The gun: a barrel 40 tall and 4
 * deep (z 0..4), and a grip 12 long at its top (y 0..10), toward +z or, mirrored, -z; and the same
 * with x and z swapped (thin along z instead of x). */
static void test_held_laid_level(void) {
    static int16_t verts[8][3];
    static PeModelFace faces[2];
    static PeModelPart part;
    static int8_t command[1] = {0};
    static uint8_t rgba[64 * 64 * 4];
    PeModel m;
    PeViewFit fit;
    PeImage img = {64, 64, rgba};
    PeView v = {0};
    int pass, i, x0, x1, y0, y1;
    for (pass = 0; pass < 4; ++pass) {
        const int sz = (pass & 1) ? -1 : 1, swap = (pass & 2) != 0, g = swap ? 0 : 2;
        const int16_t q[8][3] = {{0, 0, 0}, {0, 0, 4}, {0, 40, 0}, {0, 40, 4},          /* barrel */
                                 {0, 0, 4}, {0, 0, 16}, {0, 10, 4}, {0, 10, 16}};       /* grip */
        for (i = 0; i < 8; ++i) {
            verts[i][swap ? 2 : 0] = q[i][0], verts[i][1] = q[i][1];
            verts[i][g] = (int16_t)(sz * q[i][2]);
        }
        for (i = 0; i < 2; ++i) {
            memset(&faces[i], 0, sizeof faces[i]);
            faces[i].quad = 1;
            faces[i].v[0] = (uint16_t)(4 * i), faces[i].v[1] = (uint16_t)(4 * i + 1);
            faces[i].v[2] = (uint16_t)(4 * i + 2), faces[i].v[3] = (uint16_t)(4 * i + 3);
        }
        part.vertex_start = 0, part.vertex_count = 8, part.visible = 1, part.offset_z = 0;
        memset(&m, 0, sizeof m);
        m.parts = 1, m.verts = 8, m.faces = 2, m.commands = 1;
        m.part = &part, m.vert = verts, m.face = faces, m.command = command;
        assert(pe_model_fit(&m, &fit) && !fit.laid);                      /* not held: as it is */
        assert(fit.y1 - fit.y0 > 39.0f);
        m.held = 1;
        assert(pe_model_fit(&m, &fit) && fit.laid);
        assert(fit.y1 - fit.y0 < 17.0f && fit.radius > 19.0f);            /* its length lies level */
        assert(fit.lay[1][g] == (float)sz);                               /* the grip's end goes down */
        assert(fit.lay[0][1] != 0);                                       /* its length goes across (x) */
        {   /* a rotation, not a mirror */
            const float (*r)[3] = (const float (*)[3])fit.lay;
            const float det = r[0][0] * (r[1][1] * r[2][2] - r[1][2] * r[2][1]) - r[0][1] * (r[1][0] * r[2][2] - r[1][2] * r[2][0])
                            + r[0][2] * (r[1][0] * r[2][1] - r[1][1] * r[2][0]);
            assert(det > 0.99f && det < 1.01f);
        }
        v.w = v.h = 64;
        v.yaw = 3072;                                                     /* the stage's front view */
        assert(pe_model_render(&m, &fit, &v, &img));                      /* side on: wider than tall */
        x0 = y0 = 64, x1 = y1 = -1;
        for (i = 0; i < 64 * 64; ++i)
            if (rgba[4 * i + 3]) {
                const int x = i % 64, y = i / 64;
                if (x < x0) x0 = x;
                if (x > x1) x1 = x;
                if (y < y0) y0 = y;
                if (y > y1) y1 = y;
            }
        assert(x1 - x0 > 2 * (y1 - y0));
    }
    for (i = 0; i < 8; ++i) { const int16_t y = verts[i][1]; verts[i][1] = verts[i][2]; verts[i][2] = y; }
    assert(pe_model_fit(&m, &fit) && !fit.laid);                          /* held, but level already */
}

/* Damaged data never crashes the viewer (hardening, 2026-12-06): thousands of corrupted copies of a
 * bundle (flipped bytes, extreme counts and offsets, cut short) go through every decoder, every
 * animation's frames and a render of each, in and out of range. Nothing is asserted about what
 * decodes: only that nothing reads or writes outside its buffers (run it under a sanitizer to be
 * sure). With PE_MODEL_SKIN_ROOT, real skins (Aya's layout, 16 rows) are damaged the same way. */
static uint32_t s_fuzz = 0x9E3779B9u;
static uint32_t fuzz_next(void) {
    s_fuzz ^= s_fuzz << 13; s_fuzz ^= s_fuzz >> 17; s_fuzz ^= s_fuzz << 5;
    return s_fuzz;
}

static void fuzz_mutate(uint8_t *b, unsigned *size) {
    static const unsigned extremes[] = {0, 1, 0x7F, 0x80, 0xFF, 0x7FFF, 0x8000, 0xFFFF, 0xFFFFFFFFu, 0x7FFFFFFFu, 0x3FFFFFu};
    const unsigned edits = 1 + fuzz_next() % 8;
    unsigned e;
    for (e = 0; e < edits && *size >= 4; ++e) {
        const unsigned at = fuzz_next() % (*size - 3), kind = fuzz_next() % 6;
        const unsigned x = extremes[fuzz_next() % (sizeof extremes / sizeof extremes[0])];
        if (kind == 0) b[at] = (uint8_t)fuzz_next();
        else if (kind == 1) b[at] ^= (uint8_t)(1u << (fuzz_next() % 8));
        else if (kind == 2) w16(b, at, x & 0xFFFF);
        else if (kind == 3) w32(b, at, x);
        else if (kind == 4) w32(b, 4, 0x100 + (fuzz_next() % 0x40) * 4);   /* the directory moved */
        else *size = 4 + fuzz_next() % *size;                 /* cut short */
    }
}

static void fuzz_exercise(PeModel *m) {
    static uint8_t rgba[24 * 24 * 4];
    PeImage img = {24, 24, rgba};
    PeViewFit fit;
    int tr[3], a, f, count = pe_model_anim_count(m);
    uint16_t (*ang)[3] = calloc((size_t)(m->parts > 0 ? m->parts : 1), sizeof *ang);
    assert(ang && count >= 1);
    (void)pe_model_anim_id(m, -1); (void)pe_model_anim_id(m, count);
    for (a = -1; a <= count && a < 40; ++a) {              /* every animation, and one either side */
        const int frames = pe_model_frames_of(m, a);
        assert(frames >= 1);
        for (f = -1; f <= frames; f += frames > 2 ? frames / 2 : 1) pe_model_frame_of(m, a, f, tr, ang);
        pe_model_frame_of(m, a, 0x7FFFFFFF, tr, ang);
    }
    if (pe_model_fit(m, &fit))
        for (a = 0; a < 4; ++a) {
            PeView v;
            memset(&v, 0, sizeof v);
            v.w = img.w; v.h = img.h;
            v.yaw = (int)(fuzz_next() & 4095);
            v.frame = (int)fuzz_next();
            v.anim = a == 3 ? (int)(fuzz_next() % 100) - 50 : (int)(fuzz_next() % (unsigned)(count + 1));
            v.in_place = (int)(fuzz_next() & 1);
            v.silhouette = a == 2;
            (void)pe_model_render(m, &fit, &v, &img);
        }
    free(ang);
}

static void fuzz_bundle(const uint8_t *base, unsigned base_size, const uint8_t *tex, unsigned tex_size,
                        int slot, unsigned rounds, unsigned *decoded) {
    uint8_t *b = malloc(base_size), *t = malloc(tex_size);
    unsigned r;
    assert(b && t);
    for (r = 0; r < rounds; ++r) {
        unsigned size = base_size, tsize = tex_size;
        PeRoomBlobs room;
        PeModel m;
        memcpy(b, base, base_size);
        memcpy(t, tex, tex_size);
        fuzz_mutate(b, &size);
        if (r % 4 == 0) fuzz_mutate(t, &tsize);
        room.scratch = NULL; room.scratch_size = 0;
        room.texture = t; room.texture_size = tsize;
        room.data = b; room.data_size = size;
        memset(&m, 0, sizeof m);
        if (pe_model_decode(&room, slot, &m)) { ++*decoded; fuzz_exercise(&m); }
        pe_model_free(&m);
        memset(&m, 0, sizeof m);
        if (pe_model_decode_player(&room, &m)) { ++*decoded; fuzz_exercise(&m); }
        pe_model_free(&m);
        memset(&m, 0, sizeof m);
        if (pe_model_decode_held_gun(&room, &m)) { ++*decoded; fuzz_exercise(&m); }
        pe_model_free(&m);
        {
            char why[96];
            PeSkinFiles files;
            memset(&files, 0, sizeof files);
            files.model = b; files.model_size = size; files.texture = t; files.texture_size = tsize;
            files.rooms = b; files.rooms_size = size;
            (void)pe_model_check_skin(&files, why, sizeof why);
        }
    }
    free(b);
    free(t);
}

static uint8_t *fuzz_read(const char *root, const char *folder, const char *name, unsigned *size) {
    char path[1200];
    FILE *f;
    long n;
    uint8_t *data;
    snprintf(path, sizeof path, "%s/pe_skins/%s/%s", root, folder, name);
    if (!(f = fopen(path, "rb"))) return NULL;
    if (fseek(f, 0, SEEK_END) || (n = ftell(f)) <= 0 || fseek(f, 0, SEEK_SET) || !(data = malloc((size_t)n))) { fclose(f); return NULL; }
    if (fread(data, 1, (size_t)n, f) != (size_t)n) { free(data); fclose(f); return NULL; }
    fclose(f);
    *size = (unsigned)n;
    return data;
}

static void test_damaged_data(void) {
    static uint8_t data[0x800], tex[0x400];
    static const struct { unsigned off, id, group, frames; } rows[] = {
        {0x400, 0x15, SLOT, 3}, {0x440, 2, SLOT, 1}, {0x480, 0, SLOT, 5}, {0x4C0, 7, SLOT + 1, 2},
    };
    const char *root = getenv("PE_MODEL_SKIN_ROOT");
    const char *rounds_env = getenv("PE_MODEL_FUZZ_ROUNDS");
    const unsigned rounds = rounds_env ? (unsigned)strtoul(rounds_env, NULL, 10) : 3000u;
    unsigned decoded = 0, real = 0, i;
    memset(data, 0, sizeof data);
    build_data(data);
    build_texture(tex);
    w32(data, 0x100 + 0x10, 0x160 | 4u << 22);
    for (i = 0; i < 4; ++i) {
        w32(data, 0x160 + 12 * i + 4, rows[i].off | rows[i].id << 24);
        data[0x160 + 12 * i + 11] = (uint8_t)rows[i].group;
        memcpy(data + rows[i].off, data + ROW, 36);
        data[rows[i].off + 2] = (uint8_t)rows[i].frames;
    }
    fuzz_bundle(data, sizeof data, tex, sizeof tex, SLOT, rounds, &decoded);
    if (root) {
        static const char *folders[] = {"harlequin", "baker"};
        for (i = 0; i < 2; ++i) {
            unsigned ms = 0, ts = 0;
            uint8_t *model = fuzz_read(root, folders[i], "model.bin", &ms), *texture = fuzz_read(root, folders[i], "texture.bin", &ts);
            if (model && texture) { fuzz_bundle(model, ms, texture, ts, 0, rounds / 4, &decoded); ++real; }
            free(model);
            free(texture);
        }
    }
    printf("Damaged data: %u rounds (%u real skins), %u decoded and drawn, no crash\n", rounds, real, decoded);
}

int main(void) {
    static uint8_t data[0x800], tex[0x400], rgba[32 * 32 * 4];
    PeRoomBlobs room = {NULL, tex, data, 0, sizeof tex, sizeof data};
    PeModel m;
    PeViewFit fit;
    PeImage img = {32, 32, rgba};
    PeView view = {32, 32, 0, 0, 0, 0, 0};
    int i, red = 0, clear = 0, drawn;
    build_data(data);
    build_texture(tex);
    assert(pe_model_decode(&room, SLOT, &m));
    assert(m.parts == 1 && m.verts == 4 && m.faces == 1 && m.face[0].quad && m.face[0].textured);
    assert(m.anim && pe_model_frames(&m) == 1);
    assert(!pe_model_decode(&room, SLOT + 1, &(PeModel){0}));             /* no model in that slot */
    assert(pe_model_fit(&m, &fit) && fit.radius > 9.9f && fit.radius < 10.1f && fit.y0 < -9.9f && fit.y1 > 9.9f);
    assert(pe_model_render(&m, &fit, &view, &img));
    for (i = 0; i < 32 * 32; ++i) {
        if (rgba[4 * i + 3] == 255 && rgba[4 * i] > 200 && rgba[4 * i + 1] == 0) ++red;
        if (rgba[4 * i + 3] == 0) ++clear;
    }
    assert(red > 150 && clear > 150);                       /* half the quad red, half see-through */
    view.yaw = 1024;                                        /* a quarter turn: the quad edge-on */
    assert(pe_model_render(&m, &fit, &view, &img));
    for (i = 0, drawn = 0; i < 32 * 32; ++i) drawn += rgba[4 * i + 3] != 0;
    assert(drawn < 40);
    view.yaw = 0; view.silhouette = 1; view.silhouette_rgb = 0x101018;   /* the shape only */
    assert(pe_model_render(&m, &fit, &view, &img));
    for (i = 0, drawn = 0; i < 32 * 32; ++i)
        if (rgba[4 * i + 3]) { assert(rgba[4 * i] == 0x10 && rgba[4 * i + 2] == 0x18); ++drawn; }
    assert(drawn == red);
    pe_model_free(&m);
    /* Player idle is 0x15, not enemy idle 2. Player rows do not use enemy group IDs. */
    w32(data,0x144,MODEL); data[0x16B]=99;
    w32(data,0x110,0x160 | 2u<<22);
    w32(data,0x170,0x500 | 2u<<24); data[0x177]=0;
    memcpy(data+0x500,data+ROW,36); data[0x500+13]=7;
    assert(pe_model_decode_player(&room,&m));
    assert(m.anim && m.anim[13]==0); /* the 0x15 idle first, then the other row */
    assert(pe_model_anim_count(&m)==2 && pe_model_anim_id(&m,0)==0x15 && pe_model_anim_id(&m,1)==2 && m.anims[1].data[13]==7);
    pe_model_free(&m);
    assert(pe_model_decode(&room,0,&m)); /* enemy slot grouping and idle 2 remain unchanged */
    assert(m.anim && m.anim[13]==7); pe_model_free(&m);
    /* Cache keys include folder contents and retain their own folder string. */
    char path[1200], folder[32]="first";
    FILE *file;
    for (int i=0;i<2;++i) {
        char rel[128];
        snprintf(rel,sizeof rel,"pe_skins/%s",i ? "second" : "first");
        assert(!pe_mod_path(path,sizeof path,rel) && SDL_CreateDirectory(path));
        snprintf(rel,sizeof rel,"pe_skins/%s/model.bin",i ? "second" : "first");
        assert(!pe_mod_path(path,sizeof path,rel));
        file=fopen(path,"wb");assert(file && fwrite(data,1,sizeof data,file)==sizeof data);fclose(file);
        snprintf(rel,sizeof rel,"pe_skins/%s/texture.bin",i ? "second" : "first");
        assert(!pe_mod_path(path,sizeof path,rel));
        file=fopen(path,"wb");assert(file && fwrite(tex,1,sizeof tex,file)==sizeof tex);fclose(file);
    }
    PeModelSource src={.kind=PE_MODEL_SKIN,.folder=folder};
    const PeModel *first=pe_model_load(&src); assert(first && first->anim && first->vram);
    strcpy(folder,"second"); const PeModel *second=pe_model_load(&src); assert(second && second!=first);
    src.folder="first"; assert(pe_model_load(&src)==first);
    pe_model_release_all();
    for (int i=0;i<2;++i) {
        const char *files[]={"model.bin","texture.bin",".pe-skin.lock"};
        for (int j=0;j<3;++j) {
            char rel[128];snprintf(rel,sizeof rel,"pe_skins/%s/%s",i ? "second" : "first",files[j]);
            assert(!pe_mod_path(path,sizeof path,rel) && SDL_RemovePath(path));
        }
        char rel[128];snprintf(rel,sizeof rel,"pe_skins/%s",i ? "second" : "first");
        assert(!pe_mod_path(path,sizeof path,rel) && SDL_RemovePath(path));
    }
    assert(!pe_mod_path(path,sizeof path,"pe_skins") && SDL_RemovePath(path));
    assert(!pe_mod_path(path,sizeof path,"") && SDL_RemovePath(path));
    assert(!pe_model_load(&src));             /* missing assets fail cleanly */
    src.folder=NULL; src.map=12;
    assert(!pe_model_load(&src) && player_reads==1); /* no disc: no live actor fallback */
    /* A character pack's costume previews through the reader its owner sets; none set, none shown. */
    src.folder="@pack/aya.test";
    s_pack_model=data; s_pack_model_size=sizeof data; s_pack_tex=tex; s_pack_tex_size=sizeof tex;
    assert(!pe_model_load(&src));
    pe_model_skin_set_reader(pack_read);
    assert(pe_model_load(&src) && pe_model_load(&src)->anim);
    src.folder="@pack/other"; assert(!pe_model_load(&src));
    pe_model_release_all();
    pe_model_skin_set_reader(NULL);
    /* Skin structure (check_skins_struct.py): this one-part model isn't Aya's layout; a model that
     * doesn't decode says so. */
    {
        char why[96];
        PeSkinFiles f = {0};
        f.model=data; f.model_size=sizeof data; f.texture=tex; f.texture_size=sizeof tex;
        assert(!pe_model_check_skin(&f,why,sizeof why) && strstr(why,"only 1 parts"));
        f.model=tex; f.model_size=sizeof tex;
        assert(!pe_model_check_skin(&f,why,sizeof why) && strstr(why,"doesn't decode"));
    }
    if (getenv("PE_MODEL_SKIN_ROOT")) {
        static const char *folders[]={"harlequin","baker","maya"};
        real_assets=1;
        for (i=0;i<3;++i) {
            src.folder=folders[i];
            const PeModel *skin=pe_model_load(&src); assert(skin && skin->anim && pe_model_fit(skin,&fit));
            assert(pe_model_frames(skin)>=1); /* player idle may intentionally be a single pose */
            assert(pe_model_anim_id(skin,0)==0x15);
            printf("Real skin preview decoded: %s (%d parts, %d idle frames, %d animations)\n",folders[i],skin->parts,pe_model_frames(skin),pe_model_anim_count(skin));
        }
        pe_model_release_all();
    }
    test_all_animations(data, sizeof data, tex, sizeof tex);
    test_held_laid_level();
    memset(data,0,sizeof data); build_data(data); build_texture(tex);
    w32(data,0x144,MODEL); data[0x16B]=99;          /* a player's: slot 0, its idle row */
    test_second_page(data, sizeof data, tex, sizeof tex);
    test_damaged_data();
    puts("Model checks passed: decode, slot lookup, idle row, all animations (enemies and players), held models laid level, damaged data, fit, texture, see-through texels, turning, silhouette.");
    return 0;
}
