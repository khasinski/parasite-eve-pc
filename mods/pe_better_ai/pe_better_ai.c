#include <string.h>

#include "pe_ai_coordination.h"
#include "pe_game.h"
#include "pe_hooks.h"
#include "pe_mod_host.h"
#include "pe_mod_menu.h"
#include "pe_pages.h"
#include "pe1/battle_runtime.h"
#include "pe1/field_actor.h"
#include "pe1/player_entity.h"
#include "pe1/psyq_gpu.h"
#include "pe1/render_packets.h"
#include "pe1/render_prim.h"

#define MOD_ID "pe_better_ai"
#define PE_PAGE_BETTER_AI PE_PAGE_COMBAT "/Better AI"

enum {
    M085_ROOM = 85,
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

    if (!s_enabled || !s_windup_marker || g_BattleModeState != 0 || pe_room_number() != M085_ROOM ||
        buffer >= 2 || !D_800B0E38.ordering[buffer])
        return 0;

    for (const FieldActor *actor = g_FieldActorListHead; actor; actor = actor->next) {
        if (actor->type_id != PLANT_ACTOR_TYPE || !is_plant_windup(actor->mode))
            continue;

        const BattleEntity *model = (const BattleEntity *)actor;
        const int x = model->renderObject.projected_target_x;
        const int y = model->renderObject.projected_target_y;
        if ((!x && !y) || y < 22)
            continue;

        for (unsigned i = 0; i < sizeof g_BattleEnemySlots / sizeof g_BattleEnemySlots[0]; ++i) {
            const BattleEnemySlot *slot = &g_BattleEnemySlots[i];
            if (!slot->active || slot->combatant.hpAlive <= 0 ||
                (const void *)actor->state != &slot->combatant)
                continue;

            RenderColorTilePacket *tile = marks[buffer][i];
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
            break;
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
        !g_PlayerEntity || pe_room_number() != M085_ROOM ||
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
        actor->type_id != PLANT_ACTOR_TYPE || pe_room_number() != M085_ROOM ||
        !actor->script_base ||
        (uintptr_t)query->next_instruction != (uintptr_t)actor->script_base + 2 * M085_AFTER_WAYPOINT_WORD ||
        memcmp(actor->script_base + 2 * M085_WAYPOINT_WORD, instruction, sizeof instruction) != 0)
        return 0;

    return pe_ai_spread_waypoint(actor, aya, classify_plant, &query->x, &query->z);
}

static int better_ai_plant_range(void *context, void *user)
{
    /* This route explicitly requires 1500 units. Other routes select
     * different approaches and keep their native eligibility checks. */
    static const u32 instructions[] = {
        0x64005, 0, 0, M085_RANGE_FALLBACK_WORD, 0x2000, 0, M085_ATTACK_DECISION_WORD
    };
    PeHookBattleScriptBranch *query = context;
    const FieldActor *actor = query->actor;
    const FieldActor *aya = g_PlayerEntity;
    (void)user;

    if (!s_enabled || !aya || query->branch_word != M085_ATTACK_DECISION_WORD ||
        actor->type_id != PLANT_ACTOR_TYPE || pe_room_number() != M085_ROOM ||
        !actor->script_base ||
        (uintptr_t)query->next_instruction != (uintptr_t)actor->script_base + 2 * M085_RANGE_FALLBACK_WORD ||
        memcmp(actor->script_base + 2 * M085_RANGE_BRANCH_WORD, instructions, sizeof instructions) != 0 ||
        pe_ai_attack_in_range(actor, aya, M085_CLOSE_ATTACK_RANGE))
        return 0;

    query->branch_word = M085_RANGE_FALLBACK_WORD;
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
            "Experimental. Plants in M085 can spread out and take turns attacking.",
            &s_enabled, NULL) != 0 ||
        pe_menu_register_toggle(PE_PAGE_BETTER_AI, "Windup marker",
            "Show a yellow exclamation mark above a Plant as it winds up with Better AI enabled.",
            &s_windup_marker, NULL) != 0)
        return -1;

    if (pe_hook_add(PE_HOOK_BATTLE_SCRIPT_ASSIGN, better_ai_plant_decision, NULL,
            PE_PRIORITY_NORMAL, MOD_ID) != 0)
        return -1;
    if (pe_hook_add(PE_HOOK_BATTLE_HUD, better_ai_draw_windup, NULL,
            PE_PRIORITY_LATE, MOD_ID) != 0)
        return -1;
    if (pe_hook_add(PE_HOOK_BATTLE_SCRIPT_BRANCH, better_ai_plant_range, NULL,
            PE_PRIORITY_NORMAL, MOD_ID) != 0)
        return -1;
    return pe_hook_add(PE_HOOK_BATTLE_SCRIPT_WAYPOINT, better_ai_plant_waypoint, NULL,
        PE_PRIORITY_NORMAL, MOD_ID);
}

const PeMod pe_mod_pe_better_ai = {
    MOD_ID, "PE Enhancements: Better AI", PE_ENHANCEMENTS_VERSION, NULL, better_ai_init, NULL
};
