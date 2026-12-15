/* The skins builder target (see pe_skin_build.h). A port of tools/re2-skin/build_re2_skin.py:
 * the same steps in the same order, Python's evaluation order and rounding kept, so the files are
 * byte for byte the same (texture.bin aside: our colour reduction replaces Pillow's).
 *
 *   1. Aya from the PE disc: her jacket bundle (image 20), idle pose (row 0x15), world matrices.
 *   2. The fit: each source part placed over the Aya bone it matches (rig profile), in that bone's frame.
 *      With PeSkinFitOptions.proportions, first the costume's own bone lengths (own_lengths) on her
 *      skeleton, and the parts placed on that; not in build_re2_skin.py.
 *      With PeSkinFitOptions.width, body and limb parts narrowed to Aya's across (fit_width); with
 *      PeSkinFitOptions.bind, each vertex past a joint goes to the bone beyond it (bind_joints,
 *      corner_bone); neither is in build_re2_skin.py.
 *   3. Faces hidden inside the body left out; texture groups packed into Aya's 4-bit page.
 *   4. model.bin (Aya's bundle with the new mesh), day1-8.bin, texture.bin, meta.bin.
 *   5. rooms.bin: the rows rooms install for Aya's 31- and 23-part skeletons, retarget to 29. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../../pe_skin_build.h"
#include "../../pe_skin_quant.h"
#include "pe1_wardrobe_adapter.h"

#define AYA_ENTRY 20
#define AYA_TEX 15
#define IDLE_ROW 0x15
#define WALK_ROW 0x16
#define AYA_FOOT 24
#define AYA_THIGH_L 22
#define AYA_THIGH_R 26
#define FP_BYTES 372
#define MAXP PE_IMP_PARTS_MAX

typedef double V3[3];

/* ---- vector helpers, as build_re2_skin.py ---- */
static void vadd(const double *a, const double *b, double *o) { V3 r = {a[0] + b[0], a[1] + b[1], a[2] + b[2]}; memcpy(o, r, sizeof r); }
static void vsub(const double *a, const double *b, double *o) { V3 r = {a[0] - b[0], a[1] - b[1], a[2] - b[2]}; memcpy(o, r, sizeof r); }
static void vmul(const double *a, double k, double *o) { V3 r = {a[0] * k, a[1] * k, a[2] * k}; memcpy(o, r, sizeof r); }
static double vdot(const double *a, const double *b) { return ((0.0 + a[0] * b[0]) + a[1] * b[1]) + a[2] * b[2]; }
static void vcross(const double *a, const double *b, double *o) {
    V3 r = {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
    memcpy(o, r, sizeof r);
}
static double vnorm(const double *a) { return sqrt(vdot(a, a)); }
static void vunit(const double *a, double *o) { double n = vnorm(a); if (n == 0) n = 1.0; V3 r = {a[0] / n, a[1] / n, a[2] / n}; memcpy(o, r, sizeof r); }
static void vflat(const double *a, double *o) { V3 r = {a[0], 0, a[2]}; memcpy(o, r, sizeof r); }
static double heading(const double *v) { return atan2(v[2], v[0]); }
static void yaw(double a, PeM3 o) { double c = cos(a), s = sin(a); PeM3 r = {{c, 0, -s}, {0, 1, 0}, {s, 0, c}}; memcpy(o, r, sizeof r); }
static void cols3(const double *a, const double *b, const double *c, PeM3 o) {
    for (int i = 0; i < 3; i++) o[i][0] = a[i], o[i][1] = b[i], o[i][2] = c[i];
}
static void about(const double *axis, double a, PeM3 o) {
    V3 u;
    vunit(axis, u);
    double x = u[0], y = u[1], z = u[2], c = cos(a), s = sin(a), t = 1 - cos(a);
    PeM3 r = {{t * x * x + c, t * x * y - s * z, t * x * z + s * y},
              {t * x * y + s * z, t * y * y + c, t * y * z - s * x},
              {t * x * z - s * y, t * y * z + s * x, t * z * z + c}};
    memcpy(o, r, sizeof r);
}
static void rot_between(const double *a0, const double *b0, PeM3 o) {
    V3 a, b, v, p;
    vunit(a0, a), vunit(b0, b);
    vcross(a, b, v);
    double c = vdot(a, b);
    if (c < -0.999999) {
        V3 t, x = {1, 0, 0}, y = {0, 1, 0};
        vcross(a, fabs(a[0]) < 0.9 ? x : y, t);
        vunit(t, p);
        for (int i = 0; i < 3; i++) for (int j = 0; j < 3; j++) o[i][j] = 2 * p[i] * p[j] - (i == j ? 1 : 0);
        return;
    }
    double k = 1 / (1 + c);
    PeM3 vx = {{0, -v[2], v[1]}, {v[2], 0, -v[0]}, {-v[1], v[0], 0}}, vx2;
    pe_imp_mm(vx, vx, vx2);
    for (int i = 0; i < 3; i++) for (int j = 0; j < 3; j++) o[i][j] = ((i == j ? 1 : 0) + vx[i][j]) + vx2[i][j] * k;
}

/* ---- Aya ---- */
typedef struct {
    PeImpBuf blob;
    uint32_t off, trailing;
    PeImpMd md;
    int row_of[256];
    PeImpFrame idle;
    PeM3 rot[MAXP];
    double pos[MAXP][3];
    uint8_t has[MAXP];
    double (*world)[3];
    uint8_t *wvalid;
    PeImpBuf raw;
} Aya;

static void aya_free(Aya *a) {
    pe_imp_buf_free(&a->blob), pe_imp_md_free(&a->md), free(a->world), free(a->wvalid), pe_imp_buf_free(&a->raw);
}

static int rows_of(const PeImpBuf *blob, int row_of[256]) {
    PeImpRec *r;
    int n = pe_imp_records(blob, 0x10, &r);
    for (int i = 0; i < 256; i++) row_of[i] = -1;
    if (n < 0) return -1;
    for (int i = 0; i < n; i++) row_of[r[i].slot] = (int)r[i].off;      /* a dict: the last wins */
    free(r);
    return 0;
}

static int first_model(const PeImpBuf *blob, uint32_t *off, uint32_t *trailing) {
    PeImpRec *r;
    int n = pe_imp_records(blob, 0x0C, &r);
    if (n < 1) { free(r); return -1; }
    *off = r[0].off, *trailing = r[0].group;
    free(r);
    return 0;
}

/* Aya in her idle pose, on her skeleton as it stands (its lengths may be the costume's) */
static void aya_pose(Aya *a) {
    pe_imp_pose_mats(&a->md, a->idle.tr, a->idle.ang, a->idle.n, a->rot, a->pos, a->has);
    pe_imp_pose(&a->md, a->idle.tr, a->idle.ang, a->idle.n, a->world, a->wvalid);
}

static int load_aya(PeImpPe *pe, Aya *a) {
    memset(a, 0, sizeof *a);
    uint32_t end, uv;
    if (pe_imp_pe_image(pe, AYA_ENTRY, &a->blob) || first_model(&a->blob, &a->off, &a->trailing) ||
        pe_imp_md_decode(&a->blob, a->off, &a->md) || rows_of(&a->blob, a->row_of) || a->row_of[IDLE_ROW] < 0 ||
        pe_imp_anim_frame(&a->blob, (uint32_t)a->row_of[IDLE_ROW], 0, &a->idle) ||
        pe_imp_md_extent(&a->blob, a->off, &end, &uv) || (uint64_t)a->off + end > a->blob.n)
        return -1;
    a->world = calloc((size_t)a->md.verts + 1, sizeof *a->world);
    a->wvalid = calloc((size_t)a->md.verts + 1, 1);
    a->raw.b = malloc(end ? end : 1), a->raw.n = end;
    if (!a->world || !a->wvalid || !a->raw.b) return -1;
    aya_pose(a);
    memcpy(a->raw.b, a->blob.b + a->off, end);
    return 0;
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

/* ---- the source model ---- */
/* every corner of a part's faces, triangles first then quads (as the Python's ('tris', 'quads')) */
#define FOR_CORNERS(m, P, F, k, ...)                                                       \
    for (int kind_ = 0; kind_ < 2; kind_++) {                                              \
        const PeImpPart *pt_ = &(m)->part[P];                                              \
        int nf_ = kind_ ? (int)pt_->quads : (int)pt_->tris, nc_ = kind_ ? 4 : 3;           \
        for (int fi_ = 0; fi_ < nf_; fi_++) {                                              \
            const PeImpFace *F = kind_ ? &pt_->quad[fi_] : &pt_->tri[fi_];                 \
            for (int k = 0; k < nc_; k++) __VA_ARGS__                                      \
        }                                                                                  \
    }

static void src_point(const PeImpModel *m, const PeImpSeg *p, double *o) {
    if (p->kind == PE_SEG_BONE) { o[0] = m->pos[p->a][0], o[1] = m->pos[p->a][1], o[2] = m->pos[p->a][2]; return; }
    if (p->kind == PE_SEG_MID) {
        for (int c = 0; c < 3; c++) o[c] = (double)(m->pos[p->a][c] + m->pos[p->b][c]) * 0.5;
        return;
    }
    long long s[3] = {0, 0, 0}, n = 0;
    FOR_CORNERS(m, p->a, f, k, { for (int c = 0; c < 3; c++) s[c] += m->pos[p->a][c] + f->v[k][c]; n++; })
    for (int c = 0; c < 3; c++) o[c] = n ? (double)s[c] / (double)n : 0;
}

/* ---- the fit (frames, place) ---- */
typedef struct {
    int bone, feet, hips;
    V3 c0, a0, u, base;
    double k, w;
    PeM3 Q;
} Placed;

/* A joint vertices are bound across (stage 5): parent bone a, child bone c, at j, its plane's
 * normal n pointing into c. to_c: a's vertices past (s > -band) go to c; to_a: c's vertices behind
 * (s < back) go to a. */
typedef struct {
    int a, c, to_c, to_a;
    V3 j, n;
    double band, back;
} BindJoint;

typedef struct {
    PeM3 G;
    double scale, stretch;
    V3 side;
    int swap;
    Placed part[PE_RIG_PARTS];
    const PeImpRig *rig;
    int bind, njoints;
    BindJoint joint[12];
    int width;                          /* stage 6: per Aya bone, its x and y scaled about wc (wf 0: not) */
    double wf[MAXP][2], wc[MAXP][2];
    PeM3 wR[MAXP];
    V3 wP[MAXP];
} Fit;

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
    aya_toe(a, shin + 1, toe);
    if (vdot(f, toe) > 0) memcpy(o, f, sizeof f);
    else vmul(f, -1, o);
    return 0;
}

static int knee_of(int bone, int *thigh, int *shin) {
    if (bone == 22 || bone == 23) { *thigh = 22, *shin = 23; return 1; }
    if (bone == 26 || bone == 27) { *thigh = 26, *shin = 27; return 1; }
    return 0;
}

static void frames_fit(const PeImpModel *m, const Aya *a, const PeImpRig *rig, Fit *fit) {
    PeImpSeg am = {PE_SEG_MESH, AYA_FOOT, 0}, rm = {PE_SEG_MESH, rig->ref_foot, 0};
    V3 fa, fr, down = {0, 1, 0}, t, ca, cr, rp;
    aya_point(a, &am, t);
    vsub(t, a->pos[AYA_FOOT], fa);
    fa[1] = 0;
    vunit(fa, fa);
    src_point(m, &rm, t);
    for (int c = 0; c < 3; c++) rp[c] = m->pos[rig->ref_foot][c];
    vsub(t, rp, fr);
    fr[1] = 0;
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
    double hip_a = ground_a - a->pos[AYA_THIGH_L][1];
    long long hip_r = ground_r - m->pos[rig->ref_thigh_l][1];
    fit->scale = hip_a / (double)hip_r;
    V3 side, gp, p2 = {m->pos[rig->ref_thigh_l][0], m->pos[rig->ref_thigh_l][1], m->pos[rig->ref_thigh_l][2]};
    vcross(fa, down, side);
    pe_imp_mv(fit->G, p2, gp);
    fit->swap = (vdot(gp, side) > 0) != (vdot(a->pos[AYA_THIGH_L], side) > 0);
    V3 d, hr, ha;
    for (int c = 0; c < 3; c++) d[c] = (double)(m->pos[rig->ref_thigh_r][c] - m->pos[rig->ref_thigh_l][c]);
    pe_imp_mv(fit->G, d, hr);
    vsub(a->pos[AYA_THIGH_R], a->pos[AYA_THIGH_L], ha);
    if (fit->swap) vmul(hr, -1, hr);
    PeM3 Y;
    yaw(heading(ha) - heading(hr), Y);
    pe_imp_mm(Y, fit->G, fit->G);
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
static int limb_segment(int bone) {
    static const int joints[] = {PE_JOINT_UPPER_ARM_L, PE_JOINT_FOREARM_L, PE_JOINT_UPPER_ARM_R, PE_JOINT_FOREARM_R,
                                 PE_JOINT_THIGH_L, PE_JOINT_SHIN_L, PE_JOINT_THIGH_R, PE_JOINT_SHIN_R};
    for (size_t i = 0; i < sizeof joints / sizeof joints[0]; i++)
        if (g_pe1_skeleton.bone[joints[i]] == bone) return 1;
    return 0;
}

static int place(const PeImpModel *m, const Aya *a, const PeImpRig *rig, Fit *fit, char *log, size_t logn) {
    static const PeM3 UPRIGHT = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
    PeM3 turns[PE_RIG_PARTS];
    uint8_t turned[PE_RIG_PARTS] = {0};
    V3 t24, t28, fwd, up = {0, 1, 0}, tmp;
    aya_toe(a, 24, t24), aya_toe(a, 28, t28);
    vadd(t24, t28, tmp);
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
        src_point(m, &rs[0], pl->c0), src_point(m, &rs[1], c1);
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
            if (rs[0].kind == PE_SEG_BONE && rs[0].a == part && limb_segment(pl->bone)) {   /* a limb's own part, not one riding on it */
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
static void place_v_raw(const Fit *fit, const Placed *pl, const int16_t *vv, double *o) {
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
static void place_v(const Fit *fit, const Placed *pl, const int16_t *vv, double *o) {
    place_v_raw(fit, pl, vv, o);
    if (fit->width && fit->wf[pl->bone][0] > 0) {          /* across the bone, in its own frame */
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

static void place_n(const Fit *fit, const Placed *pl, const int16_t *nn, double *o) {
    double n[3] = {nn[0], nn[1], nn[2]};
    V3 t;
    pe_imp_mv(fit->G, n, t);
    pe_imp_mv(pl->Q, t, o);
}

/* ---- faces: what's buried inside the body is left out ---- */
typedef PeSkinFace Face;

static int collect_faces(const PeImpModel *m, const Fit *fit, Face **out, int *count) {
    const PeImpRig *rig = fit->rig;
    int cap = 0, n = 0;
    for (int p = 0; p < rig->parts; p++) cap += (int)(m->part[p].tris + m->part[p].quads);
    Face *fs = malloc((size_t)(cap ? cap : 1) * sizeof *fs);
    if (!fs) return -1;
    double bottom = 0;
    int first = 1, low = 0;
    if (rig->bury_lids) {
        const Placed *pc = &fit->part[rig->chest_part];
        FOR_CORNERS(m, rig->chest_part, f, k, {
            V3 w;
            place_v(fit, pc, f->v[k], w);
            if (first || w[1] > bottom) bottom = w[1];
            if (first || f->v[k][1] > low) low = f->v[k][1];
            first = 0;
        })
    }
    int hips_out = 0, lid_out = 0;
    for (int p = 0; p < rig->parts; p++) {
        for (int kind = 1; kind >= 0; kind--) {                    /* quads, then triangles */
            const PeImpPart *pt = &m->part[p];
            int nf = kind ? (int)pt->quads : (int)pt->tris, nc = kind ? 4 : 3;
            for (int i = 0; i < nf; i++) {
                const PeImpFace *f = kind ? &pt->quad[i] : &pt->tri[i];
                if (rig->bury_lids && p == rig->hips_part) {
                    int all = 1;
                    for (int k = 0; k < nc; k++) { V3 w; place_v(fit, &fit->part[p], f->v[k], w); all &= w[1] < bottom; }
                    if (all) { hips_out++; continue; }
                }
                if (rig->bury_lids && p == rig->chest_part) {
                    int all = 1;
                    for (int k = 0; k < nc; k++) all &= f->v[k][1] > low - 10;
                    if (all) { lid_out++; continue; }
                }
                fs[n].f = f, fs[n].part = p, fs[n].corners = nc, fs[n].page_base = fs[n].dx = fs[n].dy = 0, n++;
            }
        }
    }
    *out = fs, *count = n;
    return 0;
}

/* Portable 4bpp texture atlas repacker & 16-color CLUT quantizer live in pe_skin_quant.c. */

static int write_texture(PeImpPe *pe, const uint16_t *image, const uint16_t *pal, PeImpBuf *out) {
    if (pe_imp_pe_image(pe, AYA_TEX, out)) return -1;
    uint32_t td, tdesc;
    if (pe_imp_word(out, 4, &td) || pe_imp_word(out, td + 0x28, &tdesc)) return -1;
    uint32_t tat = tdesc & 0x3fffff;
    int done_img = 0, done_pal = 0;
    for (uint32_t i = 0; i < (tdesc >> 22); i++) {
        uint32_t r = tat + 20 * i, src, rect, sec, rect2;
        if (pe_imp_word(out, r + 4, &src) || pe_imp_word(out, r + 8, &rect) || pe_imp_word(out, r + 12, &sec) || pe_imp_word(out, r + 16, &rect2)) return -1;
        uint32_t x = (rect >> 10) & 0x7ff, y = rect >> 21, w = rect & 0x3ff, h = (src >> 24) ? (src >> 24) : 256;
        if (x == 960 && y == 256 && w == 64) {
            uint32_t cnt = w * h < 64 * 255 ? w * h : 64 * 255;
            for (uint32_t k = 0; k < cnt; k++) {
                uint32_t o = (src & 0xffffff) + 2 * k;
                if (o + 2 > out->n) return -1;
                out->b[o] = (uint8_t)image[k], out->b[o + 1] = (uint8_t)(image[k] >> 8);
            }
            done_img = 1;
        }
        if (x == 0 && y == 448 && w == 256) {
            uint32_t cnt = w * h < 512 ? w * h : 512;
            for (uint32_t k = 0; k < cnt; k++) {
                uint32_t o = (src & 0xffffff) + 2 * k;
                if (o + 2 > out->n) return -1;
                out->b[o] = (uint8_t)pal[k], out->b[o + 1] = (uint8_t)(pal[k] >> 8);
            }
            done_pal = 1;
        }
        if (sec & 0xffffff) {
            uint32_t x2 = (rect2 >> 10) & 0x7ff, y2 = rect2 >> 21, w2 = rect2 & 0x3ff, h2 = sec >> 24;
            if (x2 == 0 && y2 == 448 && w2 == 256) {
                uint32_t base = (src & 0xffffff) + (sec & 0xffffff), cnt = w2 * h2 < 512 ? w2 * h2 : 512;
                for (uint32_t k = 0; k < cnt; k++) {
                    uint32_t o = base + 2 * k;
                    if (o + 2 > out->n) return -1;
                    out->b[o] = (uint8_t)pal[k], out->b[o + 1] = (uint8_t)(pal[k] >> 8);
                }
                done_pal = 1;
            }
        }
    }
    return done_img && done_pal ? 0 : -1;
}

/* ---- model.bin's mesh ---- */
static int winding_sign_i(const int16_t (*pts)[3], const long long *n) {
    long long ab[3], ac[3], c[3];
    for (int k = 0; k < 3; k++) ab[k] = pts[1][k] - pts[0][k], ac[k] = pts[2][k] - pts[0][k];
    c[0] = ab[1] * ac[2] - ab[2] * ac[1], c[1] = ab[2] * ac[0] - ab[0] * ac[2], c[2] = ab[0] * ac[1] - ab[1] * ac[0];
    return c[0] * n[0] + c[1] * n[1] + c[2] * n[2] > 0 ? 1 : -1;
}

static int aya_winding(const Aya *a, const double (*tab)[3]) {
    const PeImpMd *md = &a->md;
    int votes = 0;
    for (int d = 0; d < md->pk[0] + md->pk[1] && d < md->nd; d++) {
        const uint16_t *idx = md->D[d].idx;
        V3 nsum = {0, 0, 0}, pts[3];
        for (int j = 0; j < 3; j++) {
            if (idx[j] >= md->verts) return 1;
            uint32_t at = 0x1C + 12u * (uint32_t)md->parts + 8u * idx[j] + 6;
            int pad = (int16_t)(a->raw.b[at] | a->raw.b[at + 1] << 8);
            if (pad < 0) pad += 240;
            if (pad < 0 || pad >= 240) return 1;
            for (int c = 0; c < 3; c++) pts[j][c] = md->V[idx[j]][c];
            vadd(j ? nsum : (double[3]){0, 0, 0}, tab[pad], nsum);
        }
        V3 ab, ac, cr;
        vsub(pts[1], pts[0], ab), vsub(pts[2], pts[0], ac), vcross(ab, ac, cr);
        votes += vdot(cr, nsum) > 0 ? 1 : -1;
    }
    return votes > 0 ? 1 : -1;
}

/* ---- stage 6: parts sized across to Aya's ---- */
#define WIDTH_MIN 0.6

static int width_bone(int bone) {
    return limb_segment(bone) || bone == g_pe1_skeleton.bone[PE_JOINT_CHEST] || bone == g_pe1_skeleton.bone[PE_JOINT_HIPS];
}

/* Each body and limb bone's parts, measured across in the bone's frame against Aya's mesh for it
 * (her vertices are stored in that frame), narrowed where wider by more than the clearance. Only
 * vertices within Aya's longitudinal (z) band for that bone (+20% margin) set the width, so long
 * flared coat tails or robes hanging past the torso don't crush the shoulders. The rigid fit's leg
 * slimming is replaced by this on those bones. Returns the narrowest factor. */
static double fit_width(const PeImpModel *m, const Aya *a, Fit *fit, double clearance) {
    double alo[MAXP][3], ahi[MAXP][3];
    double lo[MAXP][2], hi[MAXP][2], clo[MAXP][2], chi[MAXP][2], narrowest = 1;
    uint8_t has_a[MAXP] = {0}, seen[MAXP] = {0}, cseen[MAXP] = {0};
    const PeImpRig *rig = fit->rig;
    for (int b = 0; b < a->md.parts && b < MAXP; b++) {
        const PeImpPtab *t = &a->md.ptab[b];
        if (!t->vc) continue;
        for (int i = t->vs; i < t->vs + t->vc; i++)
            for (int c = 0; c < 3; c++) {
                if (i == t->vs || a->md.V[i][c] < alo[b][c]) alo[b][c] = a->md.V[i][c];
                if (i == t->vs || a->md.V[i][c] > ahi[b][c]) ahi[b][c] = a->md.V[i][c];
            }
        has_a[b] = 1;
    }
    for (int p = 0; p < rig->parts; p++) if (width_bone(fit->part[p].bone) && !fit->part[p].feet) fit->part[p].w = 1.0;
    for (int p = 0; p < rig->parts; p++) {
        const Placed *pl = &fit->part[p];
        const int b = pl->bone;
        if (!width_bone(b) || pl->feet || b >= MAXP || !has_a[b]) continue;
        PeM3 Rt;
        pe_imp_transpose(a->rot[b], Rt);
        const double zpad = 0.20 * (ahi[b][2] - alo[b][2]);
        const double zlo = alo[b][2] - zpad, zhi = ahi[b][2] + zpad;
        FOR_CORNERS(m, p, f, k, {
            V3 w, d, l;
            place_v_raw(fit, pl, f->v[k], w);
            vsub(w, a->pos[b], d);
            pe_imp_mv(Rt, d, l);
            for (int c = 0; c < 2; c++) {
                if (!seen[b] || l[c] < lo[b][c]) lo[b][c] = l[c];
                if (!seen[b] || l[c] > hi[b][c]) hi[b][c] = l[c];
            }
            seen[b] = 1;
            if (l[2] >= zlo && l[2] <= zhi) {
                for (int c = 0; c < 2; c++) {
                    if (!cseen[b] || l[c] < clo[b][c]) clo[b][c] = l[c];
                    if (!cseen[b] || l[c] > chi[b][c]) chi[b][c] = l[c];
                }
                cseen[b] = 1;
            }
        })
    }
    for (int b = 0; b < a->md.parts && b < MAXP; b++) {
        if (!seen[b] || !has_a[b]) continue;
        const double *mlo = cseen[b] ? clo[b] : lo[b];
        const double *mhi = cseen[b] ? chi[b] : hi[b];
        for (int c = 0; c < 2; c++) {
            const double have = mhi[c] - mlo[c], want = clearance * (ahi[b][c] - alo[b][c]);
            double f = have > want && have > 0 ? want / have : 1.0;
            f = f > WIDTH_MIN ? f : WIDTH_MIN;
            fit->wf[b][c] = f, fit->wc[b][c] = (alo[b][c] + ahi[b][c]) / 2;
            if (f < narrowest) narrowest = f;
        }
        memcpy(fit->wR[b], a->rot[b], sizeof fit->wR[b]), memcpy(fit->wP[b], a->pos[b], sizeof fit->wP[b]);
    }
    fit->width = 1;
    return narrowest;
}

/* ---- stage 5: vertices bound across joints ---- */
#define BIND_BAND 0.15      /* share of the parent segment: a part's end this close before a joint goes past it */

static int mesh_ancestor(const PeImpMd *md, const int *parent, int b) {
    int q = parent[b];
    for (int guard = 0; q >= 0 && guard < PE_IMP_PARTS_MAX; guard++, q = parent[q])
        if (md->ptab[q].vc > 0) return q;
    return -1;
}

static void unit_from(const double *from, const double *to, double *o) {
    V3 d;
    vsub(to, from, d);
    vunit(d, o);
}

static double dist3(const double *a, const double *b) { V3 d; vsub(b, a, d); return vnorm(d); }

/* The joints of Aya's skeleton as it stands (after own_lengths), per limb: the shoulder or hip keeps
 * the limb's top on the body; the elbow or knee binds both ways; the wrist or ankle takes the
 * forearm's or shin's end onto the hand or foot. A plane sits at the child's joint, its normal
 * halfway between the two bones' directions (the limb's own direction at the shoulder, hip, wrist
 * and ankle). The waist is left as it is. */
static int bind_joints(const Aya *a, Fit *fit) {
    static const int limb[4][3] = {
        {PE_JOINT_UPPER_ARM_L, PE_JOINT_FOREARM_L, PE_JOINT_HAND_L}, {PE_JOINT_UPPER_ARM_R, PE_JOINT_FOREARM_R, PE_JOINT_HAND_R},
        {PE_JOINT_THIGH_L, PE_JOINT_SHIN_L, PE_JOINT_FOOT_L}, {PE_JOINT_THIGH_R, PE_JOINT_SHIN_R, PE_JOINT_FOOT_R}};
    int parent[PE_IMP_PARTS_MAX];
    const int *J = g_pe1_skeleton.bone;
    if (pe_imp_parents(&a->md, parent)) return -1;
    fit->njoints = 0;
    for (int l = 0; l < 4; l++) {
        const int up = J[limb[l][0]], mid = J[limb[l][1]], end = J[limb[l][2]], body = mesh_ancestor(&a->md, parent, up);
        const double lu = dist3(a->pos[up], a->pos[mid]), lm = dist3(a->pos[mid], a->pos[end]);
        V3 du, dm, sum;
        unit_from(a->pos[up], a->pos[mid], du), unit_from(a->pos[mid], a->pos[end], dm);
        BindJoint *b;
        if (body >= 0) {                                  /* shoulder, hip */
            b = &fit->joint[fit->njoints++];
            *b = (BindJoint){.a = body, .c = up, .to_a = 1, .back = BIND_BAND * lu};
            memcpy(b->j, a->pos[up], sizeof b->j), memcpy(b->n, du, sizeof b->n);
        }
        b = &fit->joint[fit->njoints++];                  /* elbow, knee */
        *b = (BindJoint){.a = up, .c = mid, .to_c = 1, .to_a = 1, .band = BIND_BAND * lu, .back = -BIND_BAND * lm};
        vadd(du, dm, sum);
        memcpy(b->j, a->pos[mid], sizeof b->j), vunit(sum, b->n);
        b = &fit->joint[fit->njoints++];                  /* wrist, ankle */
        *b = (BindJoint){.a = mid, .c = end, .to_c = 1, .band = BIND_BAND * lm};
        memcpy(b->j, a->pos[end], sizeof b->j), memcpy(b->n, dm, sizeof b->n);
    }
    return 0;
}

/* The Aya bone a corner of placed part `pl` goes on: its part's bone, or the one beyond a joint.
 * Measured before width sizing so lateral narrowing never perturbs which vertices cross a tilted joint plane. */
static int corner_bone(const Fit *fit, const Placed *pl, const int16_t *v) {
    if (!fit->bind) return pl->bone;
    V3 w, d;
    place_v_raw(fit, pl, v, w);
    for (int i = 0; i < fit->njoints; i++) {
        const BindJoint *b = &fit->joint[i];
        if (pl->bone != b->a && pl->bone != b->c) continue;
        vsub(w, b->j, d);
        const double s = vdot(d, b->n);
        if (pl->bone == b->a && b->to_c && s > -b->band) return b->c;
        if (pl->bone == b->c && b->to_a && s < b->back) return b->a;
    }
    return pl->bone;
}

typedef struct { int part; int16_t v[3]; double p[3], nsum[3]; int index; } VKey;

static int build_model(const Aya *a, const Fit *fit, const Face *fs, int nf, const int *face_pal,
                       const double (*tab)[3], PeImpBuf *out, PeSkinOut *info) {
    const PeImpMd *md = &a->md;
    int votes = 0;
    for (int i = 0; i < nf; i++) {
        long long n[3];
        for (int c = 0; c < 3; c++) n[c] = (long long)fs[i].f->n[0][c] + fs[i].f->n[1][c] + fs[i].f->n[2][c];
        votes += winding_sign_i(fs[i].f->v, n);
    }
    int flip = (votes > 0 ? 1 : -1) != aya_winding(a, tab);
    /* per Aya bone, the source vertices (part, position) in first-seen order */
    int cap = 0;
    for (int i = 0; i < nf; i++) cap += fs[i].corners;
    VKey *keys = malloc((size_t)(cap ? cap : 1) * sizeof *keys);
    int *bone_of = malloc((size_t)(cap ? cap : 1) * sizeof *bone_of), nk = 0;
    if (!keys || !bone_of) { free(keys), free(bone_of); return -1; }
    for (int i = 0; i < nf; i++) {
        const Placed *pl = &fit->part[fs[i].part];
        for (int j = 0; j < fs[i].corners; j++) {
            const int bone = corner_bone(fit, pl, fs[i].f->v[j]);
            PeM3 Rt;
            pe_imp_transpose(a->rot[bone], Rt);
            int k = -1;
            for (int q = 0; q < nk; q++)
                if (bone_of[q] == bone && keys[q].part == fs[i].part && !memcmp(keys[q].v, fs[i].f->v[j], sizeof keys[q].v)) { k = q; break; }
            if (k < 0) {
                k = nk++;
                bone_of[k] = bone, keys[k].part = fs[i].part;
                memcpy(keys[k].v, fs[i].f->v[j], sizeof keys[k].v);
                V3 w, t;
                place_v(fit, pl, fs[i].f->v[j], w);
                vsub(w, a->pos[bone], t);
                pe_imp_mv(Rt, t, keys[k].p);
                keys[k].nsum[0] = keys[k].nsum[1] = keys[k].nsum[2] = 0;
                if (bone != pl->bone) info->bound++;
            }
            V3 nw, nu, t;
            place_n(fit, pl, fs[i].f->n[j], nw);
            vunit(nw, nu);
            pe_imp_mv(Rt, nu, t);
            vadd(keys[k].nsum, t, keys[k].nsum);
        }
    }
    /* vertices bone by bone; each vertex's normal: the table entry closest to its average */
    uint8_t *vb = malloc((size_t)(nk ? nk : 1) * 8);
    uint8_t *ptab = malloc((size_t)md->parts * 12 + 1);
    int nv = 0;
    if (!vb || !ptab) { free(keys), free(bone_of), free(vb), free(ptab); return -1; }
    for (int b = 0; b < md->parts; b++) {
        int start = nv;
        for (int q = 0; q < nk; q++) {
            if (bone_of[q] != b) continue;
            V3 n;
            vunit(keys[q].nsum, n);
            int pad = 0;
            double best = 0;
            for (int i = 0; i < 240; i++) { double d = vdot(tab[i], n); if (!i || d > best) best = d, pad = i; }
            keys[q].index = nv;
            for (int c = 0; c < 3; c++) {
                double r = nearbyint(keys[q].p[c]);
                long long v = (long long)r;
                v = v < -32768 ? -32768 : v > 32767 ? 32767 : v;
                vb[8 * nv + 2 * c] = (uint8_t)v, vb[8 * nv + 2 * c + 1] = (uint8_t)((uint16_t)v >> 8);
            }
            vb[8 * nv + 6] = (uint8_t)pad, vb[8 * nv + 7] = (uint8_t)((uint16_t)pad >> 8);
            nv++;
        }
        const PeImpPtab *pt = &md->ptab[b];
        uint8_t *e = ptab + 12 * b;
        memset(e, 0, 12);
        e[0] = (uint8_t)start, e[1] = (uint8_t)(start >> 8), e[2] = (uint8_t)(nv - start), e[3] = (uint8_t)((nv - start) >> 8);
        e[4] = pt->vis;
        for (int k = 0; k < 4; k++) e[8 + k] = (uint8_t)((uint32_t)pt->tz >> 8 * k);
    }
    /* faces: quads then triangles; their palette from the texture groups */
    int nq = 0, nt = 0;
    for (int i = 0; i < nf; i++) { if (fs[i].corners == 4) nq++; else nt++; }
    uint8_t *D = malloc((size_t)(nf ? nf : 1) * 12), *UV = malloc((size_t)(nf ? nf : 1) * 16);
    size_t dn = 0, un = 0;
    int bad = !D || !UV;
    for (int pass = 0; pass < 2 && !bad; pass++) {
        for (int i = 0; i < nf && !bad; i++) {
            int quad = fs[i].corners == 4;
            if (quad != (pass == 0)) continue;
            int order[4] = {0, 1, 2, 3}, n = fs[i].corners;
            if (flip) { order[1] = 2, order[2] = 1; }
            const Placed *pl = &fit->part[fs[i].part];
            uint16_t ids[4] = {0, 0, 0, 0};
            for (int j = 0; j < n; j++) {
                const int bone = corner_bone(fit, pl, fs[i].f->v[order[j]]);
                int k = -1;
                for (int q = 0; q < nk; q++)
                    if (bone_of[q] == bone && keys[q].part == fs[i].part && !memcmp(keys[q].v, fs[i].f->v[order[j]], sizeof keys[q].v)) { k = q; break; }
                if (k < 0) { bad = 1; break; }
                ids[j] = (uint16_t)keys[k].index;
            }
            D[dn++] = 0x80, D[dn++] = 0x80, D[dn++] = 0x80, D[dn++] = quad ? 0x0a : 0x0f;
            for (int j = 0; j < 4; j++) D[dn++] = (uint8_t)ids[j], D[dn++] = (uint8_t)(ids[j] >> 8);
            int gi = face_pal[i];
            unsigned clut = (unsigned)(((448 + gi / 16) << 6) | (gi % 16));
            int uv[4][2];
            for (int j = 0; j < n; j++) {
                pe_skin_face_atlas_xy(&fs[i], order[j], &uv[j][0], &uv[j][1]);
                if (uv[j][0] > 255) bad = 1;                              /* struct 'B' would refuse it */
            }
            unsigned rec[12] = {(unsigned)uv[0][0], (unsigned)uv[0][1], clut, (unsigned)uv[1][0], (unsigned)uv[1][1], 31,
                                (unsigned)uv[2][0], (unsigned)uv[2][1], 0, 0, 0, 0};
            if (quad) rec[9] = (unsigned)uv[3][0], rec[10] = (unsigned)uv[3][1], rec[11] = 0;
            for (int q = 0; q < (quad ? 4 : 3); q++)
                UV[un++] = (uint8_t)rec[3 * q], UV[un++] = (uint8_t)rec[3 * q + 1], UV[un++] = (uint8_t)rec[3 * q + 2], UV[un++] = (uint8_t)(rec[3 * q + 2] >> 8);
        }
    }
    const uint8_t *raw = a->raw.b;
    uint32_t parts = (uint32_t)md->parts, averts = (uint32_t)md->verts, nd = (uint32_t)(md->pk[0] + md->pk[1] + md->pk[2] + md->pk[3]);
    uint32_t at = 0x1C + 12 * parts + 8 * averts + 4 * averts + 12 * nd;
    uint32_t mcb = raw[0x18] | raw[0x19] << 8, tail_n = 16 + 16 * parts + 8, cmd_n = (mcb + 3) / 4 * 4;
    if (bad || at + tail_n + cmd_n > a->raw.n) { free(keys), free(bone_of), free(vb), free(ptab), free(D), free(UV); return -1; }
    size_t total = 0x1C + 12 * parts + (size_t)nv * 8 + (size_t)nv * 4 + dn + tail_n + cmd_n + un;
    out->b = malloc(total), out->n = (uint32_t)total;
    if (!out->b) { free(keys), free(bone_of), free(vb), free(ptab), free(D), free(UV); return -1; }
    uint8_t *o = out->b;
    memcpy(o, raw, 0x1C);
    o[4] = (uint8_t)(nq + nt), o[5] = (uint8_t)((nq + nt) >> 8), o[6] = (uint8_t)nv, o[7] = (uint8_t)(nv >> 8);
    uint16_t pk[4] = {(uint16_t)nq, (uint16_t)nt, 0, 0};
    for (int k = 0; k < 4; k++) o[8 + 2 * k] = (uint8_t)pk[k], o[9 + 2 * k] = (uint8_t)(pk[k] >> 8);
    size_t p = 0x1C;
    memcpy(o + p, ptab, 12 * parts), p += 12 * parts;
    memcpy(o + p, vb, (size_t)nv * 8), p += (size_t)nv * 8;
    const uint8_t *col = raw + 0x1C + 12 * parts + 8 * averts;
    for (int i = 0; i < nv; i++) memcpy(o + p, col, 4), p += 4;
    memcpy(o + p, D, dn), p += dn;
    memcpy(o + p, raw + at, tail_n), p += tail_n;
    memcpy(o + p, raw + at + tail_n, cmd_n), p += cmd_n;
    memcpy(o + p, UV, un);
    info->vertices = nv, info->quads = nq, info->tris = nt;
    free(keys), free(bone_of), free(vb), free(ptab), free(D), free(UV);
    return 0;
}

/* ---- rows: Aya's own, copied; rooms', retargeted ---- */
typedef struct { PeImpBuf *rows; uint8_t *ids; int n; } RowList;

static void rowlist_free(RowList *l) {
    for (int i = 0; i < l->n; i++) pe_imp_buf_free(&l->rows[i]);
    free(l->rows), free(l->ids);
    memset(l, 0, sizeof *l);
}

static int aya_rows(const PeImpBuf *blob, RowList *l) {
    PeImpRec *r;
    int n = pe_imp_records(blob, 0x10, &r);
    memset(l, 0, sizeof *l);
    if (n < 0) return -1;
    l->rows = calloc((size_t)(n ? n : 1), sizeof *l->rows), l->ids = malloc((size_t)(n ? n : 1));
    if (!l->rows || !l->ids) { free(r); return -1; }
    for (int i = 0; i < n; i++) {
        uint32_t len;
        if (pe_imp_row_length(blob->b, blob->n, r[i].off, &len)) { free(r); return -1; }
        uint32_t take = r[i].off + len <= blob->n ? len : blob->n - r[i].off;
        l->rows[i].b = malloc(take ? take : 1), l->rows[i].n = take, l->ids[i] = r[i].slot;
        if (!l->rows[i].b) { free(r); return -1; }
        memcpy(l->rows[i].b, blob->b + r[i].off, take);
        l->n++;
    }
    free(r);
    return 0;
}

static int blob_of_rows(const PeImpBlobModel *m, int nm, const RowList *l, PeImpBuf *out) {
    PeImpBlobRow *r = malloc((size_t)(l->n ? l->n : 1) * sizeof *r);
    if (!r) return -1;
    for (int i = 0; i < l->n; i++) r[i].raw = l->rows[i].b, r[i].n = l->rows[i].n, r[i].id = l->ids[i];
    int rc = pe_imp_write_blob(m, nm, r, l->n, out);
    free(r);
    return rc;
}

typedef struct { int parts; PeImpMd src; PeImpMap mp; PeImpCorr corr; int img; } Alt;

static int full_legs(const PeImpMd *src, const PeImpMd *dst, PeImpMap *mp) {
    int parent[MAXP];
    PeImpChain s[CH_COUNT], d[CH_COUNT];
    if (pe_imp_parents(src, parent) || pe_imp_chains(src, s) || pe_imp_chains(dst, d)) return -1;
    long long weight[MAXP];
    /* weight(n) = vertices of n and everything under it */
    for (int n = 0; n < MAXP; n++) weight[n] = 0;
    for (int n = 0; n < src->parts; n++) {
        for (int x = n; x >= 0 && x < MAXP; x = parent[x]) { weight[x] += src->ptab[n].vc; if (parent[x] < 0) break; }
    }
    for (int k = CH_LEGA; k <= CH_LEGB; k++) {
        int run[MAXP], nr = 0;
        run[nr++] = s[k].p[0];
        for (;;) {
            int last = run[nr - 1], best = -1;
            for (int c = 0; c < MAXP; c++)                          /* kids ascending; max: the first */
                if (parent[c] == last && (best < 0 || weight[c] > weight[best])) best = c;
            if (best < 0 || nr == MAXP) break;
            run[nr++] = best;
        }
        for (int i = 0; i < d[k].n && i < nr; i++)
            if (mp->map[d[k].p[i]] < 0) mp->map[d[k].p[i]] = run[i];
    }
    return 0;
}

static double sole(const PeImpMd *md, const int tr[3], const int (*ang)[3], int nang, const int *parts, int np, double *w, uint8_t *valid) {
    pe_imp_pose(md, tr, ang, nang, (double (*)[3])w, valid);
    double best = 0;
    int first = 1;
    for (int q = 0; q < np; q++) {
        int p = parts[q];
        for (int i = md->ptab[p].vs; i < md->ptab[p].vs + md->ptab[p].vc; i++)
            if (i < md->verts && valid[i] && (first || w[3 * i + 1] > best)) best = w[3 * i + 1], first = 0;
    }
    return best;
}

static const int FEET_SKIN[2] = {24, 28};

static int row_frames(const PeImpBuf *row, int *frames) {
    if (row->n < 12) return -1;
    *frames = row->b[2] > 1 ? row->b[2] : 1;
    return 0;
}

static int dress_row(const PeImpBuf *data, const PeImpMd *md_new, const PeImpFrame *idle, const Alt *alt, int nalt, PeImpBuf *out, int *done) {
    *done = 0;
    int parts = data->b[1] + 1;
    const Alt *al = NULL;
    for (int i = 0; i < nalt; i++) if (alt[i].parts == parts && (parts == 31 || parts == 23)) al = &alt[i];
    if (!al) return 0;
    int feet_src[2], nfs = 0, frames;
    for (int q = 0; q < 2; q++) if (al->mp.map[FEET_SKIN[q]] >= 0) feet_src[nfs++] = al->mp.map[FEET_SKIN[q]];
    uint8_t straight[MAXP];
    pe_imp_straight_parts(md_new, straight);
    if (row_frames(data, &frames)) return -1;
    double (*trs)[3] = malloc((size_t)frames * sizeof *trs), *drops = malloc((size_t)frames * sizeof *drops);
    int (*angs)[3] = malloc((size_t)frames * md_new->parts * sizeof *angs);
    int maxv = al->src.verts > md_new->verts ? al->src.verts : md_new->verts;
    double *w = malloc((size_t)(maxv + 1) * 3 * sizeof *w);
    uint8_t *valid = malloc((size_t)maxv + 1);
    int rc = -1;
    if (!trs || !drops || !angs || !w || !valid) goto out;
    for (int f = 0; f < frames; f++) {
        PeImpFrame fr;
        if (pe_imp_anim_frame(data, 0, f, &fr)) goto out;
        int skin[MAXP][3];
        memset(skin, 0, sizeof skin);
        pe_imp_retarget_world(&al->src, fr.ang, fr.n, md_new, &al->mp, idle->ang, idle->n, &al->corr, straight, skin);
        double a = sole(&al->src, fr.tr, fr.ang, fr.n, feet_src, nfs, w, valid);
        double b = sole(md_new, fr.tr, (const int (*)[3])skin, md_new->parts, FEET_SKIN, 2, w, valid);
        double d = a - b;
        d = d < 40 ? d : 40;
        drops[f] = d > -10 ? d : -10;
        for (int c = 0; c < 3; c++) trs[f][c] = fr.tr[c];
        memcpy(angs + (size_t)f * md_new->parts, skin, (size_t)md_new->parts * sizeof *angs);
    }
    for (int i = 0; i < frames; i++) {                                 /* averaged over 5 frames */
        int lo = i - 2 > 0 ? i - 2 : 0, hi = i + 3 < frames ? i + 3 : frames;
        double s = 0;
        for (int k = lo; k < hi; k++) s = s + drops[k];
        double avg = s / (hi - lo);
        trs[i][1] = trs[i][1] + nearbyint(avg);
    }
    uint16_t hit[4];
    for (int k = 0; k < 4; k++) hit[k] = (uint16_t)(data->b[4 + 2 * k] | data->b[5 + 2 * k] << 8);
    rc = pe_imp_encode_row(frames, (const double (*)[3])trs, (const int (*)[3])angs, md_new->parts, hit, out);
    if (!rc) *done = 1;
out:
    free(trs), free(drops), free(angs), free(w), free(valid);
    return rc;
}

static int retarget_row(const PeImpBuf *data, const PeImpMd *aya, const PeImpMd *md, const PeImpMap *mp,
                        const PeImpFrame *idle, const PeImpCorr *corr, const Alt *alt, int nalt, PeImpBuf *out) {
    int frames, parts = data->b[1] + 1;
    if (row_frames(data, &frames)) return -1;
    const PeImpMd *src = aya;
    const PeImpMap *smp = mp;
    const PeImpCorr *scorr = corr;
    if (parts != aya->parts)
        for (int i = 0; i < nalt; i++) if (alt[i].parts == parts) src = &alt[i].src, smp = &alt[i].mp, scorr = &alt[i].corr;
    uint8_t straight[MAXP];
    pe_imp_straight_parts(md, straight);
    double (*trs)[3] = malloc((size_t)frames * sizeof *trs);
    int (*angs)[3] = malloc((size_t)frames * md->parts * sizeof *angs);
    int rc = -1;
    if (!trs || !angs) goto out;
    for (int f = 0; f < frames; f++) {
        PeImpFrame fr;
        if (pe_imp_anim_frame(data, 0, f, &fr)) goto out;
        int skin[MAXP][3];
        memset(skin, 0, sizeof skin);
        pe_imp_retarget_world(src, fr.ang, fr.n, md, smp, idle->ang, idle->n, scorr, straight, skin);
        memcpy(angs + (size_t)f * md->parts, skin, (size_t)md->parts * sizeof *angs);
        for (int c = 0; c < 3; c++) trs[f][c] = fr.tr[c] * 1.0;
    }
    uint16_t hit[4];
    for (int k = 0; k < 4; k++) hit[k] = (uint16_t)(data->b[4 + 2 * k] | data->b[5 + 2 * k] << 8);
    rc = pe_imp_encode_row(frames, (const double (*)[3])trs, (const int (*)[3])angs, md->parts, hit, out);
out:
    free(trs), free(angs);
    return rc;
}

static int write_rooms(PeImpPe *pe, const Aya *a, const PeImpMd *md_new, PeImpBuf *out, int *count, const PeImpProgress *prog) {
    Alt alt[2];
    int nalt = 0, rc = -1;
    memset(alt, 0, sizeof alt);
    for (int area = 10; area <= 11; area++) {                          /* alt_sources: images 18, 19 */
        PeImpBuf b;
        uint32_t off, tr;
        int row_of[256];
        Alt *al = &alt[nalt];
        if (pe_imp_pe_image(pe, area + 8, &b)) return -1;
        if (first_model(&b, &off, &tr) || pe_imp_md_decode(&b, off, &al->src) || rows_of(&b, row_of)) { pe_imp_buf_free(&b); goto out; }
        PeImpFrame sidle;
        memset(&sidle, 0, sizeof sidle);
        if (row_of[IDLE_ROW] >= 0) { if (pe_imp_anim_frame(&b, (uint32_t)row_of[IDLE_ROW], 0, &sidle)) { pe_imp_buf_free(&b); goto out; } }
        else sidle.n = al->src.parts;
        pe_imp_semantic_mapping(&al->src, md_new, &al->mp);
        pe_imp_shoulder_deltas(&al->src, md_new, &al->mp, sidle.ang, sidle.n, a->idle.ang, a->idle.n, &al->corr);
        al->parts = al->src.parts, al->img = area + 8;
        nalt++;
        pe_imp_buf_free(&b);
    }
    for (int i = 0; i < nalt; i++) if (full_legs(&alt[i].src, md_new, &alt[i].mp)) goto out;
    static const struct { int parts, img; } dress[2] = {{31, 18}, {23, 19}};
    for (int q = 0; q < 2; q++) {                                      /* dress_feet */
        Alt *al = NULL;
        for (int i = 0; i < nalt; i++) if (alt[i].parts == dress[q].parts) al = &alt[i];
        if (!al) continue;
        PeImpBuf b;
        int row_of[256];
        PeImpFrame f;
        if (pe_imp_pe_image(pe, dress[q].img, &b)) goto out;
        if (rows_of(&b, row_of) || row_of[IDLE_ROW] < 0 || pe_imp_anim_frame(&b, (uint32_t)row_of[IDLE_ROW], 0, &f)) { pe_imp_buf_free(&b); goto out; }
        pe_imp_buf_free(&b);
        PeM3 sw[MAXP], tw[MAXP], t;
        uint8_t sh[MAXP], th[MAXP];
        pe_imp_world_rotations(&al->src, f.ang, f.n, sw, sh);
        pe_imp_world_rotations(md_new, a->idle.ang, a->idle.n, tw, th);
        for (int k = 0; k < 2; k++) {
            int p = FEET_SKIN[k], s = al->mp.map[p];
            if (s < 0) continue;
            pe_imp_transpose(sw[s], t);
            pe_imp_mm(t, tw[p], al->corr.m[p]);
            al->corr.has[p] = 1;
        }
    }
    /* the rows: rooms' (not already for this skeleton), then the dress bundles' own */
    PeImpRoomRow *rr = NULL;
    int nrr = 0;
    if (pe_imp_room_player_rows(pe, &rr, &nrr, prog)) goto out;
    typedef struct { uint32_t fp; const PeImpBuf *d; } Item;
    Item *items = malloc((size_t)(nrr + 512) * sizeof *items);
    RowList dl[2];
    memset(dl, 0, sizeof dl);
    int ni = 0;
    if (!items) { pe_imp_room_rows_free(rr, nrr); goto out; }
    for (int i = 0; i < nrr; i++) if (rr[i].data.b[1] + 1 != md_new->parts) items[ni].fp = rr[i].fp, items[ni].d = &rr[i].data, ni++;
    for (int q = 0; q < 2; q++) {
        PeImpBuf b;
        if (pe_imp_pe_image(pe, 18 + q, &b) || aya_rows(&b, &dl[q])) { pe_imp_buf_free(&b); goto rows_out; }
        pe_imp_buf_free(&b);
        for (int i = 0; i < dl[q].n; i++) {
            const PeImpBuf *d = &dl[q].rows[i];
            if (d->n < FP_BYTES || d->b[1] + 1 == md_new->parts) continue;
            uint32_t len, fp;
            if (pe_imp_row_length(d->b, d->n, 0, &len)) goto rows_out;
            fp = pe_imp_fingerprint(d->b, len < d->n ? len : d->n);
            int dup = 0;
            for (int k = 0; k < ni; k++) if (items[k].fp == fp) { dup = 1; break; }
            if (!dup && ni < nrr + 512) items[ni].fp = fp, items[ni].d = d, ni++;
        }
    }
    for (int i = 1; i < ni; i++)                                       /* sorted by fingerprint */
        for (int j = i; j > 0 && items[j - 1].fp > items[j].fp; j--) { Item t = items[j]; items[j] = items[j - 1], items[j - 1] = t; }
    PeImpMap mp;
    PeImpCorr corr;
    pe_imp_semantic_mapping(&a->md, md_new, &mp);
    pe_imp_shoulder_deltas(&a->md, md_new, &mp, a->idle.ang, a->idle.n, a->idle.ang, a->idle.n, &corr);
    {
        uint32_t head = 8 + 12u * (uint32_t)ni;
        size_t cap = 1 << 20, bn = 0;
        uint8_t *body = malloc(cap), *table = malloc((size_t)ni * 12 + 1);
        int ok = body && table;
        for (int i = 0; i < ni && ok; i++) {
            PeImpBuf row;
            int done;
            if (dress_row(items[i].d, md_new, &a->idle, alt, nalt, &row, &done)) { ok = 0; break; }
            if (!done && retarget_row(items[i].d, &a->md, md_new, &mp, &a->idle, &corr, alt, nalt, &row)) { ok = 0; break; }
            uint32_t vals[3] = {items[i].fp, head + (uint32_t)bn, row.n};
            for (int k = 0; k < 3; k++) for (int q = 0; q < 4; q++) table[12 * i + 4 * k + q] = (uint8_t)(vals[k] >> 8 * q);
            while (bn + row.n + 4 > cap) { cap *= 2; uint8_t *g = realloc(body, cap); if (!g) { ok = 0; break; } body = g; }
            if (ok) { memcpy(body + bn, row.b, row.n); bn += row.n; while (bn % 4) body[bn++] = 0; }
            pe_imp_buf_free(&row);
        }
        if (ok) {
            out->n = (uint32_t)(head + bn);
            out->b = malloc(out->n);
            if (out->b) {
                memcpy(out->b, "PERR", 4);
                for (int q = 0; q < 4; q++) out->b[4 + q] = (uint8_t)((uint32_t)ni >> 8 * q);
                memcpy(out->b + 8, table, (size_t)ni * 12);
                memcpy(out->b + head, body, bn);
                *count = ni;
                rc = 0;
            }
        }
        free(body), free(table);
    }
rows_out:
    rowlist_free(&dl[0]), rowlist_free(&dl[1]);
    free(items);
    pe_imp_room_rows_free(rr, nrr);
out:
    for (int i = 0; i < 2; i++) pe_imp_md_free(&alt[i].src);
    return rc;
}

/* ---- the whole build ---- */
void pe_skin_files_free(PeSkinOut *f) {
    pe_imp_buf_free(&f->model), pe_imp_buf_free(&f->texture), pe_imp_buf_free(&f->rooms), pe_imp_buf_free(&f->meta);
    for (int d = 0; d < 8; d++) pe_imp_buf_free(&f->day[d]);
}

/* g_pe1_skeleton (Aya's parts by joint) is in the PE1 import target (pe_imp_pe_model.c). */
_Static_assert(AYA_THIGH_L == 22 && AYA_THIGH_R == 26 && AYA_FOOT == 24, "g_pe1_skeleton's leg parts");

/* ---- proportions: the costume's own bone lengths on Aya's skeleton ----
 * A bone's length is the tz of the bone at its far end (its offset along its parent's z). For each
 * fitted part whose segment runs from one Aya bone to its child, the model's segment at the fit's
 * scale over Aya's: a share, kept within the limits, the two sides averaged (one body), and each
 * leg's two shares scaled back so thigh and shin together are her leg: her hips stay where they
 * are, so her feet stay on the floor her animations expect. */
static int aya_mirror(int b) {
    if (b >= 2 && b <= 9) return b + 10;
    if (b >= 12 && b <= 19) return b - 10;
    if (b >= 21 && b <= 24) return b + 4;
    if (b >= 25 && b <= 28) return b - 4;
    return b;
}

/* The bones whose length is a limb segment's: forearm and hand (the upper arm's and forearm's
 * lengths), shin and foot (the thigh's and shin's). Not the chest's to the neck: the arms hang from
 * the shoulders, not the neck, so a longer chest would raise the torso's shoulders off the arms. */
static int limb_bone(int b) {
    static const int joints[] = {PE_JOINT_FOREARM_L, PE_JOINT_HAND_L, PE_JOINT_FOREARM_R, PE_JOINT_HAND_R,
                                 PE_JOINT_SHIN_L, PE_JOINT_FOOT_L, PE_JOINT_SHIN_R, PE_JOINT_FOOT_R};
    for (size_t i = 0; i < sizeof joints / sizeof joints[0]; i++)
        if (g_pe1_skeleton.bone[joints[i]] == b) return 1;
    return 0;
}

static void own_lengths(const PeImpModel *m, Aya *a, const PeImpRig *rig, const Fit *fit, const PeSkinFitOptions *o,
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
        if (b < 0 || b >= a->md.parts || parent[b] != d[0].a || !a->md.ptab[b].tz || !limb_bone(b)) continue;
        V3 x, y, t;
        src_point(m, &s[0], x), src_point(m, &s[1], y);
        vsub(y, x, t);
        const double r = vnorm(t) * fit->scale / fabs((double)a->md.ptab[b].tz);
        got[b] += r < lo ? lo : r > hi ? hi : r, count[b]++;
    }
    for (int b = 0; b < a->md.parts; b++) {
        const int m2 = aya_mirror(b);
        const int c = count[b] + (m2 != b ? count[m2] : 0);
        share[b] = c ? (got[b] + (m2 != b ? got[m2] : 0)) / c : 1.0;
    }
    for (int leg = 0; leg < 2; leg++) {                              /* thigh (tz of the shin bone) + shin (of the foot) */
        const int th = leg ? 27 : 23, sh = leg ? 28 : 24;
        const double at = fabs((double)a->md.ptab[th].tz), as = fabs((double)a->md.ptab[sh].tz);
        const double k = (at + as) / (share[th] * at + share[sh] * as);
        share[th] *= k, share[sh] *= k;
    }
    size_t used = strlen(log);
    for (int b = 0; b < a->md.parts; b++) {
        if (share[b] == 1.0 || !a->md.ptab[b].tz) continue;
        const int32_t tz = a->md.ptab[b].tz;
        a->md.ptab[b].tz = (int32_t)lround((double)tz * share[b]);
        if (b <= aya_mirror(b) && used < logn)                        /* one side of each pair in the log */
            used += (size_t)snprintf(log + used, logn - used, "%sbone %d %.2f", used ? ", " : "lengths: ", b, share[b]);
    }
    aya_pose(a);
}

int pe_skin_build(PeImpPe *pe, const PeImpModel *src, const PeImpRig *guest_rig, const int16_t (*normals)[4],
                  const PeImpProgress *prog, PeSkinOut *out, char *why, size_t n) {
    return pe_skin_build_with(pe, src, guest_rig, normals, NULL, prog, out, why, n);
}

int pe_skin_build_with(PeImpPe *pe, const PeImpModel *src, const PeImpRig *guest_rig, const int16_t (*normals)[4],
                       const PeSkinFitOptions *opt, const PeImpProgress *prog, PeSkinOut *out, char *why, size_t n) {
    memset(out, 0, sizeof *out);
    out->narrowest = 1;
    PeImpRig resolved;
    if (pe_imp_rig_resolve(guest_rig, &g_pe1_skeleton, &resolved)) {
        if (why && n) snprintf(why, n, "the rig %s doesn't fit Aya's skeleton", guest_rig && guest_rig->name ? guest_rig->name : "?");
        return -1;
    }
    const PeImpRig *rig = &resolved;
    Aya a;
    Fit fit;
    Face *fs = NULL;
    int nf = 0, *face_pal = NULL, rc = -1;
    double (*tab)[3] = malloc(240 * sizeof *tab);
    uint16_t *words = malloc(64 * 255 * sizeof *words), *pal = malloc(512 * sizeof *pal);
    PeImpBuf raw = {0};
    RowList rows = {0};
    memset(&fit, 0, sizeof fit);
#define FAIL(msg) do { if (why && n) snprintf(why, n, "%s", msg); goto out; } while (0)
    if (load_aya(pe, &a)) { aya_free(&a); FAIL("Aya's bundle could not be read from the Parasite Eve disc"); }
    if (!tab || !words || !pal) FAIL("out of memory");
    if ((int)src->parts < rig->parts || (int)src->bones <= rig->ref_thigh_r) FAIL("the model doesn't match its rig profile");
    for (int i = 0; i < 240; i++) { V3 v = {normals[i][0], normals[i][1], normals[i][2]}; vunit(v, tab[i]); }
    PE_IMP_PROGRESS(prog, "fitting the model", 1, 4);
    frames_fit(src, &a, rig, &fit);
    char lengths[256] = "";
    if (opt && opt->proportions) {                                    /* the costume's lengths, then the frame again on them */
        own_lengths(src, &a, rig, &fit, opt, lengths, sizeof lengths);
        frames_fit(src, &a, rig, &fit);
    }
    if (place(src, &a, rig, &fit, out->log, sizeof out->log)) FAIL("fitting failed");
    if (opt && opt->width) out->narrowest = fit_width(src, &a, &fit, opt->clearance > 0 ? opt->clearance : PE_SKIN_WIDTH_LOOSE);
    if (opt && opt->bind) {
        if (bind_joints(&a, &fit)) FAIL("Aya's bone tree could not be read");
        fit.bind = 1;
    }
    out->stretch = fit.stretch;
    if (opt && opt->width) out->log[0] = 0;                           /* the legs' slimming: replaced by fit_width */
    if (lengths[0]) {
        const size_t u = strlen(out->log);
        snprintf(out->log + u, sizeof out->log - u, "%s%s", u ? "; " : "", lengths);
    }
    PE_IMP_PROGRESS(prog, "packing the texture", 2, 4);
    if (collect_faces(src, &fit, &fs, &nf)) FAIL("out of memory");
    if (pe_skin_atlas_fit(src, fs, nf, why, n)) goto out;             /* its reason is in `why` */
    face_pal = malloc((size_t)(nf ? nf : 1) * sizeof *face_pal);
    if (!face_pal || pe_skin_build_atlas_4bpp(src, fs, nf, words, pal, face_pal, &out->groups)) FAIL("the texture could not be packed");
    PE_IMP_PROGRESS(prog, "writing the model", 3, 4);
    if (build_model(&a, &fit, fs, nf, face_pal, (const double (*)[3])tab, &raw, out)) FAIL("the model could not be written");
    if (fit.bind) {
        const size_t u = strlen(out->log);
        snprintf(out->log + u, sizeof out->log - u, "%s%d vertices bound across joints", u ? "; " : "", out->bound);
    }
    if (fit.width) {
        const size_t u = strlen(out->log);
        snprintf(out->log + u, sizeof out->log - u, "%snarrowed to at most %.2f of its width", u ? "; " : "", out->narrowest);
    }
    if (aya_rows(&a.blob, &rows)) FAIL("Aya's rows could not be read");
    PeImpBlobModel bm = {raw.b, raw.n, 0, a.trailing};
    if (blob_of_rows(&bm, 1, &rows, &out->model)) FAIL("out of memory");
    for (int d = 0; d < 8; d++) {
        PeImpBuf b;
        RowList dr;
        if (pe_imp_pe_image(pe, 0x16 + 8 + d + 1, &b)) FAIL("a day's rows could not be read");
        int bad = aya_rows(&b, &dr) || blob_of_rows(NULL, 0, &dr, &out->day[d]);
        pe_imp_buf_free(&b), rowlist_free(&dr);
        if (bad) FAIL("a day's rows could not be read");
    }
    if (write_texture(pe, words, pal, &out->texture)) FAIL("Aya's texture could not be rewritten");
    out->meta.b = malloc(8), out->meta.n = 8;
    if (!out->meta.b) FAIL("out of memory");
    memcpy(out->meta.b, "PEMT\x12\0\0\0", 8);
    {
        PeImpMd md_new;
        uint32_t off, tr;
        if (first_model(&out->model, &off, &tr) || pe_imp_md_decode(&out->model, off, &md_new)) FAIL("the new model could not be read back");
        int bad = write_rooms(pe, &a, &md_new, &out->rooms, &out->room_rows, prog);
        pe_imp_md_free(&md_new);
        if (bad) FAIL("the room animations could not be retargeted");
    }
    rc = 0;
out:
#undef FAIL
    if (rc) pe_skin_files_free(out);
    aya_free(&a);
    free(fs), free(face_pal), free(tab), free(words), free(pal);
    pe_imp_buf_free(&raw);
    rowlist_free(&rows);
    return rc;
}

#include "../../pe_skin_write_files.h"

int pe_skin_write(const PeSkinOut *f, const char *folder, char *why, size_t n) {
    return pe_skin_write_files(f, folder, why, n);
}

static int pe1_pack_and_write_with(const void *build_ctx, const void *model, const void *rig, unsigned flags,
                                   const char *folder, char *log, size_t logn, char *why, size_t n) {
    const PeImpBuild *ctx = (const PeImpBuild *)build_ctx;
    const PeImpPe1Build *pe1 = ctx->host;               /* Aya's data: the PE1 import host's */
    if (!pe1 || !pe1->pe) { snprintf(why, n, "the game gave no Parasite Eve data to build with"); return -1; }
    PeSkinOut f;
    PeSkinFitOptions opt = {.proportions = !!(flags & PE_WARDROBE_PACK_OWN_PROPORTIONS),
                            .bind = !!(flags & PE_WARDROBE_PACK_BIND_JOINTS)};
    if (flags & PE_WARDROBE_PACK_FIT_WIDTH) {                  /* how wide: loose, or PE_COSTUME_WIDTH */
        const char *setting = getenv(PE_SKIN_WIDTH_ENV);
        if (pe_skin_width_setting(setting, &opt.width, &opt.clearance)) {
            snprintf(why, n, "%s=%s: use tight, loose, off or a percentage", PE_SKIN_WIDTH_ENV, setting);
            return -1;
        }
    }
    int rc = pe_skin_build_with(pe1->pe, (const PeImpModel *)model, (const PeImpRig *)rig, pe1->normals,
                                flags ? &opt : NULL, ctx->progress, &f, why, n);
    if (rc) return -1;
    if (log && logn) {
        int u = snprintf(log, logn, "%d vertices, %d texture groups, %d room animations; limbs stretched at most %.2fx",
                         f.vertices, f.groups, f.room_rows, exp(f.stretch));
        if (f.bound && u > 0 && (size_t)u < logn) u += snprintf(log + u, logn - (size_t)u, "; %d vertices bound across joints", f.bound);
        if (opt.width && u > 0 && (size_t)u < logn)
            snprintf(log + u, logn - (size_t)u, "; parts at most %.0f%% wider than Aya's, narrowed to at least %.2f of their width",
                     100 * (opt.clearance - 1), f.narrowest);
    }
    rc = pe_skin_write(&f, folder, why, n);
    pe_skin_files_free(&f);
    return rc;
}

static int pe1_pack_and_write(const void *build_ctx, const void *model, const void *rig,
                              const char *folder, char *log, size_t logn, char *why, size_t n) {
    return pe1_pack_and_write_with(build_ctx, model, rig, 0, folder, log, logn, why, n);
}

void pe1_skin_packer_register(void) {
    static const PeWardrobeSkinPacker k_pe1_packer = { "pe1", 1, pe1_pack_and_write, pe1_pack_and_write_with };
    pe_wardrobe_packer_register(&k_pe1_packer);
}
