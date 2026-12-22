/* Resident Evil 3's game pack (pe_re_game_pack.h): only its entry on the title screen so far. RE-Play has no rule
 * tables for it yet, so shared code goes without (the pack's other fields are 0). */
#include "pe_re_game_pack.h"
#include "pe_re_title.h"

static const ReTitleGameDesc k_title = {
    .id = "re3", .label = "RESIDENT EVIL 3",
    .title_bgm = "re3:music/main33",
    .backdrop_mov = "re3:movie/opn", .attract_mov = "re3:movie/roopne",
    .attract_alt = "re3:movie/opn", .backdrop_frame = 200,
    .accent = {224, 90, 43}, .playable = 0
};

const PeReGamePack pe_re_game_pack_re3 = {
    .game = "re3",
    .title = &k_title,
};
