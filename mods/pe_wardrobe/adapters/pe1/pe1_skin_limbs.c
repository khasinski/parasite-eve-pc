/* The costume's own proportions (pe1_skin_fit.h, PeSkinFitOptions.proportions): its limb lengths on
 * Aya's skeleton, and her animations' arms and legs solved again for them. */
#include "pe1_skin_fit.h"

/* ---- limbs of other lengths than Aya's ----
 * Her rows hold angles. On a thigh and shin of other lengths the same angles put the ankle elsewhere
 * as soon as the knee bends, so the feet leave her floor; on other arms her hands miss each other,
 * the door's handle and the telephone. Each frame's limbs are solved again: the hip or shoulder stays,
 * the ankle or wrist goes where her own limb puts it, the knee or elbow bends in the same plane, and
 * the foot or hand (with the gun in it) keeps its world rotation. */

static double angles_off(const PeM3 want, const double a[3], PeM3 R) {
    const int at[3] = {(int)lround(a[0]), (int)lround(a[1]), (int)lround(a[2])};
    double err = 0;
    pe_imp_rot_yxz(at, R);
    for (int i = 0; i < 9; i++) { const double e = want[i / 3][i % 3] - R[i / 3][i % 3]; err += e * e; }
    return err;
}

/* The angles nearest to `ang` (in units of `unit`) whose rotation is `want`. From the old angles by
 * damped least squares, not read off the matrix: a leg hangs near the quarter-turn pitch where y and
 * z turn about one axis, and reading them there would jump from frame to frame. A step that brings
 * them no closer is taken again shorter; should that stall, they are read off the matrix after all. */
static void angles_near(const PeM3 want, int unit, int ang[3]) {
    double a[3] = {ang[0], ang[1], ang[2]}, damp = 1e-9;
    const double step = 4.0, settled = 1e-5;                   /* settled: about a tenth of a degree */
    PeM3 R;
    double err = angles_off(want, a, R);
    for (int it = 0; it < 40 && err >= 1e-8 && damp < 1; it++) {
        double J[3][9], H[3][4], to[3];
        PeM3 Rt;
        for (int k = 0; k < 3; k++) {
            int hi[3] = {(int)lround(a[0]), (int)lround(a[1]), (int)lround(a[2])}, lo[3] = {hi[0], hi[1], hi[2]};
            PeM3 P, M;
            hi[k] += (int)step, lo[k] -= (int)step;
            pe_imp_rot_yxz(hi, P), pe_imp_rot_yxz(lo, M);
            for (int i = 0; i < 9; i++) J[k][i] = (P[i / 3][i % 3] - M[i / 3][i % 3]) / (2 * step);
        }
        for (int r = 0; r < 3; r++) {
            for (int c = 0; c < 3; c++) { H[r][c] = 0; for (int i = 0; i < 9; i++) H[r][c] += J[r][i] * J[c][i]; }
            H[r][r] += damp;
            H[r][3] = 0;
            for (int i = 0; i < 9; i++) H[r][3] += J[r][i] * (want[i / 3][i % 3] - R[i / 3][i % 3]);
        }
        for (int r = 0; r < 3; r++)                            /* positive definite: no pivoting needed */
            for (int q = 0; q < 3; q++) {
                if (q == r) continue;
                const double f = H[q][r] / H[r][r];
                for (int c = r; c < 4; c++) H[q][c] -= f * H[r][c];
            }
        for (int k = 0; k < 3; k++) to[k] = a[k] + H[k][3] / H[k][k];
        const double now = angles_off(want, to, Rt);
        if (now < err) memcpy(a, to, sizeof a), memcpy(R, Rt, sizeof R), err = now, damp = damp > 1e-9 ? damp / 4 : damp;
        else if (err < settled) break;
        else damp *= 8;
    }
    if (err >= settled) {
        int read[3];
        pe_imp_to_yxz(want, read);
        for (int k = 0; k < 3; k++) a[k] = read[k];
    }
    /* onto the row's units: the best of the neighbours */
    int base[3], best[3] = {0, 0, 0};
    double least = -1;
    for (int k = 0; k < 3; k++) base[k] = (int)floor(a[k] / unit) * unit;
    for (int q = 0; q < 8; q++) {
        const int t[3] = {base[0] + (q & 1 ? unit : 0), base[1] + (q & 2 ? unit : 0), base[2] + (q & 4 ? unit : 0)};
        PeM3 R;
        double err = 0;
        pe_imp_rot_yxz(t, R);
        for (int i = 0; i < 9; i++) { const double d = want[i / 3][i % 3] - R[i / 3][i % 3]; err += d * d; }
        if (least < 0 || err < least) least = err, memcpy(best, t, sizeof best);
    }
    for (int k = 0; k < 3; k++) ang[k] = best[k] & 4095;
}

/* `bone`, turned in the world so its length (its own z) points along `dir`; its new world rotation in rot. */
static void aim_bone(const PeM3 parent, double sign, const double *dir, int unit, int ang[3], PeM3 rot) {
    const V3 along = {sign * rot[0][2], sign * rot[1][2], sign * rot[2][2]};
    PeM3 T, W, Pt, local;
    rot_between(along, dir, T);
    pe_imp_mm(T, rot, W);
    pe_imp_transpose(parent, Pt);
    pe_imp_mm(Pt, W, local);
    angles_near(local, unit, ang);
    pe_imp_rot_yxz(ang, local);
    pe_imp_mm(parent, local, rot);
}

void pe1_fit_solve_limb(const PeImpMd *md, int limb, const double made[2], const int tr[3], int unit, int (*ang)[3],
                        const double *at, const double (*turn)[3]) {
    const int up = pe1_limb_bone(limb, LIMB_UPPER), lo = pe1_limb_bone(limb, LIMB_LOWER), end = pe1_limb_bone(limb, LIMB_END);
    const double l1 = fabs((double)md->ptab[lo].tz), l2 = fabs((double)md->ptab[end].tz);
    const double s1 = md->ptab[lo].tz < 0 ? -1 : 1, s2 = md->ptab[end].tz < 0 ? -1 : 1;
    PeM3 rot[MAXP], keep, Pt, local;
    double pos[MAXP][3];
    uint8_t has[MAXP];
    int parent[MAXP];
    V3 mid, to, u, side, dir, t;
    if (l1 <= 0 || l2 <= 0 || (!at && fabs(l1 - made[0]) < 1 && fabs(l2 - made[1]) < 1) || pe_imp_parents(md, parent)) return;
    pe_imp_pose_mats(md, tr, (const int (*)[3])ang, md->parts, rot, pos, has);
    if (!has[end] || parent[up] < 0 || parent[lo] != up || parent[end] != lo) return;
    for (int c = 0; c < 3; c++) {                              /* from the hip or shoulder */
        mid[c] = rot[up][c][2] * s1 * made[0];
        to[c] = at ? at[c] - pos[up][c] : mid[c] + rot[lo][c][2] * s2 * made[1];
    }
    double d = vnorm(to);
    const double most = l1 + l2, least = fabs(l1 - l2);
    if (d <= 0) return;
    vunit(to, u);
    d = d > most ? most : d < least ? least : d;
    const double x = (d * d + l1 * l1 - l2 * l2) / (2 * d), hh = l1 * l1 - x * x, h = hh > 0 ? sqrt(hh) : 0;
    vmul(u, vdot(mid, u), t), vsub(mid, t, side);
    vunit(side, side);                                         /* a straight limb: no side, and h is about 0 */
    vmul(u, x, dir), vmul(side, h, t), vadd(dir, t, dir);
    memcpy(keep, turn ? turn : (const double (*)[3])rot[end], sizeof keep);
    aim_bone(rot[parent[up]], s1, dir, unit, ang[up], rot[up]);
    for (int c = 0; c < 3; c++) dir[c] = to[c] - rot[up][c][2] * s1 * l1;   /* from where the rounded upper bone put the middle */
    aim_bone(rot[up], s2, dir, unit, ang[lo], rot[lo]);
    pe_imp_transpose(rot[lo], Pt);
    pe_imp_mm(Pt, keep, local);
    angles_near(local, unit, ang[end]);
}

void pe1_fit_solve_limbs(const PeImpMd *md, const double made[LIMBS][2], const int tr[3], int unit, int (*ang)[3]) {
    for (int l = 0; l < LIMBS; l++) pe1_fit_solve_limb(md, l, made[l], tr, unit, ang, NULL, NULL);
}

/* One of her rows with its limbs solved for md: every other channel is kept byte for byte, and the
 * limbs' keep the row's format (whole halfwords, or bytes of 16 units). */
int pe1_fit_limbs_row(const PeImpBuf *in, const PeImpMd *md, const double made[LIMBS][2], PeImpBuf *out) {
    enum { BONES = 3 * LIMBS };
    int bones[BONES];
    for (int q = 0; q < BONES; q++) bones[q] = pe1_limb_bone(q / 3, q % 3);
    uint32_t len;
    if (in->n < 12 || pe_imp_row_length(in->b, in->n, 0, &len) || len > in->n) return -1;
    const int frames = in->b[2] > 1 ? in->b[2] : 1, parts = in->b[1] + 1, wide = (in->b[0] & 3) == 2;
    const size_t stride = (size_t)((in->b[2] >> 1) + 1) * 4, bstride = wide ? stride : (size_t)((in->b[2] >> 2) + 1) * 4;
    int (*a)[BONES][3] = malloc((size_t)frames * sizeof *a);
    out->b = malloc(len + 3 * BONES * bstride), out->n = 0;
    if (!a || !out->b) { free(a), pe_imp_buf_free(out); return -1; }
    for (int f = 0; f < frames; f++) {
        PeImpFrame fr;
        if (pe_imp_anim_frame(in, 0, f, &fr)) { free(a), pe_imp_buf_free(out); return -1; }
        pe1_fit_solve_limbs(md, made, fr.tr, wide ? 1 : 16, fr.ang);
        for (int k = 0; k < BONES; k++) memcpy(a[f][k], fr.ang[bones[k]], sizeof a[f][k]);
    }
    size_t at = 12, n = 12;
    memcpy(out->b, in->b, 12);
    for (int ch = 0; ch < 3 + 3 * parts; ch++) {
        const int hw = ch < 3 || wide, fixed = hw ? (in->b[at] | in->b[at + 1]) != 0 : in->b[at] != 0;
        const size_t size = fixed ? 4 : hw ? stride : bstride;
        int k = -1;
        for (int q = 0; q < BONES; q++) if (ch >= 3 && (ch - 3) / 3 == bones[q]) k = q;
        if (k < 0) memcpy(out->b + n, in->b + at, size), n += size;
        else {
            const int axis = (ch - 3) % 3;
            int same = 1;
            for (int f = 1; f < frames; f++) same &= a[f][k][axis] == a[0][k][axis];
            uint8_t *o = out->b + n;
            const size_t wrote = same ? 4 : bstride;
            memset(o, 0, wrote);
            o[0] = (uint8_t)same;
            for (int f = 0; f < (same ? 1 : frames); f++) {
                const int v = a[f][k][axis];
                if (wide) o[2 + 2 * f] = (uint8_t)v, o[3 + 2 * f] = (uint8_t)(v >> 8);
                else o[1 + f] = (uint8_t)(v >> 4);
            }
            n += wrote;
        }
        at += size;
    }
    out->n = (uint32_t)n;
    free(a);
    return 0;
}

/* ---- proportions: the costume's own bone lengths on Aya's skeleton ----
 * A bone's length is the tz of the bone at its far end (its offset along its parent's z). For each
 * fitted part whose segment runs from one Aya bone to its child, the model's segment at the fit's
 * scale over Aya's: a share, kept within the limits, the two sides averaged (one body), and each
 * limb's two shares scaled back so together they are her leg's or arm's length: the knees and elbows
 * are the costume's, the reach is hers. Her rows are solved onto the new limbs (pe1_fit_solve_limb),
 * so her feet stay on her floor and her hands on what they hold. An arm longer than hers would meet
 * the same hand only by standing with bent elbows. */

/* The bones whose length is a limb segment's, in left and right pairs: forearm and hand (the upper
 * arm's and forearm's lengths), shin and foot (the thigh's and shin's). Not the chest's to the neck:
 * the arms hang from the shoulders, not the neck, so a longer chest would raise the torso's
 * shoulders off the arms. The bone on the other side, or -1 for any other bone. */
static int other_side(int b) {
    static const int pair[4][2] = {{PE_JOINT_FOREARM_L, PE_JOINT_FOREARM_R}, {PE_JOINT_HAND_L, PE_JOINT_HAND_R},
                                   {PE_JOINT_SHIN_L, PE_JOINT_SHIN_R}, {PE_JOINT_FOOT_L, PE_JOINT_FOOT_R}};
    for (int i = 0; i < 4; i++)
        for (int s = 0; s < 2; s++) if (pe1_bone(pair[i][s]) == b) return pe1_bone(pair[i][!s]);
    return -1;
}

void pe1_fit_own_lengths(const PeImpModel *m, Aya *a, const PeImpRig *rig, const Fit *fit, const PeSkinFitOptions *o,
                        char *log, size_t logn) {
    int parent[MAXP];
    double share[MAXP], got[MAXP] = {0};
    int count[MAXP] = {0};
    const double lo = o->min > 0 ? o->min : 0.7, hi = o->max > 0 ? o->max : 1.4;
    if (pe_imp_parents(&a->md, parent)) return;
    for (int p = 0; p < rig->parts; p++) {
        const PeImpSeg *s = rig->part[p].src, *d = rig->part[p].dst;
        if (s[0].kind != PE_SEG_BONE || s[1].kind != PE_SEG_BONE || d[0].kind != PE_SEG_BONE || d[1].kind != PE_SEG_BONE) continue;
        /* a placeholder stub (e.g. RE2 Ada's 1-quad upper arms/thighs, whose real mesh rides on the
         * chest) must not stretch its bone and pull the child limb away from that mesh */
        if ((uint32_t)p < m->parts && m->part[p].tris + m->part[p].quads < 3) continue;
        const int b = d[1].a;
        if (b < 0 || b >= a->md.parts || parent[b] != d[0].a || !a->md.ptab[b].tz || other_side(b) < 0) continue;
        V3 x, y, t;
        pe1_fit_source_point(m, &s[0], x), pe1_fit_source_point(m, &s[1], y);
        vsub(y, x, t);
        const double r = vnorm(t) * fit->scale / fabs((double)a->md.ptab[b].tz);
        got[b] += r < lo ? lo : r > hi ? hi : r, count[b]++;
    }
    for (int b = 0; b < a->md.parts; b++) {
        const int other = other_side(b), c = other < 0 ? 0 : count[b] + count[other];
        share[b] = c ? (got[b] + got[other]) / c : 1.0;
    }
    for (int l = 0; l < LIMBS; l++) {                                 /* upper (tz of the lower bone) + lower (of the end) */
        const int th = pe1_limb_bone(l, LIMB_LOWER), sh = pe1_limb_bone(l, LIMB_END);
        const double at = fabs((double)a->md.ptab[th].tz), as = fabs((double)a->md.ptab[sh].tz);
        const double k = (at + as) / (share[th] * at + share[sh] * as);
        share[th] *= k, share[sh] *= k;
    }
    for (int l = 0; l < LIMBS; l++)
        for (int k = 0; k < 2; k++) {
            const int b = pe1_limb_bone(l, k ? LIMB_END : LIMB_LOWER);
            a->limb[l][k] = fabs((double)a->md.ptab[b].tz);
            if (lround((double)a->md.ptab[b].tz * share[b]) != a->md.ptab[b].tz) a->own_limbs = 1;
        }
    size_t used = strlen(log);
    for (int b = 0; b < a->md.parts; b++) {
        if (share[b] == 1.0 || !a->md.ptab[b].tz) continue;
        const int32_t tz = a->md.ptab[b].tz;
        a->md.ptab[b].tz = (int32_t)lround((double)tz * share[b]);
        if (b <= other_side(b) && used < logn)                        /* one side of each pair in the log */
            used += (size_t)snprintf(log + used, logn - used, "%sbone %d %.2f", used ? ", " : "lengths: ", b, share[b]);
    }
    if (a->own_limbs) pe1_fit_solve_limbs(&a->md, a->limb, a->idle.tr, 16, a->idle.ang);
    pe1_fit_pose_aya(a);
}
