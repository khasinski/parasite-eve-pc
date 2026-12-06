#ifndef PE_PE1_AYA_LAYOUT_H
#define PE_PE1_AYA_LAYOUT_H

/* AyaLayout from the bridge's build_skin.py (psxrecomp-decomp-bridge, MIT): a character's
 * skeleton renumbered onto Aya's parts and tree, so the game's animation code, which knows only
 * Aya's 29 parts, can move it. A mapped part whose parent chain does not fit Aya's tree is folded
 * into the nearest mapped part above it (its vertices moved into that part's frame); Aya parts
 * with no character part pass through with no length.
 *
 * Pure functions over parsed models: no disc, no globals. Used by pe1_npc_skin.c for both the
 * start-up check (pe1_aya_layout_fit) and the build (angles per frame, the model). */

#include <stddef.h>
#include <stdint.h>

#include "pe_imp_pe.h"

typedef struct Pe1AyaLayout {
    int n;                         /* Aya's parts */
    int aya_parent[PE_IMP_PARTS_MAX], skin_parent[PE_IMP_PARTS_MAX];   /* -1 None, -2 not a part */
    int32_t aya_tz[PE_IMP_PARTS_MAX];
    int mp[PE_IMP_PARTS_MAX];                  /* skin part -> Aya part (< n), -1 */
    int by_aya[PE_IMP_PARTS_MAX];              /* Aya part -> skin part, -1 */
    int via[PE_IMP_PARTS_MAX][PE_IMP_PARTS_MAX], nvia[PE_IMP_PARTS_MAX];   /* unmapped pieces above a mapped part, nearest first */
    uint8_t passthru[PE_IMP_PARTS_MAX];
    int extras[PE_IMP_PARTS_MAX], nextras, owner[PE_IMP_PARTS_MAX];
    const PeImpMd *aya, *md;       /* what pe1_aya_layout_fit was given: they must outlive the layout */
} Pe1AyaLayout;

/* The character's rest pose, which places folded pieces: its idle row's first frame (nidle
 * angles) and pe_imp_straight_parts(md). Parts past nidle, and straight parts, rest at 0. */
typedef struct Pe1AyaPose {
    const int (*idle)[3];
    int nidle;
    const uint8_t *straight;
} Pe1AyaPose;

/* Fits md (mapped onto aya by mp, semantic_mapping) to Aya's tree. 0, or -1 with the reason. */
int pe1_aya_layout_fit(Pe1AyaLayout *L, const PeImpMd *aya, const PeImpMd *md, const PeImpMap *mp, char *why,
                       size_t why_size);

/* One frame: the character's retargeted angles (skin, by its parts) as angles for Aya's L->n parts.
 * aya_ang (naya of them) fills Aya parts the character lacks. */
void pe1_aya_layout_angles(const Pe1AyaLayout *L, const int (*skin)[3], const int (*aya_ang)[3], int naya,
                           int (*out)[3]);

/* The character's model (raw, rawn bytes from its start) rebuilt on Aya's part table and command
 * list: vertices regrouped per Aya part, folded pieces moved into their owner's frame, joint
 * lengths from the folded chain, placeholder bounds for parts it lacks. 0, or -1 with the reason. */
int pe1_aya_layout_model(const Pe1AyaLayout *L, const Pe1AyaPose *rest, const uint8_t *raw, uint32_t rawn,
                         PeImpBuf *res, char *why, size_t why_size);

#endif
