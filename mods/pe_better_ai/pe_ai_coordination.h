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

typedef struct PeAiProfile {
    double flank_offset;     /* base lateral offset in field units */
    double min_dist;         /* stop flanking closer than this to commit cleanly */
    double max_dist;         /* do not flank beyond this engagement band */
    double standoff_dist;    /* radial pushback threshold for ranged controllers (0 = none) */
    double standoff_push;    /* radial pushback amount in field units */
    double wide_scale;       /* lateral multiplier for 3rd+ flanker (wide support) */
    int windup_stagger;      /* pre-hit windup stagger cap in battle frames */
    int blindside_bias;      /* nonzero: bias lateral side toward Aya's rear hemisphere */
} PeAiProfile;

/* Adapters interpret native states. Unknown actors return zero. */
typedef unsigned (*PeAiClassify)(const FieldActor *actor);

const PeAiProfile *pe_ai_profile(PeAiArchetype archetype);
int pe_ai_attack_should_wait(const FieldActor *actor, int player_recovering, PeAiClassify classify);
int pe_ai_attack_in_range(const FieldActor *actor, const FieldActor *target, unsigned max_distance);
int pe_ai_propose_waypoint(const FieldActor *actor, const FieldActor *target, PeAiClassify classify,
                           const PeAiProfile *profile, double scale, int *x, int *z);
int pe_ai_spread_waypoint(const FieldActor *actor, const FieldActor *target, PeAiClassify classify,
                          int *x, int *z);

#endif
