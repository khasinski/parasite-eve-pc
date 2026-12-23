/* Host-free unit tests for Phase B: PeReMenu modal controller, PeReUiFrame snapshot,
 * and paginated text-dialogue fallback (including 64-item Item Box reachability). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pe_re_inv.h"
#include "pe_re_item_rules.h"
#include "pe_re_menu.h"
#include "pe_re_session.h"
#include "re_host.h"
#include "pe_re_game_re2.h"
#include "pe_re2_decomp.h"

const ReHost *re_host(void) { return NULL; }

static int s_fail = 0;

#define CHECK(cond, msg) do { \
    if (!(cond)) { \
        fprintf(stderr, "FAIL (%s:%d): %s\n", __FILE__, __LINE__, msg); \
        s_fail++; \
    } \
} while (0)

static void init_env(PeReSession *s, PeReInvState *inv, PeReMenu *m) {
    memset(s, 0, sizeof(*s));
    s->progress.slot_width = pe_re_item_rules_re2.slot_width;   /* RE2's pocket */
    memset(inv, 0, sizeof(*inv));
    pe_re_inv_reset(inv);
    pe_re_menu_init(m);
}

static int find_row_by_item(const PeReUiFrame *f, uint16_t item, PeReMenuActionKind act) {
    for (int i = 0; i < f->row_count; i++) {
        if (f->rows[i].item == item && (act == PE_RE_MENU_ACT_NONE || f->rows[i].action == act))
            return i;
    }
    return -1;
}

static int find_row_by_action(const PeReUiFrame *f, PeReMenuActionKind act) {
    for (int i = 0; i < f->row_count; i++) {
        if (f->rows[i].action == act) return i;
    }
    return -1;
}

/* 1. Status -> Item Actions -> Combine -> Round Actions -> Map -> Back/Close */
static void test_status_flow(void) {
    PeReSession s;
    PeReInvState inv;
    PeReMenu m;
    init_env(&s, &inv, &m);
    const PeReItemRules *rules = pe_re_item_rules("re2");
    CHECK(rules != NULL, "re2 item rules registered");

    /* Populate pocket: Green Herb (0x26), Red Herb (0x27), Spade Key (0x59). */
    s.progress.pocket[0].item = 0x26; s.progress.pocket[0].count = 1;
    s.progress.pocket[1].item = 0x27; s.progress.pocket[1].count = 1;
    s.progress.pocket[2].item = 0x59; s.progress.pocket[2].count = 1;
    s.progress.held = 3;

    PeReMenuRound rounds[1] = {{ 0x18, 6, 1 }};
    PeReMenuHostInfo hinfo = { rounds, 1, "test host" };

    pe_re_menu_open_status(&m, 0);
    CHECK(pe_re_menu_active(&m) == 1, "menu active after open_status");
    CHECK(pe_re_menu_screen(&m) == PE_RE_SCREEN_STATUS, "top screen is STATUS");

    PeReUiFrame f;
    pe_re_menu_build_frame(&m, &inv, &s, rules, &hinfo, &f);
    CHECK(f.screen == PE_RE_SCREEN_STATUS, "frame screen STATUS");
    CHECK(f.slots_used == 3, "slots_used == 3");
    CHECK(f.slots_max == 8, "slots_max == 8");

    int green_idx = find_row_by_item(&f, 0x26, PE_RE_MENU_ACT_OPEN_ITEM_ACTIONS);
    CHECK(green_idx >= 0, "Green Herb present in Status");
    int round_idx = find_row_by_item(&f, 0x18, PE_RE_MENU_ACT_OPEN_ROUND_ACTIONS);
    CHECK(round_idx >= 0, "Grenade Rounds present in Status");
    int map_idx = find_row_by_action(&f, PE_RE_MENU_ACT_OPEN_MAP);
    CHECK(map_idx >= 0, "Map row present in Status");

    /* Select Green Herb -> ITEM_ACTIONS */
    PeReMenuEvent ev;
    pe_re_menu_select(&m, &inv, &s, rules, &hinfo, green_idx, &ev);
    CHECK(pe_re_menu_screen(&m) == PE_RE_SCREEN_ITEM_ACTIONS, "entered ITEM_ACTIONS");

    pe_re_menu_build_frame(&m, &inv, &s, rules, &hinfo, &f);
    int comb_idx = find_row_by_action(&f, PE_RE_MENU_ACT_OPEN_COMBINE);
    CHECK(comb_idx >= 0, "Combine option offered for Green Herb when Red Herb is present");

    /* Enter COMBINE screen and combine with Red Herb (0x27) */
    pe_re_menu_select(&m, &inv, &s, rules, &hinfo, comb_idx, &ev);
    CHECK(pe_re_menu_screen(&m) == PE_RE_SCREEN_COMBINE, "entered COMBINE");

    pe_re_menu_build_frame(&m, &inv, &s, rules, &hinfo, &f);
    int red_idx = find_row_by_item(&f, 0x27, PE_RE_MENU_ACT_COMBINE_WITH);
    CHECK(red_idx >= 0, "Red Herb listed as combine partner");
    pe_re_menu_select(&m, &inv, &s, rules, &hinfo, red_idx, &ev);
    CHECK(ev.kind == PE_RE_MENU_EV_SAY, "combine emits SAY message");
    CHECK(!pe_re_menu_active(&m), "combine closes menu to display SAY message");
    CHECK(s.progress.held == 2, "pocket shrunk from 3 to 2 after herb combine");
    CHECK(pe_re_has(&s.progress, 0x2A) && !pe_re_has(&s.progress, 0x26) && !pe_re_has(&s.progress, 0x27),
          "Green (0x26) + Red (0x27) combined into Mixed Herb G+R (0x2A), as RE2's ST_SUB04.C mix table");

    /* Reopen Status -> Round Actions -> Load Round */
    pe_re_menu_open_status(&m, 0);
    pe_re_menu_build_frame(&m, &inv, &s, rules, &hinfo, &f);
    round_idx = find_row_by_item(&f, 0x18, PE_RE_MENU_ACT_OPEN_ROUND_ACTIONS);
    CHECK(round_idx >= 0, "Grenade Rounds listed in Status");
    pe_re_menu_select(&m, &inv, &s, rules, &hinfo, round_idx, &ev);
    CHECK(pe_re_menu_screen(&m) == PE_RE_SCREEN_ROUND_ACTIONS, "entered ROUND_ACTIONS");
    pe_re_menu_build_frame(&m, &inv, &s, rules, &hinfo, &f);
    int load_idx = find_row_by_action(&f, PE_RE_MENU_ACT_LOAD_ROUND);
    CHECK(load_idx >= 0, "Load round action present");
    pe_re_menu_select(&m, &inv, &s, rules, &hinfo, load_idx, &ev);
    CHECK(ev.kind == PE_RE_MENU_EV_LOAD_ROUND && ev.param == 0x18, "LOAD_ROUND event emitted for 0x18");

    /* Reopen Status -> Open Map -> Cancel back to Status preserving cursor -> Cancel to close */
    pe_re_menu_open_status(&m, 0);
    pe_re_menu_build_frame(&m, &inv, &s, rules, &hinfo, &f);
    map_idx = find_row_by_action(&f, PE_RE_MENU_ACT_OPEN_MAP);
    pe_re_menu_select(&m, &inv, &s, rules, &hinfo, map_idx, &ev);
    CHECK(pe_re_menu_screen(&m) == PE_RE_SCREEN_MAP, "entered MAP");
    pe_re_menu_cancel(&m, &ev);
    CHECK(pe_re_menu_screen(&m) == PE_RE_SCREEN_STATUS, "cancel from MAP returned to STATUS");
    CHECK(m.stack[m.depth - 1].cursor == map_idx, "STATUS cursor preserved after MAP cancel");
    pe_re_menu_cancel(&m, &ev);
    CHECK(!pe_re_menu_active(&m) && ev.kind == PE_RE_MENU_EV_CLOSED, "cancel from STATUS closes menu");
}

/* 2. 64-item Item Box pagination: reach and withdraw the 64th box item with max_choices = 8 */
static void test_item_box_64_pagination(void) {
    PeReSession s;
    PeReInvState inv;
    PeReMenu m;
    init_env(&s, &inv, &m);
    const PeReItemRules *rules = pe_re_item_rules("re2");

    /* 2 pocket items + 64 box items (63 Ink Ribbons + Spade Key 0x59 at slot 63). */
    s.progress.pocket[0].item = 0x26; s.progress.pocket[0].count = 1;
    s.progress.pocket[1].item = 0x27; s.progress.pocket[1].count = 1;
    s.progress.held = 2;
    for (int i = 0; i < 63; i++) {
        s.progress.box[i].item = 0x1E;
        s.progress.box[i].count = (uint16_t)(i + 1);
    }
    s.progress.box[63].item = 0x59; /* Spade Key at the very end (64th item) */
    s.progress.box[63].count = 1;
    s.progress.boxed = 64;

    pe_re_menu_open_item_box(&m);
    PeReUiFrame f;
    pe_re_menu_build_frame(&m, &inv, &s, rules, NULL, &f);
    CHECK(f.screen == PE_RE_SCREEN_ITEM_BOX, "ITEM_BOX screen");
    CHECK(f.box_used == 64 && f.box_max == 64, "box reports 64/64");
    CHECK(f.row_count == 66, "2 pocket + 64 box = 66 rows");

    /* Test full box deposit rejection first. */
    PeReMenuEvent ev;
    int put_idx = find_row_by_item(&f, 0x26, PE_RE_MENU_ACT_BOX_PUT);
    CHECK(put_idx >= 0, "Green Herb put row exists");
    pe_re_menu_select(&m, &inv, &s, rules, NULL, put_idx, &ev);
    CHECK(ev.kind == PE_RE_MENU_EV_SAY, "putting into 64/64 box emits SAY error");
    CHECK(s.progress.boxed == 64 && s.progress.held == 2, "counts unchanged when box full");

    /* Reopen Item Box and step forward through pages with max_choices = 8 until Spade Key (0x59). */
    pe_re_menu_open_item_box(&m);
    int found_choice = -1;
    int pages_visited = 0;
    PeReMenuPage page;
    for (int guard = 0; guard < 30; guard++) {
        pe_re_menu_build_frame(&m, &inv, &s, rules, NULL, &f);
        int n = pe_re_menu_page_build(&m, &f, 8, &page);
        CHECK(n > 0 && n <= 8, "page fits within 8 choices");
        pages_visited++;

        if (page.page > 0) {
            CHECK(page.row_map[0] == -1, "Prev page slot present on page > 0");
        }

        int next_choice = -1;
        for (int i = 0; i < page.count; i++) {
            int r = page.row_map[i];
            if (r >= 0 && f.rows[r].item == 0x59 && f.rows[r].action == PE_RE_MENU_ACT_BOX_TAKE) {
                found_choice = i;
                break;
            }
            if (r == -2) next_choice = i;
        }
        if (found_choice >= 0) break;
        CHECK(next_choice >= 0, "Next page slot present before reaching 64th item");
        int cont = pe_re_menu_page_pick(&m, &page, next_choice, &inv, &s, rules, NULL, &ev);
        CHECK(cont == 1, "picking Next page returns 1 (reopen)");
    }
    CHECK(found_choice >= 0, "reached 64th Item Box entry via 8-choice pagination");
    CHECK(pages_visited >= 9, "traversed multiple pages to reach item 64");

    /* Test Prev page -> Next page round-trip before withdrawing. */
    int prev_choice = (page.row_map[0] == -1) ? 0 : -1;
    CHECK(prev_choice == 0, "Prev page available on last page");
    int cont = pe_re_menu_page_pick(&m, &page, prev_choice, &inv, &s, rules, NULL, &ev);
    CHECK(cont == 1, "Prev page returns 1");
    pe_re_menu_build_frame(&m, &inv, &s, rules, NULL, &f);
    pe_re_menu_page_build(&m, &f, 8, &page);
    int next_choice = -1;
    for (int i = 0; i < page.count; i++) if (page.row_map[i] == -2) next_choice = i;
    CHECK(next_choice >= 0, "Next page returns us to last page");
    cont = pe_re_menu_page_pick(&m, &page, next_choice, &inv, &s, rules, NULL, &ev);
    CHECK(cont == 1, "Next page returns 1");

    /* Withdraw the 64th item (Spade Key 0x59) via pe_re_menu_page_pick. */
    pe_re_menu_build_frame(&m, &inv, &s, rules, NULL, &f);
    pe_re_menu_page_build(&m, &f, 8, &page);
    found_choice = -1;
    for (int i = 0; i < page.count; i++) {
        int r = page.row_map[i];
        if (r >= 0 && f.rows[r].item == 0x59 && f.rows[r].action == PE_RE_MENU_ACT_BOX_TAKE)
            found_choice = i;
    }
    CHECK(found_choice >= 0, "Spade Key still on final page");
    cont = pe_re_menu_page_pick(&m, &page, found_choice, &inv, &s, rules, NULL, &ev);
    CHECK(cont == 1, "successful Take stays in Item Box (returns 1)");
    CHECK(s.progress.boxed == 63, "boxed count decremented to 63");
    CHECK(s.progress.held == 3 && s.progress.pocket[2].item == 0x59, "64th item withdrawn into pocket");
}

/* 3. Contextual Key Picker: keys/upgrades sorted first, all items still present */
static void test_key_picker_ordering(void) {
    PeReSession s;
    PeReInvState inv;
    PeReMenu m;
    init_env(&s, &inv, &m);
    const PeReItemRules *rules = pe_re_item_rules("re2");

    s.progress.pocket[0].item = 0x26; s.progress.pocket[0].count = 1; /* Green Herb (recovery) */
    s.progress.pocket[1].item = 0x1E; s.progress.pocket[1].count = 3; /* Ink Ribbon (save token) */
    s.progress.pocket[2].item = 0x59; s.progress.pocket[2].count = 1; /* Spade Key (key) */
    s.progress.held = 3;

    pe_re_menu_open_key_picker(&m);
    PeReUiFrame f;
    pe_re_menu_build_frame(&m, &inv, &s, rules, NULL, &f);
    CHECK(f.screen == PE_RE_SCREEN_KEY_PICKER, "KEY_PICKER screen");
    CHECK(f.row_count == 3, "all 3 pocket items present in KEY_PICKER");
    CHECK(f.rows[0].item == 0x59, "Key item sorted first in KEY_PICKER");
    CHECK(find_row_by_item(&f, 0x26, PE_RE_MENU_ACT_USE_ITEM) > 0, "Green Herb still present after key");
    CHECK(find_row_by_item(&f, 0x1E, PE_RE_MENU_ACT_USE_ITEM) > 0, "Ink Ribbon still present after key");
}

/* 4. Pause screen & close_all lifecycle */
static void test_pause_and_lifecycle(void) {
    PeReSession s;
    PeReInvState inv;
    PeReMenu m;
    init_env(&s, &inv, &m);
    const PeReItemRules *rules = pe_re_item_rules("re2");

    pe_re_menu_open_pause(&m);
    PeReUiFrame f;
    pe_re_menu_build_frame(&m, &inv, &s, rules, NULL, &f);
    CHECK(f.screen == PE_RE_SCREEN_PAUSE, "PAUSE screen");
    int unstick = find_row_by_action(&f, PE_RE_MENU_ACT_PAUSE_UNSTICK);
    CHECK(unstick >= 0, "Unstick row present in PAUSE");

    PeReMenuEvent ev;
    pe_re_menu_select(&m, &inv, &s, rules, NULL, unstick, &ev);
    CHECK(ev.kind == PE_RE_MENU_EV_PAUSE_UNSTICK, "PAUSE_UNSTICK event emitted");
    CHECK(!pe_re_menu_active(&m), "PAUSE closes on action");

    pe_re_menu_open_status(&m, 0);
    pe_re_menu_close_all(&m);
    CHECK(!pe_re_menu_active(&m) && pe_re_menu_screen(&m) == PE_RE_SCREEN_NONE, "close_all clears stack");
}

/* 5. Stale PeReInvRef safety + synthetic second provider ("testgame") */
static int tg_pocket_slots(const PeReProgress *p, unsigned player) { (void)p; (void)player; return 6; }
static PeReItemCategory tg_item_cat(uint16_t item) { return item == 7 ? PE_RE_CAT_KEY : PE_RE_CAT_MISC; }

static void test_stale_ref_and_synthetic_provider(void) {
    PeReSession s;
    PeReInvState inv;
    PeReMenu m;
    init_env(&s, &inv, &m);
    const PeReItemRules *rules = pe_re_item_rules("re2");

    s.progress.pocket[0].item = 0x26; s.progress.pocket[0].count = 1;
    s.progress.held = 1;

    pe_re_menu_open_status(&m, 0);
    PeReUiFrame f;
    pe_re_menu_build_frame(&m, &inv, &s, rules, NULL, &f);
    int idx = find_row_by_item(&f, 0x26, PE_RE_MENU_ACT_OPEN_ITEM_ACTIONS);
    PeReMenuEvent ev;
    pe_re_menu_select(&m, &inv, &s, rules, NULL, idx, &ev);
    CHECK(pe_re_menu_screen(&m) == PE_RE_SCREEN_ITEM_ACTIONS, "entered ITEM_ACTIONS");

    /* External mutation while ITEM_ACTIONS is open! */
    s.progress.pocket[0].item = 0x59;
    pe_re_inv_touch(&inv);

    pe_re_menu_build_frame(&m, &inv, &s, rules, NULL, &f);
    int use_idx = find_row_by_action(&f, PE_RE_MENU_ACT_USE_ITEM);
    if (use_idx >= 0) {
        pe_re_menu_select(&m, &inv, &s, rules, NULL, use_idx, &ev);
        CHECK(ev.kind == PE_RE_MENU_EV_SAY, "stale ref refused with SAY");
    }
    CHECK(s.progress.held == 1 && s.progress.pocket[0].item == 0x59, "mutated slot untouched");

    /* Synthetic second game provider */
    static const PeReItemRules tg_rules = {
        .game = "testgame",
        .box_slots = 32,
        .save_token_item = 0,
        .pocket_slots = tg_pocket_slots,
        .category = tg_item_cat
    };
    CHECK(pe_re_item_rules_register(&tg_rules) == 0, "synthetic testgame provider registered");
    const PeReItemRules *found = pe_re_item_rules("testgame");
    CHECK(found == &tg_rules, "synthetic testgame provider found");

    s.progress.pocket[0].item = 7; s.progress.pocket[0].count = 1;
    s.progress.held = 1;
    pe_re_inv_touch(&inv);
    pe_re_menu_open_status(&m, 0);
    pe_re_menu_build_frame(&m, &inv, &s, found, NULL, &f);
    CHECK(f.slots_max == 6 && f.box_max == 32, "synthetic provider slot/box limits respected");
    CHECK(find_row_by_item(&f, 7, PE_RE_MENU_ACT_OPEN_ITEM_ACTIONS) >= 0, "synthetic item rendered");
    pe_re_item_rules_unregister("testgame");
}

/* 6. Phase C: Two-column Item Box pane navigation & side-effect-free field prompt query */
static void test_two_column_nav_and_prompt(void) {
    PeReSession s;
    PeReInvState inv;
    PeReMenu m;
    init_env(&s, &inv, &m);
    const PeReItemRules *rules = pe_re_item_rules("re2");

    /* 2 pocket items (pane 0) + 3 box items (pane 1). */
    s.progress.pocket[0].item = 0x26; s.progress.pocket[0].count = 1;
    s.progress.pocket[1].item = 0x27; s.progress.pocket[1].count = 1;
    s.progress.held = 2;
    s.progress.box[0].item = 0x1E; s.progress.box[0].count = 3;
    s.progress.box[1].item = 0x59; s.progress.box[1].count = 1;
    s.progress.box[2].item = 0x28; s.progress.box[2].count = 1;
    s.progress.boxed = 3;

    pe_re_menu_open_item_box(&m);
    PeReUiFrame f;
    pe_re_menu_build_frame(&m, &inv, &s, rules, NULL, &f);
    CHECK(f.active_pane == 0 && f.cursor == 0, "Item Box starts on Carried pane row 0");

    /* Moving down wraps within Carried pane (rows 0, 1) without jumping to Box pane. */
    pe_re_menu_move_in_frame(&m, &f, 1);
    pe_re_menu_build_frame(&m, &inv, &s, rules, NULL, &f);
    CHECK(f.cursor == 1 && f.rows[f.cursor].pane == 0, "Moved to row 1 in Carried pane");
    pe_re_menu_move_in_frame(&m, &f, 1);
    pe_re_menu_build_frame(&m, &inv, &s, rules, NULL, &f);
    CHECK(f.cursor == 0 && f.rows[f.cursor].pane == 0, "Wrapped back to row 0 in Carried pane");

    /* Switch to Item Box pane (pane 1): cursor snaps to first box row (row 2). */
    pe_re_menu_pane_in_frame(&m, &f, 1);
    pe_re_menu_build_frame(&m, &inv, &s, rules, NULL, &f);
    CHECK(f.active_pane == 1 && f.cursor == 2 && f.rows[f.cursor].pane == 1, "Switched to Item Box pane");
    pe_re_menu_move_in_frame(&m, &f, -1);
    pe_re_menu_build_frame(&m, &inv, &s, rules, NULL, &f);
    CHECK(f.cursor == 4 && f.rows[f.cursor].pane == 1, "Wrapped up to last row of Item Box pane");

    /* Side-effect-free field prompt on empty session returns 0 without crashing or mutating. */
    PeReFieldPrompt prompt;
    CHECK(pe_re_session_peek_prompt(&s, 0.0, 0.0, &prompt) == 0 && prompt.active == 0,
          "peek_prompt safely returns 0 when no room is loaded");
}

static int menu_mock_recover(int heal_pct, int cure_poison, int in_battle, char *say, size_t n) {
    (void)heal_pct; (void)cure_poison; (void)in_battle;
    if (say && n) snprintf(say, n, "Recovered +30 HP.");
    return 1;
}

/* 7. Phase E: Battle Recovery screen & Native Host Menu handoff */
static void test_battle_recovery_and_native_handoff(void) {
    PeReSession s;
    PeReInvState inv;
    PeReMenu m;
    init_env(&s, &inv, &m);
    s.recover = menu_mock_recover;
    const PeReItemRules *rules = pe_re_item_rules("re2");

    s.progress.pocket[0].item = 0x26; s.progress.pocket[0].count = 1; /* Green Herb */
    s.progress.pocket[1].item = 0x59; s.progress.pocket[1].count = 1; /* Spade Key */
    s.progress.held = 2;

    /* Status with has_native_menu = 1 exposes native gear handoff */
    PeReMenuHostInfo hinfo = {NULL, 0, "test host", 1};
    pe_re_menu_open_status(&m, 0);
    PeReUiFrame f;
    pe_re_menu_build_frame(&m, &inv, &s, rules, &hinfo, &f);
    int gear_idx = find_row_by_action(&f, PE_RE_MENU_ACT_OPEN_NATIVE_MENU);
    CHECK(gear_idx >= 0, "Host Gear / Weapons handoff row present in Status");
    PeReMenuEvent ev;
    pe_re_menu_select(&m, &inv, &s, rules, &hinfo, gear_idx, &ev);
    CHECK(ev.kind == PE_RE_MENU_EV_OPEN_NATIVE_MENU && ev.param == 0, "OPEN_NATIVE_MENU event emitted");
    CHECK(!pe_re_menu_active(&m), "Status closes on native menu handoff");

    /* Battle Recovery screen lists only Green Herb and consumes it on confirm */
    pe_re_menu_open_battle_recovery(&m);
    pe_re_menu_build_frame(&m, &inv, &s, rules, &hinfo, &f);
    CHECK(f.screen == PE_RE_SCREEN_BATTLE_RECOVERY && f.row_count == 1, "Battle Recovery shows only recovery items");
    CHECK(f.rows[0].item == 0x26, "Green Herb listed in Battle Recovery");
    pe_re_menu_select(&m, &inv, &s, rules, &hinfo, 0, &ev);
    CHECK(ev.kind == PE_RE_MENU_EV_STATUS, "Battle Recovery emits STATUS message on commit");
    CHECK(s.progress.held == 1 && s.progress.pocket[0].item == 0x59, "Green Herb consumed once, Spade Key intact");
}

/* 8. Phase F: Tabbed Status (Inventory | Map | Files | System), room names, contextual descriptions */
static void test_status_tabs_files_and_descriptions(void) {
    PeReSession s;
    PeReInvState inv;
    PeReMenu m;
    init_env(&s, &inv, &m);
    s.stage = 1; s.room = 0; /* 2-00: RPD Main Hall */
    const PeReItemRules *rules = pe_re_item_rules("re2");

    s.progress.pocket[0].item = 0x26; s.progress.pocket[0].count = 1; /* Green Herb */
    s.progress.pocket[1].item = 0x68; s.progress.pocket[1].count = 1; /* Chris's Diary (file) */
    s.progress.held = 2;

    PeReMenuHostInfo hinfo = {NULL, 0, "test host", 1};
    pe_re_menu_open_status(&m, 0);
    PeReUiFrame f;
    pe_re_menu_build_frame(&m, &inv, &s, rules, &hinfo, &f);
    CHECK(strstr(f.title, "RPD Main Hall") != NULL, "Status title shows verified room name");
    CHECK(f.slots_used == 1, "a file takes no slot");
    for (int i = 0; i < f.row_count; i++) CHECK(f.rows[i].item != 0x68, "a file isn't among the items");
    CHECK(strstr(f.description, "25%") != NULL, "Focused Green Herb shows 25% HP description (RE2: a quarter)");

    /* Tab 1: Map */
    pe_re_menu_pane_in_frame(&m, &f, 1);
    pe_re_menu_build_frame(&m, &inv, &s, rules, &hinfo, &f);
    CHECK(f.active_tab == 1, "Switched to Map tab");
    CHECK(find_row_by_action(&f, PE_RE_MENU_ACT_MAP_SUMMARY) >= 0, "Map tab renders stage summary");

    /* Tab 2: Files */
    pe_re_menu_pane_in_frame(&m, &f, 1);
    pe_re_menu_build_frame(&m, &inv, &s, rules, &hinfo, &f);
    CHECK(f.active_tab == 2, "Switched to Files tab");
    CHECK(f.row_count == 1 && f.rows[0].item == 0x68 && f.rows[0].category == PE_RE_CAT_FILE,
          "Files tab lists acquired RE2 document 0x68");

    /* Tab 3: System */
    pe_re_menu_pane_in_frame(&m, &f, 1);
    pe_re_menu_build_frame(&m, &inv, &s, rules, &hinfo, &f);
    CHECK(f.active_tab == 3, "Switched to System tab");
    CHECK(find_row_by_action(&f, PE_RE_MENU_ACT_OPEN_NATIVE_MENU) >= 0, "System tab exposes native handoff");
    CHECK(find_row_by_action(&f, PE_RE_MENU_ACT_PAUSE_UNSTICK) >= 0, "System tab exposes Unstick");

    /* Wrap back to Tab 0: Inventory */
    pe_re_menu_pane_in_frame(&m, &f, 1);
    pe_re_menu_build_frame(&m, &inv, &s, rules, &hinfo, &f);
    CHECK(f.active_tab == 0, "Wrapped back to Inventory tab");
}

static const char *two_pages(const PeReSession *s, uint16_t item, int page, int *pages) {
    (void)s;
    if (item != 0x68 || page < 0 || page > 1) return NULL;
    *pages = 2;
    return page ? "two" : "one";
}

/* 9. Reading a file (T2-3): opened from the Files tab, turned page by page, only what the player has and the
 * story has reached; a full pocket has room for it. */
static void test_read_files(void) {
    PeReSession s;
    PeReInvState inv;
    PeReMenu m;
    PeReUiFrame f;
    PeReMenuEvent ev;
    init_env(&s, &inv, &m);
    const PeReItemRules *rules = pe_re_item_rules("re2");
    PeReDocs docs = {.asset = "re2:files/all", .count = 2, .doc = {{0x68, 0, 2, 3}, {PE_RE2_HINTS_LEON, 5, 7, 16}}};
    PeReMenuHostInfo host = {.docs = &docs};
    s.progress.held = 0;
    for (int i = 0; i < 8; i++) CHECK(!pe_re_give(&s.progress, (uint16_t)(0x59 + i), 1), "eight slots");
    CHECK(pe_re_give(&s.progress, 0x2F, 1) < 0, "the pocket is full");
    CHECK(!pe_re_give(&s.progress, 0x68, 1) && pe_re_slots_used(&s.progress) == 8, "a file still fits");
    CHECK(pe_re_inv_slots_used(&s.progress, rules) == 8, "the menu counts the same");

    pe_re_menu_open_key_picker(&m);
    pe_re_menu_build_frame(&m, &inv, &s, rules, &host, &f);
    CHECK(f.row_count == 8, "a file isn't offered for use");
    pe_re_menu_open_item_box(&m);
    pe_re_menu_build_frame(&m, &inv, &s, rules, &host, &f);
    CHECK(f.row_count == 8, "nor for the box");

    pe_re_menu_open_status(&m, 2);
    pe_re_menu_build_frame(&m, &inv, &s, rules, &host, &f);
    CHECK(f.row_count == 1 && f.rows[0].action == PE_RE_MENU_ACT_READ_FILE, "only the file the player has, to read");
    pe_re_menu_select(&m, &inv, &s, rules, &host, 0, &ev);
    pe_re_menu_build_frame(&m, &inv, &s, rules, &host, &f);
    CHECK(f.screen == PE_RE_SCREEN_DOCUMENT && f.doc.on && f.doc.cover == 0 && f.doc.text == 2 && f.doc.pages == 3, "page 1");
    CHECK(f.row_count == 1 && !strcmp(f.description, "Page 1 of 3") && !strcmp(f.doc.asset, "re2:files/all"), "says which page");
    pe_re_menu_pane_in_frame(&m, &f, 0);
    pe_re_menu_build_frame(&m, &inv, &s, rules, &host, &f);
    CHECK(f.doc.page == 0, "nothing before the first");
    pe_re_menu_pane_in_frame(&m, &f, 1);
    pe_re_menu_build_frame(&m, &inv, &s, rules, &host, &f);
    CHECK(f.doc.page == 1 && f.doc.text == 3, "right turns the page");
    for (int i = 0; i < 3; i++) {
        CHECK(pe_re_menu_confirm_in_frame(&m, &f), "so does confirm");
        pe_re_menu_build_frame(&m, &inv, &s, rules, &host, &f);
    }
    CHECK(f.doc.page == 2 && f.doc.text == 4, "and stops at the last");
    pe_re_menu_move_in_frame(&m, &f, 1);
    pe_re_menu_cancel(&m, &ev);
    pe_re_menu_build_frame(&m, &inv, &s, rules, &host, &f);
    CHECK(f.screen == PE_RE_SCREEN_STATUS && f.active_tab == 2 && !f.doc.on, "back to the list");

    /* a story pack's pages: its own count, no picture of the page, and none of a file it leaves alone */
    host.note = two_pages;
    pe_re_menu_select(&m, &inv, &s, rules, &host, 0, &ev);
    pe_re_menu_build_frame(&m, &inv, &s, rules, &host, &f);
    CHECK(f.doc.on && f.doc.written && f.doc.pages == 2 && !strcmp(f.doc.words, "one") && f.doc.cover == 0, "a written page");
    for (int i = 0; i < 3; i++) pe_re_menu_pane_in_frame(&m, &f, 1), pe_re_menu_build_frame(&m, &inv, &s, rules, &host, &f);
    CHECK(f.doc.page == 1 && !strcmp(f.doc.words, "two") && !strcmp(f.description, "Page 2 of 2"), "and its last");
    pe_re_menu_cancel(&m, &ev);

    /* asked for one the player hasn't got: nothing of it */
    m.stack[m.depth++] = (PeReMenuLayer){.screen = PE_RE_SCREEN_DOCUMENT, .param = PE_RE2_HINTS_LEON};
    pe_re_menu_build_frame(&m, &inv, &s, rules, &host, &f);
    CHECK(!f.doc.on && !strcmp(f.title, "Files"), "a file the player hasn't got stays shut");
    /* the hint file, which grows */
    pe_re_give(&s.progress, PE_RE2_HINTS_LEON, 1);
    pe_re_menu_build_frame(&m, &inv, &s, rules, &host, &f);
    CHECK(f.doc.on && !f.doc.written && f.doc.pages == 3, "three pages at the start");
    pe_re_flag_set(&s.progress.flags, PE_RE_FG_MAP, 0x40, 1);
    CHECK(rules->doc_pages(PE_RE2_HINTS_LEON, 16, &s.progress.flags) == 6, "more once a room is reached");
    CHECK(rules->doc_pages(PE_RE2_HINTS_CLAIRE, 16, &s.progress.flags) == 7, "the other player's by its own steps");
    pe_re_flag_set(&s.progress.flags, 3, 0x24, 1);
    CHECK(rules->doc_pages(PE_RE2_HINTS_LEON, 16, &s.progress.flags) == 15, "all at the end");
    CHECK(rules->doc_pages(PE_RE2_HINTS_LEON, 4, &s.progress.flags) == 4 && rules->doc_pages(0x68, 6, &s.progress.flags) == 6,
          "never past what there is");

    /* a host that can't draw them, or a game not imported again: as before */
    pe_re_menu_open_status(&m, 2);
    pe_re_menu_build_frame(&m, &inv, &s, rules, NULL, &f);
    CHECK(f.row_count == 2 && f.rows[0].action == PE_RE_MENU_ACT_CHECK_ITEM, "without pictures: its name");
}

/* RE2's recovery items, mixes and case size against RE2's own tables: St_com_use_equip (ST_SUB00.C) for what
 * each heals, ST_SUB04.C's mix tables (generated into pe_re2_decomp.h) for herbs and keys, STATUS.C for the
 * Side Pack. A wrong id here once had Handgun Parts healing like a First Aid Spray. */
static void test_re2_items_match_re2(void) {
    const PeReItemRules *r = &pe_re_item_rules_re2;
    static const struct { uint16_t id; int pct, cure; } k_want[] = {
        {0x23, 100, 0}, {0x26, 25, 0}, {0x28, 0, 1}, {0x29, 50, 0}, {0x2A, 100, 0},
        {0x2B, 25, 1}, {0x2C, 100, 0}, {0x2D, 50, 1}, {0x2E, 100, 1},
    };
    for (size_t i = 0; i < sizeof k_want / sizeof *k_want; i++) {
        PeReHealSpec h;
        CHECK(r->heal_spec(k_want[i].id, &h) && h.heal_pct == k_want[i].pct && h.cure_poison == k_want[i].cure,
              "heal amount as RE2's St_com_use_equip");
        CHECK(r->category(k_want[i].id) == PE_RE_CAT_RECOVERY, "recovery item");
    }
    CHECK(!r->heal_spec(0x27, NULL), "a Red Herb alone can't be used");
    for (uint16_t part = PE_RE2_HANDGUN_PARTS; part <= PE_RE2_SHOTGUN_PARTS; part++)
        CHECK(!r->heal_spec(part, NULL) && r->category(part) == PE_RE_CAT_UPGRADE, "gun parts aren't used");
    static const struct { uint8_t item, with, kind, result; } k_mixes[PE_RE2_ITEM_MIX_COUNT] = PE_RE2_ITEM_MIXES;
    int herbs = 0, keys = 0;
    for (size_t i = 0; i < PE_RE2_ITEM_MIX_COUNT; i++) {
        const int gun = r->category(k_mixes[i].item) == PE_RE_CAT_WEAPON || r->category(k_mixes[i].with) == PE_RE_CAT_WEAPON;
        const PeReCombineRecipe *c = r->combine_recipe(k_mixes[i].item, k_mixes[i].with);
        if (k_mixes[i].kind == PE_RE2_MIX_HERB) {
            herbs++;
            CHECK(c && c->result == k_mixes[i].result, "every RE2 herb mix");
        } else if (k_mixes[i].kind == PE_RE2_MIX_COMBINE && !gun) {
            keys++;
            CHECK(c && c->result == k_mixes[i].result, "every RE2 two-item combine");
        } else {
            CHECK(!c, "ammo and gun mixes aren't case combines");
        }
    }
    printf("RE2 mixes checked: %d herb, %d combine\n", herbs, keys);
    CHECK(herbs == 15 && keys == 4, "RE2's mix table read: 8 herb mixes both ways (G+G once), 2 key combines both ways");
    CHECK(r->stack_max && r->stack_max(0x14) == 250 && r->stack_max(0x200) == 0, "Item_max from RE2's table");

    PeReSession s;
    PeReInvState inv;
    PeReMenu m;
    init_env(&s, &inv, &m);
    s.progress.pocket_slots = r->pocket_slots;
    PeReUiFrame f;
    pe_re_menu_open_status(&m, 0);
    pe_re_menu_build_frame(&m, &inv, &s, r, NULL, &f);
    CHECK(f.slots_max == 8, "case shows 8 before the Side Pack");
    pe_re_flag_set(&s.progress.flags, PE_RE_FG_ITEM, PE_RE2_SIDE_PACK_FLAG, 1);
    pe_re_inv_touch(&inv);
    pe_re_menu_build_frame(&m, &inv, &s, r, NULL, &f);
    CHECK(f.slots_max == 10, "case shows 10 with the Side Pack");
    PeReMenuEvent ev;
    pe_re_menu_cancel(&m, &ev);
}

/* RE2's gun parts on the combine screen: a part lists Aya's carried guns as partners, the one it fits
 * marked; combining with it makes the custom gun through the host and uses the part up. */
static PeReSession *s_part_sess;
static int part_upgrade(const char *game, uint16_t from, uint16_t to, char *say, size_t n) {
    (void)game, (void)say, (void)n;
    for (unsigned i = 0; i < PE_RE_OWNED_WEAPONS; i++)
        if (s_part_sess->progress.weapons[i].item == from) s_part_sess->progress.weapons[i].item = to;
    return 1;
}

static void test_gun_parts_combine(void) {
    static PeReSession s;
    PeReInvState inv;
    PeReMenu m;
    init_env(&s, &inv, &m);
    s.game = pe_re_game_named("re2");
    s.weapon_upgrade = part_upgrade;
    s_part_sess = &s;
    const PeReItemRules *rules = pe_re_item_rules("re2");
    pe_re_give(&s.progress, PE_RE2_HANDGUN_PARTS, 1);
    s.progress.weapons[0] = (PeReOwnedWeapon){0x05, 6, 0x16, 0};   /* Magnum: no fit */
    s.progress.weapons[1] = (PeReOwnedWeapon){0x02, 18, 0x14, 0};  /* Leon's handgun */
    PeReMenuHostInfo hinfo = {NULL, 0, "test host"};
    PeReUiFrame f;
    PeReMenuEvent ev;
    pe_re_menu_open_status(&m, 0);
    pe_re_menu_build_frame(&m, &inv, &s, rules, &hinfo, &f);
    int part = find_row_by_item(&f, PE_RE2_HANDGUN_PARTS, PE_RE_MENU_ACT_OPEN_ITEM_ACTIONS);
    CHECK(part >= 0, "Handgun Parts in Status");
    pe_re_menu_select(&m, &inv, &s, rules, &hinfo, part, &ev);
    pe_re_menu_build_frame(&m, &inv, &s, rules, &hinfo, &f);
    int comb = find_row_by_action(&f, PE_RE_MENU_ACT_OPEN_COMBINE);
    CHECK(comb >= 0, "Combine offered for Handgun Parts with Leon's handgun carried");
    pe_re_menu_select(&m, &inv, &s, rules, &hinfo, comb, &ev);
    pe_re_menu_build_frame(&m, &inv, &s, rules, &hinfo, &f);
    const int gun = find_row_by_item(&f, 0x02, PE_RE_MENU_ACT_COMBINE_WITH);
    const int magnum = find_row_by_item(&f, 0x05, PE_RE_MENU_ACT_COMBINE_WITH);
    CHECK(gun >= 0 && magnum >= 0, "both carried guns listed as partners");
    CHECK(gun >= 0 && f.rows[gun].badge == 2 && magnum >= 0 && f.rows[magnum].badge != 2,
          "the handgun marked as the one it fits");
    pe_re_menu_select(&m, &inv, &s, rules, &hinfo, gun, &ev);
    CHECK(ev.kind == PE_RE_MENU_EV_SAY, "the combine says what it made");
    CHECK(s.progress.weapons[1].item == 0x04 && !pe_re_has(&s.progress, PE_RE2_HANDGUN_PARTS),
          "Leon's handgun is the Custom Handgun, the part used up");

    s.weapon_upgrade = NULL;                               /* a host that can't change guns offers no combine */
    pe_re_give(&s.progress, PE_RE2_MAGNUM_PARTS, 1);
    pe_re_menu_open_status(&m, 0);
    pe_re_menu_build_frame(&m, &inv, &s, rules, &hinfo, &f);
    part = find_row_by_item(&f, PE_RE2_MAGNUM_PARTS, PE_RE_MENU_ACT_OPEN_ITEM_ACTIONS);
    pe_re_menu_select(&m, &inv, &s, rules, &hinfo, part, &ev);
    pe_re_menu_build_frame(&m, &inv, &s, rules, &hinfo, &f);
    comb = find_row_by_action(&f, PE_RE_MENU_ACT_OPEN_COMBINE);
    CHECK(comb >= 0 && !f.rows[comb].badge, "Combine shows, not marked");
    pe_re_menu_select(&m, &inv, &s, rules, &hinfo, comb, &ev);
    CHECK(ev.kind == PE_RE_MENU_EV_SAY && !pe_re_menu_active(&m), "nothing to combine with when the host can't change guns");
}

int main(void) {
    test_status_flow();
    test_item_box_64_pagination();
    test_key_picker_ordering();
    test_pause_and_lifecycle();
    test_stale_ref_and_synthetic_provider();
    test_two_column_nav_and_prompt();
    test_battle_recovery_and_native_handoff();
    test_status_tabs_files_and_descriptions();
    test_read_files();
    test_re2_items_match_re2();
    test_gun_parts_combine();
    if (s_fail) {
        fprintf(stderr, "pe_mod_re_menu_test: %d failure(s)\n", s_fail);
        return 1;
    }
    printf("pe_mod_re_menu_test: all checks passed\n");
    return 0;
}
