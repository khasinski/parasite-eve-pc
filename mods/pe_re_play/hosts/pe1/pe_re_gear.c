/* The games whose gear the PE1 host knows (pe_re_gear.h). */
#include <string.h>

#include "pe_re_gear.h"

static const PeRePe1Gear *const k_gear[] = {&pe_re_pe1_gear_re2};

const PeRePe1Gear *pe_re_pe1_gear_at(unsigned i) {
    return i < sizeof k_gear / sizeof *k_gear ? k_gear[i] : NULL;
}

const ReWeapon *pe_re_pe1_gear_weapon(const char *game, uint16_t item) {
    const PeRePe1Gear *gear = pe_re_pe1_gear(game);
    for (unsigned i = 0; gear && item && i < gear->nweapons; i++)
        if (gear->weapons[i].item == item) return &gear->weapons[i];
    return NULL;
}

void pe_re_gear_boost(const ReWeapon *rule, uint8_t stats[3]) {
    if (!rule || !stats) return;
    if (rule->attack_pct && stats[0]) {
        unsigned attack = (stats[0] * (unsigned)rule->attack_pct + 50) / 100;
        if (rule->attack_pct > 100 && attack <= stats[0]) attack = stats[0] + 1u;   /* always a step up */
        stats[0] = (uint8_t)(attack > 255 ? 255 : attack < 1 ? 1 : attack);
    }
    if (rule->extra_rounds && stats[2]) {
        const unsigned rounds = stats[2] + (unsigned)rule->extra_rounds;
        stats[2] = (uint8_t)(rounds > 255 ? 255 : rounds);
    }
}

const PeRePe1Gear *pe_re_pe1_gear(const char *game) {
    if (!game) return NULL;
    for (unsigned i = 0; i < sizeof k_gear / sizeof *k_gear; i++)
        if (k_gear[i]->ammo && !strcmp(k_gear[i]->ammo->id, game)) return k_gear[i];
    return NULL;
}
