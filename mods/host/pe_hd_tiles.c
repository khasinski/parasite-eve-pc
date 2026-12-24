/* See pe_hd_tiles.h. */
#include "pe_hd_tiles.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void pe_hd_tiles_reference(uint16_t texel, uint8_t rgb[3]) {
    for (int c = 0; c < 3; c++) {
        unsigned v = (texel >> (5 * c)) & 31u;
        rgb[c] = (uint8_t)((v << 3) | (v >> 2));
    }
}

void pe_hd_tiles_free(PeHdTiles *t) {
    if (!t) return;
    free(t->rgba);
    memset(t, 0, sizeof *t);
}

int pe_hd_tiles_cell(const PeHdTiles *t, int tx, int ty) {
    if (!t || tx < 0 || ty < 0 || tx >= t->tiles_x || ty >= t->tiles_y) return -1;
    return ty * t->tiles_x + tx;
}

int pe_hd_tiles_cut(const PeHdTiles *t, int px, int py, int w, int h, PeHdPiece *out, int max) {
    if (!t || !t->cells || w <= 0 || h <= 0 || px < 0 || py < 0 || px + w > t->tiles_x * PE_HD_TILE ||
        py + h > t->tiles_y * PE_HD_TILE)
        return -1;
    int count = 0;
    for (int ty = py / PE_HD_TILE; ty * PE_HD_TILE < py + h; ty++)
        for (int tx = px / PE_HD_TILE; tx * PE_HD_TILE < px + w; tx++) {
            if (count >= max) return -1;
            int x0 = tx * PE_HD_TILE > px ? tx * PE_HD_TILE : px;
            int y0 = ty * PE_HD_TILE > py ? ty * PE_HD_TILE : py;
            int x1 = (tx + 1) * PE_HD_TILE < px + w ? (tx + 1) * PE_HD_TILE : px + w;
            int y1 = (ty + 1) * PE_HD_TILE < py + h ? (ty + 1) * PE_HD_TILE : py + h;
            PeHdPiece *p = &out[count++];
            p->px = x0, p->py = y0, p->w = x1 - x0, p->h = y1 - y0;
            p->tile_px = tx * PE_HD_TILE, p->tile_py = ty * PE_HD_TILE;
            p->cell = ty * t->tiles_x + tx;
        }
    return count;
}

static uint64_t fnv(uint64_t h, const void *data, size_t len) {
    const uint8_t *p = data;
    for (size_t i = 0; i < len; i++) h = (h ^ p[i]) * 0x100000001b3ull;
    return h;
}

/* One HD pixel of the picture at 4x: (x, y) in 0..4w-1, 0..4h-1. */
typedef struct Src {
    const uint8_t *hd;
    int w, h, pitch;   /* the HD picture */
    int tw, th;        /* the 4x size */
} Src;

static void sample(const Src *s, int x, int y, uint8_t out[4]) {
    if (s->w == s->tw && s->h == s->th) {
        memcpy(out, s->hd + (size_t)y * s->pitch + (size_t)x * 4, 4);
        return;
    }
    if (s->w >= s->tw && s->h >= s->th) {
        /* larger: the average of the source pixels this one covers */
        int x0 = (int)((int64_t)x * s->w / s->tw), x1 = (int)((int64_t)(x + 1) * s->w / s->tw);
        int y0 = (int)((int64_t)y * s->h / s->th), y1 = (int)((int64_t)(y + 1) * s->h / s->th);
        if (x1 <= x0) x1 = x0 + 1;
        if (y1 <= y0) y1 = y0 + 1;
        unsigned sum[4] = {0}, n = 0;
        for (int yy = y0; yy < y1; yy++)
            for (int xx = x0; xx < x1; xx++) {
                const uint8_t *p = s->hd + (size_t)yy * s->pitch + (size_t)xx * 4;
                for (int c = 0; c < 4; c++) sum[c] += p[c];
                n++;
            }
        for (int c = 0; c < 4; c++) out[c] = (uint8_t)((sum[c] + n / 2) / n);
        return;
    }
    /* smaller: bilinear between pixel centres */
    float fx = ((float)x + 0.5f) * (float)s->w / (float)s->tw - 0.5f;
    float fy = ((float)y + 0.5f) * (float)s->h / (float)s->th - 0.5f;
    if (fx < 0) fx = 0;
    if (fy < 0) fy = 0;
    int ix = (int)fx, iy = (int)fy;
    if (ix > s->w - 1) ix = s->w - 1;
    if (iy > s->h - 1) iy = s->h - 1;
    int ix1 = ix + 1 < s->w ? ix + 1 : ix, iy1 = iy + 1 < s->h ? iy + 1 : iy;
    float ax = fx - (float)ix, ay = fy - (float)iy;
    if (ax > 1) ax = 1;
    if (ay > 1) ay = 1;
    const uint8_t *p00 = s->hd + (size_t)iy * s->pitch + (size_t)ix * 4;
    const uint8_t *p10 = s->hd + (size_t)iy * s->pitch + (size_t)ix1 * 4;
    const uint8_t *p01 = s->hd + (size_t)iy1 * s->pitch + (size_t)ix * 4;
    const uint8_t *p11 = s->hd + (size_t)iy1 * s->pitch + (size_t)ix1 * 4;
    for (int c = 0; c < 4; c++) {
        float top = (float)p00[c] + ((float)p10[c] - (float)p00[c]) * ax;
        float bot = (float)p01[c] + ((float)p11[c] - (float)p01[c]) * ax;
        out[c] = (uint8_t)(top + (bot - top) * ay + 0.5f);
    }
}

int pe_hd_tiles_build(PeHdTiles *out, const uint16_t *native, int w, int h, int native_pitch,
                      const uint8_t *hd, int hd_w, int hd_h, int hd_pitch, char *why, size_t n) {
    char dummy[8];
    if (!why || !n) why = dummy, n = sizeof dummy;
    if (!out) return -1;
    memset(out, 0, sizeof *out);
    if (!native || !hd || w <= 0 || h <= 0 || w % PE_HD_TILE || h % PE_HD_TILE || native_pitch < w) {
        snprintf(why, n, "picture size %dx%d is not whole 16x16 tiles", w, h);
        return -1;
    }
    if (hd_w <= 0 || hd_h <= 0 || hd_pitch < hd_w * 4 || hd_w > 16384 || hd_h > 16384) {
        snprintf(why, n, "HD picture size %dx%d not usable", hd_w, hd_h);
        return -1;
    }
    /* the same shape: w/h against hd_w/hd_h within 1% */
    int64_t a = (int64_t)w * hd_h, b = (int64_t)hd_w * h;
    if ((a > b ? a - b : b - a) * 100 > (a > b ? a : b)) {
        snprintf(why, n, "HD picture is %dx%d, not the shape of the %dx%d original", hd_w, hd_h, w, h);
        return -1;
    }
    int tx = w / PE_HD_TILE, ty = h / PE_HD_TILE;
    unsigned cells = (unsigned)tx * (unsigned)ty;
    if (cells > PE_HD_TILES_MAX_CELLS) {
        snprintf(why, n, "picture too large for one atlas (%u tiles)", cells);
        return -1;
    }
    int cols = cells < PE_HD_ATLAS_COLUMNS ? (int)cells : PE_HD_ATLAS_COLUMNS;
    int rows = (int)((cells + PE_HD_ATLAS_COLUMNS - 1) / PE_HD_ATLAS_COLUMNS);
    int aw = cols * PE_HD_CELL, ah = rows * PE_HD_CELL * 2;
    uint8_t *atlas = calloc((size_t)aw * (size_t)ah, 4);
    if (!atlas) {
        snprintf(why, n, "out of memory");
        return -1;
    }
    Src src = {hd, hd_w, hd_h, hd_pitch, w * PE_HD_TILE_SCALE, h * PE_HD_TILE_SCALE};
    size_t pitch = (size_t)aw * 4;
    for (unsigned cell = 0; cell < cells; cell++) {
        int cx = (int)(cell % (unsigned)tx), cy = (int)(cell / (unsigned)tx);
        size_t ox = (size_t)(cell % PE_HD_ATLAS_COLUMNS) * PE_HD_CELL;
        size_t oy = (size_t)(cell / PE_HD_ATLAS_COLUMNS) * PE_HD_CELL;
        uint8_t *mat = atlas + oy * pitch + ox * 4;
        uint8_t *ref = atlas + (oy + (size_t)ah / 2) * pitch + ox * 4;
        for (int py = 0; py < PE_HD_CELL; py++) {
            /* gutters repeat the cell's edge */
            int iy = py - 2 < 0 ? 0 : (py - 2 > 63 ? 63 : py - 2);
            for (int px = 0; px < PE_HD_CELL; px++) {
                int ix = px - 2 < 0 ? 0 : (px - 2 > 63 ? 63 : px - 2);
                int hx = cx * 64 + ix, hy = cy * 64 + iy;
                uint8_t *m = mat + (size_t)py * pitch + (size_t)px * 4;
                sample(&src, hx, hy, m);
                m[3] = 255;
                int nx = hx / PE_HD_TILE_SCALE, ny = hy / PE_HD_TILE_SCALE;
                uint8_t *r = ref + (size_t)py * pitch + (size_t)px * 4;
                pe_hd_tiles_reference(native[(size_t)ny * native_pitch + nx], r);
                r[3] = 255;
            }
        }
    }
    uint64_t key = 0xcbf29ce484222325ull;
    key = fnv(key, "pe-hd-tiles-1", 13);
    for (int y = 0; y < h; y++) key = fnv(key, native + (size_t)y * native_pitch, (size_t)w * 2);
    for (int y = 0; y < hd_h; y++) key = fnv(key, hd + (size_t)y * hd_pitch, (size_t)hd_w * 4);
    if (!key) key = 1;
    out->rgba = atlas;
    out->width = aw;
    out->height = ah;
    out->pitch = (int)pitch;
    out->tiles_x = tx;
    out->tiles_y = ty;
    out->cells = cells;
    out->key = key;
    return 0;
}
