/* Which weapon look is chosen: one for guns, one for melee weapons, each an imported weapon's
 * catalog ID ("<game>:weapon/<name>") or none (the game's own). Knows no game; the adapter that
 * draws it asks here. For now only test runs choose one, through the environment
 * (PE_WEAPON_LOOK_GUN, PE_WEAPON_LOOK_MELEE); nothing is saved. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pe_imp_weapon.h"
#include "pe_wardrobe.h"

static struct { uint32_t use; const char *env; char id[PE_IMP_ID_MAX]; } s_look[] = {
    {PE_IMP_WEAPON_GUN, "PE_WEAPON_LOOK_GUN", ""}, {PE_IMP_WEAPON_MELEE, "PE_WEAPON_LOOK_MELEE", ""}};
enum { LOOKS = sizeof s_look / sizeof s_look[0] };
static int s_read;

static void read_env(void) {
    if (s_read) return;
    s_read = 1;
    for (int i = 0; i < LOOKS; i++) {
        const char *v = getenv(s_look[i].env);
        if (v) snprintf(s_look[i].id, sizeof s_look[i].id, "%s", v);
    }
}

/* A look held by what is being played (the weapon_look service): it stands in for its use's choice. */
static char s_held[PE_IMP_ID_MAX];
static uint32_t s_held_uses;

int pe_ward_weapon_look_hold(const char *id) {
    PeImpWeaponInfo info;
    s_held[0] = 0, s_held_uses = 0;
    if (!id || !*id) return 0;
    if (strlen(id) >= sizeof s_held || pe_imp_weapon_info(id, &info) || !info.uses) return -1;
    snprintf(s_held, sizeof s_held, "%s", id);
    s_held_uses = info.uses;
    return 0;
}

/* The held look whatever its use: in the field it shows in her hand whatever kind she holds (RE2's knife
 * while her weapon is a gun), as the source game's hand does. NULL when none is held. */
const char *pe_ward_weapon_held(void) { return s_held[0] ? s_held : NULL; }

/* Her hand emptied by what is being played (the weapon_look service): no weapon drawn in the field. */
static int s_hidden;

void pe_ward_weapon_look_hide(int on) { s_hidden = on != 0; }
int pe_ward_weapon_hidden(void) { return s_hidden; }

const char *pe_ward_weapon_look(uint32_t use) {
    read_env();
    if (s_held[0] && (s_held_uses & use)) return s_held;
    for (int i = 0; i < LOOKS; i++) if (s_look[i].use == use && s_look[i].id[0]) return s_look[i].id;
    return NULL;
}

int pe_ward_weapon_look_set(uint32_t use, const char *id) {
    read_env();
    for (int i = 0; i < LOOKS; i++) {
        if (s_look[i].use != use) continue;
        if (id && strlen(id) >= sizeof s_look[i].id) return -1;
        snprintf(s_look[i].id, sizeof s_look[i].id, "%s", id ? id : "");
        return 0;
    }
    return -1;
}
