#ifndef PE_HD_MENU_SHEET_H
#define PE_HD_MENU_SHEET_H
/* The menu's letters and pictures in high resolution, made from the ones the game has in texture memory:
 * nothing here comes from a file. No game or GPU headers; tests build it alone. */
#include <stdint.h>

#define PE_HDM_LETTERS 78                    /* the menu font: 12x12 cells, 21 a row */
#define PE_HDM_LETTER_CLUT 0x089Cu
#define PE_HDM_PICTURES 156                  /* the resident pack's glyph descriptors */
#define PE_HDM_CELLS (PE_HDM_PICTURES + PE_HDM_LETTERS)
#define PE_HDM_PICTURE_PAGE 7
#define PE_HDM_LETTER_PAGE 5

typedef enum PeHdmStyle { PE_HDM_OFF, PE_HDM_SMOOTH, PE_HDM_REDRAWN } PeHdmStyle;

typedef struct PeHdmCell {
    uint8_t page, mode;                      /* texture page; 0: 4-bit texels, 1: 8-bit */
    uint8_t u, v, w, h;                      /* w 0: not used */
    uint16_t clut;
    int x, y;                                /* its corner on the sheet, in pixels */
} PeHdmCell;

typedef struct PeHdmSheet {
    int scale, w, h;                         /* sheet pixels to a texel; the sheet's size */
    uint8_t *rgba;                           /* straight alpha */
    PeHdmCell cell[PE_HDM_CELLS];
    int redrawn;                             /* cells drawn anew, not smoothed */
} PeHdmSheet;

/* One glyph of the built-in font as coverage: `em_x`/`em_y` its size in pixels, (x0, y0) its corner from the
 * pen on the baseline. 1, or 0 when there is none or it doesn't fit in `size` bytes. `out` NULL: the box only. */
typedef int (*PeHdmGlyph)(int cp, float em_x, float em_y, uint8_t *out, int size, int *w, int *h, int *x0, int *y0,
                          float *advance);

/* The cells of `descriptors` (8 bytes each: u, v, clut, w, h, mode, 0) and the font, no sheet yet. */
void pe_hdm_cells(PeHdmCell *cells, const uint8_t *descriptors, int count);
/* What the cells look like in `vram` (1024x512 15-bit), as one number: the same sheet comes from the same one. */
uint64_t pe_hdm_source(const PeHdmCell *cells, const uint16_t *vram);
/* Draws the sheet; scale 4 or 8. 0, or -1 (out of memory). Free it with pe_hdm_free. */
int pe_hdm_build(PeHdmSheet *sheet, const PeHdmCell *cells, const uint16_t *vram, int scale, PeHdmStyle style,
                 PeHdmGlyph glyph);
void pe_hdm_free(PeHdmSheet *sheet);
/* Where a primitive's texels are on the sheet: (u0, v0) its first corner's, (u1, v1) its last's, w x h its size on
 * screen. 1 and rect = x0, y0, x1, y1 (swapped where it is drawn mirrored), or 0: not one of the cells. */
int pe_hdm_find(const PeHdmSheet *sheet, int page, int mode, unsigned clut, int u0, int v0, int u1, int v1, int w, int h,
                float *rect);
/* Which texels some cells have, hashed (palettes aside): what the redrawn ones are recognised by. */
uint32_t pe_hdm_looks(const PeHdmCell *cells, const uint16_t *vram, int first, int count);
/* `scale` times larger: smooth contours for drawings, soft for photographs. `text`: letters a few texels tall,
 * where cutting corners turns an 8 into an S, only lose their hard edges. RGBA in and out. */
void pe_hdm_scale(const uint8_t *rgba, int w, int h, int scale, int text, uint8_t *out, int pitch);
#endif
