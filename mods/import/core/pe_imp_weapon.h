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
    PE_IMP_WEAPON_WORN = 1u << 2,       /* worn on the hand or arm rather than held (a glove) */
    PE_IMP_WEAPON_TWO_HANDED = 1u << 3  /* one gun its owner holds with both hands (a rifle), not a pair (`hands`) */
};

typedef struct PeImpWeaponInfo {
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

/* ---- a weapon modelled in its owner's hand ----
 * Some games store a weapon as one part with the hand round it. This takes the weapon out, into a
 * one-part Model in the neutral frame: GRIPPED, nothing left to put right (grip and droop 0), its
 * owner PE_IMP_WEAPON_TAKEN_HEIGHT tall. The hand says how that game's hands close, in the part's
 * own frame: `out` away from the wrist, where a gun points, and `thumb`, the side a gun's top is on
 * and a blade comes out of (or the opposite side, held the other way up). Both unit length.
 * `from` keeps everything. 0; 1 when the hand is empty; -1 with the reason. */
typedef struct { double out[3], thumb[3]; } PeImpHand;
#define PE_IMP_WEAPON_TAKEN_HEIGHT 2400
int pe_imp_weapon_take(const PeImpModel *from, int part, const PeImpHand *hand, uint32_t use, PeImpModel *out, char *why, size_t n);
/* The same for a reader: catalogs it as `id`, if there is a weapon there. 0, or -1 with the reason. */
int pe_imp_weapon_take_emit(PeImpSink *sink, const PeImpModel *from, int part, const PeImpHand *hand, uint32_t use,
                            const char *id, const char *name, char *why, size_t n);

void pe_imp_weapons_reset(void);                        /* with pe_imp_registry_reset (tests) */

#endif
