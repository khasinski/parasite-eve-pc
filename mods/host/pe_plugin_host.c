/* Native plugins: see pe_plugin.h. At start, before any mod's init, the plugins in the "mods" folder
 * are loaded (when the player allows them) and their mods are put after the built-in ones; the mod
 * host then starts them all alike. A plugin stays loaded for the rest of the run: its code may still
 * be called until the mods shut down at exit. */
#include <SDL3/SDL.h>
#include <stdio.h>
#include <string.h>

#include "pe_mod_host.h"
#include "pe_mod_menu.h"
#include "pe_plugin.h"
#include "pe_save.h"
#if PE_PLUGIN_UPDATER
#include "pe_plugin_updater.h"
#endif

#ifndef PE_NATIVE_PLUGINS
#define PE_NATIVE_PLUGINS 0             /* set by mods/CMakeLists.txt on desktops */
#endif

static const PeMod *s_list[PE_MOD_MAX_MODS + 1];

#if PE_NATIVE_PLUGINS
enum { PLUGINS_MAX = 8 };

static const PeHostApi k_host = {
    sizeof(PeHostApi), PE_HOST_API_VERSION, PE_MOD_API_VERSION,
    pe_hook_add, pe_hook_add_beside, pe_event_id, pe_event_emit, pe_service_publish, pe_service_get,
    pe_mod_is_running, pe_mod_current, pe_mod_active, pe_mod_requested, pe_mod_interactive, pe_mod_path,
    pe_mod_log, pe_mod_crash_note, pe_log, pe_toast,
    pe_save_register,
    pe_menu_begin, pe_menu_top_page, pe_menu_page, pe_menu_register_toggle, pe_menu_register_toggle_key,
    pe_menu_register_action, pe_menu_register_choice, pe_menu_register_int, pe_menu_register_info,
    pe_menu_register_tick,
};

static struct {
    SDL_SharedObject *lib;
    const PePlugin *plugin;
    PeMod mod;                          /* the plugin's, with an init that checks its services first */
} s_slot[PLUGINS_MAX];
static int s_slots;
static int s_allow;                     /* Manage mods > Allow native mods */

static int slot_init(int i) {
    const PeMod *mod = s_slot[i].plugin->mod;
    for (const PePluginService *need = s_slot[i].plugin->needs; need && need->name; need++)
        if (!pe_service_get(need->name, need->version)) {
            pe_mod_log(mod->id, "needs the %.40s service, version %d, which isn't running", need->name, need->version);
            return -1;
        }
    return mod->init ? mod->init() : 0;
}
/* The host calls an init with no arguments: one function for each slot. */
#define SLOT(i) static int init_##i(void) { return slot_init(i); }
SLOT(0) SLOT(1) SLOT(2) SLOT(3) SLOT(4) SLOT(5) SLOT(6) SLOT(7)
static int (*const k_init[PLUGINS_MAX])(void) = {init_0, init_1, init_2, init_3, init_4, init_5, init_6, init_7};

static int id_ok(const char *id) {
    if (!id || !*id || strlen(id) > 40) return 0;
    for (const char *c = id; *c; c++)
        if (!((*c >= 'a' && *c <= 'z') || (*c >= '0' && *c <= '9') || *c == '_')) return 0;
    return 1;
}
static int taken(const char *id, int count) {
    for (int i = 0; i < count; i++) if (!strcmp(s_list[i]->id, id)) return 1;
    return 0;
}

/* 0 and the mod in s_list[*count], or -1 with the reason */
static int load(const char *path, int *count, char *why, size_t n) {
    if (s_slots == PLUGINS_MAX) return snprintf(why, n, "more than %d native mods", PLUGINS_MAX), -1;
    if (*count == PE_MOD_MAX_MODS) return snprintf(why, n, "too many mods"), -1;
    SDL_SharedObject *lib = SDL_LoadObject(path);
    if (!lib) return snprintf(why, n, "not loaded: %s", SDL_GetError()), -1;
    PePluginEntry entry = (PePluginEntry)SDL_LoadFunction(lib, PE_PLUGIN_ENTRY);
    const PePlugin *p = entry ? entry(&k_host) : NULL;
    const char *bad = !entry ? "it has no " PE_PLUGIN_ENTRY
                    : !p ? "it doesn't run with this version of the game"
                    : p->struct_size < sizeof(PePlugin) ? "it is damaged"
                    : p->host_version > PE_HOST_API_VERSION ? "it is for a newer version of the game"
                    : !p->mod || !p->mod->name || !p->mod->version ? "it has no mod"
                    : !id_ok(p->mod->id) ? "its mod id isn't a short name in a-z, 0-9 and _"
                    : taken(p->mod->id, *count) ? "another mod has its id"
                    : NULL;
    if (bad) {
        snprintf(why, n, "%s", bad);
        SDL_UnloadObject(lib);
        return -1;
    }
    const int i = s_slots++;
    s_slot[i].lib = lib, s_slot[i].plugin = p, s_slot[i].mod = *p->mod;
    s_slot[i].mod.init = k_init[i];
    s_list[(*count)++] = &s_slot[i].mod;
    return 0;
}

#if defined(_WIN32)
#define PLUGIN_FILES "*.dll"
#elif defined(__APPLE__)
#define PLUGIN_FILES "*.dylib"
#else
#define PLUGIN_FILES "*.so"
#endif
#endif

const PeMod *const *pe_plugins_mods(const PeMod *const *builtin) {
    int count = 0;
    while (builtin && builtin[count] && count < PE_MOD_MAX_MODS) s_list[count] = builtin[count], count++;
    s_list[count] = NULL;
#if PE_NATIVE_PLUGINS
#if PE_PLUGIN_UPDATER
    pe_plugin_updater_apply_pending();
#endif
    pe_menu_begin(PE_MENU_MANAGE);
    pe_menu_register_toggle_key(0, "mods.native", "Allow native mods",
                                "Loads the mods in the mods folder that are programs (" PLUGIN_FILES "), at the next start. "
                                "They can do anything on your computer: only turn this on for mods you trust.",
                                &s_allow, NULL);
    pe_menu_begin(0);
#if PE_PLUGIN_UPDATER
    if (pe_mod_interactive()) pe_plugin_updater_register_menu(&s_allow);
#endif
    char dir[1024], path[1400], why[256];
    int files = 0;
    if (pe_mod_path(dir, sizeof dir, "mods")) return s_list;
    char **list = SDL_GlobDirectory(dir, PLUGIN_FILES, SDL_GLOB_CASEINSENSITIVE, &files);
    if (!list) return s_list;                                /* no such folder */
    if (files && !s_allow) pe_mod_log(NULL, "%d native mods in the mods folder not loaded: Allow native mods is off", files);
    for (int i = 0; s_allow && i < files; i++) {
        if (snprintf(path, sizeof path, "%s/%s", dir, list[i]) >= (int)sizeof path) continue;
        why[0] = 0;
        if (load(path, &count, why, sizeof why)) pe_mod_log(NULL, "native mod %s: %s", list[i], why);
        else pe_mod_log(NULL, "native mod %s: %s %s (%s), runs as a program", list[i], s_list[count - 1]->name,
                        s_list[count - 1]->version, s_list[count - 1]->id);
    }
    SDL_free(list);
    s_list[count] = NULL;
#endif
    return s_list;
}
