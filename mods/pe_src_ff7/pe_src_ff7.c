/* Final Fantasy VII: battle and field party models as costumes, and the party's weapons. Its music and instrument readers
 * (world/) are registered only when the build has RE-Play (PE_RE_PLAY). */
#include "pe_mod_api.h"
#include "pe_src_ff7.h"

/* Built by themselves once a disc is in the import folder (F1 > Import): the party's battle models.
 * The field models are built by hand: they share the battle ones' names, so their costume folders too. */
static const PeImpAuto k_autos[] = {
    {"ff7:battle/cloud", "skins", "Final Fantasy VII disc (Cloud)"},
    {"ff7:battle/tifa", "skins", "Final Fantasy VII disc (Tifa)"},
    {"ff7:battle/aerith", "skins", "Final Fantasy VII disc (Aerith)"},
    {"ff7:battle/barret", "skins", "Final Fantasy VII disc (Barret)"},
    {"ff7:battle/vincent", "skins", "Final Fantasy VII disc (Vincent)"},
    {"ff7:battle/yuffie", "skins", "Final Fantasy VII disc (Yuffie)"},
    {"ff7:battle/cid", "skins", "Final Fantasy VII disc (Cid)"},
};

static int init(void)
{
    for (unsigned i = 0; i < sizeof k_autos / sizeof k_autos[0]; i++) pe_imp_add_auto(&k_autos[i]);
    if (pe_imp_add_game("ff7", "Final Fantasy VII", "Final Fantasy VII") ||
        pe_imp_add_reader(&g_ff7_battle_ps1) || pe_imp_add_reader(&g_ff7_field_ps1) ||
        pe_imp_add_reader(&g_ff7_weapon_ps1) || pe_imp_add_weapons(&g_ff7_weapon_source) ||
        pe_imp_set_naming("ff7", g_ff7_naming) ||
        pe_imp_add_rig("ff7", "battle/", &g_ff7_human_rig) || pe_imp_add_rig("ff7", "field/", &g_ff7_human_rig))
        return 1;
#if PE_RE_PLAY
    if (pe_src_ff7_world_init()) return 1;   /* music: RE-Play only (world/) */
#endif
    return 0;
}

const PeMod pe_mod_pe_src_ff7 = {"pe_src_ff7", "Import source: Final Fantasy VII", "0.1", NULL, init, NULL};
