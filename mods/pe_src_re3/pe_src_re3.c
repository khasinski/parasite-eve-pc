/* Source game: Resident Evil 3: Nemesis. Registers its reader, naming table and rig with the
 * importer. Import mode only: nothing here runs during play. */
#include "pe_mod_api.h"
#include "pe_src_re3.h"

/* Built by themselves once the disc is in the import folder (F1 > Import). */
static const PeImpAuto k_autos[] = {
    {"re3:player/jill", "skins", "Resident Evil 3 disc (Jill)"},
    {"re3:player/carlos", "skins", "Resident Evil 3 disc (Carlos)"},
    {"re3:enemy/nemesis", "enemies", "Resident Evil 3 PC folder (Nemesis)"},
};

static int people(void) {
    for (unsigned i = 0; i < sizeof k_autos / sizeof k_autos[0]; i++) pe_imp_add_auto(&k_autos[i]);
    if (pe_imp_add_game("re3", "Resident Evil 3", "Resident Evil") || pe_imp_add_reader(&g_re3_pld_ps1) ||
        pe_imp_set_naming("re3", g_re3_naming) || pe_imp_add_rig("re3", "player/", &g_re3_human_rig) ||
        pe_imp_add_reader(&g_re3_emd_pc) || pe_imp_add_reader(&g_re3_emd_ps1) || pe_imp_add_reader(&g_re3_player_moves_ps1) || pe_imp_add_reader(&g_re3_weapons_ps1) || pe_imp_add_weapons(&g_re3_weapon_source) ||
        pe_imp_set_enemy_frame("re3", PE_RE_ENEMY_YAW, PE_RE_PERSON)) {
        pe_mod_log("pe_src_re3", "readers refused by the importer");
        return 1;
    }
    if (pe_imp_add_enemy("re3", "enemy/nemesis", &g_re3_nemesis)) {
        pe_mod_log("pe_src_re3", "enemy profiles refused by the importer");
        return 1;
    }
    return 0;
}

static int init(void) {
    if (!pe_imp_game_added("re3") && people()) return 1;   /* else an add-on brings its people, weapons and enemies */
#if PE_IMPORT_WORLD
    if (pe_src_re3_world_init()) return 1;   /* rooms, audio, movies: the world layer (world/) */
#endif
    return 0;
}

const PeMod pe_mod_pe_src_re3 = {"pe_src_re3", "Import source: Resident Evil 3", "0.1", NULL, init, NULL};
