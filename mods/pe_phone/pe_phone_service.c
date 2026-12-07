/* The call registry: the "phonecalls" service packs add their calls through, and this save's
 * records: "pe_phone.heard" v1 in the save (the last five calls and one-time calls), and the
 * companion section "pe_phone/kept" v1 beside it (finished gameplay calls, pool counters, the
 * call log; the design's section 8). Choosing and the records' rules are the pure core's
 * (pe_phone_pick.c, pe_phone_record.c, pe_phone_kept.c).
 *
 * The companion section is only switched on when a save first has something only it can keep (a
 * gameplay call finished, a pool with a limit or cooldown played), so a player who never meets one
 * gets no extra file; the call log rides along once it is on. If the store refuses it (it is shared
 * and can be full), ordinary calls still play: those things are then only remembered until the game closes.
 * Calls with reward actions require persistent marker capacity before they can be offered. */
#include <stdio.h>
#include <string.h>
#include <time.h>

#include "pe_extension_store.h"
#include "pe_mod_host.h"
#include "pe_phone.h"
#include "pe_save.h"

#define PE_PHONE_MAX_CALLS 512

static PePhoneRecord s_rec;
static const PePhoneCall *s_calls[PE_PHONE_MAX_CALLS];
static unsigned char s_loaded[PE_PHONE_MAX_CALLS];   /* from a call file (reloadable), not a mod's own */
static int s_pool_of[PE_PHONE_MAX_CALLS];            /* its pool (s_pools), -1 the general pool */
static uint8_t s_level_of[PE_PHONE_MAX_CALLS];
static int s_count;
static uint32_t s_rng;

/* the pools, from the call files (pe_phone_calls_set_pools), and their counters */
static PePhonePickPool s_pools[PE_PHONE_STORE_POOLS];
static const char *s_pool_name[PE_PHONE_STORE_POOLS];
static PePhonePoolCount s_counts[PE_PHONE_STORE_POOLS];
static PePhonePickSetup s_setup;
static PePhoneContext s_where = {-1, 0, 0, 0};       /* where the last call was chosen */

/* ---- the companion record ---- */

static PePhoneKept s_kept;
static int pe_kept_check(const void *data) { return !pe_phone_kept_valid((const PePhoneKept *)data); }
static const PeExtensionSection s_kept_section = {"pe_phone/kept", 1, 1, sizeof s_kept, &s_kept, NULL, pe_kept_check, NULL};
static int s_kept_registered, s_kept_on;
static const char *s_kept_why = "";

/* Switch the section on (once per save) before the first change. */
static int pe_kept_ready(void) {
    PeRegResult r;
    if (s_kept_on) return 1;
    if (!s_kept_registered) return 0;
    r = pe_extension_enable(&s_kept_section);
    if (r != PE_REG_OK) {
        if (r == PE_REG_CAPACITY) s_kept_why = "The save's companion file is full: finished calls and limits last until you quit";
        else if (*s_kept_why == 0) s_kept_why = "Finished calls and limits last until you quit (no companion file)";
        pe_mod_log(PE_PHONE_MOD_ID, "pe_phone/kept not kept (%d): %s", (int)r, s_kept_why);
        return 0;
    }
    s_kept_on = 1;
    s_kept_why = "";
    if (s_kept.magic[0] != 'P') pe_phone_kept_clear(&s_kept);
    return 1;
}

/* A pool whose counters matter past the visit: a day or playthrough limit, or a cooldown. */
static int pe_pool_kept(int i) {
    const PePhonePickPool *p = &s_pools[i];
    return p->cooldown > 0 || p->limit_per == PE_LIMIT_DAY || p->limit_per == PE_LIMIT_PLAYTHROUGH;
}

static void pe_kept_restore_counts(void) {
    int i;
    for (i = 0; i < s_setup.pool_count; ++i)
        if (s_pool_name[i]) (void)pe_phone_kept_pool_load(&s_kept, pe_phone_key_hash32(s_pool_name[i]), &s_counts[i]);
}

const PePhoneKept *pe_phone_kept_record(void) { return &s_kept; }
const char *pe_phone_kept_status(void) { return s_kept_why; }

static uint32_t pe_rand(void) {
    if (!s_rng) s_rng = (uint32_t)time(NULL) ^ (uint32_t)clock() ^ 0x9E3779B9u;
    s_rng ^= s_rng << 13;
    s_rng ^= s_rng >> 17;
    s_rng ^= s_rng << 5;
    return s_rng;
}

/* ---- the record ---- */

static int pe_rec_check(void *data) { return !pe_phone_record_valid(data); }
static void pe_rec_reset(void *data) { memset(data, 0, sizeof(PePhoneRecord)); }
static const PeSaveRecord s_record = {"pe_phone.heard", 1, &s_rec, sizeof s_rec, pe_rec_check, NULL, pe_rec_reset, NULL};

static int pe_index_of(const PePhoneCall *call) {
    int i;
    for (i = 0; call && i < s_count; ++i) if (s_calls[i] == call) return i;
    return -1;
}

void pe_phone_calls_ended(const PePhoneCall *call, int finished) {
    const int at = pe_index_of(call);
    const int gameplay = call && call->kind == PE_CALL_KIND_GAMEPLAY;
    const uint32_t kh = call ? pe_phone_key_hash32(call->key) : 0;
    const int run_does = call && finished && call->does &&
                         pe_phone_kept_find(&s_kept, PE_KEPT_ACTIONS, kh) < 0;
    int i, keep = 0;
    if (!call || (gameplay && !finished)) return;        /* cut short: it comes back */
    pe_phone_record_played(&s_rec, call);
    if (at >= 0) pe_phone_pools_played(&s_setup, s_pool_of[at], &s_where);
    for (i = 0; i < s_setup.pool_count; ++i) if (pe_pool_kept(i) && s_counts[i].ever) keep = 1;
    if ((gameplay || keep || call->group || run_does) && !pe_kept_ready()) {
        /* Reward actions require a persistent once-per-playthrough marker. */
        if (run_does) pe_mod_log(PE_PHONE_MOD_ID, "Call actions refused: companion record unavailable");
        return;
    }
    if (!s_kept_on) return;
    if (gameplay) (void)pe_phone_kept_put(&s_kept, PE_KEPT_FINISHED, kh, 0, 0);
    if (call->group) (void)pe_phone_kept_put(&s_kept, PE_KEPT_GROUP, pe_phone_key_hash32(call->group), 0, 0);
    if (run_does) {
        if (pe_phone_kept_put(&s_kept, PE_KEPT_ACTIONS, kh, 0, 0) >= 0)
            pe_phone_actions_run(call->does);
        else
            pe_mod_log(PE_PHONE_MOD_ID, "Call actions refused: reward history is full");
    }
    for (i = 0; i < s_setup.pool_count; ++i)
        if (pe_pool_kept(i) && s_pool_name[i])
            pe_phone_kept_pool_save(&s_kept, pe_phone_key_hash32(s_pool_name[i]), &s_counts[i]);
    pe_phone_kept_log(&s_kept, kh);
}
unsigned pe_phone_heard_count(void) { return s_rec.heard_count; }
const PePhoneRecord *pe_phone_heard_record(void) { return &s_rec; }

/* ---- the service ---- */

static int pe_add_internal(const PePhoneCall *call, int utf8_ok) {
    int i;
    const char *who = pe_mod_current() ? pe_mod_current() : PE_PHONE_MOD_ID;
    if (!call || !call->key || !call->caller || !call->lines || call->line_count <= 0) {
        pe_mod_log(who, "phone call refused: missing fields");
        return -1;
    }
    if (s_count >= PE_PHONE_MAX_CALLS) { pe_mod_log(who, "phone call %s refused: registry full", call->key); return -1; }
    for (i = 0; i < s_count; ++i)
        if (!strcmp(s_calls[i]->key, call->key)) { pe_mod_log(who, "phone call %s refused: key taken", call->key); return -1; }
    if (call->tone != PE_CALL_SERIOUS && call->tone != PE_CALL_FUNNY) { pe_mod_log(who, "phone call %s refused: tone", call->key); return -1; }
    if (!utf8_ok && !pe_phone_text_ok(call->caller)) { pe_mod_log(who, "phone call %s refused: caller name has characters the game can't show", call->key); return -1; }
    for (i = 0; i < call->line_count; ++i)
        if ((!utf8_ok && !pe_phone_text_ok(call->lines[i].text)) ||
            (call->lines[i].speaker != PE_CALL_AYA && call->lines[i].speaker != PE_CALL_CALLER)) {
            pe_mod_log(who, "phone call %s refused: line %d has characters the game can't show", call->key, i + 1);
            return -1;
        }
    s_loaded[s_count] = 0;
    s_pool_of[s_count] = -1;                          /* a mod's own calls are in the general pool */
    s_level_of[s_count] = (uint8_t)pe_phone_call_level(call);
    s_calls[s_count++] = call;
    return 0;
}

static int api_add(const PePhoneCall *call) { return pe_add_internal(call, 0); }

int pe_phone_calls_add_loaded(const PePhoneCall *call, int pool, int level, int translated) {
    if (pe_add_internal(call, translated) < 0) return -1;
    s_loaded[s_count - 1] = 1;
    s_pool_of[s_count - 1] = pool >= 0 && pool < s_setup.pool_count ? pool : -1;
    s_level_of[s_count - 1] = (uint8_t)level;
    return 0;
}

void pe_phone_calls_drop_loaded(void) {
    int i, n = 0;
    for (i = 0; i < s_count; ++i)
        if (!s_loaded[i]) {
            s_calls[n] = s_calls[i];
            s_loaded[n] = 0;
            s_pool_of[n] = -1;
            s_level_of[n] = s_level_of[i];
            ++n;
        }
    s_count = n;
    pe_phone_calls_set_pools(NULL, NULL, 0, PE_PREFER_MIXED, NULL);
}

void pe_phone_calls_set_pools(const PePhonePickPool *pools, const char *const *names, int count, int prefer, const int *boost) {
    int i;
    if (count > PE_PHONE_STORE_POOLS) count = PE_PHONE_STORE_POOLS;
    if (count < 0 || !pools) count = 0;
    memset(s_counts, 0, sizeof s_counts);              /* counters start again with the files */
    for (i = 0; i < count; ++i) { s_pools[i] = pools[i]; s_pool_name[i] = names ? names[i] : NULL; }
    s_setup.pools = s_pools;
    s_setup.pool_count = count;
    s_setup.pool_of = s_pool_of;
    s_setup.level_of = s_level_of;
    s_setup.counts = s_counts;
    s_setup.prefer = prefer;
    for (i = 0; i < PE_LEVEL_COUNT; ++i) s_setup.boost[i] = boost ? boost[i] : 1;
    s_setup.kept = &s_kept;
    pe_kept_restore_counts();                          /* the counters start again, but what the save kept comes back */
}

int pe_phone_calls_pool_at(const char *name) {
    int i;
    for (i = 0; name && i < s_setup.pool_count; ++i) if (s_pool_name[i] && !strcmp(s_pool_name[i], name)) return i;
    return -1;
}

void pe_phone_calls_where(const PePhoneContext *x) { if (x) s_where = *x; }
void pe_phone_calls_new_visit(void) { pe_phone_pools_new_visit(&s_setup); }

static const PePhoneCall *api_find(const char *key) {
    int i;
    for (i = 0; key && i < s_count; ++i) if (!strcmp(s_calls[i]->key, key)) return s_calls[i];
    return NULL;
}

/* ---- conditions other mods offer for calls' needs ---- */

#define PE_PHONE_MAX_CONDITIONS 32

static struct { char name[PE_PHONE_CONDITION_NAME]; int (*holds)(void); } s_cond[PE_PHONE_MAX_CONDITIONS];
static int s_cond_count;

static int pe_condition_at(const char *name) {
    int i;
    for (i = 0; name && i < s_cond_count; ++i) if (!strcmp(s_cond[i].name, name)) return i;
    return -1;
}

/* pool.<name>: the pool's switch is on (a pool without a switch: always). */
static int pe_pool_condition(const char *name, int *holds) {
    int at;
    if (!name || strncmp(name, "pool.", 5)) return 0;
    at = pe_phone_calls_pool_at(name + 5);
    *holds = at >= 0 && pe_phone_switch_on(name + 5);
    return at >= 0;
}

/* mod.<id>: that mod is on and running (the design's 10.2). Known when the game has such a mod,
 * on or off: an inactive mod isn't active, an unknown id counts as the host's (always active). */
static int pe_mod_condition(const char *name, int *holds, int *known) {
    const char *id;
    if (!name || strncmp(name, "mod.", 4) || !name[4]) return 0;
    id = name + 4;
    *holds = pe_mod_is_running(id);
    *known = *holds || !pe_mod_active(id);
    return 1;
}

static int pe_heard_condition(const char *name, int *holds, int *known) {
    if (!name || strncmp(name, "heard.", 6) || !name[6]) return 0;
    *known = pe_phone_calls()->find(name + 6) != NULL;
    *holds = pe_phone_calls()->heard(name + 6);
    return 1;
}

int pe_phone_condition_holds(const char *name) {
    int holds = 0, known = 0;
    const int i = pe_condition_at(name);
    if (pe_pool_condition(name, &holds)) return holds;
    if (i < 0 && pe_heard_condition(name, &holds, &known)) return holds;
    if (i < 0 && pe_phone_game(NULL)->builtin_condition(name, &holds, &known)) return holds;
    if (i < 0 && pe_mod_condition(name, &holds, &known)) return holds;
    return i >= 0 && s_cond[i].holds() != 0;
}

int pe_phone_condition_known(const char *name) {
    int holds = 0, known = 0;
    if (pe_condition_at(name) >= 0 || pe_pool_condition(name, &holds)) return 1;
    if (pe_heard_condition(name, &holds, &known)) return known;
    if (pe_phone_game(NULL)->builtin_condition(name, &holds, &known)) return known;
    return pe_mod_condition(name, &holds, &known) && known;
}

static int api_add_condition(const char *name, int (*holds)(void)) {
    const char *who = pe_mod_current() ? pe_mod_current() : PE_PHONE_MOD_ID;
    if (!pe_phone_condition_name_ok(name) || !holds) { pe_mod_log(who, "phone condition refused: bad name or no function"); return -1; }
    if (pe_condition_at(name) >= 0) { pe_mod_log(who, "phone condition %s refused: name taken", name); return -1; }
    if (s_cond_count >= PE_PHONE_MAX_CONDITIONS) { pe_mod_log(who, "phone condition %s refused: full", name); return -1; }
    snprintf(s_cond[s_cond_count].name, sizeof s_cond[0].name, "%s", name);
    s_cond[s_cond_count++].holds = holds;
    pe_mod_log(who, "phone condition %s offered", name);
    return 0;
}

const PePhonePoint *pe_phone_point_at(const char *game, int room) {
    const PePhoneStore *st = pe_phone_packs_store();
    const char *def = pe_phone_default_game();
    const char *g = game && *game ? game : def;
    int i;
    if (room < 0) return NULL;
    for (i = 0; i < st->point_count; ++i) {
        const PePhonePoint *pt = &st->points[i];
        const char *at = pt->rooms;
        char tok[32];
        if (strcmp(pt->game ? pt->game : def, g) || !at) continue;
        while (*at) {
            int n = 0;
            while (*at == ' ' || *at == ',') ++at;
            while (at[n] && at[n] != ' ' && at[n] != ',') ++n;
            if (!n) break;
            snprintf(tok, sizeof tok, "%.*s", n, at);
            at += n;
            if (pe_phone_store_room_id(st, g, tok) == room) return pt;
        }
    }
    return NULL;
}

const PePhoneCall *pe_phone_calls_pick_in(const PePhoneContext *x, const char *game) {
    const PePhonePoint *pt;
    int i, at;
    if (!x) return NULL;
    for (i = 0; i < s_setup.pool_count; ++i) s_pools[i].on = !s_pool_name[i] || pe_phone_switch_on(s_pool_name[i]);
    pt = pe_phone_point_at(game, x->room);
    s_where = *x;
    s_setup.game = game;
    s_setup.kept = &s_kept;
    s_setup.accepts = pt ? pt->accepts : NULL;
    s_setup.action_known = pe_phone_action_known;
    at = pe_phone_pick_at(s_calls, s_count, &s_setup, x, &s_rec, pe_phone_condition_holds, pe_rand());
    s_setup.game = NULL;
    s_setup.accepts = NULL;
    s_setup.action_known = NULL;
    if (at >= 0 && s_calls[at]->does &&
        pe_phone_kept_find(&s_kept, PE_KEPT_ACTIONS, pe_phone_key_hash32(s_calls[at]->key)) < 0) {
        PePhoneKept trial;
        if (!pe_kept_ready()) return NULL;
        trial = s_kept;
        if (pe_phone_kept_put(&trial, PE_KEPT_ACTIONS, pe_phone_key_hash32(s_calls[at]->key), 0, 0) < 0) {
            pe_mod_log(PE_PHONE_MOD_ID, "Reward call unavailable: reward history is full");
            return NULL;
        }
    }
    return at >= 0 ? s_calls[at] : NULL;
}

static const PePhoneCall *api_pick(const PePhoneContext *x) { return pe_phone_calls_pick_in(x, pe_phone_default_game()); }

static int api_heard(const char *key) {
    return pe_phone_record_heard(&s_rec, key) || pe_phone_kept_find(&s_kept, PE_KEPT_FINISHED, pe_phone_key_hash32(key)) >= 0;
}
static void api_reset(void) {
    pe_rec_reset(&s_rec);
    memset(s_counts, 0, sizeof s_counts);
    if (s_kept_on) {                                    /* Forget heard calls: the companion record too */
        pe_phone_kept_drop_type(&s_kept, PE_KEPT_FINISHED);
        pe_phone_kept_drop_type(&s_kept, PE_KEPT_GROUP);
        pe_phone_kept_drop_type(&s_kept, PE_KEPT_POOL);
        pe_phone_kept_drop_type(&s_kept, PE_KEPT_LOG_ENTRY);
    }
}

/* ---- loading a save, a new game ---- */

/* The host has already put this save's section (or zeros) in s_kept. */
static int pe_on_save_read(void *ctx, void *user) {
    (void)ctx;
    (void)user;
    s_kept_on = 0;
    s_kept_why = "";
    if (!pe_phone_kept_valid(&s_kept)) {               /* the host's check refused it: never reached */
        memset(&s_kept, 0, sizeof s_kept);
    } else if (s_kept.magic[0] == 'P') {
        (void)pe_kept_ready();                          /* it has something: keep it going */
    }
    memset(s_counts, 0, sizeof s_counts);
    pe_kept_restore_counts();
    return 0;
}

static int pe_on_new_game(void *ctx, void *user) {
    (void)ctx;
    (void)user;
    s_kept_on = 0;
    s_kept_why = "";
    memset(s_counts, 0, sizeof s_counts);
    return 0;
}

static const PePhoneCallsApi s_api = {api_add, api_find, api_pick, api_heard, api_reset, api_add_condition};

const PePhoneCallsApi *pe_phone_calls(void) { return &s_api; }
int pe_phone_calls_count(void) { return s_count; }
const PePhoneCall *pe_phone_call_at(int index) { return index >= 0 && index < s_count ? s_calls[index] : NULL; }

void pe_phone_service_register(const char *mod_id) {
    if (pe_save_register(&s_record) < 0)
        pe_mod_log(mod_id, "no room for the pe_phone.heard record: heard calls won't be kept in saves");
    s_kept_registered = pe_extension_register(&s_kept_section) == 0;
    if (!s_kept_registered) {
        s_kept_why = "No companion section: finished calls and limits last until you quit";
        pe_mod_log(mod_id, "pe_phone/kept not registered: %s", s_kept_why);
    }
    s_setup.kept = &s_kept;
    pe_service_publish("phonecalls", 1, &s_api, mod_id);
    pe_phone_v2_publish(mod_id);
    pe_hook_add(PE_HOOK_SAVE_READ, pe_on_save_read, NULL, PE_PRIORITY_NORMAL, mod_id);
    pe_hook_add(PE_HOOK_NEW_GAME, pe_on_new_game, NULL, PE_PRIORITY_NORMAL, mod_id);
}

int Save_ClassifyPlaytime(int story);   /* menu/status_panels.c: the save screen's Day */

int pe_phone_story_day(unsigned story) {
    /* 1 below 0x80, 2 below 0x138, 3 below 0x1B0, 4 below 0x218, 5 below 0x2D3, else 6 */
    return Save_ClassifyPlaytime((int)story);
}
