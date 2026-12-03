/*
 * EX Mode & Chrysler Building Combat Balance (opt-in, default Off).
 *
 * Registered under F1 > PE Enhancements > Combat > EX Mode Balance.
 * Strictly gated to EX Mode (g_AyaSaveState.new_game_count >= 1) or Chrysler
 * Building regular enemies (g_pe_creatures[species].ex == 1), and excludes all
 * catalogued bosses (g_pe_creatures[species].boss). Normal mode stays 100% vanilla.
 *
 * Design rationale (from native Lv55 +115 ATK M413 Floor 55 traces & pe_bp audit):
 *  - Energy Shot already hits a DEF 200 Squirrel for 496 dmg / 147f and already has
 *    a 3-rank +30% BP Mastery line in pe_bp -> left untouched.
 *  - Liberate has NO BP Mastery line, ignores weapon ATK, takes ~791f, and dealt only
 *    469 pack dmg / 0 to DEF 200 Squirrel -> receives EX DEF bypass + damage scaling.
 *  - Among endgame weapons on Floor 55, P90 (370 dmg/100f), DE50AE7 (290), and FA-MAS
 *    (206) already perform well, whereas Club 5 (54), HK40 (87), and M10B (95) lag
 *    sharply behind -> high-DEF (DEF >= 80) EX armor-piercing cushion for Melee,
 *    Launcher, and Shotgun only.
 */
#include <stddef.h>

#include "pe_game.h"
#include "pe_hooks.h"
#include "pe_mod_host.h"
#include "pe_mod_menu.h"
#include "pe_pages.h"
#include "pe1/aya.h"
#include "pe1/battle.h"
#include "pe1/battle_runtime.h"
#include "pe1/field_actor.h"
#include "pe1/inventory_state.h"
#include "../pe_collection/pe_collection_data.h"

#define PE_PAGE_EX_BALANCE PE_PAGE_COMBAT "/EX Mode Balance"

enum {
    PE_EX_LIBERATE_FLAG = 0x80000u,
    PE_EX_PE_ATTACK_MASK = 0x180000u,
    PE_EX_HIGH_DEF_THRESHOLD = 80
};

typedef enum PeExWeaponClass {
    PE_EX_WC_HANDGUN = 0,
    PE_EX_WC_SMG,
    PE_EX_WC_SHOTGUN,
    PE_EX_WC_RIFLE,
    PE_EX_WC_LAUNCHER,
    PE_EX_WC_MELEE,
    PE_EX_WC_COUNT
} PeExWeaponClass;

typedef struct PeExBalanceTuning {
    int high_def_threshold;
    int class_def_bypass_pct[PE_EX_WC_COUNT]; /* % DEF ignored at DEF >= threshold */
    int liberate_def_bypass_pct;              /* % DEF ignored by Liberate in EX */
    int liberate_damage_pct;                  /* % final damage multiplier for Liberate (160 = +60%) */
} PeExBalanceTuning;

static const PeExBalanceTuning s_tuning = {
    .high_def_threshold = PE_EX_HIGH_DEF_THRESHOLD,
    .class_def_bypass_pct = {
        [PE_EX_WC_HANDGUN]  = 0,
        [PE_EX_WC_SMG]      = 0,
        [PE_EX_WC_SHOTGUN]  = 30,
        [PE_EX_WC_RIFLE]    = 0,
        [PE_EX_WC_LAUNCHER] = 35,
        [PE_EX_WC_MELEE]    = 30,
    },
    .liberate_def_bypass_pct = 40,
    .liberate_damage_pct = 160,
};

static int s_ex_enabled = 0;
static int s_ex_liberate = 1;
static int s_ex_weapon_parity = 1;
static int s_ex_rewards = 1;

typedef struct PeExRewardsApi {
    int (*regular_bonus_active)(void);
    int (*chrysler_junk_cap)(void);
    int (*rare_pity_bonus)(void);
} PeExRewardsApi;

static int ex_rewards_bonus_active(void)
{
    if (!s_ex_enabled || !s_ex_rewards)
        return 0;
    if (g_AyaSaveState.new_game_count >= 1) return 1;
    /* Room numbers are not chronological: M324/M358 also contain Normal enemies. */
    const int room = pe_room_number();
    int found_ex = 0;
    for (unsigned i = 0; i < PE_CREATURE_KEYS; ++i) {
        const PeCreatureKey *key = &g_pe_creature_keys[i];
        if (key->map != room || g_pe_creatures[key->creature].boss) continue;
        if (!g_pe_creatures[key->creature].ex) return 0;
        found_ex = 1;
    }
    return found_ex;
}

static int ex_rewards_junk_cap(void) { return 18; }
static int ex_rewards_pity_bonus(void) { return 1; }

static const PeExRewardsApi s_ex_rewards_api = {
    .regular_bonus_active = ex_rewards_bonus_active,
    .chrysler_junk_cap = ex_rewards_junk_cap,
    .rare_pity_bonus = ex_rewards_pity_bonus,
};

static struct {
    EnemyCombatant *enemy;
    u16 orig_defense;
    int active;
} s_def_tx;

static void restore_defense(void)
{
    if (s_def_tx.active && s_def_tx.enemy)
        s_def_tx.enemy->defense = s_def_tx.orig_defense;
    s_def_tx.active = 0;
    s_def_tx.enemy = NULL;
}

static PeExWeaponClass equipped_class(void)
{
    const ItemDataRecord *weapon = pe_equipped(0);
    if (!weapon)
        return PE_EX_WC_HANDGUN;
    const unsigned id = weapon->itemId;
    if (weapon->kind == 8 || (id >= 0x3Fu && id <= 0x43u))
        return PE_EX_WC_MELEE;
    if (id >= 0x68u && id <= 0x6Eu)
        return PE_EX_WC_SHOTGUN;
    if (id == 0x62u || id == 0x67u || (id >= 0x6Fu && id <= 0x78u))
        return PE_EX_WC_SMG;
    if (id == 0x65u || (id >= 0x79u && id <= 0x82u))
        return PE_EX_WC_RIFLE;
    if (weapon->kind == 6 || weapon->kind == 7 || (id >= 0x83u && id <= 0x92u))
        return PE_EX_WC_LAUNCHER;
    return PE_EX_WC_HANDGUN;
}

/* Returns 1 if `actor` is a catalogued non-boss regular enemy eligible for EX tuning. */
static int is_ex_regular_target(const BattleEntity *entity)
{
    if (!entity)
        return 0;
    const FieldActor *actor = (const FieldActor *)entity;
    const int room = pe_room_number();
    const int is_ex_round = g_AyaSaveState.new_game_count >= 1;

    for (unsigned i = 0; i < 7; ++i) {
        const BattleEnemySlot *slot = &g_BattleEnemySlots[i];
        if (!slot->active || (const void *)actor->state != &slot->combatant)
            continue;
        for (unsigned j = 0; j < PE_CREATURE_KEYS; ++j) {
            const PeCreatureKey *key = &g_pe_creature_keys[j];
            if (key->map != room || key->actor != entity->modelIndex)
                continue;
            if (g_pe_creatures[key->creature].boss)
                return 0;
            return is_ex_round || g_pe_creatures[key->creature].ex;
        }
        return 0;
    }
    return 0;
}

static int ex_on_battle_update(void *ctx, void *user)
{
    (void)ctx;
    (void)user;
    restore_defense();
    return 0;
}

static int ex_on_enemy_hit(void *ctx, void *user)
{
    BattleEntity *entity = (BattleEntity *)ctx;
    Combatant *a = g_ActiveActor;
    (void)user;
    restore_defense();

    if (!s_ex_enabled || !entity || !entity->core || !a || a != pe_aya_core())
        return 0;
    if (!is_ex_regular_target(entity))
        return 0;

    EnemyCombatant *enemy = (EnemyCombatant *)entity->core;
    int bypass_pct = 0;

    if ((a->stateFlags & PE_EX_LIBERATE_FLAG) != 0) {
        if (s_ex_liberate)
            bypass_pct = s_tuning.liberate_def_bypass_pct;
    } else if ((a->stateFlags & PE_EX_PE_ATTACK_MASK) == 0) {
        if (s_ex_weapon_parity && (int)enemy->defense >= s_tuning.high_def_threshold)
            bypass_pct = s_tuning.class_def_bypass_pct[equipped_class()];
    }

    if (bypass_pct > 0 && enemy->defense > 0) {
        s_def_tx.enemy = enemy;
        s_def_tx.orig_defense = enemy->defense;
        s_def_tx.active = 1;
        enemy->defense = (u16)((enemy->defense * (100 - bypass_pct)) / 100);
    }
    return 0;
}

static int ex_on_enemy_hit_end(void *ctx, void *user)
{
    (void)ctx;
    (void)user;
    restore_defense();
    return 0;
}

static int ex_on_enemy_damage(void *ctx, void *user)
{
    PeHookEnemyDamage *query = (PeHookEnemyDamage *)ctx;
    Combatant *a = g_ActiveActor;
    (void)user;

    if (!s_ex_enabled || !s_ex_liberate || !query || !query->target || !query->damage || *query->damage <= 0)
        return 0;
    if (!a || a != pe_aya_core() || !(a->stateFlags & PE_EX_LIBERATE_FLAG))
        return 0;
    if (!is_ex_regular_target((const BattleEntity *)query->target))
        return 0;

    int scaled = (*query->damage * s_tuning.liberate_damage_pct) / 100;
    if (scaled < *query->damage + 1)
        scaled = *query->damage + 1;
    *query->damage = scaled;
    return 0;
}

void pe_ex_balance_register(const char *mod_id)
{
    s_ex_enabled = 0;
    s_ex_liberate = 1;
    s_ex_weapon_parity = 1;
    s_ex_rewards = 1;
    restore_defense();

    pe_menu_begin(PE_MENU_PAGE);
    pe_menu_page(PE_PAGE_EX_BALANCE, "Opt-in EX Mode & Chrysler high-DEF weapon parity, Liberate scaling, and rewards.", 56);
    pe_menu_register_toggle(PE_PAGE_EX_BALANCE, "Enabled",
        "Opt-in EX/Chrysler regular-enemy balance (Normal mode and all bosses stay vanilla).",
        &s_ex_enabled, NULL);
    pe_menu_register_toggle(PE_PAGE_EX_BALANCE, "EX Liberate scaling",
        "Boost Liberate DEF pierce (40%) and damage (+60%) in EX/Chrysler (Energy Shot unchanged).",
        &s_ex_liberate, NULL);
    pe_menu_register_toggle(PE_PAGE_EX_BALANCE, "EX high-DEF weapon parity",
        "DEF >= 80 bypass in EX/Chrysler for Launcher (35%), Shotgun (30%), and Melee (30%).",
        &s_ex_weapon_parity, NULL);
    pe_menu_register_toggle(PE_PAGE_EX_BALANCE, "EX Chrysler rewards",
        "Raise regular EX/Chrysler Junk cap (12->18) and +1 rare pity step (Normal mode & bosses unchanged).",
        &s_ex_rewards, NULL);

    pe_service_publish("ex_rewards", 1, &s_ex_rewards_api, mod_id);

    /* Run LATE on ENEMY_HIT so we apply after pe_mod_effects's elemental/RoF adjustments
     * and restore cleanly on ENEMY_HIT_END / BATTLE_UPDATE. */
    pe_hook_add(PE_HOOK_BATTLE_UPDATE, ex_on_battle_update, NULL, PE_PRIORITY_EARLY, mod_id);
    pe_hook_add(PE_HOOK_ENEMY_HIT, ex_on_enemy_hit, NULL, PE_PRIORITY_LATE, mod_id);
    pe_hook_add(PE_HOOK_ENEMY_HIT_END, ex_on_enemy_hit_end, NULL, PE_PRIORITY_EARLY, mod_id);
    pe_hook_add(PE_HOOK_ENEMY_DAMAGE, ex_on_enemy_damage, NULL, PE_PRIORITY_NORMAL, mod_id);
}

void pe_ex_balance_shutdown(void)
{
    restore_defense();
}
