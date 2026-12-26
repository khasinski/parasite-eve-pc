#ifndef PE_TEX_TYPES_H
#define PE_TEX_TYPES_H

/* Texture memory for mods' 3D models: the requests, the answers, and the arithmetic on them.
 * Mods include pe_tex_api.h, which has this and the service. Host-neutral: plain C, no game headers.
 *
 * The PS1 has 1024x512 halfwords of video memory, and the game fills it. The renderer adds up to
 * seven banks of the same shape beside it, which a textured polygon samples when bits 9-11 of its
 * page word (tpage) name one. A texture here only ever goes in those banks, never in the game's own
 * memory, so it can't overwrite the game's pictures and the game can't overwrite it.
 *
 * Polygons only: sprites and tiles take their page from the draw mode and can't reach the banks.
 *
 * struct_size: every struct a mod passes says how large the mod was built to think it is. Fields are
 * only ever added at the end, so an older mod works with a newer host. Set it; 0 is refused. */

#include <stdint.h>

#define PE_TEX_BANKS 7             /* the most banks a page word can name */
#define PE_TEX_BANK_W 1024         /* halfwords */
#define PE_TEX_BANK_H 512          /* rows */
#define PE_TEX_PAGE_W 64           /* halfwords in one texture page column */
#define PE_TEX_PAGE_H 256
#define PE_TEX_PALETTES_MAX 64     /* palette rows in one request */

#define PE_TEX_TPAGE_BANK_MASK 0x0E00u
#define PE_TEX_TPAGE_PLACE_MASK (PE_TEX_TPAGE_BANK_MASK | 0x001Fu)   /* bank, page row, page column */

typedef uint32_t PeTexHandle;
#define PE_TEX_INVALID ((PeTexHandle)0u)

typedef enum PeTexBpp {
    PE_TEX_4BPP = 0,               /* 4 texels a halfword, palette rows of 16 colors */
    PE_TEX_8BPP = 1,               /* 2 texels a halfword, palette rows of 256 colors */
    PE_TEX_15BPP = 2               /* 1 texel a halfword, no palette */
} PeTexBpp;

/* How long a texture lasts if nobody releases it first. Each scope ends the ones above it too. */
typedef enum PeTexScope {
    PE_TEX_SCOPE_BATTLE = 0,       /* until the battle ends */
    PE_TEX_SCOPE_ROOM = 1,         /* until the room ends; one made while a room loads is that room's */
    PE_TEX_SCOPE_SESSION = 2       /* until a save loads or a new game starts */
} PeTexScope;

enum {
    /* Let the texture start inside a page, so that small ones share it. The model's texture
     * coordinates then need u_offset and v_offset added. Without it both are 0. */
    PE_TEX_FLAG_ALLOW_SUBPAGE = 1u << 0
};

typedef struct PeTexRequest {
    uint32_t struct_size;          /* sizeof(PeTexRequest) */
    const char *owner;             /* the mod's id, for the log (required) */
    const char *tag;               /* what it is, for the log, or NULL */
    uint32_t scope;                /* PeTexScope */
    uint32_t flags;                /* PE_TEX_FLAG_* */
    uint32_t bpp;                  /* PeTexBpp */
    int tex_w;                     /* halfwords, 1..1024: a 256 texel wide 8-bit picture is 128 */
    int tex_h;                     /* rows, 1..256 */
    const uint16_t *pixels;        /* tex_w * tex_h; copied, so it can be freed after the call */
    int clut_count;                /* palette rows, 0..PE_TEX_PALETTES_MAX; 0 for 15-bit */
    const uint16_t *cluts;         /* clut_count rows of 16 (4-bit) or 256 (8-bit); copied */
} PeTexRequest;

/* Where a texture went. Use the functions below to point a model's faces at it. */
typedef struct PeTexPlacement {
    uint32_t struct_size;          /* sizeof(PeTexPlacement), set by the caller */
    PeTexHandle handle;
    uint16_t tpage;                /* page word of its first column: bank, place and depth, blending 0 */
    uint16_t clut_base;            /* palette word of its first row; 0 without palettes */
    uint16_t u_offset, v_offset;   /* texels; 0 unless PE_TEX_FLAG_ALLOW_SUBPAGE */
} PeTexPlacement;

#define PE_TEX_HD_ANY_PALETTE (-1)
/* An HD picture for part of a held texture, in one of its palettes. */
typedef struct PeTexHd {
    uint32_t struct_size;          /* sizeof(PeTexHd) */
    int x, y, w, h;                /* the part, in texels of the texture; x and w whole halfwords */
    int clut_row;                  /* the palette its faces use, or PE_TEX_HD_ANY_PALETTE; 0 for 15-bit */
    const uint8_t *rgba;           /* width * height pixels of 4 bytes, alpha not used; copied */
    int width, height;             /* up to 2060x1084; stretched over the part */
    int pitch;                     /* bytes from one row to the next */
} PeTexHd;

typedef struct PeTexStats {
    uint32_t struct_size;          /* sizeof(PeTexStats), set by the caller */
    int banks;                     /* 0: this renderer has no extra banks, nothing can be held */
    int banks_used;
    int held;                      /* textures held now */
    unsigned refused;              /* requests refused since the start */
} PeTexStats;

/* The page word `columns` texture pages to the right, for a texture wider than one page. */
static inline uint16_t pe_tex_tpage_col(uint16_t tpage, int columns) {
    return (uint16_t)((tpage & ~0x0Fu) | (((unsigned)(tpage & 0x0Fu) + (unsigned)columns) & 0x0Fu));
}

/* The palette word `rows` below. */
static inline uint16_t pe_tex_clut_row(uint16_t clut, int rows) {
    return (uint16_t)(((((unsigned)clut >> 6) + (unsigned)rows) & 0x1FFu) << 6 | (clut & 0x3Fu));
}

/* Moving a face of a model built for another place. Its page word becomes `column` pages into the
 * texture; its own depth and blending stay. */
static inline uint16_t pe_tex_face_page(const PeTexPlacement *at, uint16_t page, int column) {
    return (uint16_t)((pe_tex_tpage_col(at->tpage, column) & PE_TEX_TPAGE_PLACE_MASK) | (page & 0x1E0u));
}

/* Its palette word becomes palette `row` of the texture. `column` is how many 16-color steps along
 * the row the face's colors start: 0, unless a 256-wide row holds several 16-color palettes. */
static inline uint16_t pe_tex_face_clut(const PeTexPlacement *at, int row, int column) {
    return (uint16_t)(pe_tex_clut_row(at->clut_base, row) + (unsigned)column);
}

#endif
