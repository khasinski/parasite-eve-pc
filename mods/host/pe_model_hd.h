#ifndef PE_MODEL_HD_H
#define PE_MODEL_HD_H
/* HD pictures for imported models ("model_pictures" v1, published by a mod that has some).
 *
 * An imported model is known by its catalog ID ("<game>:enemy/<name>") and its picture is columns 128
 * texels wide and 256 rows high, each with a palette of its own. Whoever draws one from texture memory
 * (Enemy import, the Wardrobe, a played game) calls pe_model_hd each frame before it: the columns the
 * mod has in HD are put on the held texture, and again when the texture, the renderer or the mod's
 * answers change. Faces with another column's palette keep the model's own picture. Main thread only. */
#include "pe_image.h"
#include "pe_mod_api.h"
#include "pe_tex_api.h"

#define PE_MODEL_PICTURES "model_pictures"
#define PE_MODEL_PICTURES_VERSION 1
#define PE_MODEL_COLUMN_W 128
#define PE_MODEL_COLUMN_H 256

typedef struct PeModelPicturesApi {
    uint32_t struct_size;
    /* Another number whenever `picture` would answer otherwise than before; 0 while it has none. */
    unsigned (*version)(void);
    /* `asset`'s column `column` in HD, the whole of it: 1 and *out (given back with release), or 0. */
    int (*picture)(const char *asset, int column, PeImage *out);
    void (*release)(PeImage *picture);
} PeModelPicturesApi;

/* What a held texture has; one beside each PeTexHold, all zeroes at first. */
typedef struct PeModelHd { PeTexHandle texture; unsigned version; int kept, wait; } PeModelHd;

/* `hold` is `asset`'s picture from column `column` on, w x h texels, 8-bit. Its palette row r is the
 * model's palette palettes[r], or r when `palettes` is NULL. */
static inline void pe_model_hd(PeModelHd *hd, const PeTexHold *hold, const char *asset, int column, int w, int h,
                               const int *palettes, int rows) {
    const PeModelPicturesApi *api = (const PeModelPicturesApi *)pe_service_get(PE_MODEL_PICTURES, PE_MODEL_PICTURES_VERSION);
    const unsigned version = api && asset && *asset ? api->version() : 0;
    if (!hd->wait && hd->texture == hold->handle && hd->version == version && (!hd->kept || pe_tex_hd_count(hold) >= hd->kept)) return;
    const int there = hd->texture == hold->handle && hd->version == version && (!hd->kept || pe_tex_hd_count(hold) >= hd->kept);
    if (there && (!hd->wait || --hd->wait)) return;
    const int had = hd->texture == hold->handle && hd->kept;
    hd->texture = hold->handle, hd->version = version, hd->kept = hd->wait = 0;
    if ((had || version) && !pe_tex_hd(hold, NULL)) return;      /* this game has none */
    for (int x = 0; version && x < w; x += PE_MODEL_COLUMN_W, ++column) {
        PeImage im = {0, 0, NULL};
        int row = 0;
        while (row < rows && (palettes ? palettes[row] : row) != column) ++row;
        if (row == rows || !api->picture(asset, column, &im)) continue;
        const int part_w = w - x < PE_MODEL_COLUMN_W ? w - x : PE_MODEL_COLUMN_W;
        const int part_h = h < PE_MODEL_COLUMN_H ? h : PE_MODEL_COLUMN_H;
        const PeTexHd part = {sizeof part, x, 0, part_w, part_h, row, im.rgba, im.w * part_w / PE_MODEL_COLUMN_W,
                              im.h * part_h / PE_MODEL_COLUMN_H, im.w * 4};
        const int put = pe_tex_hd(hold, &part);
        api->release(&im);
        if (!put) { hd->wait = 120; return; }                    /* no room now: all of it again in a while */
        hd->kept += put > 0;
    }
}

#endif
