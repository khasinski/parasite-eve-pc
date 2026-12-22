/* Standalone multi-game portability test for Wardrobe core (zero pe1/ headers).
 * Verifies:
 *   1. Multi-character (RE2 Leon + Claire) and multi-slot (PE2 body + armor) profile persistence
 *   2. Legacy PE1 2-token `worn <key>` backward compatibility
 *   3. Pack target_game / target_abi / kind:"source" filtering across PE1, PE2, and RE2 hosts */
#include <assert.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <SDL3/SDL.h>

#include "pe_mod_host.h"
#include "pe_mod_menu.h"
#include "pe_model.h"
#include "pe_skin_quant.h"
#include "pe_wardrobe.h"

static char s_dir[1024];
static const char *s_active_char = "leon";
static int s_registered_costumes;

/* ---- minimal host stubs (no PE1 code) ---- */
int pe_mod_path(char *out, size_t size, const char *rel) {
    int n = snprintf(out, size, "%s/%s", s_dir, rel);
    return n > 0 && (size_t)n < size ? 0 : -1;
}
void pe_mod_log(const char *mod, const char *fmt, ...) { (void)mod; (void)fmt; }
void pe_toast(const char *msg) { (void)msg; }
static int add_costume(const PeCostume *c) { (void)c; ++s_registered_costumes; return 0; }
const PeCostumesApi g_pe_costumes_api = {add_costume, NULL, NULL};
const void *pe_service_get(const char *name, int ver) {
    if (name && strcmp(name, "costumes") == 0 && ver == 1) return &g_pe_costumes_api;
    return NULL;
}
int pe_menu_register_info(const char *p, const char *l, const char *h, PeMenuText fn) {
    (void)p; (void)l; (void)h; (void)fn; return 0;
}
int pe_menu_register_dynamic_choice(const char *p, const char *l, const char *h, int *v, unsigned max,
                                    PeMenuChoiceCount c, PeMenuChoiceName n) {
    (void)p; (void)l; (void)h; (void)v; (void)max; (void)c; (void)n; return 0;
}
int pe_model_check_skin(const PeSkinFiles *f, char *why, size_t size) {
    (void)f; (void)why; (void)size; return 1;
}

static const char *mock_active_char(void) { return s_active_char; }

static void write_text(const char *rel, const char *text) {
    char path[1200];
    FILE *f;
    snprintf(path, sizeof path, "%s/%s", s_dir, rel);
    f = fopen(path, "wb");
    assert(f != NULL);
    fwrite(text, 1, strlen(text), f);
    fclose(f);
}

static void test_multi_char_and_slot_profile(void) {
    static const PeWardrobeHost k_re2 = {
        "re2", "leon", "Default outfit", NULL, "Points", NULL, mock_active_char,
        NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL
    };
    char ini[1200];
    snprintf(ini, sizeof ini, "%s/pe_wardrobe.ini", s_dir);
    remove(ini);

    pe_wardrobe_game_register(&k_re2, NULL);
    assert(strcmp(pe_wardrobe_default_game(), "re2") == 0);

    pe_ward_profile_load();
    pe_ward_profile_own("re2/leon_rpd");
    pe_ward_profile_own("re2/claire_classic");
    pe_ward_profile_own("pe2/tactical_armor");

    /* Equip Leon and Claire independently, plus a second slot ("armor") */
    s_active_char = "leon";
    pe_ward_profile_set_worn("re2/leon_rpd");
    s_active_char = "claire";
    pe_ward_profile_set_worn("re2/claire_classic");
    pe_ward_profile_set_worn_for("aya", "armor", "pe2/tactical_armor");
    assert(pe_ward_profile_save() == 1);

    /* Reload from disk and verify every (character, slot) survived independently */
    pe_ward_profile_clear();
    pe_ward_profile_load();
    assert(pe_ward_profile_owned("re2/leon_rpd"));
    assert(pe_ward_profile_owned("re2/claire_classic"));
    assert(pe_ward_profile_owned("pe2/tactical_armor"));
    s_active_char = "leon";
    assert(strcmp(pe_ward_profile_worn(), "re2/leon_rpd") == 0);
    s_active_char = "claire";
    assert(strcmp(pe_ward_profile_worn(), "re2/claire_classic") == 0);
    assert(strcmp(pe_ward_profile_worn_for("aya", "armor"), "pe2/tactical_armor") == 0);

    /* Legacy PE1 2-token `worn <key>` still loads cleanly as (<default_char>, "body") */
    write_text("pe_wardrobe.ini", "format 1\nimported none\nworn pe1/opera_dress\ncostume pe1/opera_dress\n");
    s_active_char = "leon";
    pe_ward_profile_load();
    assert(strcmp(pe_ward_profile_worn(), "pe1/opera_dress") == 0);
}

static void make_pack(const char *folder, const char *pack_json) {
    char p[1200];
    static const char *const req[] = {"texture.bin", "model.bin", "day1.bin", "day2.bin", "day3.bin",
                                      "day4.bin", "day5.bin", "day6.bin", "day7.bin", "day8.bin"};
    unsigned i;
    snprintf(p, sizeof p, "%s/packs/%s/characters/hero", s_dir, folder);
    SDL_CreateDirectory(p);
    snprintf(p, sizeof p, "packs/%s/pack.json", folder);
    write_text(p, pack_json);
    snprintf(p, sizeof p, "packs/%s/LICENSE", folder);
    write_text(p, "MIT");
    snprintf(p, sizeof p, "packs/%s/characters/hero/character.json", folder);
    write_text(p, "{\"name\":\"Hero\",\"group\":\"Test\",\"tier\":\"outfit\"}");
    for (i = 0; i < 10; ++i) {
        snprintf(p, sizeof p, "packs/%s/characters/hero/%s", folder, req[i]);
        write_text(p, "x");
    }
}

static void make_source_pack(const char *folder, const char *pack_json) {
    char p[1200];
    snprintf(p, sizeof p, "%s/packs/%s/characters/hero", s_dir, folder);
    SDL_CreateDirectory(p);
    snprintf(p, sizeof p, "packs/%s/pack.json", folder);
    write_text(p, pack_json);
    snprintf(p, sizeof p, "packs/%s/LICENSE", folder);
    write_text(p, "MIT");
    snprintf(p, sizeof p, "packs/%s/characters/hero/character.json", folder);
    write_text(p, "{\"name\":\"Universal Hero\",\"group\":\"Test\",\"tier\":\"outfit\"}");
    /* Notice: NO PE1 day1.bin..day8.bin files! Only a universal source mesh. */
    snprintf(p, sizeof p, "packs/%s/characters/hero/model.glb", folder);
    write_text(p, "glTF");
}

static void test_pack_target_game_filtering(void) {
    make_pack("p_pe1_only", "{\"format\":1,\"id\":\"pe1-only\",\"kind\":\"assets\"}");
    make_pack("p_pe2_pack", "{\"format\":1,\"id\":\"pe2-pack\",\"kind\":\"assets\",\"target_game\":\"pe2\",\"target_abi\":1}");
    make_source_pack("p_universal", "{\"format\":1,\"id\":\"uni-pack\",\"kind\":\"source\",\"target_game\":\"any\"}");
    make_pack("p_future_abi", "{\"format\":1,\"id\":\"future-abi\",\"kind\":\"assets\",\"target_game\":\"pe2\",\"target_abi\":99}");

    /* Under PE2: pe2-pack + uni-pack load (2); pe1-only & future-abi are refused */
    pe_wardrobe_set_default_game("pe2");
    s_registered_costumes = 0;
    pe_packs_scan();
    pe_packs_register();
    assert(s_registered_costumes == 2);

    /* Under PE1: pe1-only + uni-pack load (2); pe2-pack & future-abi are refused */
    pe_wardrobe_set_default_game("pe1");
    s_registered_costumes = 0;
    pe_packs_scan();
    pe_packs_register();
    assert(s_registered_costumes == 2);
}

static int s_mock_packer_called;
static int mock_pe2_pack(const void *ctx, const void *m, const void *rig,
                         const char *folder, char *log, size_t logn, char *why, size_t n) {
    (void)ctx; (void)m; (void)rig; (void)folder; (void)why; (void)n;
    ++s_mock_packer_called;
    if (log && logn) snprintf(log, logn, "pe2 packed ok");
    return 0;
}

/* The 4-bit index the atlas holds at x, y. */
static int atlas_index(const uint16_t *words, int x, int y) { return words[y * 64 + x / 4] >> 4 * (x % 4) & 15; }

/* A picture with a see-through square in a drawn face, and see-through filler round a second piece. */
static void test_see_through_texels(void) {
    static uint8_t img[128 * 256];
    static uint16_t pal_rows[1][256], words[255 * 64], pal[512];
    PeImpModel m;
    PeImpFace f[2];
    PeSkinFace fs[2];
    int face_pal[2], groups = 0, pages = 0, x, y, i, seen = 0;
    char why[128];
    memset(&m, 0, sizeof m), memset(f, 0, sizeof f), memset(fs, 0, sizeof fs);
    for (i = 1; i < 256; ++i) pal_rows[0][i] = (uint16_t)(i % 31 + 1);      /* reds; 0 is see-through */
    m.w = 128; m.h = 256; m.image = img; m.pal_rows = 1; m.pal = pal_rows;
    for (y = 4; y < 36; ++y) for (x = 4; x < 36; ++x) img[y * 128 + x] = (uint8_t)(x > 12 && x < 20 && y > 12 && y < 20 ? 0 : x);
    for (y = 100; y < 120; ++y) for (x = 60; x < 80; ++x) img[y * 128 + x] = 9;
    for (i = 0; i < 2; ++i) {
        const int u = i ? 60 : 4, v = i ? 100 : 4, w = i ? 20 : 32;
        for (int k = 0; k < 4; ++k) f[i].uv[k][0] = (uint8_t)(u + (k & 1) * w), f[i].uv[k][1] = (uint8_t)(v + (k >> 1) * w);
        fs[i].f = &f[i]; fs[i].corners = 4;
    }
    f[1].page = PE_IMP_FACE_BLEND;
    assert(pe_skin_atlas_fit(&m, fs, 2, 8, &pages, why, sizeof why) == 0 && pages == 1);
    assert(pe_skin_build_atlas_4bpp(&m, fs, 2, words, pal, face_pal, &groups) == 0 && groups == 2);
#define PAL(face, index) pal[face_pal[face] / 16 * 256 + face_pal[face] % 16 * 16 + (index)]
    /* the hole is see-through and nothing else is */
    assert(PAL(0, 0) == 0);
    for (y = 4; y < 36; ++y) for (x = 4; x < 36; ++x) {
        const int index = atlas_index(words, x + fs[0].dx, y + fs[0].dy), hole = x > 12 && x < 20 && y > 12 && y < 20;
        assert((index == 0) == hole && (hole || PAL(0, index)));
        seen += hole;
    }
    assert(seen == 49);
    for (i = 1; i < 16; ++i) assert(PAL(0, i) && !(PAL(0, i) & 0x8000u));
    /* the second piece has none: its edge takes its own colour, not the filler's, and it blends */
    for (y = 98; y < 122; ++y) for (x = 58; x < 82; ++x)
        assert((PAL(1, atlas_index(words, x + fs[1].dx, y + fs[1].dy)) & 0x7FFF) == pal_rows[0][9]);
    for (i = 0; i < 16; ++i) assert(PAL(1, i) & 0x8000u);
#undef PAL
}

static void test_portable_quantizer_and_packer(void) {
    /* 1. Deterministic 16-color median-cut quantizer */
    PeSkinRgb cols[32], qpal[16];
    uint8_t idx[32];
    int npal = 0, i;
    for (i = 0; i < 32; ++i) {
        cols[i].r = (i * 8) & 248;
        cols[i].g = ((31 - i) * 8) & 248;
        cols[i].b = ((i * 16) & 248);
    }
    pe_skin_quantize16(cols, 32, qpal, &npal, idx);
    assert(npal >= 2 && npal <= 16);
    for (i = 0; i < 32; ++i) assert(idx[i] < (uint8_t)npal);

    /* 2. Portable 4bpp atlas repacking (>2 pages -> 256x255) & CLUT baking */
    {
        static uint8_t img[384 * 256];
        static uint16_t pal_rows[1][256];
        static uint16_t words[255 * 64], pal[512];
        PeImpModel m;
        PeImpFace f[2];
        PeSkinFace fs[2];
        int face_pal[2] = {-1, -1}, ngroups = 0;
        char why[128] = "";
        memset(&m, 0, sizeof m);
        memset(img, 1, sizeof img);
        memset(pal_rows, 0, sizeof pal_rows);
        pal_rows[0][1] = 0x7C1Fu; /* bright magenta RGB555 */
        m.w = 384; m.h = 256; m.image = img; m.pal_rows = 1; m.pal = pal_rows;
        memset(f, 0, sizeof f);
        f[0].page = 0; f[0].clut = 0;
        f[0].uv[0][0] = 4;  f[0].uv[0][1] = 4;
        f[0].uv[1][0] = 20; f[0].uv[1][1] = 4;
        f[0].uv[2][0] = 4;  f[0].uv[2][1] = 20;
        f[1].page = 2; f[1].clut = 0; /* page 2 forces shelf-repack into 256x255 */
        f[1].uv[0][0] = 4;  f[1].uv[0][1] = 4;
        f[1].uv[1][0] = 20; f[1].uv[1][1] = 4;
        f[1].uv[2][0] = 4;  f[1].uv[2][1] = 20;
        memset(fs, 0, sizeof fs);
        fs[0].f = &f[0]; fs[0].corners = 3;
        fs[1].f = &f[1]; fs[1].corners = 3;
        int pages = 0;
        assert(pe_skin_atlas_fit(&m, fs, 2, 8, &pages, why, sizeof why) == 0 && pages == 1 && !fs[0].page && !fs[1].page);
        assert(pe_skin_build_atlas_4bpp(&m, fs, 2, words, pal, face_pal, &ngroups) == 0);
        assert(ngroups >= 1 && ngroups <= 2);
        assert(face_pal[0] >= 0 && face_pal[1] >= 0);

        /* Two pieces that only fit a page each: refused on one page, spread over two, and each page's
         * texels read from where the piece was. */
        f[0].uv[1][0] = 120, f[0].uv[2][1] = 250;
        f[1].uv[0][0] = 10, f[1].uv[1][0] = 120, f[1].uv[2][0] = 10, f[1].uv[2][1] = 250;
        f[0].uv[0][0] = 4;
        PeImpFace g[2] = {f[0], f[1]};                         /* a third page, as wide again */
        static uint8_t wide[1024 * 256];
        PeSkinFace four[4];
        m.w = 1024, m.image = wide;
        memset(wide, 1, sizeof wide);
        g[0].page = 4, g[1].page = 6;
        memset(four, 0, sizeof four);
        for (i = 0; i < 4; ++i) four[i].f = i < 2 ? &f[i] : &g[i - 2], four[i].corners = 3;
        assert(pe_skin_atlas_fit(&m, four, 4, 1, &pages, why, sizeof why) == -1 && strstr(why, "256 x 255"));
        assert(pe_skin_atlas_fit(&m, four, 4, 8, &pages, why, sizeof why) == 0 && pages == 2);
        for (i = 0; i < 4; ++i) {
            int on = 0, k, x, y;
            for (k = 0; k < 4; ++k) on += four[k].page == four[i].page;
            assert(on == 2 && four[i].page >= 0 && four[i].page < 2);
            for (k = 0; k < 3; ++k) {
                pe_skin_face_atlas_xy(&four[i], k, &x, &y);
                assert(x >= 0 && x < 256 && y >= 0 && y < 255);
            }
        }
        assert(pe_skin_atlas_fit(&m, four, 4, 1, &pages, why, sizeof why) == -1);
        /* A palette each: every page's faces keep their own colours, though a page has only some of the rows. */
        {
            static const uint16_t k_colour[4] = {31, 31 << 5, 31 << 10, 31 | 31 << 5};
            static uint16_t rows[4][256], words[64 * 255], out_pal[512];
            const uint16_t kept_clut[4] = {f[0].clut, f[1].clut, g[0].clut, g[1].clut};
            PeImpModel four_rows = m;
            for (i = 0; i < 4; ++i) rows[i][1] = k_colour[i], ((PeImpFace *)four[i].f)->clut = (uint16_t)((480 + i) << 6);
            four_rows.pal = rows, four_rows.pal_rows = 4;
            assert(pe_skin_atlas_fit(&four_rows, four, 4, 8, &pages, why, sizeof why) == 0 && pages == 2);
            for (i = 0; i < 4; ++i) {
                int group = -1, groups = 0, x, y;
                assert(four[i].row == i);
                assert(pe_skin_build_atlas_4bpp(&four_rows, &four[i], 1, words, out_pal, &group, &groups) == 0 && groups == 1);
                pe_skin_face_atlas_xy(&four[i], 0, &x, &y);
                assert((out_pal[16 * group + atlas_index(words, x, y)] & 0x7FFF) == (k_colour[i]));
            }
            four_rows.pal_rows = 3;
            assert(pe_skin_atlas_fit(&four_rows, four, 4, 8, &pages, why, sizeof why) == -1 && strstr(why, "palettes"));
            for (i = 0; i < 4; ++i) ((PeImpFace *)four[i].f)->clut = kept_clut[i];
        }
        f[0].page = 0, g[0].page = 2;                          /* one piece wider than a page: refused */
        f[0].uv[1][0] = 127, f[1].page = 1, f[1].uv[0][0] = 0, f[1].uv[1][0] = 127, g[0].uv[0][0] = 0;
        assert(pe_skin_atlas_fit(&m, four, 3, 8, &pages, why, sizeof why) == -1 && strstr(why, "8 pages"));
    }

    /* 3. Pluggable PeWardrobeSkinPacker registration */
    {
        static const PeWardrobeSkinPacker k_pe2_packer = {"pe2", 1, mock_pe2_pack};
        char log[64] = "", why[64] = "";
        pe_wardrobe_packer_register(&k_pe2_packer);
        assert(strcmp(pe_wardrobe_packer()->target_game, "pe2") == 0);
        assert(pe_wardrobe_packer()->target_abi == 1);
        s_mock_packer_called = 0;
        assert(pe_wardrobe_packer()->pack_and_write(NULL, NULL, NULL, "out", log, sizeof log, why, sizeof why) == 0);
        assert(s_mock_packer_called == 1 && strcmp(log, "pe2 packed ok") == 0);
    }
}

int main(void) {
    const char *base = getenv("PE_TEST_DIR");
    snprintf(s_dir, sizeof s_dir, "%s/wardrobe_port_test_tmp", base ? base : ".");
    SDL_CreateDirectory(s_dir);
    test_multi_char_and_slot_profile();
    test_pack_target_game_filtering();
    test_portable_quantizer_and_packer();
    test_see_through_texels();
    puts("pe_wardrobe_port: all checks passed");
    return 0;
}
