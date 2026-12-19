#ifndef PE_SRC_FF8_DAT_H
#define PE_SRC_FF8_DAT_H
/* What FF8's battle .DAT readers share (private to this mod): bounded reads, face lists, and the
 * poses in an animation section. The formats are told in pe_src_ff8_model.c and pe_src_ff8_weapon.c. */
#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "pe_imp.h"

/* A frame's root position counts in sixteens of the units bones and vertices use (measured: with it
 * a weapon stays within a hundredth of its owner's height of their hand). */
#define FF8_ROOT_UNIT 16.0

typedef struct { const uint8_t *b; uint32_t size; } Buf;
static inline int ok(const Buf *x, uint64_t at, uint64_t len) { return at <= x->size && len <= x->size - at; }
static inline unsigned u16at(const Buf *x, uint32_t at) { return (unsigned)x->b[at] | ((unsigned)x->b[at + 1] << 8); }
static inline uint32_t u32at(const Buf *x, uint32_t at) { return u16at(x, at) | ((uint32_t)u16at(x, at + 2) << 16); }
static inline int16_t s16at(const Buf *x, uint32_t at) { return (int16_t)u16at(x, at); }

typedef struct { PeImpFace *f; uint32_t count, cap; } FaceList;
static inline int fl_push(FaceList *l, const PeImpFace *f) {
    if (l->count == l->cap) {
        uint32_t cap = l->cap ? l->cap * 2 : 32;
        PeImpFace *g = realloc(l->f, cap * sizeof *g);
        if (!g) return -1;
        l->f = g;
        l->cap = cap;
    }
    l->f[l->count++] = *f;
    return 0;
}

/* Compute flat unit normal scaled to 4096 for lighting. */
static inline void compute_face_normal(PeImpFace *f, int corners) {
    double ax = (double)(f->v[1][0] - f->v[0][0]);
    double ay = (double)(f->v[1][1] - f->v[0][1]);
    double az = (double)(f->v[1][2] - f->v[0][2]);
    double bx = (double)(f->v[2][0] - f->v[0][0]);
    double by = (double)(f->v[2][1] - f->v[0][1]);
    double bz = (double)(f->v[2][2] - f->v[0][2]);
    double nx = ay * bz - az * by;
    double ny = az * bx - ax * bz;
    double nz = ax * by - ay * bx;
    double len = sqrt(nx * nx + ny * ny + nz * nz);
    int16_t n0 = 0, n1 = -4096, n2 = 0;
    if (len > 1e-6) {
        n0 = (int16_t)llround(nx / len * 4096.0);
        n1 = (int16_t)llround(ny / len * 4096.0);
        n2 = (int16_t)llround(nz / len * 4096.0);
    }
    for (int j = 0; j < corners; j++) {
        f->n[j][0] = n0;
        f->n[j][1] = n1;
        f->n[j][2] = n2;
    }
}

static inline int16_t clamp_s16(double v) {
    long long r = llround(v);
    if (r < -32768) r = -32768;
    if (r > 32767) r = 32767;
    return (int16_t)r;
}

/* ---- Poses: frame 0 of an animation (section 2) ----
 * Adapted from OpenVIII (MaKiPL/OpenVIII-monogame, MIT): Core/ExtapathyExtended.cs's BitReader and
 * Core/Battle/Dat/AnimationFrame.cs. A frame is an LSB-first bit stream: the root's position
 * (three values: 2 bits pick 3/6/9/16 bits, signed), 1 bit "extra per bone", then per bone three
 * rotations (1 bit present; 2 bits pick 3/6/8/12 bits, signed; 4096 = 360 degrees), and with the
 * extra bit three more values per bone (1 bit, then 16 bits) that are skipped. A bone's matrix is
 * Z(-z) after Y(-y) after X(-x), each step transposed as OpenVIII does; a child sits its parent's
 * length along the parent's third axis. Vertices are (-x, -y, z) in that space. */
typedef struct { const Buf *x; uint64_t at, end; } Bits;

static inline int bits_read(Bits *r, int count, int *out) {
    if (r->at + (uint64_t)count > r->end * 8u) return -1;
    uint32_t v = 0;
    for (int i = 0; i < count; i++, r->at++) v |= (uint32_t)((r->x->b[r->at >> 3] >> (r->at & 7)) & 1u) << i;
    *out = (v & (1u << (count - 1))) ? (int)v - (int)(1u << count) : (int)v;
    return 0;
}

static inline int bits_position(Bits *r, int *out) {
    static const int width[4] = {3, 6, 9, 16};
    int k;
    return bits_read(r, 2, &k) || bits_read(r, width[k & 3], out);
}

static inline int bits_rotation(Bits *r, int *out) {
    static const int width[4] = {3, 6, 8, 12};
    int on, k;
    *out = 0;
    if (bits_read(r, 1, &on)) return -1;
    if (!(on & 1)) return 0;
    return bits_read(r, 2, &k) || bits_read(r, width[k & 3], out);
}

typedef double Mat3[3][3];

static inline void mat_mul(Mat3 a, Mat3 b, Mat3 out) {
    Mat3 t;
    for (int i = 0; i < 3; i++)
        for (int j = 0; j < 3; j++) t[i][j] = a[i][0] * b[0][j] + a[i][1] * b[1][j] + a[i][2] * b[2][j];
    memcpy(out, t, sizeof t);
}

/* (a b) transposed: OpenVIII's MatrixMultiply_transpose */
static inline void mat_mul_t(Mat3 a, Mat3 b, Mat3 out) {
    Mat3 t;
    mat_mul(a, b, t);
    for (int i = 0; i < 3; i++)
        for (int j = 0; j < 3; j++) out[i][j] = t[j][i];
}

static inline void bone_rotation(const int rot[3], Mat3 out) {
    double r[3];
    for (int c = 0; c < 3; c++) r[c] = -rot[c] / 4096.0 * 2.0 * 3.14159265358979323846;
    Mat3 X = {{1, 0, 0}, {0, cos(r[0]), -sin(r[0])}, {0, sin(r[0]), cos(r[0])}};
    Mat3 Y = {{cos(r[1]), 0, sin(r[1])}, {0, 1, 0}, {-sin(r[1]), 0, cos(r[1])}};
    Mat3 Z = {{cos(r[2]), -sin(r[2]), 0}, {sin(r[2]), cos(r[2]), 0}, {0, 0, 1}};
    Mat3 a;
    mat_mul_t(Y, X, a);
    mat_mul_t(Z, a, out);
}

/* Every bone's turn (L in its parent, R in the model) and origin in frame 0 of animation `which`, and
 * where the frame puts the root (may be NULL; the origins leave it out). -1 if it doesn't read. */
static inline int ff8_pose(const Buf *x, uint32_t sec, uint32_t sec_end, uint32_t which, const int16_t *size,
                           const int *parent, int nbones, Mat3 *L, Mat3 *R, double (*T)[3], double root[3]) {
    if (!ok(x, sec, 4) || which >= u32at(x, sec) || which > 1024u || !ok(x, sec, 8u + 4u * (uint64_t)which) ||
        sec + 8u + 4u * which > sec_end)
        return -1;
    const uint32_t off = u32at(x, sec + 4 + 4 * which);
    if (off >= sec_end - sec || sec_end - sec - off < 2u || sec_end > x->size) return -1;
    const uint32_t anim = sec + off;
    if (!x->b[anim]) return -1;
    Bits r = {x, (uint64_t)(anim + 1u) * 8u, sec_end};
    int pos, extra, v;
    for (int c = 0; c < 3; c++) {
        if (bits_position(&r, &pos)) return -1;
        if (root) root[c] = (c < 2 ? -1.0 : 1.0) * FF8_ROOT_UNIT * pos;     /* as vertices: x and y negated */
    }
    if (bits_read(&r, 1, &extra)) return -1;
    for (int k = 0; k < nbones; k++) {
        int rot[3];
        for (int c = 0; c < 3; c++) if (bits_rotation(&r, &rot[c])) return -1;
        if (extra & 1)
            for (int c = 0; c < 3; c++) {
                int on;
                if (bits_read(&r, 1, &on) || ((on & 1) && bits_read(&r, 16, &v))) return -1;
            }
        Mat3 local;
        bone_rotation(rot, local);
        memcpy(L[k], local, sizeof local);
        if (parent[k] < 0) {
            memcpy(R[k], local, sizeof local);
            T[k][0] = T[k][1] = T[k][2] = 0;
            continue;
        }
        if (parent[k] >= k) return -1;                  /* parents come first */
        const int pk = parent[k];
        mat_mul(R[pk], local, R[k]);
        for (int c = 0; c < 3; c++) T[k][c] = R[pk][c][2] * size[pk] + T[pk][c];
    }
    return 0;
}

static inline void ff8_posed(Mat3 R, const double T[3], const int16_t v[3], double out[3]) {
    const double a[3] = {-(double)v[0], -(double)v[1], (double)v[2]};
    for (int c = 0; c < 3; c++) out[c] = R[c][0] * a[0] + R[c][1] * a[1] + R[c][2] * a[2] + T[c];
}

#endif
