#include <string.h>

#include "pe_ai_coordination.h"
#include "pe_game.h"
#include "pe_hooks.h"
#include "pe_mod_host.h"
#include "pe_mod_menu.h"
#include "pe_pages.h"
#include "pe1/battle_runtime.h"
#include "pe1/battle_start.h"
#include "pe1/field_actor.h"
#include "pe1/player_entity.h"
#include "pe1/psyq_gpu.h"
#include "pe1/render_packets.h"
#include "pe1/render_prim.h"
#include "../pe_collection/pe_collection_data.h"

#define MOD_ID "pe_better_ai"
#define PE_PAGE_BETTER_AI PE_PAGE_COMBAT "/Better AI"

enum {
    PLANT_ACTOR_TYPE = 3,
    M085_APPROACH_WORD = 1364,
    M085_ATTACK_DECISION_WORD = 2182,
    M085_AFTER_ASSIGN_WORD = 2190,
    M085_RANGE_BRANCH_WORD = 1498,
    M085_RANGE_FALLBACK_WORD = 1512,
    M085_CLOSE_ATTACK_RANGE = 1500,
    M085_WAYPOINT_WORD = 5200,
    M085_AFTER_WAYPOINT_WORD = 5214
};

static int s_enabled;
static int s_windup_marker;

typedef struct PeAttackWait {
    const FieldActor *actor;
    unsigned record;
    int until_frame;
} PeAttackWait;

static PeAttackWait s_attack_wait[7];

static int plant_adapter_room(int room)
{
    return room == 65 || room == 85 || room == 87;
}

static int regular_enemy_slot(const FieldActor *actor)
{
    const BattleEntity *entity = (const BattleEntity *)actor;
    const int room = pe_room_number();
    for (unsigned i = 0; i < sizeof s_attack_wait / sizeof s_attack_wait[0]; ++i) {
        const BattleEnemySlot *slot = &g_BattleEnemySlots[i];
        if (!slot->active || slot->combatant.hpAlive <= 0 ||
            (const void *)actor->state != &slot->combatant)
            continue;

        int known = 0;
        for (unsigned j = 0; j < PE_CREATURE_KEYS; ++j) {
            const PeCreatureKey *key = &g_pe_creature_keys[j];
            if (key->map != room || key->actor != entity->modelIndex)
                continue;
            if (g_pe_creatures[key->creature].boss)
                return -1;
            if (key->id == (u16)slot->combatant.field04.fieldId04)
                known = 1;
        }
        return known ? (int)i : -1;
    }
    return -1;
}

static unsigned classify_native_attack(const FieldActor *actor)
{
    if (actor->mode < 6 || actor->mode > 15)
        return 0;
    const int index = regular_enemy_slot(actor);
    if (index < 0)
        return 0;
    const EnemyActionEffect *attack = g_BattleEnemySlots[index].combatant.effect;
    return attack && (actor->mode == attack->enterMode || actor->mode == attack->exitMode)
        ? PE_AI_ATTACKING | PE_AI_COVERS_STRIKE : 0;
}

static int better_ai_reset_attack_wait(void *context, void *user)
{
    (void)context;
    (void)user;
    if (g_BattleFrameCounter == 0)
        memset(s_attack_wait, 0, sizeof s_attack_wait);
    return 0;
}

static int better_ai_native_attack_ready(void *context, void *user)
{
    const PeHookEnemyAttackReady *query = context;
    const FieldActor *actor = query->actor;
    (void)user;
    if (!s_enabled || !g_PlayerEntity || g_BattleModeState != 0 ||
        (plant_adapter_room(pe_room_number()) && actor->type_id == PLANT_ACTOR_TYPE))
        return 0;

    const int index = regular_enemy_slot(actor);
    if (index < 0)
        return 0;
    PeAttackWait *wait = &s_attack_wait[index];
    if (!pe_ai_attack_should_wait(actor, g_PlayerEntity->mode < 4, classify_native_attack)) {
        *wait = (PeAttackWait){0};
        return 0;
    }

    /* The script retries the same command. Cap its wait so repeated hits
     * or multiple attacking packmates cannot keep this actor stuck. */
    if (wait->actor != actor || wait->record != query->record)
        *wait = (PeAttackWait){actor, query->record, g_BattleFrameCounter + 12};
    if (g_BattleFrameCounter < wait->until_frame)
        return 1;
    *wait = (PeAttackWait){0};
    return 0;
}

static int is_plant_windup(int mode)
{
    return mode == 6 || mode == 8 || mode == 10;
}

static int better_ai_draw_windup(void *context, void *user)
{
    /* One outlined exclamation mark per active slot and draw buffer. */
    static RenderColorTilePacket marks[2][7][3];
    const unsigned buffer = (unsigned)g_ActiveDrawSlot;
    (void)context;
    (void)user;

    if (!s_enabled || !s_windup_marker || g_BattleModeState != 0 ||
        buffer >= 2 || !D_800B0E38.ordering[buffer])
        return 0;

    for (const FieldActor *actor = g_FieldActorListHead; actor; actor = actor->next) {
        if (!is_plant_windup(actor->mode) && actor->mode != 12 && actor->mode != 14)
            continue;
        const int index = regular_enemy_slot(actor);
        if (index < 0)
            continue;
        const EnemyActionEffect *attack = g_BattleEnemySlots[index].combatant.effect;
        if (!attack || actor->mode != attack->enterMode)
            continue;

        const BattleEntity *model = (const BattleEntity *)actor;
        const int x = model->renderObject.projected_target_x;
        const int y = model->renderObject.projected_target_y;
        if ((!x && !y) || y < 22)
            continue;

        RenderColorTilePacket *tile = marks[buffer][index];
        for (unsigned part = 0; part < 3; ++part) {
            SetTile(&tile[part]);
            tile[part].r0 = part == 2 ? 34 : 255;
            tile[part].g0 = part == 2 ? 25 : 210;
            tile[part].b0 = part == 2 ? 15 : 85;
            tile[part].x0 = x - (part == 2 ? 4 : 2);
            tile[part].y0 = y - 22 + (part == 0 ? 10 : part == 1 ? 1 : 0);
            tile[part].w = part == 2 ? 8 : 4;
            tile[part].h = part == 2 ? 14 : part == 1 ? 7 : 2;
            /* The ordering table draws its most recently added packet first. */
            AddPrim(D_800B0E38.ordering[buffer] + 4, &tile[part]);
        }
    }
    return 0;
}

static int m085_layout_matches(const FieldActor *actor, const unsigned char *next)
{
    /* Original M085 opcodes at the fallback and attack-decision branches. */
    static const u32 approach[] = {0x2002, 0, 1, 0x826029};
    static const u32 decision[] = {0x2000, 0, M085_APPROACH_WORD, 0x2400a, 0, 23, 0};
    const unsigned char *base = actor->script_base;

    return base &&
        (uintptr_t)next == (uintptr_t)base + 2 * M085_AFTER_ASSIGN_WORD &&
        memcmp(base + 2 * M085_APPROACH_WORD, approach, sizeof approach) == 0 &&
        memcmp(base + 2 * M085_ATTACK_DECISION_WORD - 12, decision, sizeof decision) == 0;
}

static unsigned classify_plant(const FieldActor *actor)
{
    if (actor->type_id != PLANT_ACTOR_TYPE)
        return 0;
    if (actor->mode >= 6 && actor->mode <= 9)
        return PE_AI_ATTACKING | PE_AI_COVERS_STRIKE;
    if (actor->mode == 10 || actor->mode == 11)
        return PE_AI_ATTACKING;
    return actor->mode == 2 ? PE_AI_APPROACHING : 0;
}

static int better_ai_plant_decision(void *context, void *user)
{
    PeHookBattleScriptAssign *query = context;
    const FieldActor *actor = query->actor;
    (void)user;

    /* Native battle poses 0–3 are Aya's hit reactions. */
    if (!s_enabled || query->branch_word >= 0 || actor->type_id != PLANT_ACTOR_TYPE ||
        !g_PlayerEntity || !plant_adapter_room(pe_room_number()) ||
        !m085_layout_matches(actor, query->next_instruction) ||
        !pe_ai_attack_should_wait(actor, g_PlayerEntity->mode < 4, classify_plant))
        return 0;

    query->branch_word = M085_APPROACH_WORD;
    return 1;
}

static int better_ai_plant_waypoint(void *context, void *user)
{
    static const u32 instruction[] = {0x2012a0e2, 0, 27, 28, 7, 5392, 29};
    PeHookBattleScriptWaypoint *query = context;
    const FieldActor *actor = query->actor;
    const FieldActor *aya = g_PlayerEntity;
    (void)user;

    if (!s_enabled || !aya || aya->mode < 4 || g_BattleModeState != 0 ||
        actor->type_id != PLANT_ACTOR_TYPE || !plant_adapter_room(pe_room_number()) ||
        !actor->script_base ||
        (uintptr_t)query->next_instruction != (uintptr_t)actor->script_base + 2 * M085_AFTER_WAYPOINT_WORD ||
        memcmp(actor->script_base + 2 * M085_WAYPOINT_WORD, instruction, sizeof instruction) != 0)
        return 0;

    return pe_ai_spread_waypoint(actor, aya, classify_plant, &query->x, &query->z);
}

typedef struct PeNativeWaypoint {
    unsigned word;
    u32 instruction[7];
} PeNativeWaypoint;

static const PeNativeWaypoint *native_waypoint(const FieldActor *actor)
{
    static const PeNativeWaypoint bear = {4168, {0x2012a0e2, 0, 26, 27, 7, 5148, 28}};
    static const PeNativeWaypoint ratman = {4152, {0x2012a0e2, 0, 25, 26, 7, 4990, 27}};
    const unsigned model = ((const BattleEntity *)actor)->modelIndex;
    switch (pe_room_number()) {
    case 75: case 80: case 82: return model == 5 ? &bear : NULL;
    case 141: case 153: case 328: return model == 6 ? &ratman : NULL;
    case 146: return model == 7 ? &ratman : NULL;
    case 154: return model == 9 ? &ratman : NULL;
    default: return NULL;
    }
}

static unsigned classify_native_waypoint(const FieldActor *actor)
{
    if (actor->mode == 2 && native_waypoint(actor) && regular_enemy_slot(actor) >= 0)
        return PE_AI_APPROACHING;
    return classify_native_attack(actor);
}

static int better_ai_native_waypoint(void *context, void *user)
{
    PeHookBattleScriptWaypoint *query = context;
    const FieldActor *actor = query->actor;
    const FieldActor *aya = g_PlayerEntity;
    (void)user;
    if (!s_enabled || !aya || aya->mode < 4 || g_BattleModeState != 0 || !actor->script_base)
        return 0;
    const PeNativeWaypoint *waypoint = native_waypoint(actor);
    if (!waypoint ||
        (uintptr_t)query->next_instruction != (uintptr_t)actor->script_base +
            2 * waypoint->word + sizeof waypoint->instruction ||
        memcmp(actor->script_base + 2 * waypoint->word, waypoint->instruction, sizeof waypoint->instruction) != 0)
        return 0;
    return pe_ai_spread_waypoint(actor, aya, classify_native_waypoint, &query->x, &query->z);
}

static int is_blackbird_range_room(int room)
{
    switch (room) {
    case 61: case 80: case 81: case 87: case 107: case 110:
    case 116: case 120: case 121: case 358:
        return 1;
    default:
        return 0;
    }
}

static int better_ai_close_range(void *context, void *user)
{
    PeHookBattleScriptBranch *query = context;
    const FieldActor *actor = query->actor;
    const FieldActor *aya = g_PlayerEntity;
    (void)user;
    if (!s_enabled || !aya || !actor->script_base)
        return 0;

    const int room = pe_room_number();
    unsigned check_word, fallback, range;
    if (query->branch_word == M085_ATTACK_DECISION_WORD &&
        actor->type_id == PLANT_ACTOR_TYPE && plant_adapter_room(room)) {
        check_word = M085_RANGE_BRANCH_WORD;
        fallback = M085_RANGE_FALLBACK_WORD;
        range = M085_CLOSE_ATTACK_RANGE;
    } else if (query->branch_word == 3328 && is_blackbird_range_room(room)) {
        check_word = 2852;
        fallback = 2866;
        range = 200;
    } else if (query->branch_word == 3626 && room == 67) {
        check_word = 3086;
        fallback = 3100;
        range = 200;
    } else if (query->branch_word == 3286 && room == 100) {
        check_word = 2810;
        fallback = 2824;
        range = 200;
    } else {
        return 0;
    }

    /* Verify both the failed-range fallback and the successful attack jump. */
    const u32 instructions[] = {0x64005, 0, 0, fallback, 0x2000, 0, (u32)query->branch_word};
    if ((uintptr_t)query->next_instruction != (uintptr_t)actor->script_base + 2 * fallback ||
        memcmp(actor->script_base + 2 * check_word, instructions, sizeof instructions) != 0 ||
        regular_enemy_slot(actor) < 0 || pe_ai_attack_in_range(actor, aya, range))
        return 0;
    query->branch_word = (int)fallback;
    return 1;
}

static int better_ai_init(void)
{
    s_enabled = 0;
    s_windup_marker = 1;
    pe_menu_begin(PE_MENU_PAGE);
    pe_menu_page(PE_PAGE_BETTER_AI, "Enemy coordination and windup warnings.", 50);
    pe_menu_alias_setting(PE_MENU_PAGE "/" PE_PAGE_BETTER_AI "/Enabled",
                          PE_MENU_PAGE "/" PE_PAGE_COMBAT "/Better AI");
    if (pe_menu_register_toggle(PE_PAGE_BETTER_AI, "Enabled",
            "Experimental. Regular enemies can space out attacks. Supported enemies can reposition or recheck range.",
            &s_enabled, NULL) != 0 ||
        pe_menu_register_toggle(PE_PAGE_BETTER_AI, "Windup marker",
            "Show a yellow exclamation mark above a regular enemy during a recognized windup.",
            &s_windup_marker, NULL) != 0)
        return -1;

    if (pe_hook_add(PE_HOOK_BATTLE_SCRIPT_ASSIGN, better_ai_plant_decision, NULL,
            PE_PRIORITY_NORMAL, MOD_ID) != 0)
        return -1;
    if (pe_hook_add(PE_HOOK_BATTLE_HUD, better_ai_draw_windup, NULL,
            PE_PRIORITY_LATE, MOD_ID) != 0)
        return -1;
    if (pe_hook_add(PE_HOOK_BATTLE_SCRIPT_BRANCH, better_ai_close_range, NULL,
            PE_PRIORITY_NORMAL, MOD_ID) != 0)
        return -1;
    if (pe_hook_add(PE_HOOK_BATTLE_UPDATE, better_ai_reset_attack_wait, NULL,
            PE_PRIORITY_NORMAL, MOD_ID) != 0 ||
        pe_hook_add(PE_HOOK_ENEMY_ATTACK_READY, better_ai_native_attack_ready, NULL,
            PE_PRIORITY_NORMAL, MOD_ID) != 0)
        return -1;
    if (pe_hook_add(PE_HOOK_BATTLE_SCRIPT_WAYPOINT, better_ai_plant_waypoint, NULL,
            PE_PRIORITY_NORMAL, MOD_ID) != 0)
        return -1;
    return pe_hook_add(PE_HOOK_BATTLE_SCRIPT_WAYPOINT, better_ai_native_waypoint, NULL,
        PE_PRIORITY_NORMAL, MOD_ID);
}

const PeMod pe_mod_pe_better_ai = {
    MOD_ID, "PE Enhancements: Better AI", PE_ENHANCEMENTS_VERSION, NULL, better_ai_init, NULL
};
