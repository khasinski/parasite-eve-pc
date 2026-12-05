/* The skins module's builder target, registered with the importer (F1 > Import): a catalogued
 * model fitted as a costume (pe_imp_fit.h) is handed to the active game's PeWardrobeSkinPacker
 * (registered via pe_wardrobe_packer_register()). Game-agnostic: zero pe_imp_pe.h or pe1/ includes. */
#include <stdio.h>
#include <string.h>

#include "pe_imp.h"
#include "pe_imp_fit.h"
#include "pe_imp_rig.h"
#include "pe_wardrobe.h"

static int skins_build(const PeImpBuild *ctx, const char *asset_id, const char *folder, char *log, size_t logn,
                       char *why, size_t n) {
    PeImpModel m;
    PeImpFitInfo fit;
    const PeImpRig *rig;
    int rc;
    if (pe_imp_fit(ctx->store, asset_id, PE_IMP_USE_COSTUME, &m, &fit, why, n)) return -1;
    rig = pe_imp_rig_for(asset_id);
    if (!rig && fit.person) {
        const char *colon = strchr(asset_id, ':');
        char game[16];
        snprintf(game, sizeof game, "%.*s", colon ? (int)(colon - asset_id) : 0, asset_id);
        rig = pe_imp_rig_for_game(game);
    }
    if (!rig) { pe_imp_model_free(&m); snprintf(why, n, "no rig fits %s", asset_id); return -1; }
    rc = pe_wardrobe_packer()->pack_and_write(ctx, &m, rig, folder, log, logn, why, n);
    pe_imp_model_free(&m);
    return rc;
}

static const PeImpTarget k_skins = {
    {PE_IMP_API_VERSION, sizeof(PeImpTarget)}, "skins", 2, PE_IMP_MODEL, "Build as a costume", 1, skins_build};

int pe_skin_target_register(void) { return pe_imp_add_target(&k_skins); }
