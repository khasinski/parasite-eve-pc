/* The player's own clips for how she stands in a battle (re_play_api.h, PeRePlayerState): held by an
 * enemy, struggling, let go, killed while held, killed. Each source game brings its own rules (which
 * move set and which moves, by the enemy's kind and the side it took her from); the rest is shared:
 * playing a first clip once and then the next, looping or holding its last frame. A game with no rules
 * shows nothing, and the host keeps its own pose. Struck by a blow she lives through, she is knocked
 * about, knocked down (lying until she struggles up) or thrown, as the game's rules for that enemy and
 * blow say. RE-Play's own code; RE2's rules follow what its player and enemy routines play (PLAYER.C
 * Pl_die and its damage steps, each enemy's own routines for the player). */
#ifndef PE_RE_REACTION_H
#define PE_RE_REACTION_H

#include <stddef.h>
#include <stdint.h>

#include "pe_imp.h"
#include "re_play_api.h"

#define PE_RE_REACT_NONE 0xFFu
#define PE_RE_REACT_STEPS 6
#define PE_RE_REACT_ANY_BLOW (-1)

enum { PE_RE_REACT_FOE_SUB1, PE_RE_REACT_PLAYER_OWN };
enum { PE_RE_REACT_END_NONE, PE_RE_REACT_END_HOLD, PE_RE_REACT_END_LOOP };
/* A step's flags: from the player's own moves whatever the rule's set; she lies in it (over and over)
 * until she gets up (the game's down time, less for each struggle press); played at twice the speed; at
 * half the speed; from the room's own moves for the player (PeReReactFoe.room_moves), whatever the rule's
 * set. */
enum { PE_RE_STEP_OWN = 1, PE_RE_STEP_LIE = 2, PE_RE_STEP_FAST = 4, PE_RE_STEP_SLOW = 8, PE_RE_STEP_ROOM = 16 };

/* One clip of a rule: its move, from frame `from` up to (not taking in) frame `to` (0: to its end), then
 * its last frame held `pause` frames more before the next step. A lying step plays the whole move. */
typedef struct PeReReactStep {
    uint8_t move;                           /* PE_RE_REACT_NONE ends the steps */
    uint8_t flags;
    uint8_t from, to, pause;
} PeReReactStep;

/* One state's clips: for enemies of kinds lo..hi (any kind for 0..0xFF) whose type word, masked with
 * type_mask, is type_is, and (blow, PE_RE_REACT_ANY_BLOW for any) whose blow it was; from the enemy's
 * second sub move set (handed to the player, as a grab hands it) or the player's own moves. The steps
 * play one after another, [0] from the front, [1] from behind, and then `end`: the last over and over,
 * its last frame held, or nothing more (the host's own pose comes back). A lying step lasts the game's
 * down time less down_press frames a struggle press. */
typedef struct PeReReactRule {
    int state;
    uint8_t lo, hi;
    uint16_t type_mask, type_is;
    int16_t blow;
    uint8_t bank;
    PeReReactStep step[2][PE_RE_REACT_STEPS];
    uint8_t end;
    uint8_t down_press[2];                  /* per side, as step */
} PeReReactRule;

typedef struct PeReReactRules {
    const char *game;                       /* "re2" */
    const PeReReactRule *rule;              /* first match wins */
    size_t rules;
    /* the asset holding a set: a model's second sub set, or the player's own moves */
    int (*asset)(int bank, unsigned model, unsigned player, char *out, size_t size);
    /* frames she lies knocked down with no struggle, for her life (thousandths of her most) */
    int (*down_time)(int life);
} PeReReactRules;

extern const PeReReactRules pe_re_react_re2_rules;

/* The asset of RE2's player moves: 0 Leon, 1 Claire, 12 HUNK. 0, or -1 when it doesn't fit. */
int pe_re2_player_moves(unsigned player, char *out, size_t size);

/* What to show: an asset's move at a frame, looping or not. */
typedef struct PeRePlayerClip {
    char asset[PE_IMP_ID_MAX];
    unsigned move, frame;
    int loop;
} PeRePlayerClip;

/* A move's length in frames in an asset (0: not there). */
typedef int (*PeReClipLength)(void *ctx, const char *asset, unsigned move);

const PeReReactRules *pe_re_react_rules(const char *game);

/* The enemy holding (or killing) the player: its kind (-1 unknown), its type word, and the model whose
 * move sets it plays (another's where it borrows them, 0: its own kind's); and the asset of the room's
 * own moves for the player, for a step from them (NULL: the room has none, and such a rule shows
 * nothing). */
typedef struct PeReReactFoe {
    int kind;
    unsigned type, model;
    const char *room_moves;
} PeReReactFoe;

/* What a reaction remembers between frames of one state: where she lay down and her presses then. The
 * caller keeps one and clears it when the state begins (frames 0). */
typedef struct PeReReactMemo {
    int lie_step;                           /* the lying step reached, -1 none yet */
    unsigned lie_presses;                   /* her presses when she lay down */
    unsigned lie_len;                       /* frames she lay there, once up (0: still down) */
} PeReReactMemo;

/* The clip that shows the player in `st` by `foe` (NULL: unknown), the player being the game's player
 * `player`. 1 with *out set, 0 when the game has none (or its clip isn't imported), or once its steps
 * are over. A state's later fields (blow, life, presses) are read only when struct_size has them; with
 * no memo a lying step counts her presses from the state's start. */
int pe_re_player_reaction_ex(const char *game, const PeRePlayerState *st, const PeReReactFoe *foe, unsigned player,
                             PeReClipLength length, void *ctx, PeReReactMemo *memo, PeRePlayerClip *out);
int pe_re_player_reaction(const char *game, const PeRePlayerState *st, const PeReReactFoe *foe, unsigned player,
                          PeReClipLength length, void *ctx, PeRePlayerClip *out);

#endif
