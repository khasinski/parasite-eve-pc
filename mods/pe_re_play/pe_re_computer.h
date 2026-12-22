#ifndef PE_RE_COMPUTER_H
#define PE_RE_COMPUTER_H

/* Computers in a room, game-neutral: a computer zone (PE_RE_ZONE_WINDOWS) names which of the game's
 * computers it is by its own data, and the game's rules run that computer. A computer can say
 * something, ask to use an item (PE_RE_COMPUTER_ASK), or ask the player to type a word
 * (PE_RE_COMPUTER_TYPE, up to `max` letters). The session calls the rules (pe_re_session_computer,
 * pe_re_session_computer_typed); the mod only asks the player. */

#include <stdint.h>

#include "pe_re_session.h"

typedef struct PeReComputerRules {
    const char *game;
    /* The computer zone `data` picks, run once: `use` 1 after a yes to PE_RE_COMPUTER_ASK, `typed` the
     * player's word after PE_RE_COMPUTER_TYPE (else NULL). It writes what it says to s->said and, for
     * PE_RE_COMPUTER_TYPE, the longest word to s->type_max. */
    PeReComputer (*run)(PeReSession *s, const uint8_t data[6], int use, const char *typed);
} PeReComputerRules;

/* The rules for `game`, or NULL (its computers say they don't respond). */
const PeReComputerRules *pe_re_computer_rules(const char *game);

extern const PeReComputerRules pe_re_computer_re2_rules;   /* RE2's, listed in its game pack */

#endif
