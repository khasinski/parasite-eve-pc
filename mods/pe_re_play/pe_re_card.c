/* RE2's typewriter save screen as one picture (pe_re_card.h). Positions from Bio2/prog/MEM_CARD.C:
 * Card_mess_disp (SEL_SLOT, FILE_SEL, SAVE), Cardaccess_init (the file panel) and Wslot_check. */
#include "pe_re_card.h"

#include <stdlib.h>
#include <string.h>

enum { GLYPH = 14, PER_ROW = 18, GLYPH_TOP = 0x1C, PROPORTIONAL = 0x57, SPACE_ADVANCE = 5 };
enum { CODE_UP = 0x9C, CODE_DOWN = 11, CODE_DOT = 1, CODE_CURSOR = 2 };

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

/* MOJIDISP.C's msg_space for codes below 0x57: per code, how far left of the pen its 14 x 14 cell is
 * drawn, then how far the pen moves (Mess_print with attribute 0x4000; Mess_width adds the second). */
static const uint8_t k_msg_space[PROPORTIONAL * 2] = {
    0x00, 0x08, 0x02, 0x05, 0x04, 0x07, 0x04, 0x06, 0x05, 0x06, 0x05, 0x07, 0x03, 0x07, 0x03, 0x08,
    0x04, 0x07, 0x06, 0x08, 0x01, 0x08, 0x02, 0x0A, 0x01, 0x0C, 0x01, 0x0C, 0x01, 0x0C, 0x01, 0x0C,
    0x01, 0x0C, 0x01, 0x0C, 0x01, 0x0C, 0x01, 0x0C, 0x01, 0x0C, 0x01, 0x0C, 0x04, 0x07, 0x00, 0x0E,
    0x02, 0x05, 0x02, 0x0B, 0x04, 0x06, 0x02, 0x0A, 0x01, 0x0D, 0x00, 0x0E, 0x01, 0x0D, 0x01, 0x0C,
    0x01, 0x0C, 0x01, 0x0C, 0x02, 0x0B, 0x01, 0x0D, 0x00, 0x0E, 0x04, 0x07, 0x01, 0x0D, 0x01, 0x0D,
    0x01, 0x0D, 0x00, 0x0F, 0x00, 0x0E, 0x01, 0x0C, 0x01, 0x0C, 0x00, 0x0D, 0x00, 0x0E, 0x01, 0x0C,
    0x01, 0x0D, 0x01, 0x0D, 0x01, 0x0D, 0x00, 0x0F, 0x01, 0x0D, 0x01, 0x0D, 0x01, 0x0D, 0x03, 0x08,
    0x00, 0x0F, 0x03, 0x08, 0x04, 0x07, 0x00, 0x0E, 0x00, 0x0E, 0x02, 0x0A, 0x02, 0x0A, 0x03, 0x09,
    0x02, 0x0A, 0x03, 0x09, 0x03, 0x09, 0x02, 0x0A, 0x02, 0x0B, 0x04, 0x06, 0x04, 0x06, 0x02, 0x0B,
    0x04, 0x06, 0x00, 0x0E, 0x02, 0x0B, 0x02, 0x0A, 0x02, 0x0A, 0x02, 0x0A, 0x03, 0x08, 0x03, 0x09,
    0x03, 0x08, 0x02, 0x0B, 0x02, 0x0B, 0x00, 0x0E, 0x02, 0x0B, 0x02, 0x0B, 0x03, 0x09,
};

static int glyph_inked(const PeReCardArt *art, unsigned code) {
    const unsigned u = (code % PER_ROW) * GLYPH, v = (code / PER_ROW) * GLYPH + GLYPH_TOP;
    for (unsigned y = 0; y < GLYPH; y++)
        for (unsigned x = 0; x < GLYPH; x++)
            if (art->font[4 * ((v + y) * art->font_w + u + x) + 3]) return 1;
    return 0;
}

/* RE2's message font, and not another picture of its size: nothing at the space, ink at each letter. */
static int has_letters(const PeReCardArt *art) {
    if (glyph_inked(art, 0)) return 0;
    for (unsigned code = 1; code < 96; code++) {
        const char c = k_ascii[code];
        if (((c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z')) && !glyph_inked(art, code)) return 0;
    }
    return 1;
}

int pe_re_card_art_init(PeReCardArt *art, const uint8_t *bg_rgba, unsigned bg_w, unsigned bg_h,
                        uint8_t *font_rgba, unsigned font_w, unsigned font_h) {
    memset(art, 0, sizeof *art);
    if (!bg_rgba || bg_w != PE_RE_CARD_W || bg_h != PE_RE_CARD_H || !font_rgba || font_w < PER_ROW * GLYPH ||
        font_h < (CODE_UP / PER_ROW) * GLYPH + GLYPH_TOP + GLYPH)
        return -1;
    for (unsigned i = 0; i < PE_RE_CARD_W * PE_RE_CARD_H; i++) art->bg[i] = to15(bg_rgba + 4 * i);
    art->font = font_rgba, art->font_w = font_w, art->font_h = font_h;
    if (!has_letters(art)) {
        art->font = NULL;                           /* still the caller's */
        return -1;
    }
    for (unsigned code = 0; code < 256; code++) {
        art->advance[code] = GLYPH;
        if (code >= PROPORTIONAL) continue;
        art->left[code] = k_msg_space[2 * code];
        art->advance[code] = k_msg_space[2 * code + 1];
    }
    return 0;
}

int pe_re_card_art_colour(PeReCardArt *art, int col, uint8_t *rgba, unsigned w, unsigned h) {
    if (col < 0 || col >= PE_RE_CARD_COLOURS || !rgba || w != art->font_w || h != art->font_h) return -1;
    free(art->colour[col]);
    art->colour[col] = rgba;
    return 0;
}

void pe_re_card_art_free(PeReCardArt *art) {
    free(art->font);
    art->font = NULL;
    for (int i = 0; i < PE_RE_CARD_COLOURS; i++) free(art->colour[i]), art->colour[i] = NULL;
}

int pe_re_card_width(const PeReCardArt *art, const char *text) {
    int w = 0;
    for (; *text; text++) w += art->advance[pe_re_card_code(*text)];
    return w;
}

static int centred(const PeReCardArt *art, const char *text) {
    return (PE_RE_CARD_W - pe_re_card_width(art, text)) >> 1;   /* Mess_center_x */
}

static void glyph_in(const PeReCardArt *art, uint16_t *out, int x, int y, unsigned code, int col) {
    if (!glyph_fits(art, code)) return;
    const uint8_t *font = col > 0 && col < PE_RE_CARD_COLOURS && art->colour[col] ? art->colour[col] : art->font;
    const unsigned u = (code % PER_ROW) * GLYPH, v = (code / PER_ROW) * GLYPH + GLYPH_TOP;
    for (int gy = 0; gy < GLYPH; gy++)
        for (int gx = 0; gx < GLYPH; gx++) {
            const int sx = x + gx, sy = y + gy;
            if (sx < 0 || sy < 0 || sx >= PE_RE_CARD_W || sy >= PE_RE_CARD_H) continue;
            const uint8_t *p = font + 4 * ((v + gy) * art->font_w + u + gx);
            if (p[3]) out[sy * PE_RE_CARD_W + sx] = to15(p);
        }
}

static void glyph(const PeReCardArt *art, uint16_t *out, int x, int y, unsigned code) {
    glyph_in(art, out, x, y, code, 0);
}

/* Mess_print with attribute 0x4000 in colour `col`: each glyph drawn msg_space's left further left. */
static void print_in(const PeReCardArt *art, uint16_t *out, int x, int y, const char *text, int col) {
    for (; *text; text++) {
        const uint8_t code = pe_re_card_code(*text);
        if (code) glyph_in(art, out, x - art->left[code], y, code, col);
        x += art->advance[code];
    }
}

static void print(const PeReCardArt *art, uint16_t *out, int x, int y, const char *text) {
    print_in(art, out, x, y, text, 0);
}

/* Cursor_disp: Print14's "&" (colour 0, no proportional spacing), which lands on the message font's
 * glyph 2 (moji_trans_14: u = 0x26 % 18 x 14, v = 0x26 / 18 x 14), shown while Blink_phase is 0. */
static void cursor(const PeReCardArt *art, const PeReCardView *view, uint16_t *out, int x, int y) {
    if (!view->cursor_blink) glyph(art, out, x, y, CODE_CURSOR);
}

/* Fade 3 over the files (Cardaccess_init's Bg_rect): an additive tile of Bg_kido in each channel, which
 * the GPU takes as Bg_kido >> 3 in 15-bit colour. It's drawn after the text (ordering table entry 1,
 * walked last), so the text in it brightens too. */
static void brighten(uint16_t *out, int x, int y, int w, int h, int kido) {
    const unsigned add = (unsigned)(kido < 0 ? 0 : kido > 0x1E ? 0x1E : kido) >> 3;
    if (!add) return;
    for (int sy = y; sy < y + h; sy++)
        for (int sx = x; sx < x + w; sx++) {
            if (sx < 0 || sy < 0 || sx >= PE_RE_CARD_W || sy >= PE_RE_CARD_H) continue;
            uint16_t *p = &out[sy * PE_RE_CARD_W + sx];
            unsigned r = (*p & 31) + add, g = (*p >> 5 & 31) + add, b = (*p >> 10 & 31) + add;
            r = r > 31 ? 31 : r, g = g > 31 ? 31 : g, b = b > 31 ? 31 : b;
            *p = (uint16_t)(r | g << 5 | b << 10 | (*p & 0x8000));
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
    if (view->cursor >= 0 && view->cursor <= 2) cursor(art, view, out, x - 0x10, view->cursor * 0x18 + 0x60);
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
 * area's name. Only the name takes the file's colour (name_colour). */
static void game_row(const PeReCardArt *art, uint16_t *out, int x, int y, int name_w, const PeReCardFile *f, int col) {
    static const char *const names[4] = {"LeonA", "ClaireA", "LeonB", "ClaireB"};
    print_in(art, out, x, y, names[(f->scenario_b ? 2 : 0) + (f->player ? 1 : 0)], col);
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

/* Card_mess_disp's Col for a file's name: Claire 2, Leon 4, 0 for an Easy game (STAT_EASY_MODE). */
static int name_colour(const PeReCardFile *f) {
    if (f->easy) return 0;
    return f->player ? 2 : 4;
}

/* Card_blink_head: message 66 "Original" or 67 "Arrange" at x 0x16, a line lower while Mark_pulse is 8
 * or more ((pulse << 24) >> 27). */
static void mark(const PeReCardArt *art, const PeReCardView *view, uint16_t *out) {
    if (view->mark < 0) return;
    print(art, out, 0x16, 0x24 + ((view->mark_pulse & 0xFF) >> 3), view->mark ? "Arrange" : "Original");
}

static void files(const PeReCardArt *art, const PeReCardView *view, uint16_t *out) {
    const int name_w = pe_re_card_width(art, "ClaireB");          /* message 0x22, the widest name */
    const int x0 = (0x68 - name_w) / 2;
    mark(art, view, out);
    const int empty_col = view->full ? 3 : 0;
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
                game_row(art, out, x0 + 0x25, y, name_w, f, name_colour(f));
                break;
            }
            print_in(art, out, x0 + 0x25, y, f->player ? "Claire" : "Leon", name_colour(f));
            print(art, out, x0 + 0x25 + name_w, y, f->place);
            break;
        case PE_RE_CARD_OTHER: print_in(art, out, x0 + 0x25, y, "Other data", empty_col); break;
        case PE_RE_CARD_UNUSABLE: print_in(art, out, x0 + 0x25, y, "Can't use", empty_col); break;
        default: print_in(art, out, x0 + 0x25, y, "No Data", empty_col); break;
        }
    }
    brighten(out, x0 - 4, 0x32, name_w + 0xE2, 0x6A, view->panel);
    if (view->busy) {
        const char *now = view->load ? "Now loading..." : "Now Saving...";
        print(art, out, centred(art, now), 0xB2, now);
        print(art, out, centred(art, "Don't pull out the memory card"), 0xC0, "Don't pull out the memory card");
    } else if (view->cursor >= view->top && view->cursor < view->top + 5) {
        cursor(art, view, out, x0 - 7, 0x38 + (view->cursor - view->top) * 0x14);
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
