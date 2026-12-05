#ifndef PE_SKIN_QUANT_H
#define PE_SKIN_QUANT_H

/* Portable PS1 4bpp texture atlas repacker & 16-color CLUT quantizer.
 * Game-agnostic (zero pe1/ or pe_imp_pe.h includes): reusable by PE1, PE2, RE2, MGS, or any PS1
 * skin packer converting PeImpModel textures into 256x255 4bpp VRAM pages + 15-bit RGB555 CLUTs. */
#include <stddef.h>
#include <stdint.h>

#include "pe_imp.h"

typedef struct PeSkinFace {
    const PeImpFace *f;
    int part, corners;
    int page_base, dx, dy;   /* source page shift, then atlas repack offset */
} PeSkinFace;

typedef struct PeSkinRgb {
    int r, g, b;
} PeSkinRgb;

/* Deterministic median-cut quantization to at most 16 RGB colors. */
void pe_skin_quantize16(const PeSkinRgb *cols, int n, PeSkinRgb pal[16], int *npal, uint8_t *idx);

/* Face corner UV coordinates in source texture space and repacked 256x255 atlas space. */
void pe_skin_face_src_xy(const PeSkinFace *fc, int corner, int *x, int *y);
void pe_skin_face_atlas_xy(const PeSkinFace *fc, int corner, int *x, int *y);

/* Validates face UVs against m->w x m->h and shelf-repacks >2-page models into 256x255.
 * Returns 0 on success, -1 with reason in `why`. */
int pe_skin_atlas_fit(const PeImpModel *m, PeSkinFace *fs, int nf, char *why, size_t n);

/* Groups faces sharing texels into <=32 16-color CLUT groups, quantizes each group to 4bpp PS1
 * VRAM words (255 * 64 uint16_t) and 15-bit RGB555 palettes (512 uint16_t), and writes each
 * face's CLUT index into face_pal[i]. Returns 0 on success, -1 on failure. */
int pe_skin_build_atlas_4bpp(const PeImpModel *m, const PeSkinFace *fs, int nf,
                             uint16_t *words, uint16_t *pal, int *face_pal, int *ngroups);

#endif
