/* HD tiles (mods/host/pe_hd_tiles.c): atlas layout psyz takes, gutters, the reference plane, resizing. */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pe_hd_tiles.h"

static const uint8_t *px(const PeHdTiles *t, int x, int y) { return t->rgba + (size_t)y * t->pitch + (size_t)x * 4; }

/* the HD pixel (hx, hy) of the 4x picture, as stored in its cell */
static const uint8_t *hd_at(const PeHdTiles *t, int hx, int hy) {
    int cell = pe_hd_tiles_cell(t, hx / 64, hy / 64);
    assert(cell >= 0);
    return px(t, (cell % 16) * 68 + 2 + hx % 64, (cell / 16) * 68 + 2 + hy % 64);
}
static const uint8_t *ref_at(const PeHdTiles *t, int hx, int hy) {
    int cell = pe_hd_tiles_cell(t, hx / 64, hy / 64);
    return px(t, (cell % 16) * 68 + 2 + hx % 64, (cell / 16) * 68 + 2 + hy % 64 + t->height / 2);
}

int main(void) {
    enum { W = 320, H = 240 };
    uint16_t *native = malloc(W * H * 2);
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++) native[y * W + x] = (uint16_t)((x & 31) | ((y & 31) << 5) | (((x + y) & 31) << 10) | 0x8000);
    /* an HD picture at 4x: each texel a 4x4 block of a colour that names it */
    int hw = W * 4, hh = H * 4;
    uint8_t *hd = malloc((size_t)hw * hh * 4);
    for (int y = 0; y < hh; y++)
        for (int x = 0; x < hw; x++) {
            uint8_t *p = hd + ((size_t)y * hw + x) * 4;
            p[0] = (uint8_t)(x & 255), p[1] = (uint8_t)(y & 255), p[2] = (uint8_t)((x >> 8) | ((y >> 8) << 4)), p[3] = 7;
        }
    PeHdTiles t;
    char why[128];
    assert(pe_hd_tiles_build(&t, native, W, H, W, hd, hw, hh, hw * 4, why, sizeof why) == 0);
    /* psyz's rules: width a multiple of 68 and at most 16 cells, height a multiple of 136 */
    assert(t.tiles_x == 20 && t.tiles_y == 15 && t.cells == 300);
    assert(t.width == 16 * 68 && t.width % 68 == 0 && t.height % 136 == 0 && t.height == 19 * 136);
    assert(t.key != 0);
    assert(pe_hd_tiles_cell(&t, 19, 14) == 299 && pe_hd_tiles_cell(&t, 20, 0) == -1 && pe_hd_tiles_cell(&t, 0, -1) == -1);
    /* exact copy at 4x, alpha opaque */
    for (int y = 0; y < hh; y += 37)
        for (int x = 0; x < hw; x += 29) {
            const uint8_t *a = hd_at(&t, x, y), *b = hd + ((size_t)y * hw + x) * 4;
            assert(a[0] == b[0] && a[1] == b[1] && a[2] == b[2] && a[3] == 255);
            /* the reference is the native texel under it */
            uint8_t rgb[3];
            pe_hd_tiles_reference(native[(y / 4) * W + x / 4], rgb);
            const uint8_t *r = ref_at(&t, x, y);
            assert(r[0] == rgb[0] && r[1] == rgb[1] && r[2] == rgb[2] && r[3] == 255);
        }
    /* gutters repeat the edge: cell 21 (tile 1,1), left gutter = first column, bottom gutter = last row */
    {
        int ox = (21 % 16) * 68, oy = (21 / 16) * 68;
        assert(!memcmp(px(&t, ox, oy + 10), px(&t, ox + 2, oy + 10), 4));
        assert(!memcmp(px(&t, ox + 1, oy + 10), px(&t, ox + 2, oy + 10), 4));
        assert(!memcmp(px(&t, ox + 67, oy + 67), px(&t, ox + 65, oy + 65), 4));
        assert(!memcmp(px(&t, ox + 10, oy + 67 + t.height / 2), px(&t, ox + 10, oy + 65 + t.height / 2), 4));
    }
    /* reference colours round back to the 5-bit texel */
    for (unsigned v = 0; v < 32; v++) {
        uint8_t rgb[3];
        pe_hd_tiles_reference((uint16_t)(v | (v << 5) | (v << 10)), rgb);
        assert((unsigned)(rgb[0] * 31 + 127) / 255 == v && rgb[0] == rgb[1] && rgb[1] == rgb[2]);
    }
    uint64_t key = t.key;
    pe_hd_tiles_free(&t);
    assert(!t.rgba && !t.cells);

    /* the same pair names the same atlas; a changed native texel names another */
    assert(pe_hd_tiles_build(&t, native, W, H, W, hd, hw, hh, hw * 4, why, sizeof why) == 0 && t.key == key);
    pe_hd_tiles_free(&t);
    native[5] ^= 1;
    assert(pe_hd_tiles_build(&t, native, W, H, W, hd, hw, hh, hw * 4, why, sizeof why) == 0 && t.key != key);
    pe_hd_tiles_free(&t);

    /* 8x: averaged down to 4x */
    {
        int w8 = W * 8, h8 = H * 8;
        uint8_t *big = malloc((size_t)w8 * h8 * 4);
        for (int y = 0; y < h8; y++)
            for (int x = 0; x < w8; x++) {
                uint8_t *p = big + ((size_t)y * w8 + x) * 4;
                p[0] = (x & 1) ? 200 : 100, p[1] = 50, p[2] = (y & 1) ? 0 : 20, p[3] = 255;
            }
        assert(pe_hd_tiles_build(&t, native, W, H, W, big, w8, h8, w8 * 4, why, sizeof why) == 0);
        const uint8_t *a = hd_at(&t, 100, 100);
        assert(a[0] == 150 && a[1] == 50 && a[2] == 10);
        pe_hd_tiles_free(&t);
        free(big);
    }
    /* 2x: blended up, a flat picture stays flat */
    {
        int w2 = W * 2, h2 = H * 2;
        uint8_t *small = malloc((size_t)w2 * h2 * 4);
        for (int i = 0; i < w2 * h2; i++) small[i * 4] = 90, small[i * 4 + 1] = 60, small[i * 4 + 2] = 30, small[i * 4 + 3] = 255;
        assert(pe_hd_tiles_build(&t, native, W, H, W, small, w2, h2, w2 * 4, why, sizeof why) == 0);
        const uint8_t *a = hd_at(&t, 1279, 959);
        assert(a[0] == 90 && a[1] == 60 && a[2] == 30);
        pe_hd_tiles_free(&t);
        free(small);
    }
    /* refused: wrong shape, not whole tiles, bad sizes */
    assert(pe_hd_tiles_build(&t, native, W, H, W, hd, hw, hh - 200, hw * 4, why, sizeof why) == -1 && strstr(why, "shape"));
    assert(pe_hd_tiles_build(&t, native, 310, H, W, hd, hw, hh, hw * 4, why, sizeof why) == -1);
    assert(pe_hd_tiles_build(&t, native, W, H, W, hd, 0, hh, hw * 4, why, sizeof why) == -1);
    assert(pe_hd_tiles_build(&t, native, W, H, W, NULL, hw, hh, hw * 4, NULL, 0) == -1);
    assert(!t.rgba);
    /* cutting drawn rectangles at tile edges */
    assert(pe_hd_tiles_build(&t, native, W, H, W, hd, hw, hh, hw * 4, why, sizeof why) == 0);
    {
        PeHdPiece pc[400];
        /* the left half of the room picture, as drawn: 160x224 from row 8 */
        int n = pe_hd_tiles_cut(&t, 0, 8, 160, 224, pc, 400);
        assert(n == 10 * 15);
        int area = 0;
        for (int i = 0; i < n; i++) {
            area += pc[i].w * pc[i].h;
            assert(pc[i].px >= pc[i].tile_px && pc[i].px + pc[i].w <= pc[i].tile_px + 16);
            assert(pc[i].py >= pc[i].tile_py && pc[i].py + pc[i].h <= pc[i].tile_py + 16);
            assert(pc[i].cell == pe_hd_tiles_cell(&t, pc[i].tile_px / 16, pc[i].tile_py / 16));
        }
        assert(area == 160 * 224);
        assert(pc[0].py == 8 && pc[0].h == 8 && pc[0].cell == 0);              /* the top row starts mid tile */
        assert(pc[n - 1].py == 224 && pc[n - 1].h == 8 && pc[n - 1].cell == 14 * 20 + 9);
        /* a mask inside one tile: one piece */
        n = pe_hd_tiles_cut(&t, 33, 40, 5, 3, pc, 400);
        assert(n == 1 && pc[0].px == 33 && pc[0].w == 5 && pc[0].tile_px == 32 && pc[0].tile_py == 32);
        /* across a corner: four */
        n = pe_hd_tiles_cut(&t, 30, 30, 4, 4, pc, 400);
        assert(n == 4 && pc[3].px == 32 && pc[3].py == 32 && pc[3].w == 2 && pc[3].h == 2);
        /* outside, empty, too many */
        assert(pe_hd_tiles_cut(&t, 310, 0, 20, 4, pc, 400) == -1);
        assert(pe_hd_tiles_cut(&t, 0, 0, 0, 4, pc, 400) == -1);
        assert(pe_hd_tiles_cut(&t, 0, 0, 320, 240, pc, 299) == -1);
        assert(pe_hd_tiles_cut(&t, 0, 0, 320, 240, pc, 300) == 300);
    }
    pe_hd_tiles_free(&t);
    /* a small picture: one row of cells, fewer than 16 across */
    assert(pe_hd_tiles_build(&t, native, 32, 16, W, hd, 128, 64, hw * 4, why, sizeof why) == 0);
    assert(t.cells == 2 && t.width == 2 * 68 && t.height == 136);
    pe_hd_tiles_free(&t);
    free(native);
    free(hd);
    printf("pe_hd_tiles: ok\n");
    return 0;
}
