#ifndef PE_AI_COORDINATION_H
#define PE_AI_COORDINATION_H

#include "pe1/field_actor.h"

enum {
    PE_AI_APPROACHING = 1,
    PE_AI_ATTACKING = 2,
    PE_AI_COVERS_STRIKE = 4,
    PE_AI_WINDUP = 8
};

typedef enum PeAiArchetype {
    PE_AI_ARCH_RUSHER = 0,
    PE_AI_ARCH_CONTROLLER,
    PE_AI_ARCH_SKIRMISHER,
    PE_AI_ARCH_AMBUSHER,
    PE_AI_ARCH_COUNT
} PeAiArchetype;

typedef enum PeAiIntent {
    PE_AI_INTENT_DIRECT = 0,
    PE_AI_INTENT_FLANK_TIGHT,
    PE_AI_INTENT_FLANK_WIDE,
    PE_AI_INTENT_HOLD_RANGE
} PeAiIntent;

typedef enum PeAiIntensity {
    PE_AI_INTENSITY_BALANCED = 0,
    PE_AI_INTENSITY_AGGRESSIVE,
    PE_AI_INTENSITY_RELENTLESS,
    PE_AI_INTENSITY_COUNT
} PeAiIntensity;

typedef struct PeAiIntensityConfig {
    const char *name;           /* label shown in the F1 menu */
    double flank_scale;         /* multiplier on archetype lateral offsets */
    double stagger_scale;       /* multiplier on windup stagger frames */
    double commit_scale;        /* multiplier on tactical commitment window */
    double direct_weight_scale; /* multiplier on direct-rush intent weight */
    int min_stagger;            /* floor on windup stagger frames */
} PeAiIntensityConfig;

typedef enum PeAiWeaponClass {
    PE_AI_WEAPON_HANDGUN = 0,
    PE_AI_WEAPON_SHOTGUN,
    PE_AI_WEAPON_SMG,
    PE_AI_WEAPON_RIFLE,
    PE_AI_WEAPON_LAUNCHER,
    PE_AI_WEAPON_MELEE,
    PE_AI_WEAPON_COUNT
} PeAiWeaponClass;

typedef struct PeAiWeaponTactics {
    double flank_scale;      /* lateral flank multiplier against this weapon */
    double standoff_scale;   /* radial standoff multiplier */
    double stagger_scale;    /* windup stagger multiplier */
    double repel_scale;      /* ally anti-clumping multiplier (strong vs Shotgun/Launcher) */
    double line_evade_scale; /* target-line evasion multiplier */
    unsigned react_chance;   /* % chance per epoch to apply weapon counter-tactics */
} PeAiWeaponTactics;

enum {
    PE_AI_WTRAIT_BURST = 1,      /* Shotgun or MOD_BURST_SPRAY_MULTIPLE_TARGETS (0x07) */
    PE_AI_WTRAIT_AOE = 2,        /* Grenade / Rocket Launcher explosive splash */
    PE_AI_WTRAIT_SPREAD_ALL = 4  /* MOD_ATTACK_ALL_ENEMIES_W_RATE_OF_FIRE (0x08) */
};

typedef struct PeAiSynergy {
    double flank_scale;      /* lateral arc multiplier when paired with partner */
    double standoff_scale;   /* standoff multiplier */
    double stagger_scale;    /* windup stagger multiplier for follow-up timing */
    int force_blindside;     /* nonzero: commit to Aya's rear/blind-side hemisphere */
    int opposite_side;       /* nonzero: prefer opposite side of anchor for crossfire */
    unsigned react_chance;   /* % chance per epoch to engage this synergy */
} PeAiSynergy;

typedef struct PeAiEnvironment {
    double corridor_scale;       /* 1.0 open arena, <1.0 narrow corridor */
    int preferred_side;          /* 0 = neutral, +1 / -1 = open lane when one wall is close */
    PeAiWeaponClass weapon_class;/* Aya's currently equipped weapon class */
    unsigned weapon_traits;      /* bitmask of PE_AI_WTRAIT_* from equipped gun & mods */
    PeAiArchetype self_archetype;/* this actor's archetype */
    unsigned pack_archetypes;    /* bitmask (1u << arch) of other live packmates */
} PeAiEnvironment;

typedef struct PeAiProfile {
    double flank_offset;     /* base lateral offset in field units */
    double min_dist;         /* stop flanking closer than this to commit cleanly */
    double max_dist;         /* do not flank beyond this engagement band */
    double standoff_dist;    /* radial pushback threshold for ranged controllers (0 = none) */
    double standoff_push;    /* radial pushback amount in field units */
    double wide_scale;       /* lateral multiplier for 3rd+ flanker (wide support) */
    double ally_repel_dist;  /* anti-clumping repulsion radius in field units */
    double line_evade_dist;  /* anti-lineup evasion band behind Aya's current target */
    double atb_high_scale;   /* flank multiplier when Aya's ATB >= 75% */
    double atb_low_scale;    /* flank multiplier when Aya's ATB <= 30% */
    double wounded_hp_ratio; /* HP threshold for cautious wounded behavior (0 = none) */
    double wounded_push;     /* extra standoff pushback when wounded */
    double solo_flank_scale; /* subtle flank curve when last enemy standing (0 = direct) */
    int windup_stagger;      /* base pre-hit windup stagger cap in battle frames */
    int stagger_jitter;      /* +/- frame variance on windup stagger */
    int commit_frames;       /* tactical commitment window in battle frames */
    int blindside_bias;      /* nonzero: bias lateral side toward Aya's rear hemisphere */
    unsigned weight_direct;  /* relative intent weight: direct rush */
    unsigned weight_tight;   /* relative intent weight: tight cut-in flank (0.75x) */
    unsigned weight_wide;    /* relative intent weight: wide sweep flank (1.20x) */
    unsigned weight_hold;    /* relative intent weight: ranged standoff hold */
    double behavior_variance;       /* +/- fractional variance on steering forces (e.g. 0.20) */
    unsigned atb_react_chance;      /* % chance per epoch to react to Aya's ATB level */
    unsigned wounded_retreat_chance;/* % chance per epoch for wounded caution (else desperate) */
    unsigned line_evade_chance;     /* % chance per epoch to evade Aya's target ray */
    unsigned side_flip_chance;      /* % chance per epoch to cross over flank side */
} PeAiProfile;

/* Adapters interpret native states. Unknown actors return zero. */
typedef unsigned (*PeAiClassify)(const FieldActor *actor);

void pe_ai_reset_battle(int room);
void pe_ai_set_intensity(PeAiIntensity intensity);
void pe_ai_set_intensity_boost(int delta);
const PeAiIntensityConfig *pe_ai_intensity_config(PeAiIntensity intensity);
const PeAiWeaponTactics *pe_ai_weapon_tactics(PeAiWeaponClass weapon_class);
const PeAiSynergy *pe_ai_synergy(PeAiArchetype self_arch, PeAiArchetype partner_arch);
const PeAiProfile *pe_ai_profile(PeAiArchetype archetype);
int pe_ai_windup_stagger(const FieldActor *actor, const PeAiProfile *profile);
int pe_ai_windup_stagger_env(const FieldActor *actor, const PeAiProfile *profile,
                             const PeAiEnvironment *env);
int pe_ai_attack_should_wait(const FieldActor *actor, int player_recovering, PeAiClassify classify);
int pe_ai_attack_in_range(const FieldActor *actor, const FieldActor *target, unsigned max_distance);
int pe_ai_propose_waypoint_env(const FieldActor *actor, const FieldActor *target, PeAiClassify classify,
                               const PeAiProfile *profile, const PeAiEnvironment *env, double scale,
                               int *x, int *z);
int pe_ai_propose_waypoint(const FieldActor *actor, const FieldActor *target, PeAiClassify classify,
                           const PeAiProfile *profile, double scale, int *x, int *z);
/* Landing spots for a flyer leaving a swoop: its old spot turned around the target. Candidates
 * run from 0 in order of preference: 1 a spot, -1 this one is taken, 0 no more to try. */
int pe_ai_landing_spot(const FieldActor *actor, const FieldActor *target, const PeAiProfile *profile,
                       int home_x, int home_z, unsigned candidate, int *x, int *z);
int pe_ai_spread_waypoint(const FieldActor *actor, const FieldActor *target, PeAiClassify classify,
                          int *x, int *z);

#endif
