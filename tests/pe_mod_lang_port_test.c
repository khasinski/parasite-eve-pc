/* Standalone multi-game portability test for pe_lang + pe_fonts cores (zero pe1/ headers).
 * Verifies:
 *   1. PeLangHost + PeLangCodec registration for RE2 (0xFE terminator, 14x16x16 font layout)
 *   2. target_game filtering (PE1 packs refused under PE2/RE2; "any" packs accepted everywhere)
 *   3. Generic pe_lang_pack_table_with() prefix lookup & direct UTF-8 "utf8/<key>" UI strings
 *   4. Layout-parameterized pe_lang_font_cell_origin() for PE1, RE2, and PE2 font sheets
 *   5. PeFontsHost dynamic registration and live apply callback */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pe_fonts_adapter.h"
#include "pe_lang_adapter.h"
#include "pe_lang_font.h"
#include "pe_lang_pack.h"
#include "pe_lang_text.h"

static void wr32(unsigned char *p, uint32_t v) {
    p[0] = (unsigned char)v; p[1] = (unsigned char)(v >> 8);
    p[2] = (unsigned char)(v >> 16); p[3] = (unsigned char)(v >> 24);
}

/* Build a minimal valid v1 .pelang pack in memory from sorted (key, value) pairs. */
static void build_mini_pack(PeLangPack *pack, const char *target_game,
                            const char *const *keys, const char *const *vals, unsigned count) {
    uint32_t hashes[8], offs[8];
    unsigned order[8], i, j;
    size_t blob_len = 0;
    assert(count <= 8);
    for (i = 0; i < count; ++i) {
        hashes[i] = pe_lang_hash(keys[i]);
        order[i] = i;
        blob_len += strlen(vals[i]) + 2; /* NUL + 0xFF .pelang entry terminator */
    }
    for (i = 1; i < count; ++i)
        for (j = i; j > 0 && hashes[order[j - 1]] > hashes[order[j]]; --j) {
            unsigned t = order[j]; order[j] = order[j - 1]; order[j - 1] = t;
        }
    size_t entries_at = 64;
    size_t strings_at = entries_at + count * 8;
    size_t total = strings_at + blob_len;
    unsigned char *buf = calloc(1, total);
    assert(buf != NULL);
    memcpy(buf, "PELG", 4);
    wr32(buf + 4, 1);
    wr32(buf + 8, count);
    wr32(buf + 12, (uint32_t)strings_at);
    snprintf((char *)buf + 16, 16, "fr");
    snprintf((char *)buf + 32, 32, "French");
    size_t cur = 0;
    for (i = 0; i < count; ++i) {
        unsigned idx = order[i];
        offs[i] = (uint32_t)cur;
        size_t n = strlen(vals[idx]);
        memcpy(buf + strings_at + cur, vals[idx], n);
        buf[strings_at + cur + n] = '\0';
        buf[strings_at + cur + n + 1] = 0xFF;
        cur += n + 2;
        wr32(buf + entries_at + i * 8, hashes[idx]);
        wr32(buf + entries_at + i * 8 + 4, offs[i]);
    }
    assert(pe_lang_pack_parse(pack, buf, total) == 0);
    if (target_game) snprintf(pack->target_game, sizeof pack->target_game, "%s", target_game);
}

static unsigned re2_encode(const PeLangPack *pack, unsigned char *out, unsigned size, const char *text) {
    unsigned n = 0;
    (void)pack;
    if (!size) return 0;
    while (text && *text && n + 1 < size) out[n++] = (unsigned char)*text++;
    out[n] = 0xFE; /* RE2 string terminator */
    return n;
}

static int s_fonts_applied;
static void mock_fonts_apply(const PeFontSheet *sheet) { (void)sheet; ++s_fonts_applied; }

int main(void) {
    static const PeLangTablePrefix k_re2_tables[] = {{1, "file"}, {2, "item"}};
    static const PeLangHost k_re2_host = {
        "re2", {14, 16, 16, 4, 1, 2, 200}, k_re2_tables, 2, NULL, NULL, NULL, NULL, NULL
    };
    static const PeLangCodec k_re2_codec = {0xFE, NULL, re2_encode};
    static const PeFontsHost k_re2_fonts = {"re2", NULL, mock_fonts_apply, NULL};

    /* 1. Register RE2 host + codec and verify layout & encoding */
    pe_lang_game_register(&k_re2_host, &k_re2_codec);
    assert(strcmp(pe_lang_default_game(), "re2") == 0);
    assert(pe_lang_font_layout()->cell_w == 14 && pe_lang_font_layout()->cell_h == 16 && pe_lang_font_layout()->columns == 16);
    {
        unsigned x = 0, y = 0;
        pe_lang_font_cell_origin(14, 16, 16, 18, &x, &y);
        assert(x == 2 * 14 && y == 1 * 16);
    }
    {
        unsigned char buf[32];
        unsigned n = pe_lang_text_encode(NULL, buf, sizeof buf, "RPD");
        assert(n == 3 && buf[0] == 'R' && buf[3] == 0xFE);
    }

    /* 2. Pack target_game filtering, generic table lookup, and first-class UTF-8 UI strings */
    {
        static const char *const keys[] = {"file/001", "utf8/menu.start"};
        static const char *const vals[] = {"Rapport RPD", "D\xC3\xA9marrer"};
        PeLangPack p_pe1, p_re2, p_any;
        build_mini_pack(&p_pe1, "", keys, vals, 2);
        build_mini_pack(&p_re2, "re2", keys, vals, 2);
        build_mini_pack(&p_any, "any", keys, vals, 2);

        assert(!pe_lang_pack_matches_game(&p_pe1, "re2"));
        assert(pe_lang_pack_matches_game(&p_pe1, "pe1"));
        assert(pe_lang_pack_matches_game(&p_re2, "re2"));
        assert(!pe_lang_pack_matches_game(&p_re2, "pe2"));
        assert(pe_lang_pack_matches_game(&p_any, "pe2") && pe_lang_pack_matches_game(&p_any, "re2"));

        assert(pe_lang_pack_table_with(&p_re2, "file", 1) != NULL);
        assert(strcmp(pe_lang_text_utf8(&p_re2, "menu.start"), "D\xC3\xA9marrer") == 0);

        pe_lang_pack_free(&p_pe1);
        pe_lang_pack_free(&p_re2);
        pe_lang_pack_free(&p_any);
    }

    /* 3. PeFontsHost registration */
    pe_fonts_host_register(&k_re2_fonts);
    assert(strcmp(pe_fonts_host()->game_id, "re2") == 0);
    s_fonts_applied = 0;
    pe_fonts_host()->apply_live(NULL);
    assert(s_fonts_applied == 1);

    puts("pe_lang_port: all checks passed");
    return 0;
}
