#include <math.h>
#include <stddef.h>
#include <stdint.h>

#include "pe_ai_coordination.h"
#include "pe1/battle_runtime.h"
#include "pe1/battle_start.h"
#include "pe1/player_entity.h"

#define PE_AI_PI 3.14159265358979323846

/* Data-driven archetype profiles (Phase 2B + Tactical Commitment Layer).
 * Tuning feel or adding a role requires editing only this table. */
static const PeAiProfile s_profiles[PE_AI_ARCH_COUNT] = {
    [PE_AI_ARCH_RUSHER] = {
        .flank_offset = 500.0,
        .min_dist = 380.0,
        .max_dist = 1900.0,
        .standoff_dist = 0.0,
        .standoff_push = 0.0,
        .wide_scale = 1.15,
        .windup_stagger = 12,
        .stagger_jitter = 3,
        .commit_frames = 150,
        .blindside_bias = 0,
        .weight_direct = 20,
        .weight_tight = 50,
        .weight_wide = 30,
        .weight_hold = 0,
    },
    [PE_AI_ARCH_CONTROLLER] = {
        .flank_offset = 650.0,
        .min_dist = 450.0,
        .max_dist = 2100.0,
        .standoff_dist = 650.0,
        .standoff_push = 180.0,
        .wide_scale = 1.20,
        .windup_stagger = 18,
        .stagger_jitter = 4,
        .commit_frames = 180,
        .blindside_bias = 0,
        .weight_direct = 10,
        .weight_tight = 30,
        .weight_wide = 40,
        .weight_hold = 20,
    },
    [PE_AI_ARCH_SKIRMISHER] = {
        .flank_offset = 720.0,
        .min_dist = 450.0,
        .max_dist = 2200.0,
        .standoff_dist = 0.0,
        .standoff_push = 0.0,
        .wide_scale = 1.20,
        .windup_stagger = 18,
        .stagger_jitter = 4,
        .commit_frames = 120,
        .blindside_bias = 0,
        .weight_direct = 10,
        .weight_tight = 25,
        .weight_wide = 65,
        .weight_hold = 0,
    },
    [PE_AI_ARCH_AMBUSHER] = {
        .flank_offset = 560.0,
        .min_dist = 400.0,
        .max_dist = 2000.0,
        .standoff_dist = 0.0,
        .standoff_push = 0.0,
        .wide_scale = 1.15,
        .windup_stagger = 14,
        .stagger_jitter = 3,
        .commit_frames = 160,
        .blindside_bias = 1,
        .weight_direct = 15,
        .weight_tight = 45,
        .weight_wide = 40,
        .weight_hold = 0,
    },
};

/* Data-driven intensity presets exposed under F1 -> Better AI -> Intensity.
 * Adding a new preset requires only adding an enum value and one row here. */
static const PeAiIntensityConfig s_intensities[PE_AI_INTENSITY_COUNT] = {
    [PE_AI_INTENSITY_BALANCED] = {
        .name = "Balanced",
        .flank_scale = 1.0,
        .stagger_scale = 1.0,
        .commit_scale = 1.0,
        .direct_weight_scale = 1.0,
        .min_stagger = 4,
    },
    [PE_AI_INTENSITY_AGGRESSIVE] = {
        .name = "Aggressive",
        .flank_scale = 1.18,
        .stagger_scale = 0.65,
        .commit_scale = 0.75,
        .direct_weight_scale = 1.40,
        .min_stagger = 3,
    },
};

static PeAiIntensity s_intensity = PE_AI_INTENSITY_BALANCED;
static uint32_t s_battle_seed = 0x9e3779b9u;

void pe_ai_set_intensity(PeAiIntensity intensity)
{
    s_intensity = (unsigned)intensity < PE_AI_INTENSITY_COUNT ? intensity : PE_AI_INTENSITY_BALANCED;
}

const PeAiIntensityConfig *pe_ai_intensity_config(PeAiIntensity intensity)
{
    if ((unsigned)intensity >= PE_AI_INTENSITY_COUNT)
        return &s_intensities[PE_AI_INTENSITY_BALANCED];
    return &s_intensities[intensity];
}

static uint32_t mix32(uint32_t x)
{
    x ^= x >> 16;
    x *= 0x85ebca6bu;
    x ^= x >> 13;
    x *= 0xc2b2ae35u;
    x ^= x >> 16;
    return x;
}

void pe_ai_reset_battle(int room)
{
    uint32_t h = mix32((uint32_t)room ^ 0x9e3779b9u);
    if (g_PlayerEntity) {
        h = mix32(h ^ (uint32_t)(g_PlayerEntity->pos_x >> 16));
        h = mix32(h ^ (uint32_t)(g_PlayerEntity->pos_z >> 16));
    }
    for (const FieldActor *a = g_FieldActorListHead; a; a = a->next) {
        if (a == g_PlayerEntity)
            continue;
        h = mix32(h ^ ((uint32_t)a->sub_id << 16) ^ (uint32_t)(a->pos_x >> 16));
        h = mix32(h ^ (uint32_t)(a->pos_z >> 16));
    }
    s_battle_seed = h ? h : 0x9e3779b9u;
}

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

/* Staggered per-actor commitment epoch so packmates shift tactics
 * asynchronously every ~4-6s instead of jittering frame-to-frame. */
static uint32_t actor_epoch_hash(const FieldActor *actor, const PeAiProfile *profile, uint32_t salt)
{
    const PeAiIntensityConfig *cfg = pe_ai_intensity_config(s_intensity);
    const double scaled = (profile->commit_frames > 0 ? profile->commit_frames : 150) * cfg->commit_scale;
    const uint32_t period = scaled >= 30.0 ? (uint32_t)scaled : 30u;
    const uint32_t frame = g_BattleFrameCounter > 0 ? (uint32_t)g_BattleFrameCounter : 0u;
    const uint32_t slot = (uint32_t)actor->sub_id;
    const uint32_t epoch = (frame + slot * 47u) / period;
    return mix32(s_battle_seed ^ (slot * 0x27d4eb2du) ^ (epoch * 0x165667b1u) ^ (salt * 0x9e3779b9u));
}

static PeAiIntent select_intent(const FieldActor *actor, const PeAiProfile *profile)
{
    const PeAiIntensityConfig *cfg = pe_ai_intensity_config(s_intensity);
    const unsigned direct = (unsigned)((double)profile->weight_direct * cfg->direct_weight_scale + 0.5);
    const unsigned total = direct + profile->weight_tight +
                           profile->weight_wide + profile->weight_hold;
    if (total == 0)
        return PE_AI_INTENT_FLANK_TIGHT;
    unsigned roll = actor_epoch_hash(actor, profile, 1u) % total;
    if (roll < direct)
        return PE_AI_INTENT_DIRECT;
    roll -= direct;
    if (roll < profile->weight_tight)
        return PE_AI_INTENT_FLANK_TIGHT;
    roll -= profile->weight_tight;
    if (roll < profile->weight_wide)
        return PE_AI_INTENT_FLANK_WIDE;
    return PE_AI_INTENT_HOLD_RANGE;
}

int pe_ai_windup_stagger(const FieldActor *actor, const PeAiProfile *profile)
{
    if (!profile)
        return 12;
    const PeAiIntensityConfig *cfg = pe_ai_intensity_config(s_intensity);
    int stagger = (int)((double)profile->windup_stagger * cfg->stagger_scale + 0.5);
    if (profile->stagger_jitter > 0) {
        const unsigned span = (unsigned)(2 * profile->stagger_jitter + 1);
        const int delta = (int)(actor_epoch_hash(actor, profile, 3u) % span) - profile->stagger_jitter;
        stagger += delta;
    }
    return stagger < cfg->min_stagger ? cfg->min_stagger : stagger;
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

    const PeAiIntent intent = select_intent(actor, profile);
    if (intent == PE_AI_INTENT_DIRECT)
        return 0;

    const double x = ((double)actor->pos_x - target->pos_x) / 65536.0;
    const double z = ((double)actor->pos_z - target->pos_z) / 65536.0;
    const double anchor_x = ((double)anchor->pos_x - target->pos_x) / 65536.0;
    const double anchor_z = ((double)anchor->pos_z - target->pos_z) / 65536.0;
    const double distance = hypot(x, z);
    const double anchor_distance = hypot(anchor_x, anchor_z);
    if (distance < profile->min_dist || distance > profile->max_dist || anchor_distance < 80.0)
        return 0;

    /* Assign pincer slot with a per-battle mirror bit so packs don't always open left-first. */
    const int rank = flank_slot_rank(actor, anchor, classify);
    const double mirror = (s_battle_seed & 1u) ? -1.0 : 1.0;
    double side = ((rank & 1) == 0 ? 1.0 : -1.0) * mirror;

    /* Intent arc scale + intensity preset scale + subtle continuous variance (0.90..1.10). */
    const PeAiIntensityConfig *cfg = pe_ai_intensity_config(s_intensity);
    const double intent_scale = intent == PE_AI_INTENT_FLANK_TIGHT ? 0.75
                              : intent == PE_AI_INTENT_FLANK_WIDE  ? 1.20 : 0.90;
    const double micro_var = 0.90 + 0.20 * ((double)(actor_epoch_hash(actor, profile, 2u) & 255u) / 255.0);
    const double offset = profile->flank_offset * cfg->flank_scale * scale * intent_scale * micro_var *
                          (rank >= 2 ? profile->wide_scale : 1.0);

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

    /* Zone Controllers add outward standoff bias if crowded close to Aya (stronger on HOLD_RANGE). */
    if (profile->standoff_dist > 0.0 && distance < profile->standoff_dist && distance > 1.0) {
        const double hold_mult = intent == PE_AI_INTENT_HOLD_RANGE ? 1.5 : 1.0;
        const double push = profile->standoff_push * scale * hold_mult;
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
