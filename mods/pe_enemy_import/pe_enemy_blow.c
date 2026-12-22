/* The shared rules for an enemy's blow (pe_enemy_blow.h): RE-Play's own code. */
#include "pe_enemy_blow.h"

int pe_blow_damage(const PeBlow *b, int life) {
    if (b->kill_below && life < b->kill_below) return PE_BLOW_KILLS;
    if (b->down_to && life > b->down_to + b->damage) return life - b->down_to;
    return b->damage;
}

int pe_anim_marked(const PeEnemyAnim *an) {
    for (int k = 0; an->event && k < an->frames; k++)
        if (an->event[k] & PE_ENEMY_EVENT_HIT) return 1;
    return 0;
}

int pe_blow_window(const PeBlow *b, const PeEnemyAnim *an, int frame, int count, int hit) {
    if (!b->marked) return count >= b->from && count <= b->to;
    if (pe_anim_marked(an)) return frame >= 0 && frame < an->frames && (an->event[frame] & PE_ENEMY_EVENT_HIT);
    return hit >= 0 && frame >= hit && frame <= hit + 2;
}
