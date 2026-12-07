#ifndef PE_MOD_CORE_H
#define PE_MOD_CORE_H

/* The mod framework's core: the mods (started in dependency order, Manage mods, running alone), the
 * handler table, events, services, files, the log and which mod code is running; the F1 rows and
 * pe_mods.ini are pe_mod_menu.c. No engine: any host's backend builds on them
 * (docs/CROSS_GAME_HOSTING.md, layer 1). The backend (pe_mod_host.c for PE1) owns the host's hooks,
 * wraps their dispatch with its own work (saves, for PE1) and draws the F1 panel. */

#include <stddef.h>

#include "pe_mod_api.h"

/* Host hooks are ids 0 .. hook_count-1; mod events are named from PE_EVENT_FIRST up. */
enum { PE_EVENT_FIRST = 1024, PE_MOD_MAX_CALLS = 8, PE_MOD_PREFS_DIR_MAX = 1024, PE_MOD_MAX_MODS = 64 };

/* What the backend tells the core. Defined once by each host's backend. */
typedef struct PeModBackend {
    size_t size;
    int hook_count;                               /* the host's hooks, at most PE_EVENT_FIRST */
    int (*locked)(void);                          /* registration and dispatch refused now; NULL: never */
    int (*owner_available)(const char *mod_id);   /* the mod's saved data is loaded; NULL: always */
    const char *(*hook_name)(int id);             /* a host hook's name, for crash reports; NULL: "?" */
    int frame_hook;                               /* the host hook run once a frame (F1 ticks); -1: none */
    int all_mods_default;                         /* All mods' row before the player sets it */
    int (*default_on)(const PeMod *mod);          /* a mod's own row before the player sets it; NULL: on */
    int (*needs_master)(const PeMod *mod);        /* held back while All mods is off; NULL: every mod */
    const char *game_title;                       /* optional host title for panel headers; NULL: "MODS" */
} PeModBackend;
const PeModBackend *pe_mod_backend(void);

#define PE_MOD_BACKEND_HAS(b, field) \
    ((b) && (b)->size >= offsetof(PeModBackend, field) + sizeof((b)->field) && (b)->field)

/* Start-up: the preferences folder (from the preferences file's path) and pe_mods.log beside it. */
void pe_mod_core_open(const char *prefs_file, int interactive);
void pe_mod_core_close_log(void);
/* From now on hooks and events dispatch (before: they return 0), the inactive mods' handlers skipped. */
void pe_mod_core_start(void);
int pe_mod_core_started(void);

/* The mods: the build's list (NULL-terminated), its Manage mods rows, every init in dependency order,
 * and which mods run. Only start-up names the list: code a hook can reach must not, or every mod
 * links into whatever calls a hook. Shutdown runs the running mods' shutdowns (also at exit) and
 * closes the log. */
void pe_mod_core_start_mods(const PeMod *const *mods);
void pe_mod_core_shutdown(void);
int pe_mod_core_count(void);
const PeMod *pe_mod_core_mod(int i);
int pe_mod_core_running_count(void);
const PeMod *pe_mod_core_running(int i);
/* All mods, and the i-th mod's own row: as set now (for the next start) or as at this start. */
int pe_mod_core_all(int at_start);
int pe_mod_core_on(int i, int at_start);
/* Set them for the next start; then pe_mod_manage_refresh() and pe_menu_save_settings(). -1 before
 * Manage mods is ready. */
int pe_mod_core_request_all(int on);
int pe_mod_core_request(int i, int on);
/* For crash reports: the i-th mod's Manage mods note and its pe_mod_crash_note text, and a mod's
 * name ("the mod host" for the host's own). */
const char *pe_mod_core_note(int i);
const char *pe_mod_core_crash_text(int i);
const char *pe_mod_core_label(const char *mod_id);

/* The F1 rows' settings file (pe_mod_menu.c). */
void pe_menu_load_settings(void);
void pe_menu_alias_setting(const char *key, const char *legacy);
void pe_menu_save_settings(void);

/* A dispatch, in three steps so the backend can do its own work around the handlers.
 * enter: -1 when refused (locked, nested eight deep, or `id` already dispatching).
 * run: the active handlers of `id` in priority order; 1 if one returned nonzero. check_owner:
 * skip handlers whose mod's saved data isn't loaded. */
int pe_mod_core_enter(int id);
int pe_mod_core_run(int id, void *ctx, int check_owner);
void pe_mod_core_leave(void);
int pe_mod_core_dispatch_depth(void);

/* The i-th handler's mod and whether it runs; 0 past the last. */
int pe_mod_core_handler(int i, const char **mod_id, int *active);

/* Around every call into a mod: what crash reports name as the running mod code
 * (what: "hook", "per-frame tick", "F1 row"...; detail: which one, or NULL). */
void pe_mod_call_begin(const char *mod_id, const char *what, const char *detail);
void pe_mod_call_end(void);
int pe_mod_core_call_depth(void);
/* The i-th call kept (0 outermost, fewer than PE_MOD_MAX_CALLS); 0 if not kept. */
int pe_mod_core_call(int i, const char **mod_id, const char **what, const char **detail);

#endif
