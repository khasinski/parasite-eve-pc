/* An enemy's jump in a battle, for any source game: a wind-up, the flight, the fall, the landing, and
 * the blows it can land on the way, all as data (PeJump). This file only keeps the jump's own numbers
 * frame by frame; the host plays the clips it asks for, moves the body by `moved` along its facing,
 * draws it `rise` up and tests a blow that is open against the player.
 *
 * Units are the source's: distances and speeds in its units (a frame's change), frames at its rate
 * (RE: 30 a second). `rise` grows upward. */
#ifndef PE_ENEMY_JUMP_H
#define PE_ENEMY_JUMP_H

enum { PE_JUMP_NONE, PE_JUMP_WINDUP, PE_JUMP_AIR, PE_JUMP_FALL, PE_JUMP_LAND, PE_JUMP_DONE };
/* the clip pe_jump_step asks the host to play from this frame on */
enum { PE_JUMP_KEEP, PE_JUMP_PLAY_AIR, PE_JUMP_PLAY_FALL, PE_JUMP_PLAY_LAND, PE_JUMP_PLAY_IDLE };
/* how an open blow is tested: the player within `near` of the body and `cone_lo` to `cone_hi` off its
 * facing (signed, 4096 a turn), or within `near` of body part `part`'s point `out` along its own x */
enum { PE_JUMP_TEST_BODY = 1, PE_JUMP_TEST_PART };
#define PE_JUMP_BITES 2

typedef struct {
    int phase;               /* the phase it can land in (PE_JUMP_*), 0 ends the list */
    int from, to;            /* source frames of that phase's clip (to < from: every frame) */
    int below;               /* only while `rise` is below this (0: at any height) */
    int test, near, cone_lo, cone_hi, part, out;
    int move;                /* the source move it belongs to, for the host's blow and its log */
    int damage, damage_low, split; /* damage, or damage_low while the player's life is below split */
    int floor;               /* a blow she lives through leaves her at least this (0: no floor) */
} PeJumpBite;

typedef struct {
    int windup_turn, air_turn;  /* turning toward her a frame while it winds up, and once it is up */
    int windup_add;             /* forward speed change a frame before it leaves the ground */
    int takeoff_frame;          /* the wind-up frame it leaves the ground on; -1: once the wind-up ends */
    /* leaving the ground: height added, speeds forward and up (negative is up), their changes a frame,
     * and the up change's own change a frame */
    int rise, spd, spd_y, add, add_y, add_y_step;
    /* with spd_div: forward speed (distance - spd_short) / spd_div, at most spd_high; below spd_low it is
     * raised to it (only on one coin in two with spd_low_coin) */
    int spd_short, spd_div, spd_low, spd_low_coin, spd_high;
    int fall_on_drop;           /* the fall starts once it moves down; 0: once the flight clip ends */
    int hold_frame;             /* falling, it holds this frame of its flight clip; -1: plays its fall clip */
    int land_below;             /* it lands once `rise` is below this */
    int land_stop, land_add;    /* landing: it stops dead, or its forward speed changes by land_add */
    int rest;                   /* frames after a jump before it may jump again */
    PeJumpBite bite[PE_JUMP_BITES];
} PeJump;

typedef struct {
    int phase, up;              /* PE_JUMP_*; whether it has left the ground */
    int rise, spd, spd_y, add, add_y, add_y_step;
    int moved;                  /* this frame's forward step */
    int bitten;                 /* bit k set once bite k has landed */
    int was;                    /* the phase at the start of this frame */
} PeJumpState;

/* Starts a jump. `has_windup` 0: the body has no wind-up clip, so it leaves the ground at once.
 * `dist` is its distance to the player, `coin` a draw in [0, 1). Returns the clip to play
 * (PE_JUMP_PLAY_AIR when it leaves at once, else PE_JUMP_KEEP: the host plays its wind-up). */
int pe_jump_start(const PeJump *j, PeJumpState *s, int has_windup, double dist, double coin);
/* One frame, given the frame of the clip now playing and whether it just ended. Returns the clip to
 * play from now (PE_JUMP_PLAY_*); PE_JUMP_PLAY_IDLE once it is over (phase PE_JUMP_DONE). */
int pe_jump_step(const PeJump *j, PeJumpState *s, int frame, int clip_done, double dist, double coin);
/* The bite open on `frame` of the clip playing this frame, by the phase it began the frame in, its
 * height and the bites already landed: its index, or -1. Mark it with pe_jump_bit once it lands. */
int pe_jump_bite_open(const PeJump *j, const PeJumpState *s, int frame);
void pe_jump_bit(PeJumpState *s, int bite);
/* The name of the clip a body plays in jump phase `phase` ("leap_start", "leap", "leap_fall",
 * "leap_land"), as importers name them; NULL for any other phase. */
const char *pe_jump_clip_name(int phase);
/* The damage bite `b` takes from a player with `life` (out of the source's own full life). */
int pe_jump_bite_damage(const PeJumpBite *b, int life);

#endif
