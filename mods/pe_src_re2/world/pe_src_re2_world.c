/* Resident Evil 2: the readers only RE-Play needs (rooms, room logic, doors, items, pictures, audio,
 * movies), registered by pe_src_re2.c's init when the build has RE-Play (PE_RE_PLAY). The model
 * readers, rig, naming and enemy tables stay in pe_src_re2.c, so a build without RE-Play still
 * imports Resident Evil 2's costumes and enemies. */
#include "pe_mod_api.h"
#include "pe_imp_world.h"
#include "../pe_src_re2.h"

int pe_src_re2_world_init(void) {
    if (pe_imp_world_types_register()) pe_mod_log("pe_src_re2", "asset types refused by the store");
    if (pe_imp_add_disc_id("re2", "PL?/PLD/PL*.PLD") ||
        pe_imp_add_disc_id("re2", "COMMON/BSS/ROOM*.BSS") ||
        pe_imp_add_reader(&g_re2_sound_ps1) ||
        pe_imp_add_reader(&g_re2_music_ps1) ||
        pe_imp_add_reader(&g_re2_rooms_ps1) ||
        pe_imp_add_reader(&g_re2_logic_ps1) ||
        pe_imp_add_reader(&g_re2_door_ps1) ||
        pe_imp_add_reader(&g_re2_items_ps1) ||
        pe_imp_add_reader(&g_re2_item_pictures_ps1) ||
        pe_imp_add_reader(&g_re2_item_icons_ps1) ||
        pe_imp_add_reader(&g_re2_movies_ps1) ||
        pe_imp_add_reader(&g_re2_files_ps1) ||
        pe_imp_add_reader(&g_re2_maps_ps1) ||
        pe_imp_add_reader(&g_re2_card_bg_ps1) ||
        pe_imp_add_reader(&g_re2_font_ps1) ||
        pe_imp_add_reader(&g_re2_config_ps1) ||
        pe_imp_add_reader(&g_re2_config_pad_ps1) ||
        pe_imp_add_reader(&g_re2_config_color_ps1) ||
        pe_imp_add_reader(&g_re2_objects_ps1) ||
        pe_imp_add_reader(&g_re2_door_models_ps1) ||
        pe_imp_add_reader(&g_re2_rbj_ps1) ||
        pe_imp_add_reader(&g_re2_effects_ps1) ||
        pe_imp_add_reader(&g_re2_core_effects_ps1) ||
        pe_imp_add_reader(&g_re2_player_movies_ps1) ||
        pe_imp_add_reader(&g_re2_core_bank_ps1) ||
        pe_imp_add_reader(&g_re2_core_palette_ps1) ||
        pe_imp_add_reader(&g_re2_title_ps1) ||
        pe_imp_add_reader(&g_re2_enemy_sound_ps1) ||
        pe_imp_add_reader(&g_re2_voice_ps1) ||
        pe_imp_add_reader(&g_re2_exe_tables_ps1)) {
        pe_mod_log("pe_src_re2", "room readers refused by the importer");
        return 1;
    }
    return 0;
}
