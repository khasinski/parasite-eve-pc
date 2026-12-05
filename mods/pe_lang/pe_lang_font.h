#ifndef PE_LANG_FONT_H
#define PE_LANG_FONT_H

/* The Latin Extended glyphs (é, ñ, ß, « ...), made from the game's own letters when the dialogue
 * font goes to VRAM: localization/petext/latin.py defines them, pe_lang_latin.h is its table. */

#include "pe_lang_latin.h"

#define PE_FONT_CELL 12
#define PE_FONT_COLUMNS 21
#define PE_LETTER_OP_TALL 4             /* room for a mark above an ascender, as on a capital */

/* One glyph's 144 pixels (0 empty, 1 stroke, 2 shadow) from its base letter's cell (NULL for a
 * drawn sign); the same steps as latin.compose. */
void pe_lang_font_compose(const PeLatinGlyph *glyph, const unsigned char *base, unsigned char *out);

/* Write every Latin glyph into a 4-bit font page (`stride` bytes a row, 21 cells a row), each in
 * the cell of its code and only where that cell is empty, reading base letters from the same
 * page. Returns how many were written; nothing else in the page changes. */
int pe_lang_font_fill(unsigned char *pixels, unsigned stride, unsigned height);

/* The dialogue box's advance of a Latin code (the base letter's from `base_widths`, or for a drawn
 * sign its ink width + 2), and its menu metrics byte (the base letter's, or the width in the
 * high nibble for a drawn sign). */
unsigned pe_lang_font_advance(const PeLatinGlyph *glyph, const unsigned char *base_advance);
unsigned char pe_lang_font_metric(const PeLatinGlyph *glyph, const unsigned char *base_metrics);

/* A letter from a pack's own table (localization/petext/letters.py): 80 bytes of u32 character,
 * code, advance, base code, ops, then 72 bytes. With base code FF the rest is the letter itself,
 * packed like a CJK record and the advance its own. Otherwise it starts from the game's letter
 * `base`, the rest holds three PeLatinMark, and the advance is what it adds to that letter's. The
 * pack carries no game art, so this runs on the player's own font page. */
void pe_lang_letter_compose(const unsigned char *record, const unsigned char *base, unsigned char *out);

/* Write `count` records into a 4-bit font page, reading base letters from it. A letter takes its
 * code's cell whatever was composed there: the code is the pack's now. Returns how many. */
int pe_lang_letters_fill(const unsigned char *records, unsigned count, unsigned char *pixels,
                         unsigned stride, unsigned height);

/* A letter record made into a letter cache cell (72 bytes, packed like a CJK record), its base
 * letter read from the game's own font page `page` (4-bit, `stride` bytes a row). */
void pe_lang_letter_cell(const unsigned char *record, const unsigned char *page, unsigned stride, unsigned char *out);

unsigned pe_lang_letter_advance(const unsigned char *record, const unsigned char *base_advance);
unsigned char pe_lang_letter_metric(const unsigned char *record, const unsigned char *base_metrics);

/* Layout-parameterized cell origin (works for any game's font sheet: PE1 12x12x21, RE2 14x16x16, PE2 12x16). */
void pe_lang_font_cell_origin(unsigned cell_w, unsigned cell_h, unsigned columns, unsigned code,
                              unsigned *out_x, unsigned *out_y);

#endif
