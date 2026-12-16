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

const char *pe_ward_weapon_look(uint32_t use) {
    read_env();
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
