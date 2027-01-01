#include <math.h>
#include <string.h>

#include "pe_ai_coordination.h"
#include "pe_game.h"
#include "pe_hooks.h"
#include "pe_mod_host.h"
#include "pe_services.h"
#include "pe_mod_menu.h"
#include "pe_pages.h"
#include "pe1/battle_runtime.h"
#include "pe1/battle_start.h"
#include "pe1/field_actor.h"
#include "pe1/field_collision.h"
#include "pe1/geom_state.h"
#include "pe1/inventory_state.h"
#include "pe1/player_entity.h"
#include "pe1/psyq_gpu.h"
#include "pe1/render_matrix_slot.h"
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
static int s_intensity;

typedef struct PeAttackWait {
    const FieldActor *actor;
    unsigned record;
    int until_frame;
} PeAttackWait;

static PeAttackWait s_attack_wait[7];

/* EX Plant scripts share the behavior but omit 96 words before these
 * decision points. The instruction signatures still gate each redirect. */
static int plant_script_shift(const FieldActor *actor, int room)
{
    int type, shift;
    switch (room) {
    case 65: case 85: case 87:
        type = PLANT_ACTOR_TYPE; shift = 0; break;
    case 399: case 401: case 402:
        type = 3; shift = 96; break;
    case 393: case 396:
        type = 4; shift = 96; break;
    case 391: case 394: case 395:
        type = 6; shift = 96; break;
    default: return -1;
    }
    return actor->type_id == type ? shift : -1;
}

static int regular_enemy_info(const FieldActor *actor, int *out_species)
{
    const BattleEntity *entity = (const BattleEntity *)actor;
    int room = pe_room_number();
    unsigned model = entity->modelIndex;
    const PeEnemyHomeApi *moved = (const PeEnemyHomeApi *)pe_service_get("enemy_home", 1);
    if (moved) moved->home(room, actor->type_id, &room, &model);
    for (unsigned i = 0; i < sizeof s_attack_wait / sizeof s_attack_wait[0]; ++i) {
        const BattleEnemySlot *slot = &g_BattleEnemySlots[i];
        if (!slot->active || slot->combatant.hpAlive <= 0 ||
            (const void *)actor->state != &slot->combatant)
            continue;

        int exact = 0;
        int exact_species = -1;
        int species = -1;
        int unambiguous = 1;
        for (unsigned j = 0; j < PE_CREATURE_KEYS; ++j) {
            const PeCreatureKey *key = &g_pe_creature_keys[j];
            if (key->map != room || key->actor != model)
                continue;
            if (g_pe_creatures[key->creature].boss)
                return -1;
            if (species < 0)
                species = key->creature;
            else if (species != key->creature)
                unambiguous = 0;
            if (key->id == (u16)slot->combatant.field04.fieldId04) {
                exact = 1;
                exact_species = key->creature;
            }
        }
        /* Progression or other rules can change a native enemy's rank. A
         * unique room/model association still identifies the original actor. */
        const int native_model = actor->type_id == entity->modelIndex;
        if (exact || (native_model && species >= 0 && unambiguous)) {
            if (out_species)
                *out_species = exact_species >= 0 ? exact_species : species;
            return (int)i;
        }
        return -1;
    }
    return -1;
}

static int regular_enemy_slot(const FieldActor *actor)
{
    return regular_enemy_info(actor, NULL);
}

/* Data-driven species -> tactical archetype table (Phase 2B). */
static PeAiArchetype enemy_archetype(const FieldActor *actor)
{
    static const struct {
        const char *name;
        PeAiArchetype archetype;
    } table[] = {
        {"Plant", PE_AI_ARCH_CONTROLLER},
        {"Spider", PE_AI_ARCH_CONTROLLER},
        {"Gold Spider", PE_AI_ARCH_CONTROLLER},
        {"Slime", PE_AI_ARCH_CONTROLLER},
        {"Scorpion", PE_AI_ARCH_CONTROLLER},
        {"Lizard", PE_AI_ARCH_CONTROLLER},
        {"Frog", PE_AI_ARCH_CONTROLLER},
        {"Blackbird", PE_AI_ARCH_SKIRMISHER},
        {"Bird", PE_AI_ARCH_SKIRMISHER},
        {"Bat", PE_AI_ARCH_SKIRMISHER},
        {"Parrot", PE_AI_ARCH_SKIRMISHER},
        {"Fly", PE_AI_ARCH_SKIRMISHER},
        {"Snake", PE_AI_ARCH_AMBUSHER},
        {"Red Snake", PE_AI_ARCH_AMBUSHER},
        {"Green Snake", PE_AI_ARCH_AMBUSHER},
        {"Mole", PE_AI_ARCH_AMBUSHER},
    };
    int species = -1;
    if (regular_enemy_info(actor, &species) < 0 || species < 0 || (unsigned)species >= PE_CREATURES)
        return PE_AI_ARCH_RUSHER;
    const char *name = g_pe_creatures[species].name;
    for (unsigned i = 0; i < sizeof table / sizeof table[0]; ++i) {
        if (strcmp(name, table[i].name) == 0)
            return table[i].archetype;
    }
    return PE_AI_ARCH_RUSHER;
}

static unsigned classify_native_attack(const FieldActor *actor)
{
    if (actor->mode < 6 || actor->mode > 15)
        return 0;
    const int index = regular_enemy_slot(actor);
    if (index < 0)
        return 0;
    const EnemyActionEffect *attack = g_BattleEnemySlots[index].combatant.effect;
    if (!attack)
        return 0;
    if (actor->mode == attack->enterMode)
        return PE_AI_ATTACKING | PE_AI_COVERS_STRIKE | PE_AI_WINDUP;
    return actor->mode == attack->exitMode ? (PE_AI_ATTACKING | PE_AI_COVERS_STRIKE) : 0;
}

static int better_ai_reset_attack_wait(void *context, void *user)
{
    (void)context;
    (void)user;
    pe_ai_set_intensity((PeAiIntensity)s_intensity);
    if (g_BattleFrameCounter == 0) {
        memset(s_attack_wait, 0, sizeof s_attack_wait);
        pe_ai_reset_battle(pe_room_number());
    }
    return 0;
}

static PeAiWeaponClass player_weapon_class(void)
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

static unsigned player_weapon_traits(PeAiWeaponClass weapon_class)
{
    unsigned traits = 0;
    if (weapon_class == PE_AI_WEAPON_SHOTGUN)
        traits |= PE_AI_WTRAIT_BURST;
    if (weapon_class == PE_AI_WEAPON_LAUNCHER)
        traits |= PE_AI_WTRAIT_AOE;
    const ItemDataRecord *weapon = pe_equipped(0);
    if (!weapon)
        return traits;
    const unsigned count = weapon->tailCount < 10u ? weapon->tailCount : 10u;
    for (unsigned i = 0; i < count; ++i) {
        const unsigned mod = weapon->tailData[i] & 31u;
        if (mod == 0x07u)
            traits |= PE_AI_WTRAIT_BURST;
        else if (mod == 0x08u)
            traits |= PE_AI_WTRAIT_SPREAD_ALL;
    }
    return traits;
}

static unsigned pack_archetype_mask(const FieldActor *self)
{
    unsigned mask = 0;
    for (const FieldActor *other = g_FieldActorListHead; other; other = other->next) {
        if (other == self || other == g_PlayerEntity)
            continue;
        if (regular_enemy_slot(other) >= 0)
            mask |= 1u << (unsigned)enemy_archetype(other);
    }
    return mask;
}

static int better_ai_native_attack_ready(void *context, void *user)
{
    const PeHookEnemyAttackReady *query = context;
    const FieldActor *actor = query->actor;
    (void)user;
    if (!s_enabled || !g_PlayerEntity || g_BattleModeState != 0 ||
        plant_script_shift(actor, pe_room_number()) >= 0)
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
    const PeAiArchetype arch = enemy_archetype(actor);
    const PeAiWeaponClass wc = player_weapon_class();
    const PeAiEnvironment env = {1.0, 0, wc, player_weapon_traits(wc), arch, pack_archetype_mask(actor)};
    const int stagger = pe_ai_windup_stagger_env(actor, pe_ai_profile(arch), &env);
    if (wait->actor != actor || wait->record != query->record)
        *wait = (PeAttackWait){actor, query->record, g_BattleFrameCounter + stagger};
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

static int plant_decision_matches(const FieldActor *actor, const unsigned char *next, int shift)
{
    /* Original Plant opcodes at the fallback and attack-decision branches. */
    static const u32 approach[] = {0x2002, 0, 1, 0x826029};
    const u32 decision[] = {0x2000, 0, M085_APPROACH_WORD - (u32)shift, 0x2400a, 0, 23, 0};
    const unsigned char *base = actor->script_base;

    return base &&
        (uintptr_t)next == (uintptr_t)base + 2 * (M085_AFTER_ASSIGN_WORD - shift) &&
        memcmp(base + 2 * (M085_APPROACH_WORD - shift), approach, sizeof approach) == 0 &&
        memcmp(base + 2 * (M085_ATTACK_DECISION_WORD - shift) - 12, decision, sizeof decision) == 0;
}

static unsigned classify_plant(const FieldActor *actor)
{
    if (plant_script_shift(actor, pe_room_number()) < 0)
        return 0;
    if (actor->mode >= 6 && actor->mode <= 9)
        return PE_AI_ATTACKING | PE_AI_COVERS_STRIKE | ((actor->mode == 6 || actor->mode == 8) ? PE_AI_WINDUP : 0);
    if (actor->mode == 10 || actor->mode == 11)
        return PE_AI_ATTACKING | (actor->mode == 10 ? PE_AI_WINDUP : 0);
    return actor->mode == 2 ? PE_AI_APPROACHING : 0;
}

static int better_ai_plant_decision(void *context, void *user)
{
    PeHookBattleScriptAssign *query = context;
    const FieldActor *actor = query->actor;
    (void)user;

    /* Native battle poses 0–3 are Aya's hit reactions. */
    if (!s_enabled || query->branch_word >= 0 || !g_PlayerEntity)
        return 0;
    const int shift = plant_script_shift(actor, pe_room_number());
    if (shift < 0 || !plant_decision_matches(actor, query->next_instruction, shift) ||
        regular_enemy_slot(actor) < 0 ||
        !pe_ai_attack_should_wait(actor, g_PlayerEntity->mode < 4, classify_plant))
        return 0;

    query->branch_word = M085_APPROACH_WORD - shift;
    return 1;
}

static int point_on_walkable_floor(int fixed_x, int fixed_z)
{
    if (!g_CollisionDb || g_CollisionDb->regionCount == 0)
        return 1;
    const s16 x = (s16)(fixed_x >> 16);
    const s16 z = (s16)(fixed_z >> 16);
    for (u32 region = 0; region < g_CollisionDb->regionCount; ++region) {
        if (g_CollisionPlaneTable == 0) {
            const CollisionFlatRegion *flat = g_RegionHeightTable.entries[region].flat;
            if (!flat)
                continue;
            for (u32 i = 0; i < flat->triangleCount; ++i) {
                void *tri = &g_CollisionDb->triangles.xz[flat->triangleIndices[i]];
                if (Geo_PointInTri(tri, x, z))
                    return 1;
            }
        } else {
            const CollisionPlaneRegion *plane = g_RegionHeightTable.entries[region].plane;
            if (!plane)
                continue;
            for (u32 i = 0; i < plane->triangleCount; ++i) {
                void *tri = &g_CollisionDb->triangles.xyz[plane->triangleIndices[i]].face;
                if (Geo_PointInTri(tri, x, z))
                    return 1;
            }
        }
    }
    return 0;
}

static int path_is_walkable(const FieldActor *actor, int target_x, int target_z)
{
    /* Airborne actors (no floor face) rely on their native polygon check. */
    if (!actor->collision_face || !g_CollisionDb || g_CollisionDb->regionCount == 0)
        return 1;
    for (int step = 1; step <= 4; ++step) {
        const int64_t sx = (int64_t)actor->pos_x + ((int64_t)target_x - actor->pos_x) * step / 4;
        const int64_t sz = (int64_t)actor->pos_z + ((int64_t)target_z - actor->pos_z) * step / 4;
        if (sx < INT32_MIN || sx > INT32_MAX || sz < INT32_MIN || sz > INT32_MAX)
            return 0;
        if (!point_on_walkable_floor((int)sx, (int)sz))
            return 0;
    }
    return 1;
}

static int project_world_point(int fixed_x, int fixed_y, int fixed_z, double *out_sx, double *out_sy)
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

static int point_in_camera_view(const FieldActor *actor, int target_x, int target_z)
{
    double tx, ty;
    if (!project_world_point(target_x, actor->pos_y, target_z, &tx, &ty))
        return 0;
    if (tx >= 16.0 && tx <= 304.0 && ty >= 16.0 && ty <= 208.0)
        return 1;
    /* If the actor is already near/outside the edge, allow waypoints that pull it back toward center. */
    double ax, ay;
    if (!project_world_point(actor->pos_x, actor->pos_y, actor->pos_z, &ax, &ay))
        return 0;
    const double td2 = (tx - 160.0) * (tx - 160.0) + (ty - 112.0) * (ty - 112.0);
    const double ad2 = (ax - 160.0) * (ax - 160.0) + (ay - 112.0) * (ay - 112.0);
    return td2 < ad2;
}

static int waypoint_is_safe(const FieldActor *actor, int target_x, int target_z)
{
    return path_is_walkable(actor, target_x, target_z) &&
           point_in_camera_view(actor, target_x, target_z);
}

/* Keep a burrow emergence close to the point the native script sampled. */
static int limit_waypoint_offset(int original, int proposed, int limit)
{
    const int64_t delta = (int64_t)proposed - original;
    if (delta > limit)
        return original + limit;
    if (delta < -limit)
        return original - limit;
    return proposed;
}

/* Probe lateral floor clearance perpendicular to actor->Aya so narrow
 * corridors compress flanking and hug the open lane automatically. */
static PeAiEnvironment measure_environment(const FieldActor *actor, const FieldActor *aya)
{
    const PeAiWeaponClass weapon_class = player_weapon_class();
    PeAiEnvironment env = {
        1.0, 0, weapon_class, player_weapon_traits(weapon_class),
        enemy_archetype(actor), pack_archetype_mask(actor)
    };
    if (!actor->collision_face || !g_CollisionDb || g_CollisionDb->regionCount == 0)
        return env;
    const double dx = ((double)actor->pos_x - aya->pos_x) / 65536.0;
    const double dz = ((double)actor->pos_z - aya->pos_z) / 65536.0;
    const double dist = hypot(dx, dz);
    if (dist < 60.0)
        return env;
    const double perp_x = dz / dist;
    const double perp_z = -dx / dist;
    const double probe = 320.0 * 65536.0;
    const int64_t lx = (int64_t)actor->pos_x + (int64_t)(perp_x * probe);
    const int64_t lz = (int64_t)actor->pos_z + (int64_t)(perp_z * probe);
    const int64_t rx = (int64_t)actor->pos_x - (int64_t)(perp_x * probe);
    const int64_t rz = (int64_t)actor->pos_z - (int64_t)(perp_z * probe);
    const int left_ok = lx >= INT32_MIN && lx <= INT32_MAX && lz >= INT32_MIN && lz <= INT32_MAX &&
                        point_on_walkable_floor((int)lx, (int)lz);
    const int right_ok = rx >= INT32_MIN && rx <= INT32_MAX && rz >= INT32_MIN && rz <= INT32_MAX &&
                         point_on_walkable_floor((int)rx, (int)rz);
    if (left_ok && right_ok) {
        env.corridor_scale = 1.0;
        env.preferred_side = 0;
    } else if (left_ok != right_ok) {
        env.corridor_scale = 0.65;
        env.preferred_side = left_ok ? 1 : -1;
    } else {
        env.corridor_scale = 0.45;
        env.preferred_side = 0;
    }
    return env;
}

/* Unified Phase 2 proposal + progressive 1.0 -> 0.5 -> 0.25 safety fallback so narrow
 * corridors still flank cleanly without clipping walls or camera edges. */
static int propose_safe_waypoint(const FieldActor *actor, const FieldActor *aya, PeAiClassify classify,
                                 int original_x, int original_z, int max_offset, int *out_x, int *out_z)
{
    static const double scales[] = {1.0, 0.5, 0.25};
    const PeAiProfile *profile = pe_ai_profile(enemy_archetype(actor));
    const PeAiEnvironment env = measure_environment(actor, aya);
    for (unsigned i = 0; i < sizeof scales / sizeof scales[0]; ++i) {
        int proposed_x = original_x;
        int proposed_z = original_z;
        if (!pe_ai_propose_waypoint_env(actor, aya, classify, profile, &env, scales[i], &proposed_x, &proposed_z))
            continue;
        if (max_offset) {
            const int limit = max_offset * 65536;
            proposed_x = limit_waypoint_offset(original_x, proposed_x, limit);
            proposed_z = limit_waypoint_offset(original_z, proposed_z, limit);
        }
        if (waypoint_is_safe(actor, proposed_x, proposed_z)) {
            *out_x = proposed_x;
            *out_z = proposed_z;
            return 1;
        }
    }
    return 0;
}

static int better_ai_plant_waypoint(void *context, void *user)
{
    PeHookBattleScriptWaypoint *query = context;
    const FieldActor *actor = query->actor;
    const FieldActor *aya = g_PlayerEntity;
    (void)user;

    if (!s_enabled || !aya || aya->mode < 4 || g_BattleModeState != 0 || !actor->script_base)
        return 0;
    const int shift = plant_script_shift(actor, pe_room_number());
    if (shift < 0 || (uintptr_t)query->next_instruction !=
        (uintptr_t)actor->script_base + 2 * (M085_AFTER_WAYPOINT_WORD - shift))
        return 0;
    const u32 instruction[] = {0x2012a0e2, 0, 27, 28, 7, 5392 - (u32)shift, 29};
    if (memcmp(actor->script_base + 2 * (M085_WAYPOINT_WORD - shift), instruction, sizeof instruction) != 0 ||
        regular_enemy_slot(actor) < 0)
        return 0;

    return propose_safe_waypoint(actor, aya, classify_plant, query->x, query->z, 0, &query->x, &query->z);
}

typedef struct PeNativeWaypoint {
    unsigned word;
    u32 instruction[13];
    unsigned instruction_words;
    int require_original_inside;
    int max_offset;
} PeNativeWaypoint;

static const struct {
    unsigned room, model;
    PeNativeWaypoint waypoint;
} s_generated_waypoints[] = {
#define PE_AI_WAYPOINT(room, model, word, x, z, vertices, polygon, result, require_inside) \
    {room, model, {word, {0x2012a0e2, 0, x, z, vertices, polygon, result}, 7, require_inside, 0}},
#define PE_AI_SCRIPT_WAYPOINT(room, model, word, max_offset, ...) \
    {room, model, {word, {__VA_ARGS__}, sizeof((u32[]){__VA_ARGS__}) / sizeof(u32), 1, max_offset}},
#define PE_AI_RANGE(room, model, check, attack, fallback, distance)
#include "pe_ai_generated_waypoints.h"
#undef PE_AI_RANGE
#undef PE_AI_WAYPOINT
#undef PE_AI_SCRIPT_WAYPOINT
};

static const struct {
    unsigned room, model, check, attack, fallback, distance;
} s_generated_ranges[] = {
#define PE_AI_WAYPOINT(room, model, word, x, z, vertices, polygon, result, require_inside)
#define PE_AI_SCRIPT_WAYPOINT(room, model, word, max_offset, ...)
#define PE_AI_RANGE(room, model, check, attack, fallback, distance) \
    {room, model, check, attack, fallback, distance},
#include "pe_ai_generated_waypoints.h"
#undef PE_AI_RANGE
#undef PE_AI_WAYPOINT
#undef PE_AI_SCRIPT_WAYPOINT
};

static const PeNativeWaypoint *native_waypoint(const FieldActor *actor, const unsigned char *next)
{
    const unsigned model = ((const BattleEntity *)actor)->modelIndex;
    const unsigned room = (unsigned)pe_room_number();
    for (unsigned i = 0; i < sizeof s_generated_waypoints / sizeof s_generated_waypoints[0]; ++i) {
        const PeNativeWaypoint *point = &s_generated_waypoints[i].waypoint;
        if (s_generated_waypoints[i].room == room && s_generated_waypoints[i].model == model &&
            (!next || (uintptr_t)next == (uintptr_t)actor->script_base +
                2 * point->word + point->instruction_words * sizeof(u32)))
            return point;
    }
    return NULL;
}

static unsigned classify_native_waypoint(const FieldActor *actor)
{
    if (actor->mode == 2 || actor->mode == 4) {
        const PeNativeWaypoint *waypoint = native_waypoint(actor, NULL);
        if (waypoint) {
            const int movement_mode = (waypoint->instruction[0] & 0x1fff) == 10 ? 4 : 2;
            if (actor->mode == movement_mode && regular_enemy_slot(actor) >= 0)
                return PE_AI_APPROACHING;
        }
    }
    return classify_native_attack(actor);
}

/* A flyer's way back from a swoop: script op 68 (move to point) to the spot it left. */
static int is_flyer_return(const FieldActor *actor, const PeNativeWaypoint *waypoint)
{
    return (waypoint->instruction[0] & 0x1fff) == 68 &&
           enemy_archetype(actor) == PE_AI_ARCH_SKIRMISHER;
}

/* The native move has no way round a wall, so sample the floor closely all the way. */
static int flight_path_is_clear(const FieldActor *actor, int target_x, int target_z)
{
    const double dx = (double)target_x - actor->pos_x;
    const double dz = (double)target_z - actor->pos_z;
    const int steps = (int)(hypot(dx, dz) / 65536.0 / 32.0) + 1;
    for (int i = 1; i <= steps; ++i) {
        if (!point_on_walkable_floor((int)(actor->pos_x + dx * i / steps),
                                     (int)(actor->pos_z + dz * i / steps)))
            return 0;
    }
    return 1;
}

/* Land somewhere new after a swoop. The flyer is on top of Aya here, often while she still
 * reels from the hit, so the approach steering (and its distance limits) never applied. */
static int propose_landing(PeHookBattleScriptWaypoint *query, const FieldActor *actor, const FieldActor *aya)
{
    const PeAiProfile *profile = pe_ai_profile(enemy_archetype(actor));
    if (!g_CollisionDb || g_CollisionDb->regionCount == 0)
        return 0;
    for (unsigned i = 0;; ++i) {
        int x, z;
        const int found = pe_ai_landing_spot(actor, aya, profile, query->x, query->z, i, &x, &z);
        if (!found)
            return 0;
        if (found < 0 || !flight_path_is_clear(actor, x, z) || !point_in_camera_view(actor, x, z))
            continue;
        query->x = x;
        query->z = z;
        query->path_checked = 1;
        return 1;
    }
}

static int better_ai_native_waypoint(void *context, void *user)
{
    PeHookBattleScriptWaypoint *query = context;
    const FieldActor *actor = query->actor;
    const FieldActor *aya = g_PlayerEntity;
    (void)user;
    if (!s_enabled || !aya || g_BattleModeState != 0 || !actor->script_base)
        return 0;
    const PeNativeWaypoint *waypoint = native_waypoint(actor, query->next_instruction);
    if (!waypoint ||
        (uintptr_t)query->next_instruction != (uintptr_t)actor->script_base +
            2 * waypoint->word + waypoint->instruction_words * sizeof(u32) ||
        memcmp(actor->script_base + 2 * waypoint->word, waypoint->instruction, waypoint->instruction_words * sizeof(u32)) != 0)
        return 0;
    if (is_flyer_return(actor, waypoint))
        return propose_landing(query, actor, aya);
    if (aya->mode < 4)
        return 0;
    query->require_original_inside = waypoint->require_original_inside;
    return propose_safe_waypoint(actor, aya, classify_native_waypoint,
                                 query->x, query->z, waypoint->max_offset, &query->x, &query->z);
}

static int better_ai_snake_steering(void *context, void *user)
{
    PeHookBattleScriptAssign *query = context;
    FieldActor *actor = (FieldActor *)query->actor;
    const FieldActor *aya = g_PlayerEntity;
    (void)user;
    if (!s_enabled || !aya || aya->mode < 4 || g_BattleModeState != 0 ||
        actor->mode != 4 || query->branch_word >= 0 || !actor->collision_face || !g_CollisionDb)
        return 0;
    const PeNativeWaypoint *waypoint = native_waypoint(actor, query->next_instruction);
    if (!waypoint || (waypoint->instruction[0] & 0x1fff) != 10 ||
        memcmp(actor->script_base + 2 * waypoint->word, waypoint->instruction,
               waypoint->instruction_words * sizeof(u32)) != 0)
        return 0;

    int lateral_x, lateral_z;
    const PeAiProfile *profile = pe_ai_profile(enemy_archetype(actor));
    const PeAiEnvironment env = measure_environment(actor, aya);
    if (!pe_ai_propose_waypoint_env(actor, aya, classify_native_waypoint, profile, &env, 1.0, &lateral_x, &lateral_z))
        return 0;

    /* Keep a forward component and leave acceleration, speed, and facing
     * to the native slither. The floor triangle also bounds the whole step. */
    const int original_x = (s32)actor->pad_0AC[19];
    const int original_z = query->value;
    const int64_t adjusted_x = (int64_t)original_x + ((int64_t)lateral_x - actor->pos_x) / 8;
    const int64_t adjusted_z = (int64_t)original_z + ((int64_t)lateral_z - actor->pos_z) / 8;
    const int64_t forward_x = (int64_t)original_x - actor->pos_x;
    const int64_t forward_z = (int64_t)original_z - actor->pos_z;
    void *face = actor->collision_face;
    if (adjusted_x < INT32_MIN || adjusted_x > INT32_MAX ||
        adjusted_z < INT32_MIN || adjusted_z > INT32_MAX ||
        (double)forward_x * (adjusted_x - actor->pos_x) +
            (double)forward_z * (adjusted_z - actor->pos_z) <= 0 ||
        !Geo_PointInTri(face, (s16)(actor->pos_x >> 16), (s16)(actor->pos_z >> 16)) ||
        !Geo_PointInTri(face, (s16)(original_x >> 16), (s16)(original_z >> 16)) ||
        !Geo_PointInTri(face, (s16)(adjusted_x >> 16), (s16)(adjusted_z >> 16)) ||
        !point_in_camera_view(actor, (int)adjusted_x, (int)adjusted_z))
        return 0;

    actor->pad_0AC[19] = (u32)adjusted_x;
    query->value = (int)adjusted_z;
    PE_HOOK(PE_HOOK_ENEMY_AI_DECISION,
            (&(PeHookEnemyAiDecision){actor, PE_ENEMY_AI_WAYPOINT, waypoint->word + 8,
                                     (int)adjusted_x, (int)adjusted_z}));
    return 1;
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
    const int shift = plant_script_shift(actor, room);
    if (shift >= 0 && query->branch_word == M085_ATTACK_DECISION_WORD - shift) {
        check_word = M085_RANGE_BRANCH_WORD - (unsigned)shift;
        fallback = M085_RANGE_FALLBACK_WORD - (unsigned)shift;
        range = M085_CLOSE_ATTACK_RANGE;
    } else if (query->branch_word == 3626 && room == 67) {
        check_word = 3086;
        fallback = 3100;
        range = 200;
    } else {
        const unsigned model = ((const BattleEntity *)actor)->modelIndex;
        unsigned i;
        for (i = 0; i < sizeof s_generated_ranges / sizeof s_generated_ranges[0]; ++i) {
            if (s_generated_ranges[i].room == (unsigned)room &&
                s_generated_ranges[i].model == model &&
                s_generated_ranges[i].attack == (unsigned)query->branch_word &&
                (uintptr_t)query->next_instruction ==
                    (uintptr_t)actor->script_base + 2 * s_generated_ranges[i].fallback)
                break;
        }
        if (i == sizeof s_generated_ranges / sizeof s_generated_ranges[0])
            return 0;
        check_word = s_generated_ranges[i].check;
        fallback = s_generated_ranges[i].fallback;
        range = s_generated_ranges[i].distance;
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
    static const char *s_intensity_names[PE_AI_INTENSITY_COUNT];
    for (unsigned i = 0; i < PE_AI_INTENSITY_COUNT; ++i)
        s_intensity_names[i] = pe_ai_intensity_config((PeAiIntensity)i)->name;

    s_enabled = 0;
    s_windup_marker = 1;
    s_intensity = PE_AI_INTENSITY_BALANCED;
    pe_menu_begin(PE_MENU_PAGE);
    pe_menu_page(PE_PAGE_BETTER_AI, "Group tactics for regular enemies, and windup warnings.", 50);
    pe_menu_alias_setting(PE_MENU_PAGE "/" PE_PAGE_BETTER_AI "/Enabled",
                          PE_MENU_PAGE "/" PE_PAGE_COMBAT "/Better AI");
    if (pe_menu_register_toggle(PE_PAGE_BETTER_AI, "Enabled",
            "Experimental. Mainly affects groups: enemies spread out and take turns attacking. Lone enemies change little.",
            &s_enabled, NULL) != 0 ||
        pe_menu_register_choice(PE_PAGE_BETTER_AI, "Intensity",
            "Balanced: readable waves. Aggressive: faster, wider pincers. Relentless: EX-tuned high pressure.",
            &s_intensity, s_intensity_names, PE_AI_INTENSITY_COUNT) != 0 ||
        pe_menu_register_toggle(PE_PAGE_BETTER_AI, "Windup marker",
            "Show a yellow exclamation mark above a regular enemy during a recognized windup.",
            &s_windup_marker, NULL) != 0)
        return -1;
    pe_ai_set_intensity((PeAiIntensity)s_intensity);

    if (pe_hook_add(PE_HOOK_BATTLE_SCRIPT_ASSIGN, better_ai_plant_decision, NULL,
            PE_PRIORITY_NORMAL, MOD_ID) != 0 ||
        pe_hook_add(PE_HOOK_BATTLE_SCRIPT_ASSIGN, better_ai_snake_steering, NULL,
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
