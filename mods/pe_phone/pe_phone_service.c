/* The call registry: the "phonecalls" v1 service packs add their calls through, and this save's
 * heard record ("pe_phone.heard" v1, kept by the host). Choosing and the record's rules are the
 * pure core's (pe_phone_pick.c, pe_phone_record.c). */
#include <stdio.h>
#include <string.h>
#include <time.h>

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

void pe_phone_calls_played(const PePhoneCall *call) {
    const int at = pe_index_of(call);
    pe_phone_record_played(&s_rec, call);
    if (at >= 0) pe_phone_pools_played(&s_setup, s_pool_of[at], &s_where);
}
unsigned pe_phone_heard_count(void) { return s_rec.heard_count; }
const PePhoneRecord *pe_phone_heard_record(void) { return &s_rec; }

/* ---- the service ---- */

static int api_add(const PePhoneCall *call) {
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
    if (!pe_phone_text_ok(call->caller)) { pe_mod_log(who, "phone call %s refused: caller name has characters the game can't show", call->key); return -1; }
    for (i = 0; i < call->line_count; ++i)
        if (!pe_phone_text_ok(call->lines[i].text) ||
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

int pe_phone_calls_add_loaded(const PePhoneCall *call, int pool, int level) {
    if (api_add(call) < 0) return -1;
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

int pe_phone_condition_holds(const char *name) {
    int holds = 0;
    const int i = pe_condition_at(name);
    if (pe_pool_condition(name, &holds)) return holds;
    return i >= 0 && s_cond[i].holds() != 0;
}

int pe_phone_condition_known(const char *name) {
    int holds;
    return pe_condition_at(name) >= 0 || pe_pool_condition(name, &holds);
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

static const PePhoneCall *api_pick(const PePhoneContext *x) {
    int i, at;
    if (!x) return NULL;
    for (i = 0; i < s_setup.pool_count; ++i) s_pools[i].on = !s_pool_name[i] || pe_phone_switch_on(s_pool_name[i]);
    s_where = *x;
    at = pe_phone_pick_at(s_calls, s_count, &s_setup, x, &s_rec, pe_phone_condition_holds, pe_rand());
    return at >= 0 ? s_calls[at] : NULL;
}

static int api_heard(const char *key) { return pe_phone_record_heard(&s_rec, key); }
static void api_reset(void) {
    pe_rec_reset(&s_rec);
    memset(s_counts, 0, sizeof s_counts);
}

static const PePhoneCallsApi s_api = {api_add, api_find, api_pick, api_heard, api_reset, api_add_condition};

const PePhoneCallsApi *pe_phone_calls(void) { return &s_api; }
int pe_phone_calls_count(void) { return s_count; }
const PePhoneCall *pe_phone_call_at(int index) { return index >= 0 && index < s_count ? s_calls[index] : NULL; }

void pe_phone_service_register(const char *mod_id) {
    if (pe_save_register(&s_record) < 0)
        pe_mod_log(mod_id, "no room for the pe_phone.heard record: heard calls won't be kept in saves");
    pe_service_publish("phonecalls", 1, &s_api, mod_id);
}

int Save_ClassifyPlaytime(int story);   /* menu/status_panels.c: the save screen's Day */

int pe_phone_story_day(unsigned story) {
    /* 1 below 0x80, 2 below 0x138, 3 below 0x1B0, 4 below 0x218, 5 below 0x2D3, else 6 */
    return Save_ClassifyPlaytime((int)story);
}
