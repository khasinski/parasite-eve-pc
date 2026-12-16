#ifndef PE_IMP_WEAPON_H
#define PE_IMP_WEAPON_H
/* Weapons from other games, described the same way whatever game they come from. A source mod
 * (pe_src_<game>) registers one PeImpWeaponSource; whoever lists or wears weapons asks here and
 * never names a game. The weapon's mesh is an ordinary catalogued Model ("<game>:weapon/<name>").
 *
 * The neutral frame (trait PE_IMP_WEAPON_GRIPPED): each part is one hand's piece, its origin at the
 * grip (the middle of the fist), the barrel or blade toward -Z, its top toward -Y, +X its left when
 * looking along it (y down, as every Model). A source whose Models aren't in that frame yet leaves
 * the trait off: such a weapon can be looked at, not held. */
#include "pe_imp.h"

enum {                                  /* PeImpWeaponInfo.uses: what it can stand in for */
    PE_IMP_WEAPON_GUN = 1u << 0,
    PE_IMP_WEAPON_MELEE = 1u << 1       /* a gunblade is both */
};
enum {                                  /* PeImpWeaponInfo.traits */
    PE_IMP_WEAPON_GRIPPED = 1u << 0,    /* in the neutral frame above */
    PE_IMP_WEAPON_JOINTED = 1u << 1,    /* bends in its own game (a whip): stored straight */
    PE_IMP_WEAPON_WORN = 1u << 2        /* worn on the hand or arm rather than held (a glove) */
};

typedef struct {
    uint32_t uses, traits;
    int part;                           /* the Model's part that is the weapon; -1: all of it */
    int hands;                          /* hands it takes a piece in: 1, or 2 (a pair) */
    int32_t owner_height;               /* its owner's joint height in the Model's units, to scale it
                                         * to another character; 0: not known */
    /* What the Model leaves to put right before another character can hold it, both measured on the
     * Model as it is stored; all 0: nothing. */
    int32_t grip[3];                    /* the middle of the handle, in the Model's units */
    int droop;                          /* how far the barrel or blade points below -Z, tenths of a degree */
} PeImpWeaponInfo;

typedef struct {
    PeImpApi api;                       /* {PE_IMP_API_VERSION, sizeof(PeImpWeaponSource)} */
    const char *game;                   /* as given to pe_imp_add_game */
    /* Fill `out` (zeroed, part -1, hands 1) for the catalog's local ID ("weapon/revolver"): 0, or -1
     * when that asset isn't a weapon (an empty hand, its moves, a person). */
    int (*describe)(const char *local_id, PeImpWeaponInfo *out);
} PeImpWeaponSource;

int pe_imp_add_weapons(const PeImpWeaponSource *s);     /* 0, or -1 (bad, or the game has one) */
int pe_imp_weapon_sources(void);
const PeImpWeaponSource *pe_imp_weapon_source(int i);   /* in the order added; NULL past the end */
/* Describe "<game>:<local id>": 0, or -1 when it isn't a registered source's weapon. */
int pe_imp_weapon_info(const char *asset_id, PeImpWeaponInfo *out);
void pe_imp_weapons_reset(void);                        /* with pe_imp_registry_reset (tests) */

#endif
