/* Which call plays. Pure: the calls, the record, the pools' state and the random number come from
 * the caller.
 *
 * Gameplay calls first, then story calls (the highest priority not heard yet), then a random
 * chatter call chosen through the pools (the design's section 5.3): starting at the general pool,
 * each level chooses between its child pools by share (times the boost for the pool's level, with
 * prefer = boost) and its own calls as one more entry; a pool marked fallback only plays when
 * nothing else fits. A pool switched off, or at its limit, keeps all its calls out; a pool in its
 * cooldown keeps its chatter out. */
#include <string.h>

#include "pe_phone_core.h"

#define PE_PICK_MAX 512

static int pe_name_char(char ch) {
    return (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9') ||
           ch == '.' || ch == '_' || ch == '-' || ch == '/';
}

int pe_phone_condition_name_ok(const char *name) {
    int n = 0;
    if (!name) return 0;
    for (; name[n]; ++n) if (!pe_name_char(name[n]) || n >= PE_PHONE_CONDITION_NAME - 1) return 0;
    return n > 0;
}

int pe_phone_needs_hold(const char *needs, PePhoneHolds holds) {
    char name[PE_PHONE_CONDITION_NAME];
    while (needs && *needs) {
        int n = 0, not = 0;
        while (*needs == ' ') ++needs;
        if (!*needs) break;
        if (*needs == '!') { not = 1; ++needs; }          /* !name: must not hold */
        while (needs[n] && needs[n] != ' ') ++n;
        if (n >= PE_PHONE_CONDITION_NAME) return 0;
        memcpy(name, needs, (size_t)n);
        name[n] = 0;
        if ((holds && holds(name)) == not) return 0;      /* a name nobody offers never holds */
        needs += n;
    }
    return 1;
}

int pe_phone_does_known(const char *does, PePhoneHolds action_known) {
    char name[PE_PHONE_CONDITION_NAME];
    while (does && *does) {
        int n = 0;
        while (*does == ' ' || *does == '\t' || *does == ',') ++does;
        if (!*does) break;
        while (does[n] && does[n] != ' ' && does[n] != '\t' && does[n] != ',') ++n;
        if (n <= 0 || n >= PE_PHONE_CONDITION_NAME) return 0;
        memcpy(name, does, (size_t)n);
        name[n] = 0;
        if (!action_known || !action_known(name)) return 0;
        does += n;
        while (*does && *does != ',') ++does;
    }
    return 1;
}
static int pe_kind(const PePhoneCall *c) {
    if (c->kind) return c->kind;
    return c->priority > 0 ? PE_CALL_KIND_STORY : PE_CALL_KIND_CHATTER;
}

/* Heard: in the v1 record, or a gameplay call finished (the kept record). */
static int pe_heard(const PePhonePickSetup *s, const PePhoneRecord *r, const char *key) {
    return pe_phone_record_heard(r, key) ||
           (s && s->kept && pe_phone_kept_find(s->kept, PE_KEPT_FINISHED, pe_phone_key_hash32(key)) >= 0);
}

/* The call is in the game being played: its own game (none: active default game), or "any". */
static int pe_same_game(const PePhoneCall *c, const char *game) {
    const char *def = pe_phone_default_game();
    const char *own = c->game ? c->game : def;
    return !strcmp(own, "any") || !strcmp(own, game && *game ? game : def);
}

/* The call's medium ("call" when unset). */
static const char *pe_medium(const PePhoneCall *c) { return c->medium && *c->medium ? c->medium : "call"; }

/* Named progress counter: registered story/day tracker, else the caller's callback. */
static int pe_progress_fits(const PePhoneCall *c, const PePhoneContext *x, const PePhonePickSetup *s) {
    unsigned v = 0;
    int kind;
    if (!c->progress_name || (!c->progress_from && !c->progress_to)) return 1;
    kind = pe_phone_progress_kind(c->progress_name);
    if (kind == PE_PROGRESS_STORY) v = x->story;
    else if (kind == PE_PROGRESS_DAY) v = (unsigned)x->day;
    else if (!s || !s->progress || !s->progress(c->progress_name, &v)) return 0;
    return v >= c->progress_from && v <= c->progress_to;
}

static int pe_fits_in(const PePhoneCall *c, const PePhoneContext *x, const PePhonePickSetup *s, const PePhoneRecord *r,
                      PePhoneHolds holds) {
    int i;
    if (!pe_same_game(c, s ? s->game : NULL)) return 0;
    if (c->tone < 0 || c->tone > 1) return 0;
    if (pe_kind(c) != PE_CALL_KIND_GAMEPLAY && !(x->tone_mask & (1 << c->tone))) return 0;
    if (c->day_from && (x->day < c->day_from || x->day > (c->day_to ? c->day_to : c->day_from))) return 0;
    if (c->disc) {
        const int active_disc = s && s->disc ? s->disc : (x->day >= 4 ? 2 : (x->day >= 1 ? 1 : 0));
        if (active_disc != c->disc) return 0;
    }
    if ((c->story_from || c->story_to) && (x->story < c->story_from || x->story > c->story_to)) return 0;
    if (!pe_progress_fits(c, x, s)) return 0;
    if (c->rooms) {                                                        /* a room list, even empty: only there */
        for (i = 0; i < c->room_count && c->rooms[i] != x->room; ++i) {}
        if (i == c->room_count) return 0;
    }
    if (c->after && !pe_heard(s, r, c->after)) return 0;
    if (c->until && pe_heard(s, r, c->until)) return 0;
    if (c->once && (pe_phone_record_once(r, c->key) ||
                    (s && s->kept && pe_phone_kept_find(s->kept, PE_KEPT_FINISHED, pe_phone_key_hash32(c->key)) >= 0)))
        return 0;
    if (c->group && s && s->kept && pe_phone_kept_find(s->kept, PE_KEPT_GROUP, pe_phone_key_hash32(c->group)) >= 0)
        return 0;
    if (c->does && (!s || !pe_phone_does_known(c->does, s->action_known))) return 0;
    return pe_phone_needs_hold(c->needs, holds);
}

int pe_phone_fits(const PePhoneCall *c, const PePhoneContext *x, const PePhoneRecord *r, PePhoneHolds holds) {
    return pe_fits_in(c, x, NULL, r, holds);
}

static unsigned pe_weight(const PePhoneCall *c) { return c->weight > 0 ? (unsigned)c->weight : 1u; }

/* xorshift: more random numbers from the one the caller gave */
static uint32_t pe_next(uint32_t *roll) {
    uint32_t v = *roll ? *roll : 0x9E3779B9u;
    v ^= v << 13;
    v ^= v >> 17;
    v ^= v << 5;
    return *roll = v;
}

/* ---- pools ---- */

static int pe_pool_ok(const PePhonePickSetup *s, int pool) {
    return s && s->pools && pool >= 0 && pool < s->pool_count;
}

static int pe_parent(const PePhonePickSetup *s, int pool) {
    const int up = s->pools[pool].parent;
    return pe_pool_ok(s, up) && up != pool ? up : -1;
}

/* The number of its calls played that its limit counts now. */
static int pe_used(const PePhonePickPool *p, const PePhonePoolCount *n, const PePhoneContext *x) {
    switch (p->limit_per) {
    case PE_LIMIT_DAY:         return n->day == x->day ? n->day_count : 0;
    case PE_LIMIT_VISIT:       return n->visit_count;
    case PE_LIMIT_PHONE:       return n->room == x->room ? n->phone_count : 0;
    case PE_LIMIT_PLAYTHROUGH: return n->total;
    default:                   return 0;
    }
}

int pe_phone_pool_open(const PePhonePickSetup *s, int pool, const PePhoneContext *x) {
    int depth;
    for (depth = 0; pe_pool_ok(s, pool) && depth < 16; ++depth, pool = pe_parent(s, pool)) {
        const PePhonePickPool *p = &s->pools[pool];
        if (!p->on) return 0;
        if (s->counts && p->limit_per && p->limit_count > 0 && pe_used(p, &s->counts[pool], x) >= p->limit_count) return 0;
    }
    return 1;
}

static int pe_cooling(const PePhonePickSetup *s, int pool) {
    int depth;
    if (!s->counts) return 0;
    for (depth = 0; pe_pool_ok(s, pool) && depth < 16; ++depth, pool = pe_parent(s, pool))
        if (s->pools[pool].cooldown > 0 && s->counts[pool].ever && s->counts[pool].since < s->pools[pool].cooldown) return 1;
    return 0;
}

static int pe_fallback(const PePhonePickSetup *s, int pool) {
    int depth;
    for (depth = 0; pe_pool_ok(s, pool) && depth < 16; ++depth, pool = pe_parent(s, pool))
        if (s->pools[pool].fallback) return 1;
    return 0;
}

/* `pool` is `top` or inside it (top -1: the general pool, which holds everything). */
static int pe_inside(const PePhonePickSetup *s, int pool, int top) {
    int depth;
    if (top < 0) return 1;
    for (depth = 0; pe_pool_ok(s, pool) && depth < 16; ++depth, pool = pe_parent(s, pool)) if (pool == top) return 1;
    return 0;
}

static int pe_pool_of(const PePhonePickSetup *s, int call) {
    return s && s->pool_of && pe_pool_ok(s, s->pool_of[call]) ? s->pool_of[call] : -1;
}

int pe_phone_call_level(const PePhoneCall *c) {
    if (c->rooms) return PE_LEVEL_PHONE;
    if (c->day_from || c->story_from || c->story_to) return PE_LEVEL_DAY;
    return c->disc ? PE_LEVEL_DISC : PE_LEVEL_EVERYWHERE;
}

/* The call's level: the narrower of its own and its pool's. */
static int pe_level(const PePhonePickSetup *s, const PePhoneCall *c, int call) {
    int own, pool = pe_pool_of(s, call);
    own = s && s->level_of ? s->level_of[call] : pe_phone_call_level(c);
    if (pool >= 0 && s->pools[pool].level > own) own = s->pools[pool].level;
    return own < 0 ? 0 : own >= PE_LEVEL_COUNT ? PE_LEVEL_COUNT - 1 : own;
}

static unsigned pe_boost(const PePhonePickSetup *s, int level) {
    return s && s->prefer == PE_PREFER_BOOST && s->boost[level] > 0 ? (unsigned)s->boost[level] : 1u;
}

/* One random draw by weight among `n` weights; returns the index. */
static int pe_draw(const unsigned *w, int n, uint32_t *roll) {
    unsigned total = 0, at;
    int i;
    for (i = 0; i < n; ++i) total += w[i];
    if (!total) return -1;
    at = pe_next(roll) % total;
    for (i = 0; i < n; ++i) {
        if (at < w[i]) return i;
        at -= w[i];
    }
    return n - 1;
}

/* The chatter draw over `cand` (indices into calls), walking down the pools from the general one. */
static int pe_chatter(const PePhoneCall *const *calls, const PePhonePickSetup *s, const int *cand, int n, uint32_t *roll) {
    static const int k_none = -2;
    unsigned w[PE_PICK_MAX + PE_PHONE_STORE_POOLS];
    int entry[PE_PICK_MAX + PE_PHONE_STORE_POOLS];   /* >= 0 a child pool; -1 - level: own calls of that level */
    int node = -1, depth, i, k;
    for (depth = 0; depth < 16; ++depth) {
        int m = 0, pick, level = k_none;
        /* the node's own calls: one entry (per level, with boost) */
        for (i = 0; i < n; ++i) {
            if (pe_pool_of(s, cand[i]) != node) continue;
            {
                const int lv = s && s->prefer == PE_PREFER_BOOST ? pe_level(s, calls[cand[i]], cand[i]) : 0;
                for (k = 0; k < m && entry[k] != -1 - lv; ++k) {}
                if (k == m) { entry[m] = -1 - lv; w[m++] = pe_boost(s, lv); }
            }
        }
        /* child pools that hold a candidate */
        for (k = 0; s && s->pools && k < s->pool_count; ++k) {
            if (pe_parent(s, k) != node || k == node) continue;
            for (i = 0; i < n && !pe_inside(s, pe_pool_of(s, cand[i]), k); ++i) {}
            if (i == n) continue;
            entry[m] = k;
            w[m++] = (unsigned)(s->pools[k].share > 0 ? s->pools[k].share : 1) * pe_boost(s, s->pools[k].level);
        }
        if ((pick = pe_draw(w, m, roll)) < 0) return -1;
        if (entry[pick] >= 0) { node = entry[pick]; continue; }
        level = -1 - entry[pick];
        /* a call among the node's own (of that level), by weight */
        m = 0;
        for (i = 0; i < n; ++i) {
            if (pe_pool_of(s, cand[i]) != node) continue;
            if (s && s->prefer == PE_PREFER_BOOST && pe_level(s, calls[cand[i]], cand[i]) != level) continue;
            entry[m] = cand[i];
            w[m++] = pe_weight(calls[cand[i]]);
        }
        pick = pe_draw(w, m, roll);
        return pick < 0 ? -1 : entry[pick];
    }
    return -1;
}

static int pe_pick_medium(const PePhoneCall *const *calls, int count, const PePhonePickSetup *s,
                          const PePhoneContext *x, const PePhoneRecord *r, PePhoneHolds holds, uint32_t roll,
                          const char *medium) {
    int fit[PE_PICK_MAX], cand[PE_PICK_MAX];
    int n = 0, m = 0, i, pass, kind, best = -1, want;
    for (i = 0; i < count && n < PE_PICK_MAX; ++i)
        if (calls[i] && !strcmp(pe_medium(calls[i]), medium) && pe_fits_in(calls[i], x, s, r, holds) &&
            (!s || pe_phone_pool_open(s, pe_pool_of(s, i), x)))
            fit[n++] = i;
    /* gameplay calls, then story (set) calls: the highest priority not heard yet; a tie goes to the
     * one read first */
    for (kind = PE_CALL_KIND_GAMEPLAY; kind >= PE_CALL_KIND_STORY && best < 0; --kind)
        for (i = 0; i < n; ++i) {
            const PePhoneCall *c = calls[fit[i]];
            if (pe_kind(c) == kind && !pe_heard(s, r, c->key) && (best < 0 || c->priority > calls[best]->priority))
                best = fit[i];
        }
    if (best >= 0) return best;
    /* chatter: first the pools that aren't fallbacks, then the fallbacks. Each time: not the last
     * five; failing that, not the last one; failing that, any */
    for (want = 0; want < 2; ++want) {
        for (pass = 0; pass < 3 && !m; ++pass)
            for (i = 0; i < n; ++i) {
                const PePhoneCall *c = calls[fit[i]];
                const int pool = pe_pool_of(s, fit[i]);
                const int at = pe_phone_record_recent(r, c->key);
                if (pe_kind(c) != PE_CALL_KIND_CHATTER || (pass == 0 && at) || (pass == 1 && at == 1)) continue;
                if (s && (pe_fallback(s, pool) != want || pe_cooling(s, pool))) continue;
                if (!s && want) continue;
                cand[m++] = fit[i];
            }
        if (m && s && s->prefer == PE_PREFER_NEAREST) {     /* only the narrowest level that has a call */
            int top = 0, k = 0;
            for (i = 0; i < m; ++i) if (pe_level(s, calls[cand[i]], cand[i]) > top) top = pe_level(s, calls[cand[i]], cand[i]);
            for (i = 0; i < m; ++i) if (pe_level(s, calls[cand[i]], cand[i]) == top) cand[k++] = cand[i];
            m = k;
        }
        if (m) return pe_chatter(calls, s, cand, m, &roll);
    }
    return -1;
}

int pe_phone_pick_at(const PePhoneCall *const *calls, int count, const PePhonePickSetup *s,
                     const PePhoneContext *x, const PePhoneRecord *r, PePhoneHolds holds, uint32_t roll) {
    const char *at;
    if (!calls || !x || !r) return -1;
    at = s && s->accepts && *s->accepts ? s->accepts : "call";
    while (*at) {
        char med[24];
        int n = 0, pick;
        while (*at == ' ' || *at == ',') ++at;
        while (at[n] && at[n] != ' ' && at[n] != ',') ++n;
        if (!n) break;
        if (n < (int)sizeof med) {
            memcpy(med, at, (size_t)n);
            med[n] = 0;
            pick = pe_pick_medium(calls, count, s, x, r, holds, roll, med);
            if (pick >= 0) return pick;
        }
        at += n;
    }
    return -1;
}

const PePhoneCall *pe_phone_pick(const PePhoneCall *const *calls, int count, const PePhoneContext *x,
                                 const PePhoneRecord *r, PePhoneHolds holds, uint32_t roll) {
    const int at = pe_phone_pick_at(calls, count, NULL, x, r, holds, roll);
    return at >= 0 ? calls[at] : NULL;
}

/* ---- the pools' counters ---- */

void pe_phone_pools_played(const PePhonePickSetup *s, int pool, const PePhoneContext *x) {
    int i, depth;
    if (!s || !s->counts) return;
    for (i = 0; i < s->pool_count; ++i) if (s->counts[i].since < 1000000) ++s->counts[i].since;
    for (depth = 0; pe_pool_ok(s, pool) && depth < 16; ++depth, pool = pe_parent(s, pool)) {
        PePhonePoolCount *c = &s->counts[pool];
        if (c->day != x->day) { c->day = x->day; c->day_count = 0; }
        if (c->room != x->room) { c->room = x->room; c->phone_count = 0; }
        ++c->day_count;
        ++c->phone_count;
        ++c->visit_count;
        ++c->total;
        c->since = 0;
        c->ever = 1;
    }
}

void pe_phone_pools_new_visit(const PePhonePickSetup *s) {
    int i;
    for (i = 0; s && s->counts && i < s->pool_count; ++i) s->counts[i].visit_count = 0;
}
