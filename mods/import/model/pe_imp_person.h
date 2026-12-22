#ifndef PE_IMP_PERSON_H
#define PE_IMP_PERSON_H
/* A custom model of a person made into the Model every costume is built from (pe_imp.h): the skeleton
 * the readers of the PlayStation games use (15 bones: pe_imp_fit.h), one rigid part per bone, standing,
 * facing as they face, 8-bit texture. From there the fit layer and each game's costume builder treat
 * it as any other character, so nothing here knows which game that is.
 *
 * What a person needs: hips, a head, and two arms and two legs of three joints each. They are found by
 * name (pe_imp_bones.h), else by where they are (pe_imp_recognise.h). Any other joint (fingers, toes, a
 * spine, hair, a skirt) goes with the nearest of these above it. */
#include "pe_imp.h"
#include "pe_imp_atlas.h"
#include "pe_imp_mesh.h"
#include "pe_imp_rig.h"

typedef struct {
    double height;                               /* the skeleton's, ankle to neck, in the Model; 0: 1800 */
    PeImpAtlasOptions atlas;
} PeImpPersonOptions;

typedef struct {
    int by_name;                                 /* 1: joints found by name, 0: by place */
    uint32_t joints, faces, loose_tris;          /* loose_tris: left out (PeImpMesh) */
    uint32_t pieces;
    double texture_scale;                        /* PeImpAtlas.scale */
} PeImpPersonInfo;

/* 0, or -1 with the reason, in words for the model's maker. opt and info may be NULL. */
int pe_imp_person_build(const PeImpMesh *m, const PeImpPersonOptions *opt, PeImpModel *out, PeImpPersonInfo *info,
                        char *why, size_t n);

/* The rig all such Models share, for pe_imp_add_rig. NULL if it could not be made. */
const PeImpRig *pe_imp_person_rig(void);

#endif
