/* Phase A unit tests for the portable item rules provider (pe_re_item_rules) and transactional
 * inventory facade (pe_re_inv), including a synthetic second game provider and save v5 invariants. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pe_re_inv.h"
#include "pe_re_item_rules.h"
#include "pe_re_save.h"
#include "re_host.h"
#include "pe_re_game_re2.h"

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
    CHECK(r->category(0x26) == PE_RE_CAT_RECOVERY);
    CHECK(r->category(0x07) == PE_RE_CAT_WEAPON);
    CHECK(r->category(0x15) == PE_RE_CAT_AMMO);
    CHECK(r->category(0x38) == PE_RE_CAT_KEY);

    PeReHealSpec hs = {0};
    CHECK(r->heal_spec(0x26, &hs) && hs.heal_pct == 25 && !hs.cure_poison);
    CHECK(r->heal_spec(0x2E, &hs) && hs.heal_pct == 100 && hs.cure_poison);
    CHECK(!r->heal_spec(0x27, &hs)); /* Red Herb alone is not usable */

    const PeReCombineRecipe *rec = r->combine_recipe(0x38, 0x39);
    CHECK(rec && rec->result == 0x37);
    rec = r->combine_recipe(0x27, 0x26); /* commutative G+R */
    CHECK(rec && rec->result == 0x2A);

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
    CHECK(!pe_re_give(&s.progress, 0x26, 1));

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

    /* Three identical Green Herbs: combine slot 0 + slot 2 -> leaves slot 1 + new G+G (0x29). */
    CHECK(!pe_re_give(&s.progress, 0x26, 1));
    CHECK(!pe_re_give(&s.progress, 0x26, 1));
    CHECK(!pe_re_give(&s.progress, 0x26, 1));

    PeReInvEntry pocket[8];
    CHECK(pe_re_inv_list_pocket(&st, &s, r, pocket, 8) == 3);
    char msg[128] = "";
    uint16_t made = 0;

    /* Self-combine rejected with zero mutation. */
    CHECK(pe_re_inv_combine(&st, &s, r, pocket[0].ref, pocket[0].ref, &made, msg, sizeof msg) == PE_RE_INV_INCOMPATIBLE);
    CHECK(s.progress.held == 3 && made == 0);

    CHECK(pe_re_inv_combine(&st, &s, r, pocket[0].ref, pocket[2].ref, &made, msg, sizeof msg) == PE_RE_INV_OK);
    CHECK(made == 0x29 && s.progress.held == 2);
    CHECK(s.progress.pocket[0].item == 0x26 && s.progress.pocket[1].item == 0x29);

    /* Recovery use without host heal callback fails safely without consuming the herb. */
    CHECK(pe_re_inv_list_pocket(&st, &s, r, pocket, 8) == 2);
    CHECK(pe_re_inv_use(&st, &s, r, pocket[1].ref, msg, sizeof msg) == PE_RE_INV_UNAVAILABLE);
    CHECK(s.progress.held == 2);

    /* Recovery use with host heal callback heals once and consumes exact slot. */
    s.heal = mock_heal;
    s_heal_calls = 0;
    CHECK(pe_re_inv_use(&st, &s, r, pocket[1].ref, msg, sizeof msg) == PE_RE_INV_OK);
    CHECK(s_heal_calls == 1 && s.progress.held == 1 && s.progress.pocket[0].item == 0x26);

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
    CHECK(!pe_re_give(&s.progress, 0x29, 1));
    CHECK(!pe_re_box_put(&s.progress, 0));
    uint8_t buf[PE_RE_SAVE_SIZE] = {0};
    pe_re_save_encode(&s, 0, buf);
    PeReSaved out = {0};
    CHECK(pe_re_save_decode(buf, &out) == 0);
    CHECK(out.progress.boxed == 1 && out.progress.box[0].item == 0x29);
}

static PeReSession *s_wep_sess;
static int s_wep_fail_store, s_wep_fail_withdraw;
static int s_wep_store_calls, s_wep_withdraw_calls;

static int mock_weapon_store(const char *game, uint16_t item, char *say, size_t n) {
    (void)game;
    s_wep_store_calls++;
    if (s_wep_fail_store) {
        if (say && n) snprintf(say, n, "Refused store.");
        return 0;
    }
    for (int i = 0; i < PE_RE_OWNED_WEAPONS; i++) {
        if (s_wep_sess->progress.weapons[i].item == item && !s_wep_sess->progress.weapons[i].stored) {
            s_wep_sess->progress.weapons[i].stored = 1;
            if (s_wep_sess->progress.equipped_weapon == item) s_wep_sess->progress.equipped_weapon = 0;
            return 1;
        }
    }
    return 0;
}

static int mock_weapon_withdraw(const char *game, uint16_t item, char *say, size_t n) {
    (void)game;
    s_wep_withdraw_calls++;
    if (s_wep_fail_withdraw) {
        if (say && n) snprintf(say, n, "Weapon inventory full.");
        return 0;
    }
    for (int i = 0; i < PE_RE_OWNED_WEAPONS; i++) {
        if (s_wep_sess->progress.weapons[i].item == item && s_wep_sess->progress.weapons[i].stored) {
            s_wep_sess->progress.weapons[i].stored = 0;
            return 1;
        }
    }
    return 0;
}

static void test_weapon_storage_phase_d(void) {
    const PeReItemRules *rules = pe_re_item_rules("re2");
    PeReSession s = {.game = pe_re_game_named("re2"), .stage = 1, .room = 2};
    PeReInvState inv = {0};
    pe_re_inv_reset(&inv);
    s_wep_sess = &s;
    s_wep_fail_store = s_wep_fail_withdraw = 0;
    s_wep_store_calls = s_wep_withdraw_calls = 0;

    /* Owned Grenade Launcher (0x09) with 4 Flame Rounds (0x19) and endless Gatling Gun (0x12). */
    s.progress.weapons[0] = (PeReOwnedWeapon){0x09, 4, 0x19, 0};
    s.progress.weapons[1] = (PeReOwnedWeapon){0x12, 0xFF, 0, 0};
    s.progress.equipped_weapon = 0x09;
    CHECK(pe_re_carries(&s.progress, 0x09) == 1);

    /* Without host callbacks, storing returns UNAVAILABLE and leaves state untouched. */
    PeReInvEntry weps[4];
    CHECK(pe_re_inv_list_weapons(&inv, &s, rules, weps, 4) == 2);
    CHECK(weps[0].can_store == 0);
    char msg[128] = "";
    CHECK(pe_re_inv_put_box(&inv, &s, rules, weps[0].ref, msg, sizeof msg) == PE_RE_INV_UNAVAILABLE);
    CHECK(s.progress.weapons[0].stored == 0 && pe_re_carries(&s.progress, 0x09) == 1);

    /* Wire callbacks and test failure injection first: state & revision must stay untouched. */
    s.weapon_store = mock_weapon_store;
    s.weapon_withdraw = mock_weapon_withdraw;
    s_wep_fail_store = 1;
    const uint32_t rev_before = inv.revision;
    CHECK(pe_re_inv_list_weapons(&inv, &s, rules, weps, 4) == 2 && weps[0].can_store == 1);
    CHECK(pe_re_inv_put_box(&inv, &s, rules, weps[0].ref, msg, sizeof msg) == PE_RE_INV_FAILED);
    CHECK(s.progress.weapons[0].stored == 0 && inv.revision == rev_before);

    /* Store Grenade Launcher and Gatling Gun cleanly. */
    s_wep_fail_store = 0;
    CHECK(pe_re_inv_put_box(&inv, &s, rules, weps[0].ref, msg, sizeof msg) == PE_RE_INV_OK);
    CHECK(s.progress.weapons[0].stored == 1);
    CHECK(s.progress.equipped_weapon == 0);
    CHECK(pe_re_carries(&s.progress, 0x09) == 0); /* stored weapon cannot satisfy script checks */
    CHECK(pe_re_box_total_used(&s.progress) == 1);

    /* Re-list weapons (only Gatling Gun carried now) and store it too. */
    CHECK(pe_re_inv_list_weapons(&inv, &s, rules, weps, 4) == 1 && weps[0].item == 0x12);
    CHECK(pe_re_inv_put_box(&inv, &s, rules, weps[0].ref, msg, sizeof msg) == PE_RE_INV_OK);
    CHECK(pe_re_box_total_used(&s.progress) == 2);

    /* Save v6 round-trip: exact loaded rounds, ammo_item, endless, and stored flag preserved! */
    uint8_t buf[PE_RE_SAVE_SIZE] = {0};
    pe_re_save_encode(&s, 1, buf);
    PeReSaved dec = {0};
    CHECK(pe_re_save_decode(buf, &dec) == 0);
    CHECK(dec.progress.weapons[0].item == 0x09 && dec.progress.weapons[0].loaded == 4 &&
          dec.progress.weapons[0].ammo_item == 0x19 && dec.progress.weapons[0].stored == 1);
    CHECK(dec.progress.weapons[1].item == 0x12 && dec.progress.weapons[1].loaded == 0xFF &&
          dec.progress.weapons[1].stored == 1);

    /* Upgrade from v5 succeeds cleanly. */
    uint8_t upg[PE_RE_SAVE_SIZE] = {0};
    CHECK(pe_re_save_upgrade(upg, buf, PE_RE_SAVE_SIZE_V5, 5) == 0);

    /* Corrupt save where equipped_weapon is marked stored must be rejected. */
    uint8_t bad[PE_RE_SAVE_SIZE];
    memcpy(bad, buf, sizeof bad);
    bad[PE_RE_SAVE_SIZE_V2] = 0x09;
    bad[PE_RE_SAVE_SIZE_V2 + 1] = 0x00;
    CHECK(pe_re_save_decode(bad, &dec) == -1);

    /* Withdraw failure injection: stored flag stays 1 and revision unchanged. */
    PeReInvEntry boxed[8];
    CHECK(pe_re_inv_list_box(&inv, &s, rules, boxed, 8) == 2);
    CHECK(boxed[0].ref.source == PE_RE_INV_GUEST_WEAPON && boxed[0].item == 0x09 &&
          boxed[0].count == 4 && boxed[0].ammo_item == 0x19);
    s_wep_fail_withdraw = 1;
    const uint32_t rev_w = inv.revision;
    CHECK(pe_re_inv_take_box(&inv, &s, rules, boxed[0].ref, msg, sizeof msg) == PE_RE_INV_FAILED);
    CHECK(s.progress.weapons[0].stored == 1 && inv.revision == rev_w);

    /* Withdraw Grenade Launcher cleanly: exact loaded=4, ammo_item=0x19 restored. */
    s_wep_fail_withdraw = 0;
    CHECK(pe_re_inv_take_box(&inv, &s, rules, boxed[0].ref, msg, sizeof msg) == PE_RE_INV_OK);
    CHECK(s.progress.weapons[0].stored == 0 && s.progress.weapons[0].loaded == 4 &&
          s.progress.weapons[0].ammo_item == 0x19);
    CHECK(pe_re_carries(&s.progress, 0x09) == 1);
    CHECK(pe_re_box_total_used(&s.progress) == 1);

    /* Full box (63 ordinary + 1 stored weapon = 64/64) blocks storing another weapon before host call. */
    for (int i = 0; i < 63; i++) {
        s.progress.box[i].item = 0x26;
        s.progress.box[i].count = 1;
    }
    s.progress.boxed = 63;
    CHECK(pe_re_box_total_used(&s.progress) == 64);
    CHECK(pe_re_inv_list_weapons(&inv, &s, rules, weps, 4) == 1 && weps[0].can_store == 0);
    const int calls_before = s_wep_store_calls;
    CHECK(pe_re_inv_put_box(&inv, &s, rules, weps[0].ref, msg, sizeof msg) == PE_RE_INV_FULL);
    CHECK(s_wep_store_calls == calls_before);
}

/* T1-8: the two ways a run comes back from the title. "Load from card": a re-play-0.4 card record is
 * version 5, the same 2046 bytes, its weapon records' ammo_item never with bit 15; the host hands it to
 * pe_re_save_upgrade, which keeps every byte, and the weapons come back carried, as they were. "Last
 * room": the checkpoint file is read whole and goes through pe_re_save_decode_checkpoint; a weapon put
 * in the Item Box comes back stored, its rounds, its ammo and the box's count as they were. */
static void test_title_resume_and_v5_card(void) {
    PeReSession s = {.game = pe_re_game_named("re2"), .stage = 1, .room = 2, .x = 1500, .z = -2500, .facing = 2048};
    CHECK(!pe_re_give(&s.progress, 0x14, 30));                         /* Handgun Ammo */
    CHECK(!pe_re_box_put(&s.progress, 0));
    s.progress.weapons[0] = (PeReOwnedWeapon){0x09, 4, 0x19, 0};       /* Grenade Launcher, Flame Rounds */
    s.progress.weapons[1] = (PeReOwnedWeapon){0x12, 0xFF, 0, 0};       /* Gatling Gun, endless */
    s.progress.equipped_weapon = 0x09;

    /* a v5 card: what re-play-0.4 wrote for the same run, no weapon stored (bit 15 clear in every record) */
    uint8_t v5[PE_RE_SAVE_SIZE] = {0}, card[PE_RE_SAVE_SIZE];
    pe_re_save_encode(&s, 1, v5);
    CHECK(PE_RE_SAVE_SIZE_V5 == PE_RE_SAVE_SIZE);
    CHECK(pe_re_save_upgrade(card, v5, PE_RE_SAVE_SIZE_V5, 5) == 0 && !memcmp(card, v5, sizeof card));
    CHECK(pe_re_save_upgrade(card, v5, PE_RE_SAVE_SIZE_V5, PE_RE_SAVE_VERSION) < 0);    /* the host never upgrades its own version */
    PeReSaved got = {0};
    CHECK(pe_re_save_decode(card, &got) == 0 && got.game == s.game && got.playing);
    CHECK(got.stage == 1 && got.room == 2 && got.x == 1500 && got.z == -2500 && got.facing == 2048);
    CHECK(got.progress.equipped_weapon == 0x09);
    CHECK(got.progress.weapons[0].item == 0x09 && got.progress.weapons[0].loaded == 4 &&
          got.progress.weapons[0].ammo_item == 0x19 && !got.progress.weapons[0].stored);
    CHECK(got.progress.weapons[1].item == 0x12 && got.progress.weapons[1].loaded == 0xFF && !got.progress.weapons[1].stored);
    CHECK(got.progress.boxed == 1 && got.progress.box[0].item == 0x14 && got.progress.box[0].count == 30);
    CHECK(pe_re_carries(&got.progress, 0x09) == 1 && pe_re_box_total_used(&got.progress) == 1);

    /* then both weapons into the Item Box (the host's store moves them; here, the flags it leaves) */
    s.progress.weapons[0].stored = 1, s.progress.weapons[1].stored = 1, s.progress.equipped_weapon = 0;
    uint8_t file[PE_RE_SAVE_SIZE] = {0};
    pe_re_save_encode(&s, 1, file);
    CHECK((file[PE_RE_SAVE_SIZE_V2 + 2 + 5] & 0x80) && (file[PE_RE_SAVE_SIZE_V2 + 2 + 6 + 5] & 0x80));
    memset(&got, 0, sizeof got);
    CHECK(pe_re_save_decode_checkpoint(file, PE_RE_SAVE_SIZE, &got) == 0 && got.playing && got.room == 2);
    CHECK(got.progress.weapons[0].stored && got.progress.weapons[0].loaded == 4 && got.progress.weapons[0].ammo_item == 0x19);
    CHECK(got.progress.weapons[1].stored && got.progress.weapons[1].loaded == 0xFF && !got.progress.equipped_weapon);
    CHECK(pe_re_carries(&got.progress, 0x09) == 0 && pe_re_box_total_used(&got.progress) == 3);
    uint8_t again[PE_RE_SAVE_SIZE] = {0};
    PeReSession back = {.game = got.game, .player = got.player, .stage = got.stage, .room = got.room,
                        .x = got.x, .z = got.z, .facing = got.facing, .camera = got.camera, .floor = got.floor,
                        .progress = got.progress};
    pe_re_save_encode(&back, 1, again);
    CHECK(!memcmp(file, again, sizeof file));                          /* loaded and saved again: the same */
    /* a weapon marked stored can't be the one in her hands: such a card is refused, not half-loaded */
    file[PE_RE_SAVE_SIZE_V2] = 0x09, file[PE_RE_SAVE_SIZE_V2 + 1] = 0;
    CHECK(pe_re_save_decode_checkpoint(file, PE_RE_SAVE_SIZE, &got) < 0);
}

static int s_rec_rc, s_rec_pct, s_rec_cure, s_rec_battle, s_rec_calls;
static int mock_recover(int heal_pct, int cure_poison, int in_battle, char *say, size_t n) {
    s_rec_calls++;
    s_rec_pct = heal_pct;
    s_rec_cure = cure_poison;
    s_rec_battle = in_battle;
    if (s_rec_rc == 0 && say && n) snprintf(say, n, "HP is already full.");
    else if (s_rec_rc < 0 && say && n) snprintf(say, n, "Defeated.");
    else if (s_rec_rc > 0 && say && n) snprintf(say, n, "Recovered.");
    return s_rec_rc;
}

static void test_battle_recovery_phase_e(void) {
    const PeReItemRules *rules = pe_re_item_rules("re2");
    PeReSession s = {.game = pe_re_game_named("re2"), .recover = mock_recover};
    PeReInvState inv = {0};
    pe_re_inv_reset(&inv);
    CHECK(!pe_re_give(&s.progress, 0x26, 1)); /* Green Herb (25% HP) */
    CHECK(!pe_re_give(&s.progress, 0x28, 1)); /* Blue Herb (cure poison) */
    CHECK(!pe_re_give(&s.progress, 0x59, 1)); /* Spade Key (not recovery) */

    PeReInvEntry rec[8];
    CHECK(pe_re_inv_list_battle_recovery(&inv, &s, rules, rec, 8) == 2);
    CHECK(rec[0].item == 0x26 && rec[1].item == 0x28);

    char msg[128] = "";
    /* No-effect (full HP): MUST NOT consume herb. */
    s_rec_rc = 0; s_rec_calls = 0;
    CHECK(pe_re_inv_use_battle(&inv, &s, rules, rec[0].ref, msg, sizeof msg) == PE_RE_INV_NO_EFFECT);
    CHECK(s.progress.held == 3 && s_rec_calls == 1);

    /* Failure/defeat: MUST NOT consume herb. */
    s_rec_rc = -1;
    CHECK(pe_re_inv_use_battle(&inv, &s, rules, rec[0].ref, msg, sizeof msg) == PE_RE_INV_FAILED);
    CHECK(s.progress.held == 3);

    /* Success: consumes once, passes exact heal_pct & in_battle=1, stale retry rejected. */
    s_rec_rc = 1;
    CHECK(pe_re_inv_use_battle(&inv, &s, rules, rec[0].ref, msg, sizeof msg) == PE_RE_INV_OK);
    CHECK(s.progress.held == 2 && s_rec_pct == 25 && s_rec_cure == 0 && s_rec_battle == 1);
    CHECK(pe_re_inv_use_battle(&inv, &s, rules, rec[0].ref, msg, sizeof msg) == PE_RE_INV_STALE);

    /* Non-recovery item rejected cleanly. */
    PeReInvEntry pocket[8];
    CHECK(pe_re_inv_list_pocket(&inv, &s, rules, pocket, 8) == 2);
    CHECK(pe_re_inv_use_battle(&inv, &s, rules, pocket[1].ref, msg, sizeof msg) == PE_RE_INV_INCOMPATIBLE);
    CHECK(s.progress.held == 2);
}

/* RE2's gun parts: a part combines with a carried gun it fits (either order); the host changes the gun,
 * one part is used up; a refused or stored gun, or a gun the part doesn't fit, leaves everything as it was. */
static int s_up_calls, s_up_refuse;
static uint16_t s_up_from, s_up_to;
static PeReSession *s_up_sess;
static int mock_weapon_upgrade(const char *game, uint16_t from, uint16_t to, char *say, size_t n) {
    (void)game;
    s_up_calls++, s_up_from = from, s_up_to = to;
    if (s_up_refuse) { snprintf(say, n, "No room."); return 0; }
    for (unsigned i = 0; i < PE_RE_OWNED_WEAPONS; i++)
        if (s_up_sess->progress.weapons[i].item == from) s_up_sess->progress.weapons[i].item = to;
    return 1;
}

static void test_gun_parts(void) {
    const PeReItemRules *r = pe_re_item_rules("re2");
    CHECK(r && r->weapon_recipe);
    static const uint16_t parts[3][3] = {{0x20, 0x02, 0x04}, {0x21, 0x05, 0x06}, {0x22, 0x07, 0x08}};
    for (int i = 0; i < 3; i++) {
        const PeReCombineRecipe *a = r->weapon_recipe(parts[i][0], parts[i][1]);
        const PeReCombineRecipe *b = r->weapon_recipe(parts[i][1], parts[i][0]);
        CHECK(a && a->result == parts[i][2] && b && b->result == parts[i][2]);
    }
    CHECK(!r->weapon_recipe(0x20, 0x03));                  /* Claire's handgun takes no parts */
    CHECK(!r->weapon_recipe(0x20, 0x05) && !r->weapon_recipe(0x21, 0x02) && !r->weapon_recipe(0x20, 0x26));

    static PeReSession s;
    memset(&s, 0, sizeof s);
    s.game = pe_re_game_named("re2");
    s.progress.slot_width = r->slot_width;
    s_up_sess = &s;
    PeReInvState st;
    pe_re_inv_reset(&st);
    pe_re_give(&s.progress, 0x20, 2);                      /* two Handgun Parts (one would do in RE2) */
    s.progress.weapons[0] = (PeReOwnedWeapon){0x03, 5, 0x14, 0};   /* Claire's handgun only */
    PeReInvEntry pocket[8], weps[4];
    char msg[128] = "";
    uint16_t made = 0;
    s.weapon_upgrade = mock_weapon_upgrade;
    CHECK(pe_re_inv_list_pocket(&st, &s, r, pocket, 8) == 1 && !pocket[0].can_combine);
    CHECK(!pe_re_inv_part_fits(&s, r, 0x20));
    CHECK(pe_re_inv_list_weapons(&st, &s, r, weps, 4) == 1);
    s_up_calls = 0;
    CHECK(pe_re_inv_upgrade(&st, &s, r, pocket[0].ref, weps[0].ref, &made, msg, sizeof msg) == PE_RE_INV_INCOMPATIBLE);
    CHECK(!s_up_calls && s.progress.pocket[0].count == 2);

    s.progress.weapons[1] = (PeReOwnedWeapon){0x02, 9, 0x14, 0};   /* Leon's handgun, carried */
    CHECK(pe_re_inv_list_pocket(&st, &s, r, pocket, 8) == 1 && pocket[0].can_combine);
    CHECK(pe_re_inv_part_fits(&s, r, 0x20));
    CHECK(pe_re_inv_list_weapons(&st, &s, r, weps, 4) == 2 && weps[1].item == 0x02);

    s.weapon_upgrade = NULL;                               /* no host: nothing to do it with */
    CHECK(!pe_re_inv_part_fits(&s, r, 0x20));
    CHECK(pe_re_inv_upgrade(&st, &s, r, pocket[0].ref, weps[1].ref, &made, msg, sizeof msg) == PE_RE_INV_UNAVAILABLE);
    s.weapon_upgrade = mock_weapon_upgrade;

    s_up_refuse = 1;                                       /* the host refuses: nothing changes */
    const uint32_t rev = st.revision;
    CHECK(pe_re_inv_upgrade(&st, &s, r, pocket[0].ref, weps[1].ref, &made, msg, sizeof msg) == PE_RE_INV_FAILED);
    CHECK(s_up_calls == 1 && s.progress.pocket[0].count == 2 && s.progress.weapons[1].item == 0x02 &&
          st.revision == rev && !strcmp(msg, "No room."));
    s_up_refuse = 0;

    /* the gun first, the part second: the same */
    CHECK(pe_re_inv_upgrade(&st, &s, r, weps[1].ref, pocket[0].ref, &made, msg, sizeof msg) == PE_RE_INV_OK);
    CHECK(s_up_from == 0x02 && s_up_to == 0x04 && made == 0x04 && s.progress.weapons[1].item == 0x04);
    CHECK(s.progress.held == 1 && s.progress.pocket[0].item == 0x20 && s.progress.pocket[0].count == 1);
    CHECK(strstr(msg, "Made the") != NULL);

    /* the last part goes; a stored gun takes none */
    s.progress.weapons[1].item = 0x02;
    CHECK(pe_re_inv_list_pocket(&st, &s, r, pocket, 8) == 1 && pe_re_inv_list_weapons(&st, &s, r, weps, 4) == 2);
    CHECK(pe_re_inv_upgrade(&st, &s, r, pocket[0].ref, weps[1].ref, &made, msg, sizeof msg) == PE_RE_INV_OK);
    CHECK(s.progress.held == 0);

    pe_re_give(&s.progress, 0x21, 1);
    s.progress.weapons[1] = (PeReOwnedWeapon){0x05, 6, 0x16, 1};   /* Magnum in the box */
    CHECK(pe_re_inv_list_pocket(&st, &s, r, pocket, 8) == 1 && !pocket[0].can_combine);
    CHECK(!pe_re_inv_part_fits(&s, r, 0x21));
    s_up_calls = 0;
    PeReInvRef stored = {0};
    stored = weps[1].ref;                                  /* a stale ref to that slot */
    CHECK(pe_re_inv_upgrade(&st, &s, r, pocket[0].ref, stored, &made, msg, sizeof msg) != PE_RE_INV_OK);
    CHECK(!s_up_calls && s.progress.held == 1 && s.progress.weapons[1].item == 0x05);
}

int main(void) {
    test_re2_rules_and_registry();
    test_stale_handles_and_box_transactions();
    test_combine_and_use_semantics();
    test_synthetic_second_provider();
    test_save_v5_layout_unchanged();
    test_weapon_storage_phase_d();
    test_title_resume_and_v5_card();
    test_battle_recovery_phase_e();
    test_gun_parts();
    if (s_fail) {
        fprintf(stderr, "pe_mod_re_inv_test: FAILED\n");
        return 1;
    }
    puts("pe_mod_re_inv_test: passed (RE2 rules, stale refs, atomic box/combine/use, synthetic provider, save v6, weapon storage, title resume and v5 card, gun parts)");
    return 0;
}
