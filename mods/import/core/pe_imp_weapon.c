/* The weapon sources (pe_imp_weapon.h). Knows no game by name. */
#include <string.h>

#include "pe_imp_weapon.h"

#define MAX_SOURCES 32                  /* as many as there are games (pe_imp_registry.c) */

static const PeImpWeaponSource *s_source[MAX_SOURCES];
static int s_sources;

int pe_imp_add_weapons(const PeImpWeaponSource *s) {
    if (!s || s->api.version != PE_IMP_API_VERSION || s->api.size != sizeof *s || !s->game || !*s->game ||
        strchr(s->game, ':') || !s->describe || s_sources == MAX_SOURCES)
        return -1;
    for (int i = 0; i < s_sources; i++) if (!strcmp(s_source[i]->game, s->game)) return -1;
    s_source[s_sources++] = s;
    return 0;
}

int pe_imp_weapon_sources(void) { return s_sources; }
const PeImpWeaponSource *pe_imp_weapon_source(int i) { return i >= 0 && i < s_sources ? s_source[i] : NULL; }

int pe_imp_weapon_info(const char *asset_id, PeImpWeaponInfo *out) {
    PeImpWeaponInfo in;
    const char *colon = asset_id ? strchr(asset_id, ':') : NULL;
    if (!colon) return -1;
    const size_t len = (size_t)(colon - asset_id);
    for (int i = 0; i < s_sources; i++) {
        if (strlen(s_source[i]->game) != len || strncmp(s_source[i]->game, asset_id, len)) continue;
        memset(&in, 0, sizeof in);
        in.part = -1, in.hands = 1;
        if (s_source[i]->describe(colon + 1, &in) || !in.uses || in.hands < 1) return -1;
        if (out) *out = in;
        return 0;
    }
    return -1;
}

void pe_imp_weapons_reset(void) { s_sources = 0; }
