/* The skins module's builder target, registered with the importer (F1 > Import): a catalogued
 * model fitted as a costume (pe_imp_fit.h) is handed to the active game's PeWardrobeSkinPacker
 * (registered via pe_wardrobe_packer_register()). Game-agnostic: zero pe_imp_pe.h or pe1/ includes. */
#include <stdio.h>
#include <string.h>

#include "pe_imp.h"
#include "pe_imp_fit.h"
#include "pe_imp_rig.h"
#include "pe_wardrobe.h"

static int build_with(const PeImpBuild *ctx, const char *asset_id, unsigned flags, const char *folder, char *log,
                      size_t logn, char *why, size_t n) {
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
    const PeWardrobeSkinPacker *pk = pe_wardrobe_packer();
    if (!flags) rc = pk->pack_and_write(ctx, &m, rig, folder, log, logn, why, n);
    else if (pk->pack_and_write_with) rc = pk->pack_and_write_with(ctx, &m, rig, flags, folder, log, logn, why, n);
    else rc = -1, snprintf(why, n, "this game's costume builder can't keep a model's proportions");
    pe_imp_model_free(&m);
    return rc;
}

static int skins_build(const PeImpBuild *ctx, const char *asset_id, const char *folder, char *log, size_t logn,
                       char *why, size_t n) {
    return build_with(ctx, asset_id, 0, folder, log, logn, why, n);
}

/* The general costume import's own proportions (docs: costume bone lengths): built beside the
 * first, so the two can be worn one after the other and compared. */
static int skins_own_build(const PeImpBuild *ctx, const char *asset_id, const char *folder, char *log, size_t logn,
                           char *why, size_t n) {
    return build_with(ctx, asset_id, PE_WARDROBE_PACK_OWN_PROPORTIONS | PE_WARDROBE_PACK_BIND_JOINTS | PE_WARDROBE_PACK_FIT_WIDTH,
                      folder, log, logn, why, n);
}

/* A version goes up with any change to its fit: costumes already built are then built again
 * (pe_import_job.c). skins_own 6 is the fit on feat/costume-fit. */
static const PeImpTarget k_skins = {
    {PE_IMP_API_VERSION, sizeof(PeImpTarget)}, "skins", 4, PE_IMP_MODEL, "Build as a costume", 1, skins_build};
static const PeImpTarget k_skins_own = {
    .api = {PE_IMP_API_VERSION, sizeof(PeImpTarget)}, .module = "skins_own", .version = 7, .consumes = PE_IMP_MODEL,
    .verb = "Build as a costume, keeping its proportions", .needs_rig = 1, .build = skins_own_build,
    .variant_tag = "own", .variant_name = "own proportions"};

int pe_skin_target_register(void) { return pe_imp_add_target(&k_skins) || pe_imp_add_target(&k_skins_own); }
