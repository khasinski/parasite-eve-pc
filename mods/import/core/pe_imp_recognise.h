#ifndef PE_IMP_RECOGNISE_H
#define PE_IMP_RECOGNISE_H
/* Skeleton recognition (the general costume import, stage 2): which of a model's bones is each of
 * a person's joints (pe_imp_rig.h's PE_JOINT_*), found from the bone tree and where the bones and
 * the mesh sit, with no table written for the game. Then the rig the rigid fit needs, made from
 * those joints: on the canonical 15-bone tree the readers of RE1-3, Dino Crisis, FF7 and FF8 use,
 * it is the same rig their hand-written tables give.
 *
 * Game-neutral: no host's bones appear here. Y grows down (as every PS1 source). */
#include <stddef.h>

#include "pe_imp.h"
#include "pe_imp_rig.h"

#define PE_IMP_BODY_BONES 64

/* What recognition reads: the tree, where each bone sits, and how much mesh it carries. */
typedef struct {
    int bones;
    int parent[PE_IMP_BODY_BONES];         /* -1: a root */
    double pos[PE_IMP_BODY_BONES][3];      /* the bone's position in the model's rest (or idle) pose */
    int verts[PE_IMP_BODY_BONES];          /* mesh corners the bone carries */
    double top[PE_IMP_BODY_BONES];         /* the highest (least y) of them */
    double lo[3], hi[3];                   /* the mesh's bounds, without markers (bones with under 3 corners) */
} PeImpBody;

/* A PeImpModel's body: rigid parts (part i follows bone i). -1 with the reason (skinned, too many
 * bones, parts not one per bone). */
int pe_imp_body_of_model(const PeImpModel *m, PeImpBody *out, char *why, size_t n);

typedef struct {
    int bone[PE_JOINTS];                   /* the model's bone for each joint; NECK may equal HEAD */
    int side;                              /* +1 or -1: the x side the _L joints are on */
} PeImpJoints;

/* 1: a person, joints found. 0: not one, the reason in why (lying down, no two legs, ...). */
int pe_imp_recognise(const PeImpBody *b, PeImpJoints *out, char *why, size_t n);

/* The rig for the rigid fit (pe_imp_rig.h): every bone a part, moving with its joint or, for the
 * rest (fingers, a spine, a root above the hips), with its nearest recognised ancestor. Generic
 * where the hand rigs carry a game's own fix (hip_ring, hip_lift, bury_lids). -1 if the model has
 * more bones than a rig holds. */
int pe_imp_rig_from_joints(const PeImpBody *b, const PeImpJoints *j, const char *name, PeImpRig *out,
                           char *why, size_t n);

#endif
