/* Skeleton recognition: see pe_imp_recognise.h.
 *
 * The method, in order:
 *   upright  the mesh is taller than the bones spread across (across, the bones, since a prop's
 *            mesh may reach far out), and the feet are well below the hips (a T pose is as wide
 *            as it is tall: only the legs tell standing from lying);
 *   hips     the lowest bone, and the lowest on another branch well to its side: two feet. The
 *            hips are where their branches meet;
 *   chest    the two bones farthest out to either side, off the legs: two hands. The chest is where
 *            their branches meet, not below the hips (Parasite Eve's both sit on the root);
 *   limbs    each limb's end is where its branch stops splitting toward its mesh (a hand above its
 *            fingers, a foot); the middle joint is the one that makes the two segments most nearly
 *            equal (an upper arm about as long as the forearm, a thigh as the shin), its start as
 *            limb_scores says, and both arms (both legs) take it at the same place when their
 *            chains match;
 *   head     the bone with the highest mesh off the arms and legs (a bone with fewer corners than a
 *            face carries a marker, not mesh, and is never a limb's end or the head); the neck is the first bone on
 *            the way to it from the chest (the head itself when there is none). */
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "pe_imp_recognise.h"

#define SAME_PLACE 0.01      /* the chest may sit this share of the height below the hips */
#define FEET_APART 0.04      /* two feet at least this far apart across */
#define FEET_LOW 0.25        /* the second foot within this share of the height of the lowest */
#define HANDS_OUT 0.045      /* a hand or arm at least this far out from the middle */
#define FEET_BELOW 0.2       /* both feet at least this far below the hips (standing) */
#define MESH_MIN 3           /* corners a bone needs to count as carrying mesh (one face); fewer are markers */
#define UPPER_MIN 0.5        /* an upper arm (thigh) at least this share of the forearm (shin)... */
#define UPPER_MAX 2.0        /* ...and at most this */
#define UPPER_MESH 0.2       /* and carrying at least this share of the forearm's (shin's) mesh */

static int mesh(const PeImpBody *b, int i) { return b->verts[i] >= MESH_MIN; }

static int is_anc(const PeImpBody *b, int a, int x) {
    for (int g = 0; x >= 0 && g <= b->bones; g++, x = b->parent[x])
        if (x == a) return 1;
    return 0;
}

static int lca(const PeImpBody *b, int x, int y) {
    for (int g = 0; x >= 0 && g <= b->bones; g++, x = b->parent[x])
        if (is_anc(b, x, y)) return x;
    return -1;
}

/* The child of `top` on the way down to `x` (x a proper descendant), or -1. */
static int child_toward(const PeImpBody *b, int top, int x) {
    for (int g = 0; x >= 0 && g <= b->bones; g++, x = b->parent[x])
        if (b->parent[x] == top) return x;
    return -1;
}

static double dist(const double *a, const double *c) {
    const double x = a[0] - c[0], y = a[1] - c[1], z = a[2] - c[2];
    return sqrt(x * x + y * y + z * z);
}

static int has_mesh_below(const PeImpBody *b, int r) {
    for (int i = 0; i < b->bones; i++)
        if (mesh(b, i) && is_anc(b, r, i)) return 1;
    return 0;
}

/* Down from r while exactly one child leads to mesh and r is not itself the last with mesh. */
static int limb_end(const PeImpBody *b, int r) {
    for (int g = 0; g <= b->bones; g++) {
        int only = -1, count = 0;
        for (int c = 0; c < b->bones; c++)
            if (b->parent[c] == r && has_mesh_below(b, c)) only = c, count++;
        if (count != 1) return r;
        r = only;
    }
    return r;
}

/* Whether bones without mesh go on below r (a limb whose mesh stops early). */
static int bare_below(const PeImpBody *b, int r) {
    for (int c = 0; c < b->bones; c++)
        if (b->parent[c] == r) return 1;
    return 0;
}

/* The bones from the child of `top` down to `end`, top first. */
static int path(const PeImpBody *b, int top, int end, int *out) {
    int rev[PE_IMP_BODY_BONES], k = 0;
    for (int x = end; x >= 0 && x != top && k < PE_IMP_BODY_BONES; x = b->parent[x]) rev[k++] = x;
    for (int i = 0; i < k; i++) out[i] = rev[k - 1 - i];
    return k;
}

/* A start s and middle joint e on a limb's path (p[k-1] its end): the first segment long enough
 * (a collar or hip bone before it is skipped) and the start carrying a fair share of mesh (length
 * alone cannot tell: Parasite Eve's collar chains are as long as a forearm). Returns how far the
 * two segments are from equal, or -1 if the pair cannot be. */
static double limb_score(const PeImpBody *b, const int *p, int k, int s, int e) {
    const double lower = dist(b->pos[p[e]], b->pos[p[k - 1]]);
    if (s < 0 || s >= e || e >= k - 1 || lower <= 0 || !mesh(b, p[e]) || !mesh(b, p[s]) || b->verts[p[s]] < UPPER_MESH * b->verts[p[e]])
        return -1;
    const double ratio = dist(b->pos[p[s]], b->pos[p[e]]) / lower;
    return ratio < UPPER_MIN || ratio > UPPER_MAX ? -1 : fabs(log(ratio));
}

/* A pair of limbs from `top` (both arms, or both legs): each one's start joint, middle joint and
 * end. For each middle joint the start is the deepest that can be; the middle joint the one whose
 * segments are nearest equal. When the two paths are as long as each other they are one shape
 * mirrored, and both take their joints at the same places (a bent arm, aiming, is decided with the
 * other). 0, or the 1-based side that has no middle joint. */
static int limb_pair(const PeImpBody *b, int top, const int end[2], int out[2][3]) {
    int p[2][PE_IMP_BODY_BONES], k[2];
    for (int s = 0; s < 2; s++) k[s] = path(b, top, end[s], p[s]), out[s][0] = out[s][1] = -1, out[s][2] = end[s];
    if (k[0] == k[1]) {
        double best = 1e30;
        for (int e = 1; e < k[0] - 1; e++)
            for (int s = e - 1; s >= 0; s--) {
                const double a = limb_score(b, p[0], k[0], s, e), c = limb_score(b, p[1], k[1], s, e);
                if (a < 0 || c < 0) continue;
                if (a + c < best) {
                    best = a + c;
                    for (int t = 0; t < 2; t++) out[t][0] = p[t][s], out[t][1] = p[t][e];
                }
                break;
            }
        if (out[0][0] >= 0) return 0;
    }
    for (int t = 0; t < 2; t++) {
        double best = 1e30;
        for (int e = 1; e < k[t] - 1; e++)
            for (int s = e - 1; s >= 0; s--) {
                const double a = limb_score(b, p[t], k[t], s, e);
                if (a < 0) continue;
                if (a < best) best = a, out[t][0] = p[t][s], out[t][1] = p[t][e];
                break;
            }
        if (out[t][0] < 0) return t + 1;
    }
    return 0;
}

static int in_limbs(const PeImpBody *b, const int *roots, int nroots, int x) {
    for (int i = 0; i < nroots; i++)
        if (roots[i] >= 0 && is_anc(b, roots[i], x)) return 1;
    return 0;
}

int pe_imp_recognise(const PeImpBody *b, PeImpJoints *out, char *why, size_t n) {
    memset(out, 0, sizeof *out);
    for (int j = 0; j < PE_JOINTS; j++) out->bone[j] = -1;
    if (b->bones < 11 || b->bones > PE_IMP_BODY_BONES) { snprintf(why, n, "%d bones: too few for a person", b->bones); return 0; }
    /* upright: the mesh taller than the bones spread across (a prop's mesh may reach out further) */
    const double h = b->hi[1] - b->lo[1];
    double bl[3], bh[3];
    for (int c = 0; c < 3; c++) bl[c] = bh[c] = b->pos[0][c];
    for (int i = 1; i < b->bones; i++)
        for (int c = 0; c < 3; c++) {
            if (b->pos[i][c] < bl[c]) bl[c] = b->pos[i][c];
            if (b->pos[i][c] > bh[c]) bh[c] = b->pos[i][c];
        }
    if (h <= 0 || bh[0] - bl[0] > h || bh[2] - bl[2] > h) { snprintf(why, n, "not upright: the model is not tallest along y"); return 0; }

    /* two feet (separated horizontally in xz: models may face x or z) */
    int f1 = -1, f2 = -1;
    for (int i = 0; i < b->bones; i++)
        if (f1 < 0 || b->pos[i][1] > b->pos[f1][1]) f1 = i;
    for (int i = 0; i < b->bones; i++) {
        const int a = lca(b, i, f1);
        const double sep = hypot(b->pos[i][0] - b->pos[f1][0], b->pos[i][2] - b->pos[f1][2]);
        if (a < 0 || a == i || a == f1 || sep < FEET_APART * h) continue;
        if (b->pos[f1][1] - b->pos[i][1] > FEET_LOW * h) continue;
        if (f2 < 0 || b->pos[i][1] > b->pos[f2][1]) f2 = i;
    }
    if (f2 < 0) { snprintf(why, n, "no legs to stand on: nothing low beside the lowest bone (lying down, or not a person)"); return 0; }
    const int hips = lca(b, f1, f2);
    if (b->pos[f2][1] - b->pos[hips][1] < FEET_BELOW * h) { snprintf(why, n, "not upright: the legs do not reach down from the hips"); return 0; }
    int legs[2] = {child_toward(b, hips, f1), child_toward(b, hips, f2)};
    if (legs[0] > legs[1]) { const int t = legs[0]; legs[0] = legs[1], legs[1] = t; }   /* _L: the lower-numbered */

    /* lateral (left-right) horizontal unit axis from the two legs */
    double lx = b->pos[legs[0]][0] - b->pos[legs[1]][0], lz = b->pos[legs[0]][2] - b->pos[legs[1]][2];
    double ll = hypot(lx, lz);
    if (ll < 1e-6) {
        lx = b->pos[f1][0] - b->pos[f2][0], lz = b->pos[f1][2] - b->pos[f2][2];
        ll = hypot(lx, lz);
    }
    lx /= ll, lz /= ll;

    /* two hands, off the legs, measured along the lateral axis */
    const double cx = b->pos[hips][0], cz = b->pos[hips][2];
    int h1 = -1, h2 = -1;
    double l1 = 0, l2 = 0;
    for (int i = 0; i < b->bones; i++) {
        if (in_limbs(b, legs, 2, i)) continue;
        const double lat = (b->pos[i][0] - cx) * lx + (b->pos[i][2] - cz) * lz;
        if (h1 < 0 || fabs(lat) > fabs(l1)) h1 = i, l1 = lat;
    }
    for (int i = 0; h1 >= 0 && i < b->bones; i++) {
        if (in_limbs(b, legs, 2, i)) continue;
        const double lat = (b->pos[i][0] - cx) * lx + (b->pos[i][2] - cz) * lz;
        if (lat * l1 >= 0) continue;
        if (h2 < 0 || fabs(lat) > fabs(l2)) h2 = i, l2 = lat;
    }
    if (h1 < 0 || h2 < 0 || fabs(l1) < HANDS_OUT * h || fabs(l2) < HANDS_OUT * h) {
        snprintf(why, n, "no two arms: nothing reaches out on both sides");
        return 0;
    }
    const int chest = lca(b, h1, h2);
    if (chest < 0 || in_limbs(b, legs, 2, chest) || b->pos[chest][1] > b->pos[hips][1] + SAME_PLACE * h) {
        snprintf(why, n, "the arms do not meet above the hips");
        return 0;
    }
    int arms[2] = {child_toward(b, chest, h1), child_toward(b, chest, h2)};
    if (arms[0] < 0 || arms[1] < 0 || arms[0] == arms[1]) { snprintf(why, n, "the arms share a branch"); return 0; }

    /* the limbs */
    int leg[2][3], arm[2][3];
    const int leg_end[2] = {limb_end(b, legs[0]), limb_end(b, legs[1])}, arm_end[2] = {limb_end(b, arms[0]), limb_end(b, arms[1])};
    const int bad_leg = limb_pair(b, hips, leg_end, leg);
    if (bad_leg) {
        snprintf(why, n, "%s", bare_below(b, leg_end[bad_leg - 1]) ? "a leg ends in bones without mesh (a long skirt?): no foot to stand on"
                                                                   : "a leg has no knee");
        return 0;
    }
    if (limb_pair(b, chest, arm_end, arm)) { snprintf(why, n, "an arm has no elbow (its two segments are too unequal)"); return 0; }
    /* the _L arm on the _L leg's side: compare relative shoulder-to-shoulder against thigh-to-thigh
     * along the lateral axis (immune to shifted stances and crossed hands) */
    const double leg_side = (b->pos[leg[0][0]][0] - b->pos[leg[1][0]][0]) * lx +
                            (b->pos[leg[0][0]][2] - b->pos[leg[1][0]][2]) * lz;
    const double arm_side = (b->pos[arm[0][0]][0] - b->pos[arm[1][0]][0]) * lx +
                            (b->pos[arm[0][0]][2] - b->pos[arm[1][0]][2]) * lz;
    if (arm_side * leg_side < 0) {
        int t[3];
        memcpy(t, arm[0], sizeof t), memcpy(arm[0], arm[1], sizeof t), memcpy(arm[1], t, sizeof t);
    }

    /* the head: the highest mesh off the limbs, its branch from the chest */
    const int limbs[4] = {legs[0], legs[1], child_toward(b, chest, arm[0][2]), child_toward(b, chest, arm[1][2])};
    int top = -1;
    for (int i = 0; i < b->bones; i++)
        if (mesh(b, i) && !in_limbs(b, limbs, 4, i) && is_anc(b, chest, i) && i != chest && (top < 0 || b->top[i] < b->top[top])) top = i;
    if (top < 0) { snprintf(why, n, "no head above the chest"); return 0; }
    int hp[PE_IMP_BODY_BONES], k = path(b, chest, top, hp), head = hp[0];
    for (int i = 0; i < k; i++)
        if (b->verts[hp[i]] >= b->verts[head]) head = hp[i];

    out->bone[PE_JOINT_CHEST] = chest, out->bone[PE_JOINT_HIPS] = hips;
    out->bone[PE_JOINT_NECK] = hp[0], out->bone[PE_JOINT_HEAD] = head;
    out->bone[PE_JOINT_THIGH_L] = leg[0][0], out->bone[PE_JOINT_SHIN_L] = leg[0][1], out->bone[PE_JOINT_FOOT_L] = leg[0][2];
    out->bone[PE_JOINT_THIGH_R] = leg[1][0], out->bone[PE_JOINT_SHIN_R] = leg[1][1], out->bone[PE_JOINT_FOOT_R] = leg[1][2];
    out->bone[PE_JOINT_UPPER_ARM_L] = arm[0][0], out->bone[PE_JOINT_FOREARM_L] = arm[0][1], out->bone[PE_JOINT_HAND_L] = arm[0][2];
    out->bone[PE_JOINT_UPPER_ARM_R] = arm[1][0], out->bone[PE_JOINT_FOREARM_R] = arm[1][1], out->bone[PE_JOINT_HAND_R] = arm[1][2];
    out->side = (b->pos[leg[0][0]][0] - b->pos[leg[1][0]][0]) >= 0 ? 1 : -1;
    why[0] = 0;
    return 1;
}

int pe_imp_body_of_model(const PeImpModel *m, PeImpBody *out, char *why, size_t n) {
    memset(out, 0, sizeof *out);
    if (m->bones > PE_IMP_BODY_BONES) { snprintf(why, n, "%u bones: more than %d", m->bones, PE_IMP_BODY_BONES); return -1; }
    if (m->parts < m->bones) { snprintf(why, n, "%u parts for %u bones: fewer parts than bones", m->parts, m->bones); return -1; }
    out->bones = (int)m->bones;
    int any = 0;
    for (uint32_t i = 0; i < m->bones; i++) {
        const PeImpPart *pt = &m->part[i];
        if (pt->tri_skin || pt->quad_skin) { snprintf(why, n, "skinned parts are not recognised yet"); return -1; }
        out->parent[i] = m->parent[i];
        for (int c = 0; c < 3; c++) out->pos[i][c] = m->pos[i][c];
        for (int pass = 0; pass < 2; pass++) {
            const PeImpFace *f = pass ? pt->quad : pt->tri;
            const uint32_t nf = pass ? pt->quads : pt->tris, corners = pass ? 4 : 3;
            for (uint32_t k = 0; k < nf; k++)
                for (uint32_t v = 0; v < corners; v++) {
                    double w[3];
                    for (int c = 0; c < 3; c++) w[c] = m->pos[i][c] + f[k].v[v][c];
                    if (!out->verts[i] || w[1] < out->top[i]) out->top[i] = w[1];
                    out->verts[i]++;
                    for (int c = 0; c < 3; c++) {
                        if (!any || w[c] < out->lo[c]) out->lo[c] = w[c];
                        if (!any || w[c] > out->hi[c]) out->hi[c] = w[c];
                    }
                    any = 1;
                }
        }
    }
    if (!any) { snprintf(why, n, "the model has no mesh"); return -1; }
    return 0;
}

/* ---- the rig ---- */
static const int k_mirror[PE_JOINTS] = {
    -1, -1, -1, -1,
    PE_JOINT_UPPER_ARM_R, PE_JOINT_FOREARM_R, PE_JOINT_HAND_R, PE_JOINT_UPPER_ARM_L, PE_JOINT_FOREARM_L, PE_JOINT_HAND_L,
    PE_JOINT_THIGH_R, PE_JOINT_SHIN_R, PE_JOINT_FOOT_R, PE_JOINT_THIGH_L, PE_JOINT_SHIN_L, PE_JOINT_FOOT_L,
};

static PeImpSeg seg(int kind, int a, int c) { PeImpSeg s = {kind, a, c}; return s; }

int pe_imp_rig_from_joints(const PeImpBody *b, const PeImpJoints *j, const char *name, PeImpRig *out,
                           char *why, size_t n) {
    const int *J = j->bone;
    int joint_of[PE_IMP_BODY_BONES];
    memset(out, 0, sizeof *out);
    if (b->bones > PE_RIG_PARTS) { snprintf(why, n, "%d bones: a rig holds %d", b->bones, PE_RIG_PARTS); return -1; }
    for (int i = 0; i < PE_JOINTS; i++)
        if (J[i] < 0 || J[i] >= b->bones) { snprintf(why, n, "joint %d has no bone", i); return -1; }
    out->name = name, out->parts = b->bones;
    for (int i = 0; i < b->bones; i++) joint_of[i] = -1;
    for (int i = PE_JOINTS - 1; i >= 0; i--) joint_of[J[i]] = i;         /* a shared bone (neck = head): the first */
    if (J[PE_JOINT_NECK] == J[PE_JOINT_HEAD]) joint_of[J[PE_JOINT_HEAD]] = PE_JOINT_HEAD;

    /* each joint's part: the bone it moves with and its segment in the model and on the person */
    for (int i = 0; i < b->bones; i++) out->swap[i] = -1, out->end_piece[i] = -2;
    for (int jt = 0; jt < PE_JOINTS; jt++) {
        const int p = J[jt];
        if (joint_of[p] != jt) continue;
        out->part[p].bone = jt;
        PeImpSeg *s = out->part[p].src, *d = out->part[p].dst;
        switch (jt) {
        case PE_JOINT_CHEST:
            s[0] = seg(PE_SEG_BONE, p, 0), s[1] = seg(PE_SEG_BONE, J[PE_JOINT_NECK], 0);
            d[0] = seg(PE_SEG_BONE, PE_JOINT_CHEST, 0), d[1] = seg(PE_SEG_BONE, PE_JOINT_NECK, 0);
            break;
        case PE_JOINT_HIPS:
            s[0] = seg(PE_SEG_BONE, p, 0), s[1] = seg(PE_SEG_MID, J[PE_JOINT_THIGH_L], J[PE_JOINT_THIGH_R]);
            d[0] = seg(PE_SEG_BONE, PE_JOINT_HIPS, 0), d[1] = seg(PE_SEG_MID, PE_JOINT_THIGH_L, PE_JOINT_THIGH_R);
            break;
        case PE_JOINT_NECK:                                                 /* a neck of its own */
            s[0] = seg(PE_SEG_BONE, p, 0), s[1] = seg(PE_SEG_BONE, J[PE_JOINT_HEAD], 0);
            d[0] = seg(PE_SEG_BONE, PE_JOINT_NECK, 0), d[1] = seg(PE_SEG_BONE, PE_JOINT_HEAD, 0);
            break;
        case PE_JOINT_HEAD: {
            const int with_neck = J[PE_JOINT_NECK] == p;                    /* the head carries the neck */
            s[0] = seg(PE_SEG_BONE, p, 0), s[1] = seg(PE_SEG_MESH, p, 0);
            d[0] = seg(PE_SEG_BONE, with_neck ? PE_JOINT_NECK : PE_JOINT_HEAD, 0), d[1] = seg(PE_SEG_MESH, PE_JOINT_HEAD, 0);
            out->end_piece[p] = -1;                                         /* stays upright */
            break;
        }
        case PE_JOINT_HAND_L: case PE_JOINT_HAND_R: case PE_JOINT_FOOT_L: case PE_JOINT_FOOT_R:
            s[0] = seg(PE_SEG_BONE, p, 0), s[1] = seg(PE_SEG_MESH, p, 0);
            d[0] = seg(PE_SEG_BONE, jt, 0), d[1] = seg(PE_SEG_MESH, jt, 0);
            out->end_piece[p] = J[jt - 1];                                  /* turns with the forearm or shin */
            out->foot[p] = jt == PE_JOINT_FOOT_L || jt == PE_JOINT_FOOT_R;
            break;
        default:                                                            /* upper arm, forearm, thigh, shin */
            s[0] = seg(PE_SEG_BONE, p, 0), s[1] = seg(PE_SEG_BONE, J[jt + 1], 0);
            d[0] = seg(PE_SEG_BONE, jt, 0), d[1] = seg(PE_SEG_BONE, jt + 1, 0);
        }
        if (k_mirror[jt] >= 0) out->swap[p] = J[k_mirror[jt]];
    }
    /* the rest move with their nearest recognised ancestor; a bone above them all, with the hips */
    for (int i = 0; i < b->bones; i++) {
        if (joint_of[i] >= 0) continue;
        int a = b->parent[i];
        for (int g = 0; a >= 0 && joint_of[a] < 0 && g <= b->bones; g++) a = b->parent[a];
        if (a < 0) a = J[PE_JOINT_HIPS];
        out->part[i] = out->part[a];
        out->swap[i] = out->swap[a];
    }
    out->torso[0] = J[PE_JOINT_CHEST], out->torso[1] = J[PE_JOINT_HIPS];
    out->torso_src[0] = seg(PE_SEG_BONE, J[PE_JOINT_NECK], 0);
    out->torso_src[1] = seg(PE_SEG_MID, J[PE_JOINT_THIGH_L], J[PE_JOINT_THIGH_R]);
    out->torso_dst[0] = seg(PE_SEG_BONE, PE_JOINT_NECK, 0);
    out->torso_dst[1] = seg(PE_SEG_MID, PE_JOINT_THIGH_L, PE_JOINT_THIGH_R);
    out->hips_part = J[PE_JOINT_HIPS], out->hip_ring = -32768, out->hip_lift = 0;
    out->slim_min = 0.7;
    out->ref_foot = J[PE_JOINT_FOOT_L], out->ref_thigh_l = J[PE_JOINT_THIGH_L], out->ref_thigh_r = J[PE_JOINT_THIGH_R];
    out->chest_part = J[PE_JOINT_CHEST], out->bury_lids = 0;
    return 0;
}
