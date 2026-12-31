/* The HD menu's sheet, from a texture memory made here: which primitives it finds, and what it draws. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pe_hd_menu_sheet.h"

static int s_failed;
#define CHECK(c) do { if (!(c)) { printf("line %d: %s\n", __LINE__, #c); s_failed = 1; } } while (0)

static uint16_t s_vram[1024 * 512];

static void set_texel(int page, int u, int v, unsigned index) {
    uint16_t *w = &s_vram[v * 1024 + page * 64 + u / 4];
    *w = (uint16_t)((*w & ~(15u << u % 4 * 4)) | index << u % 4 * 4);
}

static int near(float a, float b) { return a - b < .01f && b - a < .01f; }

int main(void) {
    enum { CLUT = 230 << 6 | 28 };           /* x 448, y 230 */
    static const uint8_t pictures[3][8] = {
        {16, 32, CLUT & 255, CLUT >> 8, 16, 8, 0, 0},    /* a red block with one empty column */
        {16, 32, CLUT & 255, CLUT >> 8, 0, 0, 0, 0},     /* none */
        {250, 0, CLUT & 255, CLUT >> 8, 16, 8, 0, 0},    /* past the page: refused */
    };
    static PeHdmCell cells[PE_HDM_CELLS];
    PeHdmSheet sheet;
    float r[4];
    s_vram[230 * 1024 + 448 + 1] = 31;
    for (int y = 0; y < 8; y++)
        for (int x = 0; x < 16; x++) set_texel(7, 16 + x, 32 + y, x != 15);
    pe_hdm_cells(cells, pictures[0], 3);
    CHECK(cells[0].w == 16 && !cells[1].w && !cells[2].w && cells[PE_HDM_PICTURES].w == 12);

    const uint64_t before = pe_hdm_source(cells, s_vram);
    s_vram[230 * 1024 + 448 + 2] = 5;        /* a colour no texel uses */
    CHECK(pe_hdm_source(cells, s_vram) == before);

    for (int style = PE_HDM_SMOOTH; style <= PE_HDM_REDRAWN; style++) {
        CHECK(!pe_hdm_build(&sheet, cells, s_vram, 4, (PeHdmStyle)style, NULL));
        CHECK(sheet.redrawn == 0);           /* an unknown picture, or no font: smoothed */
        const PeHdmCell *c = &sheet.cell[0];
        const uint8_t *in = sheet.rgba + ((c->y + 16) * sheet.w + c->x + 20) * 4;
        const uint8_t *empty = sheet.rgba + ((c->y + 16) * sheet.w + c->x + 63) * 4;
        CHECK(in[0] == 255 && in[1] == 0 && in[2] == 0 && in[3] == 255);
        CHECK(empty[3] == 0);
        CHECK(sheet.rgba[((c->y + 16) * sheet.w + c->x - 1) * 4 + 3] == 255);   /* the edge goes on outside */
        if (style == PE_HDM_SMOOTH) pe_hdm_free(&sheet);
    }
    const float x = (float)sheet.cell[0].x, y = (float)sheet.cell[0].y;
    CHECK(pe_hdm_find(&sheet, 7, 0, CLUT, 16, 32, 32, 40, 16, 8, r));
    CHECK(near(r[0], x) && near(r[1], y) && near(r[2], x + 64) && near(r[3], y + 32));
    CHECK(pe_hdm_find(&sheet, 7, 0, CLUT, 31, 32, 15, 40, 16, 8, r));            /* mirrored */
    CHECK(near(r[0], x + 64) && near(r[2], x));
    CHECK(pe_hdm_find(&sheet, 7, 0, CLUT, 20, 32, 24, 40, 4, 8, r));             /* a part */
    CHECK(near(r[0], x + 16) && near(r[2], x + 32));
    CHECK(pe_hdm_find(&sheet, 7, 0, CLUT, 20, 32, 20, 40, 90, 8, r));            /* one column, stretched */
    CHECK(near(r[0], x + 18) && near(r[2], x + 18));
    CHECK(!pe_hdm_find(&sheet, 7, 0, CLUT, 24, 32, 40, 40, 16, 8, r));           /* past its side */
    CHECK(!pe_hdm_find(&sheet, 7, 0, CLUT + 1, 16, 32, 32, 40, 16, 8, r));
    CHECK(!pe_hdm_find(&sheet, 6, 0, CLUT, 16, 32, 32, 40, 16, 8, r));
    CHECK(!pe_hdm_find(&sheet, 7, 1, CLUT, 16, 32, 32, 40, 16, 8, r));
    pe_hdm_free(&sheet);
    puts(s_failed ? "FAIL" : "ok");
    return s_failed;
}
