/* Resident Evil 3: the world layer's readers (rooms, room logic, doors, items, pictures, audio,
 * movies), registered by pe_src_re3.c's init when the build has the world layer (PE_IMPORT_WORLD). The model
 * readers, rig, naming and enemy tables stay in pe_src_re3.c, so a build without PE_IMPORT_WORLD still
 * imports Resident Evil 3's costumes and enemies. */
#include "pe_mod_api.h"
#include "pe_imp_world.h"
#include "../pe_src_re3.h"

int pe_src_re3_world_init(void) {
    if (pe_imp_world_types_register()) pe_mod_log("pe_src_re3", "asset types refused by the store");
    if (pe_imp_add_reader(&g_re3_sound_ps1) ||
        pe_imp_add_reader(&g_re3_bgm_ps1) ||
        pe_imp_add_reader(&g_re3_room_music_ps1) ||
        pe_imp_add_reader(&g_re3_rooms_ps1) ||
        pe_imp_add_reader(&g_re3_logic_ps1) ||
        pe_imp_add_reader(&g_re3_door_ps1) ||
        pe_imp_add_reader(&g_re3_items_ps1) ||
        pe_imp_add_reader(&g_re3_item_pictures_ps1) ||
        pe_imp_add_reader(&g_re3_movies_ps1) ||
        pe_imp_add_reader(&g_re3_files_ps1) ||
        pe_imp_add_reader(&g_re3_maps_ps1) ||
        pe_imp_add_reader(&g_re3_objects_ps1) ||
        pe_imp_add_reader(&g_re3_door_models_ps1) ||
        pe_imp_add_reader(&g_re3_room_anims_ps1) ||
        pe_imp_add_reader(&g_re3_effects_ps1) ||
        pe_imp_add_reader(&g_re3_core_effects_ps1) ||
        pe_imp_add_reader(&g_re3_tones_pc)) {
        pe_mod_log("pe_src_re3", "room readers refused by the importer");
        return 1;
    }
    return 0;
}
