/* Mod host: starts the mods, owns the hook table, services and events.
 *
 * The game calls pe_hook_dispatch() from its PE_HOOK lines (pe_hooks.h).
 * PE_HOOK_INIT starts the host: settings are read, mods start in dependency
 * order, and the Mods panel is installed for interactive runs. Hooks before
 * that do nothing. */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef PE_PS5_PLUGINS
#include <SDL3/SDL_log.h>
#endif

#include "pe_game.h"
#include "pe_chrysler_save.h"
#include "pe_main_menu.h"
#include "pe_mod_host.h"
#include "pe_mod_menu.h"
#include "pe_pages.h"
#include "pe_present.h"
#include "pe_preview_graphics.h"
#include "pe_registry.h"
#include "pe_save.h"
#include "pe_save_dispatch.h"
#include "pe_recovery_snapshot.h"
#include "pe_extension_store.h"
#include "pe_inventory_api.h"
#include "pe_api_native.h"
#include "pe_shop_api.h"
#include "pe_profile_transactions.h"
#include "pe_economy_policy.h"
void pe_debug_control_install(void);   /* pe_debug_control.c */

#define PE_INV_CMD_START_NEW_GAME 1117   /* the EX Game's start (Inv_DispatchCommand) */

extern const PeMod *const g_pe_mods[]; /* generated: pe_mod_list.c */

/* Room for every mod in the tree at once (the default list plus the opt-in mods, with RE play):
 * that set registers more than 256 handlers and 32 services, and a full table refuses the rest. */
enum { PE_MAX_HANDLERS = 512, PE_MAX_EVENTS = 64, PE_MAX_SERVICES = 64, PE_MAX_MODS = 64 };
/* Every mod of the build, filled when the mods start. Code a hook can reach reads this, not
 * g_pe_mods: naming that table links every mod into whatever calls a hook. */
static const PeMod *s_mods[PE_MAX_MODS];

typedef struct {
    int id, priority, order;
    PeHookFn fn;
    void *user;
    const char *mod_id;
    int active;      /* its mod is active (set when the mods have started) */
    int beside;      /* keeps running while another mod runs alone (pe_hook_add_beside) */
} PeHandler;

typedef struct {
    const char *name;
    int version;
    const void *api;
    const char *mod_id;
} PeService;

static PeHandler s_handlers[PE_MAX_HANDLERS];
static int s_handler_count, s_handler_order;
static const char *s_events[PE_MAX_EVENTS];
static int s_event_count;
static PeService s_services[PE_MAX_SERVICES];
static int s_service_count;
static const PeMod *s_running[PE_MAX_MODS];
static int s_running_count;
static int s_started, s_interactive;
static int s_dispatch_depth, s_dispatch_ids[8];
static char s_prefs_dir[1024];
static FILE *s_log;

/* ---- files and log ---- */

int pe_mod_path(char *out, size_t size, const char *file) {
    int n = snprintf(out, size, "%s%s", s_prefs_dir, file);
    return n > 0 && (size_t)n < size ? 0 : -1;
}

void pe_mod_log(const char *mod_id, const char *fmt, ...) {
    char line[512];
    va_list args;
    va_start(args, fmt);
    vsnprintf(line, sizeof(line), fmt, args);
    va_end(args);
    fprintf(stderr, "[mods] %s: %s\n", mod_id ? mod_id : "host", line);
    if (s_log) {
        fprintf(s_log, "%s: %s\n", mod_id ? mod_id : "host", line);
        fflush(s_log);
    }
}

void pe_log(const char *tag, const char *fmt, ...) {
    static FILE *play;
    static int tried, event = -1;
    char path[1100], text[1100];
    va_list args;
    PeLogLine line;
    va_start(args, fmt);
    vsnprintf(text, sizeof(text), fmt, args);
    va_end(args);
    if (!play && !tried) {
        tried = 1;
#ifdef PE_PS5_PLUGINS
        /* Keep play events in the same opt-in session as CRT and mod output. */
        (void)path;
#else
        if (pe_mod_path(path, sizeof(path), "pe_play.log") == 0) { play = fopen(path, "a"); }
#endif
    }
    if (play) {
        fprintf(play, "%s %s\n", tag, text);
        fflush(play);
    }
#ifdef PE_PS5_PLUGINS
    fprintf(stderr, "[play] %s %s\n", tag, text);
#endif
    if (event < 0) { event = pe_event_id(PE_EVENT_LOG_LINE); }
    line.tag = tag;
    line.text = text;
    pe_event_emit(event, &line);                 /* e.g. the detailed play log copies it */
}

int pe_mod_interactive(void) { return s_interactive; }
static int pe_manage_requested(int i, unsigned visiting);
static int s_manage_count;
int pe_mod_requested(const char *mod_id) {
    for (int i = 0; mod_id && i < s_manage_count; i++)
        if (!strcmp(s_mods[i]->id, mod_id)) return pe_manage_requested(i, 0);
    return 0;
}

static int s_save_committed_event = -1;
static void pe_announce_save_committed(const char *path) {
    if (s_save_committed_event >= 0) pe_event_emit(s_save_committed_event, (void *)path);
}

/* ---- what mod code is running, for crash reports ----
 * Each call into a mod (start, shutdown, a hook or event handler, a per-frame tick, an F1 row)
 * is marked here, innermost last: two stores per call. */
enum { PE_MAX_CALLS = 8 };
static struct { const char *mod_id, *what, *detail; } s_calls[PE_MAX_CALLS];
static int s_call_depth;

void pe_mod_call_begin(const char *mod_id, const char *what, const char *detail) {
    if (s_call_depth < PE_MAX_CALLS) {
        s_calls[s_call_depth].mod_id = mod_id;
        s_calls[s_call_depth].what = what;
        s_calls[s_call_depth].detail = detail;
    }
    s_call_depth++;
}

void pe_mod_call_end(void) {
    if (s_call_depth > 0) s_call_depth--;
}

/* ---- hooks and events ---- */

static int pe_hook_insert(int id, PeHookFn fn, void *user, int priority, const char *mod_id, int beside) {
    int i;
    if (s_dispatch_depth || pe_reg_callback_active()) return -1; /* registration is structural: never change an in-flight table */
    if (!fn || id < 0 || id >= PE_HOOK_COUNT + s_event_count || s_handler_count >= PE_MAX_HANDLERS)
        return -1;
    /* Keep the table sorted by (id, priority, registration order). */
    for (i = s_handler_count; i > 0; i--) {
        PeHandler *prev = &s_handlers[i - 1];
        if (prev->id < id || (prev->id == id && prev->priority <= priority)) break;
        s_handlers[i] = *prev;
    }
    s_handlers[i] = (PeHandler){id, priority, s_handler_order++, fn, user, mod_id, 1, beside};
    s_handler_count++;
    return 0;
}

int pe_hook_add(int id, PeHookFn fn, void *user, int priority, const char *mod_id) {
    return pe_hook_insert(id, fn, user, priority, mod_id, 0);
}

int pe_hook_add_beside(int id, PeHookFn fn, void *user, int priority, const char *mod_id) {
    return pe_hook_insert(id, fn, user, priority, mod_id, 1);
}

int pe_hook_dispatch(int id, void *ctx);

int pe_event_id(const char *name) {
    int i;
    if(pe_reg_callback_active())return -1;
    for (i = 0; i < s_event_count; i++)
        if (strcmp(s_events[i], name) == 0) return PE_HOOK_COUNT + i;
    if (s_event_count >= PE_MAX_EVENTS) return -1;
    s_events[s_event_count] = name;
    return PE_HOOK_COUNT + s_event_count++;
}

int pe_event_emit(int id, void *ctx) {
    return id >= PE_HOOK_COUNT ? pe_hook_dispatch(id, ctx) : -1;
}

/* ---- services ---- */

int pe_service_publish(const char *name, int version, const void *api, const char *mod_id) {
    if(pe_reg_callback_active())return -1;
    if (pe_service_get(name, version) || s_service_count >= PE_MAX_SERVICES) return -1;
    s_services[s_service_count++] = (PeService){name, version, api, mod_id};
    pe_mod_log(mod_id, "service %s v%d", name, version);
    return 0;
}

/* An inactive mod's services aren't offered: its code must not run through another mod. */
const void *pe_service_get(const char *name, int version) {
    int i;
    for (i = 0; i < s_service_count; i++)
        if (s_services[i].version == version && strcmp(s_services[i].name, name) == 0)
            return pe_mod_active(s_services[i].mod_id) && pe_save_owner_available(s_services[i].mod_id) && pe_extension_owner_available(s_services[i].mod_id) ? s_services[i].api : NULL;
    return NULL;
}

/* ---- start-up ----
 * Every mod's init runs, so its F1 pages are there to browse and set up; but only ACTIVE mods
 * touch the game: the handlers, per-frame ticks, services and main-menu rows of an inactive mod
 * (off in Manage mods, All mods off, or a mod it needs inactive) are skipped. Mods' inits only
 * register, so the game plays as the original with every mod inactive. */
static const char *s_inited_ids[PE_MAX_MODS];
static int s_inited_count;
static const char *s_current_mod;          /* the mod whose init is running */
static const char *s_alone_mod;            /* asked to run alone (pe_mod_run_alone) */
static int s_mod_state[PE_MAX_MODS], s_mod_count;

int pe_mod_run_alone(void) {
    if (!s_current_mod || (s_alone_mod && strcmp(s_alone_mod, s_current_mod) != 0)) return -1;
    s_alone_mod = s_current_mod;
    return 0;
}

int pe_mod_is_running(const char *mod_id) {
    int i;
    if (!mod_id) return 0;
    for (i = 0; i < s_running_count; i++)
        if (strcmp(s_running[i]->id, mod_id) == 0) return 1;
    return 0;
}

const char *pe_mod_current(void) { return s_current_mod; }

/* The host's own (NULL, "host", "menu") are always active; a mod while it is starting too. A mod
 * whose init failed is still one of the mods, so it isn't active either. */
int pe_mod_active(const char *mod_id) {
    int i;
    if (!mod_id || !s_started) return 1;
    for (i = 0; i < s_mod_count; i++)
        if (strcmp(s_mods[i]->id, mod_id) == 0) return pe_mod_is_running(mod_id);
    return 1;
}

static int pe_inited(const char *mod_id) {
    int i;
    for (i = 0; i < s_inited_count; i++) if (strcmp(s_inited_ids[i], mod_id) == 0) return 1;
    return 0;
}

static int pe_requires_inited(const PeMod *mod) {
    const char *const *req;
    for (req = mod->requires; req && *req; req++)
        if (!pe_inited(*req)) return 0;
    return 1;
}

static int pe_requires_met(const PeMod *mod) {
    const char *const *req;
    for (req = mod->requires; req && *req; req++)
        if (!pe_mod_is_running(*req)) return 0;
    return 1;
}

static void pe_shutdown_mods(void) {
    while (s_running_count > 0) {
        const PeMod *mod = s_running[--s_running_count];
        if (mod->shutdown) {
            pe_mod_call_begin(mod->id, "shutdown", NULL);
            mod->shutdown();
            pe_mod_call_end();
        }
    }
    if (s_log) fclose(s_log);
    s_log = NULL;
}

void pe_mods_shutdown_now(void){pe_shutdown_mods();}

/* ---- Manage mods (F1): every built-in mod, on or off from the next start ----
 * "All mods" first, OFF by default: until a player turns it on, no mod starts and the game plays
 * as the original (only F1 and this page are there, to turn it on). Then a toggle per mod. All are
 * saved in pe_mods.ini like any row and read before the mods start, so a mod turned off doesn't
 * start at all (nor do the mods that need it). */
static int s_all_on;
static int s_mod_on[PE_MAX_MODS];
static char s_mod_note[PE_MAX_MODS][192];
static char s_crash_note[PE_MAX_MODS][512];   /* pe_mod_crash_note: printed in the crash report's Mods section */
static char s_all_note[192];
static int s_manage_ready, s_boot_all;
static int s_boot_mod_on[PE_MAX_MODS], s_boot_state[PE_MAX_MODS];
enum { PE_MOD_RUNNING, PE_MOD_OFF, PE_MOD_NEEDS, PE_MOD_FAILED, PE_MOD_ALL_OFF, PE_MOD_ALONE };
/* Language packs and the font are the mods All mods doesn't hold back: a player who picks a
 * language or a font gets it with every gameplay mod still off. Their own Manage mods rows turn
 * them off, and with no language picked, or the Original font, the game's text stays as it is. */
static int pe_mod_needs_master(const PeMod *mod) {
    return strcmp(mod->id, "pe_lang") != 0 && strcmp(mod->id, "pe_fonts") != 0;
}
static int pe_manage_requested(int i, unsigned visiting) {
    const char *const *req; int j;
    if((!s_all_on && pe_mod_needs_master(s_mods[i])) || !s_mod_on[i] || (visiting & (1u << i)))return 0;
    visiting |= 1u << i;
    for(req=s_mods[i]->requires;req && *req;req++) {
        for(j=0;j<s_manage_count;j++)if(!strcmp(*req,s_mods[j]->id))break;
        if(j==s_manage_count || !pe_manage_requested(j,visiting))return 0;
    }
    return 1;
}
void pe_mod_manage_refresh(void) {
    static int logged_all=-1,logged_mods[PE_MAX_MODS];
    static unsigned log_budget=64;
    static const char *const now[]={"running","Off","dependency blocked","failed to start","Off (master was Off)","Off (another mod runs alone)"};
    int i,pending=0,changed;
    if(!s_manage_ready)return;
    changed=logged_all!=s_all_on;
    pending=s_all_on!=s_boot_all;
    for(i=0;i<s_manage_count;i++) {
        if(s_mod_on[i]!=s_boot_mod_on[i])pending=1;
        if(s_mod_on[i]!=logged_mods[i])changed=1;
    }
    snprintf(s_all_note,sizeof(s_all_note),"Master now: %s. Next launch: %s. %s",s_boot_all?"On":"Off",s_all_on?"On":"Off",pending?"Restart game to apply.":"No pending change.");
    for(i=0;i<s_manage_count;i++) {
        int requested=pe_manage_requested(i,0);
        snprintf(s_mod_note[i],sizeof(s_mod_note[i]),"%s %s. Now: %s. Next launch: %s. %s",s_mods[i]->id,s_mods[i]->version,now[s_boot_state[i]],requested?"enabled":(!s_all_on&&pe_mod_needs_master(s_mods[i])?"master Off":(!s_mod_on[i]?"Off":"dependency blocked")),pending?"Restart game to apply.":"Startup activation; settings do not hot-start mods.");
    }
#ifdef PE_PS5_PLUGINS
    if(changed && log_budget) {
        --log_budget;
        SDL_Log("[PS5 mods] master_now=%d master_next_launch=%d restart_required=%d activation=startup-only prefs=pe_mods.ini",s_boot_all,s_all_on,pending);
        for(i=0;i<s_manage_count;i++)SDL_Log("[PS5 mods] id=%s startup_state=%d requested_toggle=%d next_dependencies_enabled=%d",s_mods[i]->id,s_boot_state[i],s_mod_on[i],pe_manage_requested(i,0));
    }
#else
    (void)changed;(void)log_budget;
#endif
    logged_all=s_all_on;for(i=0;i<s_manage_count;i++)logged_mods[i]=s_mod_on[i];
}

static void pe_manage_register(int mod_count) {
    int i;
    pe_menu_top_page(PE_MENU_MANAGE, "Turn mods on or off. Changes apply the next time the game starts.", 100000);
    pe_menu_begin(PE_MENU_MANAGE);
#if defined(PE_PS5_PLUGINS) && defined(PE_PS5_GPU_NATIVE)
    s_all_on = 1; /* Temporary native debug default ONLY; restored explicit Off wins. */
#else
    s_all_on = 0;
#endif
    s_manage_count=mod_count;
    pe_menu_register_toggle(0, "All mods", s_all_note, &s_all_on, NULL);
    for (i = 0; i < mod_count; i++) {
        /* Randomizer requires an explicit opt-in while it is being worked on. */
        s_mod_on[i] = strcmp(s_mods[i]->id, "pe_randomizer") != 0;
#ifdef PE_PS5_PLUGINS
        /* Balance changes require an explicit per-mod choice on PS5. */
        if (!strcmp(s_mods[i]->id, "pe_rebalance")) s_mod_on[i] = 0;
#endif
        pe_menu_register_toggle(0, s_mods[i]->name, s_mod_note[i], &s_mod_on[i], NULL);
    }
    pe_menu_begin(0);
}

/* Startup state remains immutable; requested values are refreshed while paused. */
static void pe_manage_notes(int mod_count, const int *state) {
    int i;s_boot_all=s_all_on;
    for(i=0;i<mod_count;i++){s_boot_mod_on[i]=s_mod_on[i];s_boot_state[i]=state[i];}
    s_manage_ready=1;pe_mod_manage_refresh();
}


/* Stood aside only for a mod that runs alone: its beside hooks go on. A mod off in Manage mods stays off. */
static int pe_mod_aside(const char *mod_id) {
    int i;
    for (i = 0; i < s_mod_count; i++)
        if (strcmp(s_mods[i]->id, mod_id) == 0) return s_mod_state[i] == PE_MOD_ALONE;
    return 0;
}

static void pe_handlers_refresh(void) {
    int i;
    for (i = 0; i < s_handler_count; i++) {
        PeHandler *h = &s_handlers[i];
        h->active = pe_mod_active(h->mod_id) || (h->beside && h->mod_id && pe_mod_aside(h->mod_id));
    }
}

/* The mod that runs alone keeps running; every other running one goes back to inactive. */
static void pe_alone_apply(void) {
    int i;
    for (i = 0; i < s_mod_count; i++)
        if (s_mod_state[i] == PE_MOD_RUNNING && strcmp(s_mods[i]->id, s_alone_mod) != 0) {
            s_mod_state[i] = PE_MOD_ALONE;
            pe_mod_log(s_mods[i]->id, "inactive (%s runs alone): pages only", s_alone_mod);
        }
    s_running_count = 0;
    for (i = 0; i < s_mod_count; i++)
        if (strcmp(s_mods[i]->id, s_alone_mod) == 0) s_running[s_running_count++] = s_mods[i];
}

/* A running session turns alone: a save asked for it, before any record of that save went back.
 * Each other mod gets its shutdown, which takes back what it changed in the game. */
int pe_mod_stand_alone(const char *mod_id) {
    int i;
    if (!s_started || !mod_id || !pe_mod_is_running(mod_id) || s_alone_mod) return 0;
    for (i = s_running_count - 1; i >= 0; i--) {
        const PeMod *mod = s_running[i];
        if (!mod->shutdown || strcmp(mod->id, mod_id) == 0) continue;
        pe_mod_call_begin(mod->id, "shutdown", NULL);
        mod->shutdown();
        pe_mod_call_end();
    }
    s_alone_mod = mod_id;
    pe_alone_apply();
    pe_handlers_refresh();
    pe_manage_notes(s_mod_count, s_mod_state);
    pe_mod_log(mod_id, "runs alone from here on: a save asked for it");
    return 1;
}

static void pe_start_mods(void) {
    int mod_count = 0, tried[PE_MAX_MODS] = {0}, *state = s_mod_state, progress = 1, i;

    while (g_pe_mods[mod_count] && mod_count < PE_MAX_MODS) { s_mods[mod_count] = g_pe_mods[mod_count]; mod_count++; }
    s_mod_count = mod_count;
    pe_manage_register(mod_count);
    if (!s_all_on) pe_mod_log(NULL, "All mods off (Manage mods): pages browsable, the game plays as the original (a picked language or font aside)");
    /* Init every mod once the mods it needs have, in that order; active only if on and every mod
     * it needs is active. */
    while (progress) {
        progress = 0;
        for (i = 0; i < mod_count; i++) {
            const PeMod *mod = s_mods[i];
            int ok;
            if (tried[i] || !pe_requires_inited(mod)) continue;
            tried[i] = progress = 1;
            s_current_mod = mod->id;
            pe_mod_call_begin(mod->id, "start", NULL);
            ok = !mod->init || mod->init() == 0;
            pe_mod_call_end();
            s_current_mod = NULL;
            if (!ok) { state[i] = PE_MOD_FAILED; pe_mod_log(mod->id, "init failed, mod off"); continue; }
            s_inited_ids[s_inited_count++] = mod->id;
            if (!s_all_on && pe_mod_needs_master(mod)) state[i] = PE_MOD_ALL_OFF;
            else if (!s_mod_on[i]) state[i] = PE_MOD_OFF;
            else if (!pe_requires_met(mod)) state[i] = PE_MOD_NEEDS;
            else {
                s_running[s_running_count++] = mod;
                continue;
            }
            pe_mod_log(mod->id, "inactive (%s): pages only", state[i] == PE_MOD_NEEDS ? "a mod it needs is off" : "off");
        }
    }
    for (i = 0; i < mod_count; i++)
        if (!tried[i]) {
            state[i] = PE_MOD_NEEDS;
            pe_mod_log(s_mods[i]->id, "missing a required mod, mod off");
        }
    /* A running mod that asked to run alone: every other one goes back to inactive (inits only
     * register, so nothing of theirs has touched the game yet). */
    if (s_alone_mod && pe_mod_is_running(s_alone_mod)) pe_alone_apply();
    for (i = 0; i < s_running_count; i++)
        pe_mod_log(s_running[i]->id, "started %s %s", s_running[i]->name, s_running[i]->version);
    pe_registry_seal();          /* every mod has started: the definitions they declared are judged now */
    pe_manage_notes(mod_count, state);
    atexit(pe_shutdown_mods);
}

static void pe_host_start(const PeHookInit *init) {
    const char *slash;
    char log_path[1100];

    s_interactive = init && init->interactive;
    if (init && init->prefs_file && *init->prefs_file) {
        const char *a = strrchr(init->prefs_file, '/'), *b = strrchr(init->prefs_file, '\\');
#ifdef PE_PS5_PLUGINS
        /* PS5 config paths use absolute POSIX paths, checked before startup. */
        slash = a;
        (void)b;
#else
        slash = a > b ? a : b;
#endif
        if (slash && (size_t)(slash - init->prefs_file + 1) < sizeof(s_prefs_dir))
            snprintf(s_prefs_dir, sizeof(s_prefs_dir), "%.*s",
                     (int)(slash - init->prefs_file + 1), init->prefs_file);
    }
#ifndef PE_PS5_PLUGINS
    if (pe_mod_path(log_path, sizeof(log_path), "pe_mods.log") == 0)
        s_log = fopen(log_path, "w");
#else
    /* PS5 diagnostics already reach stderr and its per-launch session sink.
     * Do not truncate a second shared log behind the manager's back. */
    (void)log_path;
#endif
    pe_mod_log(NULL, "mod host started (mod API %d, %s)", PE_MOD_API_VERSION, s_interactive ? "interactive" : "headless");
    pe_menu_load_settings();
    /* The Wardrobe left the Collection (November 2026): a player who turned the Collection off
     * keeps the Wardrobe off too. */
    pe_menu_alias_setting(PE_MENU_MANAGE "/PE Enhancements: wardrobe", PE_MENU_MANAGE "/PE Enhancements: collection");
    /* The battle rewards left the economy mod (bridge findings D10): the same for them. */
    pe_menu_alias_setting(PE_MENU_MANAGE "/PE Enhancements: battle rewards", PE_MENU_MANAGE "/PE Enhancements: economy");
    pe_menu_alias_setting(PE_MENU_MANAGE "/PE Enhancements: Mod Catalog", PE_MENU_MANAGE "/PE Enhancements: economy");
    pe_menu_alias_setting(PE_MENU_MANAGE "/PE Enhancements: shops", PE_MENU_MANAGE "/PE Enhancements: economy");
    pe_pages_describe();
    pe_registry_reset(); /* bind registry affinity before any provider initialization */
    pe_extension_install();
    pe_chrysler_save_install();
    pe_inventory_api_install();
    pe_shop_api_install();
    pe_profile_transactions_install();
    pe_service_publish("profile_transactions",1,&g_pe_profile_transactions_api,NULL);
    pe_service_publish("content_registry",1,&g_pe_content_registry_api,NULL);
    pe_service_publish("inventory_actions",1,&g_pe_inventory_actions_api,NULL);
    pe_service_publish("equipment_effects",1,&g_pe_equipment_effects_api,NULL);
    extern const PeEquipmentGuardApi g_pe_equipment_guard_api;
    pe_service_publish("equipment_guard",1,&g_pe_equipment_guard_api,NULL);
    pe_service_publish("catalog_entries",1,&g_pe_catalog_entries_api,NULL);
    pe_service_publish("economy_shop",1,&g_pe_economy_shop_api,NULL);
    pe_service_publish("economy_policy",1,&g_pe_economy_policy_api,NULL);
    s_save_committed_event = pe_event_id(PE_EVENT_SAVE_COMMITTED);
    pe_save_committed_listener = pe_announce_save_committed;
    pe_start_mods();
    if (s_all_on) {                              /* off: nothing but F1 touches the game */
        pe_main_menu_init();
        pe_equip_sync_init();
        pe_present_install();
        pe_preview_gpu_install();
    }
    pe_save_install();                           /* always: a save made with mods off keeps their data too */
    pe_debug_control_install();                  /* only with PE_DEBUG_CONTROL set: test scripts */
    if (s_interactive) pe_panel_install();
    s_started = 1;
    pe_handlers_refresh();                       /* inactive mods' handlers stay registered, skipped */
}

int pe_host_init(const PeHookInit *init) {
#ifdef PE_PS5_PLUGINS
    const char *slash;
    /* Never fall back to cwd when an invalid/oversized preference directory
     * cannot fit the host's existing bounded path storage. */
    if (!init || !init->prefs_file || init->prefs_file[0] != '/' ||
        !(slash = strrchr(init->prefs_file, '/')) ||
        (size_t)(slash - init->prefs_file + 1) >= sizeof(s_prefs_dir)) {
        fprintf(stderr, "[mods] PS5 host disabled: invalid absolute preferences path\n");
        return -1;
    }
#endif
    if (!s_started) pe_host_start(init);
    return 0;
}

static const char *pe_hook_name(int id) {
    static const char *const names[PE_HOOK_COUNT] = {
        [PE_HOOK_INIT] = "init",
        [PE_HOOK_SCENE_START] = "scene start",
        [PE_HOOK_FRAME] = "frame",
        [PE_HOOK_BATTLE_UPDATE] = "battle update",
        [PE_HOOK_ENEMY_HIT] = "enemy hit",
        [PE_HOOK_SPELL] = "spell",
        [PE_HOOK_HELP_TEXT] = "help text",
        [PE_HOOK_BATTLE_REWARDS] = "battle rewards",
        [PE_HOOK_INV_COMMAND] = "inventory command",
        [PE_HOOK_ITEM_ADD] = "item add",
        [PE_HOOK_STEAL] = "steal",
        [PE_HOOK_SAVE_WRITE] = "save write",
        [PE_HOOK_SAVE_READ] = "save read",
        [PE_HOOK_ITEM_COUNT] = "item count",
        [PE_HOOK_SLOT_ROW] = "slot row",
        [PE_HOOK_TOOL_TRANSFER] = "tool transfer",
        [PE_HOOK_PAD_READ] = "pad read",
        [PE_HOOK_LIST_ROWS] = "list rows",
        [PE_HOOK_MAIN_MENU_ACTION] = "main menu action",
        [PE_HOOK_SCRIPT_RANDOM] = "script random",
        [PE_HOOK_PLAYER_MOVE] = "player move",
        [PE_HOOK_PAD_MAP] = "pad map",
        [PE_HOOK_ACTOR_STEP] = "actor step",
        [PE_HOOK_ITEM_USE] = "item use",
        [PE_HOOK_TEXT_LOOKUP] = "text lookup",
        [PE_HOOK_INVENTORY_SORTED] = "inventory sorted",
        [PE_HOOK_INVENTORY_HEADER] = "inventory header",
        [PE_HOOK_EQUIP_EFFECT] = "equip effect",
        [PE_HOOK_TEXTBOXES] = "textboxes",
        [PE_HOOK_ITEM_ACTIONS] = "item actions",
        [PE_HOOK_MAIN_MENU_ICON] = "main menu icon",
        [PE_HOOK_ENEMY_HIT_END] = "enemy hit end",
        [PE_HOOK_PLAYER_BANK] = "player bank",
        [PE_HOOK_INVENTORY_ROW] = "inventory row",
        [PE_HOOK_POWER_AVAILABLE] = "power available",
        [PE_HOOK_POWER_COST] = "power cost",
        [PE_HOOK_PLAYER_ROWS] = "player rows",
        [PE_HOOK_PLAYER_TEXTURES] = "player textures",
        [PE_HOOK_FRAME_DRAWN] = "frame drawn",
        [PE_HOOK_NEW_GAME] = "new game",
        [PE_HOOK_TEXT_PAGE] = "text page",
        [PE_HOOK_TIM_UPLOAD] = "tim upload",
        [PE_HOOK_TEXT_GLYPH] = "text glyph",
        [PE_HOOK_ITEM_REMOVE] = "item remove",
        [PE_HOOK_INVENTORY_REBUILD] = "inventory rebuild",
        [PE_HOOK_STORAGE_TRANSFER] = "storage transfer",
        [PE_HOOK_SLOT_DRAWN] = "slot drawn",
        [PE_HOOK_HP_LOSS] = "hp loss",
        [PE_HOOK_EQUIPMENT_GUARD] = "equipment guard",
        [PE_HOOK_TITLE_FRAME] = "title frame",
        [PE_HOOK_TEXT_STRETCH] = "text stretch",
        [PE_HOOK_TEXT_LETTER] = "text letter",
        [PE_HOOK_TEXT_SCRIPT] = "text script",
        [PE_HOOK_DISC_READ] = "disc read",
        [PE_HOOK_AT_CHARGE] = "at charge",
        [PE_HOOK_PLAYER_ACTION_END] = "player action end",
        [PE_HOOK_PLAYER_ACTION] = "player action",
        [PE_HOOK_BATTLE_HUD] = "battle hud",
        [PE_HOOK_ENEMY_DAMAGE] = "enemy damage",
        [PE_HOOK_TARGET_PREVIEW] = "target preview",
        [PE_HOOK_PE_RECOVERY] = "pe recovery",
        [PE_HOOK_ACTION_MODE] = "action mode",
        [PE_HOOK_PLAYER_ACTION_CANCEL] = "player action cancel",
        [PE_HOOK_ENEMY_EFFECT] = "enemy effect",
        [PE_HOOK_SPELL_DONE] = "spell done",
        [PE_HOOK_STEAL_RESULT] = "steal result",
        [PE_HOOK_AUTO_MEDICINE] = "auto medicine",
        [PE_HOOK_ACTOR_RENDER] = "actor render",
        [PE_HOOK_FIELD_BACKGROUND] = "field background",
        [PE_HOOK_FIELD_FOREGROUND] = "field foreground",
        [PE_HOOK_FIELD_CAMERA] = "field camera",
        [PE_HOOK_FIELD_MOVE] = "field movement",
        [PE_HOOK_ITEM_ACTIONS_READY] = "item actions ready",
        [PE_HOOK_ITEM_ACTION_ROW] = "item action row",
        [PE_HOOK_QUICK_SEND_STACK] = "quick send stack",
        [PE_HOOK_MIRROR_MODEL] = "mirror model",
        [PE_HOOK_ENEMY_FIELD] = "enemy field",
        [PE_HOOK_ENEMY_POWER] = "enemy power",
        [PE_HOOK_FIELD_WEAPON_DRAW] = "field weapon draw",
        [PE_HOOK_CUTSCENE_WEAPON_POSE] = "cutscene weapon pose",
        [PE_HOOK_FIELD_WEAPON_POSE] = "field weapon pose",
        [PE_HOOK_EQUIP_ROW] = "equip row",
        [PE_HOOK_EX_POST_RESET] = "ex post reset",
        [PE_HOOK_MOVE_RESOLVED] = "move resolved",
        [PE_HOOK_ENEMY_AI_DECISION] = "enemy ai decision",
    };
    if (id >= 0 && id < PE_HOOK_COUNT) return names[id] ? names[id] : "?";
    return id - PE_HOOK_COUNT < s_event_count ? s_events[id - PE_HOOK_COUNT] : "?";
}

int pe_hook_dispatch(int id, void *ctx) {
    int i, handled = 0;
    if (!s_started) return 0;
    if(pe_reg_callback_active())return -1;
    if (s_dispatch_depth == (int)(sizeof s_dispatch_ids / sizeof s_dispatch_ids[0])) return -1;
    for (i = 0; i < s_dispatch_depth; ++i) if (s_dispatch_ids[i] == id) return -1;
    s_dispatch_ids[s_dispatch_depth++] = id;
    if (id == PE_HOOK_FRAME && pe_free_field()) {
        const PeApiNative *native = pe_api_native();
        if(native->inventory && native->bag_limit) {
            short *lists[3] = {native->inventory->slots, native->inventory->storage, native->inventory->specialStorage};
            int limit = native->bag_limit();
            unsigned sizes[3] = {limit < 0 ? 0u : limit > 50 ? 50u : (unsigned)limit, 100, 82};
            pe_extension_refill_stacks(lists, sizes);
            if (!pe_mod_is_running("pe_stacks")) pe_save_refill_legacy_stacks(lists, sizes);
        }
    }
    if (id == PE_HOOK_SAVE_WRITE && ctx) {
        if (pe_chrysler_save_capture() < 0) {
            --s_dispatch_depth;
            pe_toast("Cannot save Chrysler floor data; previous save kept");
            return -1;
        }
        int result = pe_save_begin_write();
        if (result < 0) { --s_dispatch_depth; pe_save_report_refusal(result); return result; }
    }
    /* The mods' saved records go back before any mod's own load handler sees the save. */
    if (id == PE_HOOK_SAVE_READ && ctx) {
        const char *alone = pe_save_wants_alone((const uint8_t *)ctx);
        if (alone) pe_mod_stand_alone(alone);    /* first: the other mods' records load as off */
        pe_save_on_read((const uint8_t *)ctx);
        pe_extension_apply_load();
        pe_chrysler_save_restore();
        pe_inventory_api_loaded(); pe_shop_api_loaded(); pe_economy_policy_reset();
        pe_profile_transactions_loaded();
    }
    /* A new game: every record resets, and nothing carries over, before any mod hears of it. */
    if (id == PE_HOOK_NEW_GAME) { pe_save_new_game(); pe_extension_new_game(); pe_chrysler_save_restore(); pe_shop_api_loaded(); pe_economy_policy_reset(); }
    for (i = 0; i < s_handler_count; i++) {
        int result;
        if (s_handlers[i].id < id) continue;
        if (s_handlers[i].id > id) break;
        if (!s_handlers[i].active) continue;
        if (id != PE_HOOK_NEW_GAME && (!pe_save_owner_available(s_handlers[i].mod_id) ||
            !pe_extension_owner_available(s_handlers[i].mod_id))) continue;
        pe_mod_call_begin(s_handlers[i].mod_id, id < PE_HOOK_COUNT ? "hook" : "event", pe_hook_name(id));
        result = s_handlers[i].fn(ctx, s_handlers[i].user);
        pe_mod_call_end();
        if (result) handled = 1;
    }
    /* After every mod's own save handler: the records go into the save. */
    if (id == PE_HOOK_SAVE_WRITE && ctx) {
        pe_inventory_api_before_save();
        if (pe_extension_stage() < 0) {
            pe_save_abort_write(); --s_dispatch_depth;
            pe_toast("Cannot save mod extension data; previous save kept"); return -1;
        }
        int result = pe_save_finish_write((uint8_t *)ctx);
        if (result < 0) { pe_extension_cancel(); --s_dispatch_depth; pe_save_report_refusal(result); return result; }
    }
    /* The EX Game starts with this script command; the title's New Game sends PE_HOOK_NEW_GAME
     * itself. Mods hear both the one way. */
    if (!handled && id == PE_HOOK_INV_COMMAND && ctx && ((const PeHookInvCommand *)ctx)->command == PE_INV_CMD_START_NEW_GAME)
        pe_hook_dispatch(PE_HOOK_NEW_GAME, &(PeHookNewGame){PE_NEW_GAME_EX});
    --s_dispatch_depth;
    return handled;
}

/* ---- crash report room snapshot: save tail ----
 * The host's records fill the block as a real save would write them (pe_save.h), from memory: no
 * mod code runs, so no mod's save handler runs each room. Called when a room starts, on
 * the game thread, never inside the crash handler. Not while mod code is running, since its data
 * may be half changed. */
int pe_mod_snapshot_save_tail(unsigned char *block) {
    if (s_call_depth) return -1;
    return pe_save_try_crash_tail(block);
}

void pe_mod_crash_note(const char *mod_id, const char *text) {
    int i;
    if (!mod_id) return;
    for (i = 0; g_pe_mods[i] && i < PE_MAX_MODS; i++)
        if (!strcmp(g_pe_mods[i]->id, mod_id)) {
            snprintf(s_crash_note[i], sizeof s_crash_note[i], "%s", text ? text : "");
            return;
        }
}

/* ---- crash report Mods section (runs inside the crash handler: reads only) ---- */

static const char *pe_mod_label(const char *mod_id) {
    int i;
    if (!mod_id || !strcmp(mod_id, "host") || !strcmp(mod_id, "menu")) return "the mod host";
    for (i = 0; s_mods[i] && i < PE_MAX_MODS; i++)
        if (!strcmp(s_mods[i]->id, mod_id)) return s_mods[i]->name;
    return mod_id;
}

void pe_mod_crash_describe(char *out, size_t size, int on_game_thread) {
    size_t n = 0;
    int i, depth = s_call_depth < PE_MAX_CALLS ? s_call_depth : PE_MAX_CALLS;
#define PE_OUT(...) \
    do { \
        int w_ = n < size ? snprintf(out + n, size - n, __VA_ARGS__) : 0; \
        if (w_ > 0) n += (size_t)w_ < size - n ? (size_t)w_ : size - n - 1; \
    } while (0)

    PE_OUT("Mod API %d, mod host %s, All mods %s\r\n", PE_MOD_API_VERSION, s_started ? "started" : "not started yet",
           s_all_on ? "on" : s_running_count ? "off (only Language packs and Font ran)" : "off (mods did not touch the game)");
    for (i = 0; i < PE_MAX_MODS && s_mods[i]; i++) {
        PE_OUT("  %s: %s\r\n", s_mods[i]->name, s_mod_note[i][0] ? s_mod_note[i] : s_mods[i]->id);
        if (s_crash_note[i][0]) PE_OUT("    %s\r\n", s_crash_note[i]);   /* pe_mod_crash_note */
    }

    if (!depth) {
        PE_OUT("Mod code running at the crash: none.%s\r\n",
               s_all_on ? " A mod can still have changed game data earlier: if this repeats, try the same steps "
                          "with All mods off." : "");
    } else {
        const char *mod_id = s_calls[depth - 1].mod_id;
        PE_OUT("Mod code running at the crash%s (innermost first):\r\n",
               on_game_thread ? "" : " on the game thread (the crash itself was on another thread)");
        for (i = depth - 1; i >= 0; i--)
            PE_OUT("  %s (%s): %s%s%s\r\n", pe_mod_label(s_calls[i].mod_id), s_calls[i].mod_id ? s_calls[i].mod_id : "host",
                   s_calls[i].what, s_calls[i].detail ? " " : "", s_calls[i].detail ? s_calls[i].detail : "");
        if (s_call_depth > PE_MAX_CALLS) PE_OUT("  (%d more calls not kept)\r\n", s_call_depth - PE_MAX_CALLS);
        if (on_game_thread && mod_id && strcmp(mod_id, "host") && strcmp(mod_id, "menu"))
            PE_OUT("Most likely cause: the mod \"%s\" (%s), in its %s%s%s. The call stack below shows which of its "
                   "functions.\r\n", pe_mod_label(mod_id), mod_id, s_calls[depth - 1].what,
                   s_calls[depth - 1].detail ? " " : "", s_calls[depth - 1].detail ? s_calls[depth - 1].detail : "");
    }

    /* Saved F1 rows (pe_mods.ini), read directly so no mod code runs here. */
    int settings = 0;
    PE_OUT("Mod settings (F1, saved in pe_mods.ini):\r\n");
    for (i = 0; i < pe_menu_row_count(); i++) {
        const PeMenuRow *row = pe_menu_row(i);
        if (!row || !row->value) continue;
        const int v = *row->value;
        switch (row->kind) {
        case PE_ROW_TOGGLE:
            PE_OUT("  %s/%s = %s\r\n", row->page, row->label, v ? "On" : "Off");
            break;
        case PE_ROW_CHOICE:
            PE_OUT("  %s/%s = %s\r\n", row->page, row->label,
                   v >= 0 && (unsigned)v < row->count ? row->names[v] : "?");
            break;
        case PE_ROW_INT:
            PE_OUT("  %s/%s = %d\r\n", row->page, row->label, v);
            break;
        case PE_ROW_DYNAMIC_CHOICE:
            PE_OUT("  %s/%s = choice %d\r\n", row->page, row->label, v);
            break;
        default:
            continue;
        }
        settings++;
    }
    if (!settings) PE_OUT("  none\r\n");
    PE_OUT("Mods' save data (the room snapshot): ");
    pe_save_crash_describe(out, size, &n);
#undef PE_OUT
}

int pe_mod_snapshot_recovery(const unsigned char*native,unsigned size,PeModRecoverySnapshot*out){
    if(s_call_depth||s_dispatch_depth||!s_started||pe_reg_callback_active())return -1;
    return pe_recovery_snapshot_capture(native,size,out);
}

#if PE_NATIVE_STATE_CPU_COMPONENTS
#include <stdint.h>
#include "pe_state_mod_contract.h"
extern int pe_mod_state_panel_closed(void);
extern int pe_main_menu_state_empty(void);
extern int pe_present_state_empty(void);
extern int pe_save_state_idle(void);
#if PE_NATIVE_STATE_ASSISTS
extern int pe_assists_state_options(uint32_t [3]);
#endif
#if PE_NATIVE_STATE_QOL
#include "pe_checkpoint_qol.h"
#endif
#if PE_NATIVE_STATE_ECONOMY
#include "pe_checkpoint_economy.h"
#endif
#if PE_NATIVE_STATE_COLLECTION
#include "pe_checkpoint_collection.h"
#endif
#if PE_NATIVE_STATE_REBALANCE
#include "pe_checkpoint_rebalance.h"
#endif
extern int pe_save_checkpoint_walk(const unsigned char *,unsigned char *,size_t,int);
extern void pe_equip_sync_state_invalidate(void);
static int s_state_blocker;
static const char*s_state_blocker_mod;
static char s_state_blocker_text[128];
int pe_mod_state_options(uint32_t out[4]){s_state_blocker=0;s_state_blocker_mod=0;
#define STATE_DENY(reason) do{s_state_blocker=(reason);return 0;}while(0)
 if(!out||!s_started)STATE_DENY(1);if(s_call_depth||s_current_mod)STATE_DENY(2);if(!pe_mod_state_panel_closed())STATE_DENY(3);if(!pe_save_state_idle())STATE_DENY(4);
 for(int i=0;i<s_manage_count;i++){const char *id=s_mods[i]->id;if(strcmp(id,"pe_assists")&&strcmp(id,"pe_qol")&&strcmp(id,"pe_rebalance")&&strcmp(id,"pe_economy")&&strcmp(id,"pe_collection"))STATE_DENY(5);}
 for(int i=0;i<s_handler_count;i++)if(s_handlers[i].active&&s_handlers[i].mod_id){const char *id=s_handlers[i].mod_id;if(strcmp(id,"host")&&strcmp(id,"menu")&&strcmp(id,"present")&&strcmp(id,"pe_assists")
#if PE_NATIVE_STATE_QOL
 &&strcmp(id,"pe_qol")
#endif
#if PE_NATIVE_STATE_ECONOMY
 &&strcmp(id,"pe_economy")
#endif
#if PE_NATIVE_STATE_COLLECTION
 &&strcmp(id,"pe_collection")
#endif
#if PE_NATIVE_STATE_REBALANCE
 &&strcmp(id,"pe_rebalance")
#endif
 ){s_state_blocker_mod=id;STATE_DENY(6);}}
 if(!s_boot_all&&!s_all_on&&!s_running_count){out[0]=out[1]=out[2]=out[3]=0;return 1;}
 if(!s_boot_all||!s_all_on)STATE_DENY(6);
 for(int i=0;i<s_manage_count;i++)if(s_mod_on[i]!=s_boot_mod_on[i])STATE_DENY(10);
 unsigned mask=0;for(int i=0;i<s_running_count;i++){if(!strcmp(s_running[i]->id,"pe_assists"))mask|=1u;
#if PE_NATIVE_STATE_QOL
 else if(!strcmp(s_running[i]->id,"pe_qol"))mask|=2u;
#endif
#if PE_NATIVE_STATE_ECONOMY
 else if(!strcmp(s_running[i]->id,"pe_economy"))mask|=4u;
#endif
#if PE_NATIVE_STATE_COLLECTION
 else if(!strcmp(s_running[i]->id,"pe_collection"))mask|=8u;
#endif
#if PE_NATIVE_STATE_REBALANCE
 else if(!strcmp(s_running[i]->id,"pe_rebalance"))mask|=16u;
#endif
 else {s_state_blocker_mod=s_running[i]->id;STATE_DENY(6);}}
 if(!pe_main_menu_state_empty()||!pe_present_state_empty())STATE_DENY(7);
 out[0]=2u|(mask<<8);out[1]=out[2]=out[3]=0;
#if PE_NATIVE_STATE_ASSISTS
 if((mask&1)&&!pe_assists_state_options(out+1))STATE_DENY(8);
#else
 if(mask&1)STATE_DENY(5);
#endif
#if PE_NATIVE_STATE_QOL
 if((mask&2)&&!pe_qol_checkpoint_ready())STATE_DENY(9);
#endif
#if PE_NATIVE_STATE_ECONOMY
 if((mask&4)&&!pe_economy_checkpoint_ready())STATE_DENY(11);
#endif
#if PE_NATIVE_STATE_COLLECTION
 if((mask&8)&&!pe_collection_checkpoint_ready())STATE_DENY(12);
#endif
#if PE_NATIVE_STATE_REBALANCE
 if((mask&16)&&!pe_rebalance_checkpoint_ready())STATE_DENY(13);
#endif
 return 1;
#undef STATE_DENY
}
const char *pe_mod_state_blocker(void){uint32_t exact[4];if(pe_mod_state_options(exact))return "Experimental current-room checkpoint";switch(s_state_blocker){case 1:return "Mods host is not initialized";case 2:return "A mod callback is still running";case 3:return "Close the Mods panel before checkpointing";case 4:return "Pending or live mod-save data is not checkpoint-owned";case 5:return "This build contains an unowned mod; use the supported mod list";case 6:if(s_state_blocker_mod){snprintf(s_state_blocker_text,sizeof s_state_blocker_text,"%s still needs checkpoint ownership",s_state_blocker_mod);return s_state_blocker_text;}return "The current startup mod configuration is not checkpoint-owned";case 7:return "Close the custom mod screen or picture first";case 9:return "Finish the QOL inventory/key-screen job first";case 10:return "A mod activation change is pending; restore it or restart";case 13:
#if PE_NATIVE_STATE_REBALANCE
return pe_rebalance_checkpoint_blocker();
#else
return "Rebalance checkpoint ownership is not included";
#endif
case 12:
#if PE_NATIVE_STATE_COLLECTION
return pe_collection_checkpoint_blocker();
#else
return "Collection ownership is not included in this build";
#endif
case 11:return "Finish the Economy/Wayne menu or item-list transaction first";default:return "Assist settings are invalid";}}
int pe_mod_state_walk(const unsigned char *in,unsigned char *out,size_t bytes,int apply){
 if(bytes!=PE_MOD_STATE_BYTES||(!in&&!out))return 0;uint32_t exact[4];if(!pe_mod_state_options(exact))return 0;
 if(apply&&(!in||!pe_mod_state_walk(in,0,bytes,0)))return 0;
 unsigned caps=0;
#if PE_NATIVE_STATE_QOL
 caps|=1u;
#endif
#if PE_NATIVE_STATE_ECONOMY
 caps|=2u;
#endif
#if PE_NATIVE_STATE_COLLECTION
 caps|=4u;
#endif
#if PE_NATIVE_STATE_REBALANCE
 caps|=8u;
#endif
 if(out){memset(out,0,bytes);memcpy(out,PE_MOD_STATE_MAGIC,8);for(unsigned i=0;i<4;i++)out[8+i]=(unsigned char)(PE_MOD_STATE_BYTES>>(i*8));out[12]=(unsigned char)caps;}
 else if(memcmp(in,PE_MOD_STATE_MAGIC,8)||((uint32_t)in[8]|(uint32_t)in[9]<<8|(uint32_t)in[10]<<16|(uint32_t)in[11]<<24)!=PE_MOD_STATE_BYTES||in[12]!=caps||in[13]||in[14]||in[15])return 0;
 if(!pe_save_checkpoint_walk(in?in+16:0,out?out+16:0,1536,apply))return 0;
#if PE_NATIVE_STATE_QOL
 if(!pe_qol_checkpoint_walk(in?in+1552:0,out?out+1552:0,512,apply))return 0;
#else
 if(in)for(unsigned i=1552;i<2064;i++)if(in[i])return 0;
#endif
#if PE_NATIVE_STATE_ECONOMY
 if(!pe_economy_checkpoint_walk(in?in+2064:0,out?out+2064:0,4096,apply))return 0;
#else
 if(in)for(unsigned i=2064;i<6160;i++)if(in[i])return 0;
#endif
#if PE_NATIVE_STATE_COLLECTION
 if(!pe_collection_checkpoint_walk(in?in+6160:0,out?out+6160:0,1024,apply))return 0;
#else
 if(in)for(unsigned i=6160;i<7184;i++)if(in[i])return 0;
#endif
#if PE_NATIVE_STATE_REBALANCE
 if(!pe_rebalance_checkpoint_walk(in?in+7184:0,out?out+7184:0,3088,apply))return 0;
#else
 if(in)for(unsigned i=7184;i<PE_MOD_STATE_BYTES;i++)if(in[i])return 0;
#endif
 return 1;
}
int pe_mod_state_idle(void){uint32_t exact[4];return pe_mod_state_options(exact);}
void pe_mod_state_after_restore(void){/* Pure derived-cache reset on both target and rollback outcomes. */pe_equip_sync_state_invalidate();}
#endif

#ifdef PE_PS5_GPU_NATIVE
int pe_mod_master_active_now(void){return s_boot_all;}
int pe_mod_master_requested(void){return s_all_on;}
void pe_mod_master_toggle_next_launch(void){if(!s_manage_ready)return;s_all_on=!s_all_on;pe_mod_manage_refresh();pe_menu_save_settings();}
int pe_mod_request_assists_only(void){if(!s_manage_ready)return 0;int found=0;for(int i=0;i<s_manage_count;i++)if(!strcmp(s_mods[i]->id,"pe_assists"))found=1;if(!found)return 0;for(int i=0;i<s_manage_count;i++)s_mod_on[i]=!strcmp(s_mods[i]->id,"pe_assists");s_all_on=1;pe_mod_manage_refresh();pe_menu_save_settings();return 1;}
#endif

int pe_mod_data_available(const char *owner) {
    return pe_mod_active(owner)&&pe_save_owner_available(owner)&&pe_extension_owner_available(owner);
}
