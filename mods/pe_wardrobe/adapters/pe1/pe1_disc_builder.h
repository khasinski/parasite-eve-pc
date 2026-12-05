#ifndef PE_PE1_SKIN_BUILDER_H
#define PE_PE1_SKIN_BUILDER_H

/* On-demand builder for Parasite Eve's own 37 NPC character costumes (Melissa, Daniel, Maeda,
 * Maya, Wayne, Chief Baker, etc.). Registers a PeSkinAutoBuilder with pe_skin_loader.c so:
 *   - Startup does zero extraction or disc reads.
 *   - Wardrobe & Wayne's Workshop show all available PE1 characters immediately with live 3D
 *     previews straight from the mounted PE1 disc (PE_MODEL_ROOM).
 *   - First buy or equip builds pe_skins/<folder>/ on demand in ~100 ms, caches it on disk,
 *     and clears the skin loader cache so no restart is required.
 *   - Manual F1 recovery actions can rebuild a single skin or batch-build all PE1 skins. */

#include <stddef.h>
#include <stdint.h>

typedef struct PePe1SkinSource {
    const char *folder;
    uint16_t map;
    uint8_t slot;
    uint8_t disc;      /* 1 or 2 */
    float gown_follow; /* > 0 for floor-length gowns (melissa, opera_actress) */
} PePe1SkinSource;

/* Lookup table queries (also used by unit tests). */
int pe_pe1_skin_count(void);
const PePe1SkinSource *pe_pe1_skin_at(int index);
const PePe1SkinSource *pe_pe1_skin_find(const char *folder);

/* Register the PE1 on-demand + first-load auto-builder with pe_skin_loader.c and host hooks. */
void pe_pe1_skin_builder_register(const char *mod_id);

/* Manual recovery actions (for F1 -> Wardrobe). */
int pe_pe1_skin_rebuild_one(const char *folder, char *why, size_t size);
int pe_pe1_skin_build_all(int *built_out, int *skipped_out, int *failed_out);

#endif
