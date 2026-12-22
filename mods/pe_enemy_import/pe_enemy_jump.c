/* An enemy's jump as data (pe_enemy_jump.h): RE-Play's own code, for any source game's numbers. */
#include "pe_enemy_jump.h"

#include <string.h>

/* off the ground: its height, speeds and their changes as the jump gives them */
static void pe_jump_leave(const PeJump *j, PeJumpState *s, double dist, double coin) {
    s->up = 1;
    s->rise += j->rise;
    int spd = j->spd;
    if (j->spd_div > 0) {
        spd = (int)((dist - j->spd_short) / j->spd_div);
        if (spd > j->spd_high) spd = j->spd_high;
        if (spd < j->spd_low && (!j->spd_low_coin || coin < 0.5)) spd = j->spd_low;
        if (spd < 0) spd = 0;
    }
    s->spd = spd;
    s->spd_y = j->spd_y;
    s->add = j->add;
    s->add_y = j->add_y;
    s->add_y_step = j->add_y_step;
}

int pe_jump_start(const PeJump *j, PeJumpState *s, int has_windup, double dist, double coin) {
    memset(s, 0, sizeof *s);
    s->add = j->windup_add;
    s->phase = s->was = PE_JUMP_WINDUP;
    if (has_windup) return PE_JUMP_KEEP;
    pe_jump_leave(j, s, dist, coin);
    s->phase = s->was = PE_JUMP_AIR;
    return PE_JUMP_PLAY_AIR;
}

int pe_jump_step(const PeJump *j, PeJumpState *s, int frame, int clip_done, double dist, double coin) {
    int play = PE_JUMP_KEEP;
    s->was = s->phase;
    switch (s->phase) {
    case PE_JUMP_WINDUP:
        if (!s->up && j->takeoff_frame >= 0 && frame >= j->takeoff_frame) pe_jump_leave(j, s, dist, coin);
        if (clip_done) {
            if (!s->up) pe_jump_leave(j, s, dist, coin);
            s->phase = PE_JUMP_AIR;
            play = PE_JUMP_PLAY_AIR;
        }
        break;
    case PE_JUMP_AIR:
        if (j->fall_on_drop ? s->spd_y > 0 : clip_done) {
            s->phase = PE_JUMP_FALL;
            if (j->hold_frame < 0) play = PE_JUMP_PLAY_FALL;
        }
        break;
    case PE_JUMP_FALL:
        if (s->rise >= j->land_below) break;
        if (j->land_stop) s->spd = 0, s->add = 0;
        else s->add = j->land_add;
        s->spd_y = s->add_y = s->add_y_step = 0;
        s->rise = 0;
        s->phase = PE_JUMP_LAND;
        play = PE_JUMP_PLAY_LAND;
        break;
    case PE_JUMP_LAND:
        if (clip_done) s->phase = PE_JUMP_DONE;
        break;
    default:
        s->phase = PE_JUMP_DONE;
        break;
    }
    /* each frame: up or down, forward by the speed it had, then the speeds change */
    s->rise -= s->spd_y;
    s->moved = s->spd;
    s->spd += s->add;
    s->spd_y += s->add_y;
    s->add_y += s->add_y_step;
    if (s->spd < 0) s->add = 0, s->spd = 0;
    if (s->phase == PE_JUMP_DONE) play = PE_JUMP_PLAY_IDLE;
    return play;
}

int pe_jump_bite_open(const PeJump *j, const PeJumpState *s, int frame) {
    for (int k = 0; k < PE_JUMP_BITES && j->bite[k].phase; k++) {
        const PeJumpBite *b = &j->bite[k];
        if ((s->bitten >> k & 1) || b->phase != s->was) continue;
        if (b->to >= b->from && (frame < b->from || frame > b->to)) continue;
        if (b->below && s->rise >= b->below) continue;
        return k;
    }
    return -1;
}

void pe_jump_bit(PeJumpState *s, int bite) {
    if (bite >= 0 && bite < PE_JUMP_BITES) s->bitten |= 1 << bite;
}

const char *pe_jump_clip_name(int phase) {
    switch (phase) {
    case PE_JUMP_WINDUP: return "leap_start";
    case PE_JUMP_AIR: return "leap";
    case PE_JUMP_FALL: return "leap_fall";
    case PE_JUMP_LAND: return "leap_land";
    default: return NULL;
    }
}

int pe_jump_bite_damage(const PeJumpBite *b, int life) {
    return b->split && life < b->split ? b->damage_low : b->damage;
}
