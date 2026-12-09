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
 * FF8's 23..41 bones are classified automatically into the canonical 15-bone human skeleton
 * (matching RE2/DC1) in a clean upright standing rest pose facing -Z (Y down, height ~1900). */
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

/* Transform a local FF8 bone vertex into world-space FF8 units (Y down, facing -Z, det = +1). */
static void ff8_vert_world(const Ff8Bone *bone, const int16_t lv[3], double out[3]) {
    if (bone->up) {
        /* Upward bone (chest/neck/head): X = -y, Y = +z, Z = -x  (det = +1) */
        out[0] = bone->pos[0] - (double)lv[1];
        out[1] = bone->pos[1] + (double)lv[2];
        out[2] = bone->pos[2] - (double)lv[0];
    } else {
        /* Downward bone (hips/legs/arms): X = -y, Y = -z, Z = +x (det = +1) */
        out[0] = bone->pos[0] - (double)lv[1];
        out[1] = bone->pos[1] - (double)lv[2];
        out[2] = bone->pos[2] + (double)lv[0];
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
    }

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
            if (b < (uint16_t)nbones) fb[b].nv += nv;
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

    /* Scale skeleton so standing joint height (foot_y - head_y) == FF8_TARGET_HEIGHT (~1900). */
    double ff8_joint_h = foot_y - (-chest_h);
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
                    double w[3];
                    ff8_vert_world(&fb[vbone[vi[s]]], vpos[vi[s]], w);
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
                f.page = 0x80;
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
    {PE_IMP_API_VERSION, sizeof(PeImpReader)}, "ff8", "ps1", "battle-char", 2, PE_IMP_MODEL,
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
    " \"player/d8c000\":  {\"id\": \"player/laguna_soldier\", \"name\": \"Laguna (Soldier)\"},"
    " \"player/d8c001\":  {\"id\": \"player/laguna\",         \"name\": \"Laguna\"},"
    " \"player/d9c000\":  {\"id\": \"player/kiros_soldier\",  \"name\": \"Kiros (Soldier)\"},"
    " \"player/d9c001\":  {\"id\": \"player/kiros\",          \"name\": \"Kiros\"},"
    " \"player/d10c000\": {\"id\": \"player/ward_soldier\",   \"name\": \"Ward (Soldier)\"},"
    " \"player/d10c001\": {\"id\": \"player/ward\",           \"name\": \"Ward\"}}";
