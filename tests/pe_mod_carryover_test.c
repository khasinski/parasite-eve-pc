/* Standalone unit tests for Wayne Equipment Naming (#240) and EX Carryover + Archive (#242). */
#include <assert.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "pe_ex_carryover.h"
#include "pe_extension_store.h"
#include "pe_mod_host.h"
#include "pe_shops.h"
#include "pe1/aya.h"
#include "pe1/game_state.h"
#include "pe1/game_state_types.h"
#include "pe1/inventory.h"
#include "pe1/item_ids.h"

/* ---- Minimal stubs for standalone linking ---- */
Pe1GameState g_GameState;
SaveRuntimeState g_SaveRuntimeState;
s16 *g_InvItemPtr;

static int s_wallet_on = 1;
static uint32_t s_wallet_junk = 0;

int pe_shopw_enabled(void) { return s_wallet_on; }
uint32_t pe_shopw_junk(void) { return s_wallet_junk; }
int pe_shopw_spend_junk(uint32_t n) {
    if (s_wallet_junk < n) return 0;
    s_wallet_junk -= n;
    return 1;
}
void pe_shopw_give_junk(uint32_t n) { s_wallet_junk += n; }
uint32_t pe_shopw_price(uint32_t base) { return base; }
int pe_shopw_wayne_waiting(void) { return 0; }
int pe_shopw_handin_blocked(void) { return 0; }

int pe_extension_register(const PeExtensionSection *s) {
    assert(s && s->size > 0 && s->size <= 2048);
    return 0;
}
PeRegResult pe_extension_enable(const PeExtensionSection *s) { (void)s; return PE_REG_OK; }
const void *pe_service_get(const char *name, int version) { (void)name; (void)version; return NULL; }
int pe_hook_add(int id, PeHookFn fn, void *user, int priority, const char *mod_id) {
    (void)id; (void)fn; (void)user; (void)priority; (void)mod_id;
    return 0;
}
void pe_toast(const char *text) { (void)text; }
void pe_log(const char *tag, const char *fmt, ...) { (void)tag; (void)fmt; }

/* ---- Test helpers ---- */
static void reset_world(void) {
    memset(&g_GameState, 0, sizeof g_GameState);
    memset(&g_AyaSaveState, 0, sizeof g_AyaSaveState);
    memset(&g_InventoryRuntime, 0, sizeof g_InventoryRuntime);
    g_AyaSaveState.inventory_slot_count = 16;
    g_GameState.current_story_day = 2;
    g_InvItemPtr = g_AyaSaveState.inventory_items;
    s_wallet_on = 1;
    s_wallet_junk = 500;
    pe_carry_set_storage_open_override(-1);
    pe_carry_reset_state();
}

static void put_equip_bag(int bag_slot, int eq_slot, uint8_t item_id, uint8_t kind, uint8_t flags) {
    ItemDataRecord *r = &g_InventoryRuntime.equipment[eq_slot];
    memset(r, 0, sizeof *r);
    r->iconId = (kind == 9) ? 2 : 1;
    r->itemId = item_id;
    r->kind = kind;
    r->flags = flags;
    r->baseStats[0] = 42;
    r->bonusStats[0] = 7;
    g_AyaSaveState.inventory_items[bag_slot] = (s16)(256 + eq_slot);
}

static void put_equip_storage(int st_slot, int eq_slot, uint8_t item_id, uint8_t kind, uint8_t flags) {
    ItemDataRecord *r = &g_InventoryRuntime.equipment[eq_slot];
    memset(r, 0, sizeof *r);
    r->iconId = (kind == 9) ? 2 : 1;
    r->itemId = item_id;
    r->kind = kind;
    r->flags = flags;
    g_InventoryRuntime.storage[st_slot] = (s16)(256 + eq_slot);
}

static void test_rename_per_instance_and_free_reset(void) {
    uint8_t name_a[16] = { 0x41, 0x59, 0x41, 0xFF };
    uint8_t name_blank[16] = { 0xFF };
    uint32_t charged = 99;
    char msg[64];

    reset_world();
    put_equip_bag(0, 0, ITEM_M9, 1, 0x00);
    put_equip_bag(1, 1, ITEM_M9, 1, 0x00);

    /* Rename slot 0 for 8 Junk; slot 1 stays default; bit 0x10 untouched */
    assert(pe_carry_rename_slot(0, name_a, 0, &charged, msg, sizeof msg) == 1);
    assert(charged == PE_CARRY_RENAME_COST);
    assert(s_wallet_junk == 500 - PE_CARRY_RENAME_COST);
    assert(pe_carry_get_name(0) != NULL && pe_carry_get_name(0)[0] == 0x41);
    assert(pe_carry_get_name(1) == NULL);
    assert((g_InventoryRuntime.equipment[0].flags & 0x10) == 0);

    /* Identical name is free */
    assert(pe_carry_rename_slot(0, name_a, 0, &charged, msg, sizeof msg) == 1);
    assert(charged == 0);
    assert(s_wallet_junk == 500 - PE_CARRY_RENAME_COST);

    /* Blank submission resets to default for free */
    assert(pe_carry_rename_slot(0, name_blank, 0, &charged, msg, sizeof msg) == 1);
    assert(charged == 0);
    assert(pe_carry_get_name(0) == NULL);
}

static void test_physical_junk_fallback(void) {
    uint8_t name_b[16] = { 0x42, 0x4F, 0x42, 0xFF };
    uint32_t charged = 0;
    int i;

    reset_world();
    s_wallet_on = 0;
    s_wallet_junk = 999; /* must NOT be used when wallet is off */
    put_equip_bag(0, 0, ITEM_M9, 1, 0);

    /* 5 Junk in bag + 4 Junk in Wayne's storage = 9 physical Junk */
    for (i = 1; i <= 5; ++i) g_AyaSaveState.inventory_items[i] = ITEM_JUNK;
    for (i = 0; i < 4; ++i) g_InventoryRuntime.storage[i] = ITEM_JUNK;
    assert(pe_carry_available_junk() == 9);

    assert(pe_carry_rename_slot(0, name_b, 0, &charged, NULL, 0) == 1);
    assert(charged == 8);
    assert(pe_carry_available_junk() == 1);
    assert(s_wallet_junk == 999);
}

static void test_register_and_chrysler_and_ex_loop(void) {
    uint8_t gun_name[16] = { 0x47, 0x55, 0x4E, 0xFF };
    uint8_t free_name[16] = { 0x46, 0x52, 0x45, 0xFF };
    uint32_t charged = 0;
    char msg[64];
    int i;

    reset_world();
    /* Slot 0: Free endgame weapon (bit 0x10) with custom nickname */
    put_equip_bag(0, 0, ITEM_M9, 1, 0x10);
    assert(pe_carry_rename_slot(0, free_name, 0, &charged, msg, sizeof msg) == 1);

    /* Slot 1: Paid EX-registered weapon with custom nickname + dormant mod tailData */
    put_equip_bag(1, 1, ITEM_P226, 1, 0x00);
    g_InventoryRuntime.equipment[1].tailData[0] = 0x5A;
    g_InventoryRuntime.equipment[1].tailData[1] = 0xA5;
    assert(pe_carry_register_slot(1, &charged, msg, sizeof msg) == 1);
    assert(charged == PE_CARRY_REGISTER_COST);
    assert(pe_carry_is_registered(1) == 1);
    /* Duplicate registration is free and idempotent */
    assert(pe_carry_register_slot(1, &charged, msg, sizeof msg) == 1);
    assert(charged == 0);
    /* Optional free rename after registration */
    assert(pe_carry_rename_slot(1, gun_name, 1, &charged, msg, sizeof msg) == 1);
    assert(charged == 0);

    /* Slot 2: Chrysler one-time collectible in Wayne's storage (auto-protected free) */
    put_equip_storage(0, 2, ITEM_M96R, 1, 0x00);
    assert(pe_carry_is_chrysler_collectible(ITEM_M96R) == 1);
    assert(pe_carry_register_slot(2, &charged, msg, sizeof msg) == 1);
    assert(charged == 0);

    /* Slot 3: Unregistered ordinary gun (should NOT carry over) */
    put_equip_bag(2, 3, ITEM_P220, 1, 0x00);

    /* --- EX Transition #1 --- */
    pe_carry_on_pre_ex();
    /* Simulate Inv_InitNewGameInventory: clear bag, keep tagged slot 0 */
    memset(g_AyaSaveState.inventory_items, 0, sizeof g_AyaSaveState.inventory_items);
    memset(g_InventoryRuntime.storage, 0, sizeof g_InventoryRuntime.storage);
    for (i = 1; i < 4; ++i) memset(&g_InventoryRuntime.equipment[i], 0, sizeof(ItemDataRecord));
    g_AyaSaveState.inventory_items[0] = 256 + 0;
    g_GameState.current_story_day = 1;
    pe_carry_on_post_ex();

    /* Free pair kept its nickname in Day 1 bag and was NOT duplicated in archive */
    assert(pe_carry_get_name(0) != NULL && pe_carry_get_name(0)[0] == 0x46);
    /* Archive has exactly 2 items: registered P226 + Chrysler M96R */
    assert(pe_carry_archive_count() == 2);
    assert(pe_carry_archive_entry(0)->record.itemId == ITEM_P226);
    assert(pe_carry_archive_entry(0)->record.tailData[0] == 0x5A);
    assert(pe_carry_archive_entry(0)->record.tailData[1] == 0xA5);
    assert(pe_carry_archive_entry(0)->name[0] == 0x47);
    assert(pe_carry_archive_entry(1)->record.itemId == ITEM_M96R);

    /* Day 1 reclaim must be refused until Wayne opens storage on Day 2 */
    assert(pe_carry_archive_reclaim(0, msg, sizeof msg) == 0);

    /* --- EX Transition #2 (repeated loop without claiming) --- */
    pe_carry_on_pre_ex();
    pe_carry_on_post_ex();
    assert(pe_carry_archive_count() == 2);

    /* --- Day 2 Reclaim --- */
    g_GameState.current_story_day = 2;
    assert(pe_carry_archive_reclaim(0, msg, sizeof msg) == 1);
    assert(pe_carry_archive_count() == 1);
    /* Reclaimed P226 landed in bag slot 1 -> eq slot 1 with verbatim tailData, nickname, and EX flag */
    assert(g_AyaSaveState.inventory_items[1] == 256 + 1);
    assert(g_InventoryRuntime.equipment[1].itemId == ITEM_P226);
    assert(g_InventoryRuntime.equipment[1].tailData[0] == 0x5A);
    assert(g_InventoryRuntime.equipment[1].tailData[1] == 0xA5);
    assert(pe_carry_is_registered(1) == 1);
    assert(pe_carry_get_name(1) != NULL && pe_carry_get_name(1)[0] == 0x47);
}

static void test_destructive_removal_clears_meta(void) {
    uint8_t name_x[16] = { 0x58, 0x59, 0xFF };
    reset_world();
    put_equip_bag(0, 5, ITEM_M9, 1, 0);
    assert(pe_carry_rename_slot(5, name_x, 0, NULL, NULL, 0) == 1);
    assert(pe_carry_register_slot(5, NULL, NULL, 0) == 1);
    assert(pe_carry_get_name(5) != NULL && pe_carry_is_registered(5) == 1);

    pe_carry_on_slot_removed(5);
    assert(pe_carry_get_name(5) == NULL);
    assert(pe_carry_is_registered(5) == 0);
}

static void test_full_archive_refuses_ex_without_losing_gear(void) {
    reset_world();
    for (int i = 0; i < PE_CARRY_ARCHIVE_CAP; ++i) {
        put_equip_storage(0, 0, ITEM_M96R, 1, 0);
        assert(pe_carry_on_pre_ex());
        memset(&g_InventoryRuntime, 0, sizeof g_InventoryRuntime);
        pe_carry_on_post_ex();
    }
    assert(pe_carry_archive_count() == PE_CARRY_ARCHIVE_CAP);
    put_equip_storage(0, 0, ITEM_M96R, 1, 0);
    assert(!pe_carry_on_pre_ex());
    assert(g_InventoryRuntime.storage[0] == 256);
    assert(g_InventoryRuntime.equipment[0].itemId == ITEM_M96R);
    pe_carry_on_post_ex();
    assert(pe_carry_archive_count() == PE_CARRY_ARCHIVE_CAP);
    for (int i = 0; i < PE_CARRY_ARCHIVE_CAP; ++i)
        assert(pe_carry_archive_entry(i)->record.itemId == ITEM_M96R);
}

int main(void) {
    test_rename_per_instance_and_free_reset();
    test_physical_junk_fallback();
    test_register_and_chrysler_and_ex_loop();
    test_destructive_removal_clears_meta();
    test_full_archive_refuses_ex_without_losing_gear();
    printf("pe_mod_carryover_test: all tests passed!\n");
    return 0;
}
