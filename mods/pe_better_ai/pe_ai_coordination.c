#include <math.h>
#include <stddef.h>
#include <stdint.h>

#include "pe_ai_coordination.h"
#include "pe1/battle_runtime.h"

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

int pe_ai_attack_should_wait(const FieldActor *actor, int player_recovering, PeAiClassify classify)
{
    if (!player_recovering)
        return 0;
    for (const FieldActor *other = g_FieldActorListHead; other; other = other->next) {
        if (other != actor && (classify(other) & PE_AI_COVERS_STRIKE) && live_battle_actor(other))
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

int pe_ai_spread_waypoint(const FieldActor *actor, const FieldActor *target, PeAiClassify classify,
                          int *out_x, int *out_z)
{
    const FieldActor *lead = NULL;
    const FieldActor *flanker = NULL;
    for (const FieldActor *other = g_FieldActorListHead; other; other = other->next) {
        const unsigned state = classify(other);
        if (!state || !live_battle_actor(other))
            continue;
        if (state & PE_AI_ATTACKING)
            lead = other;
        else if ((state & PE_AI_APPROACHING) && (!flanker || other->sub_id < flanker->sub_id))
            flanker = other;
    }
    if (!lead || flanker != actor)
        return 0;

    /* Offset one approaching enemy on its current side of the attack line.
     * The adapter lets the native engine validate and follow the waypoint. */
    double x = ((double)actor->pos_x - target->pos_x) / 65536.0;
    double z = ((double)actor->pos_z - target->pos_z) / 65536.0;
    double lead_x = ((double)lead->pos_x - target->pos_x) / 65536.0;
    double lead_z = ((double)lead->pos_z - target->pos_z) / 65536.0;
    double distance = hypot(x, z);
    double lead_distance = hypot(lead_x, lead_z);
    if (distance < 500 || distance > 1900 || lead_distance < 100 ||
        x * lead_x + z * lead_z < 0.5 * distance * lead_distance)
        return 0;

    double side = x * lead_z - z * lead_x >= 0 ? 1.0 : -1.0;
    double next_x = actor->pos_x + 500.0 * 65536.0 * side * lead_z / lead_distance;
    double next_z = actor->pos_z - 500.0 * 65536.0 * side * lead_x / lead_distance;
    if (next_x < INT32_MIN || next_x > INT32_MAX || next_z < INT32_MIN || next_z > INT32_MAX)
        return 0;
    *out_x = (int)next_x;
    *out_z = (int)next_z;
    return 1;
}
