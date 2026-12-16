/* Final Fantasy VIII (PS1) playable battle character models (FF8/BATTLE/D*C*.DAT). Read only.
 *
 * Format (verified against retail NTSC-U SLUS_008.92 FF8DISC1.IMG):
 *   header    u32 nsec (7 for most party members, 10 for Edea), then (nsec + 1) u32 section
 *             offsets (last offset equals file size).
 *   sec 0     Skeleton: u16 nbones, u16 scale, 12 bytes header; then nbones * 48-byte bone
 *             records (u16 parent with 0xFFFF = root, s16 length < 0 along local -Z).
 *   sec 1     Geometry: u32 nobjs, nobjs * u32 offsets (relative to sec 1). Each object has:
 *               u16 nvdata vertex groups: (u16 bone_id, u16 nv, nv * s16[3])
 *               4-byte alignment relative to sec 1
 *               u16 ntri, u16 nquad, 8 bytes padding
 *               ntri * 16-byte triangles: v0,v1,v2 (u16 & 0xFFF), uv0, uv1, u16 clut, uv2, u16 u
 *               nquad * 20-byte quads: v0..v3 (u16 & 0xFFF), uv0, u16 clut, uv1, u16 u, uv2, uv3
 *   sec N-2   TIM textures: u32 ntim (typically 2), ntim * u32 offsets (relative to sec N-2).
 *             Each TIM is 8-bit indexed (128x128 at VRAM y=0 and 128x96..128 at y=128) with a
 *             256-color CLUT. Combined into one 128x256 8-bit sheet with ntim palette rows.
 *
 *   sec 2     Animations: frame 0 of the first (the battle idle) poses every bone (ff8_pose).
 *
 * FF8's 23..41 bones are sorted automatically into the canonical 15-bone human skeleton (matching
 * RE2/DC1); the joints and every vertex sit where that frame puts them, turned to face -Z (Y down,
 * left +X) by the body's own frame, and scaled to a height of ~1900. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pe_imp.h"
#include "pe_imp_rig.h"
#include "pe_src_ff8.h"

#define BONES 15
#define FF8_MAX_BONES 64
#define FF8_MAX_VERTS 8192
#define FF8_TARGET_HEIGHT 1900.0

/* Canonical 15-bone human parent table (matches pe_imp_fit.c k_human). */
static const int16_t k_human_parent[BONES] = {-1, 0, 1, 2, 3, 1, 5, 6, 0, 0, 9, 10, 0, 12, 13};

typedef struct { const uint8_t *b; uint32_t size; } Buf;
static int ok(const Buf *x, uint64_t at, uint64_t len) { return at <= x->size && len <= x->size - at; }
static unsigned u16at(const Buf *x, uint32_t at) { return (unsigned)x->b[at] | ((unsigned)x->b[at + 1] << 8); }
static uint32_t u32at(const Buf *x, uint32_t at) { return u16at(x, at) | ((uint32_t)u16at(x, at + 2) << 16); }
static int16_t s16at(const Buf *x, uint32_t at) { return (int16_t)u16at(x, at); }

typedef struct { PeImpFace *f; uint32_t count, cap; } FaceList;
static int fl_push(FaceList *l, const PeImpFace *f) {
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

typedef struct {
    int parent;
    int len;           /* positive bone length = abs(s16 len) */
    int nv;            /* vertex count attached to this bone */
    int canon;         /* mapped canonical bone 0..14 */
    int up;            /* 1 = upward frame (chest/neck/head), 0 = downward frame (hips/limbs) */
    double pos[3];     /* rest position in FF8 units (Y down, facing -Z) */
} Ff8Bone;

static int chain_depth(const Ff8Bone *b, int nb, int root) {
    int best = 1;
    for (int i = 0; i < nb; i++) {
        if (b[i].parent == root) {
            int d = 1 + chain_depth(b, nb, i);
            if (d > best) best = d;
        }
    }
    return best;
}

static int subtree_verts(const Ff8Bone *b, int nb, int root) {
    int sum = b[root].nv;
    for (int i = 0; i < nb; i++)
        if (b[i].parent == root) sum += subtree_verts(b, nb, i);
    return sum;
}

static int deepest_child(const Ff8Bone *b, int nb, int root) {
    int best = -1, best_d = -1;
    for (int i = 0; i < nb; i++) {
        if (b[i].parent == root) {
            int d = chain_depth(b, nb, i);
            if (d > best_d) { best_d = d; best = i; }
        }
    }
    return best;
}

/* Mark an entire subtree with canonical bone `canon` and orientation `up`, chaining positions
 * along +Y (downward) or -Y (upward) from each bone's parent. */
static void mark_subtree(Ff8Bone *b, int nb, int root, int canon, int up) {
    b[root].canon = canon;
    b[root].up = up;
    for (int i = 0; i < nb; i++) {
        if (b[i].parent == root) {
            b[i].pos[0] = b[root].pos[0];
            b[i].pos[1] = b[root].pos[1] + (up ? -(double)b[root].len : (double)b[root].len);
            b[i].pos[2] = b[root].pos[2];
            mark_subtree(b, nb, i, canon, up);
        }
    }
}

/* Compute flat unit normal scaled to 4096 for lighting. */
static void compute_face_normal(PeImpFace *f, int corners) {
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

static int16_t clamp_s16(double v) {
    long long r = llround(v);
    if (r < -32768) r = -32768;
    if (r > 32767) r = 32767;
    return (int16_t)r;
}

/* ---- The pose: frame 0 of the first animation (section 2) ----
 * Adapted from OpenVIII (MaKiPL/OpenVIII-monogame, MIT): Core/ExtapathyExtended.cs's BitReader and
 * Core/Battle/Dat/AnimationFrame.cs. A frame is an LSB-first bit stream: the root's position
 * (three values: 2 bits pick 3/6/9/16 bits, signed), 1 bit "extra per bone", then per bone three
 * rotations (1 bit present; 2 bits pick 3/6/8/12 bits, signed; 4096 = 360 degrees), and with the
 * extra bit three more values per bone (1 bit, then 16 bits) that are skipped. A bone's matrix is
 * Z(-z) after Y(-y) after X(-x), each step transposed as OpenVIII does; a child sits its parent's
 * length along the parent's third axis. Vertices are (-x, -y, z) in that space. */
typedef struct { const Buf *x; uint64_t at, end; } Bits;

static int bits_read(Bits *r, int count, int *out) {
    if (r->at + (uint64_t)count > r->end * 8u) return -1;
    uint32_t v = 0;
    for (int i = 0; i < count; i++, r->at++) v |= (uint32_t)((r->x->b[r->at >> 3] >> (r->at & 7)) & 1u) << i;
    *out = (v & (1u << (count - 1))) ? (int)v - (int)(1u << count) : (int)v;
    return 0;
}

static int bits_position(Bits *r, int *out) {
    static const int width[4] = {3, 6, 9, 16};
    int k;
    return bits_read(r, 2, &k) || bits_read(r, width[k & 3], out);
}

static int bits_rotation(Bits *r, int *out) {
    static const int width[4] = {3, 6, 8, 12};
    int on, k;
    *out = 0;
    if (bits_read(r, 1, &on)) return -1;
    if (!(on & 1)) return 0;
    return bits_read(r, 2, &k) || bits_read(r, width[k & 3], out);
}

typedef double Mat3[3][3];

static void mat_mul(Mat3 a, Mat3 b, Mat3 out) {
    Mat3 t;
    for (int i = 0; i < 3; i++)
        for (int j = 0; j < 3; j++) t[i][j] = a[i][0] * b[0][j] + a[i][1] * b[1][j] + a[i][2] * b[2][j];
    memcpy(out, t, sizeof t);
}

/* (a b) transposed: OpenVIII's MatrixMultiply_transpose */
static void mat_mul_t(Mat3 a, Mat3 b, Mat3 out) {
    Mat3 t;
    mat_mul(a, b, t);
    for (int i = 0; i < 3; i++)
        for (int j = 0; j < 3; j++) out[i][j] = t[j][i];
}

static void bone_rotation(const int rot[3], Mat3 out) {
    double r[3];
    for (int c = 0; c < 3; c++) r[c] = -rot[c] / 4096.0 * 2.0 * 3.14159265358979323846;
    Mat3 X = {{1, 0, 0}, {0, cos(r[0]), -sin(r[0])}, {0, sin(r[0]), cos(r[0])}};
    Mat3 Y = {{cos(r[1]), 0, sin(r[1])}, {0, 1, 0}, {-sin(r[1]), 0, cos(r[1])}};
    Mat3 Z = {{cos(r[2]), -sin(r[2]), 0}, {sin(r[2]), cos(r[2]), 0}, {0, 0, 1}};
    Mat3 a;
    mat_mul_t(Y, X, a);
    mat_mul_t(Z, a, out);
}

/* Every bone's rotation and origin in frame 0 of animation 0; -1 if the section doesn't read. */
static int ff8_pose(const Buf *x, uint32_t sec, uint32_t sec_end, const int16_t *size, const int *parent, int nbones,
                    Mat3 *L, Mat3 *R, double (*T)[3]) {
    if (!ok(x, sec, 8) || sec + 8u > sec_end || !u32at(x, sec)) return -1;
    uint32_t anim = sec + u32at(x, sec + 4);
    if (anim + 1u >= sec_end || !x->b[anim]) return -1;
    Bits r = {x, (uint64_t)(anim + 1u) * 8u, sec_end};
    int pos, extra, v;
    for (int c = 0; c < 3; c++) if (bits_position(&r, &pos)) return -1;   /* the root's place: not used */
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

/* Pose again every bone below `root` from its local turn (R and T of `root` already set). */
static void ff8_repose(int root, const int16_t *size, const int *parent, int nbones, Mat3 *L, Mat3 *R, double (*T)[3]) {
    for (int k = root + 1; k < nbones; k++) {
        int a = parent[k];
        while (a >= 0 && a != root) a = parent[a];
        if (a < 0) continue;
        const int pk = parent[k];
        mat_mul(R[pk], L[k], R[k]);
        for (int c = 0; c < 3; c++) T[k][c] = R[pk][c][2] * size[pk] + T[pk][c];
    }
}

static void ff8_posed(Mat3 R, const double T[3], const int16_t v[3], double out[3]) {
    const double a[3] = {-(double)v[0], -(double)v[1], (double)v[2]};
    for (int c = 0; c < 3; c++) out[c] = R[c][0] * a[0] + R[c][1] * a[1] + R[c][2] * a[2] + T[c];
}

#define NEED(at, len, what) do { \
    if (!ok(&x, (at), (len))) { if (why && n) snprintf(why, n, "FF8 DAT: %s past the end", what); goto bad; } \
} while (0)

int ff8_battle_char_parse(const uint8_t *data, uint32_t size, PeImpModel *m, char *why, size_t n) {
    Buf x = {data, size};
    FaceList out[BONES][2];
    memset(out, 0, sizeof out);
    memset(m, 0, sizeof *m);

    int16_t (*vpos)[3] = NULL;
    uint16_t *vbone = NULL;

    NEED(0, 8, "header");
    uint32_t nsec = u32at(&x, 0);
    if (nsec != 7 && nsec != 10) {
        if (why && n) snprintf(why, n, "FF8 DAT: expected 7 or 10 sections, got %u", nsec);
        goto bad;
    }
    NEED(4, (uint64_t)(nsec + 1) * 4, "section table");
    uint32_t sec_off[16];
    for (uint32_t i = 0; i <= nsec; i++) {
        sec_off[i] = u32at(&x, 4 + i * 4);
        if (sec_off[i] > size || (i > 0 && sec_off[i] < sec_off[i - 1])) {
            if (why && n) snprintf(why, n, "FF8 DAT: invalid section table");
            goto bad;
        }
    }

    /* ---- Section 0: Skeleton ---- */
    uint32_t s0 = sec_off[0], s0_end = sec_off[1];
    NEED(s0, 16, "skeleton header");
    int nbones = (int)u16at(&x, s0);
    if (nbones < 15 || nbones > FF8_MAX_BONES) {
        if (why && n) snprintf(why, n, "FF8 DAT: unsupported bone count %d", nbones);
        goto bad;
    }
    if (s0 + 16u + (uint32_t)nbones * 48u > s0_end) {
        if (why && n) snprintf(why, n, "FF8 DAT: truncated skeleton");
        goto bad;
    }

    Ff8Bone fb[FF8_MAX_BONES];
    int16_t bsize[FF8_MAX_BONES];
    int bparent[FF8_MAX_BONES];
    memset(fb, 0, sizeof fb);
    for (int i = 0; i < nbones; i++) {
        uint32_t at = s0 + 16u + (uint32_t)i * 48u;
        unsigned par = u16at(&x, at);
        int16_t len = s16at(&x, at + 2);
        fb[i].parent = (par == 0xFFFFu) ? -1 : (int)par;
        if (fb[i].parent >= nbones) {
            if (why && n) snprintf(why, n, "FF8 DAT: bone %d parent %d out of range", i, fb[i].parent);
            goto bad;
        }
        fb[i].len = len < 0 ? -len : len;
        bsize[i] = len, bparent[i] = fb[i].parent;
    }

    /* ---- Section 2: the pose every bone holds in frame 0 of the first (idle) animation ---- */
    Mat3 L[FF8_MAX_BONES], R[FF8_MAX_BONES];
    double T[FF8_MAX_BONES][3];
    if (nsec < 4 || ff8_pose(&x, sec_off[2], sec_off[3], bsize, bparent, nbones, L, R, T)) {
        if (why && n) snprintf(why, n, "FF8 DAT: the first animation's first frame doesn't read");
        goto bad;
    }
    double vsum[FF8_MAX_BONES][3];
    memset(vsum, 0, sizeof vsum);

    /* ---- Section 1: Pre-scan vertex counts per bone ---- */
    uint32_t s1 = sec_off[1], s1_end = sec_off[2];
    NEED(s1, 4, "geometry header");
    uint32_t nobjs = u32at(&x, s1);
    if (nobjs == 0 || nobjs > 16) {
        if (why && n) snprintf(why, n, "FF8 DAT: bad object count %u", nobjs);
        goto bad;
    }
    NEED(s1 + 4, (uint64_t)nobjs * 4, "object table");
    for (uint32_t o = 0; o < nobjs; o++) {
        uint32_t off = u32at(&x, s1 + 4 + o * 4);
        uint32_t p = s1 + off;
        NEED(p, 2, "nvdata");
        uint16_t nvg = (uint16_t)u16at(&x, p);
        p += 2;
        for (uint16_t g = 0; g < nvg; g++) {
            NEED(p, 4, "vgroup");
            uint16_t b = (uint16_t)u16at(&x, p);
            uint16_t nv = (uint16_t)u16at(&x, p + 2);
            p += 4;
            NEED(p, (uint64_t)nv * 6, "vertices");
            if (b < (uint16_t)nbones) {
                fb[b].nv += nv;
                for (uint16_t v = 0; v < nv; v++) {
                    const int16_t lv[3] = {s16at(&x, p + 6u * v), s16at(&x, p + 6u * v + 2), s16at(&x, p + 6u * v + 4)};
                    double w[3];
                    ff8_posed(R[b], T[b], lv, w);
                    for (int c = 0; c < 3; c++) vsum[b][c] += w[c];
                }
            }
            p += (uint32_t)nv * 6u;
        }
        if (p > s1_end) {
            if (why && n) snprintf(why, n, "FF8 DAT: object %u vertices past section", o);
            goto bad;
        }
    }

    /* ---- Classify FF8 bones into canonical 15-bone human skeleton & build rest pose ---- */
    /* Root (0) -> Chest (1) going UP (-Y) and Hips (2) going DOWN (+Y). */
    fb[0].canon = 0; fb[0].up = 1;
    fb[1].canon = 0; fb[1].up = 1;
    fb[2].canon = 1; fb[2].up = 0;
    double chest_h = (double)fb[1].len;
    double hips_h  = (double)fb[2].len;

    /* Find leg pair under bone 2: two children with depth == 4 and matching length. */
    int leg_r = -1, leg_l = -1;
    for (int a = 0; a < nbones && leg_r < 0; a++) {
        if (fb[a].parent != 2 || chain_depth(fb, nbones, a) != 4) continue;
        for (int b = a + 1; b < nbones; b++) {
            if (fb[b].parent == 2 && chain_depth(fb, nbones, b) == 4 && fb[b].len == fb[a].len) {
                leg_r = a; leg_l = b; break;
            }
        }
    }
    if (leg_r < 0 || leg_l < 0) {
        if (why && n) snprintf(why, n, "FF8 DAT: couldn't identify leg bone pair");
        goto bad;
    }

    /* Find arm pair under bone 1: two children with depth == 5 and matching length. */
    int arm_r = -1, arm_l = -1;
    for (int a = 0; a < nbones && arm_r < 0; a++) {
        if (fb[a].parent != 1 || chain_depth(fb, nbones, a) != 5) continue;
        for (int b = a + 1; b < nbones; b++) {
            if (fb[b].parent == 1 && chain_depth(fb, nbones, b) == 5 && fb[b].len == fb[a].len) {
                arm_r = a; arm_l = b; break;
            }
        }
    }
    if (arm_r < 0 || arm_l < 0) {
        if (why && n) snprintf(why, n, "FF8 DAT: couldn't identify arm bone pair");
        goto bad;
    }

    /* Find head/neck root under bone 1: unpaired child with most subtree vertices. */
    int head_root = -1, best_hv = -1;
    for (int a = 0; a < nbones; a++) {
        if (fb[a].parent != 1 || a == arm_r || a == arm_l) continue;
        int sv = subtree_verts(fb, nbones, a);
        if (sv > best_hv) { best_hv = sv; head_root = a; }
    }
    if (head_root < 0) {
        if (why && n) snprintf(why, n, "FF8 DAT: couldn't identify head bone");
        goto bad;
    }

    /* The posed body's own frame: up from the hips to the neck, forward the way the feet point
     * (from each foot's joint to its mesh), left = up x forward. Every posed point is then read in
     * that frame as the importer wants it (left +X, Y down, facing -Z): a rotation, never a mirror. */
    double up[3], fwd[3] = {0, 0, 0}, left[3];
    int foot_of[2] = {-1, -1}, hand_of[2] = {-1, -1};
    {
        double l = 0;
        for (int c = 0; c < 3; c++) up[c] = T[head_root][c] - T[2][c], l += up[c] * up[c];
        if (l < 1e-6) { if (why && n) snprintf(why, n, "FF8 DAT: no height between hips and neck"); goto bad; }
        for (int c = 0; c < 3; c++) up[c] /= sqrt(l);
        const int legs[2] = {leg_r, leg_l}, arms[2] = {arm_r, arm_l};
        for (int s = 0; s < 2; s++) {
            int k = legs[s];
            for (int d = 0; d < 3 && k >= 0; d++) k = deepest_child(fb, nbones, k);   /* hip > thigh > shin > foot */
            foot_of[s] = k;
            k = arms[s];
            for (int d = 0; d < 4 && k >= 0; d++) k = deepest_child(fb, nbones, k);   /* clavicle > ... > hand */
            hand_of[s] = k;
            if (foot_of[s] < 0 || hand_of[s] < 0) { if (why && n) snprintf(why, n, "FF8 DAT: a limb is too short"); goto bad; }
            double sum[3] = {0, 0, 0};
            int cnt = 0;
            for (int b = 0; b < nbones; b++) {                      /* the foot's subtree: the foot and toes */
                int a = b;
                while (a >= 0 && a != foot_of[s]) a = fb[a].parent;
                if (a < 0) continue;
                for (int c = 0; c < 3; c++) sum[c] += vsum[b][c];
                cnt += fb[b].nv;
            }
            if (cnt)
                for (int c = 0; c < 3; c++) fwd[c] += sum[c] / cnt - T[foot_of[s]][c];
        }
        double d = fwd[0] * up[0] + fwd[1] * up[1] + fwd[2] * up[2];
        l = 0;
        for (int c = 0; c < 3; c++) fwd[c] -= d * up[c], l += fwd[c] * fwd[c];
        if (l < 1e-6) { if (why && n) snprintf(why, n, "FF8 DAT: can't tell which way the feet point"); goto bad; }
        for (int c = 0; c < 3; c++) fwd[c] /= sqrt(l);
        /* The party faces the enemy, -Z in this space. The feet give the stance's turn (Zell's and
         * Rinoa's are well off it), but feet hidden under a dress (Edea's hem) can point back. */
        if (fwd[2] > 0)
            for (int c = 0; c < 3; c++) fwd[c] = -fwd[c];
        left[0] = up[1] * fwd[2] - up[2] * fwd[1];
        left[1] = up[2] * fwd[0] - up[0] * fwd[2];
        left[2] = up[0] * fwd[1] - up[1] * fwd[0];
        /* side 0 is the character's left (+X): swap the pairs whose first member is on the right */
        double lx[2], ax[2];
        for (int s = 0; s < 2; s++) {
            lx[s] = ax[s] = 0;
            for (int c = 0; c < 3; c++) lx[s] += T[foot_of[s]][c] * left[c], ax[s] += T[hand_of[s]][c] * left[c];
        }
        if (lx[0] < lx[1]) { int t = leg_r; leg_r = leg_l, leg_l = t; t = foot_of[0]; foot_of[0] = foot_of[1], foot_of[1] = t; }
        if (ax[0] < ax[1]) { int t = arm_r; arm_r = arm_l, arm_l = t; t = hand_of[0]; hand_of[0] = hand_of[1], hand_of[1] = t; }

        /* Stand them square. The battle stance turns the hips off the feet, the shoulders off the
         * hips and the head toward the enemy; a costume faces ahead. So: forward is square to the
         * hips (the line between the thighs, on the side the feet point); the upper body (bone 1
         * and all it carries) turns about up until the shoulders are square to it too; and the
         * neck and head lose their own turn (the bones from the neck to the head's mesh, as in the
         * model's rest, where every bone shares its parent's axes), so the head sits as the chest
         * does. Hair, ponytails, arms and coats keep their own pose. */
        const int th0 = deepest_child(fb, nbones, leg_r), th1 = deepest_child(fb, nbones, leg_l);
        double h[3], hl = 0, hd = 0;
        for (int c = 0; c < 3; c++) h[c] = T[th0][c] - T[th1][c], hd += h[c] * up[c];
        for (int c = 0; c < 3; c++) h[c] -= hd * up[c], hl += h[c] * h[c];
        if (th0 >= 0 && th1 >= 0 && hl > 1e-6) {
            if (h[0] * left[0] + h[1] * left[1] + h[2] * left[2] < 0) for (int c = 0; c < 3; c++) h[c] = -h[c];
            for (int c = 0; c < 3; c++) left[c] = h[c] / sqrt(hl);
            fwd[0] = left[1] * up[2] - left[2] * up[1];               /* left x up */
            fwd[1] = left[2] * up[0] - left[0] * up[2];
            fwd[2] = left[0] * up[1] - left[1] * up[0];
        }
        int big = -1;                                                /* the head's mesh */
        for (int b = 0; b < nbones; b++) {
            int a = b;
            while (a >= 0 && a != head_root) a = fb[a].parent;
            if (a >= 0 && (big < 0 || fb[b].nv > fb[big].nv)) big = b;
        }
        Mat3 was;                                                    /* the head as posed, to compare */
        memcpy(was, R[big], sizeof was);
        for (int a = big; a >= 0; a = a == head_root ? -1 : fb[a].parent) {
            memset(L[a], 0, sizeof L[a]);
            L[a][0][0] = L[a][1][1] = L[a][2][2] = 1;
        }
        const int sh0 = deepest_child(fb, nbones, arm_r), sh1 = deepest_child(fb, nbones, arm_l);
        double sv[3], sd = 0;
        for (int c = 0; c < 3; c++) sv[c] = T[sh0][c] - T[sh1][c], sd += sv[c] * up[c];
        for (int c = 0; c < 3; c++) sv[c] -= sd * up[c];
        const double cs = sv[0] * left[0] + sv[1] * left[1] + sv[2] * left[2];
        const double sn = up[0] * (left[1] * sv[2] - left[2] * sv[1]) + up[1] * (left[2] * sv[0] - left[0] * sv[2]) +
                          up[2] * (left[0] * sv[1] - left[1] * sv[0]);
        const double turn = (sh0 >= 0 && sh1 >= 0 && cs * cs + sn * sn > 1e-6) ? -atan2(sn, cs) : 0;
        Mat3 Q, q1;                                                  /* about up, by turn (Rodrigues) */
        const double co = cos(turn), si = sin(turn);
        for (int i = 0; i < 3; i++)
            for (int j = 0; j < 3; j++) Q[i][j] = (i == j ? co : 0) + (1 - co) * up[i] * up[j];
        Q[0][1] -= si * up[2], Q[0][2] += si * up[1];
        Q[1][0] += si * up[2], Q[1][2] -= si * up[0];
        Q[2][0] -= si * up[1], Q[2][1] += si * up[0];
        mat_mul(Q, R[1], q1);
        memcpy(R[1], q1, sizeof q1);
        ff8_repose(1, bsize, bparent, nbones, L, R, T);
        /* A head whose own axes are not its chest's (Irvine's faces the other way at rest) would
         * now look over its shoulder: no idle stance turns a head that far, so turn it back. */
        mat_mul(Q, was, q1);
        double yaw[2];
        int col = 0;
        for (int w = 0; w < 2; w++) {
            const Mat3 *M = w ? (const Mat3 *)&R[big] : (const Mat3 *)&q1;
            double best = -1, v[3] = {0, 0, 0};
            for (int c2 = 0; c2 < 3; c2++) {                         /* the posed head's most level axis */
                if (w && c2 != col) continue;
                double t[3], td = 0, tl = 0;
                for (int c = 0; c < 3; c++) t[c] = (*M)[c][c2], td += t[c] * up[c];
                for (int c = 0; c < 3; c++) t[c] -= td * up[c], tl += t[c] * t[c];
                if (tl > best) best = tl, col = c2, memcpy(v, t, sizeof v);
            }
            yaw[w] = atan2(v[0] * fwd[0] + v[1] * fwd[1] + v[2] * fwd[2], v[0] * left[0] + v[1] * left[1] + v[2] * left[2]);
        }
        double dy = yaw[1] - yaw[0];
        while (dy > 3.14159265358979323846) dy -= 2 * 3.14159265358979323846;
        while (dy < -3.14159265358979323846) dy += 2 * 3.14159265358979323846;
        if (fabs(dy) > 2.0 * 3.14159265358979323846 / 3.0) {
            for (int i = 0; i < 3; i++)
                for (int j = 0; j < 3; j++) Q[i][j] = (i == j ? -1 : 0) + 2 * up[i] * up[j];   /* half a turn about up */
            mat_mul(Q, R[head_root], q1);
            memcpy(R[head_root], q1, sizeof q1);
            ff8_repose(head_root, bsize, bparent, nbones, L, R, T);
        }
    }
#define FRAME(p, out) do { \
        (out)[0] = (p)[0] * left[0] + (p)[1] * left[1] + (p)[2] * left[2]; \
        (out)[1] = -((p)[0] * up[0] + (p)[1] * up[1] + (p)[2] * up[2]); \
        (out)[2] = -((p)[0] * fwd[0] + (p)[1] * fwd[1] + (p)[2] * fwd[2]); \
    } while (0)

    /* Place canonical 15-bone rest positions in FF8 units (Y down, facing -Z). */
    double re_ff8[BONES][3];
    memset(re_ff8, 0, sizeof re_ff8);
    /* 0: Chest at origin; 1: Hips at (0, 0, 0) (waist/pelvis). */
    re_ff8[0][1] = 0.0;
    re_ff8[1][1] = 0.0;

    /* Place legs: side 0 (+X) = Left (canonical 2,3,4), side 1 (-X) = Right (canonical 5,6,7),
     * matching RE2/FF7 (facing -Z, Y down: character's left is +X, right is -X). */
    int leg_roots[2] = {leg_r, leg_l};
    int leg_canon[2][3] = {{2, 3, 4}, {5, 6, 7}};
    double leg_sign[2] = {+1.0, -1.0};
    double foot_y = hips_h;
    for (int s = 0; s < 2; s++) {
        int hip = leg_roots[s];
        int thigh = deepest_child(fb, nbones, hip);
        int shin  = thigh >= 0 ? deepest_child(fb, nbones, thigh) : -1;
        int foot  = shin  >= 0 ? deepest_child(fb, nbones, shin)  : -1;
        double lx = leg_sign[s] * (double)fb[hip].len;
        double y0 = hips_h;
        fb[hip].pos[0] = lx; fb[hip].pos[1] = y0; fb[hip].pos[2] = 0.0;
        mark_subtree(fb, nbones, hip, 1, 0);
        if (thigh >= 0) {
            fb[thigh].pos[0] = lx; fb[thigh].pos[1] = y0; fb[thigh].pos[2] = 0.0;
            mark_subtree(fb, nbones, thigh, leg_canon[s][0], 0);
            re_ff8[leg_canon[s][0]][0] = lx;
            re_ff8[leg_canon[s][0]][1] = y0;
            double y1 = y0 + (double)fb[thigh].len;
            if (shin >= 0) {
                fb[shin].pos[0] = lx; fb[shin].pos[1] = y1; fb[shin].pos[2] = 0.0;
                mark_subtree(fb, nbones, shin, leg_canon[s][1], 0);
                re_ff8[leg_canon[s][1]][0] = lx;
                re_ff8[leg_canon[s][1]][1] = y1;
                double y2 = y1 + (double)fb[shin].len;
                if (foot >= 0) {
                    fb[foot].pos[0] = lx; fb[foot].pos[1] = y2; fb[foot].pos[2] = 0.0;
                    mark_subtree(fb, nbones, foot, leg_canon[s][2], 0);
                    re_ff8[leg_canon[s][2]][0] = lx;
                    re_ff8[leg_canon[s][2]][1] = y2;
                    if (y2 > foot_y) foot_y = y2;
                }
            }
        }
    }

    /* Extra children of bone 2 (e.g. Rinoa's skirt/duster) hang from Hips (1). */
    for (int a = 0; a < nbones; a++) {
        if (fb[a].parent == 2 && a != leg_r && a != leg_l) {
            fb[a].pos[0] = 0.0; fb[a].pos[1] = hips_h; fb[a].pos[2] = 0.0;
            mark_subtree(fb, nbones, a, 1, 0);
        }
    }

    /* Place arms: side 0 (+X) = Left (canonical 9,10,11), side 1 (-X) = Right (canonical 12,13,14). */
    int arm_roots[2] = {arm_r, arm_l};
    int arm_canon[2][3] = {{9, 10, 11}, {12, 13, 14}};
    double arm_sign[2] = {+1.0, -1.0};
    for (int s = 0; s < 2; s++) {
        int clav = arm_roots[s];
        int sh   = deepest_child(fb, nbones, clav);
        int ua   = sh >= 0 ? deepest_child(fb, nbones, sh) : -1;
        int fa   = ua >= 0 ? deepest_child(fb, nbones, ua) : -1;
        int ha   = fa >= 0 ? deepest_child(fb, nbones, fa) : -1;
        double ax = arm_sign[s] * (double)fb[clav].len;
        double ay0 = -chest_h;
        fb[clav].pos[0] = arm_sign[s] * (double)fb[clav].len;
        fb[clav].pos[1] = ay0;
        fb[clav].pos[2] = 0.0;
        mark_subtree(fb, nbones, clav, 0, 0);
        if (sh >= 0) {
            fb[sh].pos[0] = ax; fb[sh].pos[1] = ay0; fb[sh].pos[2] = 0.0;
            mark_subtree(fb, nbones, sh, arm_canon[s][0], 0);
            re_ff8[arm_canon[s][0]][0] = ax;
            re_ff8[arm_canon[s][0]][1] = ay0;
            double ay1 = ay0 + (double)fb[sh].len;
            if (ua >= 0) {
                fb[ua].pos[0] = ax; fb[ua].pos[1] = ay1; fb[ua].pos[2] = 0.0;
                mark_subtree(fb, nbones, ua, arm_canon[s][0], 0);
                double ay2 = ay1 + (double)fb[ua].len;
                if (fa >= 0) {
                    fb[fa].pos[0] = ax; fb[fa].pos[1] = ay2; fb[fa].pos[2] = 0.0;
                    mark_subtree(fb, nbones, fa, arm_canon[s][1], 0);
                    re_ff8[arm_canon[s][1]][0] = ax;
                    re_ff8[arm_canon[s][1]][1] = ay2;
                    double ay3 = ay2 + (double)fb[fa].len;
                    if (ha >= 0) {
                        fb[ha].pos[0] = ax; fb[ha].pos[1] = ay3; fb[ha].pos[2] = 0.0;
                        mark_subtree(fb, nbones, ha, arm_canon[s][2], 0);
                        re_ff8[arm_canon[s][2]][0] = ax;
                        re_ff8[arm_canon[s][2]][1] = ay3;
                    }
                }
            }
        }
    }

    /* Place neck/head chain growing UP (-Y) from top of chest (0, -chest_h, 0). */
    fb[head_root].pos[0] = 0.0;
    fb[head_root].pos[1] = -chest_h;
    fb[head_root].pos[2] = 0.0;
    mark_subtree(fb, nbones, head_root, 8, 1);
    re_ff8[8][0] = 0.0;
    re_ff8[8][1] = -chest_h;

    /* Extra children of bone 1 (coats/collar/Edea's crest) attach to Chest (0). */
    for (int a = 0; a < nbones; a++) {
        if (fb[a].parent == 1 && a != arm_r && a != arm_l && a != head_root) {
            fb[a].pos[0] = 0.0; fb[a].pos[1] = -chest_h; fb[a].pos[2] = 0.0;
            mark_subtree(fb, nbones, a, 0, 0);
        }
    }

    /* The joints where the pose puts them (the lines above only sort the bones into parts): each
     * part's joint is its first bone's origin, read in the body's frame. */
    {
        int at[BONES];
        for (int r = 0; r < BONES; r++) at[r] = -1;
        at[0] = 1, at[1] = 2, at[8] = head_root;
        const int legs[2] = {leg_r, leg_l}, arms[2] = {arm_r, arm_l};
        for (int s = 0; s < 2; s++) {
            int th = deepest_child(fb, nbones, legs[s]);
            int sn = th >= 0 ? deepest_child(fb, nbones, th) : -1;
            int ua = deepest_child(fb, nbones, arms[s]);              /* the shoulder */
            int el = ua >= 0 ? deepest_child(fb, nbones, ua) : -1;
            int fa = el >= 0 ? deepest_child(fb, nbones, el) : -1;
            at[2 + 3 * s] = th, at[3 + 3 * s] = sn, at[4 + 3 * s] = foot_of[s];
            at[9 + 3 * s] = ua, at[10 + 3 * s] = fa, at[11 + 3 * s] = hand_of[s];
        }
        for (int r = 0; r < BONES; r++) {
            if (at[r] < 0) { if (why && n) snprintf(why, n, "FF8 DAT: joint %d not found", r); goto bad; }
            FRAME(T[at[r]], re_ff8[r]);
        }
        foot_y = re_ff8[4][1] > re_ff8[7][1] ? re_ff8[4][1] : re_ff8[7][1];
    }
    (void)chest_h;
    /* Scale skeleton so standing joint height (foot_y - neck_y) == FF8_TARGET_HEIGHT (~1900). */
    double ff8_joint_h = foot_y - re_ff8[8][1];
    if (ff8_joint_h < 100.0) ff8_joint_h = 20000.0;
    double scale = FF8_TARGET_HEIGHT / ff8_joint_h;

    /* ---- Section N-2: TIM textures (8-bit indexed, combined into 128x256) ---- */
    uint32_t stex = sec_off[nsec - 2], stex_end = sec_off[nsec - 1];
    NEED(stex, 4, "texture header");
    uint32_t ntim = u32at(&x, stex);
    if (ntim == 0 || ntim > 8) {
        if (why && n) snprintf(why, n, "FF8 DAT: unexpected TIM count %u", ntim);
        goto bad;
    }
    NEED(stex + 4, (uint64_t)ntim * 4, "texture table");

    m->w = 128;
    m->h = 256;
    m->pal_rows = ntim;
    m->pal = calloc(ntim, sizeof *m->pal);
    m->image = calloc((size_t)m->w * m->h, 1);
    if (!m->pal || !m->image) {
        if (why && n) snprintf(why, n, "out of memory");
        goto bad;
    }

    uint16_t tim_clut_word[8] = {0};
    for (uint32_t t = 0; t < ntim; t++) {
        uint32_t toff = u32at(&x, stex + 4 + t * 4);
        uint32_t tp = stex + toff;
        NEED(tp, 20, "TIM header");
        if (u32at(&x, tp) != 0x10u) {
            if (why && n) snprintf(why, n, "FF8 DAT: TIM %u bad magic", t);
            goto bad;
        }
        uint32_t flags = u32at(&x, tp + 4);
        if ((flags & 3u) != 1u || !(flags & 8u)) {
            if (why && n) snprintf(why, n, "FF8 DAT: TIM %u not 8-bit with CLUT", t);
            goto bad;
        }
        uint32_t csz = u32at(&x, tp + 8);
        uint16_t cx = (uint16_t)u16at(&x, tp + 12), cy = (uint16_t)u16at(&x, tp + 14);
        uint16_t cw = (uint16_t)u16at(&x, tp + 16), ch = (uint16_t)u16at(&x, tp + 18);
        tim_clut_word[t] = (uint16_t)((cy << 6) | ((cx >> 4) & 63u));
        if (cw < 16 || cw > 256 || ch == 0) {
            if (why && n) snprintf(why, n, "FF8 DAT: TIM %u bad CLUT %ux%u", t, cw, ch);
            goto bad;
        }
        NEED(tp + 20, (uint64_t)cw * 2u, "TIM CLUT");
        for (uint16_t c = 0; c < cw && c < 256; c++)
            m->pal[t][c] = (uint16_t)u16at(&x, tp + 20 + (uint32_t)c * 2u);

        uint32_t img = tp + 8 + csz;
        NEED(img, 12, "TIM image header");
        uint32_t iy = u16at(&x, img + 6) & 255u;
        uint32_t iw = u16at(&x, img + 8) * 2u;
        uint32_t ih = u16at(&x, img + 10);
        if (iw > m->w || iy + ih > m->h) {
            if (why && n) snprintf(why, n, "FF8 DAT: TIM %u image %ux%u@y=%u overflows 128x256", t, iw, ih, iy);
            goto bad;
        }
        NEED(img + 12, (uint64_t)iw * ih, "TIM pixels");
        for (uint32_t row = 0; row < ih; row++)
            memcpy(m->image + (size_t)(iy + row) * m->w, x.b + img + 12 + (size_t)row * iw, iw);
        if (img + 12 + iw * ih > stex_end) {
            if (why && n) snprintf(why, n, "FF8 DAT: TIM %u past texture section", t);
            goto bad;
        }
    }

    /* ---- Section 1: Parse geometry across all objects into canonical 15 parts ---- */
    vpos = malloc(FF8_MAX_VERTS * sizeof *vpos);
    vbone = malloc(FF8_MAX_VERTS * sizeof *vbone);
    if (!vpos || !vbone) { if (why && n) snprintf(why, n, "out of memory"); goto bad; }

    /* Compute integer canonical bone rest positions & relative offsets. */
    int32_t re_pos[BONES][3];
    for (int r = 0; r < BONES; r++) {
        for (int c = 0; c < 3; c++) re_pos[r][c] = (int32_t)llround(re_ff8[r][c] * scale);
    }

    uint32_t total_faces = 0;
    for (uint32_t o = 0; o < nobjs; o++) {
        uint32_t off = u32at(&x, s1 + 4 + o * 4);
        uint32_t p = s1 + off;
        NEED(p, 2, "nvdata");
        uint16_t nvg = (uint16_t)u16at(&x, p);
        p += 2;
        uint32_t nv_total = 0;
        for (uint16_t g = 0; g < nvg; g++) {
            NEED(p, 4, "vgroup");
            uint16_t b = (uint16_t)u16at(&x, p);
            uint16_t nv = (uint16_t)u16at(&x, p + 2);
            p += 4;
            NEED(p, (uint64_t)nv * 6, "vertices");
            if (b >= (uint16_t)nbones || nv_total + nv > FF8_MAX_VERTS) {
                if (why && n) snprintf(why, n, "FF8 DAT: vertex group out of bounds");
                goto bad;
            }
            for (uint16_t v = 0; v < nv; v++) {
                vbone[nv_total] = b;
                vpos[nv_total][0] = s16at(&x, p + (uint32_t)v * 6u + 0);
                vpos[nv_total][1] = s16at(&x, p + (uint32_t)v * 6u + 2);
                vpos[nv_total][2] = s16at(&x, p + (uint32_t)v * 6u + 4);
                nv_total++;
            }
            p += (uint32_t)nv * 6u;
        }
        /* Align relative to sec 1 start. */
        uint32_t rel_p = p - s1;
        if (rel_p & 3u) p += 4u - (rel_p & 3u);
        NEED(p, 12, "faces header");
        uint16_t ntri = (uint16_t)u16at(&x, p);
        uint16_t nquad = (uint16_t)u16at(&x, p + 2);
        p += 12;
        NEED(p, (uint64_t)ntri * 16u + (uint64_t)nquad * 20u, "faces");

        for (int kind = 0; kind < 2; kind++) {
            uint32_t count = kind ? nquad : ntri;
            uint32_t stride = kind ? 20u : 16u;
            int corners = kind ? 4 : 3;
            uint32_t fbase = p + (kind ? (uint32_t)ntri * 16u : 0u);
            static const uint8_t uv3[3] = {8, 12, 6};
            static const uint8_t uv4[4] = {8, 12, 16, 18};
            /* FF8 raw faces have inward (v1-v0)x(v2-v0) winding; swap corners 1<->2 so both
             * triangles (0,2,1) and Z-order quads (0,2,1,3) have outward winding and normals. */
            static const int k_wind[4] = {0, 2, 1, 3};
            for (uint32_t i = 0; i < count; i++) {
                uint32_t a = fbase + i * stride;
                uint16_t vi[4];
                int cb[4];
                for (int j = 0; j < corners; j++) {
                    vi[j] = (uint16_t)(u16at(&x, a + (uint32_t)j * 2u) & 0x0FFFu);
                    if (vi[j] >= nv_total) {
                        if (why && n) snprintf(why, n, "FF8 DAT: face vertex %u >= %u", vi[j], nv_total);
                        goto bad;
                    }
                    cb[j] = fb[vbone[vi[j]]].canon;
                }
                /* Majority vote for canonical bone ownership (tie -> lowest bone index). */
                int owner = cb[0], best_cnt = 0;
                for (int j = 0; j < corners; j++) {
                    int cnt = 0;
                    for (int k = 0; k < corners; k++) cnt += (cb[k] == cb[j]);
                    if (cnt > best_cnt || (cnt == best_cnt && cb[j] < owner)) {
                        best_cnt = cnt;
                        owner = cb[j];
                    }
                }
                PeImpFace f;
                memset(&f, 0, sizeof f);
                for (int j = 0; j < corners; j++) {
                    int s = k_wind[j];
                    double pw[3], w[3];
                    ff8_posed(R[vbone[vi[s]]], T[vbone[vi[s]]], vpos[vi[s]], pw);
                    FRAME(pw, w);
                    for (int c = 0; c < 3; c++)
                        f.v[j][c] = clamp_s16(w[c] * scale - (double)re_pos[owner][c]);
                    uint32_t uat = a + (kind ? uv4[s] : uv3[s]);
                    uint8_t u = x.b[uat], v = x.b[uat + 1];
                    if (u >= m->w) u = (uint8_t)(m->w - 1);
                    if (v >= m->h) v = (uint8_t)(m->h - 1);
                    f.uv[j][0] = u;
                    f.uv[j][1] = v;
                }
                compute_face_normal(&f, corners);
                uint16_t raw_clut = (uint16_t)u16at(&x, a + 10);
                uint32_t pal_idx = 0;
                for (uint32_t t = 0; t < ntim; t++) {
                    if (tim_clut_word[t] == raw_clut) { pal_idx = t; break; }
                }
                f.clut = (uint16_t)(pal_idx << 6);
                f.page = (uint16_t)(0x80u | (u16at(&x, a + 14) & 0x200u ? PE_IMP_FACE_BLEND : 0u));   /* Edea's veil, no one else's */
                if (++total_faces > PE_IMP_MODEL_FACES_MAX || fl_push(&out[owner][kind], &f)) {
                    if (why && n) snprintf(why, n, "FF8 DAT: too many faces");
                    goto bad;
                }
            }
        }
    }

    free(vpos); vpos = NULL;
    free(vbone); vbone = NULL;

    /* ---- Assemble PeImpModel ---- */
    m->bones = BONES;
    m->parts = BONES;
    m->parent = malloc(BONES * sizeof *m->parent);
    m->rel = calloc(BONES, sizeof *m->rel);
    m->pos = calloc(BONES, sizeof *m->pos);
    m->part = calloc(BONES, sizeof *m->part);
    if (!m->parent || !m->rel || !m->pos || !m->part) {
        if (why && n) snprintf(why, n, "out of memory");
        goto bad;
    }
    for (int r = 0; r < BONES; r++) {
        m->parent[r] = k_human_parent[r];
        for (int c = 0; c < 3; c++) {
            m->pos[r][c] = re_pos[r][c];
            m->rel[r][c] = re_pos[r][c] - (m->parent[r] >= 0 ? re_pos[m->parent[r]][c] : 0);
        }
        m->part[r].tri = out[r][0].f;   m->part[r].tris = out[r][0].count;
        m->part[r].quad = out[r][1].f;  m->part[r].quads = out[r][1].count;
        out[r][0].f = out[r][1].f = NULL;
    }
    return pe_imp_model_check(m, why, n);

bad:
    free(vpos);
    free(vbone);
    for (int r = 0; r < BONES; r++) { free(out[r][0].f); free(out[r][1].f); }
    pe_imp_model_free(m);
    return -1;
}

/* "FF8/BATTLE/D0C000.DAT" -> proposed "player/d0c000", name "D0C000" */
static int read_battle_char(const uint8_t *data, uint32_t size, const char *path, PeImpSink *sink,
                            char *why, size_t n) {
    PeImpModel *m = calloc(1, sizeof *m);
    if (!m) return -1;
    if (ff8_battle_char_parse(data, size, m, why, n)) { free(m); return -1; }
    const char *s = strrchr(path, '/');
    s = s ? s + 1 : path;
    char stem[16] = "", id[32];
    size_t k = 0;
    while (s[k] && s[k] != '.' && k + 1 < sizeof stem) stem[k] = s[k], k++;
    stem[k] = 0;
    for (k = 0; stem[k]; k++) id[k] = (char)(stem[k] >= 'A' && stem[k] <= 'Z' ? stem[k] + 32 : stem[k]);
    id[k] = 0;
    char proposed[48];
    snprintf(proposed, sizeof proposed, "player/%s", id);
    return pe_imp_emit(sink, PE_IMP_MODEL, proposed, stem, m);
}

const PeImpReader g_ff8_battle_char_ps1 = {
    {PE_IMP_API_VERSION, sizeof(PeImpReader)}, "ff8", "ps1", "battle-char", 5, PE_IMP_MODEL,
    "FF8/BATTLE/D*C*.DAT", "human player", read_battle_char};

/* Canonical 15-bone human rig (same joint mapping as Dino Crisis / RE2). */
#define B(x) {PE_SEG_BONE, x, 0}
#define MID(x, y) {PE_SEG_MID, x, y}
#define MESH(x) {PE_SEG_MESH, x, 0}
#define J(x) PE_JOINT_##x
#define JB(x) B(J(x))
#define JMID(x, y) MID(J(x), J(y))
#define JMESH(x) MESH(J(x))
const PeImpRig g_ff8_human_rig = {
    "ff8/human", 15,
    {
        {J(CHEST),       {B(0), B(8)},      {JB(CHEST), JB(NECK)}},
        {J(HIPS),        {B(1), MID(2, 5)}, {JB(HIPS), JMID(THIGH_L, THIGH_R)}},
        {J(THIGH_L),     {B(2), B(3)},      {JB(THIGH_L), JB(SHIN_L)}},
        {J(SHIN_L),      {B(3), B(4)},      {JB(SHIN_L), JB(FOOT_L)}},
        {J(FOOT_L),      {B(4), MESH(4)},   {JB(FOOT_L), JMESH(FOOT_L)}},
        {J(THIGH_R),     {B(5), B(6)},      {JB(THIGH_R), JB(SHIN_R)}},
        {J(SHIN_R),      {B(6), B(7)},      {JB(SHIN_R), JB(FOOT_R)}},
        {J(FOOT_R),      {B(7), MESH(7)},   {JB(FOOT_R), JMESH(FOOT_R)}},
        {J(HEAD),        {B(8), MESH(8)},   {JB(NECK), JMESH(HEAD)}},
        {J(UPPER_ARM_L), {B(9), B(10)},     {JB(UPPER_ARM_L), JB(FOREARM_L)}},
        {J(FOREARM_L),   {B(10), B(11)},    {JB(FOREARM_L), JB(HAND_L)}},
        {J(HAND_L),      {B(11), MESH(11)}, {JB(HAND_L), JMESH(HAND_L)}},
        {J(UPPER_ARM_R), {B(12), B(13)},    {JB(UPPER_ARM_R), JB(FOREARM_R)}},
        {J(FOREARM_R),   {B(13), B(14)},    {JB(FOREARM_R), JB(HAND_R)}},
        {J(HAND_R),      {B(14), MESH(14)}, {JB(HAND_R), JMESH(HAND_R)}},
    },
    {-1, -1, 5, 6, 7, 2, 3, 4, -1, 12, 13, 14, 9, 10, 11},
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

const char g_ff8_naming[] =
    "{\"player/d0c000\":  {\"id\": \"player/squall\",         \"name\": \"Squall\"},"
    " \"player/d0c001\":  {\"id\": \"player/squall_seed\",    \"name\": \"Squall (SeeD)\"},"
    " \"player/d1c000\":  {\"id\": \"player/zell\",           \"name\": \"Zell\"},"
    " \"player/d1c001\":  {\"id\": \"player/zell_seed\",      \"name\": \"Zell (SeeD)\"},"
    " \"player/d2c000\":  {\"id\": \"player/irvine\",         \"name\": \"Irvine\"},"
    " \"player/d3c000\":  {\"id\": \"player/quistis\",        \"name\": \"Quistis\"},"
    " \"player/d4c000\":  {\"id\": \"player/rinoa\",          \"name\": \"Rinoa\"},"
    " \"player/d5c000\":  {\"id\": \"player/selphie\",        \"name\": \"Selphie\"},"
    " \"player/d5c001\":  {\"id\": \"player/selphie_seed\",   \"name\": \"Selphie (SeeD)\"},"
    " \"player/d6c000\":  {\"id\": \"player/seifer\",         \"name\": \"Seifer\"},"
    " \"player/d7c000\":  {\"id\": \"player/edea\",           \"name\": \"Edea\"},"
    " \"player/d8c000\":  {\"id\": \"player/laguna\",         \"name\": \"Laguna\"},"
    " \"player/d8c001\":  {\"id\": \"player/laguna_soldier\", \"name\": \"Laguna (Soldier)\"},"
    " \"player/d9c000\":  {\"id\": \"player/kiros\",          \"name\": \"Kiros\"},"
    " \"player/d9c001\":  {\"id\": \"player/kiros_soldier\",  \"name\": \"Kiros (Soldier)\"},"
    " \"player/d10c000\": {\"id\": \"player/ward\",           \"name\": \"Ward\"},"
    " \"player/d10c001\": {\"id\": \"player/ward_soldier\",   \"name\": \"Ward (Soldier)\"}}";
