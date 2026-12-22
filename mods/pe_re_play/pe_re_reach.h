#ifndef PE_RE_REACH_H
#define PE_RE_REACH_H

/* Enemies that come at the player through the room itself: arms that reach out of a wall or a boarded
 * window, a zombie climbing in through a window when the scene lets it, a zombie at a window grabbing
 * through it, birds the room's script sends flying in. The field follows each one frame by frame (pe_re_scd.c); what differs from game to game
 * is only which kinds do it and the numbers, so each game lists its own here. RE-Play's own code and
 * numbers, written to how RE2's enemy routines behave (EM2D for the arms, EM10 for the zombies). */

#include <stdint.h>

/* Arms in a wall. Hidden in it at first; once the player comes near and in front, out at its spot
 * (or, a little further off and squarely in front, breaking through first), then reaching, turned
 * toward the player within a limit of its wall's own facing. A hand close enough swings; close enough
 * on the swing, it takes hold of the player until enough key presses free her, then draws back into
 * the wall for good. */
typedef struct PeReWallArmRule {
    uint8_t kind;                    /* the enemy's kind */
    uint8_t bank;                    /* PE_RE_CLIP_* its moves are in */
    uint8_t arm_part[2];             /* the model has two arms, one each side: each one's first part */
    uint8_t arm_parts;               /* how many parts an arm has */
    uint8_t hand;                    /* the hand, counted from the arm's first part */
    uint8_t side_bit;                /* the bit of its type that picks the side (the other arm is hidden) */
    uint8_t wait_mask;               /* hidden this many frames at first, at random (a mask) */
    int16_t inset;                   /* how far back from its spot it hides, into the wall */
    int16_t hand_ahead;              /* without the host's hand: taken as this far in front of the body */
    uint16_t out_range, out_arc;     /* the player this near and within this turn of its facing: out */
    uint16_t burst_range, burst_arc; /* ... or this near and within this turn: it breaks through first */
    uint8_t burst_move, burst_steps; /* the move it breaks through with; it pushes on for its first frames */
    int16_t burst_step;              /* how far each of those */
    uint8_t reach_move[2];           /* reaching: one of these, at random */
    uint8_t reach_min, reach_mask;   /* reaching this many frames, plus random 0 to the mask */
    int16_t reach_turn, reach_limit; /* turning toward the player this much a frame, so far from its wall */
    uint16_t swing_range;            /* the hand this near the player: it swings */
    uint8_t swing_move;
    int16_t swing_turn;
    uint16_t grab_range;             /* on the swing, the hand this near: it takes hold */
    uint8_t grab_frame;              /* ... from this frame of the swing on */
    uint8_t hold_move;               /* holding (and waiting while another holds her) */
    int16_t hold_time;               /* the hold's time; each frame takes 1 off, 2 more with a key pressed */
    uint32_t free_keys;              /* the keys that count (the game's key bits) */
    uint8_t cooldown;                /* frames after a hold before any arm may take hold again */
    uint8_t pull_move;               /* drawing back */
    int16_t pull_step;               /* how far back each frame */
    int16_t sound_bank;              /* its sounds' bank (the game's number), -1 none */
    uint8_t se_out, se_out_gap;      /* coming out (not the first time), at most once in so many frames */
    uint8_t se_reach[2];             /* reaching: half the time, one of these */
    uint8_t se_hold[2];              /* each time the hold's move starts again: one of these */
    uint8_t se_pull;                 /* drawing back */
} PeReWallArmRule;

/* A zombie placed to come in through a window: it holds on the room's first move until the scene sets
 * its release bit, then plays that move with its travel, and from its end walks after the player. */
typedef struct PeReBreakInRule {
    uint8_t kind_lo, kind_hi;        /* the kinds */
    uint8_t type, type_mask;         /* its type, as (Type & mask) */
    uint16_t release;                /* the Sce_free0 bit that lets it go */
    uint16_t held;                   /* the type's bit that holds it for the scene, cleared at the end */
    uint8_t move;                    /* the room's move it comes in on */
    uint8_t then;                    /* the type it walks after the player as (replacing type_mask's bits) */
} PeReBreakInRule;

/* A zombie the scene has at a window: walking into the wall while its Sce_free0 says so, it reaches
 * through: turned toward the direction Sce_free0 names, then the room's moves in turn, for a while,
 * then back to walking. */
typedef struct PeReWindowReachRule {
    uint8_t kind_lo, kind_hi;
    uint16_t when;                   /* Sce_free0 bits that send it reaching at a wall */
    uint16_t wide;                   /* ... and the one that picks the further moves at random */
    uint16_t dir_mask;               /* where it turns to, from Sce_free0 */
    int16_t turn;                    /* turning this much a frame */
    uint8_t turn_move;               /* its own move while it turns (from its walk's) */
    uint8_t base[3];                 /* the room's moves: base[n] + random 0 or 1 (n 0, or 1 or 2 when wide) */
    uint8_t frame_mask;              /* each starts at a random frame up to this mask */
    uint8_t min, mask;               /* reaching this many frames, plus random 0 to the mask */
    uint16_t reaching;               /* Sce_free1 bit set while it reaches */
    uint16_t reached;                /* Sce_free1 bit set on frames its move marks */
} PeReWindowReachRule;

/* A flyer the scene places (its type's `held` bit) to come in by the room's script, one of three
 * forms picked by its type's low bits; each waits for its own Sce_free0 bit (cleared when taken).
 * Perched: on its resting move until then, then awake like any of its kind. Rushing: off on its flying
 * move, climbing a little, turned toward two set points of the room in turn for so many frames each
 * (its wing sound as it sets off and at the second), then free. Crashing in: out of sight until then,
 * then shown flying straight on its flying move, slowing each frame, then free. Any other flyer of the
 * kind wakes with the player within `wake_range`. */
typedef struct PeReFlyInRule {
    uint8_t kind;
    uint8_t bank;                    /* PE_RE_CLIP_* its moves are in */
    uint16_t held;                   /* the type's bit that places it for the scene */
    uint8_t form_mask;               /* type & mask picks the form */
    uint8_t perch_form, rush_form, crash_form;
    uint16_t perch_release, rush_release, crash_release;   /* the Sce_free0 bit each waits for */
    uint8_t perch_move, fly_move;
    int16_t sound_bank;              /* its sounds' bank (the game's number), -1 none */
    uint8_t se_wing;
    int16_t rush_speed, rush_climb;  /* forward and up (negative) each frame */
    int16_t rush_turn;               /* turning toward each point this much a frame */
    int16_t rush_point[2][2];        /* x, z */
    uint8_t rush_frames[2];          /* frames toward each */
    int16_t crash_speed, crash_slow; /* forward each frame at first, less this each frame */
    uint8_t crash_frames;
    uint16_t wake_range;
} PeReFlyInRule;

typedef struct PeReReachRules {
    const char *game;
    const PeReWallArmRule *arm;
    int arms;
    const PeReBreakInRule *break_in;
    int break_ins;
    const PeReWindowReachRule *window;
    int windows;
    const PeReFlyInRule *fly_in;
    int fly_ins;
} PeReReachRules;

/* `game`'s rules, or NULL. */
const PeReReachRules *pe_re_reach_rules(const char *game);
/* The rule for `kind` (and, for a break-in, `type`), or NULL. Safe on a NULL `r`. */
const PeReWallArmRule *pe_re_wall_arm(const PeReReachRules *r, unsigned kind);
const PeReBreakInRule *pe_re_break_in(const PeReReachRules *r, unsigned kind, unsigned type);
const PeReWindowReachRule *pe_re_window_reach(const PeReReachRules *r, unsigned kind);
const PeReFlyInRule *pe_re_fly_in(const PeReReachRules *r, unsigned kind);

extern const PeReReachRules pe_re_reach_re2_rules;         /* RE2's, listed in its game pack */

#endif
