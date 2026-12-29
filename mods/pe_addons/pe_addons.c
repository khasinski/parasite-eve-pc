/* Import add-ons: every .pemod file in the "mods" folder beside the settings is loaded at start, before
 * the built-in source games, which leave a game to the add-on that brings it. */
#include <SDL3/SDL.h>
#include <stdio.h>

#include "../import/addon/pe_imp_addon.h"
#include "pe_mod_api.h"

static int init(void) {
    char dir[1024], path[1300], why[200];
    int count = 0;
    if (pe_mod_path(dir, sizeof dir, "mods")) return 0;
    char **list = SDL_GlobDirectory(dir, "*.pemod", SDL_GLOB_CASEINSENSITIVE, &count);
    if (!list) return 0;                                     /* no such folder: no add-ons */
    for (int i = 0; i < count; i++) {
        PeImpAddonInfo info;
        why[0] = 0;
        if (snprintf(path, sizeof path, "%s/%s", dir, list[i]) >= (int)sizeof path) continue;
        if (pe_imp_addon_load(path, &info, why, sizeof why)) pe_mod_log("pe_addons", "%s: %s", list[i], why);
        else pe_mod_log("pe_addons", "%s: %s %s, %d readers", list[i], info.name, info.version, info.readers);
    }
    SDL_free(list);
    return 0;
}

const PeMod pe_mod_pe_addons = {"pe_addons", "Import add-ons", "0.1", NULL, init, NULL};
