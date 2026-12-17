#ifndef WEAPON_LOOK_API_H
#define WEAPON_LOOK_API_H

/* "weapon_look" v1 (pe_wardrobe): a weapon look asked for by what is being played.
 *
 * The Wardrobe shows a look chosen for guns and one for melee weapons in Aya's hand. A game played
 * through RE-Play can hold one of its own imported weapons there instead (RE2's model of the gun its
 * scripts or its player put in her hand): while held, it stands in for the chosen look of its use.
 * In the field a held look shows whatever kind of weapon she holds (RE2's knife while hers is a gun); in
 * a battle only for its own use. The chosen looks come back on hold(NULL). It can also empty her hand in the field (RE2's Weapon_chg
 * of 0): hide(1) draws no weapon there, hide(0) brings it back. Battles keep her weapon. Nothing is saved. */

#include <stddef.h>

#define PE_WEAPON_LOOK_SERVICE "weapon_look"
#define PE_WEAPON_LOOK_SERVICE_VERSION 1

typedef struct PeWeaponLookApi {
    size_t struct_size;
    /* Hold the imported weapon `id` ("re2:weapon/pl00w07"), or let go with NULL or "". 0, or -1 when
     * `id` names no imported weapon (then nothing is held). */
    int (*hold)(const char *id);
    /* Draw no weapon in her hand in the field (1), or her weapon again (0). Check struct_size first:
     * older Wardrobes end before it. */
    void (*hide)(int on);
} PeWeaponLookApi;

#endif
