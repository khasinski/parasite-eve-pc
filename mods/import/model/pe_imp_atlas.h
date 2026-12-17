#ifndef PE_IMP_ATLAS_H
#define PE_IMP_ATLAS_H
/* A custom model's pictures made into what a Model holds (pe_imp.h): 8-bit texels on 128-wide pages,
 * with palettes of 15-bit colours. The pieces of the model's unwrapping are cut out, made smaller
 * together until they fit, and laid out again, each with colours of its own. No game, no skeleton. */
#include "pe_imp.h"
#include "pe_imp_mesh.h"

typedef struct {
    int pages;        /* 256 x 255 pages to fill, 1-4 (as much as a Model's faces can reach); 0: 4 */
    int piece;        /* the widest piece, in texels: smaller pieces share fewer colours each when a builder
                       * has few per piece, but repeat their edges; 0: 64 */
} PeImpAtlasOptions;

typedef struct {
    uint32_t w, h, pal_rows, pieces;
    uint8_t *image;
    uint16_t (*pal)[256];
    struct PeImpAtlasFace { uint8_t uv[3][2]; uint16_t clut, page; } *face;      /* one per triangle of the mesh */
    double scale;                                /* texels kept per source texel, across */
} PeImpAtlas;

int pe_imp_atlas_build(const PeImpMesh *m, const PeImpAtlasOptions *opt, PeImpAtlas *out, char *why, size_t n);
void pe_imp_atlas_free(PeImpAtlas *a);

#endif
