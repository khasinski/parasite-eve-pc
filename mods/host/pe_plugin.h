#ifndef PE_PLUGIN_H
#define PE_PLUGIN_H

/* Native plugins (docs/NATIVE_PLUGINS.md): a mod built as a library of its own (.dll, .so or .dylib in
 * the "mods" folder beside the settings), for a mod too large or too busy for a .pemod add-on: one
 * that runs every frame. It runs as the game does, with the player's rights, so the game loads one
 * only when the player turns on Manage mods > Allow native mods, and only on desktops.
 *
 * A plugin exports one function, pe_plugin_entry (PE_PLUGIN_ENTRY). The game calls it once at start,
 * before any mod starts, with the table below, and the plugin answers with its PePlugin. From then on
 * its PeMod is a mod like the built-in ones: a row in Manage mods, started in the order of `requires`,
 * off with All mods. The game exports nothing else, so a plugin calls the game only through the
 * table: the same functions as pe_mod_api.h, pe_save.h and pe_mod_menu.h, which it includes for their
 * types (and pe_hooks.h for the hook ids) but doesn't call by name.
 *
 * Versions: the table's `version` is raised when a change breaks plugins built for the one before
 * (one built for a newer version isn't loaded); new functions go at the end, and `struct_size` says
 * which are there. */

#include <stddef.h>
#include <stdint.h>

#include "pe_mod_api.h"
#include "pe_mod_menu.h"
#include "pe_save.h"

#define PE_HOST_API_VERSION 1

typedef struct PeHostApi {
    uint32_t struct_size;     /* a function past it isn't in this game */
    uint32_t version;         /* PE_HOST_API_VERSION */
    int mod_api;              /* PE_MOD_API_VERSION: the hooks, services and menus of pe_mod_api.h */

    /* pe_mod_api.h */
    int (*hook_add)(int id, PeHookFn fn, void *user, int priority, const char *mod_id);
    int (*hook_add_beside)(int id, PeHookFn fn, void *user, int priority, const char *mod_id);
    int (*event_id)(const char *name);
    int (*event_emit)(int id, void *ctx);
    int (*service_publish)(const char *name, int version, const void *api, const char *mod_id);
    const void *(*service_get)(const char *name, int version);
    int (*mod_is_running)(const char *mod_id);
    const char *(*mod_current)(void);
    int (*mod_active)(const char *mod_id);
    int (*mod_requested)(const char *mod_id);
    int (*mod_interactive)(void);
    int (*mod_path)(char *out, size_t size, const char *file);
    void (*mod_log)(const char *mod_id, const char *fmt, ...);
    void (*mod_crash_note)(const char *mod_id, const char *text);
    void (*log)(const char *tag, const char *fmt, ...);
    void (*toast)(const char *text);

    /* pe_save.h */
    int (*save_register)(const PeSaveRecord *record);

    /* pe_mod_menu.h */
    void (*menu_begin)(const char *page);
    int (*menu_top_page)(const char *page, const char *description, int order);
    int (*menu_page)(const char *sub, const char *description, int order);
    int (*menu_register_toggle)(const char *sub, const char *label, const char *description, int *flag, PeMenuPerFrame per_frame);
    int (*menu_register_toggle_key)(const char *sub, const char *key, const char *label, const char *description, int *flag,
                                    PeMenuPerFrame per_frame);
    int (*menu_register_action)(const char *sub, const char *label, const char *description, PeMenuAction action);
    int (*menu_register_choice)(const char *sub, const char *label, const char *description, int *index,
                                const char *const *names, unsigned count);
    int (*menu_register_int)(const char *sub, const char *label, const char *description, int *value, int minimum,
                             int maximum, int step);
    int (*menu_register_info)(const char *sub, const char *label, const char *description, PeMenuText text);
    int (*menu_register_tick)(PeMenuPerFrame fn);
} PeHostApi;

/* A service the plugin's mod can't start without, at the version it was written for (services match
 * by name and version). Checked when its init would run, after the mods it requires: one that isn't
 * there leaves the mod off, with one line in pe_mods.log. */
typedef struct PePluginService {
    const char *name;
    int version;
} PePluginService;

typedef struct PePlugin {
    uint32_t struct_size;           /* sizeof(PePlugin) */
    uint32_t host_version;          /* the PE_HOST_API_VERSION it was built for */
    const PeMod *mod;               /* its id must be unique: one a built-in mod or another plugin has isn't loaded */
    const PePluginService *needs;   /* ends with {NULL, 0}; or NULL */
} PePlugin;

#define PE_PLUGIN_ENTRY "pe_plugin_entry"
/* NULL: this game's table won't do (too old a version, a function missing); the plugin isn't loaded. */
typedef const PePlugin *(*PePluginEntry)(const PeHostApi *host);

#if defined(_WIN32)
#define PE_PLUGIN_EXPORT __declspec(dllexport)
#else
#define PE_PLUGIN_EXPORT __attribute__((visibility("default")))
#endif

#endif
