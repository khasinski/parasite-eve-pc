/* The games whose gear the PE1 host knows (pe_re_gear.h). */
#include <string.h>

#include "pe_re_gear.h"

static const PeRePe1Gear *const k_gear[] = {&pe_re_pe1_gear_re2};

const PeRePe1Gear *pe_re_pe1_gear_at(unsigned i) {
    return i < sizeof k_gear / sizeof *k_gear ? k_gear[i] : NULL;
}

const PeRePe1Gear *pe_re_pe1_gear(const char *game) {
    if (!game) return NULL;
    for (unsigned i = 0; i < sizeof k_gear / sizeof *k_gear; i++)
        if (k_gear[i]->ammo && !strcmp(k_gear[i]->ammo->id, game)) return k_gear[i];
    return NULL;
}
