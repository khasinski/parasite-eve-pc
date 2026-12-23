/* RE2's rare ammo drop (pe_re_drops.h): a handful of rounds, mostly handgun bullets (inventory design
 * 11.2's starting point). Items are RE2's own ammo numbers (ST_SUB04.C Item_data_tbl): 0x14 Handgun
 * Bullets, 0x15 Shotgun Shells, 0x16 Magnum Rounds. How often is the preset's drop_one_in. Guessed values
 * to be set with the sim and a disc run (docs/RE_PLAY_PLAYTEST.md). */
#include "pe_re_drops.h"
#include "pe_re_game_re2.h"

static const PeReDropEntry k_entries[] = {
    {0x14, 4, 8, 6},   /* Handgun Bullets */
    {0x15, 2, 3, 2},   /* Shotgun Shells */
    {0x16, 1, 2, 1},   /* Magnum Rounds */
};

const PeReDropRules pe_re_drops_re2 = {k_entries, sizeof k_entries / sizeof *k_entries};
