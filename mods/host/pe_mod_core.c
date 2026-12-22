/* The mod framework's core (pe_mod_core.h): no engine, no host. */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef PE_PS5_PLUGINS
#include <SDL3/SDL_log.h>
#endif

#include "pe_mod_core.h"
#include "pe_frame_cost.h"
#include "pe_mod_menu.h"

/* Room for every mod in the tree at once (the default list plus the opt-in mods, with RE play):
 * that set registers more than 256 handlers and 32 services, and a full table refuses the rest. */
enum { PE_MAX_HANDLERS = 512, PE_MAX_EVENTS = 64, PE_MAX_SERVICES = 64 };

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
static int s_started, s_interactive;
static int s_dispatch_depth, s_dispatch_ids[8];
static char s_prefs_dir[PE_MOD_PREFS_DIR_MAX];
static FILE *s_log;

static int locked(void) {
    const PeModBackend *b = pe_mod_backend();
    return b->locked && b->locked();
}

static int owner_available(const char *mod_id) {
    const PeModBackend *b = pe_mod_backend();
    return !b->owner_available || b->owner_available(mod_id);
}

/* ---- files and log ---- */

void pe_mod_core_open(const char *prefs_file, int interactive) {
    const char *slash;
    char log_path[1100];

    s_interactive = interactive;
    if (prefs_file && *prefs_file) {
        const char *a = strrchr(prefs_file, '/'), *b = strrchr(prefs_file, '\\');
#ifdef PE_PS5_PLUGINS
        /* PS5 config paths use absolute POSIX paths, checked before startup. */
        slash = a;
        (void)b;
#else
        slash = a > b ? a : b;
#endif
        if (slash && (size_t)(slash - prefs_file + 1) < sizeof(s_prefs_dir))
            snprintf(s_prefs_dir, sizeof(s_prefs_dir), "%.*s", (int)(slash - prefs_file + 1), prefs_file);
    }
#ifndef PE_PS5_PLUGINS
    if (pe_mod_path(log_path, sizeof(log_path), "pe_mods.log") == 0)
        s_log = fopen(log_path, "w");
#else
    /* PS5 diagnostics already reach stderr and its per-launch session sink.
     * Do not truncate a second shared log behind the manager's back. */
    (void)log_path;
#endif
}

void pe_mod_core_close_log(void) {
    if (s_log) fclose(s_log);
    s_log = NULL;
}

static void pe_handlers_refresh(void);
void pe_mod_core_start(void) {
    s_started = 1;
    pe_handlers_refresh();                       /* inactive mods' handlers stay registered, skipped */
}
int pe_mod_core_started(void) { return s_started; }
int pe_mod_interactive(void) { return s_interactive; }

int pe_mod_path(char *out, size_t size, const char *file) {
    int n = snprintf(out, size, "%s%s", s_prefs_dir, file);
    return n > 0 && (size_t)n < size ? 0 : -1;
}

/* ---- what this frame costs (pe_frame_cost.h): counted here, read once a frame by the host ---- */
static uint32_t s_cost[PE_COST_KINDS];
static char s_cost_place[48];
static uint32_t s_cost_place_serial;
void pe_cost_note(int kind, uint32_t n) {
    if (kind >= 0 && kind < PE_COST_KINDS) s_cost[kind] += n;
}
void pe_cost_take(uint32_t out[PE_COST_KINDS]) {
    memcpy(out, s_cost, sizeof s_cost);
    memset(s_cost, 0, sizeof s_cost);
}
void pe_cost_place(const char *name) {
    snprintf(s_cost_place, sizeof s_cost_place, "%s", name ? name : "");
    ++s_cost_place_serial;
}
const char *pe_cost_place_get(uint32_t *serial) {
    if (serial) *serial = s_cost_place_serial;
    return s_cost_place;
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
        pe_cost_note(PE_COST_LOG_WRITE, 1);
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
        pe_cost_note(PE_COST_LOG_WRITE, 1);
    }
#ifdef PE_PS5_PLUGINS
    fprintf(stderr, "[play] %s %s\n", tag, text);
#endif
    if (event < 0) { event = pe_event_id(PE_EVENT_LOG_LINE); }
    line.tag = tag;
    line.text = text;
    pe_event_emit(event, &line);                 /* e.g. the detailed play log copies it */
}

/* ---- what mod code is running, for crash reports ----
 * Each call into a mod (start, shutdown, a hook or event handler, a per-frame tick, an F1 row)
 * is marked here, innermost last: two stores per call. */
static struct { const char *mod_id, *what, *detail; } s_calls[PE_MOD_MAX_CALLS];
static int s_call_depth;

void pe_mod_call_begin(const char *mod_id, const char *what, const char *detail) {
    if (s_call_depth < PE_MOD_MAX_CALLS) {
        s_calls[s_call_depth].mod_id = mod_id;
        s_calls[s_call_depth].what = what;
        s_calls[s_call_depth].detail = detail;
    }
    s_call_depth++;
}

void pe_mod_call_end(void) {
    if (s_call_depth > 0) s_call_depth--;
}

int pe_mod_core_call_depth(void) { return s_call_depth; }

int pe_mod_core_call(int i, const char **mod_id, const char **what, const char **detail) {
    if (i < 0 || i >= s_call_depth || i >= PE_MOD_MAX_CALLS) return 0;
    *mod_id = s_calls[i].mod_id;
    *what = s_calls[i].what;
    *detail = s_calls[i].detail;
    return 1;
}

/* ---- hooks and events ---- */

static int pe_valid_id(int id) {
    return (id >= 0 && id < pe_mod_backend()->hook_count) ||
           (id >= PE_EVENT_FIRST && id < PE_EVENT_FIRST + s_event_count);
}

static int pe_hook_insert(int id, PeHookFn fn, void *user, int priority, const char *mod_id, int beside) {
    int i;
    if (s_dispatch_depth || locked()) return -1; /* registration is structural: never change an in-flight table */
    if (!fn || !pe_valid_id(id) || s_handler_count >= PE_MAX_HANDLERS) return -1;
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

int pe_event_id(const char *name) {
    int i;
    if (locked()) return -1;
    for (i = 0; i < s_event_count; i++)
        if (strcmp(s_events[i], name) == 0) return PE_EVENT_FIRST + i;
    if (s_event_count >= PE_MAX_EVENTS) return -1;
    s_events[s_event_count] = name;
    return PE_EVENT_FIRST + s_event_count++;
}

int pe_event_emit(int id, void *ctx) {
    int handled;
    if (id < PE_EVENT_FIRST) return -1;
    if (!s_started) return 0;
    if (pe_mod_core_enter(id) < 0) return -1;
    handled = pe_mod_core_run(id, ctx, 1);
    pe_mod_core_leave();
    return handled;
}

int pe_mod_core_enter(int id) {
    int i;
    if (locked()) return -1;
    if (s_dispatch_depth == (int)(sizeof s_dispatch_ids / sizeof s_dispatch_ids[0])) return -1;
    for (i = 0; i < s_dispatch_depth; ++i) if (s_dispatch_ids[i] == id) return -1;
    s_dispatch_ids[s_dispatch_depth++] = id;
    return 0;
}

void pe_mod_core_leave(void) {
    if (s_dispatch_depth > 0) --s_dispatch_depth;
}

int pe_mod_core_dispatch_depth(void) { return s_dispatch_depth; }

static const char *pe_id_name(int id) {
    const PeModBackend *b = pe_mod_backend();
    if (id < PE_EVENT_FIRST) {
        const char *name = b->hook_name ? b->hook_name(id) : NULL;
        return name ? name : "?";
    }
    return id - PE_EVENT_FIRST < s_event_count ? s_events[id - PE_EVENT_FIRST] : "?";
}

int pe_mod_core_run(int id, void *ctx, int check_owner) {
    int i, handled = 0;
    for (i = 0; i < s_handler_count; i++) {
        int result;
        if (s_handlers[i].id < id) continue;
        if (s_handlers[i].id > id) break;
        if (!s_handlers[i].active) continue;
        if (check_owner && !owner_available(s_handlers[i].mod_id)) continue;
        pe_mod_call_begin(s_handlers[i].mod_id, id < PE_EVENT_FIRST ? "hook" : "event", pe_id_name(id));
        result = s_handlers[i].fn(ctx, s_handlers[i].user);
        pe_mod_call_end();
        if (result) handled = 1;
        if (result == PE_HANDLED_STOP) break;
    }
    return handled;
}

static void pe_mod_core_refresh_handlers(int (*on)(const char *mod_id, int beside)) {
    int i;
    for (i = 0; i < s_handler_count; i++)
        s_handlers[i].active = on(s_handlers[i].mod_id, s_handlers[i].beside);
}

int pe_mod_core_handler(int i, const char **mod_id, int *active) {
    if (i < 0 || i >= s_handler_count) return 0;
    *mod_id = s_handlers[i].mod_id;
    *active = s_handlers[i].active;
    return 1;
}

/* ---- services ---- */

int pe_service_publish(const char *name, int version, const void *api, const char *mod_id) {
    if (locked()) return -1;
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
            return pe_mod_active(s_services[i].mod_id) && owner_available(s_services[i].mod_id) ? s_services[i].api : NULL;
    return NULL;
}

/* ---- the mods ---- */

enum { PE_MAX_MODS = PE_MOD_MAX_MODS };
/* Every mod of the build, filled when the mods start. Code a hook can reach reads this, not
 * g_pe_mods: naming that table links every mod into whatever calls a hook. */
static const PeMod *s_mods[PE_MAX_MODS];
static const PeMod *s_running[PE_MAX_MODS];
static int s_running_count;

static int pe_manage_requested(int i, unsigned visiting);
static int s_manage_count;
int pe_mod_requested(const char *mod_id) {
    for (int i = 0; mod_id && i < s_manage_count; i++)
        if (!strcmp(s_mods[i]->id, mod_id)) return pe_manage_requested(i, 0);
    return 0;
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
    if (!mod_id || !pe_mod_core_started()) return 1;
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

void pe_mod_core_shutdown(void) {
    while (s_running_count > 0) {
        const PeMod *mod = s_running[--s_running_count];
        if (mod->shutdown) {
            pe_mod_call_begin(mod->id, "shutdown", NULL);
            mod->shutdown();
            pe_mod_call_end();
        }
    }
    pe_mod_core_close_log();
}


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
/* The host says which mods All mods doesn't hold back (PE1: language packs and the font). */
static int pe_mod_needs_master(const PeMod *mod) {
    const PeModBackend *b = pe_mod_backend();
    return !b->needs_master || b->needs_master(mod);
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
    s_all_on = pe_mod_backend()->all_mods_default;
    s_manage_count=mod_count;
    pe_menu_register_toggle(0, "All mods", s_all_note, &s_all_on, NULL);
    for (i = 0; i < mod_count; i++) {
        s_mod_on[i] = !pe_mod_backend()->default_on || pe_mod_backend()->default_on(s_mods[i]);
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

static int pe_handler_on(const char *mod_id, int beside) {
    return pe_mod_active(mod_id) || (beside && mod_id && pe_mod_aside(mod_id));
}

static void pe_handlers_refresh(void) { pe_mod_core_refresh_handlers(pe_handler_on); }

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
    if (!pe_mod_core_started() || !mod_id || !pe_mod_is_running(mod_id) || s_alone_mod) return 0;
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

void pe_mod_core_start_mods(const PeMod *const *mods) {
    int mod_count = 0, tried[PE_MAX_MODS] = {0}, *state = s_mod_state, progress = 1, i;

    while (mods && mods[mod_count] && mod_count < PE_MAX_MODS) { s_mods[mod_count] = mods[mod_count]; mod_count++; }
    s_mod_count = mod_count;
    pe_manage_register(mod_count);
    if (!s_all_on) pe_mod_log(NULL, "All mods off (Manage mods): pages browsable, the game plays as the original (mods the host lets past All mods aside)");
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
    pe_manage_notes(mod_count, state);
    atexit(pe_mod_core_shutdown);
}

void pe_mod_crash_note(const char *mod_id, const char *text) {
    int i;
    if (!mod_id) return;
    for (i = 0; i < s_mod_count; i++)                /* the mods are known from their start */
        if (!strcmp(s_mods[i]->id, mod_id)) {
            snprintf(s_crash_note[i], sizeof s_crash_note[i], "%s", text ? text : "");
            return;
        }
}


const char *pe_mod_core_label(const char *mod_id) {
    int i;
    if (!mod_id || !strcmp(mod_id, "host") || !strcmp(mod_id, "menu")) return "the mod host";
    for (i = 0; s_mods[i] && i < PE_MAX_MODS; i++)
        if (!strcmp(s_mods[i]->id, mod_id)) return s_mods[i]->name;
    return mod_id;
}


int pe_mod_data_available(const char *owner) {
    return pe_mod_active(owner) && owner_available(owner);
}

/* ---- what the backend reads (crash reports, checkpoints) and asks for ---- */

int pe_mod_core_count(void) { return s_mod_count; }
const PeMod *pe_mod_core_mod(int i) { return i >= 0 && i < s_mod_count ? s_mods[i] : NULL; }
int pe_mod_core_running_count(void) { return s_running_count; }
const PeMod *pe_mod_core_running(int i) { return i >= 0 && i < s_running_count ? s_running[i] : NULL; }
int pe_mod_core_all(int at_start) { return at_start ? s_boot_all : s_all_on; }
int pe_mod_core_on(int i, int at_start) {
    return i >= 0 && i < s_manage_count ? (at_start ? s_boot_mod_on[i] : s_mod_on[i]) : 0;
}
const char *pe_mod_core_note(int i) { return i >= 0 && i < PE_MAX_MODS ? s_mod_note[i] : ""; }
const char *pe_mod_core_crash_text(int i) { return i >= 0 && i < PE_MAX_MODS ? s_crash_note[i] : ""; }

int pe_mod_core_request_all(int on) {
    if (!s_manage_ready) return -1;
    s_all_on = on;
    return 0;
}

int pe_mod_core_request(int i, int on) {
    if (!s_manage_ready || i < 0 || i >= s_manage_count) return -1;
    s_mod_on[i] = on;
    return 0;
}
