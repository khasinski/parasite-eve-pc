/* Source game: Resident Evil 2. Registers its readers and naming table with the importer; the
 * importer itself never names a game. Import mode only: nothing here runs during play. */
#include "pe_mod_api.h"
#include "pe_imp_enemy.h"
#include "pe_src_re2.h"

/* Built by themselves once their disc is in the import folder (F1 > Import). The other outfits
 * and people are built by hand. */
static const PeImpAuto k_autos[] = {
    {"re2:player/claire", "skins", "Resident Evil 2 disc 2 (Claire)"},
    {"re2:player/leon", "skins", "Resident Evil 2 disc 1 (Leon)"},
    {"re2:player/ada", "skins", "Resident Evil 2 disc 1 (Ada)"},
    {"re2:player/sherry", "skins", "Resident Evil 2 disc 1 or 2 (Sherry)"},
    {"re2:player/leon_tank_top", "skins", "Resident Evil 2 disc 1 (Tank Top Leon)"},
    {"re2:player/leon_leather_jacket", "skins", "Resident Evil 2 disc 1 (Leather Jacket Leon)"},
    {"re2:player/claire_flame_jacket", "skins", "Resident Evil 2 disc 2 (Flame Jacket Claire)"},
    {"re2:player/hunk", "skins", "Resident Evil 2 disc 1 or 2 (HUNK)"},
    {"re2:player/tofu", "skins", "Resident Evil 2 disc 1 or 2 (Tofu)"},
    {"re2:player/pl0b", "skins", "Resident Evil 2 Dual Shock Ver. disc 1 (Chris)"},
    /* people the game keeps among its enemies (pe_src_re2_emd.c); these three are on both discs */
    {"re2:enemy/em48", "skins", "Resident Evil 2 disc 1 or 2 (Kendo)"},
    {"re2:enemy/em40", "skins", "Resident Evil 2 disc 1 or 2 (Chief Irons)"},
    {"re2:enemy/em4a", "skins", "Resident Evil 2 disc 1 or 2 (Marvin)"},
};

/* The people among RE2's enemies (CDEMD archives): RE2's 15-bone human, at a person's height, so
 * the player's rig fits them as it fits PLxx.PLD. Their ids keep the enemy/ prefix (the enemy side
 * reads them too); this gives the costume target their rig, so F1 > Import > Build by hand lists them.
 * EM4B (the Mayor's daughter) is left out: one bone, no limbs to wear. "enemy/em40" also covers the
 * other archives' copies ("enemy/em40-cdemd1"). */
static const char *const k_people[] = {
    "enemy/em40", "enemy/em41", "enemy/em42", "enemy/em43", "enemy/em44", "enemy/em45", "enemy/em46",
    "enemy/em47", "enemy/em48", "enemy/em49", "enemy/em4a", "enemy/em4f", "enemy/em50", "enemy/em51",
    "enemy/em54", "enemy/em55", "enemy/em58", "enemy/em59", "enemy/em5a"};

static int add_people_rigs(void) {
    for (unsigned i = 0; i < sizeof k_people / sizeof k_people[0]; i++)
        if (pe_imp_add_rig("re2", k_people[i], &g_re2_human_rig)) return -1;
    return 0;
}

static int init(void) {
    for (unsigned i = 0; i < sizeof k_autos / sizeof k_autos[0]; i++) pe_imp_add_auto(&k_autos[i]);
    if (pe_imp_add_game("re2", "Resident Evil 2", "Resident Evil") || pe_imp_add_reader(&g_re2_pld_ps1) || pe_imp_add_reader(&g_re2_emd_ps1) || pe_imp_add_reader(&g_re2_player_moves_ps1) || pe_imp_add_reader(&g_re2_weapons_ps1) || pe_imp_add_weapons(&g_re2_weapon_source) ||
        pe_imp_set_naming("re2", g_re2_naming) || pe_imp_add_rig("re2", "player/", &g_re2_human_rig) || pe_imp_set_enemy_frame("re2", PE_RE_ENEMY_YAW, PE_RE_PERSON) ||
        add_people_rigs()) {
        pe_mod_log("pe_src_re2", "readers refused by the importer");
        return 1;
    }
    if (pe_re2_enemies_register()) pe_mod_log("pe_src_re2", "enemy kinds or strengths refused by the importer");
#if PE_RE_PLAY
    if (pe_src_re2_world_init()) return 1;   /* rooms, audio, movies: RE-Play only (world/) */
#endif
    return 0;
}

const PeMod pe_mod_pe_src_re2 = {"pe_src_re2", "Import source: Resident Evil 2", "0.1", NULL, init, NULL};
