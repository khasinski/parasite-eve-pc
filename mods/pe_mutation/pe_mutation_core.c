#include <math.h>
#include <stdio.h>
#include <string.h>

#include "pe_mutation.h"
#include "../pe_better_ai/pe_ai_coordination.h"
#include "../pe_collection/pe_collection_data.h"
#include "pe_game.h"
#include "pe_hooks.h"
#include "pe_mod_host.h"
#include "pe_services.h"
#include "pe1/akao_send.h"
#include "pe1/aya.h"
#include "pe1/battle_ailment.h"
#include "pe1/battle_start.h"
#include "pe1/game_state.h"
#include "pe1/geom_state.h"
#include "pe1/hp_loss_hook.h"
#include "pe1/inventory_state.h"
#include "pe1/player_entity.h"
#include "pe1/render_matrix_slot.h"

/* Data-driven trait catalog. */
static const PeMutTraitConfig s_traits[PE_MUT_TRAIT_COUNT] = {
    [PE_MUT_NONE] = {
        .id = PE_MUT_NONE,
        .name = "None",
        .short_tag = "",
        .r = 0, .g = 0, .b = 0,
    },
    [PE_MUT_VOLATILE_RUPTURE] = {
        .id = PE_MUT_VOLATILE_RUPTURE,
        .name = "Volatile Rupture",
        .short_tag = "VOL",
        .r = 255, .g = 96, .b = 42,
    },
    [PE_MUT_SYNAPTIC_CATALYST] = {
        .id = PE_MUT_SYNAPTIC_CATALYST,
        .name = "Synaptic Catalyst",
        .short_tag = "SYN",
        .r = 90, .g = 225, .b = 255,
    },
    [PE_MUT_CALCIFIED_CARAPACE] = {
        .id = PE_MUT_CALCIFIED_CARAPACE,
        .name = "Calcified Carapace",
        .short_tag = "CAR",
        .r = 240, .g = 224, .b = 160,
    },
    [PE_MUT_NECROTIC_BLOOM] = {
        .id = PE_MUT_NECROTIC_BLOOM,
        .name = "Necrotic Bloom",
        .short_tag = "NEC",
        .r = 115, .g = 235, .b = 95,
    },
    [PE_MUT_MITO_SIPHON] = {
        .id = PE_MUT_MITO_SIPHON,
        .name = "Mitochondrial Siphon",
        .short_tag = "SIP",
        .r = 215, .g = 85, .b = 245,
    },
    [PE_MUT_SYMBIOTIC_SCAVENGER] = {
        .id = PE_MUT_SYMBIOTIC_SCAVENGER,
        .name = "Symbiotic Scavenger",
        .short_tag = "SCV",
        .r = 225, .g = 190, .b = 55,
    },
    [PE_MUT_TWIN_LINK] = {
        .id = PE_MUT_TWIN_LINK,
        .name = "Bio-Resonant Pair",
        .short_tag = "TWN",
        .r = 175, .g = 120, .b = 255,
    },
    [PE_MUT_CRYO_STATIC] = {
        .id = PE_MUT_CRYO_STATIC,
        .name = "Cryo-Static Shell",
        .short_tag = "CRY",
        .r = 135, .g = 225, .b = 255,
    },
    [PE_MUT_HYPER_FRENZY] = {
        .id = PE_MUT_HYPER_FRENZY,
        .name = "Hyper-Metabolic Frenzy",
        .short_tag = "FRZ",
        .r = 240, .g = 55, .b = 85,
    },
};

/* Central, easily adjustable tuning table (fun-first, zero-annoyance values). */
static const PeMutTuning s_tuning = {
    .volatile_pulse_hp_pct = 30,
    .volatile_fuse_far = 25,
    .volatile_fuse_close = 40,
    .volatile_close_dist_u = 320,
    .volatile_blast_radius_u = 260,
    .volatile_chain_radius_u = 340,
    .volatile_aya_hp_pct = 8,
    .volatile_chain_hp_pct = 22,

    .catalyst_disrupt_frames = 45,
    .catalyst_shock_frames = 60,
    .catalyst_shock_speed_pct = 50,

    .carapace_shatter_bonus_pct = 35,
    .carapace_flank_angle = 768,      /* ~67.5 deg side/rear */
    .carapace_shotgun_dist_u = 360,

    .necrotic_hp_pct = 40,
    .necrotic_radius_u = 220,
    .necrotic_exposure_frames = 90,
    .necrotic_aya_hp_pct = 5,

    .siphon_radius_u = 380,
    .siphon_recovery_pct = 75,        /* mild -25% passive PE recovery while inside 380u */
    .siphon_surge_pe_pct = 35,        /* big +35% PE burst on kill */

    .scavenger_radius_u = 500,
    .scavenger_max_stacks = 2,
    .scavenger_power_per_stack = 15,  /* +15% attack power per absorbed packmate */
    .scavenger_bounty_pe_pct = 20,    /* +20% PE burst on killing empowered Scavenger */

    .twin_echo_pct = 20,              /* 20% damage echoes to live twin */
    .twin_grace_frames = 240,         /* generous ~4s double-kill window */
    .twin_berserk_speed_pct = 110,    /* fair +10% speed in Berserk Grief */
    .twin_break_pe_pct = 20,          /* +20% PE burst on clean double-kill */

    .cryo_rapid_hits = 4,
    .cryo_window_frames = 60,
    .cryo_heavy_hp_pct = 25,
    .cryo_shatter_bonus_pct = 20,
    .cryo_chill_frames = 45,
    .cryo_chill_speed_pct = 65,       /* -35% slow during Cryo-Chill */

    .frenzy_dormant_frames = 120,
    .frenzy_overdrive_frames = 90,
    .frenzy_overdrive_speed_pct = 118,/* +18% speed on Rushers/Controllers */
    .frenzy_crash_frames = 60,
    .frenzy_crash_speed_pct = 65,     /* -35% slow on Metabolic Crash */

    .bp_champion = 1,
    .bp_alpha = 2,
    .bp_apex = 3,
    .bp_battle_cap = 2,
    .bp_chrysler_high_cap = 3,
};

/* Authored pilot encounters (Day 2 Central Park + Day 3 NYPD). */
typedef struct PeMutPilotRule {
    int room;
    int slot;
    PeMutTraitId trait;
    PeMutTier tier;
    int min_enemies;
} PeMutPilotRule;

static const PeMutPilotRule s_pilot_rules[] = {
    /* Day 2 Central Park */
    {  59, 0, PE_MUT_VOLATILE_RUPTURE,    PE_MUT_TIER_CHAMPION, 1 }, /* Snakes */
    {  66, 0, PE_MUT_TWIN_LINK,           PE_MUT_TIER_ALPHA,    2 }, /* Red Snakes (Paired) */
    {  78, 0, PE_MUT_MITO_SIPHON,         PE_MUT_TIER_CHAMPION, 1 }, /* Snakes (Split) */
    {  80, 0, PE_MUT_SYMBIOTIC_SCAVENGER, PE_MUT_TIER_CHAMPION, 2 }, /* Bear + Blackbird */
    {  80, 1, PE_MUT_SYNAPTIC_CATALYST,   PE_MUT_TIER_CHAMPION, 2 },
    {  81, 0, PE_MUT_SYNAPTIC_CATALYST,   PE_MUT_TIER_CHAMPION, 2 }, /* Blackbirds */
    {  83, 0, PE_MUT_CALCIFIED_CARAPACE,  PE_MUT_TIER_CHAMPION, 1 }, /* Monkeys */
    {  65, 0, PE_MUT_CALCIFIED_CARAPACE,  PE_MUT_TIER_CHAMPION, 1 }, /* Plants */
    {  85, 0, PE_MUT_CALCIFIED_CARAPACE,  PE_MUT_TIER_CHAMPION, 1 }, /* Plants */
    {  85, 1, PE_MUT_SYNAPTIC_CATALYST,   PE_MUT_TIER_CHAMPION, 2 },
    {  87, 0, PE_MUT_CALCIFIED_CARAPACE,  PE_MUT_TIER_CHAMPION, 1 },

    /* Day 3 NYPD */
    { 104, 0, PE_MUT_MITO_SIPHON,         PE_MUT_TIER_CHAMPION, 1 }, /* Spiders */
    { 107, 0, PE_MUT_TWIN_LINK,           PE_MUT_TIER_ALPHA,    2 }, /* Dogmen (Paired) */
    { 110, 0, PE_MUT_SYMBIOTIC_SCAVENGER, PE_MUT_TIER_CHAMPION, 2 }, /* Yellow Rats */
};

static PeMutBattleState s_battle;

const PeMutTraitConfig *pe_mut_trait_config(PeMutTraitId id)
{
    if ((unsigned)id >= PE_MUT_TRAIT_COUNT)
        return &s_traits[PE_MUT_NONE];
    return &s_traits[id];
}

const PeMutTuning *pe_mut_tuning(void)
{
    return &s_tuning;
}

const PeMutBattleState *pe_mut_state(void)
{
    return &s_battle;
}

static uint32_t mix32(uint32_t x)
{
    x ^= x >> 16;
    x *= 0x7feb352du;
    x ^= x >> 15;
    x *= 0x846ca68bu;
    x ^= x >> 16;
    return x;
}

static int actor_dist_units(const FieldActor *a, const FieldActor *b)
{
    if (!a || !b)
        return 999999;
    const double dx = ((double)a->pos_x - b->pos_x) / 65536.0;
    const double dz = ((double)a->pos_z - b->pos_z) / 65536.0;
    return (int)sqrt(dx * dx + dz * dz);
}

static int point_dist_units(int fx, int fz, const FieldActor *b)
{
    if (!b)
        return 999999;
    const double dx = ((double)fx - b->pos_x) / 65536.0;
    const double dz = ((double)fz - b->pos_z) / 65536.0;
    return (int)sqrt(dx * dx + dz * dz);
}

static PeAiWeaponClass equipped_weapon_class(void)
{
    const ItemDataRecord *weapon = pe_equipped(0);
    if (!weapon)
        return PE_AI_WEAPON_HANDGUN;
    const unsigned id = weapon->itemId;
    if (weapon->kind == 8 || (id >= 0x3Fu && id <= 0x43u))
        return PE_AI_WEAPON_MELEE;
    if (id >= 0x68u && id <= 0x6Eu)
        return PE_AI_WEAPON_SHOTGUN;
    if (id == 0x62u || id == 0x67u || (id >= 0x6Fu && id <= 0x78u))
        return PE_AI_WEAPON_SMG;
    if (id == 0x65u || (id >= 0x79u && id <= 0x82u))
        return PE_AI_WEAPON_RIFLE;
    if (weapon->kind == 6 || weapon->kind == 7 || (id >= 0x83u && id <= 0x92u))
        return PE_AI_WEAPON_LAUNCHER;
    return PE_AI_WEAPON_HANDGUN;
}

static int equipped_weapon_has_mod(unsigned mod_id)
{
    const ItemDataRecord *weapon = pe_equipped(0);
    if (!weapon)
        return 0;
    const unsigned count = weapon->tailCount < 10u ? weapon->tailCount : 10u;
    for (unsigned i = 0; i < count; ++i) {
        if ((weapon->tailData[i] & 31u) == mod_id)
            return 1;
    }
    return 0;
}

static int regular_enemy_info(const FieldActor *actor, int *out_species)
{
    if (!actor)
        return -1;
    const BattleEntity *entity = (const BattleEntity *)actor;
    int room = pe_room_number();
    unsigned model = entity->modelIndex;
    for (int i = 0; i < PE_MUT_MAX_SLOTS; ++i) {
        const BattleEnemySlot *slot = &g_BattleEnemySlots[i];
        if (!slot->active || (const void *)actor->state != &slot->combatant)
            continue;
        const PeEnemyHomeApi *moved = (const PeEnemyHomeApi *)pe_service_get("enemy_home", 1);
        if (moved) moved->home(room, actor->type_id, &room, &model);
        for (unsigned j = 0; j < PE_CREATURE_KEYS; ++j) {
            const PeCreatureKey *key = &g_pe_creature_keys[j];
            if (key->map != room || key->actor != model)
                continue;
            if (g_pe_creatures[key->creature].boss)
                return -1;
            if (out_species)
                *out_species = (int)key->creature;
            return i;
        }
        return -1;
    }
    return -1;
}

static int regular_enemy_slot_for_actor(const FieldActor *actor)
{
    return regular_enemy_info(actor, NULL);
}

const FieldActor *pe_mut_find_actor_for_slot(int slot_index)
{
    if (slot_index < 0 || slot_index >= PE_MUT_MAX_SLOTS)
        return NULL;
    const BattleEnemySlot *slot = &g_BattleEnemySlots[slot_index];
    if (!slot->active)
        return NULL;
    for (const FieldActor *actor = g_FieldActorListHead; actor; actor = actor->next) {
        if ((const void *)actor->state == &slot->combatant)
            return actor;
    }
    return NULL;
}

int pe_mut_project_world_point(int fixed_x, int fixed_y, int fixed_z, double *out_sx, double *out_sy)
{
    const GteMatrix *view = g_ViewMatrixSlot.value;
    const s32 *proj = g_GeomScroll.state.position.projectionDistance;
    if (!view || !proj || *proj <= 0)
        return 0;
    const double wx = (double)(fixed_x >> 16);
    const double wy = (double)(fixed_y >> 16);
    const double wz = (double)(fixed_z >> 16);
    const double vx = (view->m[0][0] * wx + view->m[0][1] * wy + view->m[0][2] * wz) / 4096.0 + view->t[0];
    const double vy = (view->m[1][0] * wx + view->m[1][1] * wy + view->m[1][2] * wz) / 4096.0 + view->t[1];
    const double vz = (view->m[2][0] * wx + view->m[2][1] * wy + view->m[2][2] * wz) / 4096.0 + view->t[2];
    if (vz <= 64.0)
        return 0;
    const int has_offset = g_GeomScroll.state.position.screenOffsetX != 0 ||
                           g_GeomScroll.state.position.screenOffsetY != 0;
    const double ofx = has_offset ? (double)(s16)g_GeomScroll.state.position.screenOffsetX : 160.0;
    const double ofy = has_offset ? (double)(s16)g_GeomScroll.state.position.screenOffsetY : 112.0;
    const double h = (double)(*proj);
    *out_sx = (vx * h) / vz + ofx;
    *out_sy = (vy * h) / vz + ofy;
    return 1;
}

void pe_mut_play_sfx(PeMutSfx sfx)
{
    if (g_pe_mut_sfx_mode == PE_MUT_SFX_MODE_OFF)
        return;
    if (sfx == PE_MUT_SFX_WINDUP && g_pe_mut_sfx_mode != PE_MUT_SFX_MODE_ALL)
        return;
    void *table = g_GameState.sound_table_handles[0];
    if (!table)
        return;
    int cmd = 0x44C;
    switch (sfx) {
    case PE_MUT_SFX_WINDUP:  cmd = 0x454; break; /* native battle alert pulse */
    case PE_MUT_SFX_RELEASE: cmd = 0x44F; break; /* deep warning/impact thud */
    case PE_MUT_SFX_SHATTER: cmd = 0x44C; break; /* crisp confirm/shatter chime */
    case PE_MUT_SFX_SURGE:   cmd = 0x44D; break; /* resonant PE surge chime */
    }
    Akao_SendTableCommand(table, cmd, 0x100, 0x80, 0x7F);
}

static void restore_aya_pe_pct(int pct, const char *reason, const char *toast_msg)
{
    Combatant *aya = pe_aya_core();
    if (!aya || aya->maxPe <= 0 || pct <= 0)
        return;
    int gain = (int)(((int64_t)aya->maxPe * pct) / 100);
    if (gain < 1)
        gain = 1;
    int next_pe = aya->currentPe + gain;
    if (next_pe > aya->maxPe)
        next_pe = aya->maxPe;
    aya->currentPe = next_pe;
    pe_mut_play_sfx(PE_MUT_SFX_SURGE);
    pe_log("mutation", "pe_restore reason=%s pct=%d pe=%d/%d",
           reason, pct, aya->currentPe, aya->maxPe);
    if (toast_msg)
        pe_toast(toast_msg);
}

void pe_mut_reset_battle(void)
{
    memset(&s_battle, 0, sizeof s_battle);
    s_battle.bp_cap = s_tuning.bp_battle_cap;
    s_battle.cast_active_slot = -1;
    for (int i = 0; i < PE_MUT_MAX_SLOTS; ++i) {
        s_battle.slots[i].twin_partner = -1;
        s_battle.slots[i].cast.ally_slot = -1;
    }
    pe_mut_codex_reset_battle();
    pe_ai_set_intensity_boost(0);
}

void pe_mut_assign_slot(int slot_idx, PeMutTraitId trait, PeMutTraitId secondary, PeMutTier tier)
{
    if (slot_idx < 0 || slot_idx >= PE_MUT_MAX_SLOTS || trait == PE_MUT_NONE)
        return;
    PeMutSlotState *st = &s_battle.slots[slot_idx];
    if (st->assigned)
        return;
    st->trait = trait;
    st->secondary_trait = secondary;
    st->tier = tier;
    st->assigned = 1;
    st->was_alive = g_BattleEnemySlots[slot_idx].combatant.hpAlive > 0;
    st->twin_partner = -1;
    if (pe_mut_slot_has_trait(st, PE_MUT_HYPER_FRENZY)) {
        st->frenzy_timer = s_tuning.frenzy_dormant_frames / 2; /* first overdrive sooner */
        st->frenzy_overdrive = 0;
    }
    s_battle.mutated_count++;
    pe_mut_codex_record_trait(trait);
    if (secondary != PE_MUT_NONE)
        pe_mut_codex_record_trait(secondary);
    if (secondary != PE_MUT_NONE) {
        pe_log("mutation", "assign room=%d slot=%d trait=%s+%s tier=%d",
               s_battle.room, slot_idx,
               pe_mut_trait_config(trait)->name,
               pe_mut_trait_config(secondary)->name, (int)tier);
    } else {
        pe_log("mutation", "assign room=%d slot=%d trait=%s tier=%d",
               s_battle.room, slot_idx, pe_mut_trait_config(trait)->name, (int)tier);
    }
}

void pe_mut_assign_twins(int slot_a, int slot_b)
{
    if (slot_a < 0 || slot_b < 0 || slot_a == slot_b ||
        slot_a >= PE_MUT_MAX_SLOTS || slot_b >= PE_MUT_MAX_SLOTS)
        return;
    if (s_battle.slots[slot_a].assigned || s_battle.slots[slot_b].assigned)
        return;
    pe_mut_assign_slot(slot_a, PE_MUT_TWIN_LINK, PE_MUT_NONE, PE_MUT_TIER_ALPHA);
    pe_mut_assign_slot(slot_b, PE_MUT_TWIN_LINK, PE_MUT_NONE, PE_MUT_TIER_ALPHA);
    s_battle.slots[slot_a].twin_partner = slot_b;
    s_battle.slots[slot_b].twin_partner = slot_a;
}

static void assign_battle_mutations(int room, int is_ex)
{
    int eligible[PE_MUT_MAX_SLOTS];
    int eligible_species[PE_MUT_MAX_SLOTS];
    int eligible_count = 0;
    int is_chrysler = 0;
    int max_enemy_hp = 0;

    for (int i = 0; i < PE_MUT_MAX_SLOTS; ++i) {
        const BattleEnemySlot *slot = &g_BattleEnemySlots[i];
        const int alive = slot->active && slot->combatant.hpAlive > 0;
        s_battle.tracked_alive[i] = alive;
        if (!alive)
            continue;
        const FieldActor *actor = pe_mut_find_actor_for_slot(i);
        int species = -1;
        if (!actor || regular_enemy_info(actor, &species) != i)
            continue;
        eligible[eligible_count] = i;
        eligible_species[eligible_count] = species;
        eligible_count++;
        if (species >= 0 && (unsigned)species < PE_CREATURES && g_pe_creatures[species].ex)
            is_chrysler = 1;
        const int hp = slot->combatant.maxHp > 0 ? slot->combatant.maxHp : slot->combatant.hpAlive;
        if (hp > max_enemy_hp)
            max_enemy_hp = hp;
    }

    if (eligible_count == 0)
        return;

    s_battle.active = 1;
    s_battle.room = room;
    s_battle.is_chrysler = is_chrysler;
    s_battle.bp_cap = s_tuning.bp_battle_cap;
    s_battle.seed = mix32((uint32_t)room * 2654435761u ^ (uint32_t)eligible_count * 1013904223u);

    /* EX Mode Auto / EX + Chrysler Focus delegate to the EX Director. */
    if (is_ex && (g_pe_mut_scope == PE_MUT_SCOPE_EX_AUTO || g_pe_mut_scope == PE_MUT_SCOPE_EX_CHRYSLER)) {
        pe_mut_ex_assign_encounter(&s_battle, room, eligible, eligible_species,
                                   eligible_count, is_chrysler, max_enemy_hp);
        return;
    }

    /* Pilot mode / All Regular Fights: first check authored pilot rules. */
    int matched_pilot = 0;
    for (unsigned r = 0; r < sizeof s_pilot_rules / sizeof s_pilot_rules[0]; ++r) {
        const PeMutPilotRule *rule = &s_pilot_rules[r];
        if (rule->room != room || eligible_count < rule->min_enemies)
            continue;
        if (rule->trait == PE_MUT_TWIN_LINK && eligible_count >= 2) {
            const int a = eligible[rule->slot < eligible_count ? rule->slot : 0];
            const int b = eligible[(rule->slot + 1) % eligible_count];
            pe_mut_assign_twins(a, b);
            matched_pilot = 1;
        } else if (rule->slot < eligible_count) {
            pe_mut_assign_slot(eligible[rule->slot], rule->trait, PE_MUT_NONE, rule->tier);
            matched_pilot = 1;
        }
    }

    if (matched_pilot || g_pe_mut_scope == PE_MUT_SCOPE_PILOT)
        return;

    /* All Regular Fights fallback: deterministically pick a pack-appropriate mutation. */
    const int pick_idx = (int)(s_battle.seed % (uint32_t)eligible_count);
    PeMutTraitId pool[9];
    int pool_n = 0;
    pool[pool_n++] = PE_MUT_VOLATILE_RUPTURE;
    pool[pool_n++] = PE_MUT_CALCIFIED_CARAPACE;
    pool[pool_n++] = PE_MUT_MITO_SIPHON;
    pool[pool_n++] = PE_MUT_CRYO_STATIC;
    pool[pool_n++] = PE_MUT_NECROTIC_BLOOM;
    if (pe_mut_ex_is_frenzy_eligible(eligible_species[pick_idx]))
        pool[pool_n++] = PE_MUT_HYPER_FRENZY;
    if (eligible_count >= 2) {
        pool[pool_n++] = PE_MUT_SYNAPTIC_CATALYST;
        pool[pool_n++] = PE_MUT_SYMBIOTIC_SCAVENGER;
        pool[pool_n++] = PE_MUT_TWIN_LINK;
    }

    const PeMutTraitId trait = pool[mix32(s_battle.seed ^ 0xA5A5u) % (uint32_t)pool_n];
    if (trait == PE_MUT_TWIN_LINK && eligible_count >= 2) {
        pe_mut_assign_twins(eligible[pick_idx], eligible[(pick_idx + 1) % eligible_count]);
    } else {
        pe_mut_assign_slot(eligible[pick_idx], trait, PE_MUT_NONE, PE_MUT_TIER_CHAMPION);
    }
}

void pe_mut_apply_aya_damage(int pct_max_hp, const char *reason)
{
    Combatant *aya = pe_aya_core();
    if (!aya || aya->curHP == 0 || aya->maxHP == 0)
        return;

    if (aya->stateFlags & AYA_BARRIER) {
        aya->stateFlags &= ~AYA_BARRIER;
        pe_log("mutation", "barrier_absorb reason=%s", reason);
        return;
    }

    int loss = ((int)aya->maxHP * pct_max_hp) / 100;
    if (loss < 1)
        loss = 1;
    loss = Pe_FilterCombatHpLoss(g_PlayerEntity, (int)aya->curHP, loss, 3u);
    if (loss <= 0)
        return;

    if ((int)aya->curHP - loss < 1)
        aya->curHP = 1;
    else
        aya->curHP = (u16)((int)aya->curHP - loss);
    aya->hpMirror = aya->curHP;
    pe_log("mutation", "aya_damage reason=%s loss=%d hp=%u", reason, loss, (unsigned)aya->curHP);
}

static void arm_volatile_fuse(int slot_idx, const FieldActor *actor)
{
    PeMutSlotState *st = &s_battle.slots[slot_idx];
    if (st->volatile_armed)
        return;
    st->volatile_armed = 1;
    if (actor) {
        st->volatile_x = actor->pos_x;
        st->volatile_y = actor->pos_y;
        st->volatile_z = actor->pos_z;
    }
    const int dist = actor ? actor_dist_units(actor, g_PlayerEntity) : 9999;
    const PeAiWeaponClass wc = equipped_weapon_class();
    const int needs_extended_fuse =
        dist <= s_tuning.volatile_close_dist_u ||
        wc == PE_AI_WEAPON_MELEE ||
        wc == PE_AI_WEAPON_SHOTGUN;
    st->volatile_max_fuse = needs_extended_fuse ? s_tuning.volatile_fuse_close
                                                : s_tuning.volatile_fuse_far;
    st->volatile_fuse = st->volatile_max_fuse;
    st->flash_frames = 12;
    st->flash_r = 255; st->flash_g = 120; st->flash_b = 40;
    pe_log("mutation", "volatile_arm room=%d slot=%d fuse=%d dist=%d",
           s_battle.room, slot_idx, st->volatile_fuse, dist);
}

static void detonate_volatile(int slot_idx)
{
    PeMutSlotState *st = &s_battle.slots[slot_idx];
    st->volatile_armed = 0;
    st->flash_frames = 18;
    st->flash_r = 255; st->flash_g = 220; st->flash_b = 140;
    pe_mut_play_sfx(PE_MUT_SFX_RELEASE);

    const int aya_dist = point_dist_units(st->volatile_x, st->volatile_z, g_PlayerEntity);
    if (aya_dist <= s_tuning.volatile_blast_radius_u)
        pe_mut_apply_aya_damage(s_tuning.volatile_aya_hp_pct, "volatile_rupture");

    int chain_hits = 0;
    for (int i = 0; i < PE_MUT_MAX_SLOTS; ++i) {
        if (i == slot_idx)
            continue;
        BattleEnemySlot *other = &g_BattleEnemySlots[i];
        if (!other->active || other->combatant.hpAlive <= 0)
            continue;
        const FieldActor *other_actor = pe_mut_find_actor_for_slot(i);
        if (!other_actor)
            continue;
        const int dist = point_dist_units(st->volatile_x, st->volatile_z, other_actor);
        if (dist > s_tuning.volatile_chain_radius_u)
            continue;

        const int ref_hp = other->combatant.maxHp > 0 ? other->combatant.maxHp
                                                      : other->combatant.hpAlive;
        int dmg = (ref_hp * s_tuning.volatile_chain_hp_pct) / 100;
        if (dmg < 8)
            dmg = 8;
        if (other->combatant.hpAlive - dmg < 1)
            other->combatant.hpAlive = 1;
        else
            other->combatant.hpAlive -= dmg;

        s_battle.slots[i].flash_frames = 14;
        s_battle.slots[i].flash_r = 255;
        s_battle.slots[i].flash_g = 140;
        s_battle.slots[i].flash_b = 60;
        chain_hits++;
        pe_log("mutation", "volatile_chain src=%d dst=%d dmg=%d hp_left=%d",
               slot_idx, i, dmg, other->combatant.hpAlive);
    }

    pe_log("mutation", "volatile_detonate room=%d slot=%d aya_dist=%d chain_hits=%d",
           s_battle.room, slot_idx, aya_dist, chain_hits);
}

static void trigger_cellular_shock(int dead_catalyst_slot)
{
    int shocked = 0;
    for (int i = 0; i < PE_MUT_MAX_SLOTS; ++i) {
        if (i == dead_catalyst_slot)
            continue;
        const BattleEnemySlot *other = &g_BattleEnemySlots[i];
        if (!other->active || other->combatant.hpAlive <= 0)
            continue;
        s_battle.slots[i].shock_frames = s_tuning.catalyst_shock_frames;
        s_battle.slots[i].flash_frames = 18;
        s_battle.slots[i].flash_r = 120;
        s_battle.slots[i].flash_g = 220;
        s_battle.slots[i].flash_b = 255;
        shocked++;
    }
    if (shocked > 0) {
        pe_log("mutation", "cellular_shock room=%d src=%d affected=%d frames=%d",
               s_battle.room, dead_catalyst_slot, shocked, s_tuning.catalyst_shock_frames);
        pe_toast("Cellular Shock! Pack slowed.");
    }
}

static void notify_scavengers_of_death(int dead_slot)
{
    const FieldActor *dead_actor = pe_mut_find_actor_for_slot(dead_slot);
    for (int i = 0; i < PE_MUT_MAX_SLOTS; ++i) {
        if (i == dead_slot)
            continue;
        PeMutSlotState *st = &s_battle.slots[i];
        if (!pe_mut_slot_has_trait(st, PE_MUT_SYMBIOTIC_SCAVENGER))
            continue;
        if (!g_BattleEnemySlots[i].active || g_BattleEnemySlots[i].combatant.hpAlive <= 0)
            continue;
        if (st->scavenger_stacks >= s_tuning.scavenger_max_stacks)
            continue;
        const FieldActor *scav_actor = pe_mut_find_actor_for_slot(i);
        if (dead_actor && scav_actor &&
            actor_dist_units(dead_actor, scav_actor) > s_tuning.scavenger_radius_u)
            continue;

        st->scavenger_stacks++;
        if (st->tier < PE_MUT_TIER_ALPHA)
            st->tier = PE_MUT_TIER_ALPHA;
        st->flash_frames = 24;
        st->flash_r = 255; st->flash_g = 220; st->flash_b = 60;
        pe_log("mutation", "scavenger_overcharge room=%d slot=%d from=%d stacks=%d",
               s_battle.room, i, dead_slot, st->scavenger_stacks);
        pe_toast("Scavenger empowered! (+Bounty)");
    }
}

int pe_mut_on_battle_update(void *context, void *user)
{
    (void)context;
    (void)user;

    const int is_ex = g_AyaSaveState.new_game_count > 0;
    const int playthrough_allowed =
        g_pe_mut_playthrough == PE_MUT_PLAYTHROUGH_BOTH ||
        g_pe_mut_playthrough == (is_ex ? PE_MUT_PLAYTHROUGH_EX : PE_MUT_PLAYTHROUGH_NORMAL);
    if (!g_pe_mut_enabled || !playthrough_allowed) {
        if (s_battle.active)
            pe_mut_reset_battle();
        return 0;
    }

    const int room = pe_room_number();
    if (g_BattleFrameCounter == 0 || (s_battle.active && s_battle.room != room))
        pe_mut_reset_battle();

    if (!s_battle.active && g_BattleFrameCounter >= 1)
        assign_battle_mutations(room, is_ex);

    if (!s_battle.active)
        return 0;

    /* Pause-safe clock: freeze timers while in command/aim/pause menus. */
    if (g_BattleModeState != 0)
        return 0;

    pe_mut_codex_reset_battle();

    int any_catalyst_live = 0;
    int any_siphon_draining = 0;
    int any_twin_berserk = 0;

    for (int i = 0; i < PE_MUT_MAX_SLOTS; ++i) {
        PeMutSlotState *st = &s_battle.slots[i];
        const BattleEnemySlot *slot = &g_BattleEnemySlots[i];
        const int alive = slot->active && slot->combatant.hpAlive > 0;
        const FieldActor *actor = alive ? pe_mut_find_actor_for_slot(i) : NULL;

        if (st->flash_frames > 0)
            st->flash_frames--;
        if (st->link_disrupt_frames > 0)
            st->link_disrupt_frames--;
        if (st->shock_frames > 0)
            st->shock_frames--;
        if (st->cryo_chill_frames > 0)
            st->cryo_chill_frames--;
        if (st->cryo_window_timer > 0) {
            st->cryo_window_timer--;
            if (st->cryo_window_timer == 0)
                st->cryo_hits = 0;
        }
        if (st->frenzy_crash_frames > 0)
            st->frenzy_crash_frames--;

        /* Detect ANY enemy death for Symbiotic Scavenger. */
        if (s_battle.tracked_alive[i] && !alive) {
            s_battle.tracked_alive[i] = 0;
            notify_scavengers_of_death(i);
        } else if (alive) {
            s_battle.tracked_alive[i] = 1;
        }

        /* Track live -> dead transitions for mutated enemies. */
        if (st->assigned && st->was_alive && !alive) {
            st->was_alive = 0;
            st->defeated = 1;

            if (pe_mut_slot_has_trait(st, PE_MUT_VOLATILE_RUPTURE) && !st->volatile_armed)
                arm_volatile_fuse(i, pe_mut_find_actor_for_slot(i));
            if (pe_mut_slot_has_trait(st, PE_MUT_SYNAPTIC_CATALYST))
                trigger_cellular_shock(i);
            if (pe_mut_slot_has_trait(st, PE_MUT_MITO_SIPHON))
                restore_aya_pe_pct(s_tuning.siphon_surge_pe_pct, "mito_siphon_kill",
                                   "Bio-Surge! +PE");
            if (pe_mut_slot_has_trait(st, PE_MUT_SYMBIOTIC_SCAVENGER) && st->scavenger_stacks > 0)
                restore_aya_pe_pct(s_tuning.scavenger_bounty_pe_pct, "scavenger_bounty",
                                   "Scavenger Bounty! +PE");
            if (pe_mut_slot_has_trait(st, PE_MUT_TWIN_LINK)) {
                const int p = st->twin_partner;
                if (st->twin_grace_frames > 0) {
                    st->twin_grace_frames = 0;
                    pe_log("mutation", "twin_resonance_broken room=%d slot=%d", s_battle.room, i);
                    restore_aya_pe_pct(s_tuning.twin_break_pe_pct, "twin_resonance_broken",
                                       "Resonance Broken! +PE");
                } else if (p >= 0 && p < PE_MUT_MAX_SLOTS &&
                           g_BattleEnemySlots[p].active &&
                           g_BattleEnemySlots[p].combatant.hpAlive > 0) {
                    s_battle.slots[p].twin_grace_frames = s_tuning.twin_grace_frames;
                    s_battle.slots[p].flash_frames = 18;
                    s_battle.slots[p].flash_r = 210;
                    s_battle.slots[p].flash_g = 120;
                    s_battle.slots[p].flash_b = 255;
                    pe_log("mutation", "twin_grace_start room=%d dead=%d live=%d frames=%d",
                           s_battle.room, i, p, s_tuning.twin_grace_frames);
                }
            }
        } else if (st->assigned && alive) {
            st->was_alive = 1;
            if (actor) {
                st->volatile_x = actor->pos_x;
                st->volatile_y = actor->pos_y;
                st->volatile_z = actor->pos_z;
            }
        }

        /* Tick Volatile Rupture death-swell fuse. */
        if (st->volatile_armed) {
            if (st->volatile_fuse > 0)
                st->volatile_fuse--;
            if (st->volatile_fuse <= 0)
                detonate_volatile(i);
        }

        /* Tick Hyper-Metabolic Frenzy Dormant <-> Overdrive cycle. */
        if (alive && pe_mut_slot_has_trait(st, PE_MUT_HYPER_FRENZY) && st->frenzy_crash_frames == 0) {
            if (st->frenzy_timer > 0) {
                st->frenzy_timer--;
            } else {
                st->frenzy_overdrive = !st->frenzy_overdrive;
                st->frenzy_crashed_cycle = 0;
                st->frenzy_timer = st->frenzy_overdrive ? s_tuning.frenzy_overdrive_frames
                                                        : s_tuning.frenzy_dormant_frames;
                if (st->frenzy_overdrive) {
                    st->flash_frames = 12;
                    st->flash_r = 255; st->flash_g = 75; st->flash_b = 110;
                    pe_log("mutation", "frenzy_overdrive room=%d slot=%d", s_battle.room, i);
                }
            }
        }

        /* Tick Twin-Link grace countdown -> Berserk Grief if expired. */
        if (alive && pe_mut_slot_has_trait(st, PE_MUT_TWIN_LINK)) {
            if (st->twin_grace_frames > 0) {
                st->twin_grace_frames--;
                if (st->twin_grace_frames == 0 && !st->twin_berserk) {
                    st->twin_berserk = 1;
                    st->flash_frames = 24;
                    st->flash_r = 255; st->flash_g = 90; st->flash_b = 210;
                    pe_log("mutation", "twin_berserk room=%d slot=%d", s_battle.room, i);
                    pe_toast("Twin Berserk!");
                }
            }
            if (st->twin_berserk)
                any_twin_berserk = 1;
        }

        /* Track active Synaptic Catalyst link. */
        if (alive && pe_mut_slot_has_trait(st, PE_MUT_SYNAPTIC_CATALYST) &&
            st->link_disrupt_frames == 0) {
            any_catalyst_live = 1;
        }

        /* Track active Mitochondrial Siphon drain range. */
        if (alive && actor && pe_mut_slot_has_trait(st, PE_MUT_MITO_SIPHON)) {
            if (actor_dist_units(actor, g_PlayerEntity) <= s_tuning.siphon_radius_u)
                any_siphon_draining = 1;
        }

        /* Tick Necrotic Bloom proximity exposure below HP threshold. */
        if (alive && actor && pe_mut_slot_has_trait(st, PE_MUT_NECROTIC_BLOOM)) {
            const int max_hp = slot->combatant.maxHp > 0 ? slot->combatant.maxHp : 1;
            const int hp_pct = (slot->combatant.hpAlive * 100) / max_hp;
            if (hp_pct <= s_tuning.necrotic_hp_pct &&
                actor_dist_units(actor, g_PlayerEntity) <= s_tuning.necrotic_radius_u) {
                st->necrotic_exposure++;
                if (st->necrotic_exposure >= s_tuning.necrotic_exposure_frames) {
                    st->necrotic_exposure = 0;
                    pe_mut_apply_aya_damage(s_tuning.necrotic_aya_hp_pct, "necrotic_bloom");
                }
            } else if (st->necrotic_exposure > 0) {
                st->necrotic_exposure--;
            }
        }
    }

    s_battle.catalyst_active = any_catalyst_live;
    s_battle.siphon_draining = any_siphon_draining;
    s_battle.twin_berserk_active = any_twin_berserk;
    pe_ai_set_intensity_boost((any_catalyst_live || any_twin_berserk) ? 1 : 0);

    pe_mut_casts_update(&s_battle);
    return 0;
}

int pe_mut_on_enemy_damage(void *context, void *user)
{
    (void)user;
    if (!g_pe_mut_enabled || !s_battle.active)
        return 0;

    PeHookEnemyDamage *query = (PeHookEnemyDamage *)context;
    if (!query || !query->target || !query->damage || *query->damage <= 0)
        return 0;

    const FieldActor *actor = (const FieldActor *)query->target;
    const int slot_idx = regular_enemy_slot_for_actor(actor);
    if (slot_idx < 0 || slot_idx >= PE_MUT_MAX_SLOTS)
        return 0;

    PeMutSlotState *st = &s_battle.slots[slot_idx];
    const BattleEnemySlot *slot = &g_BattleEnemySlots[slot_idx];
    const PeAiWeaponClass wc = equipped_weapon_class();
    const int is_burst_or_aoe =
        wc == PE_AI_WEAPON_SHOTGUN ||
        wc == PE_AI_WEAPON_LAUNCHER ||
        wc == PE_AI_WEAPON_MELEE ||
        equipped_weapon_has_mod(0x07u) ||
        equipped_weapon_has_mod(0x08u);

    /* Calcified Carapace: front hits stay 100% vanilla; flank/rear, point-blank
     * Shotgun, Launcher, or Acid/Heat round shatters for +35% once. */
    if (pe_mut_slot_has_trait(st, PE_MUT_CALCIFIED_CARAPACE) && !st->shattered && query->ordinary) {
        int shatter = 0;
        const char *via = NULL;

        if (g_PlayerEntity) {
            int angle = Battle_CalcRelativeAngle(D_8009D254, (BattleEntity *)query->target) & 0xFFF;
            if (angle > 2048)
                angle = 4096 - angle;
            if (angle >= s_tuning.carapace_flank_angle) {
                shatter = 1;
                via = "flank";
            }
        }
        if (!shatter && wc == PE_AI_WEAPON_SHOTGUN &&
            actor_dist_units(actor, g_PlayerEntity) <= s_tuning.carapace_shotgun_dist_u) {
            shatter = 1;
            via = "shotgun_close";
        }
        if (!shatter && wc == PE_AI_WEAPON_LAUNCHER) {
            shatter = 1;
            via = "launcher";
        }
        if (!shatter && (equipped_weapon_has_mod(0x09u) || equipped_weapon_has_mod(0x0Cu))) {
            shatter = 1;
            via = "elemental";
        }

        if (shatter) {
            int bonus = (*query->damage * s_tuning.carapace_shatter_bonus_pct) / 100;
            if (bonus < 1)
                bonus = 1;
            *query->damage += bonus;
            st->shattered = 1;
            st->flash_frames = 24;
            st->flash_r = 255; st->flash_g = 245; st->flash_b = 180;
            pe_mut_play_sfx(PE_MUT_SFX_SHATTER);
            pe_log("mutation", "carapace_shatter room=%d slot=%d via=%s bonus=%d total=%d",
                   s_battle.room, slot_idx, via, bonus, *query->damage);
            pe_toast("Carapace shattered! (+35%)");
        }
    }

    /* Cryo-Static Shell: 4 rapid hits within 60f OR 1 heavy hit >= 25% max HP
     * shatters once for +20% bonus damage + 45f Cryo-Chill (-35% slow). */
    if (pe_mut_slot_has_trait(st, PE_MUT_CRYO_STATIC) && !st->cryo_shattered) {
        const int ref_hp = slot->combatant.maxHp > 0 ? slot->combatant.maxHp
                                                     : slot->combatant.hpAlive;
        const int heavy_hit = ref_hp > 0 && (*query->damage * 100) >= (ref_hp * s_tuning.cryo_heavy_hp_pct);
        st->cryo_hits++;
        st->cryo_window_timer = s_tuning.cryo_window_frames;
        if (heavy_hit || st->cryo_hits >= s_tuning.cryo_rapid_hits) {
            int bonus = (*query->damage * s_tuning.cryo_shatter_bonus_pct) / 100;
            if (bonus < 1)
                bonus = 1;
            *query->damage += bonus;
            st->cryo_shattered = 1;
            st->cryo_chill_frames = s_tuning.cryo_chill_frames;
            st->flash_frames = 24;
            st->flash_r = 175; st->flash_g = 240; st->flash_b = 255;
            pe_log("mutation", "cryo_shatter room=%d slot=%d via=%s bonus=%d total=%d",
                   s_battle.room, slot_idx, heavy_hit ? "heavy" : "rapid", bonus, *query->damage);
            pe_toast("Cryo Shatter! (+20% & Slow)");
        }
    }

    /* Hyper-Metabolic Frenzy: any hit during Overdrive triggers Metabolic Crash
     * (cancels Overdrive + 60f slow, once per Overdrive cycle). */
    if (pe_mut_slot_has_trait(st, PE_MUT_HYPER_FRENZY) && st->frenzy_overdrive &&
        !st->frenzy_crashed_cycle) {
        st->frenzy_overdrive = 0;
        st->frenzy_crashed_cycle = 1;
        st->frenzy_timer = s_tuning.frenzy_dormant_frames;
        st->frenzy_crash_frames = s_tuning.frenzy_crash_frames;
        st->flash_frames = 22;
        st->flash_r = 255; st->flash_g = 170; st->flash_b = 180;
        pe_log("mutation", "metabolic_crash room=%d slot=%d frames=%d",
               s_battle.room, slot_idx, st->frenzy_crash_frames);
        pe_toast("Metabolic Crash! Slowed.");
    }

    /* Bio-Resonant Pair: while both twins are alive, 20% of damage echoes to partner. */
    if (pe_mut_slot_has_trait(st, PE_MUT_TWIN_LINK) &&
        st->twin_partner >= 0 && st->twin_partner < PE_MUT_MAX_SLOTS) {
        BattleEnemySlot *partner = &g_BattleEnemySlots[st->twin_partner];
        if (partner->active && partner->combatant.hpAlive > 1) {
            int echo = (*query->damage * s_tuning.twin_echo_pct) / 100;
            if (echo < 1)
                echo = 1;
            if (partner->combatant.hpAlive - echo < 1)
                partner->combatant.hpAlive = 1;
            else
                partner->combatant.hpAlive -= echo;
            s_battle.slots[st->twin_partner].flash_frames = 10;
            s_battle.slots[st->twin_partner].flash_r = 195;
            s_battle.slots[st->twin_partner].flash_g = 140;
            s_battle.slots[st->twin_partner].flash_b = 255;
            pe_log("mutation", "twin_echo room=%d src=%d dst=%d echo=%d hp_left=%d",
                   s_battle.room, slot_idx, st->twin_partner, echo, partner->combatant.hpAlive);
        }
    }

    /* Synaptic Catalyst weapon parity: Burst/AoE/Club hits on packmates disrupt link. */
    if (is_burst_or_aoe) {
        for (int i = 0; i < PE_MUT_MAX_SLOTS; ++i) {
            if (i == slot_idx)
                continue;
            PeMutSlotState *cat = &s_battle.slots[i];
            if (pe_mut_slot_has_trait(cat, PE_MUT_SYNAPTIC_CATALYST) &&
                g_BattleEnemySlots[i].active && g_BattleEnemySlots[i].combatant.hpAlive > 0) {
                cat->link_disrupt_frames = s_tuning.catalyst_disrupt_frames;
                pe_log("mutation", "catalyst_disrupt room=%d cat_slot=%d hit_slot=%d frames=%d",
                       s_battle.room, i, slot_idx, cat->link_disrupt_frames);
            }
        }
    }

    /* Active enemy cast interactions: Resonant Guard ward, Fracture consume, Windup interrupt. */
    pe_mut_casts_on_enemy_damage(&s_battle, slot_idx, query->damage, query->ordinary);

    /* Volatile Rupture: arm the death-swell fuse immediately on lethal hit. */
    if (pe_mut_slot_has_trait(st, PE_MUT_VOLATILE_RUPTURE) && !st->volatile_armed &&
        *query->damage >= slot->combatant.hpAlive) {
        arm_volatile_fuse(slot_idx, actor);
    }

    return 0;
}

int pe_mut_on_actor_step(void *context, void *user)
{
    (void)user;
    if (!g_pe_mut_enabled || !s_battle.active || g_BattleModeState != 0)
        return 0;

    PeHookActorStep *step = (PeHookActorStep *)context;
    if (!step || !step->actor)
        return 0;

    const FieldActor *actor = (const FieldActor *)step->actor;
    if (actor == g_PlayerEntity)
        return 0;

    const int slot_idx = regular_enemy_slot_for_actor(actor);
    if (slot_idx < 0 || slot_idx >= PE_MUT_MAX_SLOTS)
        return 0;

    const PeMutSlotState *st = &s_battle.slots[slot_idx];
    int pct = 100;
    if (st->shock_frames > 0)
        pct = s_tuning.catalyst_shock_speed_pct;
    else if (st->frenzy_crash_frames > 0)
        pct = s_tuning.frenzy_crash_speed_pct;
    else if (st->cryo_chill_frames > 0)
        pct = s_tuning.cryo_chill_speed_pct;
    else if (pe_mut_slot_has_trait(st, PE_MUT_HYPER_FRENZY) && st->frenzy_overdrive)
        pct = s_tuning.frenzy_overdrive_speed_pct;
    else if (pe_mut_slot_has_trait(st, PE_MUT_TWIN_LINK) && st->twin_berserk)
        pct = s_tuning.twin_berserk_speed_pct;

    if (pct != 100) {
        if (step->speed && *step->speed > 1)
            *step->speed = (*step->speed * pct) / 100;
        if (step->anim && *step->anim > 1)
            *step->anim = (*step->anim * pct) / 100;
    }
    return 0;
}

int pe_mut_on_pe_recovery(void *context, void *user)
{
    (void)user;
    if (!g_pe_mut_enabled || !s_battle.active || !s_battle.siphon_draining)
        return 0;

    PeHookPeRecovery *query = (PeHookPeRecovery *)context;
    if (!query || !query->increment || *query->increment <= 0)
        return 0;

    *query->increment = (*query->increment * s_tuning.siphon_recovery_pct) / 100;
    return 0;
}

int pe_mut_on_enemy_power(void *context, void *user)
{
    (void)user;
    if (!g_pe_mut_enabled || !s_battle.active)
        return 0;

    PeHookEnemyPower *query = (PeHookEnemyPower *)context;
    if (!query || !query->actor || query->power <= 0)
        return 0;

    const int slot_idx = regular_enemy_slot_for_actor(query->actor);
    if (slot_idx < 0 || slot_idx >= PE_MUT_MAX_SLOTS)
        return 0;

    const PeMutSlotState *st = &s_battle.slots[slot_idx];
    if (pe_mut_slot_has_trait(st, PE_MUT_SYMBIOTIC_SCAVENGER) && st->scavenger_stacks > 0) {
        const int pct = 100 + st->scavenger_stacks * s_tuning.scavenger_power_per_stack;
        query->power = (query->power * pct) / 100;
    }
    return 0;
}

int pe_mut_on_battle_rewards(void *context, void *user)
{
    (void)context;
    (void)user;
    if (!g_pe_mut_enabled || !s_battle.active || !g_pe_mut_bp_bonus) {
        pe_mut_reset_battle();
        return 0;
    }

    int bonus_bp = 0;
    for (int i = 0; i < PE_MUT_MAX_SLOTS; ++i) {
        const PeMutSlotState *st = &s_battle.slots[i];
        if (!st->assigned)
            continue;
        if (st->tier == PE_MUT_TIER_APEX)
            bonus_bp += s_tuning.bp_apex;
        else if (st->tier == PE_MUT_TIER_ALPHA)
            bonus_bp += s_tuning.bp_alpha;
        else if (st->tier == PE_MUT_TIER_CHAMPION)
            bonus_bp += s_tuning.bp_champion;
    }

    const int cap = s_battle.bp_cap > 0 ? s_battle.bp_cap : s_tuning.bp_battle_cap;
    if (bonus_bp > cap)
        bonus_bp = cap;

    if (bonus_bp > 0) {
        u32 bp = g_AyaSaveState.bonus_points + (u32)bonus_bp;
        if (bp > 0x1869Fu)
            bp = 0x1869Fu;
        g_AyaSaveState.bonus_points = bp;
        pe_log("mutation", "reward_bp room=%d bonus_bp=%d cap=%d total_bp=%u",
               s_battle.room, bonus_bp, cap, (unsigned)bp);
        char msg[48];
        snprintf(msg, sizeof msg, "Mutation cleared! +%d BP", bonus_bp);
        pe_toast(msg);
    }

    pe_mut_reset_battle();
    return 0;
}
