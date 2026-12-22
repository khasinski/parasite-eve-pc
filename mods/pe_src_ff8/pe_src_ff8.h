#ifndef PE_SRC_FF8_H
#define PE_SRC_FF8_H
#include "pe_imp.h"
#include "pe_imp_rig.h"
#include "pe_imp_weapon.h"

#define FF8_TARGET_HEIGHT 1900.0    /* a character is read at this joint height, its weapons with it */

extern const PeImpRig g_ff8_human_rig;
extern const PeImpReader g_ff8_battle_char_ps1, g_ff8_weapon_ps1;
extern const PeImpWeaponSource g_ff8_weapon_source;
extern const char g_ff8_naming[];

/* Parse one FF8 PS1 battle character .DAT (7-section or 10-section) into a 15-bone human PeImpModel. */
int ff8_battle_char_parse(const uint8_t *data, uint32_t size, PeImpModel *m, char *why, size_t n);
/* The scale that parse gives the character's own units. */
int ff8_battle_char_scale(const uint8_t *data, uint32_t size, double *scale, char *why, size_t n);

/* Parse a party weapon .DAT with its owner's character .DAT (for its size) into the neutral weapon
 * frame of pe_imp_weapon.h: one part per hand. */
int ff8_weapon_parse(const uint8_t *data, uint32_t size, const uint8_t *owner, uint32_t owner_size, PeImpModel *m,
                     char *why, size_t n);

/* Where the owner holds it, measured over the starts of the animations both files share: the owner's
 * bone its origin stays with, and the spot in that bone's frame. A check on the neutral frame. */
typedef struct {
    int bone;
    double at[3];                    /* model units (the owner stands FF8_TARGET_HEIGHT) */
    double miss;                     /* how far those that agree stray, on average */
    int agree, anims;                /* animations that start within 1% of the owner's height of it */
} Ff8Grip;
int ff8_weapon_grip(const uint8_t *data, uint32_t size, const uint8_t *owner, uint32_t owner_size, Ff8Grip *grip,
                    char *why, size_t n);

#endif
