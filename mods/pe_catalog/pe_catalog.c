#include "pe_legacy_guard.h"
/*
 * The Mod Catalog's rules, ported from the psxrecomp build (src/mods/pe_loot_catalog.c; bridge
 * findings pe-loot-overhaul-design-2026-10-11.md decisions 9-12, 25, 26, 36, 37).
 *
 *   Effects     Every gun and armor effect the game has, plus the four economy armor effects
 *               (Bargain, Scavenger, Lucky Find, Salvager in the game's unused numbers 17-20).
 *               An effect is unlocked by dismantling gear that carries it (pe_dismantle.c), by
 *               Requisition, or by a rare drop.
 *   Install     An unlocked effect goes into a slot of the equipped gun or armor for Junk:
 *               common / mid / premium price, premium also a Tool unless a Tool Kit is carried.
 *               The game's rule holds: one mod per group, so a same-group mod elsewhere on the
 *               item is replaced. Bag-capacity armor mods (8-10) can be upgraded, downgraded, or
 *               removed whenever the bag can safely shrink without stranding items.
 *   Remove      Empties a slot; the effect stays unlocked.
 *
 * Saved by the host as the "pe_economy.catalog" record (host/pe_save.h); saves from before, with
 * the recomp's "PECT" v1 block (16-byte header, then the 312-byte state), still load. A new game
 * clears it. Publishes the "catalog" service (armor unlocks, for loot and other mods).
 */
#include <stdio.h>
#include <string.h>

#include "pe_catalog.h"
#include "pe_catalog_mod.h"
#include "pe_item_table.h"
#include "pe_mod_host.h"
#include "pe_translate.h"
#include "pe_mod_menu.h"
#include "pe_pages.h"
#include "pe_save.h"
#include "pe_services.h"
#include "pe1/inventory_state.h"

#define PE_ITEM_TOOL           0x16
#define PE_ITEM_TOOL_KIT       0x35
#define PE_ITEM_SUPER_TOOL_KIT 0x36
#define PE_BAG_SLOTS           50
#define PE_STORAGE_SLOTS       100

#define PE_SAVE_MAGIC   0x54434550u   /* "PECT" */
#define PE_SAVE_VERSION 1u

static PeCatalogState s_cat;
_Static_assert(sizeof s_cat == 312, "the PECT block of older saves holds 312 bytes of this state");

PeCatalogState *pe_catalog_state(void) { return &s_cat; }
int pe_catalog_is_unlocked(int which, int effect) {
    return effect > 0 && effect < 32 && ((s_cat.bits[which] >> effect) & 1u);
}

/* ---- effects ---- */

/* The game's effects are named by the host (pe_mod_effect_name); these are the economy's own, in
 * armor effects 17-20. */
static const char *const s_economy_names[4] = { "Bargain", "Scavenger", "Lucky Find", "Salvager" };
/* Board tiles fit 7 characters. */
static const char *const s_gun_short[21] = {
    "", "ROF 2", "ROF 3", "ROF 5", "ROF 7", "ROF 10", "RND ROF", "BURST", "ATK ALL", "HEAT", "FROST",
    "CYANIDE", "ACID", "TRANQ", "COUNTER", "QUICK", "STEAL", "STL ATK", "CRIT UP", "2 CMDS", "3 CMDS",
};
static const char *const s_armor_short[21] = {
    "", "POISON", "STIFF", "DARK", "STL DN", "CONFUSE", "AUTOMED", "AUTOCUR", "BAG +1", "BAG +2", "BAG +4",
    "MAX HP", "ATK UP", "SLOW AT", "PE BRDN", "ATK DN", "", "BARGAIN", "SCAVENG", "LUCKY", "SALVAGE",
};
/* Price tier per effect (the design's value ranking): 0 common, 1 mid, 2 premium. */
static const uint8_t s_gun_tier[21] = { 0, 0, 1, 1, 1, 2, 1, 1, 2, 1, 1, 2, 1, 1, 1, 1, 0, 1, 1, 2, 2 };
static const uint8_t s_armor_tier[21] = { 0, 0, 0, 0, 0, 0, 1, 1, 0, 1, 1, 1, 1, 0, 1, 0, 0, 1, 1, 1, 1 };
/* Board order. */
static const uint8_t s_board_gun[] = { 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20 };
static const uint8_t s_board_armor[] = { 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15,
                                         PE_FX_SCAVENGER, PE_FX_LUCKY_FIND, PE_FX_SALVAGER, PE_FX_BARGAIN };

static int s_price[3] = { 10, 30, 80 };   /* per tier, tunable (Debug > Mod Catalog) */
static int s_rebuild_markup = 150;

static int pe_valid(int which, int e) { return e >= 0 && e <= (which == PE_GUN ? PE_GUN_EFFECTS : PE_ARMOR_EFFECTS); }

const char *pe_cat_effect_name(int which, int e) {
    const char *name;
    if (!pe_valid(which, e)) return "?";
    if (which == PE_ARMOR && e >= PE_FX_BARGAIN) return pe_l10n_ui(s_economy_names[e - PE_FX_BARGAIN]);
    name = pe_mod_effect_name(which == PE_ARMOR, e);
    return name ? pe_l10n_ui(name) : "";
}
const char *pe_cat_effect_short(int which, int e) {
    if (!pe_valid(which, e)) return "?";
    return pe_l10n_ui(which == PE_GUN ? s_gun_short[e] : s_armor_short[e]);
}
int pe_cat_effect_tier(int which, int e) { return pe_valid(which, e) ? (which == PE_GUN ? s_gun_tier[e] : s_armor_tier[e]) : 0; }

/* Opt-in: the Catalog without the Junk economy. There is no Junk to pay with then, so every install
 * costs a Tool instead. Off, turning the economy off hides the Catalog as before. */
static int s_standalone;
int *pe_cat_standalone_option(void) { return &s_standalone; }
int pe_cat_enabled(void) { return s_standalone || pe_catw_enabled(); }
static int pe_tools_only(void) { return s_standalone && !pe_catw_enabled(); }

int pe_cat_tier_price(int tier) { return pe_tools_only() ? 0 : (int)pe_catw_price((uint32_t)s_price[tier]); }
int pe_cat_rebuild_markup(void) { return s_rebuild_markup; }

static int pe_is_bag_mod(int which, int e) { return which == PE_ARMOR && e >= 8 && e <= 10; }

/* Extra bag slots granted by an armor effect (matches BattleCmd_LoadWeaponModifiers). */
static int pe_bag_bonus_of(int e) { return e >= 8 && e <= 10 ? (1 << (e - 8)) : 0; }

static int pe_bag_clamp_limit(int bonus) {
    int base = g_AyaSaveState.inventory_slot_count;
    int limit;
    if (base < 0) base = 0;
    if (bonus < 0) bonus = 0;
    limit = base + bonus;
    return limit > PE_BAG_SLOTS ? PE_BAG_SLOTS : limit;
}

static int pe_armor_bag_bonus(const ItemDataRecord *rec) {
    int bonus = 0, i, n = pe_cat_mod_count(rec);
    for (i = 0; i < n; ++i) {
        int b = pe_bag_bonus_of(rec->tailData[i] & 0x1F);
        if (b) bonus = b;
    }
    return bonus;
}

static int pe_armor_bag_bonus_after(const ItemDataRecord *rec, int slot, int new_e, int new_group) {
    int bonus = 0, i, n = pe_cat_mod_count(rec);
    for (i = 0; i < n; ++i) {
        int e;
        if (i == slot) {
            e = new_e;
        } else {
            e = rec->tailData[i] & 0x1F;
            if (new_group && e && (rec->tailData[i] >> 5) == new_group) e = 0;
        }
        if (pe_bag_bonus_of(e)) bonus = pe_bag_bonus_of(e);
    }
    return bonus;
}

/* True when resizing the equipped armor's bag bonus from `old_bonus` to `new_bonus` cannot strand
 * any carried item. Growing or staying at the same effective limit is always safe. */
static int pe_bag_can_resize(int old_bonus, int new_bonus) {
    const int effective_old = g_InvBonusSlotCount > old_bonus ? g_InvBonusSlotCount : old_bonus;
    const int old_limit = pe_bag_clamp_limit(effective_old);
    const int new_limit = pe_bag_clamp_limit(new_bonus);
    int tail_used = 0, lower_free = 0, i;
    if (new_limit >= old_limit) return 1;
    for (i = new_limit; i < old_limit; ++i)
        if (g_AyaSaveState.inventory_items[i]) ++tail_used;
    if (!tail_used) return 1;
    for (i = 0; i < new_limit; ++i)
        if (!g_AyaSaveState.inventory_items[i]) ++lower_free;
    return tail_used <= lower_free;
}

/* Compact any items in [new_limit, old_limit) down into free slots in [0, new_limit), keeping
 * equipped-slot indices consistent, then update g_InvBonusSlotCount immediately. */
static void pe_bag_apply_resize(int old_bonus, int new_bonus) {
    s16 *bag = g_AyaSaveState.inventory_items;
    const int effective_old = g_InvBonusSlotCount > old_bonus ? g_InvBonusSlotCount : old_bonus;
    const int old_limit = pe_bag_clamp_limit(effective_old);
    const int new_limit = pe_bag_clamp_limit(new_bonus);
    if (new_limit < old_limit) {
        int from, hole = 0;
        for (from = new_limit; from < old_limit; ++from) {
            if (!bag[from]) continue;
            while (hole < new_limit && bag[hole]) ++hole;
            if (hole >= new_limit) break;
            bag[hole] = bag[from];
            bag[from] = 0;
            if (g_AyaSaveState.equipped_weapon_slot == from) g_AyaSaveState.equipped_weapon_slot = (s8)hole;
            if (g_AyaSaveState.equipped_armor_slot == from) g_AyaSaveState.equipped_armor_slot = (s8)hole;
            if (g_InventoryRuntime.tracked[0] == from) g_InventoryRuntime.tracked[0] = hole;
            if (g_InventoryRuntime.tracked[2] == from) g_InventoryRuntime.tracked[2] = hole;
            ++hole;
        }
    }
    g_InvBonusSlotCount = new_bonus;
}

/* ---- gear ---- */

const char *pe_cat_item_name(int id) {
    unsigned i;
    for (i = 0; i < PE_ITEM_COUNT; i++)
        if (pe_item_ids[i] == id) return pe_l10n_item((unsigned)id,pe_item_names[i]);
    return pe_l10n_ui("UNKNOWN");
}

int pe_cat_bag_limit(void) {
    const int n = g_AyaSaveState.inventory_slot_count + g_InvBonusSlotCount;
    return n > PE_BAG_SLOTS ? PE_BAG_SLOTS : n;
}

ItemDataRecord *pe_cat_bag_record(int slot) {
    int value;
    if (slot < 0 || slot >= PE_BAG_SLOTS) return NULL;
    value = g_AyaSaveState.inventory_items[slot];
    return value >= 0x100 && value < 0x180 ? &g_InventoryRuntime.equipment[value - 0x100] : NULL;
}

int pe_cat_record_type(const ItemDataRecord *rec) {
    if (!rec) return -1;
    if (rec->kind >= 1 && rec->kind <= 8) return PE_GUN;
    if (rec->kind == 9) return PE_ARMOR;
    return -1;
}

int pe_cat_mod_count(const ItemDataRecord *rec) { return rec->tailCount > PE_CAT_MAX_MODS ? PE_CAT_MAX_MODS : rec->tailCount; }

int pe_cat_bonus_sum(const ItemDataRecord *rec) {
    int s = 0, i;
    for (i = 0; i < 3; ++i) if (rec->bonusStats[i] > 0) s += rec->bonusStats[i];
    return s;
}

int pe_cat_carried(int id) {
    int i;
    for (i = 0; i < PE_BAG_SLOTS; ++i) if (g_AyaSaveState.inventory_items[i] == id) return 1;
    for (i = 0; i < PE_STORAGE_SLOTS; ++i) if (g_WayneStorageItems[i] == id) return 1;
    return 0;
}

/* One Tool for a premium install: free with a Tool Kit, else one from the bag, then storage. */
int pe_cat_take_tool(int dry_run) {
    const PeStacksApi *stacks = pe_service_get("stacks", 1);
    int i;
    if (pe_cat_carried(PE_ITEM_TOOL_KIT) || pe_cat_carried(PE_ITEM_SUPER_TOOL_KIT)) return 1;
    for (i = 0; i < PE_BAG_SLOTS; ++i)
        if (g_AyaSaveState.inventory_items[i] == PE_ITEM_TOOL) {
            if (!dry_run) {
                if (stacks && stacks->take) stacks->take(0, i);
                else g_AyaSaveState.inventory_items[i] = 0;
            }
            return 1;
        }
    for (i = 0; i < PE_STORAGE_SLOTS; ++i)
        if (g_WayneStorageItems[i] == PE_ITEM_TOOL) {
            if (!dry_run) {
                if (stacks && stacks->take) stacks->take(1, i);
                else g_WayneStorageItems[i] = 0;
            }
            return 1;
        }
    return 0;
}

/* ---- messages ---- */

static char s_said[64] = "-";
void pe_cat_say(const char *text) {
    pe_toast(text);
    snprintf(s_said, sizeof s_said, "%s", text);
}
void pe_cat_note(const char *text) { snprintf(s_said, sizeof s_said, "%s", text); }
const char *pe_cat_last_said(void) { return s_said; }

int pe_cat_ready(void) {
    if (!pe_game_loaded()) { pe_cat_say("Load a game first"); return 0; }
    if (!pe_cat_enabled()) { pe_cat_say("Junk economy is off (Economy page)"); return 0; }
    return 1;
}

/* ---- install / remove: the public calls (pe_economy.h) ---- */

static ItemDataRecord *pe_equipped_record(int which) {
    ItemDataRecord *rec = pe_game_loaded() ? pe_equipped(which) : NULL;
    return pe_cat_record_type(rec) == which ? rec : NULL;
}

ItemDataRecord *pe_cat_record(int which) { return pe_equipped_record(which); }
int pe_cat_slots(int which) {
    const ItemDataRecord *rec = pe_equipped_record(which);
    return rec ? pe_cat_mod_count(rec) : 0;
}
int pe_cat_slot_effect(int which, int slot) {
    const ItemDataRecord *rec = pe_equipped_record(which);
    if (!rec || slot < 0 || slot >= pe_cat_mod_count(rec)) return 0;
    return rec->tailData[slot] & 0x1F;
}
int pe_cat_board_count(int which) { return which == PE_GUN ? (int)sizeof s_board_gun : (int)sizeof s_board_armor; }
int pe_cat_board_effect(int which, int i) {
    if (i < 0 || i >= pe_cat_board_count(which)) return 0;
    return which == PE_GUN ? s_board_gun[i] : s_board_armor[i];
}
int pe_cat_unlocked(int which, int e) { return pe_catalog_is_unlocked(which, e); }
uint32_t pe_cat_price(int which, int e) { return (uint32_t)pe_cat_tier_price(pe_cat_effect_tier(which, e)); }
int pe_cat_needs_tool(int which, int e) { return pe_tools_only() || pe_cat_effect_tier(which, e) == 2; }
int pe_cat_is_bag_mod(int which, int e) { return pe_is_bag_mod(which, e); }

/* Install effect e into `slot` of the equipped gun or armor, or with dry_run only say whether it
 * would work. Returns a PE_CAT_* result. */
int pe_cat_install(int which, int slot, int e, int dry_run) {
    ItemDataRecord *rec;
    int n, current, group, tool, m;
    int old_bonus = 0, new_bonus = 0;
    uint32_t price;
    if (!pe_game_loaded()) return PE_CAT_NO_GAME;
    if (!pe_cat_enabled()) return PE_CAT_OFF;
    if (!(rec = pe_equipped_record(which))) return PE_CAT_NO_ITEM;
    if (!pe_legacy_record_editable(rec)) return PE_CAT_LOCKED;
    n = pe_cat_mod_count(rec);
    if (n <= 0 || slot < 0 || slot >= n) return PE_CAT_NO_SLOTS;
    if (e <= 0 || !pe_catalog_is_unlocked(which, e)) return PE_CAT_LOCKED;
    current = rec->tailData[slot] & 0x1F;
    if (current == e) return PE_CAT_ALREADY;
    group = pe_mod_effect_group(which == PE_ARMOR, e);
    if (which == PE_ARMOR) {
        old_bonus = pe_armor_bag_bonus(rec);
        new_bonus = pe_armor_bag_bonus_after(rec, slot, e, group);
        if (!pe_bag_can_resize(old_bonus, new_bonus)) return PE_CAT_BAG;
    }
    tool = pe_cat_needs_tool(which, e);
    price = pe_cat_price(which, e);
    if (pe_catw_junk() < price) return PE_CAT_JUNK;
    if (tool && !pe_cat_take_tool(1)) return PE_CAT_TOOL;
    if (dry_run) return PE_CAT_OK;

    for (m = 0; group && m < n; ++m)       /* the game's rule: one per group */
        if (m != slot && (rec->tailData[m] & 0x1F) && (rec->tailData[m] >> 5) == group) rec->tailData[m] = 0;
    pe_log("install", "%s slot=%d effect=%d was=%d price=%u tool=%d", which ? "armor" : "gun", slot, e, current,
           (unsigned)price, tool);
    rec->tailData[slot] = (u8)((group << 5) | e);
    if (which == PE_ARMOR && old_bonus != new_bonus) pe_bag_apply_resize(old_bonus, new_bonus);
    pe_catw_spend_junk(price);
    if (tool) pe_cat_take_tool(0);
    return PE_CAT_OK;
}

int pe_cat_remove(int which, int slot, int dry_run) {
    ItemDataRecord *rec;
    int e, old_bonus = 0, new_bonus = 0;
    if (!pe_game_loaded()) return PE_CAT_NO_GAME;
    if (!pe_cat_enabled()) return PE_CAT_OFF;
    if (!(rec = pe_equipped_record(which))) return PE_CAT_NO_ITEM;
    if (!pe_legacy_record_editable(rec)) return PE_CAT_LOCKED;
    if (pe_cat_mod_count(rec) <= 0 || slot < 0 || slot >= pe_cat_mod_count(rec)) return PE_CAT_NO_SLOTS;
    e = rec->tailData[slot] & 0x1F;
    if (!e) return PE_CAT_EMPTY;
    if (which == PE_ARMOR) {
        old_bonus = pe_armor_bag_bonus(rec);
        new_bonus = pe_armor_bag_bonus_after(rec, slot, 0, 0);
        if (!pe_bag_can_resize(old_bonus, new_bonus)) return PE_CAT_BAG;
    }
    if (!dry_run) {
        rec->tailData[slot] = 0;
        if (which == PE_ARMOR && old_bonus != new_bonus) pe_bag_apply_resize(old_bonus, new_bonus);
        pe_log("remove", "%s slot=%d effect=%d", which ? "armor" : "gun", slot, e);
    }
    return PE_CAT_OK;
}

/* Effects installing e into `slot` would take out: the slot's own mod and a same-group mod. */
int pe_cat_replaces(int which, int slot, int e, int *out, int max) {
    const ItemDataRecord *rec = pe_equipped_record(which);
    const int n = rec ? pe_cat_mod_count(rec) : 0, group = pe_mod_effect_group(which == PE_ARMOR, e);
    int k = 0, current, m;
    if (slot < 0 || slot >= n) return 0;
    current = rec->tailData[slot] & 0x1F;
    if (current && current != e && k < max) out[k++] = current;
    for (m = 0; group && m < n && k < max; ++m)
        if (m != slot && (rec->tailData[m] & 0x1F) && (rec->tailData[m] >> 5) == group) out[k++] = rec->tailData[m] & 0x1F;
    return k;
}

/* ---- armor unlocks: the "catalog" service ---- */

int pe_catalog_armor_unlocked(int effect) {
    return effect > 0 && effect <= PE_ARMOR_EFFECTS && pe_catalog_is_unlocked(PE_ARMOR, effect);
}
int pe_catalog_unlock_armor(int effect) {
    if (effect <= 0 || effect > PE_ARMOR_EFFECTS || pe_catalog_is_unlocked(PE_ARMOR, effect)) return 0;
    s_cat.bits[PE_ARMOR] |= 1u << effect;
    return 1;
}
static const PeCatalogApi s_catalog_api = { pe_catalog_armor_unlocked, pe_catalog_unlock_armor };
static const PeRebuildApi s_rebuild_api = { pe_rebuild_count, pe_rebuild_item, pe_rebuild_bought_slots, pe_rebuild_price_index,
                                            pe_rebuild_index, pe_rebuild_preview };

/* ---- save block ---- */

static uint32_t pe_checksum(const uint8_t *p, uint32_t n) {
    uint32_t s = 0x5A17C0DEu, i;
    for (i = 0; i < n; ++i) s = (s << 5) + s + p[i];
    return s;
}

static int pe_save_check(void *data) {
    PeCatalogState *candidate = data;
    (void)data;
    if ((*candidate).rebuild_count > PE_REBUILD_MAX) (*candidate).rebuild_count = 0;
    pe_mod_log("pe_economy", "Mod Catalog loaded: %d gun / %d armor effects, %u to rebuild",
               __builtin_popcount((*candidate).bits[PE_GUN]), __builtin_popcount((*candidate).bits[PE_ARMOR]), (unsigned)(*candidate).rebuild_count);
    return 0;
}

/* Saves from before: the "PECT" block. */
static int pe_save_upgrade(void *data, const uint8_t *at, unsigned size, unsigned version) {
    PeCatalogState *candidate = data;
    uint32_t header[4];
    (void)data;
    if (version != 0 || size < sizeof header + sizeof (*candidate)) return 1;
    memcpy(header, at, sizeof header);
    if (header[0] != PE_SAVE_MAGIC || header[1] != PE_SAVE_VERSION || header[2] != sizeof (*candidate) ||
        header[3] != pe_checksum(at + sizeof header, sizeof (*candidate)))
        return 1;
    memcpy(&(*candidate), at + sizeof header, sizeof (*candidate));
    return 0;
}

/* The record keeps the name it had in the economy mod, so saves from before the Mod Catalog became
 * its own mod load unchanged: never rename it. A new layout needs a new version and an upgrade(). */
_Static_assert(sizeof(PeCatalogState) == 312, "pe_economy.catalog v1 holds these 312 bytes: raise the version for a new layout");
static const PeSaveRecord s_save_record = {
    "pe_economy.catalog", 1, &s_cat, sizeof s_cat, pe_save_check, pe_save_upgrade, NULL,
};

/* ---- registration: rules, then the Dismantle feature and the pages ---- */

void pe_catalog_register(const char *mod_id) {
    pe_service_publish("catalog", 1, &s_catalog_api, mod_id);
    pe_service_publish("rebuild", 1, &s_rebuild_api, mod_id);
    pe_save_register(&s_save_record);
    pe_menu_register_int(PE_PAGE_DEBUG_CATALOG, "Mod price common", "Junk for a common effect.", &s_price[0], 0, 500, 5);
    pe_menu_register_int(PE_PAGE_DEBUG_CATALOG, "Mod price mid", "Junk for a mid effect.", &s_price[1], 0, 500, 5);
    pe_menu_register_int(PE_PAGE_DEBUG_CATALOG, "Mod price premium", "Junk for a premium effect (+Tool).", &s_price[2], 0, 500, 5);
    pe_menu_register_int(PE_PAGE_DEBUG_CATALOG, "Rebuild markup %", "Rebuild price vs dismantle payout.", &s_rebuild_markup, 100, 300, 10);
    pe_dismantle_register(mod_id);
    pe_catalog_pages_register();
}

#if PE_NATIVE_STATE_CPU_COMPONENTS
#include "pe_checkpoint_wire.h"
#include "pe_checkpoint_economy.h"
int pe_catalog_checkpoint_walk(const unsigned char *in,unsigned char *out,int apply){if((!in&&!out)||(0))return 0;if(apply&&(!in||!pe_catalog_checkpoint_walk(in,0,0)))return 0;PeCheckpointWire w={in,out,0,apply,1};
for(unsigned i=0;i<2;i++){PE_CK_U(w,s_cat.bits[i],0,UINT32_MAX,0);}
PE_CK_U(w,s_cat.rebuild_count,0,30,0);
for(unsigned i=0;i<3;i++){PE_CK_U(w,s_cat.pad[i],0,255,0);}
unsigned count=out?s_cat.rebuild_count:pe_econ_word(in+8);for(unsigned i=0;i<30;i++){unsigned id=out?s_cat.rebuild[i].id:pe_econ_word(in+24+i*24);if(i<count){const ItemDataRecord *record=pe_base_item((int)id);unsigned slots=out?s_cat.rebuild[i].slots:pe_econ_word(in+28+i*24);if(!record||record->kind<1||record->kind>9||slots>10)return 0;}PE_CK_U(w,s_cat.rebuild[i].id,0,255,0);PE_CK_U(w,s_cat.rebuild[i].slots,0,255,0);for(unsigned j=0;j<3;j++){PE_CK_S(w,s_cat.rebuild[i].bonus[j],-32768,32767,0);}PE_CK_U(w,s_cat.rebuild[i].payout,0,65535,0);}
PE_CK_S(w,s_price[0],INT32_MIN,INT32_MAX,1);
PE_CK_S(w,s_price[1],INT32_MIN,INT32_MAX,1);
PE_CK_S(w,s_price[2],INT32_MIN,INT32_MAX,1);
PE_CK_S(w,s_rebuild_markup,INT32_MIN,INT32_MAX,1);

if(apply&&w.ok){memset(s_said,0,sizeof s_said);s_said[0]='-';}return w.ok&&w.at==760u;}
#endif
