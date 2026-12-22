#ifndef PE_RE_TANK_H
#define PE_RE_TANK_H

/* Tank controls: the source game's own way of walking, by the body and not by the screen. Up walks her
 * the way she faces, down steps her back, left and right turn her, also while she stands. A camera cut
 * then changes nothing about where a held pad takes her. Game-neutral: a host that offers it hands this
 * the pad each frame and walks by what comes back; what differs from game to game is only the numbers,
 * so each game lists its own here. RE-Play's own code, written to match the source game's behaviour.
 *
 * Turns are in 4096ths of a circle a frame, positive to her right. They differ by what she is doing
 * (standing, walking, running, stepping back) and by how hurt she is (fine, caution, danger), as in the
 * source game. A pad's buttons give the turn as listed; a stick past `turn_dead` scales it by how far it
 * is pushed (the game's stick steps), and divides it by that move's stick divisor in place of the
 * button one. */

enum { PE_RE_TANK_STAND, PE_RE_TANK_WALK, PE_RE_TANK_RUN, PE_RE_TANK_BACK, PE_RE_TANK_MOVES };
enum { PE_RE_TANK_FINE, PE_RE_TANK_CAUTION, PE_RE_TANK_DANGER, PE_RE_TANK_CLASSES };

typedef struct PeReTankRule {
    const char *game;
    int turn[PE_RE_TANK_MOVES][PE_RE_TANK_CLASSES]; /* a frame's turn by move and life class */
    int stick_div[PE_RE_TANK_MOVES];  /* a stick's divisor, by move */
    int button_div;                   /* a button's divisor */
    int button_scale;                 /* a button's scale (the stick pushed all the way) */
    int walk_dead;                    /* stick offset (of 128) past which up or down counts */
    int turn_dead;                    /* stick offset past which left or right counts */
    int stick_step;                   /* offset a stick step takes past turn_dead */
    const unsigned char *stick_scale; /* scale by stick step */
    int stick_steps;                  /* steps listed; the last is the stick pushed all the way */
    int life_full;                    /* the game's full life */
    int life_caution;                 /* below this: caution */
    int life_danger;                  /* below this: danger */
    double back_share;                /* a step back as a share of a walk step (RE-Play's own) */
} PeReTankRule;

typedef struct {
    int up, down, left, right;  /* the pad's buttons, 1 held */
    int stick_x, stick_y;       /* the stick's offset from centre (-128..127, y down), 0 for none */
    int running;                /* the host's own step this frame is a run */
    int life, life_max;         /* her life now and its maximum, in the host's own scale; 0 0 for unknown */
    int poisoned;               /* poison counts as caution, as in the source game */
} PeReTankInput;

typedef struct {
    int move;                   /* PE_RE_TANK_STAND, _WALK, _RUN or _BACK */
    int turn;                   /* 4096ths of a circle to turn her this frame, positive to her right */
    int life_class;             /* which column of turns it took */
} PeReTankStep;

/* `game`'s numbers, or NULL when it has none. */
const PeReTankRule *pe_re_tank_rule(const char *game);

/* Her life as the game's own life class. */
int pe_re_tank_life_class(const PeReTankRule *r, int life, int life_max, int poisoned);

/* One frame of the pad. */
PeReTankStep pe_re_tank_step(const PeReTankRule *r, const PeReTankInput *in);

extern const PeReTankRule pe_re_tank_re2_rule;             /* RE2's, listed in its game pack */

#endif
