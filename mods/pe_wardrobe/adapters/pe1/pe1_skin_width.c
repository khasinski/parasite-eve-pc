/* Parts sized across to Aya's (pe1_skin_fit.h, PeSkinFitOptions.width). */
#include "pe1_skin_fit.h"

/* ---- stage 6: parts sized across to Aya's ---- */
#define WIDTH_MIN 0.6

static int width_bone(int bone) {
    return pe1_fit_limb_segment(bone) || bone == pe1_bone(PE_JOINT_CHEST) || bone == pe1_bone(PE_JOINT_HIPS);
}

#define WORN_REACH 4.0      /* a loose piece this many of Aya's half widths from her middle is worn, not body */

/* On the chest and hips, the pieces of mesh worn on the body rather than part of it: a halo, wings, a
 * standing cape. A piece is the faces of one part sharing corners; the bone's largest is its body, and
 * another reaching past WORN_REACH is worn. Those neither set how far the body is narrowed nor are
 * narrowed with it (FF8 Edea's halo, six times Aya's chest, would squash both). */
static int worn_pieces(const PeImpModel *m, const Aya *a, Fit *fit, const double (*alo)[3], const double (*ahi)[3], const uint8_t *has_a) {
    const int torso[2] = {pe1_bone(PE_JOINT_CHEST), pe1_bone(PE_JOINT_HIPS)};
    typedef struct { const PeImpFace *f; int part, corners, piece; } PieceFace;
    for (int t = 0; t < 2; t++) {
        const int b = torso[t];
        size_t cap = 0;
        int n = 0, body = 0, most = 0;
        if (b < 0 || b >= MAXP || !has_a[b]) continue;
        for (int p = 0; p < fit->rig->parts; p++)
            if (fit->part[p].bone == b && !fit->part[p].feet) cap += (size_t)m->part[p].tris + m->part[p].quads;
        if (!cap) continue;
        PieceFace *fs = malloc(cap * sizeof *fs);
        int *stack = malloc(cap * sizeof *stack);
        if (!fs || !stack) { free(fs), free(stack); return -1; }
        for (int p = 0; p < fit->rig->parts; p++) {
            if (fit->part[p].bone != b || fit->part[p].feet) continue;
            for (uint32_t i = 0; i < m->part[p].tris; i++) fs[n++] = (PieceFace){&m->part[p].tri[i], p, 3, -1};
            for (uint32_t i = 0; i < m->part[p].quads; i++) fs[n++] = (PieceFace){&m->part[p].quad[i], p, 4, -1};
        }
        for (int i = 0; i < n; i++) {                          /* each piece is named by its first face */
            int top = 0, size = 0;
            if (fs[i].piece >= 0) continue;
            fs[i].piece = i, stack[top++] = i;
            while (top) {
                const PieceFace *x = &fs[stack[--top]];
                size++;
                for (int k = 0; k < n; k++) {
                    int on = 0;
                    if (fs[k].piece >= 0 || fs[k].part != x->part) continue;
                    for (int c = 0; c < x->corners && !on; c++)
                        for (int d = 0; d < fs[k].corners && !on; d++) on = !memcmp(x->f->v[c], fs[k].f->v[d], sizeof x->f->v[c]);
                    if (on) fs[k].piece = i, stack[top++] = k;
                }
            }
            if (size > most) most = size, body = i;
        }
        PeM3 Rt;
        pe_imp_transpose(a->rot[b], Rt);
        for (int i = 0; i < n; i++) {
            double far = 0;
            if (fs[i].piece != i || i == body) continue;
            for (int k = i; k < n; k++)
                for (int c = 0; fs[k].piece == i && c < fs[k].corners; c++) {
                    V3 w, d, l;
                    pe1_fit_vertex_raw(fit, &fit->part[fs[k].part], fs[k].f->v[c], w);
                    vsub(w, a->pos[b], d);
                    pe_imp_mv(Rt, d, l);
                    for (int x = 0; x < 2; x++) {
                        const double half = (ahi[b][x] - alo[b][x]) / 2, off = fabs(l[x] - (alo[b][x] + ahi[b][x]) / 2);
                        if (half > 0 && off / half > far) far = off / half;
                    }
                }
            if (far <= WORN_REACH) continue;
            for (int k = i; k < n; k++)
                for (int c = 0; fs[k].piece == i && c < fs[k].corners; c++) {
                    if (pe1_fit_is_worn(fit, fs[k].part, fs[k].f->v[c])) continue;
                    WornVert *g = realloc(fit->worn, (size_t)(fit->nworn + 1) * sizeof *g);
                    if (!g) { free(fs), free(stack); return -1; }
                    fit->worn = g;
                    g[fit->nworn].part = fs[k].part, memcpy(g[fit->nworn++].v, fs[k].f->v[c], sizeof g->v);
                }
        }
        free(fs), free(stack);
    }
    return 0;
}

int pe1_fit_is_worn(const Fit *fit, int part, const int16_t *v) {
    for (int i = 0; i < fit->nworn; i++)
        if (fit->worn[i].part == part && !memcmp(fit->worn[i].v, v, sizeof fit->worn[i].v)) return 1;
    return 0;
}

/* Each body and limb bone's parts, measured across in the bone's frame against Aya's mesh for it
 * (her vertices are stored in that frame), narrowed where wider by more than the clearance. Only
 * vertices within Aya's longitudinal (z) band for that bone (+20% margin) set the width, so long
 * flared coat tails or robes hanging past the torso don't crush the shoulders; nor do pieces worn
 * on the body (worn_pieces). The rigid fit's leg slimming is replaced by this on those bones.
 * Returns the narrowest factor, or -1 out of memory. */
double pe1_fit_width(const PeImpModel *m, const Aya *a, Fit *fit, double clearance) {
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
    if (worn_pieces(m, a, fit, (const double (*)[3])alo, (const double (*)[3])ahi, has_a)) return -1;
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
            if (pe1_fit_is_worn(fit, p, f->v[k])) continue;
            pe1_fit_vertex_raw(fit, pl, f->v[k], w);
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
