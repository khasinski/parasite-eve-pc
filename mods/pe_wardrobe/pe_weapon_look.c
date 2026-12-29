/* Which weapon look is chosen: one for guns, one for melee weapons, each an imported weapon's
 * catalog ID ("<game>:weapon/<name>") or none (the game's own). Knows no game; the adapter that
 * draws it asks here. The player picks them in the Wardrobe screen; they are kept in the profile,
 * as slots of the character beside her outfit ("body"). A test run can choose instead, unsaved,
 * through PE_WEAPON_LOOK_GUN and PE_WEAPON_LOOK_MELEE: a pick in the screen then takes over. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pe_imp_weapon.h"
#include "pe_wardrobe.h"

static struct { uint32_t use; const char *slot, *env; char id[PE_IMP_ID_MAX]; } s_look[] = {
    {PE_IMP_WEAPON_GUN, "gun_look", "PE_WEAPON_LOOK_GUN", ""}, {PE_IMP_WEAPON_MELEE, "melee_look", "PE_WEAPON_LOOK_MELEE", ""}};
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

/* The held look whatever its use: in the field it shows in her hand whatever kind she holds (a knife
 * while her weapon is a gun), as the other game's hand does. NULL when none is held. */
const char *pe_ward_weapon_held(void) { return s_held[0] ? s_held : NULL; }

/* Her hand emptied by what is being played (the weapon_look service): no weapon drawn in the field. */
static int s_hidden;

void pe_ward_weapon_look_hide(int on) { s_hidden = on != 0; }
int pe_ward_weapon_hidden(void) { return s_hidden; }

const char *pe_ward_weapon_look(uint32_t use) {
    read_env();
    if (s_held[0] && (s_held_uses & use)) return s_held;
    for (int i = 0; i < LOOKS; i++) {
        if (s_look[i].use != use) continue;
        const char *id = s_look[i].id[0] ? s_look[i].id : pe_ward_profile_worn_for(pe_wardrobe_host()->active_character(), s_look[i].slot);
        return id && *id ? id : NULL;
    }
    return NULL;
}

int pe_ward_weapon_look_set(uint32_t use, const char *id) {
    read_env();
    for (int i = 0; i < LOOKS; i++) {
        if (s_look[i].use != use) continue;
        if (id && strlen(id) >= PE_WARD_KEY_MAX) return -1;             /* a cut ID would name nothing */
        s_look[i].id[0] = 0;
        pe_ward_profile_set_worn_for(pe_wardrobe_host()->active_character(), s_look[i].slot, id);
        return 0;
    }
    return -1;
}
