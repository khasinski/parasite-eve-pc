/* The rigid fit (pe1_skin_fit.h): the source model turned and scaled onto Aya, and each of its parts
 * placed over the bone it matches, as tools/re2-skin/build_re2_skin.py does: its evaluation order
 * and rounding are kept, so that fit's files stay byte for byte the same. */
#include "pe1_skin_fit.h"

/* Aya in her idle pose, on her skeleton as it stands (its lengths may be the costume's) */
void pe1_fit_pose_aya(Aya *a) {
    pe_imp_pose_mats(&a->md, a->idle.tr, a->idle.ang, a->idle.n, a->rot, a->pos, a->has);
    pe_imp_pose(&a->md, a->idle.tr, a->idle.ang, a->idle.n, a->world, a->wvalid);
}

static void mesh_centre(const Aya *a, int part, double *o) {
    int vs = a->md.ptab[part].vs, vc = a->md.ptab[part].vc;
    V3 s = {0, 0, 0};
    for (int k = 0; k < 3; k++) {
        double t = 0;
        for (int i = vs; i < vs + vc; i++) t = t + a->world[i][k];
        s[k] = t / vc;
    }
    memcpy(o, s, sizeof s);
}

static void aya_point(const Aya *a, const PeImpSeg *p, double *o) {
    if (p->kind == PE_SEG_BONE) memcpy(o, a->pos[p->a], sizeof(V3));
    else if (p->kind == PE_SEG_MID) { V3 t; vadd(a->pos[p->a], a->pos[p->b], t); vmul(t, 0.5, o); }
    else mesh_centre(a, p->a, o);
}

void pe1_fit_source_point(const PeImpModel *m, const PeImpSeg *p, double *o) {
    if (p->kind == PE_SEG_BONE) { o[0] = m->pos[p->a][0], o[1] = m->pos[p->a][1], o[2] = m->pos[p->a][2]; return; }
    if (p->kind == PE_SEG_MID) {
        for (int c = 0; c < 3; c++) o[c] = (double)(m->pos[p->a][c] + m->pos[p->b][c]) * 0.5;
        return;
    }
    long long s[3] = {0, 0, 0}, n = 0;
    FOR_CORNERS(m, p->a, f, k, { for (int c = 0; c < 3; c++) s[c] += m->pos[p->a][c] + f->v[k][c]; n++; })
    for (int c = 0; c < 3; c++) o[c] = n ? (double)s[c] / (double)n : 0;
}

static void aya_toe(const Aya *a, int foot, double *o) {
    int vs = a->md.ptab[foot].vs, vc = a->md.ptab[foot].vc;
    V3 best = {0, 0, 0}, f;
    double bn = -1;
    for (int i = vs; i < vs + vc; i++) {
        V3 d;
        vsub(a->world[i], a->pos[foot], d);
        vflat(d, f);
        double n = vnorm(f);
        if (n > bn) bn = n, memcpy(best, d, sizeof d);
    }
    vflat(best, f);
    vunit(f, o);
}

static int knee_forward(const Aya *a, int thigh, int shin, double *o) {
    const int foot = thigh == pe1_leg_bone(0, LEG_THIGH) ? pe1_leg_bone(0, LEG_FOOT) : pe1_leg_bone(1, LEG_FOOT);
    PeM3 rest, t;
    pe_imp_transpose(a->rot[thigh], t);
    pe_imp_mm(t, a->rot[shin], rest);
    V3 acc = {0, 0, 0};
    int off = a->row_of[WALK_ROW];
    if (off < 0) return -1;
    int frames = a->blob.b[off + 2];
    for (int fr = 0; fr < frames; fr++) {
        PeImpFrame f;
        PeM3 rot[MAXP], d, d2, rt;
        double pos[MAXP][3];
        uint8_t has[MAXP];
        if (pe_imp_anim_frame(&a->blob, (uint32_t)off, fr, &f)) return -1;
        pe_imp_pose_mats(&a->md, f.tr, f.ang, f.n, rot, pos, has);
        pe_imp_transpose(rot[thigh], t);
        pe_imp_mm(t, rot[shin], d);
        pe_imp_transpose(rest, rt);
        pe_imp_mm(d, rt, d2);
        V3 ax = {d2[2][1] - d2[1][2], d2[0][2] - d2[2][0], d2[1][0] - d2[0][1]}, w;
        pe_imp_mv(a->rot[thigh], ax, w);
        V3 s;
        vmul(w, vdot(w, acc) >= 0 ? 1 : -1, s);
        vadd(acc, s, acc);
    }
    V3 up = {0, 1, 0}, c, f, toe;
    vcross(acc, up, c);
    vunit(c, f);
    aya_toe(a, foot, toe);
    if (vdot(f, toe) > 0) memcpy(o, f, sizeof f);
    else vmul(f, -1, o);
    return 0;
}

static int knee_of(int bone, int *thigh, int *shin) {
    for (int side = 0; side < 2; side++) {
        *thigh = pe1_leg_bone(side, LEG_THIGH), *shin = pe1_leg_bone(side, LEG_SHIN);
        if (bone == *thigh || bone == *shin) return 1;
    }
    return 0;
}

int pe1_fit_frames(const PeImpModel *m, const Aya *a, const PeImpRig *rig, Fit *fit) {
    const int foot = pe1_leg_bone(0, LEG_FOOT), thigh_l = pe1_leg_bone(0, LEG_THIGH), thigh_r = pe1_leg_bone(1, LEG_THIGH);
    PeImpSeg am = {PE_SEG_MESH, foot, 0}, rm = {PE_SEG_MESH, rig->ref_foot, 0};
    V3 fa, fr, down = {0, 1, 0}, t, ca, cr, rp;
    aya_point(a, &am, t);
    vsub(t, a->pos[foot], fa);
    fa[1] = 0;
    vunit(fa, fa);
    pe1_fit_source_point(m, &rm, t);
    for (int c = 0; c < 3; c++) rp[c] = m->pos[rig->ref_foot][c];
    vsub(t, rp, fr);
    fr[1] = 0;
    if (vnorm(fr) == 0) for (int c = 0; c < 3; c += 2) fr[c] = rig->faces[c];      /* no direction in its foot */
    if (vnorm(fr) == 0) return -1;                                              /* G would flatten the model */
    vunit(fr, fr);
    PeM3 A, B, Bt;
    vcross(fa, down, ca);
    vcross(fr, down, cr);
    cols3(fa, down, ca, A);
    cols3(fr, down, cr, B);
    pe_imp_transpose(B, Bt);
    pe_imp_mm(A, Bt, fit->G);
    double ground_a = 0;
    int first = 1;
    for (int i = 0; i < a->md.verts; i++)
        if (a->wvalid[i] && (first || a->world[i][1] > ground_a)) ground_a = a->world[i][1], first = 0;
    long long ground_r = 0;
    first = 1;
    FOR_CORNERS(m, rig->ref_foot, f, k, {
        long long y = (long long)m->pos[rig->ref_foot][1] + f->v[k][1];
        if (first || y > ground_r) ground_r = y, first = 0;
    })
    double hip_a = ground_a - a->pos[thigh_l][1];
    long long hip_r = ground_r - m->pos[rig->ref_thigh_l][1];
    fit->scale = hip_a / (double)hip_r;
    V3 side, gp, p2 = {m->pos[rig->ref_thigh_l][0], m->pos[rig->ref_thigh_l][1], m->pos[rig->ref_thigh_l][2]};
    vcross(fa, down, side);
    pe_imp_mv(fit->G, p2, gp);
    fit->swap = (vdot(gp, side) > 0) != (vdot(a->pos[thigh_l], side) > 0);
    V3 d, hr, ha;
    for (int c = 0; c < 3; c++) d[c] = (double)(m->pos[rig->ref_thigh_r][c] - m->pos[rig->ref_thigh_l][c]);
    pe_imp_mv(fit->G, d, hr);
    vsub(a->pos[thigh_r], a->pos[thigh_l], ha);
    if (fit->swap) vmul(hr, -1, hr);
    PeM3 Y;
    yaw(heading(ha) - heading(hr), Y);
    pe_imp_mm(Y, fit->G, fit->G);
    return 0;
}

static double span_of(const double (*pts)[3], int n, const double *d) {
    double mx = 0, mn = 0;
    for (int i = 0; i < n; i++) {
        double x = vdot(pts[i], d);
        if (!i || x > mx) mx = x;
        if (!i || x < mn) mn = x;
    }
    return mx - mn;
}

/* Aya's upper arms, forearms, thighs and shins: the segments a costume's proportions change. */
int pe1_fit_limb_segment(int bone) {
    static const int joints[] = {PE_JOINT_UPPER_ARM_L, PE_JOINT_FOREARM_L, PE_JOINT_UPPER_ARM_R, PE_JOINT_FOREARM_R,
                                 PE_JOINT_THIGH_L, PE_JOINT_SHIN_L, PE_JOINT_THIGH_R, PE_JOINT_SHIN_R};
    for (size_t i = 0; i < sizeof joints / sizeof joints[0]; i++)
        if (pe1_bone(joints[i]) == bone) return 1;
    return 0;
}

int pe1_fit_place(const PeImpModel *m, const Aya *a, const PeImpRig *rig, Fit *fit, char *log, size_t logn) {
    static const PeM3 UPRIGHT = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
    PeM3 turns[PE_RIG_PARTS];
    uint8_t turned[PE_RIG_PARTS] = {0};
    V3 toe_l, toe_r, fwd, up = {0, 1, 0}, tmp;
    aya_toe(a, pe1_leg_bone(0, LEG_FOOT), toe_l), aya_toe(a, pe1_leg_bone(1, LEG_FOOT), toe_r);
    vadd(toe_l, toe_r, tmp);
    vunit(tmp, fwd);
    vcross(fwd, up, tmp);
    vunit(tmp, fit->side);
    fit->rig = rig;
    int order[PE_RIG_PARTS], no = 0;
    for (int p = 0; p < rig->parts; p++) if (rig->end_piece[p] == -2) order[no++] = p;
    for (int p = 0; p < rig->parts; p++) if (rig->end_piece[p] != -2) order[no++] = p;
    size_t used = 0;
    if (logn) log[0] = 0;
    for (int oi = 0; oi < no; oi++) {
        int part = order[oi];
        int src = fit->swap && rig->swap[part] >= 0 ? rig->swap[part] : part;
        Placed *pl = &fit->part[part];
        int is_torso = part == rig->torso[0] || part == rig->torso[1];
        pl->bone = rig->part[src].bone;
        const PeImpSeg *rs = is_torso ? rig->torso_src : rig->part[part].src;
        const PeImpSeg *as = is_torso ? rig->torso_dst : rig->part[src].dst;
        V3 c1, a1, dcr, dc, da;
        pe1_fit_source_point(m, &rs[0], pl->c0), pe1_fit_source_point(m, &rs[1], c1);
        aya_point(a, &as[0], pl->a0), aya_point(a, &as[1], a1);
        vsub(c1, pl->c0, dcr);
        pe_imp_mv(fit->G, dcr, dc);
        vsub(a1, pl->a0, da);
        vunit(dc, pl->u);
        pl->feet = rig->foot[part], pl->hips = part == rig->hips_part;
        if (pl->feet) {
            int cap = (int)(m->part[part].tris * 3 + m->part[part].quads * 4), np = 0;
            double (*pts)[3] = malloc((size_t)(cap ? cap : 1) * sizeof *pts);
            if (!pts) return -1;
            FOR_CORNERS(m, part, f, k, {
                V3 p, q;
                for (int c = 0; c < 3; c++) p[c] = (double)(m->pos[part][c] + f->v[k][c]);
                vsub(p, pl->c0, q);
                pe_imp_mv(fit->G, q, pts[np]);
                np++;
            })
            int best = 0;
            double bn = -1;
            for (int i = 0; i < np; i++) { V3 f; vflat(pts[i], f); double nn = vnorm(f); if (nn > bn) bn = nn, best = i; }
            V3 toe;
            aya_toe(a, pl->bone, toe);
            yaw(heading(toe) - heading(pts[best]), pl->Q);
            int vs = a->md.ptab[pl->bone].vs, vc = a->md.ptab[pl->bone].vc;
            double fl = 0, dmax = 0;
            for (int i = vs; i < vs + vc; i++) if (i == vs || a->world[i][1] > fl) fl = a->world[i][1];
            fl -= pl->a0[1];
            for (int i = 0; i < np; i++) if (!i || pts[i][1] > dmax) dmax = pts[i][1];
            pl->u[0] = 0, pl->u[1] = 1, pl->u[2] = 0;
            pl->k = fl / (fit->scale * dmax);
            free(pts);
        } else if (rig->end_piece[part] != -2) {
            int par = rig->end_piece[part];
            memcpy(pl->Q, par >= 0 && turned[par] ? (const double (*)[3])turns[par] : UPRIGHT, sizeof pl->Q);
            pl->k = 1.0;
        } else {
            rot_between(dc, da, pl->Q);
            int th, sh;
            if (knee_of(pl->bone, &th, &sh)) {
                V3 want, have, ff, ud, p0, p1, cr, t1;
                if (knee_forward(a, th, sh, want)) return -1;
                vflat(fwd, ff);
                pe_imp_mv(pl->Q, ff, have);
                vunit(da, ud);
                vmul(ud, vdot(have, ud), t1), vsub(have, t1, p0);
                vunit(da, ud);
                vmul(ud, vdot(want, ud), t1), vsub(want, t1, p1);
                vcross(p0, p1, cr);
                vunit(da, ud);
                PeM3 Ab;
                about(da, atan2(vdot(cr, ud), vdot(p0, p1)), Ab);
                pe_imp_mm(Ab, pl->Q, pl->Q);
            }
            double den = fit->scale * vnorm(dc);
            if (den == 0) den = 1;
            double r = vnorm(da) / den;
            r = r < 1.6 ? r : 1.6;
            pl->k = r > 0.6 ? r : 0.6;
            if (rs[0].kind == PE_SEG_BONE && rs[0].a == part && pe1_fit_limb_segment(pl->bone)) {   /* a limb's own part, not one riding on it */
                const double sk = fabs(log1p(pl->k - 1));
                if (sk > fit->stretch) fit->stretch = sk;
            }
        }
        memcpy(turns[part], pl->Q, sizeof pl->Q), turned[part] = 1;
        for (int c = 0; c < 3; c++) pl->base[c] = m->pos[part][c];
        pl->w = 1.0;
        int th, sh;
        if (knee_of(pl->bone, &th, &sh)) {
            int cap = (int)(m->part[part].tris * 3 + m->part[part].quads * 4), np = 0;
            int vs = a->md.ptab[pl->bone].vs, vc = a->md.ptab[pl->bone].vc;
            double (*pts)[3] = malloc((size_t)(cap ? cap : 1) * sizeof *pts);
            if (!pts) return -1;
            FOR_CORNERS(m, part, f, k, {
                V3 p;
                for (int c = 0; c < 3; c++) p[c] = (double)(m->pos[part][c] + f->v[k][c]);
                pe_imp_mv(fit->G, p, pts[np]);
                np++;
            })
            double have = span_of((const double (*)[3])pts, np, fit->side) * fit->scale;
            double r = span_of((const double (*)[3])(a->world + vs), vc, fit->side) / have;
            r = r < 1.0 ? r : 1.0;
            pl->w = r > rig->slim_min ? r : rig->slim_min;
            free(pts);
        }
        if (pl->w < 1 && used < logn)
            used += (size_t)snprintf(log + used, logn - used, "%s%d %.2f", used ? ", " : "", part, pl->w);
    }
    return 0;
}

/* f(v): a source vertex (in its bone's frame) to Aya's world, before width sizing. */
void pe1_fit_vertex_raw(const Fit *fit, const Placed *pl, const int16_t *vv, double *o) {
    double v[3] = {vv[0], vv[1], vv[2]};
    if (pl->hips && vv[1] < fit->rig->hip_ring) v[1] = vv[1] - fit->rig->hip_lift;
    V3 bv, x, t;
    for (int c = 0; c < 3; c++) bv[c] = (double)((long long)pl->base[c] + (long long)v[c]);
    vsub(bv, pl->c0, t);
    pe_imp_mv(fit->G, t, x);
    double along = vdot(x, pl->u);
    if (pl->feet) along = along > 0 ? along : 0;
    vmul(fit->side, vdot(x, fit->side) * (pl->w - 1), t);
    vadd(x, t, x);
    V3 xs, us;
    vmul(x, fit->scale, xs);
    vmul(pl->u, along * fit->scale * (pl->k - 1), us);
    vadd(xs, us, x);
    pe_imp_mv(pl->Q, x, t);
    vadd(pl->a0, t, o);
}

/* f(v) with stage 6 width sizing applied. */
void pe1_fit_vertex(const Fit *fit, const Placed *pl, const int16_t *vv, double *o) {
    pe1_fit_vertex_raw(fit, pl, vv, o);
    if (fit->width && fit->wf[pl->bone][0] > 0 && !pe1_fit_is_worn(fit, (int)(pl - fit->part), vv)) {          /* across the bone, in its own frame */
        PeM3 Rt;
        V3 l, d;
        pe_imp_transpose(fit->wR[pl->bone], Rt);
        vsub(o, fit->wP[pl->bone], d);
        pe_imp_mv(Rt, d, l);
        for (int k = 0; k < 2; k++) l[k] = fit->wc[pl->bone][k] + (l[k] - fit->wc[pl->bone][k]) * fit->wf[pl->bone][k];
        pe_imp_mv(fit->wR[pl->bone], l, d);
        vadd(fit->wP[pl->bone], d, o);
    }
}

void pe1_fit_normal(const Fit *fit, const Placed *pl, const int16_t *nn, double *o) {
    double n[3] = {nn[0], nn[1], nn[2]};
    V3 t;
    pe_imp_mv(fit->G, n, t);
    pe_imp_mv(pl->Q, t, o);
}
