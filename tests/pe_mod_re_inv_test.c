/* Phase A unit tests for the portable item rules provider (pe_re_item_rules) and transactional
 * inventory facade (pe_re_inv), including a synthetic second game provider and save v5 invariants. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pe_re_inv.h"
#include "pe_re_item_rules.h"
#include "pe_re_save.h"
#include "re_host.h"

const ReHost *re_host(void) { return NULL; }

static int s_fail;
#define CHECK(cond) do { \
    if (!(cond)) { \
        fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        s_fail = 1; \
    } \
} while (0)

/* ---- Mock host callbacks ---- */
static int s_heal_calls;
static void mock_heal(void) { s_heal_calls++; }

static int s_weapon_route_ret;
static int s_weapon_route_calls;
static uint16_t s_weapon_route_item;
static int mock_weapon_route(const char *game, uint16_t item, unsigned count) {
    (void)game; (void)count;
    s_weapon_route_calls++;
    s_weapon_route_item = item;
    return s_weapon_route_ret;
}

/* ---- Synthetic second game provider ("testgame") ---- */
static int tg_pocket_slots(const PeReProgress *p, unsigned player) {
    (void)p;
    return player == 0 ? 6 : 8;   /* character-dependent capacity */
}
static PeReItemCategory tg_category(uint16_t item) {
    if (item == 0x90) return PE_RE_CAT_KEY;
    if (item == 0x91) return PE_RE_CAT_WEAPON;
    return PE_RE_CAT_MISC;
}
static int tg_slot_width(uint16_t item) { return item == 0x91 ? 2 : 1; }
static int tg_can_store(uint16_t item) { return item != 0x90; }   /* 0x90 is non-storable */
static const PeReCombineRecipe k_tg_recipe = {0x92, 0x93, 0x94, 2, 1, 1, 1}; /* ordered, qty 2 + 1 -> 1 */
static const PeReCombineRecipe *tg_combine(uint16_t a, uint16_t b) {
    return (a == 0x92 && b == 0x93) ? &k_tg_recipe : NULL;
}
static const PeReItemRules k_testgame_rules = {
    .game = "testgame",
    .box_slots = 3,
    .save_token_item = 0x99,
    .pocket_slots = tg_pocket_slots,
    .category = tg_category,
    .slot_width = tg_slot_width,
    .can_store_in_box = tg_can_store,
    .combine_recipe = tg_combine,
};

static void test_re2_rules_and_registry(void) {
    const PeReItemRules *r = pe_re_item_rules("re2");
    CHECK(r != NULL && !strcmp(r->game, "re2"));
    CHECK(r->box_slots == PE_RE_BOX_MAX && r->save_token_item == PE_RE2_INK_RIBBON);
    CHECK(r->slot_width(0x0F) == 2 && r->slot_width(0x12) == 2 && r->slot_width(0x07) == 1);
    CHECK(r->is_unlimited(0x12, 1) && r->is_unlimited(0x0F, 0xFF) && !r->is_unlimited(0x0F, 50));
    CHECK(r->category(0x1E) == PE_RE_CAT_SAVE_TOKEN);
    CHECK(r->category(0x21) == PE_RE_CAT_RECOVERY);
    CHECK(r->category(0x07) == PE_RE_CAT_WEAPON);
    CHECK(r->category(0x15) == PE_RE_CAT_AMMO);
    CHECK(r->category(0x38) == PE_RE_CAT_KEY);

    PeReHealSpec hs = {0};
    CHECK(r->heal_spec(0x21, &hs) && hs.heal_pct == 30 && !hs.cure_poison);
    CHECK(r->heal_spec(0x29, &hs) && hs.heal_pct == 100 && hs.cure_poison);
    CHECK(!r->heal_spec(0x22, &hs)); /* Red Herb alone is not usable */

    const PeReCombineRecipe *rec = r->combine_recipe(0x38, 0x39);
    CHECK(rec && rec->result == 0x37);
    rec = r->combine_recipe(0x22, 0x21); /* commutative G+R */
    CHECK(rec && rec->result == 0x25);

    /* Reject NULL, empty, and duplicate registrations. */
    CHECK(pe_re_item_rules_register(NULL) == -1);
    CHECK(pe_re_item_rules_register(r) == -1);
    CHECK(pe_re_item_rules("unknown-game") == NULL);
}

static void test_stale_handles_and_box_transactions(void) {
    const PeReItemRules *r = pe_re_item_rules("re2");
    PeReInvState st = {0};
    pe_re_inv_reset(&st);
    PeReSession s = {.game = pe_re_game_named("re2")};

    CHECK(!pe_re_give(&s.progress, 0x38, 1));
    CHECK(!pe_re_give(&s.progress, 0x21, 1));

    PeReInvEntry pocket[8];
    CHECK(pe_re_inv_list_pocket(&st, &s, r, pocket, 8) == 2);
    const PeReInvRef old_ref0 = pocket[0].ref;
    const PeReInvRef old_ref1 = pocket[1].ref;

    /* Put slot 0 into box succeeds and bumps revision. */
    char msg[128] = "";
    CHECK(pe_re_inv_put_box(&st, &s, r, old_ref0, msg, sizeof msg) == PE_RE_INV_OK);
    CHECK(s.progress.held == 1 && s.progress.boxed == 1 && s.progress.box[0].item == 0x38);

    /* Replaying old_ref1 from previous revision MUST fail with STALE and mutate nothing. */
    CHECK(pe_re_inv_put_box(&st, &s, r, old_ref1, msg, sizeof msg) == PE_RE_INV_STALE);
    CHECK(s.progress.held == 1 && s.progress.boxed == 1);

    /* Wrong source ref (pocket ref passed to take_box) rejected as STALE. */
    CHECK(pe_re_inv_list_pocket(&st, &s, r, pocket, 8) == 1);
    CHECK(pe_re_inv_take_box(&st, &s, r, pocket[0].ref, msg, sizeof msg) == PE_RE_INV_STALE);

    /* Host weapon router failure (-1) leaves box item untouched (no partial mutation). */
    PeReInvEntry box[8];
    CHECK(pe_re_inv_list_box(&st, &s, r, box, 8) == 1);
    s.pickup_weapon = mock_weapon_route;
    s_weapon_route_ret = -1;
    s_weapon_route_calls = 0;
    CHECK(pe_re_inv_take_box(&st, &s, r, box[0].ref, msg, sizeof msg) == PE_RE_INV_FULL);
    CHECK(s_weapon_route_calls == 1 && s.progress.boxed == 1 && s.progress.held == 1);

    /* Host weapon router success (1) withdraws from box without consuming pocket slot. */
    s_weapon_route_ret = 1;
    CHECK(pe_re_inv_take_box(&st, &s, r, box[0].ref, msg, sizeof msg) == PE_RE_INV_OK);
    CHECK(s.progress.boxed == 0 && s.progress.held == 1 && s_weapon_route_item == 0x38);
}

static void test_combine_and_use_semantics(void) {
    const PeReItemRules *r = pe_re_item_rules("re2");
    PeReInvState st = {0};
    pe_re_inv_reset(&st);
    PeReSession s = {.game = pe_re_game_named("re2")};

    /* Three identical Green Herbs: combine slot 0 + slot 2 -> leaves slot 1 + new G+G (0x24). */
    CHECK(!pe_re_give(&s.progress, 0x21, 1));
    CHECK(!pe_re_give(&s.progress, 0x21, 1));
    CHECK(!pe_re_give(&s.progress, 0x21, 1));

    PeReInvEntry pocket[8];
    CHECK(pe_re_inv_list_pocket(&st, &s, r, pocket, 8) == 3);
    char msg[128] = "";
    uint16_t made = 0;

    /* Self-combine rejected with zero mutation. */
    CHECK(pe_re_inv_combine(&st, &s, r, pocket[0].ref, pocket[0].ref, &made, msg, sizeof msg) == PE_RE_INV_INCOMPATIBLE);
    CHECK(s.progress.held == 3 && made == 0);

    CHECK(pe_re_inv_combine(&st, &s, r, pocket[0].ref, pocket[2].ref, &made, msg, sizeof msg) == PE_RE_INV_OK);
    CHECK(made == 0x24 && s.progress.held == 2);
    CHECK(s.progress.pocket[0].item == 0x21 && s.progress.pocket[1].item == 0x24);

    /* Recovery use without host heal callback fails safely without consuming the herb. */
    CHECK(pe_re_inv_list_pocket(&st, &s, r, pocket, 8) == 2);
    CHECK(pe_re_inv_use(&st, &s, r, pocket[1].ref, msg, sizeof msg) == PE_RE_INV_UNAVAILABLE);
    CHECK(s.progress.held == 2);

    /* Recovery use with host heal callback heals once and consumes exact slot. */
    s.heal = mock_heal;
    s_heal_calls = 0;
    CHECK(pe_re_inv_use(&st, &s, r, pocket[1].ref, msg, sizeof msg) == PE_RE_INV_OK);
    CHECK(s_heal_calls == 1 && s.progress.held == 1 && s.progress.pocket[0].item == 0x21);

    /* Script-armed FG_USE takes priority and sets PE_RE_WORK_USE_ID. */
    CHECK(!pe_re_give(&s.progress, 0x37, 1));
    pe_re_flag_set(&s.progress.flags, PE_RE_FG_USE, 0x37, 1);
    pe_re_inv_touch(&st);
    CHECK(pe_re_inv_list_pocket(&st, &s, r, pocket, 8) == 2);
    CHECK(pe_re_inv_use(&st, &s, r, pocket[1].ref, msg, sizeof msg) == PE_RE_INV_OK);
    CHECK(s.progress.flags.work[PE_RE_WORK_USE_ID] == 0x37 && s.uses == 1);

    /* Unarmed key item -> NO_EFFECT, untouched. */
    pe_re_flag_set(&s.progress.flags, PE_RE_FG_USE, 0x37, 0);
    pe_re_inv_touch(&st);
    CHECK(pe_re_inv_list_pocket(&st, &s, r, pocket, 8) == 2);
    CHECK(pe_re_inv_use(&st, &s, r, pocket[1].ref, msg, sizeof msg) == PE_RE_INV_NO_EFFECT);
    CHECK(s.progress.held == 2);
}

static void test_synthetic_second_provider(void) {
    CHECK(pe_re_item_rules_register(&k_testgame_rules) == 0);
    const PeReItemRules *r = pe_re_item_rules("testgame");
    CHECK(r == &k_testgame_rules);

    PeReInvState st = {0};
    pe_re_inv_reset(&st);
    PeReSession s = {.player = 0}; /* 6-slot pocket for player 0 */
    CHECK(pe_re_inv_slots_max(&s.progress, 0, r) == 6);
    CHECK(pe_re_inv_slots_max(&s.progress, 1, r) == 8);

    /* Non-storable story item 0x90 rejected by put_box with zero mutation. */
    s.progress.pocket[0] = (PeReHeld){0x90, 1};
    s.progress.pocket[1] = (PeReHeld){0x91, 1}; /* 2-slot wide item */
    s.progress.pocket[2] = (PeReHeld){0x92, 3}; /* stack of 3 */
    s.progress.pocket[3] = (PeReHeld){0x93, 1};
    s.progress.held = 4;
    CHECK(pe_re_inv_slots_used(&s.progress, r) == 5); /* 1 + 2 + 1 + 1 */

    PeReInvEntry pocket[8];
    char msg[128] = "";
    CHECK(pe_re_inv_list_pocket(&st, &s, r, pocket, 8) == 4);
    CHECK(!pocket[0].can_store && pocket[1].can_store && pocket[1].width == 2);
    CHECK(pe_re_inv_put_box(&st, &s, r, pocket[0].ref, msg, sizeof msg) == PE_RE_INV_INCOMPATIBLE);
    CHECK(s.progress.held == 4 && s.progress.boxed == 0);

    /* Ordered recipe (0x92 + 0x93 works; 0x93 + 0x92 rejected). */
    uint16_t made = 0;
    CHECK(pe_re_inv_combine(&st, &s, r, pocket[3].ref, pocket[2].ref, &made, msg, sizeof msg) == PE_RE_INV_INCOMPATIBLE);
    CHECK(pe_re_inv_combine(&st, &s, r, pocket[2].ref, pocket[3].ref, &made, msg, sizeof msg) == PE_RE_INV_OK);
    CHECK(made == 0x94 && s.progress.held == 4); /* 0x92 reduced from 3->1, 0x93 dropped, 0x94 added */
    CHECK(s.progress.pocket[2].item == 0x92 && s.progress.pocket[2].count == 1);
    CHECK(s.progress.pocket[3].item == 0x94 && s.progress.pocket[3].count == 1);

    /* Box cap = 3 enforced cleanly. */
    s.progress.box[0] = (PeReHeld){0xA0, 1};
    s.progress.box[1] = (PeReHeld){0xA1, 1};
    s.progress.box[2] = (PeReHeld){0xA2, 1};
    s.progress.boxed = 3;
    pe_re_inv_touch(&st);
    CHECK(pe_re_inv_list_pocket(&st, &s, r, pocket, 8) == 4);
    CHECK(pe_re_inv_put_box(&st, &s, r, pocket[1].ref, msg, sizeof msg) == PE_RE_INV_FULL);
    CHECK(s.progress.boxed == 3 && s.progress.held == 4);

    pe_re_item_rules_unregister("testgame");
    CHECK(pe_re_item_rules("testgame") == NULL);
}

static void test_save_v5_layout_unchanged(void) {
    CHECK(PE_RE_SAVE_SIZE == 2046);
    PeReSession s = {.game = pe_re_game_named("re2"), .stage = 1, .room = 2};
    CHECK(!pe_re_give(&s.progress, 0x24, 1));
    CHECK(!pe_re_box_put(&s.progress, 0));
    uint8_t buf[PE_RE_SAVE_SIZE] = {0};
    pe_re_save_encode(&s, 0, buf);
    PeReSaved out = {0};
    CHECK(pe_re_save_decode(buf, &out) == 0);
    CHECK(out.progress.boxed == 1 && out.progress.box[0].item == 0x24);
}

int main(void) {
    test_re2_rules_and_registry();
    test_stale_handles_and_box_transactions();
    test_combine_and_use_semantics();
    test_synthetic_second_provider();
    test_save_v5_layout_unchanged();
    if (s_fail) {
        fprintf(stderr, "pe_mod_re_inv_test: FAILED\n");
        return 1;
    }
    puts("pe_mod_re_inv_test: passed (RE2 rules, stale refs, atomic box/combine/use, synthetic provider, save v5)");
    return 0;
}
