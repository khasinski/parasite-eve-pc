#ifndef PE_PE1_DISC_LAYOUT_H
#define PE_PE1_DISC_LAYOUT_H

/* Where a PE1 room keeps one character's model, and that model's texture moved to the player's
 * slot, as the bridge's build_skin.py (model_extent, render_models.relocate, repack_texture) does
 * it. Pure functions over bytes already read: no disc, no globals, so they run in unit tests with
 * the real model parser (pe_imp_pe_model.c) and on the USA and Japanese discs alike.
 *
 * Every offset is checked against the bytes given. Offsets in Pe1NpcModel other than `off` count
 * from the model's own start, as pe_imp_md_extent returns them. */

#include <stddef.h>
#include <stdint.h>

#include "pe_imp_pe.h"

typedef struct Pe1NpcModel {
    uint32_t off;      /* the model's byte offset in the room data */
    uint32_t end;      /* the model's size: header .. last UV record */
    uint32_t uv;       /* its first UV record, from the model's start */
    uint32_t trailing; /* the model record's texture-placement word */
} Pe1NpcModel;

/* Find the model of actor `slot` in `room` (the room data, or the first room->n bytes of it).
 *  1: found, *out filled, and every byte of the model lies inside room.
 *  0: the room can't hold it (no such actor, offsets outside the room); the reason in why.
 * -1: room is a prefix too short to tell; *need is a byte count that is enough to retry. */
int pe1_layout_find_model(const PeImpBuf *room, unsigned slot, Pe1NpcModel *out, uint32_t *need,
                          char *why, size_t why_size);

/* render_models.relocate (Render_InitPrimBlock), applied to the UV records of `raw` (the model's
 * m->end bytes, copied from the room) when the record's trailing word asks for it. */
void pe1_layout_relocate(uint8_t *raw, const Pe1NpcModel *m, const PeImpMd *md);

typedef struct Pe1TexScan {
    int page;            /* the one texture page the UVs use (4-bit) */
    int ncluts;
    uint16_t cluts[32];  /* the palettes, sorted (the player's palette rows in this order) */
} Pe1TexScan;

/* repack_texture's checks: one page, 4-bit, at most 32 palettes. 1 if so, else 0 and the reason. */
int pe1_layout_scan_texture(const uint8_t *raw, const Pe1NpcModel *m, const PeImpMd *md, Pe1TexScan *out,
                            char *why, size_t why_size);

/* repack_texture's rewrite: each UV record's palette to its row in 448..449, its page to 31
 * (x960 y256, 4-bit). */
void pe1_layout_retarget_uvs(uint8_t *raw, const Pe1NpcModel *m, const PeImpMd *md, const Pe1TexScan *scan);

/* repack_texture's pixels: the page's 64x255 halfwords and the palettes (2 rows of 256), from a
 * 1024x512 VRAM image. */
void pe1_layout_copy_texture(const uint16_t *vram, const Pe1TexScan *scan, uint16_t image[64 * 255], uint16_t pal[512]);

/* render_models.upload_tims: a SceneAssetBlob's TIM records into a 1024x512 VRAM image, clipped
 * as the bridge clips them. A malformed blob stops the upload where it breaks. */
void pe1_layout_upload_tims(uint16_t *vram, const PeImpBuf *blob);

#endif
