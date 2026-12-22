/* Dino Crisis: the world layer's readers (rooms, room logic, doors, items, pictures, audio,
 * movies), registered by pe_src_dc1.c's init when the build has the world layer (PE_IMPORT_WORLD). The model
 * readers, rig, naming and enemy tables stay in pe_src_dc1.c, so a build without PE_IMPORT_WORLD still
 * imports Dino Crisis's costumes and enemies. */
#include "pe_mod_api.h"
#include "../pe_src_dc1.h"

int pe_src_dc1_world_init(void) {
    if (pe_imp_add_reader(&g_dc1_sound_ps1) ||
        pe_imp_add_reader(&g_dc1_music_ps1)) {
        pe_mod_log("pe_src_dc1", "room readers refused by the importer");
        return 1;
    }
    return 0;
}
