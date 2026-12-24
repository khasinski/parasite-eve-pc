#ifndef PE_HD_TILES_H
#define PE_HD_TILES_H
/* HD tiles: a native 15-bit picture and its HD version, laid out as a psyz HD sprite atlas
 * (Psyz_GpuLoadSpriteAtlasPixels) so the GPU can draw the HD picture where the native one is drawn.
 *
 * The picture is cut into 16x16-texel tiles; each tile is one atlas cell: 64x64 HD pixels (4 per
 * texel) inside 2-pixel gutters copied from its edges, and below it, in the atlas's lower half, the
 * native colour of each texel. The GPU shows an HD pixel only where the texel it draws has that
 * colour, so anything drawn over the picture in game memory (or a picture that changed) shows
 * natively, pixel by pixel. Display only: game memory and the native picture stay as they are.
 *
 * Game-neutral and host-neutral (no SDL, no psyz): the caller uploads the result. */
#include <stddef.h>
#include <stdint.h>

#define PE_HD_TILE 16              /* texels per tile side */
#define PE_HD_TILE_SCALE 4         /* HD pixels per texel side, fixed by psyz's atlas */
#define PE_HD_CELL 68              /* atlas cell side, gutters included */
#define PE_HD_ATLAS_COLUMNS 16     /* psyz: at most 16 cells across */
#define PE_HD_TILES_MAX_CELLS 1920 /* 16 x 120: psyz's 16384-pixel height */

typedef struct PeHdTiles {
    uint8_t *rgba;                 /* the atlas, RGBA32, width x height, pitch bytes a row */
    int width, height, pitch;
    int tiles_x, tiles_y;          /* tiles across and down the picture */
    unsigned cells;
    uint64_t key;                  /* names this native+HD pair (never 0) */
} PeHdTiles;

/* native: w x h 15-bit texels (PS1 order: red in the low bits), native_pitch texels a row; w and h
 * multiples of 16. hd: RGBA32 of the same picture at any size with the same shape (within 1%), hd_pitch
 * bytes a row; resized to 4x (area average when larger, bilinear when smaller). 0, or -1 and why. */
int pe_hd_tiles_build(PeHdTiles *out, const uint16_t *native, int w, int h, int native_pitch,
                      const uint8_t *hd, int hd_w, int hd_h, int hd_pitch, char *why, size_t n);
void pe_hd_tiles_free(PeHdTiles *t);
/* The cell that holds tile (tx, ty), or -1 outside the picture. */
int pe_hd_tiles_cell(const PeHdTiles *t, int tx, int ty);
/* One piece of a drawn rectangle of the picture, inside one tile: draw the rectangle's part (px, py,
 * w, h in picture texels) with the tile's cell selected, the tile's top-left texel at (tile_px, tile_py). */
typedef struct PeHdPiece {
    int px, py, w, h;
    int tile_px, tile_py;
    int cell;
} PeHdPiece;
/* Cut the picture rectangle (px, py, w, h) at tile edges: the number of pieces (written to out, at
 * most max), or -1: outside the picture, empty, or more than max pieces. */
int pe_hd_tiles_cut(const PeHdTiles *t, int px, int py, int w, int h, PeHdPiece *out, int max);
/* A native texel's colour as the atlas's reference plane stores it (8 bits a channel). */
void pe_hd_tiles_reference(uint16_t texel, uint8_t rgb[3]);

#endif
