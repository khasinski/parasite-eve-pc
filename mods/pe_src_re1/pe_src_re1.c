/* Source game: Resident Evil (Director's Cut). Registers its reader, naming table and rig with
 * the importer. Import mode only: nothing here runs during play. */
#include "pe_mod_api.h"
#include "pe_imp_enemy.h"
#include "pe_src_re1.h"

/* Built by themselves once the disc is in the import folder (F1 > Import). Barry, the other NPCs
 * and the Director's Cut outfits are built by hand. */
static const PeImpAuto k_autos[] = {
    {"re1:player/chris", "skins", "Resident Evil disc (Chris)"},
    {"re1:player/jill", "skins", "Resident Evil disc (Jill)"},
    {"re1:player/wesker", "skins", "Resident Evil disc (Wesker)"},
    {"re1:player/forrest", "skins", "Resident Evil disc (Forrest)"},
    {"re1:player/rebecca", "skins", "Resident Evil disc (Rebecca)"},
};

static int init(void) {
    for (unsigned i = 0; i < sizeof k_autos / sizeof k_autos[0]; i++) pe_imp_add_auto(&k_autos[i]);
    if (pe_imp_add_game("re1", "Resident Evil", "Resident Evil") || pe_imp_add_reader(&g_re1_emd_ps1) ||
        pe_imp_add_reader(&g_re1_emd_npc_ps1) || pe_imp_add_reader(&g_re1_emd_alt_ps1) ||
        pe_imp_add_reader(&g_re1_sound_ps1) || pe_imp_add_reader(&g_re1_music_ps1) || pe_imp_add_reader(&g_re1_rooms_ps1) || pe_imp_add_reader(&g_re1_logic_ps1) || pe_imp_add_reader(&g_re1_door_ps1) || pe_imp_add_reader(&g_re1_items_ps1) || pe_imp_add_reader(&g_re1_item_icons_ps1) || pe_imp_add_reader(&g_re1_movies_ps1) || pe_imp_add_reader(&g_re1_files_ps1) || pe_imp_add_reader(&g_re1_objects_ps1) || pe_imp_add_reader(&g_re1_file_text_ps1) || pe_imp_add_reader(&g_re1_door_models_ps1) || pe_imp_add_reader(&g_re1_room_anims_ps1) || pe_imp_add_reader(&g_re1_maps_ps1) || pe_imp_add_reader(&g_re1_monsters_ps1) || pe_imp_add_reader(&g_re1_person_moves_ps1) || pe_imp_add_reader(&g_re1_weapon_moves_ps1) || pe_imp_add_reader(&g_re1_weapons_ps1) || pe_imp_add_reader(&g_re1_core_effects_ps1) || pe_imp_add_reader(&g_re1_room_effects_ps1) ||
        pe_imp_set_naming("re1", g_re1_naming) || pe_imp_add_rig("re1", "player/", &g_re1_human_rig) ||
        pe_imp_set_enemy_frame("re1", PE_RE_ENEMY_YAW, PE_RE_PERSON) || pe_re1_enemy_sounds_register()) {
        pe_mod_log("pe_src_re1", "readers refused by the importer");
        return 1;
    }
    return 0;
}

const PeMod pe_mod_pe_src_re1 = {"pe_src_re1", "Import source: Resident Evil", "0.1", NULL, init, NULL};
