#ifndef PE_IMP_RIG_H
#define PE_IMP_RIG_H
/* A rig profile for the rigid fit (skins): how a source game's skeleton sits on a person. Data owned
 * by the source game's mod (pe_src_re2 holds RE2's human rig); the fit itself knows no game.
 * Ported from tools/re2-skin/build_re2_skin.py's PARTS, SWAP, END_PIECES, FEET, TORSO, ...
 *
 * A guest's rig names the person's side by joint (PE_JOINT_*), never by a host's bone numbers. The
 * host says which of its bones each joint is (PeImpSkeleton: PE1's is Aya's), and the fit works on
 * the rig resolved for that host (pe_imp_rig_resolve). Every guest rig fits every host. */
#include <stdint.h>

/* A person's joints, the same for every game. Left and right are the host skeleton's own. */
enum {
    PE_JOINT_CHEST, PE_JOINT_NECK, PE_JOINT_HEAD, PE_JOINT_HIPS,
    PE_JOINT_UPPER_ARM_L, PE_JOINT_FOREARM_L, PE_JOINT_HAND_L,
    PE_JOINT_UPPER_ARM_R, PE_JOINT_FOREARM_R, PE_JOINT_HAND_R,
    PE_JOINT_THIGH_L, PE_JOINT_SHIN_L, PE_JOINT_FOOT_L,
    PE_JOINT_THIGH_R, PE_JOINT_SHIN_R, PE_JOINT_FOOT_R,
    PE_JOINTS
};

/* A host's player skeleton: the bone each joint is (a MESH segment takes that bone's part). */
typedef struct PeImpSkeleton {
    const char *name;                            /* "pe1/aya" */
    int bone[PE_JOINTS];
} PeImpSkeleton;

enum { PE_SEG_BONE, PE_SEG_MID, PE_SEG_MESH };
typedef struct { int kind, a, b; } PeImpSeg;     /* bone a; the midpoint of bones a, b; part a's mesh centre */

#define PE_RIG_PARTS 32
typedef struct PeImpRig {
    const char *name;                            /* "re2/human" */
    int parts;                                   /* source parts fitted: 0 .. parts-1 */
    /* the joint it moves with; the segment in the source and on the person (joints) */
    struct { int bone; PeImpSeg src[2], dst[2]; } part[PE_RIG_PARTS];
    int swap[PE_RIG_PARTS];                      /* left <-> right; -1 = itself */
    int end_piece[PE_RIG_PARTS];                 /* -2 = not an end piece; -1 = stays upright; else the part whose turn it takes */
    uint8_t foot[PE_RIG_PARTS];                  /* set level by their own rules */
    int torso[2];                                /* chest and hips, placed as one piece (-1: none) */
    PeImpSeg torso_src[2], torso_dst[2];         /* torso_dst: joints, as part[].dst */
    int hips_part, hip_ring, hip_lift;           /* hip vertices above hip_ring (y down) are raised hip_lift */
    double slim_min;                             /* legs narrowed to the host's width, at most this much */
    int ref_foot, ref_thigh_l, ref_thigh_r;      /* source foot and thigh bones that set the frame */
    int chest_part, bury_lids;                   /* drop the hips' and chest's hidden lids (RE2) */
    int faces[3];                                /* the way its people face, y down, for one whose ref_foot doesn't
                                                  * point anywhere (no foot of its own); 0, 0, 0: not known */
} PeImpRig;

/* `rig` with its joints made `host`'s bones (part[].bone, part[].dst, torso_dst), for the host's
 * fit. 0, or -1 if the rig names a joint the skeleton has no bone for (-1) or that isn't one. */
int pe_imp_rig_resolve(const PeImpRig *rig, const PeImpSkeleton *host, PeImpRig *out);

/* 1 when every bone and part the rig names is there in a model of `bones` bones and `parts` parts. */
int pe_imp_rig_fits(const PeImpRig *rig, int bones, int parts);

#endif
