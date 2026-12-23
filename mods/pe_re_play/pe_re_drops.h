/* RE-Play's rare ammo drop: the one thing an enemy gives beyond EXP and BP (inventory design 11.2).
 * Each game's pack lists the ammo a kill can drop and how many rounds (PeReDropRules, RE2's in
 * pe_re_drops_re2.c); the preset says how often (PeReCombatTuning.drop_one_in, 0: never). Only ammo for
 * a gun Aya carries can drop, and the host gives it through its ammo route and carry cap, so a full type
 * gets nothing. No pity counter: lucky stays lucky. Game-neutral; no save data. */
#ifndef PE_RE_DROPS_H
#define PE_RE_DROPS_H

#include <stdint.h>

typedef struct PeReDropEntry {
    uint16_t item;            /* the game's ammo item, as its pickups name it */
    uint8_t rounds_min, rounds_max;
    uint8_t weight;           /* its share among the entries Aya has a gun for */
} PeReDropEntry;

typedef struct PeReDropRules {
    const PeReDropEntry *entries;
    unsigned count;
} PeReDropRules;

typedef struct PeReDrop {
    uint16_t item;
    uint8_t rounds;
} PeReDrop;

/* Does Aya carry a gun that fires this ammo item? */
typedef int (*PeReDropCarried)(uint16_t item, void *user);

/* The next number of a small seeded generator (xorshift32); a 0 state is moved off 0 first. */
uint32_t pe_re_drop_rand(uint32_t *state);

/* One kill's roll: 1 in one_in, then an entry Aya has a gun for, by weight, and its rounds. 1 and *out
 * filled on a drop; 0 for none (one_in 0, no entry carried, or the roll missed). */
int pe_re_drop_roll(const PeReDropRules *rules, unsigned one_in, uint32_t *rng, PeReDropCarried carried,
                    void *user, PeReDrop *out);

/* The same with the game's pack and the active preset. */
int pe_re_drop_roll_game(const char *game, uint32_t *rng, PeReDropCarried carried, void *user, PeReDrop *out);

#endif
