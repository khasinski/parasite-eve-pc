#ifndef PE_PE1_SKIN_BUILDER_H
#define PE_PE1_SKIN_BUILDER_H

/* Parasite Eve's own 37 characters (Melissa, Daniel, Maeda, Maya, Wayne, Chief Baker, ...) as
 * Wardrobe costumes, built from the player's own discs, USA or Japanese. Registers a
 * PeSkinAutoBuilder with pe_skin_loader.c:
 *   - At start-up, once the game has read the disc's tables, every costume is checked (one per
 *     frame): its model must be in its room, whole, with a texture and a skeleton the build can
 *     use. Only the start of each room's data is read; nothing is extracted or written. A costume
 *     that fails isn't offered (can_build is 0) and the log says why.
 *   - Wardrobe & Wayne's Workshop show the costumes with live 3D previews straight from the disc
 *     (PE_MODEL_ROOM).
 *   - The first buy or wear builds pe_skins/<folder>/ (pe1_npc_skin.c, the bridge's
 *     build_skin.py in C), checks it as the loader will, and writes it; the first build of a
 *     session also scans the rooms' animations, which later builds reuse.
 *   - F1 actions rebuild one skin or build them all. */

#include <stddef.h>
#include <stdint.h>

typedef struct PePe1SkinSource {
    const char *folder;
    uint16_t map;
    uint8_t slot;
    uint8_t disc;      /* 1 or 2 */
    double gown_follow; /* > 0 for floor-length gowns (melissa, opera_actress): build_skin.GOWNS */
} PePe1SkinSource;

/* Lookup table queries (also used by unit tests). */
int pe_pe1_skin_count(void);
const PePe1SkinSource *pe_pe1_skin_at(int index);
const PePe1SkinSource *pe_pe1_skin_find(const char *folder);

/* Register the PE1 on-demand + first-load auto-builder with pe_skin_loader.c and host hooks. */
void pe_pe1_skin_builder_register(const char *mod_id);

/* Why the start-up check turned a costume down (NULL if it didn't, or hasn't checked it yet). */
const char *pe_pe1_skin_unavailable_reason(const char *folder);

/* Manual recovery actions (for F1 -> Wardrobe). */
int pe_pe1_skin_rebuild_one(const char *folder, char *why, size_t size);
int pe_pe1_skin_build_all(int *built_out, int *skipped_out, int *failed_out);

#endif
