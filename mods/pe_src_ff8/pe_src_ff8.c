/* Source game: Final Fantasy VIII (PS1). Registers its battle character and weapon readers, naming
 * table, human rig, and auto-build entries with the importer. Import mode only: nothing here
 * runs during play. */
#include "pe_mod_api.h"
#include "pe_src_ff8.h"

/* Built automatically once FF8 Disc 1 (or any disc) is present in the import folder (F1 > Import).
 * Additional outfits and party members (SeeD uniforms, Seifer, Edea, Laguna, Kiros, Ward) are
 * catalogued and available under F1 > Import > Build by hand. */
static const PeImpAuto k_autos[] = {
    {"ff8:player/squall",  "skins", "Final Fantasy VIII disc 1 (Squall)"},
    {"ff8:player/rinoa",   "skins", "Final Fantasy VIII disc 1 (Rinoa)"},
    {"ff8:player/quistis", "skins", "Final Fantasy VIII disc 1 (Quistis)"},
    {"ff8:player/zell",    "skins", "Final Fantasy VIII disc 1 (Zell)"},
    {"ff8:player/selphie", "skins", "Final Fantasy VIII disc 1 (Selphie)"},
    {"ff8:player/irvine",  "skins", "Final Fantasy VIII disc 1 (Irvine)"},
    {"ff8:player/squall_seed", "skins", "Final Fantasy VIII disc 1 (Squall, SeeD)"},
    {"ff8:player/selphie_seed", "skins", "Final Fantasy VIII disc 1 (Selphie, SeeD)"},
    {"ff8:player/zell_seed", "skins", "Final Fantasy VIII disc 1 (Zell, SeeD)"},
    {"ff8:player/seifer", "skins", "Final Fantasy VIII disc 1 (Seifer)"},
    {"ff8:player/edea", "skins", "Final Fantasy VIII disc 1 (Edea)"},
    {"ff8:player/laguna", "skins", "Final Fantasy VIII disc 1 (Laguna)"},
    {"ff8:player/laguna_soldier", "skins", "Final Fantasy VIII disc 1 (Laguna, Soldier)"},
    {"ff8:player/kiros", "skins", "Final Fantasy VIII disc 1 (Kiros)"},
    {"ff8:player/kiros_soldier", "skins", "Final Fantasy VIII disc 1 (Kiros, Soldier)"},
    {"ff8:player/ward", "skins", "Final Fantasy VIII disc 1 (Ward)"},
    {"ff8:player/ward_soldier", "skins", "Final Fantasy VIII disc 1 (Ward, Soldier)"},
};

static int init(void) {
    for (unsigned i = 0; i < sizeof k_autos / sizeof k_autos[0]; i++) pe_imp_add_auto(&k_autos[i]);
    if (pe_imp_add_game("ff8", "Final Fantasy VIII", "Final Fantasy VIII") ||
        pe_imp_add_reader(&g_ff8_battle_char_ps1) || pe_imp_add_reader(&g_ff8_weapon_ps1) ||
        pe_imp_add_weapons(&g_ff8_weapon_source) ||
        pe_imp_set_naming("ff8", g_ff8_naming) ||
        pe_imp_add_rig("ff8", "player/", &g_ff8_human_rig)) {
        pe_mod_log("pe_src_ff8", "readers refused by the importer");
        return 1;
    }
    return 0;
}

const PeMod pe_mod_pe_src_ff8 = {"pe_src_ff8", "Import source: Final Fantasy VIII", "0.1", NULL, init, NULL};
