#ifndef PE_LANG_PACK_H
#define PE_LANG_PACK_H

/* A .pelang language pack (localization/pelang.py writes them; docs/LOCALIZATION.md):
 * translations by key ("item/054", "dlg/M001/002"), already in the game's glyph code, each
 * ending in FF. Plain data: no SDL and no game state, so it is tested on its own. */

#include <stddef.h>
#include <stdint.h>

#include "pe_lang_pictures.h"

#define PE_LANG_PACK_VERSION 1u /* original format; readers additionally accept CJK v2 and letter table v3 */
#define PE_LANG_LETTER_SIZE 80u /* one record of a pack's letter table, see pe_lang_letter_compose */
#define PE_LANG_STRETCH_MAX 96u /* letters in one F1 C6 stretch (PE_TEXT_ITEM_LETTERS) */
#define PE_LANG_NAME_LETTERS 999u /* two-byte name letters, FB 01 .. FE F9 */
/* Name letter numbers mean the same letter in every pack (petext/names.py: a shared list, then
 * each pack's own numbers from 999 down), so a pack lists 0 for the numbers it doesn't use. Never
 * a name letter: these two, the codes the game's own menu text draws (FD 04, FE 04). */
#define PE_LANG_NAME_RESERVED(id) ((id) == 504u || (id) == 754u)
#define PE_LANG_EXTRA_MAX 57600u  /* v4: table letters with no one-byte code */

typedef struct PeLangPack {
    unsigned char *data;    /* the whole file, owned by the pack */
    size_t size;
    unsigned count;
    unsigned entries_at, cjk_offset, cjk_count;
    unsigned letters_offset, letter_count; /* the pack's own letters and its redrawn ones, by rising code */
    /* v4: then its letters with no code (code byte 0), by rising Unicode: past the 163 codes they
     * reach the screen only in stretches and name letters, through the letter cache */
    unsigned extra_offset, extra_count;
    unsigned stretches_offset, stretch_count; /* v4: the text renderer's stretches */
    unsigned widths_offset;  /* v4: one width per dictionary letter, or 0 (all 12) */
    unsigned names_offset, name_count; /* v4: the name letters' Unicode, letter 1 first */
    unsigned *unicode; /* 241 codes when it has any (owned), else NULL: the fixed codes hold */
    char lang[16], name[32];
    char target_game[16]; /* optional target game ("pe1", "pe2", "re2", "any"; empty = "pe1") */
    char **utf8; /* optional decoded plain interface labels, owned; never serialized */
    PeLangPictures pictures; /* a zipped file's pictures.bin (pe_lang_bundle.c), owned; else empty */
} PeLangPack;

/* FNV-1a 32 of the key's bytes, as pelang.py hashes it. */
uint32_t pe_lang_hash(const char *key);
/* Whether a validated pack draws a plain glyph in this inclusive range. Command operands
 * and extra-page glyph operands do not select a single-byte font cell. */
int pe_lang_pack_uses_glyphs(const PeLangPack *pack, unsigned first, unsigned last);

/* The record of letter `index` of the pack's table, and whether a code is one of those letters.
 * A code in the table means something only in this pack, so it must never reach a save. */
static inline const unsigned char *pe_lang_pack_letter(const PeLangPack *pack, unsigned index) {
    return pack->data + pack->letters_offset + index * PE_LANG_LETTER_SIZE;
}
int pe_lang_pack_has_letter(const PeLangPack *pack, unsigned code);
/* Whether a coded record is the pack's own picture of the letter its code already means (a game
 * letter, or a fixed Latin Extended or Cyrillic one: a fan patch's look). Its widths replace the
 * game's while the pack is in use; what the code means doesn't change. */
int pe_lang_letter_redraws(const unsigned char *record);
/* Whether the pack's text reads right to left, from its language code: Hebrew, Yiddish, Arabic,
 * Persian, Urdu, Pashto, Sindhi, Uyghur, Central Kurdish, Dhivehi, or any code with the script
 * subtag Arab, Hebr or Thaa (ks-Arab); another script subtag (ku-Latn) reads left to right. */
int pe_lang_code_rtl(const char *lang);
/* Arabic letters drawn joined (the presentation forms, U+FB50-FDFF and U+FE70-FEFC, and the
 * tatweel): the renderer closes the gap between those that join, so they are cut to their
 * strokes and shadow in both dialogue and menus, and move the pen one pixel more. */
#define PE_LANG_JOINING(c) (((c) >= 0xFB50u && (c) <= 0xFDFFu) || ((c) >= 0xFE70u && (c) <= 0xFEFCu) || (c) == 0x0640u)
/* A drawn letter record's cut: its first stroke column and its width with the shadow. 0 for a
 * letter built on the game's own (no pixels in the pack) or with no strokes. */
int pe_lang_letter_cut(const unsigned char *record, unsigned *first, unsigned *width);
/* The record of the table's letter with no code `index`, and the index of Unicode `letter` among
 * them (-1 when it isn't one). */
static inline const unsigned char *pe_lang_pack_extra(const PeLangPack *pack, unsigned index) {
    return pack->data + pack->extra_offset + index * PE_LANG_LETTER_SIZE;
}
int pe_lang_pack_extra_index(const PeLangPack *pack, unsigned letter);

/* Stretch `id` (F1 C6 hi lo, hi * 240 + lo): its Unicode letters in reading order, *count of them;
 * NULL when the pack has no such stretch. */
const uint32_t *pe_lang_pack_stretch(const PeLangPack *pack, unsigned id, unsigned *count);
/* The Unicode letter of a two-byte name letter, `paged` = (page byte - FA) << 8 | byte, where
 * letter n (from 1) is page byte FB + (n / 250), byte n % 250; 0 when the pack has none. */
unsigned pe_lang_pack_name_letter(const PeLangPack *pack, unsigned paged);
/* How far the pen moves after dictionary letter `index` (12 for packs without widths). */
unsigned pe_lang_pack_glyph_width(const PeLangPack *pack, unsigned index);

/* Take `data` (malloc'd, `size` bytes) as a pack after checking every offset in it. Returns 0 and
 * owns the data, or -1 and frees it: a damaged pack is never half used. */
int pe_lang_pack_parse(PeLangPack *pack, unsigned char *data, size_t size);
int pe_lang_pack_load(PeLangPack *pack, const char *path);
void pe_lang_pack_free(PeLangPack *pack);

/* Whether `pack` is valid for `game_id` ("any" matches all; empty target_game matches "pe1"). */
int pe_lang_pack_matches_game(const PeLangPack *pack, const char *game_id);

/* The translation of `key` (glyph bytes ending in FF), or NULL when the pack has none. */
const unsigned char *pe_lang_pack_find(const PeLangPack *pack, const char *key);

/* Generic table lookup by prefix ("item", "sys", "file", etc.) and 0..999 index. */
const unsigned char *pe_lang_pack_table_with(const PeLangPack *pack, const char *prefix, unsigned index);

/* PE1 convenience wrapper for resident tables 4/8/12/16/20. */
const unsigned char *pe_lang_pack_table(const PeLangPack *pack, unsigned table, unsigned index);

/* A room's message bank, as extract_text.py measures it: pages FE <id> text FF|F9, one after
 * another, until a page end not followed by FE. Returns the bytes the pages span (at most
 * `max`), or 0 when `bank` doesn't start with a page or runs past `max`. */
size_t pe_lang_bank_size(const unsigned char *bank, size_t max);
uint32_t pe_lang_crc32(const unsigned char *data, size_t size);   /* the zlib CRC-32 */

/* The translation of page `page` of the bank whose CRC32 is `bank_crc` ("dlg/<bank key>/PPP",
 * the bank key from the pack's "bank/<crc32>" entry), or NULL. */
const unsigned char *pe_lang_pack_page(const PeLangPack *pack, uint32_t bank_crc, unsigned page);

#endif
