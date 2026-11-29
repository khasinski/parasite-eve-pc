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

typedef struct PeAiProfile {
    double flank_offset;     /* base lateral offset in field units */
    double min_dist;         /* stop flanking closer than this to commit cleanly */
    double max_dist;         /* do not flank beyond this engagement band */
    double standoff_dist;    /* radial pushback threshold for ranged controllers (0 = none) */
    double standoff_push;    /* radial pushback amount in field units */
    double wide_scale;       /* lateral multiplier for 3rd+ flanker (wide support) */
    int windup_stagger;      /* base pre-hit windup stagger cap in battle frames */
    int stagger_jitter;      /* +/- frame variance on windup stagger */
    int commit_frames;       /* tactical commitment window in battle frames */
    int blindside_bias;      /* nonzero: bias lateral side toward Aya's rear hemisphere */
    unsigned weight_direct;  /* relative intent weight: direct rush */
    unsigned weight_tight;   /* relative intent weight: tight cut-in flank (0.75x) */
    unsigned weight_wide;    /* relative intent weight: wide sweep flank (1.20x) */
    unsigned weight_hold;    /* relative intent weight: ranged standoff hold */
} PeAiProfile;

/* Adapters interpret native states. Unknown actors return zero. */
typedef unsigned (*PeAiClassify)(const FieldActor *actor);

void pe_ai_reset_battle(int room);
void pe_ai_set_intensity(PeAiIntensity intensity);
const PeAiIntensityConfig *pe_ai_intensity_config(PeAiIntensity intensity);
const PeAiProfile *pe_ai_profile(PeAiArchetype archetype);
int pe_ai_windup_stagger(const FieldActor *actor, const PeAiProfile *profile);
int pe_ai_attack_should_wait(const FieldActor *actor, int player_recovering, PeAiClassify classify);
int pe_ai_attack_in_range(const FieldActor *actor, const FieldActor *target, unsigned max_distance);
int pe_ai_propose_waypoint(const FieldActor *actor, const FieldActor *target, PeAiClassify classify,
                           const PeAiProfile *profile, double scale, int *x, int *z);
int pe_ai_spread_waypoint(const FieldActor *actor, const FieldActor *target, PeAiClassify classify,
                          int *x, int *z);

#endif
