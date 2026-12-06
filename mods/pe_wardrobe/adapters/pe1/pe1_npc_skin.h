#ifndef PE_PE1_NPC_SKIN_H
#define PE_PE1_NPC_SKIN_H

/* One of Parasite Eve's own characters made into a player skin: the C port of the bridge's
 * tools/pe_assets/build_skin.py `build()` (psxrecomp-decomp-bridge, MIT), kept operation for
 * operation the same so a skin built here has the bytes of one built by the script, from the USA
 * or the Japanese discs:
 *   - the character's model with its texture moved to the player's slot (render_models.relocate,
 *     repack_texture), its parts renumbered to Aya's 29 (AyaLayout), and Aya's movement radius;
 *   - Aya's bundle rows, day rows and the rows rooms install for her (room_player_rows plus the
 *     long dress bundle's, with_bundle_rows), retargeted to the character (retarget_world, the
 *     evening and long dress skeletons from their own models, gown legs damped);
 *   - Aya's texture blob with the character's page and palettes in place.
 * Everything is built in memory; nothing here writes files or touches the game. */

#include <stddef.h>
#include <stdint.h>

#include "pe_imp_pe.h"
#include "../../pe_skin_build.h"

typedef struct Pe1NpcSpec {
    const char *name;   /* the skin's folder name, for messages */
    int map, slot, disc;
    double gown_follow; /* > 0: the floor-length gown's legs follow this much of Aya's leg motion */
} Pe1NpcSpec;

/* The whole skin (build_skin.build). The source needs room textures (PeImpPeOps.room_texture).
 * 0 on success; -1 with the reason in why. meta.bin carries GWN1 when the gown legs were damped
 * (mods/pe_wardrobe/GOWNS.md). */
int pe1_npc_skin_build(PeImpPe *pe, const Pe1NpcSpec *spec, const PeImpProgress *progress, PeSkinOut *out,
                       char *why, size_t why_size);

/* The checks build() makes before it retargets anything, from Aya's bundle (PE.IMG entry 20) and
 * the room's data, or the first room->n bytes of it: the model is there and whole, it decodes,
 * its texture is one 4-bit page with at most 32 palettes, its skeleton maps onto Aya's and fits
 * her tree. 1: it would build; 0: it can't, the reason in why; -1: room is a prefix too short to
 * tell, *need bytes would do. */
int pe1_npc_skin_check(const PeImpBuf *aya_bundle, const PeImpBuf *room, const Pe1NpcSpec *spec, uint32_t *need,
                       char *why, size_t why_size);

#endif
