/* RE2's typewriter save screen as one picture (mods/pe_re_play/pe_re_card.c), on a made-up background
 * and font: msg_space's glyph widths, the text where MEM_CARD.C puts it, the cursor (glyph 2) and its
 * blink, the scroll arrows, the file rows and their name colours, the brightened panel and the
 * Original / Arrange mark. No disc needed. */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pe_re_card.h"

enum { FW = 256, FH = 256, GL = 14 };

static uint8_t *bg_rgba(void) {
    uint8_t *p = calloc(PE_RE_CARD_W * PE_RE_CARD_H, 4);
    for (int i = 0; i < PE_RE_CARD_W * PE_RE_CARD_H; i++) p[4 * i + 2] = 0x80, p[4 * i + 3] = 255;   /* dark blue */
    return p;
}

/* A font where glyph k (k > 0) is a solid bar 2 + k % 7 pixels wide, starting 3 columns in. */
static uint8_t *font_rgba(void) {
    uint8_t *f = calloc(FW * FH, 4);
    for (unsigned code = 1; code < 0xA0; code++) {
        const unsigned u = (code % 18) * GL, v = (code / 18) * GL + 0x1C;
        if (v + GL > FH) break;
        for (unsigned y = 2; y < 12; y++)
            for (unsigned x = 3; x < 3 + 2 + code % 7; x++) {
                uint8_t *p = f + 4 * ((v + y) * FW + u + x);
                p[0] = p[1] = p[2] = 0xF8, p[3] = 255;
            }
    }
    return f;
}

static int white(const uint16_t *out, int x, int y) { return out[y * PE_RE_CARD_W + x] == 0xFFFF; }

static int any_white(const uint16_t *out, int x0, int y0, int x1, int y1) {
    for (int y = y0; y < y1; y++)
        for (int x = x0; x < x1; x++)
            if (white(out, x, y)) return 1;
    return 0;
}

int main(void) {
    assert(pe_re_card_code('0') == 12 && pe_re_card_code('A') == 0x1D && pe_re_card_code('a') == 0x3D);
    assert(pe_re_card_code(' ') == 0 && pe_re_card_code('#') == 0);

    PeReCardArt *art = calloc(1, sizeof *art);
    uint8_t *bg = bg_rgba();
    assert(pe_re_card_art_init(art, bg, 100, 100, font_rgba(), FW, FH) == -1);   /* not 320 x 240 */
    /* A picture of the right size that isn't the letters (RE2's kanji page): turned down, not drawn. */
    uint8_t *kanji = malloc(FW * FH * 4);
    memset(kanji, 0xF8, FW * FH * 4);
    assert(pe_re_card_art_init(art, bg, PE_RE_CARD_W, PE_RE_CARD_H, kanji, FW, FH) == -1 && !art->font);
    memset(kanji, 0, FW * FH * 4);
    assert(pe_re_card_art_init(art, bg, PE_RE_CARD_W, PE_RE_CARD_H, kanji, FW, FH) == -1 && !art->font);
    free(kanji);
    uint8_t *font = font_rgba();
    assert(pe_re_card_art_init(art, bg, PE_RE_CARD_W, PE_RE_CARD_H, font, FW, FH) == 0);
    /* MOJIDISP.C's msg_space: 'A' (0x1D) {1, 0x0D}, a space {0, 8}, 'i' (0x45) {4, 6}; past 0x57, 14 */
    assert(art->left[0x1D] == 1 && art->advance[0x1D] == 0x0D);
    assert(art->left[0] == 0 && art->advance[0] == 8 && art->advance[0x9C] == 14);
    assert(art->left[0x45] == 4 && art->advance[0x45] == 6);
    assert(pe_re_card_width(art, "AB") == art->advance[0x1D] + art->advance[0x1E]);

    uint16_t *out = malloc(sizeof(uint16_t) * PE_RE_CARD_W * PE_RE_CARD_H);
    PeReCardView v = {0};
    v.port = -1, v.cursor = 1, v.mark = -1;
    pe_re_card_draw(art, &v, out);
    assert(out[0] == (0x8000 | 0x10 << 10));                                        /* the background */
    /* "Memory card 1" left-aligned with "Memory card 2", centred, at y 0x60; the cursor 0x10 to its left. */
    const int x = (PE_RE_CARD_W - pe_re_card_width(art, "Memory card 2")) / 2;
    assert(any_white(out, x, 0x60, x + 20, 0x60 + GL));
    assert(any_white(out, x - 0x10, 0x78, x - 0x10 + 6, 0x78 + GL));                 /* cursor on card 2 */
    assert(!any_white(out, x - 0x10, 0x60, x - 0x10 + 6, 0x60 + GL));
    assert(!any_white(out, 0, 0xB2, PE_RE_CARD_W, 0xB2 + GL));                      /* not checking */
    v.busy = 1;
    pe_re_card_draw(art, &v, out);
    assert(any_white(out, 0, 0xB2, PE_RE_CARD_W, 0xB2 + GL));                       /* "Checking memory card/s" */
    assert(!any_white(out, x - 0x10, 0x78, x - 0x10 + 6, 0x78 + GL));                /* no cursor while busy */

    /* The files: five rows from the top one, 0x14 apart from 0x38; arrows while there are more. */
    memset(&v, 0, sizeof v);
    v.port = 0, v.top = 3, v.cursor = 4, v.mark = -1;
    v.files[3].state = PE_RE_CARD_REPLAY, v.files[3].player = 1;
    snprintf(v.files[3].place, sizeof v.files[3].place, "%s", "Main Hall");
    v.files[5].state = PE_RE_CARD_OTHER;
    pe_re_card_draw(art, &v, out);
    const int name_w = pe_re_card_width(art, "ClaireB"), x0 = (0x68 - name_w) / 2;
    assert(any_white(out, x0 + 0x25, 0x38, x0 + 0x25 + name_w, 0x38 + GL));         /* "Claire" on file 4 */
    assert(any_white(out, x0 + 0x25 + name_w, 0x38, PE_RE_CARD_W, 0x38 + GL));       /* where it was made */
    assert(any_white(out, x0 - 7, 0x38 + 0x14, x0 - 1, 0x38 + 0x14 + GL));           /* cursor on file 5 */
    assert(!any_white(out, x0 - 7, 0x38, x0 - 1, 0x38 + GL));
    assert(any_white(out, 0x99, 0x24, 0x99 + GL, 0x24 + GL));                        /* more above */
    assert(any_white(out, 0x99, 0x9C, 0x99 + GL, 0x9C + GL));                        /* more below */
    assert(any_white(out, 0, 0x14, PE_RE_CARD_W, 0x14 + GL));                         /* "Memory card 1" */
    /* The panel behind the files: unchanged at Bg_kido 0, then 0x1E >> 3 = 3 brighter in each channel. */
    assert(out[(0x32 + 1) * PE_RE_CARD_W + x0] == out[0]);
    v.panel = 0x1E;
    pe_re_card_draw(art, &v, out);
    assert(out[(0x32 + 1) * PE_RE_CARD_W + x0] == (0x8000 | 3 | 3 << 5 | (0x10 + 3) << 10));
    assert(out[0x30 * PE_RE_CARD_W + x0] == out[0]);
    v.panel = 0;
    /* The cursor blinks off with Blink_phase 1. */
    v.cursor_blink = 1;
    pe_re_card_draw(art, &v, out);
    assert(!any_white(out, x0 - 7, 0x38 + 0x14, x0 - 1, 0x38 + 0x14 + GL));
    v.cursor_blink = 0;
    /* Claire's name in colour 2, where that colour's font is given; Easy keeps colour 0. */
    {
        uint8_t *red = font_rgba();
        for (int i = 0; i < FW * FH; i++) if (red[4 * i + 3]) red[4 * i + 1] = red[4 * i + 2] = 0;
        assert(pe_re_card_art_colour(art, 2, red, FW, FH) == 0);
        assert(pe_re_card_art_colour(art, 9, red, FW, FH) == -1);
        const uint16_t red15 = 0x8000 | 0x1F;
        int reds = 0;
        pe_re_card_draw(art, &v, out);
        for (int y = 0x38; y < 0x38 + GL; y++)
            for (int x = x0 + 0x20; x < x0 + 0x25 + name_w; x++) reds += out[y * PE_RE_CARD_W + x] == red15;
        assert(reds > 0);
        assert(!any_white(out, x0 + 0x20, 0x38, x0 + 0x25 + name_w - 14, 0x38 + GL));
        v.files[3].easy = 1;
        pe_re_card_draw(art, &v, out);
        reds = 0;
        for (int y = 0x38; y < 0x38 + GL; y++)
            for (int x = 0; x < PE_RE_CARD_W; x++) reds += out[y * PE_RE_CARD_W + x] == red15;
        assert(reds == 0);
        v.files[3].easy = 0;
    }
    /* Card_blink_head: "Arrange" at x 0x16, y 0x24, a line lower from Mark_pulse 8. */
    assert(!any_white(out, 0x10, 0x24, 0x60, 0x24 + GL));
    v.mark = 1;
    pe_re_card_draw(art, &v, out);
    assert(any_white(out, 0x10, 0x24, 0x60, 0x24 + GL));
    int top0 = -1, top1 = -1;
    for (int y = 0x20; y < 0x40 && top0 < 0; y++) if (any_white(out, 0x10, y, 0x60, y + 1)) top0 = y;
    v.mark_pulse = 8;
    pe_re_card_draw(art, &v, out);
    for (int y = 0x20; y < 0x40 && top1 < 0; y++) if (any_white(out, 0x10, y, 0x60, y + 1)) top1 = y;
    assert(top1 == top0 + 1);
    v.mark = -1, v.mark_pulse = 0;
    /* A version 4 save: RE2's own row ("ClaireB/12/Hall"), the same place the old row's text took. */
    {
        uint16_t *before = malloc(sizeof(uint16_t) * PE_RE_CARD_W * PE_RE_CARD_H);
        memcpy(before, out, sizeof(uint16_t) * PE_RE_CARD_W * PE_RE_CARD_H);
        v.files[3].known = 1, v.files[3].scenario_b = 1, v.files[3].count = 12, v.files[3].area = 1;
        pe_re_card_draw(art, &v, out);
        assert(any_white(out, x0 + 0x25 + name_w, 0x38, PE_RE_CARD_W, 0x38 + GL));
        assert(memcmp(before, out, sizeof(uint16_t) * PE_RE_CARD_W * PE_RE_CARD_H));
        v.files[3].known = 0;
        pe_re_card_draw(art, &v, out);
        free(before);
    }
    v.blink = 1;
    pe_re_card_draw(art, &v, out);
    assert(!any_white(out, 0x99, 0x24, 0x99 + GL, 0x24 + GL));                       /* blinked off */
    v.blink = 0, v.top = 10, v.cursor = 14;
    pe_re_card_draw(art, &v, out);
    assert(!any_white(out, 0x99, 0x9C, 0x99 + GL, 0x9C + GL));                       /* the last five: none below */
    v.busy = 1;
    pe_re_card_draw(art, &v, out);
    assert(any_white(out, 0, 0xB2, PE_RE_CARD_W, 0xB2 + GL) && any_white(out, 0, 0xC0, PE_RE_CARD_W, 0xC0 + GL));
    assert(!any_white(out, x0 - 7, 0x38 + 4 * 0x14, x0 - 1, 0x38 + 4 * 0x14 + GL));  /* no cursor while saving */

    pe_re_card_art_free(art);
    free(art);
    free(out);
    free(bg);
    puts("re card: ok");
    return 0;
}
