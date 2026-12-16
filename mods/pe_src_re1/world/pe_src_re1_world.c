/* Resident Evil: the readers only RE-Play needs (rooms, room logic, doors, items, pictures, audio,
 * movies), registered by pe_src_re1.c's init when the build has the world layer (PE_IMPORT_WORLD). The model
 * readers, rig, naming and enemy tables stay in pe_src_re1.c, so a build without RE-Play still
 * imports Resident Evil's costumes and enemies. */
#include "pe_mod_api.h"
#include "pe_imp_world.h"
#include "../pe_src_re1.h"

int pe_src_re1_world_init(void) {
    if (pe_imp_world_types_register()) pe_mod_log("pe_src_re1", "asset types refused by the store");
    if (pe_re1_enemy_sounds_register() || pe_imp_add_reader(&g_re1_sound_ps1) ||
        pe_imp_add_reader(&g_re1_music_ps1) ||
        pe_imp_add_reader(&g_re1_rooms_ps1) ||
        pe_imp_add_reader(&g_re1_logic_ps1) ||
        pe_imp_add_reader(&g_re1_door_ps1) ||
        pe_imp_add_reader(&g_re1_items_ps1) ||
        pe_imp_add_reader(&g_re1_item_icons_ps1) ||
        pe_imp_add_reader(&g_re1_movies_ps1) ||
        pe_imp_add_reader(&g_re1_files_ps1) ||
        pe_imp_add_reader(&g_re1_objects_ps1) ||
        pe_imp_add_reader(&g_re1_file_text_ps1) ||
        pe_imp_add_reader(&g_re1_door_models_ps1) ||
        pe_imp_add_reader(&g_re1_room_anims_ps1) ||
        pe_imp_add_reader(&g_re1_maps_ps1) ||
        pe_imp_add_reader(&g_re1_core_effects_ps1) ||
        pe_imp_add_reader(&g_re1_room_effects_ps1)) {
        pe_mod_log("pe_src_re1", "room readers refused by the importer");
        return 1;
    }
    return 0;
}
