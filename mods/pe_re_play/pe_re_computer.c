/* Computers in a room by the game's rules (pe_re_computer.h). RE-Play's own code, written to match how
 * RE2's computers behave (PC_EVENT.C and PC_SYS.C as reference); the words are RE-Play's. */

#include "pe_re_computer.h"
#include "pe_re_game_pack.h"

#include <stdio.h>
#include <string.h>

const PeReComputerRules *pe_re_computer_rules(const char *game) {
    const PeReGamePack *pack = pe_re_game_pack(game);
    return pack ? pack->computers : NULL;
}
