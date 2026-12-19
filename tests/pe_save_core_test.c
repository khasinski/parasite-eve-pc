/* Unit tests for the host-neutral mod save container (mods/host/pe_save_core.h).
 * Zero PE1 headers, zero host globals: verifies round-trip, carry-forward, upgrades,
 * newer layouts, newer container formats, partial-damage recovery, wants_alone, peek,
 * new-game reset, and capacity refusal. */
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "pe_mod_api.h"
#include "pe_save_core.h"

static int s_alpha_on = 1, s_beta_on = 1;
int pe_mod_active(const char *mod_id) {
    if (!mod_id) return 1;
    if (strcmp(mod_id, "mod_alpha") == 0) return s_alpha_on;
    if (strcmp(mod_id, "mod_beta") == 0) return s_beta_on;
    return 1;
}

typedef struct { uint32_t score, level; } AlphaState;
typedef struct { uint16_t flags[4]; uint32_t alone; } BetaState;

static AlphaState s_alpha;
static BetaState s_beta;

static int alpha_check(void *d) {
    const AlphaState *a = (const AlphaState *)d;
    return a->score > 100000u ? -1 : 0;
}
static void alpha_reset(void *d) {
    AlphaState *a = (AlphaState *)d;
    a->score = 0;
    a->level = 1;
}
static int alpha_upgrade(void *d, const uint8_t *old_bytes, unsigned old_size, unsigned old_version) {
    AlphaState *a = (AlphaState *)d;
    if (old_version != 1u || old_size != 4u) return -1;
    memcpy(&a->score, old_bytes, 4);
    a->level = 99u;
    return 0;
}
static int beta_wants_alone(const void *d) {
    const BetaState *b = (const BetaState *)d;
    return b->alone != 0u;
}

static const PeSaveCoreRecord k_alpha_v1 = {
    "mod_alpha.progress", 1, &s_alpha.score, sizeof s_alpha.score, NULL, NULL, NULL, NULL
};
static const PeSaveCoreRecord k_alpha_v2 = {
    "mod_alpha.progress", 2, &s_alpha, sizeof s_alpha, alpha_check, alpha_upgrade, alpha_reset, NULL
};
static const PeSaveCoreRecord k_beta_v1 = {
    "mod_beta.flags", 1, &s_beta, sizeof s_beta, NULL, NULL, NULL, beta_wants_alone
};
static const PeSaveCoreRecord k_beta_v3 = {
    "mod_beta.flags", 3, &s_beta, sizeof s_beta, NULL, NULL, NULL, beta_wants_alone
};

static void test_registration_bounds(void) {
    PeSaveCore c;
    uint8_t dummy[8] = {0};
    PeSaveCoreRecord bad_name = {"", 1, dummy, sizeof dummy, NULL, NULL, NULL, NULL};
    PeSaveCoreRecord bad_ver = {"x.a", 0, dummy, sizeof dummy, NULL, NULL, NULL, NULL};
    PeSaveCoreRecord ok = {"x.a", 1, dummy, sizeof dummy, NULL, NULL, NULL, NULL};
    PeSaveCoreRecord big = {"x.b", 1, dummy, 40, NULL, NULL, NULL, NULL};

    assert(pe_save_core_init(&c, 16) == -1);
    assert(pe_save_core_init(&c, PE_SAVE_CORE_MAX_BYTES + 1) == -1);
    assert(pe_save_core_init(&c, 64) == 0);
    assert(pe_save_core_register(&c, &bad_name, "m") == -1);
    assert(pe_save_core_register(&c, &bad_ver, "m") == -1);
    assert(pe_save_core_register(&c, &ok, "m") == 0);
    assert(pe_save_core_register(&c, &ok, "m") == -1);  /* duplicate id */
    assert(pe_save_core_register(&c, &big, "m") == -1); /* exceeds capacity */
}

static void test_roundtrip_upgrade_carry_and_peek(void) {
    PeSaveCore writer, reader, reader2;
    uint8_t blob[1024], blob2[1024];
    unsigned written = 0, ver = 0, sz = 0;
    AlphaState peek_a = {0};
    PeSaveCoreStatus st;

    s_alpha_on = 1;
    s_beta_on = 1;
    assert(pe_save_core_init(&writer, sizeof blob) == 0);
    assert(pe_save_core_register(&writer, &k_alpha_v1, "mod_alpha") == 0);
    assert(pe_save_core_register(&writer, &k_beta_v1, "mod_beta") == 0);
    s_alpha.score = 4200u;
    s_beta = (BetaState){{1, 2, 3, 4}, 1u};
    assert(pe_save_core_write(&writer, blob, sizeof blob, &written) == 0);
    assert(written > PE_SAVE_CORE_HEADER_SIZE);

    /* Peek works without a PeSaveCore instance. */
    assert(pe_save_core_peek(blob, sizeof blob, "mod_alpha.progress", &ver, &peek_a.score, 4, &sz) == 1);
    assert(ver == 1u && sz == 4u && peek_a.score == 4200u);
    assert(pe_save_core_peek(blob, sizeof blob, "mod_missing.none", &ver, &peek_a.score, 4, &sz) == 0);

    /* Reader upgrades alpha v1 -> v2 and sees wants_alone on beta. */
    assert(pe_save_core_init(&reader, sizeof blob) == 0);
    assert(pe_save_core_register(&reader, &k_alpha_v2, "mod_alpha") == 0);
    assert(pe_save_core_register(&reader, &k_beta_v1, "mod_beta") == 0);
    const char *alone = pe_save_core_wants_alone(&reader, blob, sizeof blob);
    assert(alone && strcmp(alone, "mod_beta") == 0);

    s_alpha = (AlphaState){0, 0};
    s_beta = (BetaState){{0, 0, 0, 0}, 0};
    pe_save_core_read(&reader, blob, sizeof blob);
    assert(pe_save_core_record_load(&reader, "mod_alpha.progress") == PE_SAVE_CORE_RECORD_UPGRADED);
    assert(pe_save_core_record_load(&reader, "mod_beta.flags") == PE_SAVE_CORE_RECORD_LOADED);
    assert(s_alpha.score == 4200u && s_alpha.level == 99u);
    assert(s_beta.flags[3] == 4 && s_beta.alone == 1u);
    assert(pe_save_core_status(&reader, &st) == 0 && st.loaded_source == PE_SAVE_CORE_SOURCE_SUPPORTED);

    /* Turning beta off carries beta's record forward untouched across a re-save. */
    s_beta_on = 0;
    s_beta.flags[0] = 999; /* must not be serialized while mod_beta is inactive */
    s_alpha.score = 7777u;
    assert(pe_save_core_write(&reader, blob2, sizeof blob2, &written) == 0);
    s_beta_on = 1;
    assert(pe_save_core_init(&reader2, sizeof blob2) == 0);
    assert(pe_save_core_register(&reader2, &k_alpha_v2, "mod_alpha") == 0);
    assert(pe_save_core_register(&reader2, &k_beta_v1, "mod_beta") == 0);
    pe_save_core_read(&reader2, blob2, sizeof blob2);
    assert(s_alpha.score == 7777u && s_beta.flags[0] == 1 && s_beta.flags[3] == 4);

    /* New Game clears carried records and resets active state to defaults. */
    pe_save_core_new_game(&reader2);
    assert(s_alpha.score == 0u && s_alpha.level == 1u && s_beta.flags[3] == 0);
    assert(pe_save_core_status(&reader2, &st) == 0 && st.loaded_source == PE_SAVE_CORE_SOURCE_NEW_GAME);
    assert(st.carried_count == 0u);
}

static void test_newer_rejected_damage_and_capacity(void) {
    PeSaveCore future, older, damaged;
    uint8_t blob[512], out[512];
    unsigned written = 0, ver = 0;
    BetaState peek_b = {{0}, 0};
    PeSaveCoreStatus st;

    s_alpha_on = 1;
    s_beta_on = 1;

    /* Newer record layout (v3 read by v1 build): preserved across save, owner unavailable. */
    assert(pe_save_core_init(&future, sizeof blob) == 0);
    assert(pe_save_core_register(&future, &k_alpha_v2, "mod_alpha") == 0);
    assert(pe_save_core_register(&future, &k_beta_v3, "mod_beta") == 0);
    s_alpha = (AlphaState){500u, 5u};
    s_beta = (BetaState){{10, 20, 30, 40}, 0u};
    assert(pe_save_core_write(&future, blob, sizeof blob, &written) == 0);

    assert(pe_save_core_init(&older, sizeof blob) == 0);
    assert(pe_save_core_register(&older, &k_alpha_v2, "mod_alpha") == 0);
    assert(pe_save_core_register(&older, &k_beta_v1, "mod_beta") == 0);
    pe_save_core_read(&older, blob, sizeof blob);
    assert(pe_save_core_record_load(&older, "mod_beta.flags") == PE_SAVE_CORE_RECORD_NEWER);
    assert(pe_save_core_owner_available(&older, "mod_beta") == 0);
    assert(pe_save_core_owner_available(&older, "mod_alpha") == 1);
    assert(s_beta.flags[0] == 0);
    s_alpha.score = 600u;
    assert(pe_save_core_write(&older, out, sizeof out, &written) == 0);
    assert(pe_save_core_peek(out, sizeof out, "mod_beta.flags", &ver, &peek_b, sizeof peek_b, NULL) == 1);
    assert(ver == 3u && peek_b.flags[3] == 40);

    /* Partly overwritten container: corrupt one record, recover the intact record. */
    uint8_t broken[512];
    memcpy(broken, blob, sizeof broken);
    /* Flip a payload byte in the first record (immediately after the 20-byte header + 12-byte rec header). */
    broken[PE_SAVE_CORE_HEADER_SIZE + PE_SAVE_CORE_RECORD_HEADER_SIZE] ^= 0xFFu;
    assert(pe_save_core_init(&damaged, sizeof broken) == 0);
    assert(pe_save_core_register(&damaged, &k_alpha_v2, "mod_alpha") == 0);
    assert(pe_save_core_register(&damaged, &k_beta_v3, "mod_beta") == 0);
    pe_save_core_read(&damaged, broken, sizeof broken);
    assert(pe_save_core_status(&damaged, &st) == 0);
    assert(st.loaded_source == PE_SAVE_CORE_SOURCE_RECOVERED && st.carried_count == 1u && st.lost_count == 1u);

    /* Newer container format (format 2): passed through verbatim, active mods reset. */
    uint8_t v2_container[64] = {0};
    memcpy(v2_container, "PEMC", 4);
    v2_container[4] = 2u;
    v2_container[6] = 24u;
    v2_container[20] = 0xABu;
    pe_save_core_read(&older, v2_container, sizeof v2_container);
    assert(pe_save_core_status(&older, &st) == 0 && st.loaded_source == PE_SAVE_CORE_SOURCE_NEWER);
    assert(s_alpha.score == 0u && s_alpha.level == 1u);
    memset(out, 0x55, sizeof out);
    assert(pe_save_core_write(&older, out, 64, &written) == 0);
    assert(written == 64u && memcmp(out, v2_container, 64) == 0);

    /* Capacity refusal leaves destination buffer untouched. */
    pe_save_core_new_game(&future);
    memset(out, 0xCC, 32);
    assert(pe_save_core_write(&future, out, 28, &written) == -2);
    assert(out[0] == 0xCC && out[27] == 0xCC);
}

int main(void) {
    test_registration_bounds();
    test_roundtrip_upgrade_carry_and_peek();
    test_newer_rejected_damage_and_capacity();
    puts("save core: round-trip, upgrade, carry, newer, recovery, peek, and bounds passed");
    return 0;
}
