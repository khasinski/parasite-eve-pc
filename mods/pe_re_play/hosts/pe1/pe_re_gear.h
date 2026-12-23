/* How a game's guns and ammo sit on Parasite Eve's gear in the PE1 host: one table per game (RE2's in
 * pe_re_gear_re2.c), listed in pe_re_gear.c. Adding a game's gear = writing its table and listing it. */
#ifndef PE_RE_GEAR_H
#define PE_RE_GEAR_H

#include <stdint.h>

#include "ammo_types_api.h"

/* Rounds a weapon can load (a launcher): the source ammo item, its ammo type and the native PE weapon
 * effect the loaded rounds add (0 none, 9 Heat Bullets, 12 Acid Bullets). */
typedef struct {
    uint16_t item;
    const char *type;
    uint8_t effect;
} ReRound;

/* One of the game's weapons on a PE gun: its item, the ammo item it takes, the PE gun it's mounted on,
 * an ammo type when not the ammo item's, its role (PE_RE_WEAPON_*) and the rounds it loads, if several.
 * An upgraded weapon (RE2's custom guns) rides the plain one's PE gun, made stronger: `attack_pct` of
 * its Attack (0: as the base) and `extra_rounds` more in a full magazine, so it always beats the plain
 * one whatever PE gun that is. */
typedef struct {
    uint16_t item, ammo_item;
    unsigned base;
    const char *ammo_type;
    int role;
    const ReRound *rounds;
    unsigned nrounds;
    uint8_t attack_pct, extra_rounds;
} ReWeapon;

typedef struct {
    uint16_t item;                     /* an ammo item picked up */
    const char *type;                  /* the ammo type it adds to */
} ReAmmoPickup;

typedef struct PeRePe1Gear {
    const PeAmmoScheme *ammo;          /* the game's ammo types; its id is the game's id */
    const ReAmmoPickup *pickups;
    unsigned npickups;
    const ReWeapon *weapons;
    unsigned nweapons;
} PeRePe1Gear;

const PeRePe1Gear *pe_re_pe1_gear(const char *game);   /* NULL: no gear for that game */
const PeRePe1Gear *pe_re_pe1_gear_at(unsigned i);      /* the i-th listed, NULL past the end */

/* The weapon's rule for `item` in that game's gear, NULL when it has none. */
const ReWeapon *pe_re_pe1_gear_weapon(const char *game, uint16_t item);
/* A fresh PE record's Attack/Range/Bullets made the rule's (its attack_pct and extra_rounds), each kept
 * within 1..255. */
void pe_re_gear_boost(const ReWeapon *rule, uint8_t stats[3]);

extern const PeRePe1Gear pe_re_pe1_gear_re2;

#endif
