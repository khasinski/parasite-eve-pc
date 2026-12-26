#ifndef PE_PE1_WEAPON_FIT_H
#define PE_PE1_WEAPON_FIT_H
/* How Aya holds a weapon from another game: where its points go in the frame her own weapons are
 * stored in: the grip in her right hand (pe1_bodies.h). Works from the neutral description every
 * source gives (pe_imp_weapon.h) and names no game. Pure arithmetic: no game state, no disc, nothing
 * drawn. Looks only: a weapon's range, damage and moves stay her own weapon's. */
#include <stddef.h>
#include <stdint.h>

#include "pe_imp.h"
#include "pe_imp_weapon.h"

/* The game's own weapon kinds (its battle files 30 + kind), each with its own battle moves. */
enum {
    PE1_WEAPON_HANDGUN = 1, PE1_WEAPON_SHOTGUN, PE1_WEAPON_SMG, PE1_WEAPON_RIFLE, PE1_WEAPON_GRENADE,
    PE1_WEAPON_ROCKET, PE1_WEAPON_SPECIAL, PE1_WEAPON_CLUB, PE1_WEAPON_KINDS
};

typedef struct {
    const char *name;
    uint32_t use;                            /* PE_IMP_WEAPON_GUN or _MELEE: what may stand in for it */
    int length;                              /* her own one's, end to end */
    int reach;                               /* a look that goes further past her fist is drawn smaller, to this */
    int two_hands;                           /* her moves with it put her left hand along the gun */
} Pe1WeaponKind;

const Pe1WeaponKind *pe1_weapon_kind(int kind);   /* NULL outside 1 .. PE1_WEAPON_KINDS - 1 */

/* Model point v (a rigid part's, with its rest position added) -> her weapon's frame: turn * v + at.
 * `turn` carries the scale. */
typedef struct {
    double turn[3][3], at[3];
    double scale;                            /* her units for one of the Model's */
    double length;                           /* what that makes it, end to end */
} Pe1WeaponHold;

/* May it stand in for this kind at all? 1, or 0 with the reason in `why`. */
int pe1_weapon_suits(const PeImpWeaponInfo *info, int kind, char *why, size_t n);
/* The uses (PE_IMP_WEAPON_GUN, _MELEE) she can hold it for: 0 with the reason in `why`. */
uint32_t pe1_weapon_uses(const PeImpWeaponInfo *info, char *why, size_t n);
/* 0, or -1 with the reason in `why`. */
int pe1_weapon_hold(const PeImpModel *m, const PeImpWeaponInfo *info, int kind, Pe1WeaponHold *out, char *why, size_t n);
/* `count` points, in place, rounded and kept in range. */
void pe1_weapon_place(const Pe1WeaponHold *hold, int16_t (*vert)[3], int count);

#endif
