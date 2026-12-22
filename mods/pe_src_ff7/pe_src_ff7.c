/* Final Fantasy VII: battle and field party models as costumes, and the party's weapons. Its music and instrument
 * readers (world/) are registered only when the build has the world layer (PE_IMPORT_WORLD). */
#include "pe_mod_api.h"
#include "pe_src_ff7.h"

static int init(void)
{
    if (pe_imp_add_game("ff7", "Final Fantasy VII", "Final Fantasy VII") ||
        pe_imp_add_reader(&g_ff7_battle_ps1) || pe_imp_add_reader(&g_ff7_field_ps1) ||
        pe_imp_add_reader(&g_ff7_weapon_ps1) || pe_imp_add_weapons(&g_ff7_weapon_source) ||
        pe_imp_set_naming("ff7", g_ff7_naming) ||
        pe_imp_add_rig("ff7", "battle/", &g_ff7_human_rig) || pe_imp_add_rig("ff7", "field/", &g_ff7_human_rig))
        return 1;
#if PE_IMPORT_WORLD
    if (pe_src_ff7_world_init()) return 1;   /* music: the world layer (world/) */
#endif
    return 0;
}

const PeMod pe_mod_pe_src_ff7 = {"pe_src_ff7", "Import source: Final Fantasy VII", "0.1", NULL, init, NULL};
