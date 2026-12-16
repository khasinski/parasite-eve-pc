#ifndef PE1_SKIN_TEXTURE_H
#define PE1_SKIN_TEXTURE_H
/* A worn skin's texture in the host's shared texture memory ("texture_memory"), beside the game's own.
 *
 * A skin is built for Aya's place in video memory: one page (960,256: page 31) and two palette rows (448, 449),
 * which every face of its model names. Here the page and rows go to an extra page the game doesn't use, and the
 * faces of our copy of the model are pointed at it, so everything that takes them from the model (her actor, the
 * mirrors' copies, fades) follows. Aya's own texture stays in its place.
 *
 * A texture of several pages (host/pe_skin_pages.h) goes in side by side, its palette rows one after another.
 *
 * Without extra pages, or with a face that names another place, pe_skin_texture_take says no and leaves the model
 * as built: the loader then puts the skin's TIMs over Aya's, as before, or, with several pages, leaves it off.
 *
 * Static and self-contained, as pe1_skin_rows.h: included by the loader and by its test. */
#include <stdlib.h>
#include <string.h>
#include "pe_mod_host.h"
#include "pe_shared_services.h"
#include "pe1/render_object.h"
#include "pe1_skin_rows.h"
#include "../../../host/pe_skin_pages.h"

enum { PE_SKIN_PAGE = 31, PE_SKIN_PAGE_X = 960, PE_SKIN_PAGE_Y = 256, PE_SKIN_PAGE_W = 64, PE_SKIN_PAGE_H = 256,
       PE_SKIN_PAL_Y = 448, PE_SKIN_PAL_W = 256, PE_SKIN_PAL_ROWS = 2 };

typedef struct {
    uint16_t pixels[PE_SKIN_PAGE_W * PE_SKIN_PAGE_H];
    uint16_t palettes[PE_SKIN_PAL_W * PE_SKIN_PAL_ROWS];
} PeSkinPicture;

static const PeTexApi *pe_skin_tex_api(void) { return pe_service_get(PE_TEX_SERVICE, PE_TEX_SERVICE_VERSION); }

/* One rectangle of a TIM record into the picture; 0 if it lies outside Aya's place or the file. */
static int pe_skin_take_rect(PeSkinPicture *to, const PeBlob *b, u32 at, u32 rect, unsigned h) {
    const unsigned x = (rect >> 10) & 0x7FF, y = rect >> 21, w = rect & 0x3FF;
    uint16_t *out;
    unsigned stride;
    if (!w || !h) return 1;
    if (at > b->size || (size_t)w * h * 2u > b->size - at) return 0;
    if (x >= PE_SKIN_PAGE_X && x + w <= PE_SKIN_PAGE_X + PE_SKIN_PAGE_W && y >= PE_SKIN_PAGE_Y && y + h <= PE_SKIN_PAGE_Y + PE_SKIN_PAGE_H) {
        stride = PE_SKIN_PAGE_W;
        out = &to->pixels[(y - PE_SKIN_PAGE_Y) * stride + x - PE_SKIN_PAGE_X];
    } else if (x + w <= PE_SKIN_PAL_W && y >= PE_SKIN_PAL_Y && y + h <= PE_SKIN_PAL_Y + PE_SKIN_PAL_ROWS) {
        stride = PE_SKIN_PAL_W;
        out = &to->palettes[(y - PE_SKIN_PAL_Y) * stride + x];
    } else return 0;
    for (unsigned r = 0; r < h; ++r) memcpy(out + r * stride, b->data + at + (size_t)r * w * 2u, w * 2u);
    return 1;
}

static int pe_skin_picture(const PeBlob *b, PeSkinPicture *to) {
    const SceneAssetDirectory *dir = pe_dir(b);
    u32 at, n;
    if (!dir) return 0;
    memset(to, 0, sizeof *to);
    at = dir->timEntries & 0x3FFFFFu, n = dir->timEntries >> 22;
    if (!n || at > b->size || n > (b->size - at) / 20u) return 0;
    for (; n; --n, at += 20u) {                               /* as Draw_LoadTimAsset reads them */
        const u32 image = rd32(b->data, at + 4u), palette = rd32(b->data, at + 12u);
        const u32 from = image & 0xFFFFFFu;
        if (!pe_skin_take_rect(to, b, from, rd32(b->data, at + 8u), image >> 24 ? image >> 24 : 256u)) return 0;
        if ((palette & 0xFFFFFFu) && !pe_skin_take_rect(to, b, from + (palette & 0xFFFFFFu), rd32(b->data, at + 16u), palette >> 24)) return 0;
    }
    return 1;
}

/* Every page of the skin's texture, side by side (64 x pages wide, 256 high), and below them in the same
 * block its palette rows (256 wide, 2 a page). NULL if the file isn't a skin's. */
static uint16_t *pe_skin_pixels(const PeBlob *b, int pages) {
    static PeSkinPicture first;
    const size_t w = (size_t)pages * PE_SKIN_PAGE_W;
    uint16_t *out, *palettes;
    if (pages < 1 || pe_skin_pages(b->data, b->size) != pages || !pe_skin_picture(b, &first)) return NULL;
    if (!(out = malloc((size_t)pages * sizeof first))) return NULL;
    palettes = out + w * PE_SKIN_PAGE_H;
    for (int p = 0; p < pages; ++p) {
        const u8 *from = p ? pe_skin_page(b->data, b->size, pages, p) : (const u8 *)first.pixels;
        for (unsigned y = 0; y < PE_SKIN_PAGE_H; ++y)
            memcpy(out + y * w + (size_t)p * PE_SKIN_PAGE_W, from + y * PE_SKIN_PAGE_W * 2u, PE_SKIN_PAGE_W * 2u);
        memcpy(palettes + p * PE_SKIN_PAGE_COLOURS, p ? from + 2 * PE_SKIN_PAGE_HALFWORDS : (const u8 *)first.palettes, 2 * PE_SKIN_PAGE_COLOURS);
    }
    return out;
}

/* The model's face UV records: the quads' (16 bytes), then the triangles' (12), after the matrix commands
 * (Render_SetupEntityPrims). Both start with u0 v0, palette, u1 v1, page. NULL if they don't fit the file. */
static u8 *pe_skin_faces(const PeBlob *b, unsigned *quads, unsigned *tris) {
    const SceneAssetDirectory *dir = pe_dir(b);
    const RenderObjectHeader *h;
    u32 at;
    size_t uv;
    if (!dir) return NULL;
    at = dir->bankRootEntries & 0x3FFFFFu;
    if (!(dir->bankRootEntries >> 22) || at > b->size || b->size - at < sizeof(SceneBankAssetRecord)) return NULL;
    at = ((const SceneBankAssetRecord *)(b->data + at))->source.offsetAndId & 0xFFFFFFu;
    if (at > b->size || b->size - at < sizeof *h) return NULL;
    h = (const RenderObjectHeader *)(b->data + at);
    uv = at + sizeof *h + h->part_count * sizeof(RenderObjectPart) + h->vertex_count * (sizeof(RenderVec3s) + sizeof(u32)) +
         ((size_t)h->packet34_count + h->packet28_count + h->packet24_count + h->packet1c_count) * sizeof(RenderPrimitiveDescriptor) +
         (2u + 2u * h->part_count + 1u) * sizeof(RenderVec3s) + (((size_t)h->matrix_command_bytes + 3u) & ~(size_t)3u);
    *quads = h->packet34_count;
    *tris = h->packet28_count;
    if (uv > b->size || *quads * 16u + *tris * 12u > b->size - uv) return NULL;
    return b->data + uv;
}

static u8 *pe_skin_face(u8 *uv, unsigned quads, unsigned i) {
    return i < quads ? uv + i * 16u : uv + quads * 16u + (i - quads) * 12u;
}

/* Every face at `at`, or (NULL) back as built. The page's column, row and bank change; depth and blending
 * stay the face's. The faces' own words are kept the first time. 0: a face isn't on one of the skin's pages,
 * with that page's palettes. */
static int pe_skin_point_faces(PeSkin *k, const PeTexPlacement *at) {
    unsigned quads, tris;
    u8 *uv = pe_skin_faces(&k->model, &quads, &tris);
    const unsigned n = uv ? quads + tris : 0;
    if (!at && !k->faces) return 1;                            /* never moved */
    if (!n) return 0;
    if (!k->faces) {
        uint16_t *own = malloc(n * 2u * sizeof *own);
        if (!own) return 0;
        for (unsigned i = 0; i < n; ++i) {
            const u8 *f = pe_skin_face(uv, quads, i);
            memcpy(&own[2 * i], f + 6, 2);
            memcpy(&own[2 * i + 1], f + 2, 2);
            const int p = PE_SKIN_PAGE - (own[2 * i] & (PE_TEX_TPAGE_BANK_MASK | 0x1F));
            const int row = (own[2 * i + 1] >> 6) - PE_SKIN_PAL_Y;
            if (p < 0 || p >= k->pages || (own[2 * i + 1] & 63u) >= PE_SKIN_PAL_W / 16u || row < 0 || row / PE_SKIN_PAL_ROWS != p) {
                free(own);
                return 0;
            }
        }
        k->faces = own;
    }
    for (unsigned i = 0; i < n; ++i) {
        u8 *f = pe_skin_face(uv, quads, i);
        uint16_t page = k->faces[2 * i], clut = k->faces[2 * i + 1];
        if (at) {
            const uint16_t place = pe_tex_tpage_col(at->tpage, PE_SKIN_PAGE - (page & 0x1F));
            page = (uint16_t)((place & (PE_TEX_TPAGE_BANK_MASK | 0x1Fu)) | (page & 0x1E0u));
            clut = (uint16_t)(pe_tex_clut_row(at->clut_base, (int)(clut >> 6) - PE_SKIN_PAL_Y) + (clut & 63u));
        }
        memcpy(f + 6, &page, 2);
        memcpy(f + 2, &clut, 2);
    }
    return 1;
}

static void pe_skin_texture_gone(PeTexHandle handle, PeTexEvictReason reason, void *user) {
    PeSkin *k = user;
    (void)reason;
    if (k->texture == handle) k->texture = PE_TEX_INVALID;     /* a save or a new game: asked for again at its load */
}

/* The skin's texture in its extra page and its faces at it (already: nothing to do). 0: not possible, and the
 * model is as built. */
static int pe_skin_texture_take(PeSkin *k) {
    const PeTexApi *api = pe_skin_tex_api();
    uint16_t *pixels;
    PeTexPlacement at = {.struct_size = sizeof at};
    if (k->texture) return 1;
    if (api && (pixels = pe_skin_pixels(&k->tex, k->pages)) != NULL) {
        const int w = k->pages * PE_SKIN_PAGE_W;
        /* 8 bits a texel: only so that a palette row is 256 wide, as hers are; each face keeps its own depth. */
        k->texture = api->alloc(&(PeTexRequest){.struct_size = sizeof(PeTexRequest), .owner = "pe_wardrobe", .tag = "costume",
            .kind = PE_TEX_KIND_MODEL, .scope = PE_TEX_SCOPE_SESSION, .flags = PE_TEX_FLAG_EXTRA_ONLY, .bpp = PE_TEX_8BPP,
            .tex_w = w, .tex_h = PE_SKIN_PAGE_H, .pixels = pixels,
            .clut_count = k->pages * PE_SKIN_PAL_ROWS, .cluts = pixels + w * PE_SKIN_PAGE_H, .priority = PE_TEX_PRI_HIGH,
            .on_evict = pe_skin_texture_gone, .evict_user = k}, &at);
        free(pixels);
        if (k->texture && pe_skin_point_faces(k, &at)) return 1;
    }
    if (k->texture) {
        const PeTexHandle handle = k->texture;
        k->texture = PE_TEX_INVALID;
        api->release(handle);
    }
    pe_skin_point_faces(k, NULL);
    return 0;
}

static void pe_skin_texture_release(PeSkin *k) {
    const PeTexApi *api = pe_skin_tex_api();
    const PeTexHandle handle = k->texture;
    k->texture = PE_TEX_INVALID;
    if (handle && api) api->release(handle);
}

/* The skin's files are about to be freed. */
static void pe_skin_texture_forget(PeSkin *k) {
    pe_skin_texture_release(k);
    free(k->faces);
    k->faces = NULL;
}
#endif
