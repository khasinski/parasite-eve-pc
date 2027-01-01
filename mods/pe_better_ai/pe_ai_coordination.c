#include <math.h>
#include <stddef.h>
#include <stdint.h>

#include "pe_ai_coordination.h"
#include "pe1/battle_runtime.h"
#include "pe1/battle_start.h"
#include "pe1/player_entity.h"

#define PE_AI_PI 3.14159265358979323846
#define PE_AI_ATB_MAX 10000.0

/* Data-driven archetype profiles. All steering behaviors (pincers, ATB reactivity,
 * wounded caution, solo skirmish, anti-clumping, anti-lineup) are configured here. */
static const PeAiProfile s_profiles[PE_AI_ARCH_COUNT] = {
    [PE_AI_ARCH_RUSHER] = {
        .flank_offset = 500.0,
        .min_dist = 380.0,
        .max_dist = 1900.0,
        .standoff_dist = 0.0,
        .standoff_push = 0.0,
        .wide_scale = 1.15,
        .ally_repel_dist = 260.0,
        .line_evade_dist = 200.0,
        .atb_high_scale = 1.05,
        .atb_low_scale = 0.85,
        .wounded_hp_ratio = 0.0,
        .wounded_push = 0.0,
        .solo_flank_scale = 0.0,
        .windup_stagger = 12,
        .stagger_jitter = 3,
        .commit_frames = 150,
        .blindside_bias = 0,
        .weight_direct = 20,
        .weight_tight = 50,
        .weight_wide = 30,
        .weight_hold = 0,
        .behavior_variance = 0.20,
        .atb_react_chance = 75,
        .wounded_retreat_chance = 0,
        .line_evade_chance = 75,
        .side_flip_chance = 25,
    },
    [PE_AI_ARCH_CONTROLLER] = {
        .flank_offset = 650.0,
        .min_dist = 450.0,
        .max_dist = 2100.0,
        .standoff_dist = 650.0,
        .standoff_push = 180.0,
        .wide_scale = 1.20,
        .ally_repel_dist = 300.0,
        .line_evade_dist = 240.0,
        .atb_high_scale = 1.18,
        .atb_low_scale = 0.95,
        .wounded_hp_ratio = 0.35,
        .wounded_push = 140.0,
        .solo_flank_scale = 0.0,
        .windup_stagger = 18,
        .stagger_jitter = 4,
        .commit_frames = 180,
        .blindside_bias = 0,
        .weight_direct = 10,
        .weight_tight = 30,
        .weight_wide = 40,
        .weight_hold = 20,
        .behavior_variance = 0.22,
        .atb_react_chance = 80,
        .wounded_retreat_chance = 70,
        .line_evade_chance = 85,
        .side_flip_chance = 20,
    },
    [PE_AI_ARCH_SKIRMISHER] = {
        .flank_offset = 720.0,
        .min_dist = 450.0,
        .max_dist = 2200.0,
        .standoff_dist = 0.0,
        .standoff_push = 0.0,
        .wide_scale = 1.20,
        .ally_repel_dist = 300.0,
        .line_evade_dist = 240.0,
        .atb_high_scale = 1.18,
        .atb_low_scale = 0.95,
        .wounded_hp_ratio = 0.0,
        .wounded_push = 0.0,
        .solo_flank_scale = 0.55,
        .windup_stagger = 18,
        .stagger_jitter = 4,
        .commit_frames = 120,
        .blindside_bias = 0,
        .weight_direct = 10,
        .weight_tight = 25,
        .weight_wide = 65,
        .weight_hold = 0,
        .behavior_variance = 0.25,
        .atb_react_chance = 80,
        .wounded_retreat_chance = 0,
        .line_evade_chance = 85,
        .side_flip_chance = 35,
    },
    [PE_AI_ARCH_AMBUSHER] = {
        .flank_offset = 560.0,
        .min_dist = 400.0,
        .max_dist = 2000.0,
        .standoff_dist = 0.0,
        .standoff_push = 0.0,
        .wide_scale = 1.15,
        .ally_repel_dist = 260.0,
        .line_evade_dist = 220.0,
        .atb_high_scale = 1.10,
        .atb_low_scale = 0.90,
        .wounded_hp_ratio = 0.35,
        .wounded_push = 120.0,
        .solo_flank_scale = 0.55,
        .windup_stagger = 14,
        .stagger_jitter = 3,
        .commit_frames = 160,
        .blindside_bias = 1,
        .weight_direct = 15,
        .weight_tight = 45,
        .weight_wide = 40,
        .weight_hold = 0,
        .behavior_variance = 0.22,
        .atb_react_chance = 75,
        .wounded_retreat_chance = 65,
        .line_evade_chance = 80,
        .side_flip_chance = 30,
    },
};

/* Data-driven weapon counter-tactics table (fun-first balance):
 * Multi-target weapons (Shotgun, Launcher, Burst/Attack-All mods) intentionally
 * keep packs tight enough for satisfying multi-hits instead of artificially
 * scattering, while still pressuring reloads, slow recovery, and long-range kiting. */
static const PeAiWeaponTactics s_weapon_tactics[PE_AI_WEAPON_COUNT] = {
    [PE_AI_WEAPON_HANDGUN] = {
        .flank_scale = 1.0,
        .standoff_scale = 1.0,
        .stagger_scale = 1.0,
        .repel_scale = 1.0,
        .line_evade_scale = 1.0,
        .react_chance = 100,
    },
    [PE_AI_WEAPON_SHOTGUN] = {
        .flank_scale = 0.95,
        .standoff_scale = 0.85,
        .stagger_scale = 1.0,
        .repel_scale = 0.78,
        .line_evade_scale = 0.65,
        .react_chance = 50,
    },
    [PE_AI_WEAPON_SMG] = {
        .flank_scale = 1.10,
        .standoff_scale = 1.0,
        .stagger_scale = 0.95,
        .repel_scale = 1.05,
        .line_evade_scale = 1.0,
        .react_chance = 75,
    },
    [PE_AI_WEAPON_RIFLE] = {
        .flank_scale = 1.08,
        .standoff_scale = 0.82,
        .stagger_scale = 1.0,
        .repel_scale = 0.95,
        .line_evade_scale = 0.90,
        .react_chance = 55,
    },
    [PE_AI_WEAPON_LAUNCHER] = {
        .flank_scale = 1.0,
        .standoff_scale = 0.80,
        .stagger_scale = 0.88,
        .repel_scale = 0.80,
        .line_evade_scale = 0.70,
        .react_chance = 50,
    },
    [PE_AI_WEAPON_MELEE] = {
        .flank_scale = 0.85,
        .standoff_scale = 0.45,
        .stagger_scale = 1.15,
        .repel_scale = 0.90,
        .line_evade_scale = 0.70,
        .react_chance = 90,
    },
};

/* Data-driven 4x4 cross-archetype synergy matrix: s_synergy[self][partner].
 * Zero-initialized entries mean neutral (1.0x). Adding or tuning any mixed-pack
 * pairing requires editing only one row here. */
static const PeAiSynergy s_synergy[PE_AI_ARCH_COUNT][PE_AI_ARCH_COUNT] = {
    /* Hammer & Anvil: Zone Controller widens crossfire & standoff behind a Rusher. */
    [PE_AI_ARCH_CONTROLLER][PE_AI_ARCH_RUSHER] = {
        .flank_scale = 1.15,
        .standoff_scale = 1.15,
        .stagger_scale = 1.05,
        .force_blindside = 0,
        .opposite_side = 1,
        .react_chance = 80,
    },
    /* Pin & Swoop: Skirmisher sweeps wide opposite a Rusher and syncs follow-up swoops. */
    [PE_AI_ARCH_SKIRMISHER][PE_AI_ARCH_RUSHER] = {
        .flank_scale = 1.16,
        .standoff_scale = 1.0,
        .stagger_scale = 1.15,
        .force_blindside = 0,
        .opposite_side = 1,
        .react_chance = 80,
    },
    /* Distract & Backstab: Ambusher commits to Aya's blind side while Rusher draws fire. */
    [PE_AI_ARCH_AMBUSHER][PE_AI_ARCH_RUSHER] = {
        .flank_scale = 1.14,
        .standoff_scale = 1.0,
        .stagger_scale = 1.05,
        .force_blindside = 1,
        .opposite_side = 0,
        .react_chance = 85,
    },
    /* Crossfire Net: Skirmisher orbits wide opposite a Zone Controller. */
    [PE_AI_ARCH_SKIRMISHER][PE_AI_ARCH_CONTROLLER] = {
        .flank_scale = 1.12,
        .standoff_scale = 1.0,
        .stagger_scale = 1.10,
        .force_blindside = 0,
        .opposite_side = 1,
        .react_chance = 75,
    },
    /* Crossfire Net: Controller holds steady mid-range lane while Skirmisher orbits. */
    [PE_AI_ARCH_CONTROLLER][PE_AI_ARCH_SKIRMISHER] = {
        .flank_scale = 1.05,
        .standoff_scale = 1.10,
        .stagger_scale = 1.0,
        .force_blindside = 0,
        .opposite_side = 0,
        .react_chance = 75,
    },
    /* Frontline Anchor: Rusher tightens direct pressure when backed by ranged/flyer allies. */
    [PE_AI_ARCH_RUSHER][PE_AI_ARCH_CONTROLLER] = {
        .flank_scale = 0.88,
        .standoff_scale = 1.0,
        .stagger_scale = 0.92,
        .force_blindside = 0,
        .opposite_side = 0,
        .react_chance = 75,
    },
    [PE_AI_ARCH_RUSHER][PE_AI_ARCH_SKIRMISHER] = {
        .flank_scale = 0.90,
        .standoff_scale = 1.0,
        .stagger_scale = 0.95,
        .force_blindside = 0,
        .opposite_side = 0,
        .react_chance = 75,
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
    [PE_AI_INTENSITY_RELENTLESS] = {
        .name = "Relentless",
        .flank_scale = 1.30,
        .stagger_scale = 0.45,
        .commit_scale = 0.60,
        .direct_weight_scale = 1.70,
        .min_stagger = 2,
    },
};

static PeAiIntensity s_intensity = PE_AI_INTENSITY_BALANCED;
static int s_intensity_boost = 0;
static uint32_t s_battle_seed = 0x9e3779b9u;

void pe_ai_set_intensity(PeAiIntensity intensity)
{
    s_intensity = (unsigned)intensity < PE_AI_INTENSITY_COUNT ? intensity : PE_AI_INTENSITY_BALANCED;
}

void pe_ai_set_intensity_boost(int delta)
{
    s_intensity_boost = delta;
}

static PeAiIntensity effective_intensity(void)
{
    int level = (int)s_intensity + s_intensity_boost;
    if (level < 0)
        level = 0;
    if (level >= (int)PE_AI_INTENSITY_COUNT)
        level = (int)PE_AI_INTENSITY_COUNT - 1;
    return (PeAiIntensity)level;
}

const PeAiIntensityConfig *pe_ai_intensity_config(PeAiIntensity intensity)
{
    if ((unsigned)intensity >= PE_AI_INTENSITY_COUNT)
        return &s_intensities[PE_AI_INTENSITY_BALANCED];
    return &s_intensities[intensity];
}

const PeAiWeaponTactics *pe_ai_weapon_tactics(PeAiWeaponClass weapon_class)
{
    if ((unsigned)weapon_class >= PE_AI_WEAPON_COUNT)
        return &s_weapon_tactics[PE_AI_WEAPON_HANDGUN];
    return &s_weapon_tactics[weapon_class];
}

const PeAiSynergy *pe_ai_synergy(PeAiArchetype self_arch, PeAiArchetype partner_arch)
{
    static const PeAiSynergy neutral = {1.0, 1.0, 1.0, 0, 0, 0};
    if ((unsigned)self_arch >= PE_AI_ARCH_COUNT || (unsigned)partner_arch >= PE_AI_ARCH_COUNT)
        return &neutral;
    const PeAiSynergy *s = &s_synergy[self_arch][partner_arch];
    return s->react_chance > 0 ? s : &neutral;
}

static int epoch_chance(const FieldActor *actor, const PeAiProfile *profile, uint32_t salt, unsigned percent);

/* Pick the highest-priority active cross-archetype synergy for this actor. */
static const PeAiSynergy *active_pack_synergy(const FieldActor *actor, const PeAiProfile *profile,
                                              const PeAiEnvironment *env)
{
    static const PeAiArchetype priority[] = {
        PE_AI_ARCH_RUSHER, PE_AI_ARCH_CONTROLLER, PE_AI_ARCH_SKIRMISHER, PE_AI_ARCH_AMBUSHER
    };
    if (!env || env->pack_archetypes == 0)
        return NULL;
    for (unsigned i = 0; i < sizeof priority / sizeof priority[0]; ++i) {
        const PeAiArchetype partner = priority[i];
        if (partner == env->self_archetype || !(env->pack_archetypes & (1u << partner)))
            continue;
        const PeAiSynergy *syn = pe_ai_synergy(env->self_archetype, partner);
        if (syn->react_chance > 0 && epoch_chance(actor, profile, 18u + i, syn->react_chance))
            return syn;
    }
    return NULL;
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
    s_intensity_boost = 0;
}

const PeAiProfile *pe_ai_profile(PeAiArchetype archetype)
{
    if ((unsigned)archetype >= PE_AI_ARCH_COUNT)
        return &s_profiles[PE_AI_ARCH_RUSHER];
    return &s_profiles[archetype];
}

static const EnemyCombatant *live_enemy_combatant(const FieldActor *actor)
{
    for (unsigned i = 0; i < sizeof g_BattleEnemySlots / sizeof g_BattleEnemySlots[0]; ++i) {
        const BattleEnemySlot *slot = &g_BattleEnemySlots[i];
        if ((const void *)actor->state == &slot->combatant &&
            slot->active && slot->combatant.hpAlive > 0)
            return &slot->combatant;
    }
    return NULL;
}

static int live_battle_actor(const FieldActor *actor)
{
    return live_enemy_combatant(actor) != NULL;
}

static double actor_hp_ratio(const FieldActor *actor)
{
    const EnemyCombatant *c = live_enemy_combatant(actor);
    if (!c || c->maxHp <= 0)
        return 1.0;
    return (double)c->hp / (double)c->maxHp;
}

static double player_atb_ratio(const FieldActor *target)
{
    if (!target || !target->state)
        return 0.5;
    const Combatant *p = (const Combatant *)target->state;
    const double r = (double)p->atb / PE_AI_ATB_MAX;
    return r < 0.0 ? 0.0 : (r > 1.0 ? 1.0 : r);
}

/* Staggered per-actor commitment epoch so packmates shift tactics
 * asynchronously every ~4-6s instead of jittering frame-to-frame. */
static uint32_t actor_epoch_hash(const FieldActor *actor, const PeAiProfile *profile, uint32_t salt)
{
    const PeAiIntensityConfig *cfg = pe_ai_intensity_config(effective_intensity());
    const double scaled = (profile->commit_frames > 0 ? profile->commit_frames : 150) * cfg->commit_scale;
    const uint32_t period = scaled >= 30.0 ? (uint32_t)scaled : 30u;
    const uint32_t frame = g_BattleFrameCounter > 0 ? (uint32_t)g_BattleFrameCounter : 0u;
    const uint32_t slot = (uint32_t)actor->sub_id;
    const uint32_t epoch = (frame + slot * 47u) / period;
    return mix32(s_battle_seed ^ (slot * 0x27d4eb2du) ^ (epoch * 0x165667b1u) ^ (salt * 0x9e3779b9u));
}

/* Reusable per-epoch variance helpers (stateless, zero native RNG pollution). */
static double epoch_factor(const FieldActor *actor, const PeAiProfile *profile, uint32_t salt, double variance)
{
    if (variance <= 0.0)
        return 1.0;
    const double unit = (double)(actor_epoch_hash(actor, profile, salt) & 255u) / 255.0;
    return 1.0 + (2.0 * unit - 1.0) * variance;
}

static int epoch_chance(const FieldActor *actor, const PeAiProfile *profile, uint32_t salt, unsigned percent)
{
    if (percent >= 100u)
        return 1;
    if (percent == 0u)
        return 0;
    return (actor_epoch_hash(actor, profile, salt) % 100u) < percent;
}

static PeAiIntent select_intent(const FieldActor *actor, const PeAiProfile *profile)
{
    const PeAiIntensityConfig *cfg = pe_ai_intensity_config(effective_intensity());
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

int pe_ai_windup_stagger_env(const FieldActor *actor, const PeAiProfile *profile,
                             const PeAiEnvironment *env)
{
    if (!profile)
        return 12;
    const PeAiIntensityConfig *cfg = pe_ai_intensity_config(effective_intensity());
    const PeAiWeaponClass wc = env ? env->weapon_class : PE_AI_WEAPON_HANDGUN;
    const PeAiWeaponTactics *wt = pe_ai_weapon_tactics(wc);
    const double weapon_mult = epoch_chance(actor, profile, 15u, wt->react_chance) ? wt->stagger_scale : 1.0;
    const PeAiSynergy *syn = active_pack_synergy(actor, profile, env);
    const double syn_mult = syn ? syn->stagger_scale : 1.0;
    int stagger = (int)((double)profile->windup_stagger * cfg->stagger_scale * weapon_mult * syn_mult + 0.5);
    if (profile->stagger_jitter > 0) {
        const unsigned span = (unsigned)(2 * profile->stagger_jitter + 1);
        const int delta = (int)(actor_epoch_hash(actor, profile, 3u) % span) - profile->stagger_jitter;
        stagger += delta;
    }
    return stagger < cfg->min_stagger ? cfg->min_stagger : stagger;
}

int pe_ai_windup_stagger(const FieldActor *actor, const PeAiProfile *profile)
{
    return pe_ai_windup_stagger_env(actor, profile, NULL);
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
 * closest live approaching packmate to Aya. Also counts total live enemies. */
static const FieldActor *select_pack_anchor(const FieldActor *target, PeAiClassify classify, int *out_live_count)
{
    const FieldActor *attacker = NULL;
    const FieldActor *closest = NULL;
    double best_dist = 1e30;
    int live = 0;
    for (const FieldActor *other = g_FieldActorListHead; other; other = other->next) {
        if (!live_battle_actor(other))
            continue;
        ++live;
        const unsigned state = classify(other);
        if (!state)
            continue;
        if (state & PE_AI_ATTACKING) {
            attacker = other;
        } else if (state & PE_AI_APPROACHING) {
            const double d = planar_dist(other, target);
            if (d < best_dist || (d == best_dist && (!closest || other->sub_id < closest->sub_id))) {
                best_dist = d;
                closest = other;
            }
        }
    }
    if (out_live_count)
        *out_live_count = live;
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

/* Steering Force 1: Anti-clumping repulsion away from nearby live allies. */
static void apply_ally_repulsion(const FieldActor *actor, const PeAiProfile *profile, double scale,
                                 double *io_dx, double *io_dz)
{
    if (profile->ally_repel_dist <= 0.0)
        return;
    const double var = epoch_factor(actor, profile, 10u, profile->behavior_variance);
    const double repel_dist = profile->ally_repel_dist * var;
    const double wx = (double)actor->pos_x / 65536.0 + *io_dx;
    const double wz = (double)actor->pos_z / 65536.0 + *io_dz;
    for (const FieldActor *other = g_FieldActorListHead; other; other = other->next) {
        if (other == actor || !live_battle_actor(other))
            continue;
        const double ox = (double)other->pos_x / 65536.0;
        const double oz = (double)other->pos_z / 65536.0;
        const double rx = wx - ox;
        const double rz = wz - oz;
        const double d = hypot(rx, rz);
        if (d > 1.0 && d < repel_dist) {
            const double push = (repel_dist - d) * 0.75 * scale * var;
            *io_dx += push * (rx / d);
            *io_dz += push * (rz / d);
        }
    }
}

/* Steering Force 2: Anti-lineup evasion off the Aya -> targeted enemy ray. */
static void apply_target_line_evasion(const FieldActor *actor, const FieldActor *target,
                                      const PeAiProfile *profile, double scale, double *io_dx, double *io_dz)
{
    if (profile->line_evade_dist <= 0.0 || g_BattleTargetIndex < 0 || g_BattleTargetIndex >= 7 ||
        !epoch_chance(actor, profile, 11u, profile->line_evade_chance))
        return;
    const BattleEnemySlot *targeted_slot = &g_BattleEnemySlots[g_BattleTargetIndex];
    if (!targeted_slot->active || targeted_slot->combatant.hpAlive <= 0 ||
        (const void *)actor->state == &targeted_slot->combatant)
        return;
    const FieldActor *targeted = NULL;
    for (const FieldActor *a = g_FieldActorListHead; a; a = a->next) {
        if ((const void *)a->state == &targeted_slot->combatant) {
            targeted = a;
            break;
        }
    }
    if (!targeted)
        return;
    const double ray_x = ((double)targeted->pos_x - target->pos_x) / 65536.0;
    const double ray_z = ((double)targeted->pos_z - target->pos_z) / 65536.0;
    const double ray_len = hypot(ray_x, ray_z);
    if (ray_len < 60.0)
        return;
    const double ux = ray_x / ray_len;
    const double uz = ray_z / ray_len;
    const double rel_x = ((double)actor->pos_x - target->pos_x) / 65536.0 + *io_dx;
    const double rel_z = ((double)actor->pos_z - target->pos_z) / 65536.0 + *io_dz;
    const double along = rel_x * ux + rel_z * uz;
    if (along <= 0.0)
        return;
    /* Perpendicular signed distance from the Aya -> targeted ray. */
    const double perp_x = uz;
    const double perp_z = -ux;
    const double signed_perp = rel_x * perp_x + rel_z * perp_z;
    const double var = epoch_factor(actor, profile, 12u, profile->behavior_variance);
    const double evade_dist = profile->line_evade_dist * var;
    if (fabs(signed_perp) < evade_dist) {
        /* Random epoch tiebreak when nearly dead-center on the target ray. */
        double side = fabs(signed_perp) < 20.0
            ? ((actor_epoch_hash(actor, profile, 13u) & 1u) ? 1.0 : -1.0)
            : (signed_perp >= 0.0 ? 1.0 : -1.0);
        const double push = (evade_dist - fabs(signed_perp)) * 0.65 * scale * var;
        *io_dx += push * side * perp_x;
        *io_dz += push * side * perp_z;
    }
}

int pe_ai_propose_waypoint_env(const FieldActor *actor, const FieldActor *target, PeAiClassify classify,
                               const PeAiProfile *profile, const PeAiEnvironment *env, double scale,
                               int *out_x, int *out_z)
{
    static const PeAiEnvironment default_env = {1.0, 0, PE_AI_WEAPON_HANDGUN, 0, PE_AI_ARCH_RUSHER, 0};
    if (!env)
        env = &default_env;
    if (!profile || scale <= 0.0)
        return 0;

    int live_count = 0;
    const FieldActor *anchor = select_pack_anchor(target, classify, &live_count);
    const int is_solo = (live_count <= 1);
    if (!anchor)
        return 0;
    if (anchor == actor && (!is_solo || profile->solo_flank_scale <= 0.0))
        return 0;

    const PeAiIntent intent = select_intent(actor, profile);
    if (intent == PE_AI_INTENT_DIRECT)
        return 0;

    const double x = ((double)actor->pos_x - target->pos_x) / 65536.0;
    const double z = ((double)actor->pos_z - target->pos_z) / 65536.0;
    const double distance = hypot(x, z);
    if (distance < profile->min_dist || distance > profile->max_dist)
        return 0;

    const double ref_x = is_solo ? x : ((double)anchor->pos_x - target->pos_x) / 65536.0;
    const double ref_z = is_solo ? z : ((double)anchor->pos_z - target->pos_z) / 65536.0;
    const double ref_dist = hypot(ref_x, ref_z);
    if (ref_dist < 80.0)
        return 0;

    /* Probabilistic ATB reactivity + wounded caution (organic, non-robotic). */
    const double atb = player_atb_ratio(target);
    const int react_atb = epoch_chance(actor, profile, 4u, profile->atb_react_chance);
    const double atb_mult = !react_atb ? 1.0
                          : atb >= 0.75 ? profile->atb_high_scale * epoch_factor(actor, profile, 5u, profile->behavior_variance * 0.5)
                          : atb <= 0.30 ? profile->atb_low_scale * epoch_factor(actor, profile, 5u, profile->behavior_variance * 0.5)
                          : 1.0;
    const int wounded = profile->wounded_hp_ratio > 0.0 &&
                        actor_hp_ratio(actor) < profile->wounded_hp_ratio &&
                        epoch_chance(actor, profile, 6u, profile->wounded_retreat_chance);
    const double wounded_mult = wounded ? (1.15 * epoch_factor(actor, profile, 7u, profile->behavior_variance * 0.5)) : 1.0;

    /* Corridor clearance & weapon-class/mod tactics (fun-first for multi-target guns). */
    const double corridor_mult = env->corridor_scale > 0.1 ? env->corridor_scale : 1.0;
    const PeAiWeaponTactics *wt = pe_ai_weapon_tactics(env->weapon_class);
    const int react_weapon = epoch_chance(actor, profile, 16u, wt->react_chance);
    const double w_var = react_weapon ? epoch_factor(actor, profile, 17u, profile->behavior_variance * 0.5) : 1.0;
    double weapon_flank = react_weapon ? wt->flank_scale * w_var : 1.0;
    double weapon_standoff = react_weapon ? wt->standoff_scale * w_var : 1.0;
    double weapon_repel = react_weapon ? wt->repel_scale : 1.0;
    double weapon_evade = react_weapon ? wt->line_evade_scale : 1.0;

    /* Preserve satisfying multi-hit clusters when Aya has Burst (0x07) or Attack-All (0x08) tuned onto any gun. */
    if ((env->weapon_traits & PE_AI_WTRAIT_BURST) && env->weapon_class != PE_AI_WEAPON_SHOTGUN) {
        weapon_repel *= 0.82;
        weapon_evade *= 0.70;
    }
    if (env->weapon_traits & PE_AI_WTRAIT_SPREAD_ALL) {
        weapon_flank *= 1.08;
        weapon_standoff *= 0.90;
    }

    /* Cross-archetype pack synergy (Hammer & Anvil, Pin & Swoop, Distract & Backstab, Crossfire Net). */
    const PeAiSynergy *syn = is_solo ? NULL : active_pack_synergy(actor, profile, env);
    const double syn_var = syn ? epoch_factor(actor, profile, 22u, profile->behavior_variance * 0.5) : 1.0;
    const double syn_flank = syn ? syn->flank_scale * syn_var : 1.0;
    const double syn_standoff = syn ? syn->standoff_scale * syn_var : 1.0;

    /* Assign pincer slot with per-battle mirror + per-epoch crossover chance. */
    const int rank = is_solo ? 0 : flank_slot_rank(actor, anchor, classify);
    const double mirror = (s_battle_seed & 1u) ? -1.0 : 1.0;
    const double flip = epoch_chance(actor, profile, 8u, profile->side_flip_chance) ? -1.0 : 1.0;
    double side = ((rank & 1) == 0 ? 1.0 : -1.0) * mirror * flip;
    if (syn && syn->opposite_side)
        side = -mirror;

    /* Intent arc scale + intensity preset + ATB/wounded + corridor/weapon/synergy + epoch variance. */
    const PeAiIntensityConfig *cfg = pe_ai_intensity_config(effective_intensity());
    const double intent_scale = intent == PE_AI_INTENT_FLANK_TIGHT ? 0.75
                              : intent == PE_AI_INTENT_FLANK_WIDE  ? 1.20 : 0.90;
    const double micro_var = epoch_factor(actor, profile, 2u, profile->behavior_variance);
    const double role_scale = is_solo ? (profile->solo_flank_scale * epoch_factor(actor, profile, 9u, profile->behavior_variance))
                            : (rank >= 2 ? profile->wide_scale : 1.0);
    const double offset = profile->flank_offset * cfg->flank_scale * scale * corridor_mult *
                          weapon_flank * syn_flank * intent_scale * micro_var * role_scale *
                          atb_mult * wounded_mult;

    /* Perpendicular unit vector to the reference line. */
    const double perp_x = ref_z / ref_dist;
    const double perp_z = -ref_x / ref_dist;

    /* Ambushers (and solo skirmishers, or Distract & Backstab synergy) bias toward Aya's blind side. */
    if (profile->blindside_bias || is_solo || (syn && syn->force_blindside)) {
        const double yaw = ((double)target->rot_y) * (2.0 * PE_AI_PI / 4096.0);
        const double fwd_x = sin(yaw);
        const double fwd_z = cos(yaw);
        const double dot_pos = perp_x * fwd_x + perp_z * fwd_z;
        if (fabs(dot_pos) > 0.2)
            side = dot_pos > 0.0 ? -1.0 : 1.0;
    }

    /* In a one-sided corridor (wall on one side, open lane on the other), hug the open lane. */
    if (env->preferred_side != 0)
        side = env->preferred_side > 0 ? 1.0 : -1.0;

    double dx = offset * side * perp_x;
    double dz = offset * side * perp_z;

    /* Radial standoff pushback for Zone Controllers & wounded Ambushers (scaled for weapon & synergy). */
    if (distance > 1.0) {
        double push = 0.0;
        if (profile->standoff_dist > 0.0 && distance < profile->standoff_dist)
            push += profile->standoff_push * (intent == PE_AI_INTENT_HOLD_RANGE ? 1.5 : 1.0);
        if (wounded && profile->wounded_push > 0.0)
            push += profile->wounded_push;
        if (push > 0.0) {
            push *= weapon_standoff * syn_standoff * corridor_mult *
                    epoch_factor(actor, profile, 14u, profile->behavior_variance);
            dx += push * scale * (x / distance);
            dz += push * scale * (z / distance);
        }
    }

    /* Composable pack steering forces: anti-clumping + anti-lineup evasion (corridor & weapon scaled). */
    if (!is_solo) {
        apply_ally_repulsion(actor, profile, scale * corridor_mult * weapon_repel, &dx, &dz);
        apply_target_line_evasion(actor, target, profile, scale * corridor_mult * weapon_evade, &dx, &dz);
    }

    const double next_x = (double)actor->pos_x + dx * 65536.0;
    const double next_z = (double)actor->pos_z + dz * 65536.0;
    if (next_x < INT32_MIN || next_x > INT32_MAX || next_z < INT32_MIN || next_z > INT32_MAX)
        return 0;
    *out_x = (int)next_x;
    *out_z = (int)next_z;
    return 1;
}

int pe_ai_propose_waypoint(const FieldActor *actor, const FieldActor *target, PeAiClassify classify,
                           const PeAiProfile *profile, double scale, int *out_x, int *out_z)
{
    return pe_ai_propose_waypoint_env(actor, target, classify, profile, NULL, scale, out_x, out_z);
}

int pe_ai_landing_spot(const FieldActor *actor, const FieldActor *target, const PeAiProfile *profile,
                       int home_x, int home_z, unsigned candidate, int *out_x, int *out_z)
{
    /* Widest turn first, then the other side, then smaller turns for tight rooms. */
    static const double turns[] = {1.0, -1.0, 0.65, -0.65, 0.35, -0.35};
    if (!profile || candidate >= sizeof turns / sizeof turns[0])
        return 0;
    const double hx = ((double)home_x - target->pos_x) / 65536.0;
    const double hz = ((double)home_z - target->pos_z) / 65536.0;
    const double home_dist = hypot(hx, hz);
    if (home_dist < 1.0 || home_dist > profile->max_dist)
        return 0;
    /* Aya may have walked up to the old spot: land no closer than the archetype keeps. */
    const double dist = home_dist < profile->min_dist ? profile->min_dist : home_dist;

    /* Salts 30-31 are this function's own, so its rolls don't follow the steering ones. */
    const double side = (actor_epoch_hash(actor, profile, 30u) & 1u) ? 1.0 : -1.0;
    const double angle = PE_AI_PI / 3.0 * turns[candidate] * side *
                         epoch_factor(actor, profile, 31u, profile->behavior_variance);
    const double c = cos(angle), s = sin(angle);
    const double x = (hx * c - hz * s) * dist / home_dist;
    const double z = (hx * s + hz * c) * dist / home_dist;

    for (const FieldActor *other = g_FieldActorListHead; other; other = other->next) {
        if (other == actor || !live_battle_actor(other))
            continue;
        const double ox = ((double)other->pos_x - target->pos_x) / 65536.0;
        const double oz = ((double)other->pos_z - target->pos_z) / 65536.0;
        if (hypot(x - ox, z - oz) < profile->ally_repel_dist)
            return -1;
    }
    const double next_x = target->pos_x + x * 65536.0;
    const double next_z = target->pos_z + z * 65536.0;
    if (next_x < INT32_MIN || next_x > INT32_MAX || next_z < INT32_MIN || next_z > INT32_MAX)
        return -1;
    *out_x = (int)next_x;
    *out_z = (int)next_z;
    return 1;
}

int pe_ai_spread_waypoint(const FieldActor *actor, const FieldActor *target, PeAiClassify classify,
                          int *out_x, int *out_z)
{
    return pe_ai_propose_waypoint(actor, target, classify, pe_ai_profile(PE_AI_ARCH_RUSHER), 1.0, out_x, out_z);
}
