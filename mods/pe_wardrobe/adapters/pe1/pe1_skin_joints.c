/* Vertices bound across joints (pe1_skin_fit.h, PeSkinFitOptions.bind). */
#include "pe1_skin_fit.h"

/* ---- stage 5: vertices bound across joints ---- */
#define BIND_BAND 0.15      /* share of the parent segment: a part's end this close before a joint goes past it */

/* The nearest bone above `b` that is drawn. Her hidden ones (the hips' own, 21 and 25) have a dummy vertex
 * each, but the game never places a hidden part's vertices. */
static int mesh_ancestor(const PeImpMd *md, const int *parent, int b) {
    int q = parent[b];
    for (int guard = 0; q >= 0 && guard < PE_IMP_PARTS_MAX; guard++, q = parent[q])
        if (md->ptab[q].vc > 0 && md->ptab[q].vis == 1) return q;
    return -1;
}

static void unit_from(const double *from, const double *to, double *o) {
    V3 d;
    vsub(to, from, d);
    vunit(d, o);
}

static double dist3(const double *a, const double *b) { V3 d; vsub(b, a, d); return vnorm(d); }

/* The joints of Aya's skeleton as it stands (after pe1_fit_own_lengths), per limb: the shoulder or hip keeps
 * the limb's top on the body; the elbow or knee binds both ways; the wrist or ankle takes the
 * forearm's or shin's end onto the hand or foot. A plane sits at the child's joint, its normal
 * halfway between the two bones' directions (the limb's own direction at the shoulder, hip, wrist
 * and ankle). The waist is left as it is. */
int pe1_fit_bind_joints(const Aya *a, Fit *fit) {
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
        /* one cut for both sides of the knee: with two, a thigh's end and the shin's start, lying
         * together between them, would go to opposite bones and part at a bend */
        const double knee = BIND_BAND * (lu > lm ? lu : lm);
        V3 du, dm, sum;
        unit_from(a->pos[up], a->pos[mid], du), unit_from(a->pos[mid], a->pos[end], dm);
        BindJoint *b;
        if (body >= 0) {                                  /* shoulder, hip */
            b = &fit->joint[fit->njoints++];
            *b = (BindJoint){.a = body, .c = up, .to_a = 1, .back = BIND_BAND * lu};
            memcpy(b->j, a->pos[up], sizeof b->j), memcpy(b->n, du, sizeof b->n);
        }
        b = &fit->joint[fit->njoints++];                  /* elbow, knee */
        *b = (BindJoint){.a = up, .c = mid, .to_c = 1, .to_a = 1, .band = knee, .back = -knee};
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
int pe1_fit_corner_bone(const Fit *fit, const Placed *pl, const int16_t *v) {
    if (!fit->bind) return pl->bone;
    V3 w, d;
    pe1_fit_vertex_raw(fit, pl, v, w);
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
