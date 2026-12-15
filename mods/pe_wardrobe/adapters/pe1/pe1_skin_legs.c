/* The costume's own proportions (pe1_skin_fit.h, PeSkinFitOptions.proportions): its limb lengths on
 * Aya's skeleton, and her animations' legs solved again for them. */
#include "pe1_skin_fit.h"

/* ---- legs of other lengths than Aya's ----
 * Her rows hold angles. On a thigh and shin of other lengths the same angles put the ankle elsewhere
 * as soon as the knee bends, so the feet leave her floor. Each frame's legs are solved again: the
 * hip stays, the ankle goes where her own leg puts it, the knee bends in the same plane, and the
 * foot keeps its world rotation. */

/* The angles nearest to `ang` (in units of `unit`) whose rotation is `want`. From the old angles by
 * damped least squares, not read off the matrix: a leg hangs near the quarter-turn pitch where y and
 * z turn about one axis, and reading them there would jump from frame to frame. */
static void angles_near(const PeM3 want, int unit, int ang[3]) {
    double a[3] = {ang[0], ang[1], ang[2]};
    const double step = 4.0;
    for (int it = 0; it < 12; it++) {
        double J[3][9], e[9], H[3][4];
        PeM3 R;
        int at[3];
        for (int k = 0; k < 3; k++) at[k] = (int)lround(a[k]);
        pe_imp_rot_yxz(at, R);
        double err = 0;
        for (int i = 0; i < 9; i++) e[i] = want[i / 3][i % 3] - R[i / 3][i % 3], err += e[i] * e[i];
        if (err < 1e-8) break;
        for (int k = 0; k < 3; k++) {
            int hi[3] = {at[0], at[1], at[2]}, lo[3] = {at[0], at[1], at[2]};
            PeM3 P, M;
            hi[k] += (int)step, lo[k] -= (int)step;
            pe_imp_rot_yxz(hi, P), pe_imp_rot_yxz(lo, M);
            for (int i = 0; i < 9; i++) J[k][i] = (P[i / 3][i % 3] - M[i / 3][i % 3]) / (2 * step);
        }
        for (int r = 0; r < 3; r++) {
            for (int c = 0; c < 3; c++) { H[r][c] = 0; for (int i = 0; i < 9; i++) H[r][c] += J[r][i] * J[c][i]; }
            H[r][r] += 1e-9;
            H[r][3] = 0;
            for (int i = 0; i < 9; i++) H[r][3] += J[r][i] * e[i];
        }
        for (int r = 0; r < 3; r++)                            /* positive definite: no pivoting needed */
            for (int q = 0; q < 3; q++) {
                if (q == r) continue;
                const double f = H[q][r] / H[r][r];
                for (int c = r; c < 4; c++) H[q][c] -= f * H[r][c];
            }
        for (int k = 0; k < 3; k++) a[k] += H[k][3] / H[k][k];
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

/* One frame's leg angles (ang, by Aya's parts) for md's thighs and shins, where `leg` (thigh, shin
 * per side) are the lengths the frame was made for. */
void pe1_fit_solve_legs(const PeImpMd *md, const double leg[2][2], const int tr[3], int unit, int (*ang)[3]) {
    PeM3 rot[MAXP];
    double pos[MAXP][3];
    uint8_t has[MAXP];
    int parent[MAXP];
    if (pe_imp_parents(md, parent)) return;
    pe_imp_pose_mats(md, tr, (const int (*)[3])ang, md->parts, rot, pos, has);
    for (int l = 0; l < 2; l++) {
        const int th = pe1_leg_bone(l, LEG_THIGH), sh = pe1_leg_bone(l, LEG_SHIN), ft = pe1_leg_bone(l, LEG_FOOT);
        const double l1 = fabs((double)md->ptab[sh].tz), l2 = fabs((double)md->ptab[ft].tz);
        const double s1 = md->ptab[sh].tz < 0 ? -1 : 1, s2 = md->ptab[ft].tz < 0 ? -1 : 1;
        if (!has[ft] || parent[th] < 0 || parent[sh] != th || parent[ft] != sh || l1 <= 0 || l2 <= 0) continue;
        if (fabs(l1 - leg[l][0]) < 1 && fabs(l2 - leg[l][1]) < 1) continue;
        V3 knee, ankle, to, u, side, dir, t;
        for (int c = 0; c < 3; c++) {                          /* from the hip */
            knee[c] = rot[th][c][2] * s1 * leg[l][0];
            ankle[c] = knee[c] + rot[sh][c][2] * s2 * leg[l][1];
        }
        memcpy(to, ankle, sizeof to);
        double d = vnorm(to);
        const double most = l1 + l2, least = fabs(l1 - l2);
        if (d <= 0) continue;
        vunit(to, u);
        d = d > most ? most : d < least ? least : d;
        const double x = (d * d + l1 * l1 - l2 * l2) / (2 * d), hh = l1 * l1 - x * x, h = hh > 0 ? sqrt(hh) : 0;
        vmul(u, vdot(knee, u), t), vsub(knee, t, side);
        vunit(side, side);                                     /* a straight leg: no side, and h is about 0 */
        vmul(u, x, dir), vmul(side, h, t), vadd(dir, t, dir);
        PeM3 foot, Pt, local;
        memcpy(foot, rot[ft], sizeof foot);
        aim_bone(rot[parent[th]], s1, dir, unit, ang[th], rot[th]);
        for (int c = 0; c < 3; c++) dir[c] = ankle[c] - rot[th][c][2] * s1 * l1;   /* from where the rounded thigh put the knee */
        aim_bone(rot[th], s2, dir, unit, ang[sh], rot[sh]);
        pe_imp_transpose(rot[sh], Pt);
        pe_imp_mm(Pt, foot, local);
        angles_near(local, unit, ang[ft]);
    }
}

/* One of her rows with its legs solved for md: every other channel is kept byte for byte, and the
 * legs' keep the row's format (whole halfwords, or bytes of 16 units). */
int pe1_fit_legs_row(const PeImpBuf *in, const PeImpMd *md, const double leg[2][2], PeImpBuf *out) {
    int bones[6];
    for (int q = 0; q < 6; q++) bones[q] = pe1_leg_bone(q / 3, q % 3);
    uint32_t len;
    if (in->n < 12 || pe_imp_row_length(in->b, in->n, 0, &len) || len > in->n) return -1;
    const int frames = in->b[2] > 1 ? in->b[2] : 1, parts = in->b[1] + 1, wide = (in->b[0] & 3) == 2;
    const size_t stride = (size_t)((in->b[2] >> 1) + 1) * 4, bstride = wide ? stride : (size_t)((in->b[2] >> 2) + 1) * 4;
    int (*a)[6][3] = malloc((size_t)frames * sizeof *a);
    out->b = malloc(len + 18 * bstride), out->n = 0;
    if (!a || !out->b) { free(a), pe_imp_buf_free(out); return -1; }
    for (int f = 0; f < frames; f++) {
        PeImpFrame fr;
        if (pe_imp_anim_frame(in, 0, f, &fr)) { free(a), pe_imp_buf_free(out); return -1; }
        pe1_fit_solve_legs(md, leg, fr.tr, wide ? 1 : 16, fr.ang);
        for (int k = 0; k < 6; k++) memcpy(a[f][k], fr.ang[bones[k]], sizeof a[f][k]);
    }
    size_t at = 12, n = 12;
    memcpy(out->b, in->b, 12);
    for (int ch = 0; ch < 3 + 3 * parts; ch++) {
        const int hw = ch < 3 || wide, fixed = hw ? (in->b[at] | in->b[at + 1]) != 0 : in->b[at] != 0;
        const size_t size = fixed ? 4 : hw ? stride : bstride;
        int k = -1;
        for (int q = 0; q < 6; q++) if (ch >= 3 && (ch - 3) / 3 == bones[q]) k = q;
        if (k < 0) memcpy(out->b + n, in->b + at, size), n += size;
        else {
            const int axis = (ch - 3) % 3;
            int same = 1;
            for (int f = 1; f < frames; f++) same &= a[f][k][axis] == a[0][k][axis];
            uint8_t *o = out->b + n;
            const size_t made = same ? 4 : bstride;
            memset(o, 0, made);
            o[0] = (uint8_t)same;
            for (int f = 0; f < (same ? 1 : frames); f++) {
                const int v = a[f][k][axis];
                if (wide) o[2 + 2 * f] = (uint8_t)v, o[3 + 2 * f] = (uint8_t)(v >> 8);
                else o[1 + f] = (uint8_t)(v >> 4);
            }
            n += made;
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
 * leg's two shares scaled back so thigh and shin together are her leg: her hips stay where they
 * are, and her rows are solved onto the new legs (pe1_fit_solve_legs), so her feet stay on the floor her
 * animations expect. */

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
    for (int leg = 0; leg < 2; leg++) {                              /* thigh (tz of the shin bone) + shin (of the foot) */
        const int th = pe1_leg_bone(leg, LEG_SHIN), sh = pe1_leg_bone(leg, LEG_FOOT);
        const double at = fabs((double)a->md.ptab[th].tz), as = fabs((double)a->md.ptab[sh].tz);
        const double k = (at + as) / (share[th] * at + share[sh] * as);
        share[th] *= k, share[sh] *= k;
    }
    for (int leg = 0; leg < 2; leg++)
        for (int k = 0; k < 2; k++) {
            const int b = pe1_leg_bone(leg, k ? LEG_FOOT : LEG_SHIN);
            a->leg[leg][k] = fabs((double)a->md.ptab[b].tz);
            if (lround((double)a->md.ptab[b].tz * share[b]) != a->md.ptab[b].tz) a->own_legs = 1;
        }
    size_t used = strlen(log);
    for (int b = 0; b < a->md.parts; b++) {
        if (share[b] == 1.0 || !a->md.ptab[b].tz) continue;
        const int32_t tz = a->md.ptab[b].tz;
        a->md.ptab[b].tz = (int32_t)lround((double)tz * share[b]);
        if (b <= other_side(b) && used < logn)                        /* one side of each pair in the log */
            used += (size_t)snprintf(log + used, logn - used, "%sbone %d %.2f", used ? ", " : "lengths: ", b, share[b]);
    }
    if (a->own_legs) pe1_fit_solve_legs(&a->md, a->leg, a->idle.tr, 16, a->idle.ang);
    pe1_fit_pose_aya(a);
}
