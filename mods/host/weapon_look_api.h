#ifndef WEAPON_LOOK_API_H
#define WEAPON_LOOK_API_H

/* "weapon_look" v1 (pe_wardrobe): a weapon look asked for by what is being played.
 *
 * The Wardrobe shows a look chosen for guns and one for melee weapons in Aya's hand. A mod that plays
 * another game through PE can hold one of that game's imported weapons there instead (the weapon its
 * scripts or its player put in her hand): while held, it stands in for the chosen look of its use. In
 * the field a held look shows whatever kind of weapon she holds (a knife while hers is a gun); in a
 * battle only for its own use. The chosen looks come back on hold(NULL). It can also empty her hand in
 * the field: hide(1) draws no weapon there, hide(0) brings it back. Battles keep her weapon. Nothing is
 * saved. Main thread only. */

#include <stddef.h>

#define PE_WEAPON_LOOK_SERVICE "weapon_look"
#define PE_WEAPON_LOOK_SERVICE_VERSION 1

typedef struct PeWeaponLookApi {
    size_t struct_size;
    /* Hold the imported weapon `id` (its catalog ID, "<game>:weapon/<name>"), or let go with NULL or "".
     * 0, or -1 when `id` names no imported weapon (then nothing is held). */
    int (*hold)(const char *id);
    /* Draw no weapon in her hand in the field (1), or her weapon again (0). */
    void (*hide)(int on);
} PeWeaponLookApi;

#endif
