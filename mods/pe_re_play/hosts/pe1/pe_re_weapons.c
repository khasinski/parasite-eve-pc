#include "../../pe_re_rules.h"
#include "../../pe_re_item_rules.h"
#include "../../re_host.h"
#include "pe_re_stage.h"
#include "pe_re_gear.h"
#include "../../pe_re_game_pack.h"
#include "../../pe_re_melee.h"
#include "pe_game.h"
#include "pe_mod_host.h"
#include "re_play_api.h"
#include "ammo_types_api.h"
#include "weapon_look_api.h"
#include "pe_mod_api.h"
#include "pe1/aya.h"
#include "pe1/battle_modifiers.h"
#include "pe1/battle_saved_state.h"
#include "pe1/inventory_slots.h"
#include "pe1/item_ids.h"
#include "pe1/weapon_list_output.h"
#include <stdio.h>
#include <string.h>

/* Endless rounds, as RE2 counts them (STATUS.C Tama_ck_i, Tama_decrease_i): the sub-machine gun and
 * the Rocket Launcher when their count is 0xFF (the arrange game's), and the Gatling Gun always
 * (Weapon_mugen's 0x12 bit, set at every new game). An endless weapon keeps 0xFF as its count; the PE
 * record it's mounted on is kept full. */
#define ENDLESS 0xFFu
static int endless_item(const char *game, uint16_t item, unsigned count) {
    const PeReItemRules *rules = pe_re_item_rules(game);   /* the game's own count for endless (RE2's above) */
    return rules && rules->is_unlimited && rules->is_unlimited(item, count);
}
static PeReProgress *progress;
static const char *game_id;
static int mounted[PE_RE_OWNED_WEAPONS]; /* native inventory value, 0 when unmounted */
static int native_weapon;
static int unheld_over;   /* selected() + 1 after a script's Weapon_chg found no slot for its weapon, else 0 */
static int emptied;       /* selected() + 1 after a script's Weapon_chg 0 emptied her hand, else 0 */

static const ReWeapon *lookup(const char *game, uint16_t item) { return pe_re_pe1_gear_weapon(game, item); }

/* A full magazine of the rule's weapon: its PE gun's, made the rule's (pe_re_gear_boost). 0 none. */
static int full_magazine(const ReWeapon *rule) {
    const ItemDataRecord *base = rule ? pe_base_item(rule->base) : NULL;
    if (!base) return 0;
    uint8_t stats[3] = {base->baseStats[0], base->baseStats[1], base->baseStats[2]};
    pe_re_gear_boost(rule, stats);
    return stats[2] + base->bonusStats[2];
}

static int mounted_index(const void *weapon) {
    if (!progress) return -1;
    for (unsigned i = 0; i < PE_RE_OWNED_WEAPONS; i++)
        if (mounted[i] && weapon == &g_InventoryRuntime.equipment[mounted[i] - 0x100]) return (int)i;
    return -1;
}

static const ReWeapon *mounted_rule(const void *weapon) {
    const int i = mounted_index(weapon);
    return i < 0 ? NULL : lookup(game_id, progress->weapons[i].item);
}

static const ReRound *loaded_round(const ReWeapon *rule, unsigned i) {
    for (unsigned k = 0; rule && k < rule->nrounds; k++)
        if (rule->rounds[k].item == progress->weapons[i].ammo_item) return &rule->rounds[k];
    return rule && rule->nrounds ? &rule->rounds[0] : NULL;
}

const char *pe_re_weapon_ammo_type(const ItemDataRecord *weapon) {
    const int i = mounted_index(weapon);
    const ReWeapon *rule = i < 0 ? NULL : lookup(game_id, progress->weapons[i].item);
    if (rule && rule->nrounds) return loaded_round(rule, (unsigned)i)->type;
    return rule ? rule->ammo_type : NULL;
}

/* The mounted record's effects: its PE base's own, plus the loaded rounds' effect. Rebuilt from
 * the base, so changing rounds never stacks effects. */
static void apply_round_effect(unsigned i, const ReWeapon *rule) {
    if (!mounted[i] || !rule->nrounds) return;
    ItemDataRecord *record = &g_InventoryRuntime.equipment[mounted[i] - 0x100];
    const ItemDataRecord *base = pe_base_item(rule->base);
    if (!base) return;
    record->tailCount = base->tailCount;
    memcpy(record->tailData, base->tailData, sizeof record->tailData);
    const uint8_t effect = loaded_round(rule, i)->effect;
    if (!effect) return;
    for (unsigned k = 0; k < record->tailCount && k < 10; k++)
        if ((record->tailData[k] & 31) == effect) return;
    if (record->tailCount < 10) record->tailData[record->tailCount++] = effect;
    else record->tailData[9] = effect;
}

int pe_re_weapon_role(const void *weapon) {
    const ReWeapon *rule = mounted_rule(weapon);
    return rule ? rule->role : PE_RE_WEAPON_DEFAULT;
}

int pe_re_weapon_item(const void *weapon) {
    const ReWeapon *rule = mounted_rule(weapon);
    return rule ? rule->item : 0;
}

static int selected(void) {
    const int slot = g_AyaSaveState.equipped_weapon_slot;
    return slot >= 0 && slot < 50 ? g_AyaInventoryItems[slot] : 0;
}

/* re_host held_rounds: the loaded rounds of the equipment record in hand (Aya's own gun or a mounted
 * RE gun), 0 with nothing in hand */
int pe_re_weapon_held_rounds(void) {
    const int value = selected();
    if (unheld_over) {                       /* RE2's Equip_item_no 0x80 or 0xFF: Sce_Item_cmp's Num is 0 */
        if (value + 1 == unheld_over) return 0;
        unheld_over = 0;                     /* the player has picked a weapon since */
    }
    for (unsigned i = 0; progress && value && i < PE_RE_OWNED_WEAPONS; i++)
        if (mounted[i] == value && progress->weapons[i].loaded == ENDLESS) return ENDLESS;
    return value - 0x100U < 0x80U ? g_InventoryRuntime.equipment[value - 0x100].ammo : 0;
}

static void equip(int value) {
    for (int i = 0; value && i < Inv_GetAyaSlotLimit() && i < 50; i++) {
        if (g_AyaInventoryItems[i] != value) continue;
        g_AyaSaveState.equipped_weapon_slot = i;
        BattleCmd_LoadWeaponModifiers();
        Inv_RecalcSlotStats();
        Inv_BuildWeaponList(0, &g_SavedBattleStateTail.weapon);
        return;
    }
}

static int mount(unsigned i, const ReWeapon *rule, unsigned loaded) {
    const int override = Inv_IsActiveListOverrideSelected();
    Inv_SelectActiveList(0);
    ItemDataRecord *record = Inv_FindSlotByIndex(rule->base);
    Inv_SelectActiveList(override);
    if (!record) return 0;
    pe_re_gear_boost(rule, record->baseStats);     /* a custom gun: stronger than its PE gun */
    const int capacity = record->baseStats[2] + record->bonusStats[2];
    record->ammo = (u16)(loaded == ENDLESS && endless_item(game_id ? game_id : pe_re_game_pack_first()->game, rule->item, loaded)
                         ? (capacity > 0 ? capacity : 1) : loaded);
    mounted[i] = 0x100 + (int)(record - g_InventoryRuntime.equipment);
    if (progress && progress->weapons[i].item == rule->item) apply_round_effect(i, rule);
    return mounted[i];
}

static void remove_mounted(unsigned i) {
    const int value = mounted[i];
    if (!value) return;
    for (int j = 0; j < 50; j++) if (g_AyaInventoryItems[j] == value) g_AyaInventoryItems[j] = 0;
    for (int j = 0; j < 100; j++) if (g_InventoryRuntime.storage[j] == value) g_InventoryRuntime.storage[j] = 0;
    for (int j = 0; j < 82; j++) if (g_InventoryRuntime.specialStorage[j] == value) g_InventoryRuntime.specialStorage[j] = 0;
    memset(&g_InventoryRuntime.equipment[value - 0x100], 0, sizeof(ItemDataRecord));
    mounted[i] = 0;
}

static void sync(void) {
    if (!progress) return;
    const int value = selected();
    int chosen = 0;
    for (unsigned i = 0; i < PE_RE_OWNED_WEAPONS; i++) {
        if (!mounted[i]) continue;
        if (progress->weapons[i].loaded != ENDLESS)
            progress->weapons[i].loaded = g_InventoryRuntime.equipment[mounted[i] - 0x100].ammo;
        if (mounted[i] == value) chosen = progress->weapons[i].item;
    }
    if (chosen || value) progress->equipped_weapon = (uint16_t)chosen;
    if (!chosen && value) native_weapon = value;
}

static void unmount(void) {
    sync();
    const int restore_native = progress->equipped_weapon != 0;
    for (unsigned i = 0; i < PE_RE_OWNED_WEAPONS; i++) remove_mounted(i);
    if (restore_native) equip(native_weapon);
}

/* ---- the melee slot (pe_re_melee.h): one baton on a PE club, outside the bag ---- */
#define MELEE_KIND 8                       /* PE1's club records (its battle files 30 + 8) */
#define MELEE_BASE ITEM_CLUB_3             /* the baton is built on a mid PE club; its Attack is the preset's */
static PeReMeleePlan melee_plan;           /* this frame's, for the guard */
static int melee_made;                     /* the value of the baton this session made, 0 */

static int find_fallback_weapon(int exclude_value);

static int melee_record(int value) {
    if (value < 0x100 || value >= 0x180) return 0;
    const ItemDataRecord *r = &g_InventoryRuntime.equipment[value - 0x100];
    return r->iconId && r->kind == MELEE_KIND;
}

static void melee_extra_slots(int n) {
    if (g_InvExtraSlotCount == n) return;
    g_InvExtraSlotCount = n;
    if (g_InvItemPtr == g_AyaInventoryItems) g_InvSlotLimit = Inv_GetAyaSlotLimit();
}

/* Each free-field frame: the baton carried, in its own slot, at the preset's Attack. */
static void melee_keep(void) {
    uint8_t melee[50] = {0};
    const int limit = Inv_GetAyaSlotLimit() < 50 ? Inv_GetAyaSlotLimit() : 50;
    for (int i = 0; i < limit; i++) melee[i] = (uint8_t)melee_record(g_AyaInventoryItems[i]);
    melee_plan = pe_re_melee_plan(game_id, melee, (unsigned)limit);
    melee_extra_slots(melee_plan.extra_slots);
    if (melee_plan.action == PE_RE_MELEE_MAKE) {
        const int override = Inv_IsActiveListOverrideSelected();
        Inv_SelectActiveList(0);
        ItemDataRecord *record = Inv_FindSlotByIndex(MELEE_BASE);
        Inv_SelectActiveList(override);
        if (!record) return;               /* no free record: try again next frame */
        melee_made = 0x100 + (int)(record - g_InventoryRuntime.equipment);
        for (int i = 0; i < 50; i++)
            if (g_AyaInventoryItems[i] == melee_made) melee_plan.action = PE_RE_MELEE_KEEP, melee_plan.at = i;
        pe_mod_log("pe_re_play", "melee: baton made, Attack %d", melee_plan.attack);
    }
    if (melee_plan.action != PE_RE_MELEE_KEEP) return;
    ItemDataRecord *record = &g_InventoryRuntime.equipment[g_AyaInventoryItems[melee_plan.at] - 0x100];
    if (record->baseStats[0] == melee_plan.attack) return;
    record->baseStats[0] = (u8)melee_plan.attack;   /* the preset's; BP stays in bonusStats */
    Inv_RecalcSlotStats();
    Inv_BuildWeaponList(0, &g_SavedBattleStateTail.weapon);
}

/* A session that ends with the inventory kept takes back the baton it made, and the slot. */
static void melee_unload(int inventory_replaced) {
    if (!inventory_replaced && melee_made && melee_record(melee_made)) {
        const int fallback = selected() == melee_made ? find_fallback_weapon(melee_made) : 0;
        if (selected() != melee_made || fallback) {   /* never leave her empty-handed: keep it then */
            if (fallback) equip(fallback);
            for (int j = 0; j < 50; j++) if (g_AyaInventoryItems[j] == melee_made) g_AyaInventoryItems[j] = 0;
            memset(&g_InventoryRuntime.equipment[melee_made - 0x100], 0, sizeof(ItemDataRecord));
        }
    }
    melee_made = 0;
    melee_plan = (PeReMeleePlan){PE_RE_MELEE_OFF, -1, 0, 0};
    melee_extra_slots(0);
}

static int melee_locked(int value) {
    for (int i = 0; value && i < 50; i++)
        if (g_AyaInventoryItems[i] == value && pe_re_melee_locked(&melee_plan, i)) return 1;
    return 0;
}

void pe_re_weapon_unload(int inventory_replaced) {
    if (progress && !inventory_replaced) unmount();
    melee_unload(inventory_replaced);
    memset(mounted, 0, sizeof mounted);
    unheld_over = emptied = 0;
    progress = NULL;
    game_id = NULL;
    native_weapon = 0;
}

static void restore(void) {
    for (unsigned i = 0; i < PE_RE_OWNED_WEAPONS; i++) {
        const PeReOwnedWeapon *saved = &progress->weapons[i];
        if (mounted[i] || !saved->item || saved->stored) continue;
        const ReWeapon *rule = lookup(game_id, saved->item);
        if (rule && mount(i, rule, saved->loaded) && progress->equipped_weapon == saved->item)
            equip(mounted[i]);
    }
}

static int find_fallback_weapon(int exclude_value) {
    const int limit = Inv_GetAyaSlotLimit() < 50 ? Inv_GetAyaSlotLimit() : 50;
    if (native_weapon && native_weapon != exclude_value) {
        for (int i = 0; i < limit; i++)
            if (g_AyaInventoryItems[i] == native_weapon) return native_weapon;
    }
    for (int i = 0; i < limit; i++) {
        const int v = g_AyaInventoryItems[i];
        if (v >= 0x100 && v < 0x180 && v != exclude_value) {
            const ItemDataRecord *r = &g_InventoryRuntime.equipment[v - 0x100];
            if (r->iconId && r->kind >= 1 && r->kind <= 8) return v; /* weapon (kind 9 is armor) */
        }
    }
    return 0;
}

int pe_re_weapon_store(const char *game, uint16_t item, char *say, size_t n) {
    if (say && n) say[0] = 0;
    if (!progress || !game || !game_id || strcmp(game, game_id) || !item) {
        if (say && n) snprintf(say, n, "Weapon storage is unavailable right now.");
        return 0;
    }
    int idx = -1;
    for (unsigned i = 0; i < PE_RE_OWNED_WEAPONS; i++) {
        if (progress->weapons[i].item == item && !progress->weapons[i].stored) { idx = (int)i; break; }
    }
    if (idx < 0 || !mounted[idx]) {
        if (say && n) snprintf(say, n, "That weapon isn't currently carried.");
        return 0;
    }
    const int val = mounted[idx];
    const int was_equipped = (selected() == val);
    int fallback = 0;
    if (was_equipped) {
        fallback = find_fallback_weapon(val);
        if (!fallback) {
            if (say && n) snprintf(say, n, "You can't store your only equipped weapon.");
            return 0;
        }
    }
    /* Commit: sync live loaded ammo (preserving ENDLESS), unmount, mark stored, equip fallback. */
    if (progress->weapons[idx].loaded != ENDLESS)
        progress->weapons[idx].loaded = g_InventoryRuntime.equipment[val - 0x100].ammo;
    progress->weapons[idx].stored = 1;
    remove_mounted((unsigned)idx);
    if (was_equipped) {
        equip(fallback);
        const int fb_guest = mounted_index(fallback >= 0x100 && fallback < 0x180
                                           ? &g_InventoryRuntime.equipment[fallback - 0x100] : NULL);
        progress->equipped_weapon = fb_guest >= 0 ? progress->weapons[fb_guest].item : 0;
    } else if (progress->equipped_weapon == item) {
        progress->equipped_weapon = 0;
    }
    Inv_RecalcSlotStats();
    Inv_BuildWeaponList(0, &g_SavedBattleStateTail.weapon);
    return 1;
}

int pe_re_weapon_withdraw(const char *game, uint16_t item, char *say, size_t n) {
    if (say && n) say[0] = 0;
    if (!progress || !game || !game_id || strcmp(game, game_id) || !item) {
        if (say && n) snprintf(say, n, "Weapon withdrawal is unavailable right now.");
        return 0;
    }
    int idx = -1;
    for (unsigned i = 0; i < PE_RE_OWNED_WEAPONS; i++) {
        if (progress->weapons[i].item == item && progress->weapons[i].stored) { idx = (int)i; break; }
    }
    if (idx < 0 || mounted[idx]) {
        if (say && n) snprintf(say, n, "That weapon isn't in the item box.");
        return 0;
    }
    const ReWeapon *rule = lookup(game, item);
    if (!rule) {
        if (say && n) snprintf(say, n, "That weapon can't be withdrawn here.");
        return 0;
    }
    if (!mount((unsigned)idx, rule, progress->weapons[idx].loaded)) {
        if (say && n) snprintf(say, n, "Your weapon inventory is full.");
        return 0;
    }
    progress->weapons[idx].stored = 0;
    apply_round_effect((unsigned)idx, rule);
    Inv_RecalcSlotStats();
    Inv_BuildWeaponList(0, &g_SavedBattleStateTail.weapon);
    return 1;
}

/* re_host weapon_upgrade: a part made the carried `from` into `to` (RE2's gun parts). The owned weapon
 * changes in place, on `to`'s PE gun loaded full, in hand if `from` was; on any refusal nothing changes. */
int pe_re_weapon_upgrade(const char *game, uint16_t from, uint16_t to, char *say, size_t n) {
    if (say && n) say[0] = 0;
    if (!progress || !game || !game_id || strcmp(game, game_id) || !from || !to) {
        if (say && n) snprintf(say, n, "Those can't be combined right now.");
        return 0;
    }
    int idx = -1;
    for (unsigned i = 0; i < PE_RE_OWNED_WEAPONS; i++) {
        if (progress->weapons[i].item == to) idx = -2;           /* already owned: RE2 has one of each */
        if (idx == -1 && progress->weapons[i].item == from && !progress->weapons[i].stored) idx = (int)i;
    }
    const ReWeapon *rule = lookup(game, to);
    const int full = full_magazine(rule);
    if (idx < 0 || !mounted[idx] || !rule || full <= 0) {
        if (say && n) snprintf(say, n, "Those can't be combined.");
        return 0;
    }
    sync();
    const int was_equipped = selected() == mounted[idx];
    const PeReOwnedWeapon before = progress->weapons[idx];
    remove_mounted((unsigned)idx);
    progress->weapons[idx] = (PeReOwnedWeapon){to, (uint16_t)full, rule->ammo_item, 0};
    if (!mount((unsigned)idx, rule, (unsigned)full)) {                /* no record for it: put it back */
        progress->weapons[idx] = before;
        const ReWeapon *old = lookup(game, from);
        if (old) mount((unsigned)idx, old, before.loaded);
        if (was_equipped && mounted[idx]) equip(mounted[idx]);
        if (say && n) snprintf(say, n, "Your weapon inventory is full.");
        return 0;
    }
    if (was_equipped) {
        equip(mounted[idx]);
        progress->equipped_weapon = to;
    }
    Inv_RecalcSlotStats();
    Inv_BuildWeaponList(0, &g_SavedBattleStateTail.weapon);
    pe_mod_log("pe_re_play", "parts: weapon 0x%02X made 0x%02X, %d loaded%s", (unsigned)from, (unsigned)to, full,
               was_equipped ? ", in hand" : "");
    return 1;
}

/* A script's Weapon_chg: a carried RE weapon (mounted on a PE base) or, for 0, the PE weapon she had
 * before the RE game's. A weapon not carried changes nothing, as the game finds no slot for it. */
void pe_re_weapon_equip(const char *game, uint16_t item) {
    if (!progress || !game_id || strcmp(game, game_id)) return;
    if (!item) {
        sync();
        if (progress->equipped_weapon) equip(native_weapon);
        progress->equipped_weapon = 0;
        unheld_over = emptied = selected() + 1;
        return;
    }
    for (unsigned i = 0; i < PE_RE_OWNED_WEAPONS; i++) {
        if (progress->weapons[i].item != item || progress->weapons[i].stored || !mounted[i]) continue;
        sync();
        equip(mounted[i]);
        progress->equipped_weapon = item;
        unheld_over = emptied = 0;
        return;
    }
    emptied = 0;                             /* RE2's hand shows the weapon, carried or not */
    unheld_over = selected() + 1;            /* Search_item_id found none: the hand keeps its weapon */
}

void pe_re_weapon_loadout(const char *game, PeReProgress *state) {
    if (!progress) {
        progress = state;
        game_id = game;
        native_weapon = selected();
    } else {
        sync();
    }
    restore();
    melee_keep();
}

int pe_re_weapon_pickup(const char *game, uint16_t item, unsigned count) {
    const ReWeapon *rule = lookup(game, item);
    if (!rule) return 0;
    if (!progress || strcmp(game, game_id)) return -1;
    unsigned slot = PE_RE_OWNED_WEAPONS;
    for (unsigned i = 0; i < PE_RE_OWNED_WEAPONS; i++) {
        if (progress->weapons[i].item == item) return -1;
        if (!progress->weapons[i].item && slot == PE_RE_OWNED_WEAPONS) slot = i;
    }
    if (slot == PE_RE_OWNED_WEAPONS) return -1;
    const int capacity = full_magazine(rule);
    if (capacity <= 0) return -1;
    const int endless = endless_item(game, item, count);
    const unsigned loaded = endless ? ENDLESS : count < (unsigned)capacity ? count : (unsigned)capacity;
    if (!mount(slot, rule, loaded)) return -1;
    if (!endless && count > loaded && pe_re_ammo_pickup(game, rule->ammo_item, count - loaded) != 1) {
        remove_mounted(slot);
        return -1;
    }
    progress->weapons[slot] = (PeReOwnedWeapon){item, (uint16_t)loaded, rule->ammo_item, 0};
    apply_round_effect(slot, rule);
    return 1;
}

/* The ammo service when it holds per-type reserves (F1 > Ammo on): rounds can be counted and taken. */
static const PeAmmoTypesApi *typed_ammo(const ReWeapon *rule) {
    const PeAmmoTypesApi *api = pe_service_get(PE_AMMO_TYPES_SERVICE, PE_AMMO_TYPES_SERVICE_VERSION);
    const int ok = api && api->struct_size >= offsetof(PeAmmoTypesApi, take) + sizeof api->take && api->take &&
                   api->rounds && api->add && api->rounds(rule->rounds[0].type) >= 0;
    return ok ? api : NULL;
}

/* The owned, carried weapon that loads several kinds of rounds (RE2's launcher), or -1. */
static int round_weapon(void) {
    for (unsigned k = 0; progress && k < PE_RE_OWNED_WEAPONS; k++) {
        const ReWeapon *rule = mounted[k] ? lookup(game_id, progress->weapons[k].item) : NULL;
        if (rule && rule->nrounds > 1) return (int)k;
    }
    return -1;
}

/* Load kind `next` into owned weapon i. The loaded rounds go back to their own reserve first. With
 * per-type ammo off every kind shares Bullets, so only the kind and its effect change. */
static int load_kind(unsigned i, const ReWeapon *rule, const ReRound *next) {
    ItemDataRecord *record = &g_InventoryRuntime.equipment[mounted[i] - 0x100];
    const PeAmmoTypesApi *api = typed_ammo(rule);
    const ReRound *now = loaded_round(rule, i);
    if (now == next) return 0;
    if (api) {
        const int capacity = record->baseStats[2] + record->bonusStats[2];
        if (api->rounds(next->type) <= 0) return 0;
        const int back = record->ammo ? api->add(now->type, record->ammo) : 0;
        record->ammo = (u16)(record->ammo - (back > 0 ? back : 0));
        if (record->ammo) return 0;   /* the old kind's reserve is full: keep it loaded */
        record->ammo = (u16)api->take(next->type, capacity > 0 ? capacity : 0);
    }
    progress->weapons[i].ammo_item = next->item;
    progress->weapons[i].loaded = record->ammo;
    apply_round_effect(i, rule);
    Inv_RecalcSlotStats();
    if (mounted[i] == selected()) Inv_BuildWeaponList(0, &g_SavedBattleStateTail.weapon);
    pe_mod_log("pe_re_play", "launcher: loaded %u rounds of %s (effect %u)", (unsigned)record->ammo, next->type,
               (unsigned)next->effect);
    return 1;
}

/* The status screen: the carried launcher's kinds of rounds, those with rounds and the loaded one. */
int pe_re_weapon_round_entries(const char *game, ReRoundEntry *out, int max) {
    const int i = round_weapon();
    if (i < 0 || !game || !game_id || strcmp(game, game_id)) return 0;
    const ReWeapon *rule = lookup(game_id, progress->weapons[i].item);
    const PeAmmoTypesApi *api = typed_ammo(rule);
    const ReRound *now = loaded_round(rule, (unsigned)i);
    int n = 0;
    for (unsigned k = 0; k < rule->nrounds && n < max; k++) {
        const ReRound *r = &rule->rounds[k];
        const int count = api ? api->rounds(r->type) : (int)g_KeyItemRecords[0].ammo;
        if (r != now && count <= 0) continue;
        out[n++] = (ReRoundEntry){r->item, (uint16_t)(r == now), (unsigned)(count > 0 ? count : 0)};
    }
    return n;
}

/* The status screen's Use on rounds: load that kind into the carried launcher. */
int pe_re_weapon_load_round(const char *game, uint16_t item, char *say, size_t n) {
    const int i = round_weapon();
    if (i < 0 || !game || !game_id || strcmp(game, game_id)) {
        snprintf(say, n, "There's no weapon to load them into.");
        return 0;
    }
    const ReWeapon *rule = lookup(game_id, progress->weapons[i].item);
    const ReRound *r = NULL;
    for (unsigned k = 0; k < rule->nrounds; k++)
        if (rule->rounds[k].item == item) r = &rule->rounds[k];
    if (!r) { snprintf(say, n, "Those don't fit the Grenade Launcher."); return 0; }
    if (r == loaded_round(rule, (unsigned)i)) { snprintf(say, n, "The Grenade Launcher already has those loaded."); return 0; }
    const PeAmmoTypesApi *api = typed_ammo(rule);
    if (api && api->rounds(r->type) <= 0) { snprintf(say, n, "You have none of those."); return 0; }
    if (!load_kind((unsigned)i, rule, r)) { snprintf(say, n, "There's no room for the rounds in the Grenade Launcher now."); return 0; }
    return 1;
}

static int save_inventory(void *ctx, void *user) {
    (void)user;
    if (!progress) return 0;
    if (*(const int *)ctx) restore();
    else unmount();
    return 0;
}

static int is_mounted(int value) {
    if (value < 0x100 || value >= 0x180) return 0;
    for (unsigned i = 0; i < PE_RE_OWNED_WEAPONS; i++) if (mounted[i] == value) return 1;
    return 0;
}

static int guard_equipment(void *ctx, void *user) {
    (void)user;
    const PeHookEquipmentGuard *guard = ctx;
    if (guard->kind == 0 || guard->kind == 3) return is_mounted(guard->value) || melee_locked(guard->value);
    if (guard->kind == 1)
        for (unsigned i = 0; i < PE_RE_OWNED_WEAPONS; i++)
            if (mounted[i] && guard->record == &g_InventoryRuntime.equipment[mounted[i] - 0x100]) return 1;
    return 0;
}

/* Every battle frame: an endless weapon's record full again, as RE2 never takes its rounds. */
static int refill_endless(void *ctx, void *user) {
    (void)ctx, (void)user;
    for (unsigned i = 0; progress && i < PE_RE_OWNED_WEAPONS; i++) {
        if (!mounted[i] || progress->weapons[i].loaded != ENDLESS) continue;
        ItemDataRecord *record = &g_InventoryRuntime.equipment[mounted[i] - 0x100];
        const int capacity = record->baseStats[2] + record->bonusStats[2];
        if (capacity > 0 && record->ammo != capacity) record->ammo = (u16)capacity;
    }
    return 0;
}

/* The game RE-Play is playing, or NULL: the shop's prices apply only then */
const char *pe_re_weapon_game(void) { return progress ? game_id : NULL; }

void pe_re_weapon_hooks(void) {
    pe_hook_add(PE_HOOK_BATTLE_UPDATE, refill_endless, NULL, PE_PRIORITY_NORMAL, "pe_re_play");
    pe_hook_add(PE_HOOK_SAVE_INVENTORY, save_inventory, NULL, PE_PRIORITY_NORMAL, "pe_re_play");
    pe_hook_add(PE_HOOK_EQUIPMENT_GUARD, guard_equipment, NULL, PE_PRIORITY_NORMAL, "pe_re_play");
}

/* re_host hold_weapon_look: the Wardrobe draws the source game's own weapon model in Aya's hand
 * (weapon_look service); without the Wardrobe there is no look to hold. */
int pe_re_weapon_hold_look(const char *id) {
    const PeWeaponLookApi *api = pe_service_get(PE_WEAPON_LOOK_SERVICE, PE_WEAPON_LOOK_SERVICE_VERSION);
    if (!api || api->struct_size < offsetof(PeWeaponLookApi, hold) + sizeof api->hold || !api->hold) return -1;
    return api->hold(id);
}

/* re_host hand_empty: a script's Weapon_chg 0 still stands (she hasn't picked a weapon since). */
int pe_re_weapon_hand_empty(void) {
    if (emptied && emptied == selected() + 1) return 1;
    emptied = 0;
    return 0;
}

/* re_host hide_weapon: the Wardrobe draws no weapon in Aya's hand in the field (weapon_look service). */
int pe_re_weapon_hide(int hide) {
    const PeWeaponLookApi *api = pe_service_get(PE_WEAPON_LOOK_SERVICE, PE_WEAPON_LOOK_SERVICE_VERSION);
    if (!api || api->struct_size < offsetof(PeWeaponLookApi, hide) + sizeof api->hide || !api->hide) return -1;
    api->hide(hide);
    return 0;
}
