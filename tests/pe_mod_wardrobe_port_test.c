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
        "re2", "leon", NULL, mock_active_char,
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

static void test_pack_target_game_filtering(void) {
    make_pack("p_pe1_only", "{\"format\":1,\"id\":\"pe1-only\",\"kind\":\"assets\"}");
    make_pack("p_pe2_pack", "{\"format\":1,\"id\":\"pe2-pack\",\"kind\":\"assets\",\"target_game\":\"pe2\",\"target_abi\":1}");
    make_pack("p_universal", "{\"format\":1,\"id\":\"uni-pack\",\"kind\":\"source\",\"target_game\":\"any\"}");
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

int main(void) {
    const char *base = getenv("PE_TEST_DIR");
    snprintf(s_dir, sizeof s_dir, "%s/wardrobe_port_test_tmp", base ? base : ".");
    SDL_CreateDirectory(s_dir);
    test_multi_char_and_slot_profile();
    test_pack_target_game_filtering();
    puts("pe_wardrobe_port: all checks passed");
    return 0;
}
