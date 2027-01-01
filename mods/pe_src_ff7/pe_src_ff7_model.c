/* Final Fantasy VII (PS1) people: battle models (ENEMY6/<NAME>.LZS) and field models
 * (FIELD/<NAME>.BCX), read into RE2's human skeleton as Dino Crisis's Regina is. Read only.
 * docs/IMPORT_FF7_FF8.md has the design; layouts checked on the NTSC-U disc 1, with the
 * Qhimm/FFRTT wiki ("FF7/Battle model format (PSX)", "FF7/Field/BCX") and ff7-decomp
 * (Xeeynamo/ff7-decomp: BattleModelAnimReadBitStream, FieldModelBone/Part/Animation) consulted.
 *
 * Battle (after LZS): u32 sections, u32 offsets. Section 0: u32 bones, 8 zero bytes, per bone
 *   u16 parent (1-based, 0 = the root), s16 length, u32 mesh offset (0: none; from the section's
 *   start). A mesh: u32 vertex bytes, vertices (s16 x y z, pad), then four lists, each u16 count,
 *   u16 flags: textured triangles (16 B: u16 index x 8 [3], pad, u0 v0, CLUT, u1 v1, u2 v2),
 *   textured quads (20 B: [4], u0 v0, CLUT, u1 v1, u2 v2, u3 v3, pad), colour triangles (20 B:
 *   [4], RGB+code x 3) and colour quads (24 B: [4], RGB+code x 4). Section 1 is the model's
 *   settings, 2 its first animation; the TIM (the face) and one section per weapon follow the
 *   animations.
 * Battle animation: u16 frames, u16 bytes, u8 key, then a bit stream (most significant bit
 *   first); frame 0 is the root's position (3 x 16 bits, signed) and, for the root and each
 *   bone, three angles of 12 - key bits (signed, shifted left by key; 4096 a turn), applied
 *   Y * X * Z. A bone sits at its parent's end: the parent's length along its own z.
 * Field (after LZS): u32 size, u32 offset of the models header (36 B: u8 bones, parts and
 *   animations at 2..4, u16 parts and animations offsets at 24 and 26 from the header's end,
 *   u32 skeleton pointer at 28). Bones: s16 length (the offset from the parent's origin along the
 *   parent's z), s8 parent (-1 root), u8 has a part. Parts (32 B): u8 flags, bone, vertices,
 *   texture coordinates, then counts of eight polygon kinds (textured Gouraud quads and
 *   triangles, textured flat quads and triangles, flat triangles and quads, Gouraud triangles
 *   and quads), u16 polygons offset at 14, u32 data pointer at 24: u32 flags, then the
 *   vertices (8 B each). Animation 0 (16 B header, data pointer at 12): per bone 8 B, u8 flags,
 *   rx ry rz (u8, << 4 for 4096 a turn, when its flag bit is clear), tx ty tz (indexes into the
 *   static translations, 0xFF: none). The textured faces are the eyes and mouth, from
 *   FIELD.TDB (face_picture); without it they keep their own colour.
 *
 * Battle models face -x and are turned a quarter to face -z as RE's do ((x, y, z) ->
 * (-z, y, x)); field models already face -z. Both are scaled to RE's size (one constant per
 * format). The pose is frame 0 of the first animation, baked into the vertices; each face goes to
 * the RE part of its bone, or of its nearest ancestor among the 15 (toes, hair). */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pe_imp.h"
#include "pe_imp_rig.h"
#include "pe_src_ff7.h"

#define BONES_MAX 64
#define VERTS_MAX 1024
#define RE 15
#define BATTLE_SCALE 3.0
#define FIELD_SCALE 4.0

typedef struct { const uint8_t *b; uint32_t size; } Buf;
static int ok(const Buf *x, uint64_t at, uint64_t len) { return at <= x->size && len <= x->size - at; }
static unsigned u16at(const Buf *x, uint32_t at) { return x->b[at] | x->b[at + 1] << 8; }
static uint32_t u32at(const Buf *x, uint32_t at) { return u16at(x, at) | (uint32_t)u16at(x, at + 2) << 16; }
static int16_t s16at(const Buf *x, uint32_t at) { return (int16_t)u16at(x, at); }

/* ---- a skeleton posed in doubles ---- */
typedef struct {
    int bones, parent[BONES_MAX];
    double rot[BONES_MAX][3][3], at[BONES_MAX][3];       /* each bone's world turn and origin */
    double tip[BONES_MAX][3];                            /* battle: each bone's far end; field: its origin */
} Pose;

/* A layout entry: a bone (its origin is the part's joint), or END + a bone: a part with no bone
 * of its own (Barret's and Tifa's left hands are part of the forearm), its joint at that bone's
 * far end (a field bone has none: its origin). It owns no faces. */
#define END 100
static const double *joint_at(const Pose *p, int m) { return m >= END ? p->tip[m - END] : p->at[m]; }

static void mul(const double a[3][3], const double b[3][3], double o[3][3]) {
    double t[3][3];
    for (int i = 0; i < 3; i++) for (int j = 0; j < 3; j++) t[i][j] = a[i][0] * b[0][j] + a[i][1] * b[1][j] + a[i][2] * b[2][j];
    memcpy(o, t, sizeof t);
}

/* angles in 4096ths of a turn, Y * X * Z (the PS1's RotMatrixYXZ) */
static void turn_yxz(const int a[3], double o[3][3]) {
    const double k = 2 * 3.14159265358979323846 / 4096;
    double cx = cos(a[0] * k), sx = sin(a[0] * k), cy = cos(a[1] * k), sy = sin(a[1] * k), cz = cos(a[2] * k), sz = sin(a[2] * k);
    double rx[3][3] = {{1, 0, 0}, {0, cx, -sx}, {0, sx, cx}}, ry[3][3] = {{cy, 0, sy}, {0, 1, 0}, {-sy, 0, cy}};
    double rz[3][3] = {{cz, -sz, 0}, {sz, cz, 0}, {0, 0, 1}};
    mul(ry, rx, o), mul(o, rz, o);
}

static void apply(const Pose *p, int b, const double v[3], double o[3]) {
    for (int i = 0; i < 3; i++) o[i] = p->at[b][i] + p->rot[b][i][0] * v[0] + p->rot[b][i][1] * v[1] + p->rot[b][i][2] * v[2];
}

/* ---- the model being built: faces gathered per RE part, in pose (source units, model frame) ---- */
typedef struct { PeImpFace *f; uint32_t count, cap; } List;
typedef struct {
    List part[RE][2];                                    /* triangles, quads */
    double joint[RE][3];
    int turn;                                            /* battle: a quarter turn to face -z */
    double scale;
} Build;

static int push(List *l, const PeImpFace *f) {
    if (l->count == l->cap) {
        uint32_t cap = l->cap ? l->cap * 2 : 32;
        PeImpFace *g = realloc(l->f, cap * sizeof *g);
        if (!g) return -1;
        l->f = g, l->cap = cap;
    }
    l->f[l->count++] = *f;
    return 0;
}

static void to_re(const Build *b, const double w[3], double o[3]) {
    double x = b->turn ? -w[2] : w[0], z = b->turn ? w[0] : w[2];
    o[0] = x * b->scale, o[1] = w[1] * b->scale, o[2] = z * b->scale;
}

/* A face from posed corners `w` (k of them), into RE part `r`, relative to its joint. */
static int add_face(Build *b, int r, double w[4][3], int k, const PeImpFace *src) {
    PeImpFace f = *src;
    double v[4][3];
    for (int j = 0; j < k; j++) {
        to_re(b, w[j], v[j]);
        for (int c = 0; c < 3; c++) {
            double d = v[j][c] - b->joint[r][c];
            if (d < -32768 || d > 32767) return -1;
            f.v[j][c] = (int16_t)lround(d);
        }
    }
    double a[3], e[3], nrm[3];                          /* outward: FF7's corners run the other way round */
    for (int c = 0; c < 3; c++) a[c] = v[2][c] - v[0][c], e[c] = v[1][c] - v[0][c];
    nrm[0] = a[1] * e[2] - a[2] * e[1], nrm[1] = a[2] * e[0] - a[0] * e[2], nrm[2] = a[0] * e[1] - a[1] * e[0];
    double len = sqrt(nrm[0] * nrm[0] + nrm[1] * nrm[1] + nrm[2] * nrm[2]);
    for (int j = 0; j < k; j++) for (int c = 0; c < 3; c++) f.n[j][c] = len > 0 ? (int16_t)lround(nrm[c] / len * 4096) : 0;
    return push(&b->part[r][k == 4], &f);
}

/* RE's part for each source bone: its own, or its nearest ancestor's among `map` (none: the waist) */
static void owners(const Pose *p, const int map[RE], int owner[BONES_MAX]) {
    for (int k = 0; k < p->bones; k++) {
        owner[k] = -1;
        for (int b = k; b >= 0 && owner[k] < 0; b = p->parent[b])
            for (int r = 0; r < RE; r++) if (map[r] == b) owner[k] = r;
        if (owner[k] < 0) owner[k] = 1;                 /* a chain of its own (a skirt, a cape): the waist */
    }
}

/* Which chain is the right side: RE's right arm (9-11) and leg (2-4) are on -x once facing -z. */
static void sides(Build *b, const Pose *p, int map[RE]) {
    double l[3], r[3];
    to_re(b, joint_at(p, map[9]), r), to_re(b, joint_at(p, map[12]), l);
    if (r[0] > l[0]) for (int i = 0; i < 3; i++) { int t = map[9 + i]; map[9 + i] = map[12 + i], map[12 + i] = t; }
    to_re(b, joint_at(p, map[2]), r), to_re(b, joint_at(p, map[5]), l);
    if (r[0] > l[0]) for (int i = 0; i < 3; i++) { int t = map[2 + i]; map[2 + i] = map[5 + i], map[5 + i] = t; }
}

/* ---- the fighting stance undone: the chest and head over the hips ---- */
static double heading(const double v[3]) { return atan2(v[2], v[0]); }

/* The bones of parts `first` to `last`, and `also`, turned about the upright line through `at`. */
static void turn_parts(Pose *p, const int owner[BONES_MAX], int first, int last, int also, const double at[3], double a) {
    const double q[3][3] = {{cos(a), 0, -sin(a)}, {0, 1, 0}, {sin(a), 0, cos(a)}}, pivot[3] = {at[0], at[1], at[2]};
    for (int k = 0; k < p->bones; k++) {
        if ((owner[k] < first || owner[k] > last) && owner[k] != also) continue;
        mul(q, p->rot[k], p->rot[k]);
        for (int e = 0; e < 2; e++) {
            double *o = e ? p->tip[k] : p->at[k];
            const double x = o[0] - pivot[0], z = o[2] - pivot[2];
            o[0] = pivot[0] + q[0][0] * x + q[0][2] * z, o[2] = pivot[2] + q[2][0] * x + q[2][2] * z;
        }
    }
}

/* From the part on one side to its twin, level. */
static double across(const Pose *p, const int map[RE], int right, int left) {
    double d[3];
    for (int c = 0; c < 3; c++) d[c] = joint_at(p, map[left])[c] - joint_at(p, map[right])[c];
    return heading(d);
}

/* Battle models are read in their stance, side on to the enemy. A costume keeps the turn its model's
 * chest and head have from the hips, so here the shoulders come square with the hips. */
static void square_shoulders(Pose *p, const int map[RE], const int owner[BONES_MAX]) {
    turn_parts(p, owner, 8, 14, 0, joint_at(p, map[0]), across(p, map, 2, 5) - across(p, map, 9, 12));
}

/* The head the way the hips face; `face`: the way its eyes do, as posed. */
static void face_forward(Pose *p, const int map[RE], const int owner[BONES_MAX], const double face[3]) {
    const double quarter = 3.14159265358979323846 / 2;
    double a = across(p, map, 2, 5) + quarter - heading(face);
    if (cos(a) < 0) a += 2 * quarter;                        /* in front of the hips, not behind them */
    if (face[0] || face[2]) turn_parts(p, owner, 8, 8, 8, joint_at(p, map[8]), a);
}

/* RE2's tree: each part's parent (pe_imp_fit.c) */
static const int16_t k_re_parent[RE] = {-1, 0, 1, 2, 3, 1, 5, 6, 0, 0, 9, 10, 0, 12, 13};

static int finish(Build *b, PeImpModel *m, uint8_t *image, uint32_t w, uint32_t h, uint16_t (*pal)[256], uint32_t rows,
                  char *why, size_t n) {
    memset(m, 0, sizeof *m);
    m->bones = m->parts = RE;
    m->parent = malloc(RE * sizeof *m->parent);
    m->rel = calloc(RE, sizeof *m->rel), m->pos = calloc(RE, sizeof *m->pos);
    m->part = calloc(RE, sizeof *m->part);
    if (!m->parent || !m->rel || !m->pos || !m->part) { free(image), free(pal); snprintf(why, n, "out of memory"); return -1; }
    for (int r = 0; r < RE; r++) {
        m->parent[r] = k_re_parent[r];
        for (int c = 0; c < 3; c++) {
            m->pos[r][c] = (int32_t)lround(b->joint[r][c]);
            m->rel[r][c] = m->pos[r][c] - (k_re_parent[r] >= 0 ? m->pos[k_re_parent[r]][c] : 0);
        }
        m->part[r].tri = b->part[r][0].f, m->part[r].tris = b->part[r][0].count;
        m->part[r].quad = b->part[r][1].f, m->part[r].quads = b->part[r][1].count;
        b->part[r][0].f = b->part[r][1].f = NULL;
    }
    m->image = image, m->w = w, m->h = h, m->pal = pal, m->pal_rows = rows;
    return pe_imp_model_check(m, why, n);
}

static void build_free(Build *b) {
    for (int r = 0; r < RE; r++) free(b->part[r][0].f), free(b->part[r][1].f);
}

/* A 1 x 1 picture for models drawn only in colour (the fit layer bakes their colours). */
static int blank_picture(uint8_t **image, uint16_t (**pal)[256]) {
    *image = calloc(1, 1), *pal = calloc(1, sizeof **pal);
    return *image && *pal ? 0 : -1;
}

/* ---- the skeleton layouts read so far: the parent list (as stored), then RE part -> bone ---- */
typedef struct { int bones; int8_t parent[BONES_MAX]; int map[RE]; } Layout;
/* Each from the disc, a person's reading of which bone is which (parts with faces, where each bone
 * sits in frame 0). Bones a table leaves out (hair, ribbons, Vincent's cape strips, Aerith's
 * skirt) go with their nearest listed ancestor, or the waist.
 * Battle, parents 1-based (0: the root). */
static const Layout k_battle[] = {
    /* Cloud (CLOUD, HICLOUD) */
    {23, {0, 1, 2, 1, 4, 5, 6, 7, 1, 9, 10, 11, 12, 0, 14, 15, 16, 17, 0, 19, 20, 21, 22},
     {1, 0, 14, 15, 16, 19, 20, 21, 2, 5, 6, 7, 10, 11, 12}},
    /* Barret (BARRETT, 2-4: his gun-arms); the left forearm carries the hand */
    {22, {0, 1, 2, 1, 4, 5, 6, 7, 1, 9, 10, 11, 0, 13, 14, 15, 16, 0, 18, 19, 20, 21},
     {1, 0, 13, 14, 15, 18, 19, 20, 2, 5, 6, 7, 10, 11, END + 11}},
    /* Tifa: the torso is a root of its own, the waist another; the hair hangs from the head; the
     * left forearm carries the hand */
    {32, {0, 1, 2, 3, 4, 5, 6, 7, 0, 9, 10, 11, 12, 13, 14, 15, 9, 17, 18, 19, 20, 21, 22, 0, 24, 25, 26, 27, 0, 29, 30, 31},
     {0, 8, 11, 12, 13, 18, 19, 20, 1, 25, 26, 27, 30, 31, END + 31}},
    /* Aerith (EARITH): her braid from the head, the skirt's front a root chain */
    {31, {0, 1, 2, 3, 4, 5, 6, 7, 1, 9, 10, 11, 12, 1, 14, 15, 16, 17, 0, 19, 20, 21, 22, 0, 24, 25, 0, 27, 28, 29, 30},
     {1, 0, 19, 20, 21, 27, 28, 29, 2, 10, 11, 12, 15, 16, 17}},
    /* Yuffie (YUFI): the headband's ribbons from the head */
    {31, {0, 1, 2, 3, 4, 4, 1, 7, 8, 9, 10, 10, 7, 13, 1, 15, 16, 17, 18, 0, 20, 21, 22, 23, 24, 0, 26, 27, 28, 29, 30},
     {1, 0, 20, 21, 22, 26, 27, 28, 2, 8, 9, 11, 16, 17, 18}},
    /* Vincent (VINSENT, 2-3): the torso a root, four cape strips from it, the hips another root */
    {47, {0, 1, 2, 3, 4, 5, 2, 7, 8, 1, 10, 11, 12, 13, 10, 15, 16, 17, 10, 19, 20, 21, 10, 23, 24, 25, 0, 27, 28, 29, 30, 31, 27,
          33, 34, 35, 36, 0, 38, 39, 40, 41, 0, 43, 44, 45, 46},
     {0, 26, 28, 29, 30, 33, 34, 35, 1, 39, 40, 41, 44, 45, 46}},
    /* Cid */
    {29, {0, 1, 2, 3, 1, 5, 6, 7, 8, 1, 10, 11, 1, 13, 14, 15, 16, 0, 18, 19, 20, 21, 22, 0, 24, 25, 26, 27, 28},
     {1, 0, 18, 19, 20, 24, 25, 26, 2, 6, 7, 8, 14, 15, 16}},
};
/* Field, parents as stored (-1: the root) */
static const Layout k_field[] = {
    /* Cloud, Barret (BALLET), Cid */
    {22, {-1, 0, 1, 2, 1, 4, 5, 6, 7, 1, 9, 10, 11, 12, 0, 14, 15, 16, 0, 18, 19, 20},
     {2, 1, 15, 16, 17, 19, 20, 21, 3, 6, 7, 8, 11, 12, 13}},
    /* Tifa */
    {25, {-1, 0, 1, 2, 3, 4, 1, 6, 7, 8, 8, 10, 1, 12, 13, 14, 15, 0, 17, 18, 19, 0, 21, 22, 23},
     {2, 1, 18, 19, 20, 22, 23, 24, 3, 8, 10, 11, 14, 15, 16}},
    /* Aerith (EARITH) */
    {24, {-1, 0, 1, 2, 3, 4, 1, 6, 7, 8, 9, 1, 11, 12, 13, 14, 0, 16, 17, 18, 0, 20, 21, 22},
     {2, 1, 17, 18, 19, 21, 22, 23, 3, 8, 9, 10, 13, 14, 15}},
    /* Yuffie (YUFI) */
    {25, {-1, 0, 1, 2, 3, 4, 4, 1, 7, 8, 9, 10, 1, 12, 13, 14, 15, 0, 17, 18, 19, 0, 21, 22, 23},
     {2, 1, 18, 19, 20, 22, 23, 24, 3, 9, 10, 11, 14, 15, 16}},
    /* Vincent */
    {26, {-1, 0, 1, 2, 3, 4, 2, 6, 1, 8, 9, 10, 11, 1, 13, 14, 15, 16, 0, 18, 19, 20, 0, 22, 23, 24},
     {2, 1, 19, 20, 21, 23, 24, 25, 3, 10, 11, 12, 15, 16, 17}},
};

static const Layout *layout(const Layout *t, int count, int bones, const int *parent) {
    for (int i = 0; i < count; i++) {
        if (t[i].bones != bones) continue;
        int same = 1;
        for (int k = 0; k < bones && same; k++) same = t[i].parent[k] == parent[k];
        if (same) return &t[i];
    }
    return NULL;
}

/* ---- battle ---- */
typedef struct { const Buf *x; uint32_t bit, end; int bad; } Bits;
static int bits(Bits *s, int count) {
    int v = 0;
    for (int i = 0; i < count; i++) {
        if (s->bit >= s->end) { s->bad = 1; return 0; }
        v = v << 1 | (s->x->b[s->bit >> 3] >> (7 - (s->bit & 7)) & 1);
        s->bit++;
    }
    if (count && v & (1 << (count - 1))) v -= 1 << count;
    return v;
}

/* the battle TIM: 4- or 8-bit, as 8-bit indexes, and its CLUTs as palette rows */
typedef struct { uint32_t w, h, cx, cy, cw, ch; uint8_t *image; uint16_t (*pal)[256]; int bpp4; } Tim;
static int read_tim(const Buf *x, uint32_t at, uint32_t end, Tim *t) {
    memset(t, 0, sizeof *t);
    if (!ok(x, at, 8) || u32at(x, at) != 0x10) return -1;
    uint32_t flags = u32at(x, at + 4);
    if (flags != 8 && flags != 9) return -1;
    t->bpp4 = flags == 8;
    uint32_t c = at + 8, clen = ok(x, c, 12) ? u32at(x, c) : 0;
    if (clen < 12 || c > end || clen > end - c) return -1;
    t->cx = u16at(x, c + 4), t->cy = u16at(x, c + 6), t->cw = u16at(x, c + 8), t->ch = u16at(x, c + 10);
    uint32_t per = t->bpp4 ? 16 : 256;
    if (!t->cw || !t->ch || t->cw % per || (uint64_t)t->cw * t->ch * 2 > clen - 12) return -1;
    uint32_t rows = t->cw / per * t->ch;
    if (rows > 64) return -1;
    uint32_t i = c + clen, ilen = ok(x, i, 12) ? u32at(x, i) : 0;
    if (ilen < 12 || i > end || ilen > end - i) return -1;
    uint32_t ww = u16at(x, i + 8), hh = u16at(x, i + 10);
    t->w = ww * (t->bpp4 ? 4 : 2), t->h = hh;
    if (!t->w || !t->h || t->w > 1024 || t->h > 256 || (uint64_t)ww * hh * 2 > ilen - 12) return -1;
    t->image = malloc((size_t)t->w * t->h), t->pal = calloc(rows, sizeof *t->pal);
    if (!t->image || !t->pal) { free(t->image), free(t->pal); return -1; }
    for (uint32_t p = 0; p < (uint32_t)t->w * t->h; p++) {
        uint8_t byte = x->b[i + 12 + (t->bpp4 ? p / 2 : p)];
        t->image[p] = t->bpp4 ? (uint8_t)(p & 1 ? byte >> 4 : byte & 15) : byte;
    }
    for (uint32_t r = 0; r < rows; r++)
        for (uint32_t k = 0; k < per; k++) {
            uint32_t row = r / (t->cw / per), col = r % (t->cw / per) * per + k;
            t->pal[r][k] = (uint16_t)u16at(x, c + 12 + 2 * (row * t->cw + col));
        }
    return 0;
}

int ff7_battle_parse(const uint8_t *data, uint32_t size, PeImpModel *m, char *why, size_t n) {
    Buf x = {data, size};
    Build b;
    Pose p;
    Tim tim;
    enum { TOUCH_MAX = 4096 };
    struct Touch { uint8_t rgb[3], u, v, row; } *touch = NULL;
    memset(&b, 0, sizeof b), memset(&p, 0, sizeof p), memset(&tim, 0, sizeof tim);
    memset(m, 0, sizeof *m);
    b.turn = 1, b.scale = BATTLE_SCALE;
    int other = 1;                                       /* -2 until it is a person's model this reads */
#define BAD(...) do { snprintf(why, n, __VA_ARGS__); goto bad; } while (0)
    uint32_t sections = ok(&x, 0, 4) ? u32at(&x, 0) : 0;
    if (sections < 4 || sections > 1024 || !ok(&x, 4, 4ull * sections)) BAD("FF7 battle: not a battle model");
    uint32_t off[1025];
    for (uint32_t i = 0; i < sections; i++) {
        off[i] = u32at(&x, 4 + 4 * i);
        if (off[i] > size || (i && off[i] < off[i - 1])) BAD("FF7 battle: section %u out of order", (unsigned)i);
    }
    off[sections] = size;
    /* the skeleton */
    const uint32_t s0 = off[0], s0_end = off[1];
    if (!ok(&x, s0, 12) || s0_end > size) BAD("FF7 battle: no skeleton");
    p.bones = (int)u32at(&x, s0);
    if (p.bones < 1 || p.bones > BONES_MAX || s0 + 12 + 8ull * (uint32_t)p.bones > s0_end) BAD("FF7 battle: %d bones", p.bones);
    int parent1[BONES_MAX], length[BONES_MAX];
    uint32_t mesh[BONES_MAX];
    for (int k = 0; k < p.bones; k++) {
        uint32_t e = s0 + 12 + 8 * (uint32_t)k;
        parent1[k] = (int)u16at(&x, e), length[k] = s16at(&x, e + 2), mesh[k] = u32at(&x, e + 4);
        p.parent[k] = parent1[k] - 1;
        if (p.parent[k] >= k) BAD("FF7 battle: bone %d hangs from %d", k, p.parent[k]);
        if (mesh[k] && (mesh[k] >= s0_end - s0)) BAD("FF7 battle: bone %d's mesh is outside the skeleton", k);
    }
    const Layout *lay = layout(k_battle, (int)(sizeof k_battle / sizeof k_battle[0]), p.bones, parent1);
    if (!lay) BAD("FF7 battle: a %d-bone skeleton not read yet", p.bones);
    other = 0;
    /* frame 0 of the first animation (section 2) */
    {
        uint32_t a = off[2], a_end = off[3];
        if (a_end - a < 6) BAD("FF7 battle: no first animation");
        Bits s = {&x, (a + 5) * 8, a_end * 8, 0};
        int key = x.b[a + 4];
        if (key > 11) BAD("FF7 battle: animation key %d", key);
        int pos[3], ang[3];
        for (int c = 0; c < 3; c++) pos[c] = bits(&s, 16);
        double root[3][3];
        for (int c = 0; c < 3; c++) ang[c] = bits(&s, 12 - key) * (1 << key);
        turn_yxz(ang, root);
        for (int k = 0; k < p.bones; k++) {
            double r[3][3];
            for (int c = 0; c < 3; c++) ang[c] = bits(&s, 12 - key) * (1 << key);
            turn_yxz(ang, r);
            if (p.parent[k] < 0) {
                mul(root, r, p.rot[k]);
                for (int c = 0; c < 3; c++) p.at[k][c] = pos[c];
            } else {
                const double along[3] = {0, 0, length[p.parent[k]]};
                apply(&p, p.parent[k], along, p.at[k]);
                mul(p.rot[p.parent[k]], r, p.rot[k]);
            }
        }
        if (s.bad) BAD("FF7 battle: the first animation is cut short");
        for (int k = 0; k < p.bones; k++) {
            const double along[3] = {0, 0, length[k]};
            apply(&p, k, along, p.tip[k]);
        }
    }
    int map[RE], owner[BONES_MAX];
    memcpy(map, lay->map, sizeof map);
    sides(&b, &p, map);
    owners(&p, map, owner);
    square_shoulders(&p, map, owner);
    /* the head's textured faces are its eyes and mouth: together they look where it does */
    if (map[8] < END && mesh[map[8]] && ok(&x, s0 + mesh[map[8]], 4)) {
        double face[3] = {0, 0, 0};
        uint32_t q = s0 + mesh[map[8]], nv = u32at(&x, q) / 8, at = q + 4, size_of = 16;
        q = nv <= VERTS_MAX ? at + nv * 8 : s0_end;
        for (int kind = 0; kind < 2 && q < s0_end && ok(&x, q, 4); kind++, size_of = 20) {
            uint32_t count = u16at(&x, q);
            q += 4;
            if (q + (uint64_t)count * size_of > s0_end) break;           /* refused below */
            for (uint32_t i = 0; i < count; i++, q += size_of) {
                double w[3][3], a[3], e[3];
                int good = 1;
                for (int j = 0; j < 3; j++) {
                    uint32_t ix = u16at(&x, q + 2 * (uint32_t)j);
                    if (ix % 8 || ix / 8 >= nv) { good = 0; break; }
                    const double l[3] = {s16at(&x, at + ix), s16at(&x, at + ix + 2), s16at(&x, at + ix + 4)};
                    apply(&p, map[8], l, w[j]);
                }
                if (!good) continue;
                for (int c = 0; c < 3; c++) a[c] = w[2][c] - w[0][c], e[c] = w[1][c] - w[0][c];
                face[0] += a[1] * e[2] - a[2] * e[1], face[2] += a[0] * e[1] - a[1] * e[0];
            }
        }
        face_forward(&p, map, owner, face);
    }
    for (int r = 0; r < RE; r++) to_re(&b, joint_at(&p, map[r]), b.joint[r]);
    /* the face texture: the first TIM after the animations */
    uint32_t t = 3;
    while (t < sections && !(ok(&x, off[t], 4) && u32at(&x, off[t]) == 0x10)) t++;
    if (t == sections || read_tim(&x, off[t], off[t + 1], &tim)) BAD("FF7 battle: no texture");
    int used[64] = {0}, u_lo = 255, u_hi = 0;
    /* Colour 0 is see-through on the PS1 (the head's own colour shows behind the eyes). The skin:
     * per palette row, the colour the colour faces give the corners they share with its textured
     * faces where the texture is see-through (the other corners meet hair, bandanas and the like) */
    touch = calloc(TOUCH_MAX, sizeof *touch);
    int touches = 0;
    struct { uint8_t row, u, v; } mark[VERTS_MAX];               /* not static: the scan runs readers on several threads */
    if (!touch) BAD("out of memory");
    /* the meshes */
    for (int k = 0; k < p.bones; k++) {
        if (!mesh[k]) continue;
        if (owner[k] < 0) BAD("FF7 battle: bone %d belongs to no part", k);
        uint32_t q = s0 + mesh[k];
        if (!ok(&x, q, 4)) BAD("FF7 battle: bone %d's mesh", k);
        uint32_t vbytes = u32at(&x, q), nv = vbytes / 8;
        q += 4;
        if (vbytes % 8 || nv > VERTS_MAX || q + vbytes > s0_end) BAD("FF7 battle: bone %d's vertices", k);
        double world[VERTS_MAX][3];
        for (uint32_t v = 0; v < nv; v++) {
            double l[3] = {s16at(&x, q + 8 * v), s16at(&x, q + 8 * v + 2), s16at(&x, q + 8 * v + 4)};
            apply(&p, k, l, world[v]);
        }
        q += vbytes;
        memset(mark, 0, nv * sizeof mark[0]);
        static const uint32_t rec[4] = {16, 20, 20, 24};
        for (int kind = 0; kind < 4; kind++) {
            if (!ok(&x, q, 4)) BAD("FF7 battle: bone %d's faces", k);
            uint32_t count = u16at(&x, q);
            q += 4;
            if (q + (uint64_t)count * rec[kind] > s0_end) BAD("FF7 battle: bone %d's faces run past the skeleton", k);
            for (uint32_t i = 0; i < count; i++, q += rec[kind]) {
                const int corners = kind & 1 ? 4 : 3;
                PeImpFace f;
                double w[4][3];
                memset(&f, 0, sizeof f);
                for (int j = 0; j < corners; j++) {
                    uint32_t ix = u16at(&x, q + 2 * (uint32_t)j);
                    if (ix % 8 || ix / 8 >= nv) BAD("FF7 battle: bone %d's face %u points past its vertices", k, (unsigned)i);
                    memcpy(w[j], world[ix / 8], sizeof w[j]);
                }
                if (kind < 2) {                                 /* textured */
                    static const uint32_t uv_at[2][4] = {{8, 12, 14, 0}, {8, 12, 14, 16}};
                    for (int j = 0; j < corners; j++) f.uv[j][0] = x.b[q + uv_at[kind][j]], f.uv[j][1] = x.b[q + uv_at[kind][j] + 1];
                    unsigned word = u16at(&x, q + 10), row = word >> 6, col = (word & 63) * 16;
                    unsigned per = tim.bpp4 ? 16 : 256;
                    if (row < tim.cy || row >= tim.cy + tim.ch || col < tim.cx || col >= tim.cx + tim.cw)
                        BAD("FF7 battle: a face's palette is outside the texture's");
                    unsigned r = (row - tim.cy) * (tim.cw / per) + (col - tim.cx) / per;
                    used[r] = 1;
                    for (int j = 0; j < corners; j++) {
                        uint32_t v = u16at(&x, q + 2 * (uint32_t)j) / 8;
                        mark[v].row = (uint8_t)(r + 1), mark[v].u = f.uv[j][0], mark[v].v = f.uv[j][1];
                    }
                    f.clut = (uint16_t)r;                     /* renumbered below */
                    f.page = 0x0080;
                    for (int j = 0; j < corners; j++) {
                        if (f.uv[j][1] >= tim.h) BAD("FF7 battle: a face points below its %ux%u texture", (unsigned)tim.w, (unsigned)tim.h);
                        if (f.uv[j][0] < u_lo) u_lo = f.uv[j][0];
                        if (f.uv[j][0] > u_hi) u_hi = f.uv[j][0];
                    }
                } else {
                    f.page = PE_IMP_PAGE_COLOUR;
                    for (int j = 0; j < corners; j++) for (int c = 0; c < 3; c++) f.rgb[j][c] = x.b[q + 8 + 4 * (uint32_t)j + (uint32_t)c];
                    for (int j = 0; j < corners && touches < TOUCH_MAX; j++) {
                        uint32_t v = u16at(&x, q + 2 * (uint32_t)j) / 8;
                        if (!mark[v].row) continue;
                        struct Touch *t = &touch[touches++];
                        memcpy(t->rgb, f.rgb[j], 3), t->row = (uint8_t)(mark[v].row - 1), t->u = mark[v].u, t->v = mark[v].v;
                    }
                }
                if (add_face(&b, owner[k], w, corners, &f)) BAD("FF7 battle: a vertex out of range");
            }
        }
    }
    /* The faces carry no texture page: the game picks one at or left of the TIM, 64 VRAM words a
     * page. The nearest that puts every face inside the TIM (Cloud's 4-bit face: its own page;
     * HICLOUD's 8-bit one: the page before, u from 128) sets where u starts in the picture. */
    int u_off = -1;
    for (int k = 0; k < 4 && u_off < 0 && u_lo <= u_hi; k++) {
        int o = k * 64 * (tim.bpp4 ? 4 : 2);
        if (o <= u_lo && u_hi - o < (int)tim.w) u_off = o;
    }
    if (u_lo > u_hi) u_off = 0;
    if (u_off < 0) BAD("FF7 battle: the faces point outside their %ux%u texture", (unsigned)tim.w, (unsigned)tim.h);
    /* palette rows: only those the faces use, in order (clut row = the row's index) */
    {
        int rank[64], rows = 0;
        uint32_t all = tim.cw / (tim.bpp4 ? 16u : 256u) * tim.ch;
        for (uint32_t r = 0; r < all; r++) rank[r] = used[r] ? rows++ : -1;
        if (!rows) rows = 1, rank[0] = 0;
        uint16_t (*pal)[256] = calloc((size_t)rows, sizeof *pal);
        if (!pal) BAD("out of memory");
        for (uint32_t r = 0; r < all; r++) {
            if (rank[r] < 0) continue;
            memcpy(pal[rank[r]], tim.pal[r], sizeof pal[0]);
            if (pal[rank[r]][0]) continue;
            int best = -1, most = 0;
            for (int i = 0; i < touches; i++) {
                const struct Touch *a = &touch[i];
                int u = a->u - u_off, n = 0;
                if (a->row != r || u < 0 || u >= (int)tim.w || tim.image[a->v * tim.w + (uint32_t)u]) continue;
                for (int k = 0; k < touches; k++) {
                    const struct Touch *c = &touch[k];
                    int cu = c->u - u_off;
                    n += c->row == r && cu >= 0 && cu < (int)tim.w && !tim.image[c->v * tim.w + (uint32_t)cu] && !memcmp(c->rgb, a->rgb, 3);
                }
                if (n > most) most = n, best = i;
            }
            if (best >= 0) {
                const uint8_t *c = touch[best].rgb;
                uint16_t sk = (uint16_t)((c[0] >> 3) | (c[1] >> 3) << 5 | (c[2] >> 3) << 10);
                pal[rank[r]][0] = sk ? sk : 0x0421;
            }
        }
        for (int r = 0; r < RE; r++)
            for (int k = 0; k < 2; k++)
                for (uint32_t i = 0; i < b.part[r][k].count; i++) {
                    PeImpFace *f = &b.part[r][k].f[i];
                    if (f->page == PE_IMP_PAGE_COLOUR) continue;
                    f->clut = (uint16_t)(rank[f->clut] << 6);
                    for (int j = 0; j < (k ? 4 : 3); j++) f->uv[j][0] = (uint8_t)(f->uv[j][0] - u_off);
                }
        free(tim.pal), free(touch);
        tim.pal = NULL;
        uint8_t *image = tim.image;
        tim.image = NULL;
        int rc = finish(&b, m, image, tim.w, tim.h, pal, (uint32_t)rows, why, n);
        build_free(&b);
        if (rc) pe_imp_model_free(m);
        return rc;
    }
bad:
    build_free(&b);
    free(tim.image), free(tim.pal), free(touch);
    pe_imp_model_free(m);
    return other ? -2 : -1;
#undef BAD
}

/* ---- field ---- */
/* The field faces' eyes and mouth: FIELD.TDB (after LZS: u32 size, u16 textures, u16 palettes, u32
 * textures offset, u32 palettes offset; a texture is 32 x 32 at 4 bits, 512 B, a palette 16
 * colours). A person's face id picks a palette and, as the game shows a standing face, eye texture
 * id * 8 (open) for both eyes and texture 126 (none: the mouth closed) for the mouth. The game
 * puts them where face slot 0's faces look: eyes side by side at (0, 0), the mouth at (0, 160).
 * Colour 0 is see-through: the eyes and mouth are decals on the face, so it becomes the skin. */
#define FACE_W 64
#define FACE_H 192
static int face_picture(const uint8_t *tdb, uint32_t size, int face, const uint8_t skin[3], uint8_t **image,
                        uint16_t (**pal)[256]) {
    Buf t = {tdb, size};
    if (face < 0 || !ok(&t, 0, 16)) return -1;
    uint32_t textures = u16at(&t, 4), palettes = u16at(&t, 6), to = u32at(&t, 8), po = u32at(&t, 12);
    if ((uint32_t)face >= palettes || textures < 127 || !ok(&t, to, 512ull * textures) || !ok(&t, po, 32ull * palettes)) return -1;
    *image = calloc(FACE_W * FACE_H, 1), *pal = calloc(1, sizeof **pal);
    if (!*image || !*pal) { free(*image), free(*pal); return -1; }
    const struct { uint32_t tex, x, y; } put[3] = {{(uint32_t)face * 8, 0, 0}, {(uint32_t)face * 8, 32, 0}, {126, 0, 160}};
    for (int k = 0; k < 3; k++)
        for (uint32_t y = 0; y < 32; y++)
            for (uint32_t x = 0; x < 32; x++) {
                uint8_t v = tdb[to + 512 * put[k].tex + y * 16 + x / 2];
                (*image)[(put[k].y + y) * FACE_W + put[k].x + x] = (uint8_t)(x & 1 ? v >> 4 : v & 15);
            }
    for (uint32_t c = 1; c < 16; c++) (*pal)[0][c] = (uint16_t)u16at(&t, po + 32 * (uint32_t)face + 2 * c);
    uint16_t sk = (uint16_t)((skin[0] >> 3) | (skin[1] >> 3) << 5 | (skin[2] >> 3) << 10);
    (*pal)[0][0] = sk ? sk : 0x0421;
    return 0;
}

int ff7_field_parse(const uint8_t *data, uint32_t size, const uint8_t *tdb, uint32_t tdb_size, int face, PeImpModel *m,
                    char *why, size_t n) {
    Buf x = {data, size};
    uint8_t skin[3] = {0, 0, 0};
    int textured = 0, have_skin = 0;
    struct RawFace { int corners, tex; uint8_t ix[4], rgb[4][3], uv[4][2]; } *rf = NULL;
    Build b;
    Pose p;
    memset(&b, 0, sizeof b), memset(&p, 0, sizeof p);
    memset(m, 0, sizeof *m);
    b.turn = 0, b.scale = FIELD_SCALE;
    int other = 1;
#define BAD(...) do { snprintf(why, n, __VA_ARGS__); goto bad; } while (0)
#define PTR(v) ((v) >= 0x80000000u ? (v) - 0x80000000u : 0xFFFFFFFFu)
    if (!ok(&x, 0, 8)) BAD("FF7 field: not a field model");
    uint32_t hd = u32at(&x, 4);
    if (!ok(&x, hd, 36)) BAD("FF7 field: no models header");
    p.bones = x.b[hd + 2];
    int parts = x.b[hd + 3], anims = x.b[hd + 4];
    uint32_t parts_at = hd + 36 + u16at(&x, hd + 24), anims_at = hd + 36 + u16at(&x, hd + 26), sk = PTR(u32at(&x, hd + 28));
    if (p.bones < 1 || p.bones > BONES_MAX || !ok(&x, sk, 4ull * (uint32_t)p.bones) || !ok(&x, parts_at, 32ull * (uint32_t)parts) ||
        anims < 1 || !ok(&x, anims_at, 16))
        BAD("FF7 field: a bad models header");
    int parent[BONES_MAX], length[BONES_MAX];
    for (int k = 0; k < p.bones; k++) {
        length[k] = s16at(&x, sk + 4 * (uint32_t)k), parent[k] = (int8_t)x.b[sk + 4 * (uint32_t)k + 2];
        p.parent[k] = parent[k];
        if (parent[k] >= k || (k && parent[k] < 0)) BAD("FF7 field: bone %d hangs from %d", k, parent[k]);
    }
    const Layout *lay = layout(k_field, (int)(sizeof k_field / sizeof k_field[0]), p.bones, parent);
    if (!lay) BAD("FF7 field: a %d-bone skeleton not read yet", p.bones);
    other = 0;
    /* animation 0, frame 0 */
    {
        uint32_t frames = u16at(&x, anims_at), chans = x.b[anims_at + 2], statics = x.b[anims_at + 4];
        uint32_t so = u16at(&x, anims_at + 8), ro = u16at(&x, anims_at + 10), dp = PTR(u32at(&x, anims_at + 12));
        uint32_t rots = x.b[anims_at + 5];
        if (!frames || chans < (uint32_t)p.bones || !ok(&x, dp, 4 + 8ull * chans) || !ok(&x, dp + so, 2ull * statics) ||
            !ok(&x, dp + ro, (uint64_t)rots * frames))
            BAD("FF7 field: a bad first animation");
        for (int k = 0; k < p.bones; k++) {
            uint32_t c = dp + 4 + 8 * (uint32_t)k;
            int flags = x.b[c], ang[3];
            double t[3] = {0, 0, 0}, r[3][3];
            for (int i = 0; i < 3; i++) {
                unsigned v = x.b[c + 1 + (uint32_t)i];
                if (flags >> i & 1) {                            /* animated: its frame-0 value */
                    if (v >= rots) BAD("FF7 field: bone %d's rotation channel", k);
                    v = x.b[dp + ro + v * frames];
                }
                ang[i] = (int)(v << 4);
                unsigned ti = x.b[c + 4 + (uint32_t)i];
                if (ti != 0xFF) {
                    if (ti >= statics) BAD("FF7 field: bone %d's translation", k);
                    t[i] = s16at(&x, dp + so + 2 * ti);
                }
            }
            turn_yxz(ang, r);
            if (p.parent[k] < 0) {
                memcpy(p.rot[k], r, sizeof r);
                memcpy(p.at[k], t, sizeof t);
            } else {
                const double along[3] = {0, 0, length[k]};
                apply(&p, p.parent[k], along, p.at[k]);
                mul(p.rot[p.parent[k]], r, p.rot[k]);
            }
            memcpy(p.tip[k], p.at[k], sizeof p.tip[k]);
        }
    }
    int map[RE], owner[BONES_MAX];
    memcpy(map, lay->map, sizeof map);
    sides(&b, &p, map);
    for (int r = 0; r < RE; r++) to_re(&b, joint_at(&p, map[r]), b.joint[r]);
    owners(&p, map, owner);
    for (int pi = 0; pi < parts; pi++) {
        uint32_t h = parts_at + 32 * (uint32_t)pi, d = PTR(u32at(&x, h + 24));
        int k = x.b[h + 1];
        uint32_t nv = x.b[h + 2], poly = u16at(&x, h + 14);
        if (k >= p.bones || owner[k] < 0) BAD("FF7 field: part %d's bone %d", pi, k);
        if (!ok(&x, d, 4 + 8ull * nv)) BAD("FF7 field: part %d's vertices", pi);
        double world[256][3];
        for (uint32_t v = 0; v < nv; v++) {
            double l[3] = {s16at(&x, d + 4 + 8 * v), s16at(&x, d + 6 + 8 * v), s16at(&x, d + 8 + 8 * v)};
            apply(&p, k, l, world[v]);
        }
        /* GT4 GT3 FT4 FT3 F3 F4 G3 G4: size, corners, colours (1: one), where the texture coordinates'
         * indexes are (textured kinds). The textured faces take, in order, one texture flag byte each:
         * its low 4 bits pick the part's texture word, whose low 6 bits say eyes (0), mouth (1) or
         * the room's own (2; never on the party, and kept in colour). */
        static const struct { uint32_t size; int corners, colours; uint32_t uv; } kind[8] = {
            {0x18, 4, 4, 20}, {0x14, 3, 3, 16}, {0x0C, 4, 1, 8}, {0x0C, 3, 1, 8}, {0x08, 3, 1, 0}, {0x08, 4, 1, 0},
            {0x10, 3, 3, 0},  {0x14, 4, 4, 0}};
        uint32_t ntc = x.b[h + 3], ntex = x.b[h + 12], tco = u16at(&x, h + 16), tw = u16at(&x, h + 18), tfl = u16at(&x, h + 20);
        uint32_t q = d + poly, nf = 0, ti = 0;
        free(rf);
        rf = calloc(8 * 255, sizeof *rf);
        if (!rf) BAD("out of memory");
        for (int t = 0; t < 8; t++) {
            uint32_t count = x.b[h + 4 + (uint32_t)t];
            if (!ok(&x, q, (uint64_t)count * kind[t].size)) BAD("FF7 field: part %d's faces", pi);
            for (uint32_t i = 0; i < count; i++, q += kind[t].size) {
                struct RawFace *r = &rf[nf++];
                r->corners = kind[t].corners, r->tex = 0;
                for (int j = 0; j < r->corners; j++) {
                    r->ix[j] = x.b[q + (uint32_t)j];
                    if (r->ix[j] >= nv) BAD("FF7 field: part %d's face points past its vertices", pi);
                    uint32_t ci = q + 4 + 4 * (uint32_t)(kind[t].colours == 1 ? 0 : j);
                    for (int c = 0; c < 3; c++) r->rgb[j][c] = x.b[ci + (uint32_t)c];
                }
                if (!kind[t].uv) continue;
                uint32_t fl = ti++;                             /* a textured kind */
                if (!tdb || !ok(&x, d + tfl + fl, 1)) continue;
                uint32_t which = x.b[d + tfl + fl] & 15u;
                if (which >= ntex || !ok(&x, d + tw + 4 * which, 4)) continue;
                uint32_t mode = u32at(&x, d + tw + 4 * which) & 63u, inside = 1;
                if (mode > 1) continue;
                for (int j = 0; j < r->corners; j++) {
                    uint32_t k2 = x.b[q + kind[t].uv + (uint32_t)j];
                    if (k2 >= ntc || !ok(&x, d + tco + 2 * k2, 2)) { inside = 0; break; }
                    r->uv[j][0] = x.b[d + tco + 2 * k2], r->uv[j][1] = x.b[d + tco + 2 * k2 + 1];
                    inside &= mode ? r->uv[j][0] < 32 && r->uv[j][1] >= 160 && r->uv[j][1] < FACE_H
                                   : r->uv[j][0] < FACE_W && r->uv[j][1] < 32;
                }
                r->tex = inside ? (int)mode + 1 : 0;              /* 1 an eye, 2 the mouth */
            }
        }
        /* the skin: of this part's colour faces, the colour sharing the most corners with its mouth
         * (hair frames a face and touches the eyes at the brows), else with its eyes */
        for (int want = 2; want >= 1 && !have_skin; want--) {
            uint32_t best = 0;
            for (uint32_t a = 0; a < nf; a++) {
                uint32_t shared = 0;
                for (uint32_t e = 0; e < nf; e++) {
                    if (rf[e].tex || memcmp(rf[e].rgb[0], rf[a].rgb[0], 3)) continue;
                    for (uint32_t t = 0; t < nf; t++)
                        if (rf[t].tex == want)
                            for (int j = 0; j < rf[e].corners; j++)
                                for (int i = 0; i < rf[t].corners; i++) shared += rf[e].ix[j] == rf[t].ix[i];
                }
                if (!rf[a].tex && shared > best) best = shared, memcpy(skin, rf[a].rgb[0], 3);
            }
            have_skin = best > 0;
        }
        for (uint32_t a = 0; a < nf; a++) {
            PeImpFace f;
            double w[4][3];
            memset(&f, 0, sizeof f);
            for (int j = 0; j < rf[a].corners; j++) memcpy(w[j], world[rf[a].ix[j]], sizeof w[j]);
            memcpy(f.rgb, rf[a].rgb, sizeof f.rgb);             /* a decal's too, if there is no picture */
            f.page = PE_IMP_PAGE_COLOUR;
            if (rf[a].tex) {
                f.page = 0x0080, f.clut = 0, textured = 1;
                memcpy(f.uv, rf[a].uv, sizeof f.uv);
            }
            if (add_face(&b, owner[k], w, rf[a].corners, &f)) BAD("FF7 field: a vertex out of range");
        }
    }
    free(rf), rf = NULL;
    {
        uint8_t *image;
        uint16_t (*pal)[256];
        uint32_t w = FACE_W, hh = FACE_H;
        if (textured && face_picture(tdb, tdb_size, face, skin, &image, &pal)) textured = 0;
        if (!textured) {                              /* no face picture: the decals in their own colour */
            for (int r = 0; r < RE; r++)
                for (int qd = 0; qd < 2; qd++)
                    for (uint32_t i = 0; i < b.part[r][qd].count; i++)
                        b.part[r][qd].f[i].page = PE_IMP_PAGE_COLOUR;
            if (blank_picture(&image, &pal)) BAD("out of memory");
            w = hh = 1;
        }
        int rc = finish(&b, m, image, w, hh, pal, 1, why, n);
        build_free(&b);
        if (rc) pe_imp_model_free(m);
        return rc;
    }
bad:
    free(rf);
    build_free(&b);
    pe_imp_model_free(m);
    return other ? -2 : -1;
#undef BAD
#undef PTR
}

/* ---- readers ---- */
static void stem_of(const char *path, char *out, size_t n) {
    const char *s = strrchr(path, '/');
    s = s ? s + 1 : path;
    size_t k = 0;
    while (s[k] && s[k] != '.' && k + 1 < n) out[k] = (char)(s[k] >= 'A' && s[k] <= 'Z' ? s[k] + 32 : s[k]), k++;
    out[k] = 0;
}

static int emit(PeImpSink *sink, const char *kind, const char *path, PeImpModel *m) {
    char stem[24], id[48], name[48];
    stem_of(path, stem, sizeof stem);
    snprintf(id, sizeof id, "%s/%s", kind, stem);
    snprintf(name, sizeof name, "%c%s (%s)", stem[0] >= 'a' && stem[0] <= 'z' ? stem[0] - 32 : stem[0], stem + 1, kind);
    return pe_imp_emit(sink, PE_IMP_MODEL, id, name, m);
}

/* A file that isn't a person's model read here (the enemies and effects sharing ENEMY6/, people
 * whose skeleton isn't mapped yet) is passed over: 0, nothing emitted. Refusals are for broken
 * files of the people it reads. */
/* BARRETT2-4 and VINSENT2-3 carry the same skeleton, mesh, texture and weapons as BARRETT and
 * VINSENT, byte for byte (only their animations differ): the same costume again, so passed over. */
static int same_person_again(const char *path) {
    const char *f = strrchr(path, '/');
    f = f ? f + 1 : path;
    return (!strncmp(f, "BARRETT", 7) && f[7] >= '2' && f[7] <= '4' && f[8] == '.') ||
           (!strncmp(f, "VINSENT", 7) && f[7] >= '2' && f[7] <= '3' && f[8] == '.');
}

static int read_battle(const uint8_t *data, uint32_t size, const char *path, PeImpSink *sink, char *why, size_t n) {
    if (same_person_again(path)) return 0;
    uint8_t *raw;
    uint32_t raw_size;
    if (ff7_lzs(data, size, &raw, &raw_size)) { snprintf(why, n, "FF7 battle: not LZS"); return -1; }
    PeImpModel *m = calloc(1, sizeof *m);
    if (!m) { free(raw); return -1; }
    int rc = ff7_battle_parse(raw, raw_size, m, why, n);
    free(raw);
    if (rc) { free(m); return rc == -2 ? 0 : -1; }
    return emit(sink, "battle", path, m);
}

/* A field person's face id (FIELD.TDB's palette and eyes), by file: the game's party order. */
int ff7_field_face(const char *path) {
    static const char *const k[] = {"CLOUD", "EARITH", "BALLET", "TIFA", "RED", "CID", "YUFI", "KETCY", "VINCENT"};
    const char *f = strrchr(path, '/');
    f = f ? f + 1 : path;
    for (int i = 0; i < (int)(sizeof k / sizeof *k); i++) {
        size_t l = strlen(k[i]);
        if (!strncmp(f, k[i], l) && f[l] == '.') return i;
    }
    return -1;
}

static int read_field(const uint8_t *data, uint32_t size, const uint8_t *tdb_lzs, uint32_t tdb_lzs_size, const char *path,
                      PeImpSink *sink, char *why, size_t n) {
    uint8_t *raw, *tdb = NULL;
    uint32_t raw_size, tdb_size = 0;
    if (ff7_lzs(data, size, &raw, &raw_size)) { snprintf(why, n, "FF7 field: not LZS"); return -1; }
    if (tdb_lzs_size && ff7_lzs(tdb_lzs, tdb_lzs_size, &tdb, &tdb_size)) tdb = NULL, tdb_size = 0;   /* faces in colour */
    PeImpModel *m = calloc(1, sizeof *m);
    if (!m) { free(raw), free(tdb); return -1; }
    int rc = ff7_field_parse(raw, raw_size, tdb, tdb_size, ff7_field_face(path), m, why, n);
    free(raw), free(tdb);
    if (rc) { free(m); return rc == -2 ? 0 : -1; }
    return emit(sink, "field", path, m);
}

const PeImpReader g_ff7_battle_ps1 = {
    .api = {PE_IMP_API_VERSION, sizeof(PeImpReader)},
    .game = "ff7", .platform = "ps1", .format = "battle-lzs",
    .version = 3, .produces = PE_IMP_MODEL, .match = "ENEMY6/*.LZS",
    .tags = "human player battle", .read = read_battle};

const PeImpReader g_ff7_field_ps1 = {
    .api = {PE_IMP_API_VERSION, sizeof(PeImpReader)},
    .game = "ff7", .platform = "ps1", .format = "field-bcx",
    .version = 3, .produces = PE_IMP_MODEL, .match = "FIELD/*.BCX",
    .tags = "human player field", .companion = "FIELD/FIELD.TDB", .read_pair = read_field};

/* The rig: RE2's fit (the Resident Evil add-on's reader explains each line); FF7's meshes are whole at the waist.
 * The person's side is named by joint, as RE2's, never by a host's bones. */
#define B(x) {PE_SEG_BONE, x, 0}
#define MID(x, y) {PE_SEG_MID, x, y}
#define MESH(x) {PE_SEG_MESH, x, 0}
#define J(x) PE_JOINT_##x
#define JB(x) B(J(x))
#define JMID(x, y) MID(J(x), J(y))
#define JMESH(x) MESH(J(x))
const PeImpRig g_ff7_human_rig = {
    "ff7/human", 15,
    {
        {J(CHEST),       {B(0), B(8)},      {JB(CHEST), JB(NECK)}},                 /* chest */
        {J(HIPS),        {B(1), MID(2, 5)}, {JB(HIPS), JMID(THIGH_L, THIGH_R)}},    /* hips */
        {J(THIGH_L),     {B(2), B(3)},      {JB(THIGH_L), JB(SHIN_L)}},             /* thigh */
        {J(SHIN_L),      {B(3), B(4)},      {JB(SHIN_L), JB(FOOT_L)}},              /* shin */
        {J(FOOT_L),      {B(4), MESH(4)},   {JB(FOOT_L), JMESH(FOOT_L)}},           /* foot */
        {J(THIGH_R),     {B(5), B(6)},      {JB(THIGH_R), JB(SHIN_R)}},
        {J(SHIN_R),      {B(6), B(7)},      {JB(SHIN_R), JB(FOOT_R)}},
        {J(FOOT_R),      {B(7), MESH(7)},   {JB(FOOT_R), JMESH(FOOT_R)}},
        {J(HEAD),        {B(8), MESH(8)},   {JB(NECK), JMESH(HEAD)}},               /* head (with the neck) */
        {J(UPPER_ARM_L), {B(9), B(10)},     {JB(UPPER_ARM_L), JB(FOREARM_L)}},      /* upper arm */
        {J(FOREARM_L),   {B(10), B(11)},    {JB(FOREARM_L), JB(HAND_L)}},           /* forearm */
        {J(HAND_L),      {B(11), MESH(11)}, {JB(HAND_L), JMESH(HAND_L)}},           /* hand */
        {J(UPPER_ARM_R), {B(12), B(13)},    {JB(UPPER_ARM_R), JB(FOREARM_R)}},
        {J(FOREARM_R),   {B(13), B(14)},    {JB(FOREARM_R), JB(HAND_R)}},
        {J(HAND_R),      {B(14), MESH(14)}, {JB(HAND_R), JMESH(HAND_R)}},
    },
    {-1, -1, 5, 6, 7, 2, 3, 4, -1, 12, 13, 14, 9, 10, 11},
    /* end pieces take the turn of the part above them; the head (-1) stays upright */
    {-2, -2, -2, -2, 3, -2, -2, 6, -1, -2, -2, 10, -2, -2, 13},
    {0, 0, 0, 0, 1, 0, 0, 1},
    {0, 1}, {B(8), MID(2, 5)}, {JB(NECK), JMID(THIGH_L, THIGH_R)},
    1, -32768, 0, 0.7,
    4, 2, 5,
    0, 0};
#undef B
#undef MID
#undef MESH
#undef J
#undef JB
#undef JMID
#undef JMESH

/* Hand-kept names: the disc's spellings (BALLET and BARRETT are Barret, EARITH Aerith, YUFI Yuffie,
 * VINSENT Vincent). Red XIII (RED13, RED) and Cait Sith (KETCY: a moogle carrying a cat) are
 * not shaped like a person: no table reads them. */
const char g_ff7_naming[] =
    "{\"battle/cloud\": {\"id\": \"battle/cloud\", \"name\": \"Cloud\"},"
    " \"battle/hicloud\": {\"id\": \"battle/cloud_hires\", \"name\": \"Cloud (detailed)\"},"
    " \"battle/barrett\": {\"id\": \"battle/barret\", \"name\": \"Barret\"},"
    " \"battle/tifa\": {\"id\": \"battle/tifa\", \"name\": \"Tifa\"},"
    " \"battle/earith\": {\"id\": \"battle/aerith\", \"name\": \"Aerith\"},"
    " \"battle/yufi\": {\"id\": \"battle/yuffie\", \"name\": \"Yuffie\"},"
    " \"battle/vinsent\": {\"id\": \"battle/vincent\", \"name\": \"Vincent\"},"
    " \"battle/cid\": {\"id\": \"battle/cid\", \"name\": \"Cid\"},"
    " \"battle/enemy353\": {\"name\": \"Yuffie (as an enemy)\"},"
    " \"field/cloud\": {\"id\": \"field/cloud\", \"name\": \"Cloud (field)\"},"
    " \"field/ballet\": {\"id\": \"field/barret\", \"name\": \"Barret (field)\"},"
    " \"field/tifa\": {\"id\": \"field/tifa\", \"name\": \"Tifa (field)\"},"
    " \"field/earith\": {\"id\": \"field/aerith\", \"name\": \"Aerith (field)\"},"
    " \"field/yufi\": {\"id\": \"field/yuffie\", \"name\": \"Yuffie (field)\"},"
    " \"field/vincent\": {\"id\": \"field/vincent\", \"name\": \"Vincent (field)\"},"
    " \"field/cid\": {\"id\": \"field/cid\", \"name\": \"Cid (field)\"}}";
