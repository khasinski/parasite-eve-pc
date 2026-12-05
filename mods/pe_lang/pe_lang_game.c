/* Game adapter registry for pe_lang (zero pe1/ includes). */
#include <stdio.h>
#include <string.h>

#include "pe_lang_adapter.h"

static char s_default_game[16] = "pe1";

static const PeLangTablePrefix k_pe1_tables[] = {
    {4, "sys"}, {8, "item"}, {12, "desc"}, {16, "misc"}, {20, "battle"},
};

static int stub_zero(void) { return 0; }
static void stub_init(const char *mod_id, const PeLangPack *(*active_fn)(void)) { (void)mod_id; (void)active_fn; }
static void stub_void(void) {}
static void stub_pack(const PeLangPack *pack) { (void)pack; }

/* Portable UTF-8 fallback codec: passes UTF-8 bytes through directly (0-terminated). */
static const char *utf8_decode_key(PeLangPack *pack, const char *key) {
    const unsigned char *raw = pe_lang_pack_find(pack, key);
    return raw ? (const char *)raw : NULL;
}

static unsigned utf8_encode(const PeLangPack *pack, unsigned char *out, unsigned size, const char *text) {
    unsigned n = 0;
    (void)pack;
    if (!size) return 0;
    while (text && *text && n + 1 < size) out[n++] = (unsigned char)*text++;
    out[n] = 0;
    return n;
}

static const PeLangHost k_plain_host = {
    "pe1",
    {12, 12, 21, 4, 1, 2, 241},
    k_pe1_tables,
    (unsigned)(sizeof k_pe1_tables / sizeof k_pe1_tables[0]),
    stub_init,
    stub_void,
    stub_pack,
    stub_pack,
    stub_zero,
};

static const PeLangCodec k_plain_codec = {
    0,
    utf8_decode_key,
    utf8_encode,
};

static PeLangHost s_host;
static PeLangCodec s_codec;
static int s_registered;

static void ensure_defaults(void) {
    if (s_registered) return;
    s_host = k_plain_host;
    s_codec = k_plain_codec;
    s_registered = 1;
}

void pe_lang_game_register(const PeLangHost *host, const PeLangCodec *codec) {
    s_host = k_plain_host;
    s_codec = k_plain_codec;
    if (host) {
        if (host->game_id && *host->game_id) {
            s_host.game_id = host->game_id;
            pe_lang_set_default_game(host->game_id);
        }
        if (host->font_layout.cell_w && host->font_layout.cell_h && host->font_layout.columns)
            s_host.font_layout = host->font_layout;
        if (host->tables) {
            s_host.tables = host->tables;
            s_host.table_count = host->table_count;
        }
        if (host->init) s_host.init = host->init;
        if (host->shutdown) s_host.shutdown = host->shutdown;
        if (host->on_pack_changed) s_host.on_pack_changed = host->on_pack_changed;
        if (host->on_choice_ready) s_host.on_choice_ready = host->on_choice_ready;
        if (host->native_region_locked) s_host.native_region_locked = host->native_region_locked;
    }
    if (codec) {
        s_codec.terminator = codec->terminator;
        if (codec->decode_key_utf8) s_codec.decode_key_utf8 = codec->decode_key_utf8;
        if (codec->encode_utf8) s_codec.encode_utf8 = codec->encode_utf8;
    }
    s_registered = 1;
}

const PeLangHost *pe_lang_host(void) { ensure_defaults(); return &s_host; }
const PeLangCodec *pe_lang_codec(void) { ensure_defaults(); return &s_codec; }
const PeFontLayout *pe_lang_font_layout(void) { ensure_defaults(); return &s_host.font_layout; }

const char *pe_lang_default_game(void) { return s_default_game[0] ? s_default_game : "pe1"; }
void pe_lang_set_default_game(const char *id) {
    snprintf(s_default_game, sizeof s_default_game, "%s", id && *id ? id : "pe1");
}
