#ifndef PE_PE1_SKIN_FIT_H
#define PE_PE1_SKIN_FIT_H
/* The stages that fit a source model onto Aya's skeleton, shared by their files and the packer
 * (pe1_skin_packer.c) that runs them and writes the result. Private to this adapter: the importer
 * sees only pe_skin_build.h.
 *
 *   pe1_skin_place.c    the rigid fit: turn, scale, and each part over the Aya bone it matches
 *   pe1_skin_limbs.c    PeSkinFitOptions.proportions: the costume's bone lengths, and Aya's animations
 *                       solved again for its arms and legs
 *   pe1_skin_joints.c   PeSkinFitOptions.bind: the vertices past a joint, on the bone beyond it
 *   pe1_skin_width.c    PeSkinFitOptions.width: parts sized across to Aya's
 *
 * Each stage reads the Aya and Fit the ones before it filled, and knows her bones only by joint
 * (pe1_bone). A new stage is a file here, its option in PeSkinFitOptions and its call in
 * pe_skin_build_with. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../../pe_skin_build.h"

#define IDLE_ROW 0x15
#define WALK_ROW 0x16
#define MAXP PE_IMP_PARTS_MAX

/* Aya's bone for a joint (PE_JOINT_...). */
static inline int pe1_bone(int joint) { return g_pe1_skeleton.bone[joint]; }

/* Her limbs by joint: the left and right legs, then the arms, each an upper bone, a lower one and the
 * end (foot or hand). A lower bone's or end's tz is the length of the bone above it. */
enum { LIMB_LEG, LIMB_ARM = 2, LIMBS = 4 };
enum { LIMB_UPPER, LIMB_LOWER, LIMB_END };
static inline int pe1_limb_bone(int limb, int which) {
    static const int joint[LIMBS][3] = {{PE_JOINT_THIGH_L, PE_JOINT_SHIN_L, PE_JOINT_FOOT_L},
                                        {PE_JOINT_THIGH_R, PE_JOINT_SHIN_R, PE_JOINT_FOOT_R},
                                        {PE_JOINT_UPPER_ARM_L, PE_JOINT_FOREARM_L, PE_JOINT_HAND_L},
                                        {PE_JOINT_UPPER_ARM_R, PE_JOINT_FOREARM_R, PE_JOINT_HAND_R}};
    return pe1_bone(joint[limb][which]);
}
enum { LEG_THIGH = LIMB_UPPER, LEG_SHIN = LIMB_LOWER, LEG_FOOT = LIMB_END };
static inline int pe1_leg_bone(int side, int which) { return pe1_limb_bone(LIMB_LEG + side, which); }

typedef double V3[3];

/* ---- vector helpers, as build_re2_skin.py ---- */
static inline void vadd(const double *a, const double *b, double *o) { V3 r = {a[0] + b[0], a[1] + b[1], a[2] + b[2]}; memcpy(o, r, sizeof r); }
static inline void vsub(const double *a, const double *b, double *o) { V3 r = {a[0] - b[0], a[1] - b[1], a[2] - b[2]}; memcpy(o, r, sizeof r); }
static inline void vmul(const double *a, double k, double *o) { V3 r = {a[0] * k, a[1] * k, a[2] * k}; memcpy(o, r, sizeof r); }
static inline double vdot(const double *a, const double *b) { return ((0.0 + a[0] * b[0]) + a[1] * b[1]) + a[2] * b[2]; }
static inline void vcross(const double *a, const double *b, double *o) {
    V3 r = {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
    memcpy(o, r, sizeof r);
}
static inline double vnorm(const double *a) { return sqrt(vdot(a, a)); }
static inline void vunit(const double *a, double *o) { double n = vnorm(a); if (n == 0) n = 1.0; V3 r = {a[0] / n, a[1] / n, a[2] / n}; memcpy(o, r, sizeof r); }
static inline void vflat(const double *a, double *o) { V3 r = {a[0], 0, a[2]}; memcpy(o, r, sizeof r); }
static inline double heading(const double *v) { return atan2(v[2], v[0]); }
static inline void yaw(double a, PeM3 o) { double c = cos(a), s = sin(a); PeM3 r = {{c, 0, -s}, {0, 1, 0}, {s, 0, c}}; memcpy(o, r, sizeof r); }
static inline void cols3(const double *a, const double *b, const double *c, PeM3 o) {
    for (int i = 0; i < 3; i++) o[i][0] = a[i], o[i][1] = b[i], o[i][2] = c[i];
}
static inline void about(const double *axis, double a, PeM3 o) {
    V3 u;
    vunit(axis, u);
    double x = u[0], y = u[1], z = u[2], c = cos(a), s = sin(a), t = 1 - cos(a);
    PeM3 r = {{t * x * x + c, t * x * y - s * z, t * x * z + s * y},
              {t * x * y + s * z, t * y * y + c, t * y * z - s * x},
              {t * x * z - s * y, t * y * z + s * x, t * z * z + c}};
    memcpy(o, r, sizeof r);
}
static inline void rot_between(const double *a0, const double *b0, PeM3 o) {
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
    double limb[LIMBS][2];       /* her own limbs' upper and lower lengths, for pe1_fit_solve_limb */
    int own;                     /* the costume keeps its own proportions */
    int own_limbs;               /* pe1_fit_own_lengths changed them: her rows are solved onto the new ones */
} Aya;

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

typedef struct { int part; int16_t v[3]; } WornVert;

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
    WornVert *worn;              /* vertices of pieces worn on the body (worn_pieces): width sizing leaves them */
    int nworn;
} Fit;

/* ---- pe1_skin_place.c ---- */
/* Aya in her idle pose, on her skeleton as it stands (its lengths may be the costume's). */
void pe1_fit_pose_aya(Aya *a);
/* A rig segment's end on the source model. */
void pe1_fit_source_point(const PeImpModel *m, const PeImpSeg *p, double *o);
/* Aya's upper arms, forearms, thighs and shins: the segments a costume's proportions change. */
int pe1_fit_limb_segment(int bone);
/* How the model turns and scales onto her (Fit.G, scale, swap). -1: nothing says which way it faces. */
int pe1_fit_frames(const PeImpModel *m, const Aya *a, const PeImpRig *rig, Fit *fit);
/* Each part over its bone (Fit.part, side, rig, stretch); the legs' slimming in log. -1: failed. */
int pe1_fit_place(const PeImpModel *m, const Aya *a, const PeImpRig *rig, Fit *fit, char *log, size_t logn);
/* A source vertex (in its bone's frame) in Aya's world: before width sizing, and with it. */
void pe1_fit_vertex_raw(const Fit *fit, const Placed *pl, const int16_t *vv, double *o);
void pe1_fit_vertex(const Fit *fit, const Placed *pl, const int16_t *vv, double *o);
void pe1_fit_normal(const Fit *fit, const Placed *pl, const int16_t *nn, double *o);

/* ---- pe1_skin_limbs.c ---- */
/* The costume's own limb lengths written into Aya's skeleton (a->md), and her idle pose on it; after
 * pe1_fit_frames, which then runs again. Sets a->own_limbs when her limbs' lengths changed. */
void pe1_fit_own_lengths(const PeImpModel *m, Aya *a, const PeImpRig *rig, const Fit *fit, const PeSkinFitOptions *o,
                         char *log, size_t logn);
/* One frame's angles (ang, by Aya's parts, in steps of `unit`) for one limb of md's lengths, where
 * `made` (upper, lower) are the lengths the frame was made for. The foot or hand goes to `at` (world),
 * or with NULL to where the limb it was made for puts it, and is turned as `turn` (world), or with
 * NULL as it was. */
void pe1_fit_solve_limb(const PeImpMd *md, int limb, const double made[2], const int tr[3], int unit, int (*ang)[3],
                        const double *at, const double (*turn)[3]);
/* All four, with no `at` or `turn`. */
void pe1_fit_solve_limbs(const PeImpMd *md, const double made[LIMBS][2], const int tr[3], int unit, int (*ang)[3]);
/* One of her rows with its limbs solved for md, every other channel kept byte for byte. -1: failed. */
int pe1_fit_limbs_row(const PeImpBuf *in, const PeImpMd *md, const double made[LIMBS][2], PeImpBuf *out);

/* ---- pe1_skin_joints.c ---- */
/* The planes vertices cross to another bone at (Fit.joint). -1: her bone tree can't be read. */
int pe1_fit_bind_joints(const Aya *a, Fit *fit);
/* The Aya bone a corner of placed part `pl` goes on. */
int pe1_fit_corner_bone(const Fit *fit, const Placed *pl, const int16_t *v);

/* ---- pe1_skin_width.c ---- */
/* How far each bone's parts are narrowed (Fit.wf, worn). The narrowest factor, or -1 out of memory. */
double pe1_fit_width(const PeImpModel *m, const Aya *a, Fit *fit, double clearance);
/* Whether a vertex of a part is on a piece worn on the body, which keeps its size. */
int pe1_fit_is_worn(const Fit *fit, int part, const int16_t *v);

#endif
