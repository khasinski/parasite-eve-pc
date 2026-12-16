/* Final Fantasy VII: the music and instrument readers, registered by pe_src_ff7.c's init when the
 * build has the world layer (PE_IMPORT_WORLD). */
#include "pe_mod_api.h"
#include "../pe_src_ff7.h"

int pe_src_ff7_world_init(void) {
    if (pe_imp_add_reader(&g_ff7_instruments_ps1) || pe_imp_add_reader(&g_ff7_field_music_ps1) ||
        pe_imp_add_reader(&g_ff7_cue_music_ps1)) {
        pe_mod_log("pe_src_ff7", "music readers refused by the importer");
        return 1;
    }
    return 0;
}
