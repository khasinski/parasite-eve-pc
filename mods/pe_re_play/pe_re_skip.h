#ifndef PE_RE_SKIP_H
#define PE_RE_SKIP_H

/* What each skipped command costs, by game. Every place RE-Play steps over a script command names why
 * (PeReSkipForm, pe_re_scd.h), and each game lists every form once: what the player loses when it
 * happens, and whether that game's scripts should ever reach it. So a skip is never silent: the run's
 * report (the route test) names the forms each room hit, and fails on one the game says can't happen.
 * A new skip site needs a new form, and the session test fails until each game lists it. */

#include "pe_re_scd.h"

typedef enum {
    PE_RE_SKIP_GAP,           /* RE-Play doesn't do what the game does here (listed so a run shows it) */
    PE_RE_SKIP_NEVER          /* this game's scripts shouldn't reach it: a run that does is a bug */
} PeReSkipKind;

typedef struct PeReSkipRule {
    uint8_t form;             /* PeReSkipForm */
    uint8_t kind;             /* PeReSkipKind */
    const char *lost;         /* what the player misses, in a few words */
} PeReSkipRule;

typedef struct PeReSkipRules {
    const char *game;
    const PeReSkipRule *rule;
    int count;
} PeReSkipRules;

/* The list for `game`, or NULL. */
const PeReSkipRules *pe_re_skip_rules(const char *game);
/* Form `form`'s entry in `r`, or NULL when the game doesn't list it. */
const PeReSkipRule *pe_re_skip_rule(const PeReSkipRules *r, unsigned form);
/* A short name for a form, the same for every game ("no handler", "effect", ...). */
const char *pe_re_skip_form_name(unsigned form);

extern const PeReSkipRules pe_re_skip_re2_rules;           /* RE2's, listed in its game pack */

#endif
