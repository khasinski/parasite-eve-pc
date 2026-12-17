/* The player's own clips for how she stands in a battle (re_play_api.h, PeRePlayerState): held by an
 * enemy, struggling, let go, killed while held, killed. Each source game brings its own rules (which
 * move set and which moves, by the enemy's kind and the side it took her from); the rest is shared:
 * playing a first clip once and then the next, looping or holding its last frame. A game with no rules
 * shows nothing, and the host keeps its own pose. RE-Play's own code; RE2's rules follow what its
 * player and zombie routines play (PLAYER.C Pl_die, EM10's hold and kill on the player). */
#ifndef PE_RE_REACTION_H
#define PE_RE_REACTION_H

#include <stddef.h>
#include <stdint.h>

#include "pe_imp.h"
#include "re_play_api.h"

#define PE_RE_REACT_NONE 0xFFu

enum { PE_RE_REACT_FOE_SUB1, PE_RE_REACT_PLAYER_OWN };

/* One state's clips: for enemies of kinds lo..hi (any kind for 0..0xFF), from the enemy's second sub
 * move set (handed to the player, as a grab hands it) or the player's own moves. `first` plays once,
 * then `then`; [0] from the front, [1] from behind. With no `then`, the last frame holds when
 * `hold_end` is set, else the state shows nothing more (the host's own pose comes back). */
typedef struct PeReReactRule {
    int state;
    uint8_t lo, hi;
    uint8_t bank;
    uint8_t first[2], then[2];
    uint8_t loop_then, hold_end;
} PeReReactRule;

typedef struct PeReReactRules {
    const char *game;                       /* "re2" */
    const PeReReactRule *rule;              /* first match wins */
    size_t rules;
    /* the asset holding a set: an enemy kind's second sub set, or the player's own moves */
    int (*asset)(int bank, unsigned kind, unsigned player, char *out, size_t size);
} PeReReactRules;

extern const PeReReactRules pe_re_react_re2_rules;

/* What to show: an asset's move at a frame, looping or not. */
typedef struct PeRePlayerClip {
    char asset[PE_IMP_ID_MAX];
    unsigned move, frame;
    int loop;
} PeRePlayerClip;

/* A move's length in frames in an asset (0: not there). */
typedef int (*PeReClipLength)(void *ctx, const char *asset, unsigned move);

const PeReReactRules *pe_re_react_rules(const char *game);

/* The clip that shows the player in `st` (the enemy's kind `kind`, -1 unknown), the player being the
 * game's player `player`. 1 with *out set, 0 when the game has none (or its clip isn't imported). */
int pe_re_player_reaction(const char *game, const PeRePlayerState *st, int kind, unsigned player,
                          PeReClipLength length, void *ctx, PeRePlayerClip *out);

#endif
