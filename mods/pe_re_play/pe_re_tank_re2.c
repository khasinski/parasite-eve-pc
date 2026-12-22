/* RE2's part of the tank family, listed in RE2's game pack (pe_re_game_re2.c). */

#include "pe_re_tank.h"
#include "pe_re_game_pack.h"
#include <stdlib.h>
#include <string.h>
#include "pe_re_game_re2.h"

/* RE2's numbers (behaviour, read from how its player moves; RE-Play's own code). Turns a frame by move
 * and life class: standing 80/48/32, walking 40/32/16, running 56/48/24, stepping back 40/16/16. The pad
 * turns by them as listed. Its stick counts past 48 of 128 sideways and past 80 up or down, in steps of
 * 8, each step a scale, and divides by 100 standing, 90 walking or stepping back, 80 running; the pad's
 * buttons are the stick pushed all the way, divided by the same 105, so as listed. Caution below 101 of
 * 200 life or while poisoned, danger below 21. RE2's step back is its own animation's; Aya has none, so
 * a share of her walk stands in for it (RE-Play's own number, to check on a disc). */
static const unsigned char k_re2_stick_scale[] = {0, 16, 31, 45, 58, 72, 82, 90, 94, 98, 105};

const PeReTankRule pe_re_tank_re2_rule = {
    .game = "re2",
    .turn = {{80, 48, 32}, {40, 32, 16}, {56, 48, 24}, {40, 16, 16}},
    .stick_div = {100, 90, 80, 90},
    .button_div = 105,
    .button_scale = 105,
    .walk_dead = 80,
    .turn_dead = 48,
    .stick_step = 8,
    .stick_scale = k_re2_stick_scale,
    .stick_steps = (int)(sizeof k_re2_stick_scale / sizeof *k_re2_stick_scale),
    .life_full = 200,
    .life_caution = 101,
    .life_danger = 21,
    .back_share = 0.6,
};
