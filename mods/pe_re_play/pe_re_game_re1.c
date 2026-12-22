/* Resident Evil's game pack (pe_re_game_pack.h): only its entry on the title screen so far. RE-Play has no rule
 * tables for it yet, so shared code goes without (the pack's other fields are 0). */
#include "pe_re_game_pack.h"
#include "pe_re_title.h"

static const ReTitleGameDesc k_title = {
    .id = "re1", .label = "RESIDENT EVIL",
    .title_bgm = "re1:music/sep00_0",
    .backdrop_mov = "re1:movie/dm1", .attract_mov = "re1:movie/dm1",
    .sfx_move = "re1:sound/bio/wave01",
    .sfx_confirm = "re1:sound/bio/wave02",
    .sfx_cancel = "re1:sound/bio/wave03",
    .scenarios = {"JILL", "CHRIS"}, .scenario_count = 2,
    .backdrop_frame = 60,
    .accent = {200, 162, 74}, .playable = 0
};

const PeReGamePack pe_re_game_pack_re1 = {
    .game = "re1",
    .title = &k_title,
};
