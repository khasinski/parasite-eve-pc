/* The costume check: see pe1_fit_check.h. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pe1_fit_check.h"

const Pe1FitLimits g_pe1_fit_limits = {0.02, 0.05, 0.015, 0.04, 0.03, 0.08};

#define BAND 0.35            /* a part's vertices this close to its joint (share of its reach) */
#define HANDS_MEET 0.15      /* Aya's hands this close (share of height) count as meeting */
#define ROW_FRAMES_MAX 256

typedef struct {
    double (*w)[3];
    uint8_t *valid;
    PeM3 rot[PE_IMP_PARTS_MAX];
    double pos[PE_IMP_PARTS_MAX][3];
    uint8_t has[PE_IMP_PARTS_MAX];
} Posed;

static int posed_alloc(Posed *p, const PeImpMd *md) {
    memset(p, 0, sizeof *p);
    p->w = calloc((size_t)md->verts + 1, sizeof *p->w);
    p->valid = calloc((size_t)md->verts + 1, 1);
    return p->w && p->valid ? 0 : -1;
}
static void posed_free(Posed *p) { free(p->w), free(p->valid); }

static void pose(const PeImpMd *md, const PeImpFrame *f, Posed *p) {
    pe_imp_pose_mats(md, f->tr, (const int (*)[3])f->ang, f->n, p->rot, p->pos, p->has);
    pe_imp_pose(md, f->tr, (const int (*)[3])f->ang, f->n, p->w, p->valid);
}

static double dist(const double *a, const double *b) {
    const double x = a[0] - b[0], y = a[1] - b[1], z = a[2] - b[2];
    return sqrt(x * x + y * y + z * z);
}

static int has_verts(const PeImpMd *md, int part) { return part >= 0 && part < md->parts && md->ptab[part].vc > 0; }

/* The nearest ancestor of `part` that has vertices, or -1. */
static int mesh_parent(const PeImpMd *md, const int *parent, int part) {
    int q = parent[part];
    for (int guard = 0; q >= 0 && guard < PE_IMP_PARTS_MAX; guard++, q = parent[q])
        if (has_verts(md, q)) return q;
    return -1;
}

static int in_part(const PeImpPtab *t, int v) { return v >= t->vs && v < t->vs + t->vc; }

/* Marks q's surface: q's vertices, and every corner of a face with a corner on q (a face across a
 * joint stretches as it bends, so what it reaches is joined to q). */
static void mark_surface(const PeImpMd *md, int q, uint8_t *mark) {
    const PeImpPtab *t = &md->ptab[q];
    memset(mark, 0, (size_t)md->verts + 1);
    for (int v = t->vs; v < t->vs + t->vc && v < md->verts; v++) mark[v] = 1;
    for (int i = 0; i < md->pk[0] + md->pk[1] && i < md->nd; i++) {
        const int corners = i < md->pk[0] ? 4 : 3;
        int on = 0;
        for (int k = 0; k < corners; k++) on |= in_part(t, md->D[i].idx[k]);
        if (on)
            for (int k = 0; k < corners; k++) if (md->D[i].idx[k] < md->verts) mark[md->D[i].idx[k]] = 1;
    }
}

/* How far part p's vertices near its joint are from part q's surface (mark_surface): the farthest
 * of the band's nearest distances. -1 when there is nothing to measure. */
static double joint_gap(const PeImpMd *md, const Posed *ps, int p, int q) {
    const PeImpPtab *a = &md->ptab[p];
    const double *j = ps->pos[p];
    double reach = 0, worst = -1;
    if (!ps->has[p]) return -1;
    uint8_t *mark = malloc((size_t)md->verts + 1);
    if (!mark) return -1;
    mark_surface(md, q, mark);
    for (int i = a->vs; i < a->vs + a->vc && i < md->verts; i++)
        if (ps->valid[i]) { const double d = dist(ps->w[i], j); if (d > reach) reach = d; }
    if (reach <= 0) { free(mark); return -1; }
    for (int i = a->vs; i < a->vs + a->vc && i < md->verts; i++) {
        if (!ps->valid[i] || dist(ps->w[i], j) > BAND * reach) continue;
        double best = -1;
        for (int k = 0; k < md->verts; k++) {
            if (!mark[k] || !ps->valid[k]) continue;
            const double d = dist(ps->w[i], ps->w[k]);
            if (best < 0 || d < best) best = d;
        }
        if (best > worst) worst = best;
    }
    free(mark);
    return worst;
}

/* The lowest point (y grows down) of a part's vertices; 0 with *ok = 0 when it has none. */
static double sole(const PeImpMd *md, const Posed *ps, int part, int *ok) {
    double y = 0;
    *ok = 0;
    if (!has_verts(md, part)) return 0;
    for (int i = md->ptab[part].vs; i < md->ptab[part].vs + md->ptab[part].vc && i < md->verts; i++)
        if (ps->valid[i] && (!*ok || ps->w[i][1] > y)) y = ps->w[i][1], *ok = 1;
    return y;
}

static double height_of(const PeImpMd *md, const Posed *ps) {
    double lo = 0, hi = 0;
    int first = 1;
    for (int i = 0; i < md->verts; i++) {
        if (!ps->valid[i]) continue;
        if (first || ps->w[i][1] < lo) lo = ps->w[i][1];
        if (first || ps->w[i][1] > hi) hi = ps->w[i][1];
        first = 0;
    }
    return hi - lo;
}

/* A part's extent across its bone (its own frame's x and y; the bone runs along z): lo, hi per axis. */
static int across(const PeImpMd *md, int part, int lo[2], int hi[2]) {
    const PeImpPtab *t = &md->ptab[part];
    if (!t->vc) return -1;
    for (int i = t->vs; i < t->vs + t->vc && i < md->verts; i++)
        for (int k = 0; k < 2; k++) {
            if (i == t->vs || md->V[i][k] < lo[k]) lo[k] = md->V[i][k];
            if (i == t->vs || md->V[i][k] > hi[k]) hi[k] = md->V[i][k];
        }
    return 0;
}

/* The bones measured across: the body and the limbs (not the head, hands or feet, which are the
 * costume's own look). */
static int body_or_limb(int part) {
    static const int joints[] = {PE_JOINT_CHEST, PE_JOINT_HIPS, PE_JOINT_UPPER_ARM_L, PE_JOINT_FOREARM_L, PE_JOINT_UPPER_ARM_R,
                                 PE_JOINT_FOREARM_R, PE_JOINT_THIGH_L, PE_JOINT_SHIN_L, PE_JOINT_THIGH_R, PE_JOINT_SHIN_R};
    for (size_t i = 0; i < sizeof joints / sizeof joints[0]; i++)
        if (g_pe1_skeleton.bone[joints[i]] == part) return 1;
    return 0;
}

static int grade(double v, double warn, double refuse) { return v > refuse ? PE1_FIT_REFUSE : v > warn ? PE1_FIT_WARN : PE1_FIT_PASS; }

int pe1_fit_measure(const PeImpMd *aya, const PeImpMd *skin, const Pe1FitPose *poses, int nposes,
                    const Pe1FitLimits *limits, Pe1FitCheck *out, char *err, size_t n) {
    const Pe1FitLimits *lim = limits ? limits : &g_pe1_fit_limits;
    const int foot[2] = {g_pe1_skeleton.bone[PE_JOINT_FOOT_L], g_pe1_skeleton.bone[PE_JOINT_FOOT_R]};
    const int hand[2] = {g_pe1_skeleton.bone[PE_JOINT_HAND_L], g_pe1_skeleton.bone[PE_JOINT_HAND_R]};
    int par_a[PE_IMP_PARTS_MAX], par_s[PE_IMP_PARTS_MAX];
    double idle_a[PE_IMP_PARTS_MAX], idle_s[PE_IMP_PARTS_MAX];
    Posed pa, ps;
    memset(out, 0, sizeof *out);
    out->gap_part = out->gap_row = out->feet_row = out->hands_row = -1;
    if (nposes < 1 || !poses[0].aya || !poses[0].skin) { snprintf(err, n, "no idle frame to measure from"); return -1; }
    if (aya->parts != skin->parts) { snprintf(err, n, "the costume has %d parts, Aya %d", skin->parts, aya->parts); return -1; }
    if (pe_imp_parents(aya, par_a) || pe_imp_parents(skin, par_s)) { snprintf(err, n, "a model's bone tree is unreadable"); return -1; }
    if (posed_alloc(&pa, aya) || posed_alloc(&ps, skin)) { posed_free(&pa), posed_free(&ps); snprintf(err, n, "out of memory"); return -1; }

    pose(aya, poses[0].aya, &pa), pose(skin, poses[0].skin, &ps);
    out->height = height_of(aya, &pa);
    if (out->height <= 0) { posed_free(&pa), posed_free(&ps); snprintf(err, n, "Aya's idle pose has no height"); return -1; }
    out->width_part = -1;
    for (int p = 0; p < skin->parts; p++) {
        int la[2], ha[2], ls[2], hs[2];
        if (!body_or_limb(p) || across(aya, p, la, ha) || across(skin, p, ls, hs)) continue;
        for (int k = 0; k < 2; k++) {
            const double side = ((hs[k] - ls[k]) - (ha[k] - la[k])) / 2.0 / out->height;
            if (side > out->width) out->width = side, out->width_part = p;
        }
    }
    for (int p = 0; p < skin->parts; p++) {
        const int qs = has_verts(skin, p) ? mesh_parent(skin, par_s, p) : -1;
        const int qa = has_verts(aya, p) ? mesh_parent(aya, par_a, p) : -1;
        idle_s[p] = qs >= 0 ? joint_gap(skin, &ps, p, qs) : -1;
        idle_a[p] = qa >= 0 ? joint_gap(aya, &pa, p, qa) : -1;
    }

    for (int k = 0; k < nposes; k++) {
        const Pe1FitPose *po = &poses[k];
        if (k) pose(aya, po->aya, &pa), pose(skin, po->skin, &ps);
        out->poses++;
        for (int p = 0; p < skin->parts; p++) {
            if (idle_s[p] < 0) continue;
            const double gs = joint_gap(skin, &ps, p, mesh_parent(skin, par_s, p));
            double grow_a = 0;
            if (idle_a[p] >= 0) {
                const double ga = joint_gap(aya, &pa, p, mesh_parent(aya, par_a, p));
                if (ga >= 0) grow_a = ga - idle_a[p];
            }
            if (gs < 0) continue;
            const double excess = ((gs - idle_s[p]) - grow_a) / out->height;
            if (excess > out->gap) out->gap = excess, out->gap_part = p, out->gap_row = po->row, out->gap_frame = po->frame;
        }
        for (int s = 0; s < 2; s++) {
            int oka, oks;
            const double ya = sole(aya, &pa, foot[s], &oka), ys = sole(skin, &ps, foot[s], &oks);
            if (!oka || !oks) continue;
            const double off = fabs(ys - ya) / out->height;
            if (off > out->feet) out->feet = off, out->feet_row = po->row, out->feet_frame = po->frame;
        }
        if (pa.has[hand[0]] && pa.has[hand[1]] && ps.has[hand[0]] && ps.has[hand[1]]) {
            const double da = dist(pa.pos[hand[0]], pa.pos[hand[1]]);
            if (da < HANDS_MEET * out->height) {
                const double off = fabs(dist(ps.pos[hand[0]], ps.pos[hand[1]]) - da) / out->height;
                if (off > out->hands) out->hands = off, out->hands_row = po->row, out->hands_frame = po->frame;
            }
        }
    }
    posed_free(&pa), posed_free(&ps);

    const int vg = grade(out->gap, lim->gap_warn, lim->gap_refuse), vf = grade(out->feet, lim->feet_warn, lim->feet_refuse),
              vh = grade(out->hands, lim->hands_warn, lim->hands_refuse);
    out->verdict = vg > vf ? vg : vf;
    if (vh > out->verdict) out->verdict = vh;
    size_t used = 0;
    out->why[0] = 0;
    if (vg) used += (size_t)snprintf(out->why + used, sizeof out->why - used, "a joint below part %d opens %.1f%% of her height more than Aya's (row 0x%02X frame %d)",
                                     out->gap_part, 100 * out->gap, out->gap_row, out->gap_frame);
    if (vf && used < sizeof out->why) used += (size_t)snprintf(out->why + used, sizeof out->why - used, "%sa sole sits %.1f%% of her height off Aya's (row 0x%02X frame %d)",
                                     used ? "; " : "", 100 * out->feet, out->feet_row, out->feet_frame);
    if (vh && used < sizeof out->why) snprintf(out->why + used, sizeof out->why - used, "%sthe hands sit %.1f%% of her height off Aya's where hers meet (row 0x%02X frame %d)",
                                     used ? "; " : "", 100 * out->hands, out->hands_row, out->hands_frame);
    return 0;
}

/* ---- on the bundles ---- */
static int first_model(const PeImpBuf *blob, uint32_t *off) {
    PeImpRec *r = NULL;
    const int k = pe_imp_records(blob, 0x0C, &r);
    if (k < 1) { free(r); return -1; }
    *off = r[0].off;
    free(r);
    return 0;
}

static int rows_of(const PeImpBuf *blob, int row_of[256]) {
    PeImpRec *r = NULL;
    const int k = pe_imp_records(blob, 0x10, &r);
    for (int i = 0; i < 256; i++) row_of[i] = -1;
    if (k < 0) return -1;
    for (int i = 0; i < k; i++) row_of[r[i].slot] = (int)r[i].off;   /* the last wins, as the game's table */
    free(r);
    return 0;
}

int pe1_fit_check(const PeImpBuf *aya_bundle, const PeImpBuf *skin_bundle, int step, const Pe1FitLimits *limits,
                  Pe1FitCheck *out, char *err, size_t n) {
    enum { IDLE_ROW = 0x15 };
    PeImpMd aya = {0}, skin = {0};
    uint32_t ao, so;
    int rows_a[256], rows_s[256], cap = 64, np = 0, rc = -1;
    PeImpFrame *fa = NULL, *fs = NULL;
    Pe1FitPose *po = NULL;
    if (step <= 0) step = 8;
    if (first_model(aya_bundle, &ao) || pe_imp_md_decode(aya_bundle, ao, &aya)) { snprintf(err, n, "Aya's model is unreadable"); goto done; }
    if (first_model(skin_bundle, &so) || pe_imp_md_decode(skin_bundle, so, &skin)) { snprintf(err, n, "the costume's model is unreadable"); goto done; }
    if (rows_of(aya_bundle, rows_a) || rows_of(skin_bundle, rows_s)) { snprintf(err, n, "an animation table is unreadable"); goto done; }
    if (rows_a[IDLE_ROW] < 0 || rows_s[IDLE_ROW] < 0) { snprintf(err, n, "no idle animation (row 0x15)"); goto done; }
    fa = malloc((size_t)cap * sizeof *fa), fs = malloc((size_t)cap * sizeof *fs), po = malloc((size_t)cap * sizeof *po);
    if (!fa || !fs || !po) { snprintf(err, n, "out of memory"); goto done; }
    /* the idle frame first, then every shared row */
    for (int pass = 0; pass < 2; pass++)
        for (int row = 0; row < 256; row++) {
            if (rows_a[row] < 0 || rows_s[row] < 0) continue;
            if ((pass == 0) != (row == IDLE_ROW)) continue;
            const uint32_t oa = (uint32_t)rows_a[row], os = (uint32_t)rows_s[row];
            if (oa + 3 > aya_bundle->n || os + 3 > skin_bundle->n) continue;
            int frames = aya_bundle->b[oa + 2] < skin_bundle->b[os + 2] ? aya_bundle->b[oa + 2] : skin_bundle->b[os + 2];
            if (frames > ROW_FRAMES_MAX) frames = ROW_FRAMES_MAX;
            if (pass == 0 || frames < 1) frames = 1;
            for (int f = 0; f < frames; f += step) {
                if (np == cap) {
                    cap *= 2;
                    PeImpFrame *ga = realloc(fa, (size_t)cap * sizeof *fa), *gs = realloc(fs, (size_t)cap * sizeof *fs);
                    Pe1FitPose *gp = realloc(po, (size_t)cap * sizeof *po);
                    if (ga) fa = ga;
                    if (gs) fs = gs;
                    if (gp) po = gp;
                    if (!ga || !gs || !gp) { snprintf(err, n, "out of memory"); goto done; }
                }
                if (pe_imp_anim_frame(aya_bundle, oa, f, &fa[np]) || pe_imp_anim_frame(skin_bundle, os, f, &fs[np])) break;
                po[np].row = row, po[np].frame = f;
                np++;
            }
        }
    for (int i = 0; i < np; i++) po[i].aya = &fa[i], po[i].skin = &fs[i];
    rc = pe1_fit_measure(&aya, &skin, po, np, limits, out, err, n);
done:
    pe_imp_md_free(&aya), pe_imp_md_free(&skin);
    free(fa), free(fs), free(po);
    return rc;
}
