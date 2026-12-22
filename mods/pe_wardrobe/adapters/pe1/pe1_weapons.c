/* Parasite Eve 1's side of the Wardrobe's weapons (pe_weapon_list.c): the gun Aya holds, the one
 * model the field draws for every weapon, read from the player's disc. View only. */
#include "pe1_wardrobe_adapter.h"
#include "pe_disc_assets.h"
#include "pe_mod_host.h"
#include "pe_model.h"

static int load_gun(PeModel *out) {
    PeRoomBlobs blobs;
    if (!pe_disc_held_gun(&blobs)) return 0;
    const int ok = pe_model_decode_held_gun(&blobs, out);
    if (!ok) pe_mod_log("pe_wardrobe", "weapons: the held gun did not decode");
    pe_disc_room_free(&blobs);
    return ok;
}

static const PeWardrobeWeapons k_weapons = {"Aya's gun", "Parasite Eve", "Every gun Aya holds", load_gun};

void pe1_weapons_register(void) { pe_ward_weapons_host(&k_weapons); }
