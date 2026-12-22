/* RE2's entry on the title screen (pe_re_title.h), listed in RE2's game pack (pe_re_game_re2.c). */
#include "pe_re_game_re2.h"
#include "pe_re_title.h"

const ReTitleGameDesc pe_re_title_re2 = {
    .id = "re2", .label = "RESIDENT EVIL 2",
    /* no title_bgm: TITLE.C starts no song (no Snd_bgm_* call), so RE2's menu has only its own sounds.
     * main00 is field music (SND.C Main_bgm[0]: 1-18 and 1-19 play it). */
    .title_bg_pic = "re2:title/bg", .title_ui_pic = "re2:title/ui",
    .backdrop_mov = "re2:movie/opn1stl", .backdrop_alt = "re2:movie/opn1stc",
    .attract_mov = "re2:movie/titlel", .attract_alt = "re2:movie/titlec",
    .sfx_move = "re2:sound/core00/wave01",
    .sfx_confirm = "re2:sound/core00/wave02",
    .sfx_cancel = "re2:sound/core00/wave03",
    /* TITLE.C: Capcom_logo's Snd_sys_core_set(17) loads CORE11 as bank 4; the menu plays its SE 4 to
     * move, 6 to choose, 5 to back out and 0 as a game or a load begins */
    .native_menu = 1, .sfx_table = "re2:soundtable/core11", .config_pic = "re2:config/ui",
    .config_pages = {"re2:config/pad", "re2:config/color", "re2:config/pad_ds"},
    .se_move = 4, .se_confirm = 6, .se_cancel = 5, .se_start = 0,
    .theme_primary = "LEON", .theme_alt = "CLAIRE",
    .scenarios = {"LEON A", "CLAIRE A", "LEON B", "CLAIRE B"}, .scenario_count = 4,
    .backdrop_frame = 320,
    .accent = {216, 52, 42}, .playable = 1
};
