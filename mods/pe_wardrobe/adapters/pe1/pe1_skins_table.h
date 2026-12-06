#ifndef PE_PE1_SKINS_TABLE_H
#define PE_PE1_SKINS_TABLE_H
/* The costumes Parasite Eve's own characters make: where each character's model is (room, actor
 * slot, disc) and whether it wears a floor-length gown. The bridge's gen_collection_data.SKINS
 * (kind 1, eve aside: her texture spans two pages) and build_skin.GOWNS. The same rooms and slots
 * on the USA and Japanese discs. Included by pe1_disc_builder.c and its disc test. */
#include "pe1_disc_builder.h"

static const PePe1SkinSource s_pe1_skins[] = {
    { "melissa",       4,   3, 1, 0.2 },
    { "daniel",        25,  3, 1, 0.0 },
    { "maeda",         25,  4, 1, 0.0 },
    { "maya",          11,  2, 1, 0.0 },
    { "baker",         41,  3, 1, 0.0 },
    { "daniel_gun",    94,  4, 1, 0.0 },
    { "maeda_pack",    90,  2, 1, 0.0 },
    { "date",          2,   2, 1, 0.0 },
    { "wayne",         48,  2, 1, 0.0 },
    { "cathy",         43,  4, 1, 0.0 },
    { "torres",        52,  3, 1, 0.0 },
    { "eddie",         1,   3, 1, 0.0 },
    { "warner",        41,  4, 1, 0.0 },
    { "nix",           41,  5, 1, 0.0 },
    { "opera_actress", 49,  2, 1, 0.2 },
    { "opera_doublet", 49,  3, 1, 0.0 },
    { "opera_king",    49,  4, 1, 0.0 },
    { "opera_knight",  49,  5, 1, 0.0 },
    { "harlequin",     17,  1, 1, 0.0 },
    { "usher",         2,   3, 1, 0.0 },
    { "crew",          275, 3, 1, 0.0 },
    { "scientist",     117, 2, 1, 0.0 },
    { "klamp",         146, 3, 1, 0.0 },
    { "ben",           6,   2, 1, 0.0 },
    { "nurse",         147, 2, 1, 0.0 },
    { "guard",         191, 3, 1, 0.0 },
    { "soldier",       259, 4, 1, 0.0 },
    { "cameraman",     359, 4, 1, 0.0 },
    { "admiral",       271, 2, 2, 0.0 },
    { "captain",       271, 4, 2, 0.0 },
    { "policewoman",   108, 2, 1, 0.0 },
    { "police_light",  1,   2, 1, 0.0 },
    { "police_cap",    1,   4, 1, 0.0 },
    { "klamp_coat",    196, 2, 1, 0.0 },
    { "nix_gun",       116, 3, 1, 0.0 },
    { "eddie_gun",     102, 2, 1, 0.0 },
    { "charred",       3,   3, 1, 0.0 },
};

#endif
