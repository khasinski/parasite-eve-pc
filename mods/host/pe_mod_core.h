#ifndef PE_MOD_CORE_H
#define PE_MOD_CORE_H

/* The mod framework's core: the handler table, events, services, files, the log and which mod
 * code is running. No engine: any host's backend builds on it (docs/CROSS_GAME_HOSTING.md, layer 1).
 * The backend (pe_mod_host.c for PE1) decides which mods run, owns the host's hooks and wraps
 * their dispatch with its own work (saves, for PE1). */

#include <stddef.h>

#include "pe_mod_api.h"

/* Host hooks are ids 0 .. hook_count-1; mod events are named from PE_EVENT_FIRST up. */
enum { PE_EVENT_FIRST = 1024, PE_MOD_MAX_CALLS = 8, PE_MOD_PREFS_DIR_MAX = 1024 };

/* What the backend tells the core. Defined once by each host's backend. */
typedef struct PeModBackend {
    size_t size;
    int hook_count;                               /* the host's hooks, at most PE_EVENT_FIRST */
    int (*locked)(void);                          /* registration and dispatch refused now; NULL: never */
    int (*owner_available)(const char *mod_id);   /* the mod's saved data is loaded; NULL: always */
    const char *(*hook_name)(int id);             /* a host hook's name, for crash reports; NULL: "?" */
} PeModBackend;
const PeModBackend *pe_mod_backend(void);

/* Start-up: the preferences folder (from the preferences file's path) and pe_mods.log beside it. */
void pe_mod_core_open(const char *prefs_file, int interactive);
void pe_mod_core_close_log(void);
/* From now on hooks and events dispatch (before: they return 0). */
void pe_mod_core_start(void);
int pe_mod_core_started(void);

/* A dispatch, in three steps so the backend can do its own work around the handlers.
 * enter: -1 when refused (locked, nested eight deep, or `id` already dispatching).
 * run: the active handlers of `id` in priority order; 1 if one returned nonzero. check_owner:
 * skip handlers whose mod's saved data isn't loaded. */
int pe_mod_core_enter(int id);
int pe_mod_core_run(int id, void *ctx, int check_owner);
void pe_mod_core_leave(void);
int pe_mod_core_dispatch_depth(void);

/* Handlers stay registered when their mod is inactive; this sets which run. */
void pe_mod_core_refresh_handlers(int (*on)(const char *mod_id, int beside));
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
