#ifndef PE_LANG_ADAPTER_H
#define PE_LANG_ADAPTER_H

/* Pluggable game adapter contracts for pe_lang (game-agnostic core -> adapters/<PE_LANG_GAME>/).
 * Split into 3 small, composable descriptors:
 *   PeFontLayout  — VRAM font sheet geometry (cell_w, cell_h, columns, bpp, single_byte_max)
 *   PeLangCodec   — UTF-8 <-> game-native glyph encoding (optional; UTF-8 "ui/" works without it)
 *   PeLangHost    — game identity, text-table prefix map, hooks, active-pack refresh */
#include <stddef.h>
#include <stdint.h>

#include "pe_lang_pack.h"

typedef struct PeFontLayout {
    uint16_t cell_w;            /* PE1: 12, RE2: 14, PE2: 12, MGS: 8 or 12 */
    uint16_t cell_h;            /* PE1: 12, RE2: 16, PE2: 16 */
    uint16_t columns;           /* PE1: 21, RE2: 16 */
    uint8_t  bpp;               /* 4 (standard PS1 4bpp) or 8 */
    uint8_t  ink_pixel;         /* 4bpp palette index for stroke (PE1: 1) */
    uint8_t  shadow_pixel;      /* 4bpp palette index for drop shadow (PE1: 2) */
    uint16_t single_byte_max;   /* PE1: 241, RE2: 200, MGS: 255 */
} PeFontLayout;

typedef struct PeLangTablePrefix {
    unsigned table_id;          /* PE1: 4, 8, 12, 16, 20 */
    const char *prefix;         /* "sys", "item", "desc", "misc", "battle" */
} PeLangTablePrefix;

typedef struct PeLangCodec {
    uint8_t terminator;         /* PE1: 0xFF, RE2: 0xFE, MGS: 0x00 */
    const char *(*decode_key_utf8)(PeLangPack *pack, const char *key);
    unsigned (*encode_utf8)(const PeLangPack *pack, unsigned char *out, unsigned size, const char *utf8);
} PeLangCodec;

typedef struct PeLangHost {
    const char *game_id;        /* "pe1", "pe2", "re2", "mgs" */
    PeFontLayout font_layout;
    const PeLangTablePrefix *tables;
    unsigned table_count;
    void (*init)(const char *mod_id, const PeLangPack *(*active_pack_fn)(void));
    void (*shutdown)(void);
    void (*on_pack_changed)(const PeLangPack *pack);
    void (*on_choice_ready)(const PeLangPack *pack);
    int  (*native_region_locked)(void);   /* e.g. PE1 JP discs keep their own text */
} PeLangHost;

void pe_lang_game_register(const PeLangHost *host, const PeLangCodec *codec);
void pe_lang_game_register_builtin(void);   /* provided by adapters/<PE_LANG_GAME>/ */
const PeLangHost *pe_lang_host(void);
const PeLangCodec *pe_lang_codec(void);
const PeFontLayout *pe_lang_font_layout(void);
const char *pe_lang_default_game(void);
void pe_lang_set_default_game(const char *id);
void pe_lang_maybe_ask(void);   /* called by host adapter on first interactive window moment */
const PeLangPack *pe_lang_packs(unsigned *count);
const char *pe_lang_pack_label(const PeLangPack *pack);

#endif
