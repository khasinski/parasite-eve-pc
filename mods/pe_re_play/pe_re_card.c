/* RE2's typewriter save screen as one picture (pe_re_card.h). Positions from Bio2/prog/MEM_CARD.C:
 * Card_mess_disp (SEL_SLOT, FILE_SEL, SAVE), Cardaccess_init (the file panel) and Wslot_check. */
#include "pe_re_card.h"

#include <stdlib.h>
#include <string.h>

enum { GLYPH = 14, PER_ROW = 18, GLYPH_TOP = 0x1C, PROPORTIONAL = 0x57, SPACE_ADVANCE = 5 };
enum { CODE_UP = 0x9C, CODE_DOWN = 11, CODE_DOT = 1 };

/* RE2's character codes below 96 (the room text table, mods/import/world/pe_imp_rdt.c): code k is
 * k_ascii[k]; '\0' where the code isn't a plain ASCII character. */
static const char k_ascii[96] = {
    ' ', '.', 0,   0,   0,   '(', ')', 0,   0,   0,   0,   0,   '0', '1', '2', '3',
    '4', '5', '6', '7', '8', '9', ':', 0,   ',', '"', '!', '?', 0,   'A', 'B', 'C',
    'D', 'E', 'F', 'G', 'H', 'I', 'J', 'K', 'L', 'M', 'N', 'O', 'P', 'Q', 'R', 'S',
    'T', 'U', 'V', 'W', 'X', 'Y', 'Z', '[', '/', ']', '\'', '-', 0,  'a', 'b', 'c',
    'd', 'e', 'f', 'g', 'h', 'i', 'j', 'k', 'l', 'm', 'n', 'o', 'p', 'q', 'r', 's',
    't', 'u', 'v', 'w', 'x', 'y', 'z', 0,   0,   0,   0,   0,   0,   0,   0,   0,
};

uint8_t pe_re_card_code(char c) {
    if (!c || c == ' ') return 0;
    for (int k = 1; k < 96; k++) if (k_ascii[k] == c) return (uint8_t)k;
    return 0;
}

static uint16_t to15(const uint8_t *rgba) {
    return (uint16_t)(rgba[0] >> 3 | (rgba[1] >> 3) << 5 | (rgba[2] >> 3) << 10 | 0x8000);
}

static int glyph_fits(const PeReCardArt *art, unsigned code) {
    return (code % PER_ROW) * GLYPH + GLYPH <= art->font_w && (code / PER_ROW) * GLYPH + GLYPH_TOP + GLYPH <= art->font_h;
}

int pe_re_card_art_init(PeReCardArt *art, const uint8_t *bg_rgba, unsigned bg_w, unsigned bg_h,
                        uint8_t *font_rgba, unsigned font_w, unsigned font_h) {
    memset(art, 0, sizeof *art);
    if (!bg_rgba || bg_w != PE_RE_CARD_W || bg_h != PE_RE_CARD_H || !font_rgba || font_w < PER_ROW * GLYPH ||
        font_h < (CODE_UP / PER_ROW) * GLYPH + GLYPH_TOP + GLYPH)
        return -1;
    for (unsigned i = 0; i < PE_RE_CARD_W * PE_RE_CARD_H; i++) art->bg[i] = to15(bg_rgba + 4 * i);
    art->font = font_rgba, art->font_w = font_w, art->font_h = font_h;
    /* Each glyph's ink, column by column: where it starts in its cell and how far the next starts. */
    for (unsigned code = 0; code < 256; code++) {
        art->advance[code] = GLYPH;
        if (code >= PROPORTIONAL || !glyph_fits(art, code)) continue;
        const unsigned u = (code % PER_ROW) * GLYPH, v = (code / PER_ROW) * GLYPH + GLYPH_TOP;
        int first = -1, last = -1;
        for (int x = 0; x < GLYPH; x++)
            for (int y = 0; y < GLYPH; y++)
                if (font_rgba[4 * ((v + y) * font_w + u + x) + 3]) {
                    if (first < 0) first = x;
                    last = x;
                    break;
                }
        if (first < 0) {
            art->advance[code] = SPACE_ADVANCE;
            continue;
        }
        art->left[code] = (uint8_t)first;
        art->advance[code] = (uint8_t)(last - first + 2);
    }
    return 0;
}

void pe_re_card_art_free(PeReCardArt *art) {
    free(art->font);
    art->font = NULL;
}

int pe_re_card_width(const PeReCardArt *art, const char *text) {
    int w = 0;
    for (; *text; text++) w += art->advance[pe_re_card_code(*text)];
    return w;
}

static int centred(const PeReCardArt *art, const char *text) {
    return (PE_RE_CARD_W - pe_re_card_width(art, text)) >> 1;   /* Mess_center_x */
}

static void glyph(const PeReCardArt *art, uint16_t *out, int x, int y, unsigned code) {
    if (!glyph_fits(art, code)) return;
    const unsigned u = (code % PER_ROW) * GLYPH, v = (code / PER_ROW) * GLYPH + GLYPH_TOP;
    for (int gy = 0; gy < GLYPH; gy++)
        for (int gx = 0; gx < GLYPH; gx++) {
            const int sx = x + gx, sy = y + gy;
            if (sx < 0 || sy < 0 || sx >= PE_RE_CARD_W || sy >= PE_RE_CARD_H) continue;
            const uint8_t *p = art->font + 4 * ((v + gy) * art->font_w + u + gx);
            if (p[3]) out[sy * PE_RE_CARD_W + sx] = to15(p);
        }
}

/* Mess_print with attribute 0x4000: each glyph drawn its blank left columns further left. */
static void print(const PeReCardArt *art, uint16_t *out, int x, int y, const char *text) {
    for (; *text; text++) {
        const uint8_t code = pe_re_card_code(*text);
        if (code) glyph(art, out, x - art->left[code], y, code);
        x += art->advance[code];
    }
}

/* The cursor: a small arrow pointing at the row (see pe_re_card.h). */
static void cursor(uint16_t *out, int x, int y) {
    for (int r = 0; r < 9; r++) {
        const int len = r < 5 ? r + 1 : 9 - r;
        for (int c = 0; c < len; c++) {
            const int sx = x + c, sy = y + 3 + r;
            if (sx >= 0 && sy >= 0 && sx < PE_RE_CARD_W && sy < PE_RE_CARD_H) out[sy * PE_RE_CARD_W + sx] = 0xFFFF;
        }
    }
}

/* The darker panel behind the files (Cardaccess_init's Bg_rect, faded in by Card_mess_disp). */
static void darken(uint16_t *out, int x, int y, int w, int h) {
    for (int sy = y; sy < y + h; sy++)
        for (int sx = x; sx < x + w; sx++) {
            if (sx < 0 || sy < 0 || sx >= PE_RE_CARD_W || sy >= PE_RE_CARD_H) continue;
            uint16_t *p = &out[sy * PE_RE_CARD_W + sx];
            const unsigned r = (*p & 31) >> 1, g = (*p >> 5 & 31) >> 1, b = (*p >> 10 & 31) >> 1;
            *p = (uint16_t)(r | g << 5 | b << 10 | 0x8000);
        }
}

static void choose_card(const PeReCardArt *art, const PeReCardView *view, uint16_t *out) {
    const char *head = view->load ? "Load from card 1 or 2" : "Save on card 1 or 2";
    const char *skip = view->load ? "Do not load" : "Do not save";
    print(art, out, centred(art, head), 0x40, head);
    const int x = centred(art, "Memory card 2");
    print(art, out, x, 0x60, "Memory card 1");
    print(art, out, x, 0x78, "Memory card 2");
    print(art, out, x, 0x90, skip);
    if (view->busy) {
        print(art, out, centred(art, "Checking memory card/s"), 0xB2, "Checking memory card/s");
        return;
    }
    if (view->cursor >= 0 && view->cursor <= 2) cursor(out, x - 0x10, view->cursor * 0x18 + 0x60);
}

/* The file's number, two digits with a blank for a leading zero, then its full stop. */
static void file_number(const PeReCardArt *art, uint16_t *out, int x0, int y, int no) {
    char number[3] = {no + 1 >= 10 ? (char)('0' + (no + 1) / 10) : ' ', (char)('0' + (no + 1) % 10), 0};
    print(art, out, x0 + 2, y, number);
    glyph(art, out, x0 + 0x19, y, CODE_DOT);
}

/* MEM_CARD.C's Save_area names (its messages 43-63, Mess_text read as RE2's character codes). */
static const char *const k_areas[] = {
    "Waiting Room", "Hall", "Dark Room", "Storeroom L", "Storeroom R", "Control Room1", "Control Room2",
    "Water Pool", "Factory", "Pump Room", "Security Room", "Monitor Room", "Gun Shop", "Cabin", "Train",
    "Scenario 1st", "Scenario 2nd", "4th Survivor", "EX Battle 1", "EX Battle 2", "EX Battle 3"};

/* Card_mess_disp's file row for a save that keeps RE2's fields: the name (messages 31-34, "LeonA  " to
 * "ClaireB"), then at the widest name's width message 42 "/00/" with Save_cnt's tens and units added to
 * its two zeros (as character codes, so past 99 the tens run on past '9' as the game's do), then the
 * area's name. */
static void game_row(const PeReCardArt *art, uint16_t *out, int x, int y, int name_w, const PeReCardFile *f) {
    static const char *const names[4] = {"LeonA", "ClaireA", "LeonB", "ClaireB"};
    print(art, out, x, y, names[(f->scenario_b ? 2 : 0) + (f->player ? 1 : 0)]);
    x += name_w;
    const unsigned zero = pe_re_card_code('0');
    const unsigned codes[4] = {pe_re_card_code('/'), zero + f->count / 10u, zero + f->count % 10u, pe_re_card_code('/')};
    for (int i = 0; i < 4; i++) {
        const unsigned code = codes[i] & 0xFF;
        if (code) glyph(art, out, x - art->left[code], y, code);
        x += art->advance[code];
    }
    if (f->area < sizeof k_areas / sizeof *k_areas) print(art, out, x, y, k_areas[f->area]);
}

static void files(const PeReCardArt *art, const PeReCardView *view, uint16_t *out) {
    const int name_w = pe_re_card_width(art, "ClaireB");          /* message 0x22, the widest name */
    const int x0 = (0x68 - name_w) / 2;
    darken(out, x0 - 4, 0x32, name_w + 0xE2, 0x6A);
    const char *card = view->port ? "Memory card 2" : "Memory card 1";
    print(art, out, centred(art, card), 0x14, card);
    for (int i = 0; i < 5; i++) {
        const int no = view->top + i, y = 0x38 + i * 0x14;
        if (no < 0 || no >= PE_RE_CARD_FILES) continue;
        file_number(art, out, x0, y, no);
        const PeReCardFile *f = &view->files[no];
        switch (f->state) {
        case PE_RE_CARD_REPLAY:
            if (f->known) {
                game_row(art, out, x0 + 0x25, y, name_w, f);
                break;
            }
            print(art, out, x0 + 0x25, y, f->player ? "Claire" : "Leon");
            print(art, out, x0 + 0x25 + name_w, y, f->place);
            break;
        case PE_RE_CARD_OTHER: print(art, out, x0 + 0x25, y, "Other data"); break;
        case PE_RE_CARD_UNUSABLE: print(art, out, x0 + 0x25, y, "Can't use"); break;
        default: print(art, out, x0 + 0x25, y, "No Data"); break;
        }
    }
    if (view->busy) {
        const char *now = view->load ? "Now loading..." : "Now Saving...";
        print(art, out, centred(art, now), 0xB2, now);
        print(art, out, centred(art, "Don't pull out the memory card"), 0xC0, "Don't pull out the memory card");
    } else if (view->cursor >= view->top && view->cursor < view->top + 5) {
        cursor(out, x0 - 7, 0x38 + (view->cursor - view->top) * 0x14);
    }
    if (!view->blink) {
        if (view->top > 0) glyph(art, out, 0x99, 0x24, CODE_UP);
        if (view->top < PE_RE_CARD_FILES - 5) glyph(art, out, 0x99, 0x9C, CODE_DOWN);
    }
}

void pe_re_card_draw(const PeReCardArt *art, const PeReCardView *view, uint16_t out[PE_RE_CARD_W * PE_RE_CARD_H]) {
    memcpy(out, art->bg, sizeof art->bg);
    if (view->port < 0) choose_card(art, view, out);
    else files(art, view, out);
}
