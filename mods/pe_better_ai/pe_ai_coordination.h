#ifndef PE_AI_COORDINATION_H
#define PE_AI_COORDINATION_H

#include "pe1/field_actor.h"

enum {
    PE_AI_APPROACHING = 1,
    PE_AI_ATTACKING = 2,
    PE_AI_COVERS_STRIKE = 4
};

/* Adapters interpret native states. Unknown actors return zero. */
typedef unsigned (*PeAiClassify)(const FieldActor *actor);

int pe_ai_attack_should_wait(const FieldActor *actor, int player_recovering, PeAiClassify classify);
int pe_ai_attack_in_range(const FieldActor *actor, const FieldActor *target, unsigned max_distance);
int pe_ai_spread_waypoint(const FieldActor *actor, const FieldActor *target, PeAiClassify classify,
                          int *x, int *z);

#endif
