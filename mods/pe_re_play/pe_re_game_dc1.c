/* Dino Crisis's game pack (pe_re_game_pack.h): only its entry on the title screen so far. RE-Play has no rule
 * tables for it yet, so shared code goes without (the pack's other fields are 0). */
#include "pe_re_game_pack.h"
#include "pe_re_title.h"

static const ReTitleGameDesc k_title = {
    .id = "dc1", .label = "DINO CRISIS",
    .title_bgm = "dc1:music/stage00_c0",
    .backdrop_frame = 24,
    .accent = {196, 132, 48}, .playable = 0
};

const PeReGamePack pe_re_game_pack_dc1 = {
    .game = "dc1",
    .title = &k_title,
};
