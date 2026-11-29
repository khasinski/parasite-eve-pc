#include <math.h>
#include <stddef.h>
#include <stdint.h>

#include "pe_ai_coordination.h"
#include "pe1/battle_runtime.h"

#define PE_AI_PI 3.14159265358979323846

/* Data-driven archetype profiles (Phase 2B). Adding or tuning a role requires
 * editing only this table—no room or script hardcoding. */
static const PeAiProfile s_profiles[PE_AI_ARCH_COUNT] = {
    [PE_AI_ARCH_RUSHER] = {
        .flank_offset = 500.0,
        .min_dist = 380.0,
        .max_dist = 1900.0,
        .standoff_dist = 0.0,
        .standoff_push = 0.0,
        .wide_scale = 1.15,
        .windup_stagger = 12,
        .blindside_bias = 0,
    },
    [PE_AI_ARCH_CONTROLLER] = {
        .flank_offset = 650.0,
        .min_dist = 450.0,
        .max_dist = 2100.0,
        .standoff_dist = 650.0,
        .standoff_push = 180.0,
        .wide_scale = 1.20,
        .windup_stagger = 18,
        .blindside_bias = 0,
    },
    [PE_AI_ARCH_SKIRMISHER] = {
        .flank_offset = 720.0,
        .min_dist = 450.0,
        .max_dist = 2200.0,
        .standoff_dist = 0.0,
        .standoff_push = 0.0,
        .wide_scale = 1.20,
        .windup_stagger = 18,
        .blindside_bias = 0,
    },
    [PE_AI_ARCH_AMBUSHER] = {
        .flank_offset = 560.0,
        .min_dist = 400.0,
        .max_dist = 2000.0,
        .standoff_dist = 0.0,
        .standoff_push = 0.0,
        .wide_scale = 1.15,
        .windup_stagger = 14,
        .blindside_bias = 1,
    },
};

const PeAiProfile *pe_ai_profile(PeAiArchetype archetype)
{
    if ((unsigned)archetype >= PE_AI_ARCH_COUNT)
        return &s_profiles[PE_AI_ARCH_RUSHER];
    return &s_profiles[archetype];
}

static int live_battle_actor(const FieldActor *actor)
{
    for (unsigned i = 0; i < sizeof g_BattleEnemySlots / sizeof g_BattleEnemySlots[0]; ++i) {
        const BattleEnemySlot *slot = &g_BattleEnemySlots[i];
        if ((const void *)actor->state == &slot->combatant &&
            slot->active && slot->combatant.hpAlive > 0)
            return 1;
    }
    return 0;
}

static double planar_dist(const FieldActor *a, const FieldActor *b)
{
    const double dx = ((double)a->pos_x - b->pos_x) / 65536.0;
    const double dz = ((double)a->pos_z - b->pos_z) / 65536.0;
    return hypot(dx, dz);
}

/* 2-Tier Attack Cadence:
 *   Tier 1: protect Aya during hit-stun when another enemy is covering a strike.
 *   Tier 2: stagger overlapping windups even while Aya is free so pack attacks
 *           arrive in readable waves instead of simultaneous frame-stacked hits. */
int pe_ai_attack_should_wait(const FieldActor *actor, int player_recovering, PeAiClassify classify)
{
    for (const FieldActor *other = g_FieldActorListHead; other; other = other->next) {
        if (other == actor || !live_battle_actor(other))
            continue;
        const unsigned state = classify(other);
        if (player_recovering && (state & PE_AI_COVERS_STRIKE))
            return 1;
        if (state & PE_AI_WINDUP)
            return 1;
    }
    return 0;
}

int pe_ai_attack_in_range(const FieldActor *actor, const FieldActor *target, unsigned max_distance)
{
    /* The native script distance opcode measures Manhattan distance in XYZ. */
    double distance = fabs((double)actor->pos_x - target->pos_x) +
                      fabs((double)actor->pos_y - target->pos_y) +
                      fabs((double)actor->pos_z - target->pos_z);
    return distance < max_distance * 65536.0;
}

/* Select the pack anchor: prefer an actively attacking packmate, otherwise the
 * closest live approaching packmate to Aya. */
static const FieldActor *select_pack_anchor(const FieldActor *target, PeAiClassify classify)
{
    const FieldActor *attacker = NULL;
    const FieldActor *closest = NULL;
    double best_dist = 1e30;
    for (const FieldActor *other = g_FieldActorListHead; other; other = other->next) {
        if (!live_battle_actor(other))
            continue;
        const unsigned state = classify(other);
        if (!state)
            continue;
        if (state & PE_AI_ATTACKING) {
            attacker = other;
            break;
        }
        if (state & PE_AI_APPROACHING) {
            const double d = planar_dist(other, target);
            if (d < best_dist || (d == best_dist && (!closest || other->sub_id < closest->sub_id))) {
                best_dist = d;
                closest = other;
            }
        }
    }
    return attacker ? attacker : closest;
}

/* Deterministic rank among non-anchor approaching packmates by sub_id so
 * flankers hold stable left/right slots without oscillating across centerline. */
static int flank_slot_rank(const FieldActor *actor, const FieldActor *anchor, PeAiClassify classify)
{
    int rank = 0;
    for (const FieldActor *other = g_FieldActorListHead; other; other = other->next) {
        if (other == actor || other == anchor || !live_battle_actor(other))
            continue;
        const unsigned state = classify(other);
        if ((state & PE_AI_APPROACHING) && !(state & PE_AI_ATTACKING) && other->sub_id < actor->sub_id)
            ++rank;
    }
    return rank;
}

int pe_ai_propose_waypoint(const FieldActor *actor, const FieldActor *target, PeAiClassify classify,
                           const PeAiProfile *profile, double scale, int *out_x, int *out_z)
{
    if (!profile || scale <= 0.0)
        return 0;
    const FieldActor *anchor = select_pack_anchor(target, classify);
    if (!anchor || anchor == actor)
        return 0;

    const double x = ((double)actor->pos_x - target->pos_x) / 65536.0;
    const double z = ((double)actor->pos_z - target->pos_z) / 65536.0;
    const double anchor_x = ((double)anchor->pos_x - target->pos_x) / 65536.0;
    const double anchor_z = ((double)anchor->pos_z - target->pos_z) / 65536.0;
    const double distance = hypot(x, z);
    const double anchor_distance = hypot(anchor_x, anchor_z);
    if (distance < profile->min_dist || distance > profile->max_dist || anchor_distance < 80.0)
        return 0;

    /* Assign deterministic pincer slot: rank 0 -> left (+1), rank 1 -> right (-1),
     * rank 2+ -> alternating wide support. */
    const int rank = flank_slot_rank(actor, anchor, classify);
    double side = (rank & 1) == 0 ? 1.0 : -1.0;
    double offset = profile->flank_offset * scale * (rank >= 2 ? profile->wide_scale : 1.0);

    /* Perpendicular unit vector to the Anchor->Aya line. */
    const double perp_x = anchor_z / anchor_distance;
    const double perp_z = -anchor_x / anchor_distance;

    /* Ambushers bias their flank direction away from Aya's front aim vector. */
    if (profile->blindside_bias) {
        const double yaw = ((double)target->rot_y) * (2.0 * PE_AI_PI / 4096.0);
        const double fwd_x = sin(yaw);
        const double fwd_z = cos(yaw);
        const double dot_pos = perp_x * fwd_x + perp_z * fwd_z;
        if (fabs(dot_pos) > 0.2)
            side = dot_pos > 0.0 ? -1.0 : 1.0;
    }

    double dx = offset * side * perp_x;
    double dz = offset * side * perp_z;

    /* Zone Controllers add a mild outward standoff bias if crowded close to Aya. */
    if (profile->standoff_dist > 0.0 && distance < profile->standoff_dist && distance > 1.0) {
        const double push = profile->standoff_push * scale;
        dx += push * (x / distance);
        dz += push * (z / distance);
    }

    const double next_x = (double)actor->pos_x + dx * 65536.0;
    const double next_z = (double)actor->pos_z + dz * 65536.0;
    if (next_x < INT32_MIN || next_x > INT32_MAX || next_z < INT32_MIN || next_z > INT32_MAX)
        return 0;
    *out_x = (int)next_x;
    *out_z = (int)next_z;
    return 1;
}

int pe_ai_spread_waypoint(const FieldActor *actor, const FieldActor *target, PeAiClassify classify,
                          int *out_x, int *out_z)
{
    return pe_ai_propose_waypoint(actor, target, classify, pe_ai_profile(PE_AI_ARCH_RUSHER), 1.0, out_x, out_z);
}
