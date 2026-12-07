/* Calls report (pe_calls/report.txt) and extended Check calls (Phase 2, design section 13).
 * Pure: no game state, so tests link it alone alongside the rest of pe_phone_core.h. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pe_phone_core.h"

/* ---- growable text buffer ---- */

typedef struct PeRep {
    char *s;
    unsigned n, cap;
} PeRep;

static void pe_rep_add(PeRep *r, const char *s) {
    const unsigned len = (unsigned)strlen(s);
    if (!r->s && r->cap) return;
    if (r->n + len + 1 > r->cap) {
        unsigned cap = r->cap ? r->cap : 8192;
        char *more;
        while (r->n + len + 1 > cap) cap *= 2;
        if (!(more = (char *)realloc(r->s, cap))) { free(r->s); r->s = NULL; r->cap = 1; return; }
        r->s = more;
        r->cap = cap;
    }
    memcpy(r->s + r->n, s, len + 1);
    r->n += len;
}

static int pe_call_kind(const PePhoneCall *c) {
    if (c->kind) return c->kind;
    return c->priority > 0 ? PE_CALL_KIND_STORY : PE_CALL_KIND_CHATTER;
}

static int pe_call_has_room(const PePhoneCall *c, int room) {
    int i;
    if (!c->rooms) return 1;
    for (i = 0; i < c->room_count; ++i) if (c->rooms[i] == room) return 1;
    return 0;
}

static int pe_call_fits_day_room(const PePhoneCall *c, int day, int room) {
    if (c->game && strcmp(c->game, pe_phone_default_game()) && strcmp(c->game, "any")) return 0;
    if (c->day_from && (day < c->day_from || day > (c->day_to ? c->day_to : c->day_from))) return 0;
    return pe_call_has_room(c, room);
}

static int pe_pool_parent(const PePhonePickPool *pools, int count, int pool) {
    if (pool < 0 || pool >= count) return -1;
    return pools[pool].parent >= 0 && pools[pool].parent < count && pools[pool].parent != pool ? pools[pool].parent : -1;
}

static int pe_pool_inside(const PePhonePickPool *pools, int count, int pool, int top) {
    int d;
    if (top < 0) return 1;
    for (d = 0; pool >= 0 && pool < count && d < 16; ++d, pool = pe_pool_parent(pools, count, pool))
        if (pool == top) return 1;
    return 0;
}

static double pe_boost_val(int prefer, const int *boost, int lv) {
    return prefer == PE_PREFER_BOOST && boost[lv] > 0 ? (double)boost[lv] : 1.0;
}

/* Exact probability of each chatter candidate under the pool tree (mirrors pe_phone_pick.c). */
static void pe_chatter_probs(const PePhoneStore *st, const PePhonePickPool *pools, int pcount,
                             int prefer, const int *boost, const int *cand, int n, double *prob) {
    int i;
    for (i = 0; i < n; ++i) prob[i] = 0.0;
    if (n <= 0) return;

    /* Compute probabilities top-down from node -1 (general) with an explicit stack (max depth 16). */
    struct { int node; double p; } stk[64];
    int sp = 0;
    stk[sp].node = -1;
    stk[sp].p = 1.0;
    ++sp;

    while (sp > 0) {
        const int node = stk[--sp].node;
        const double pnode = stk[sp].p;
        double w[PE_PHONE_STORE_POOLS + PE_LEVEL_COUNT];
        int entry[PE_PHONE_STORE_POOLS + PE_LEVEL_COUNT];
        int m = 0, k;
        double total = 0.0;

        for (i = 0; i < n; ++i) {
            const PePhoneMsg *msg = &st->calls[cand[i]];
            if (msg->pool != node) continue;
            {
                int lv = msg->level;
                if (msg->pool >= 0 && pools[msg->pool].level > lv) lv = pools[msg->pool].level;
                if (prefer != PE_PREFER_BOOST) lv = 0;
                for (k = 0; k < m && entry[k] != -1 - lv; ++k) {}
                if (k == m) { entry[m] = -1 - lv; w[m++] = pe_boost_val(prefer, boost, lv); }
            }
        }
        for (k = 0; k < pcount; ++k) {
            if (pe_pool_parent(pools, pcount, k) != node || k == node) continue;
            if (pools[k].fallback) continue;
            for (i = 0; i < n && !pe_pool_inside(pools, pcount, st->calls[cand[i]].pool, k); ++i) {}
            if (i == n) continue;
            entry[m] = k;
            w[m++] = (double)(pools[k].share > 0 ? pools[k].share : 1) * pe_boost_val(prefer, boost, pools[k].level);
        }
        for (k = 0; k < m; ++k) total += w[k];
        if (total <= 0.0) continue;

        for (k = 0; k < m; ++k) {
            const double share_p = pnode * (w[k] / total);
            if (entry[k] >= 0) {
                if (sp < 64) { stk[sp].node = entry[k]; stk[sp].p = share_p; ++sp; }
            } else {
                const int lv = -1 - entry[k];
                double wsum = 0.0;
                for (i = 0; i < n; ++i) {
                    const PePhoneMsg *msg = &st->calls[cand[i]];
                    int clv = msg->level;
                    if (msg->pool != node) continue;
                    if (msg->pool >= 0 && pools[msg->pool].level > clv) clv = pools[msg->pool].level;
                    if (prefer == PE_PREFER_BOOST && clv != lv) continue;
                    wsum += (double)(msg->call.weight > 0 ? msg->call.weight : 1);
                }
                if (wsum > 0.0) {
                    for (i = 0; i < n; ++i) {
                        const PePhoneMsg *msg = &st->calls[cand[i]];
                        int clv = msg->level;
                        if (msg->pool != node) continue;
                        if (msg->pool >= 0 && pools[msg->pool].level > clv) clv = pools[msg->pool].level;
                        if (prefer == PE_PREFER_BOOST && clv != lv) continue;
                        prob[i] += share_p * ((double)(msg->call.weight > 0 ? msg->call.weight : 1) / wsum);
                    }
                }
            }
        }
    }
}

char *pe_phone_report_build(const PePhoneStore *st, unsigned *out_size) {
    PeRep r = {0, 0, 0};
    PePhonePickPool pools[PE_PHONE_STORE_POOLS];
    int boost[PE_LEVEL_COUNT];
    int prefer = PE_PREFER_MIXED, pcount, live = 0, i, day, pi;
    char line[320];

    if (!st) return NULL;
    pcount = pe_phone_store_pick_pools(st, pools, PE_PHONE_STORE_POOLS, &prefer, boost);
    for (i = 0; i < st->call_count; ++i) if (pe_phone_store_call(st, i)) ++live;

    snprintf(line, sizeof line,
             "# Phone Calls report\n"
             "# Calls: %d   Phones: %d   Areas: %d   Pools: %d   Packs: %d\n\n",
             live, st->point_count, st->area_count, st->pool_count, st->pack_count);
    pe_rep_add(&r, line);

    for (day = 1; day <= 6; ++day) {
        snprintf(line, sizeof line, "================ Day %d ================\n", day);
        pe_rep_add(&r, line);
        for (pi = 0; pi < st->point_count; ++pi) {
            const PePhonePoint *pt = &st->points[pi];
            int room = -1, set_idx[PE_PHONE_STORE_CALLS], nset = 0, chat_idx[PE_PHONE_STORE_CALLS], nchat = 0;
            double prob[PE_PHONE_STORE_CALLS];
            if (pt->game && strcmp(pt->game, pe_phone_default_game())) continue;
            if (pt->rooms) {
                char tok[32];
                int k = 0;
                while (pt->rooms[k] && pt->rooms[k] != ' ' && k < 31) { tok[k] = pt->rooms[k]; ++k; }
                tok[k] = 0;
                room = pe_phone_store_room_id(st, pe_phone_default_game(), tok);
            }
            if (room < 0) continue;

            for (i = 0; i < st->call_count; ++i) {
                const PePhoneCall *c = pe_phone_store_call(st, i);
                if (!c || !pe_call_fits_day_room(c, day, room)) continue;
                if (pe_call_kind(c) >= PE_CALL_KIND_STORY) set_idx[nset++] = i;
                else if (st->calls[i].pool < 0 || !pools[st->calls[i].pool].fallback) chat_idx[nchat++] = i;
            }
            if (!nset && !nchat) continue;

            snprintf(line, sizeof line, "\n[%s] %s (rooms: %s)\n", pt->name, pt->place ? pt->place : pt->name,
                     pt->rooms ? pt->rooms : "-");
            pe_rep_add(&r, line);

            /* sort set calls: gameplay before story, then priority descending */
            for (i = 0; i < nset; ++i) {
                int j;
                for (j = i + 1; j < nset; ++j) {
                    const PePhoneCall *a = &st->calls[set_idx[i]].call;
                    const PePhoneCall *b = &st->calls[set_idx[j]].call;
                    const int ka = pe_call_kind(a), kb = pe_call_kind(b);
                    if (kb > ka || (kb == ka && b->priority > a->priority)) {
                        const int tmp = set_idx[i];
                        set_idx[i] = set_idx[j];
                        set_idx[j] = tmp;
                    }
                }
            }
            for (i = 0; i < nset; ++i) {
                const PePhoneCall *c = &st->calls[set_idx[i]].call;
                snprintf(line, sizeof line, "  %-9s p=%-3d %-28s (%s)%s%s%s%s\n",
                         pe_call_kind(c) == PE_CALL_KIND_GAMEPLAY ? "gameplay" : "story",
                         c->priority, c->key, c->caller,
                         c->once ? " [once]" : "",
                         c->ask_no ? " [ask=no]" : "",
                         c->group ? " [group]" : "",
                         c->needs ? " [needs]" : "");
                pe_rep_add(&r, line);
            }
            if (nchat) {
                pe_chatter_probs(st, pools, pcount, prefer, boost, chat_idx, nchat, prob);
                for (i = 0; i < nchat; ++i) {
                    const PePhoneMsg *m = &st->calls[chat_idx[i]];
                    const char *pname = m->pool >= 0 ? st->pools[m->pool].name : "general";
                    snprintf(line, sizeof line, "  chatter   %5.1f%% %-28s (%s, pool=%s, w=%d)\n",
                             prob[i] * 100.0, m->call.key, m->call.caller, pname,
                             m->call.weight > 0 ? m->call.weight : 1);
                    pe_rep_add(&r, line);
                }
            }
        }
        pe_rep_add(&r, "\n");
    }

    if (out_size) *out_size = r.s ? r.n : 0;
    return r.s;
}

/* ---- extended Check calls ---- */

static int pe_non_phone_room(int room) { return room == 351 || room == 352 || room == 271; }

static const PePhoneMsg *pe_find_msg(const PePhoneStore *st, const char *key) {
    int i;
    for (i = 0; key && i < st->call_count; ++i)
        if (pe_phone_store_call(st, i) && !strcmp(st->calls[i].call.key, key)) return &st->calls[i];
    return NULL;
}

int pe_phone_check_store(const PePhoneStore *st, PePhoneHolds cond_known, PePhoneHolds action_known,
                         PePhoneProblem problem, void *user) {
    int i, bad = 0;
    if (!st) return 0;
    for (i = 0; i < st->call_count; ++i) {
        const PePhoneMsg *m = &st->calls[i];
        const PePhoneCall *c = pe_phone_store_call(st, i);
        const char *fname;
        char msg[240];
        if (!c) continue;
        fname = st->files[m->file].name;

        if (cond_known && c->needs && !pe_phone_needs_hold(c->needs, cond_known)) {
            snprintf(msg, sizeof msg, "call %s: unknown condition in needs = %s", c->key, c->needs);
            if (problem) problem(user, fname, m->line, msg);
            ++bad;
        }
        if (action_known && c->does && !pe_phone_does_known(c->does, action_known)) {
            snprintf(msg, sizeof msg, "call %s: unknown action in does = %s", c->key, c->does);
            if (problem) problem(user, fname, m->line, msg);
            ++bad;
        }
        if (c->after) {
            const PePhoneMsg *cur = pe_find_msg(st, c->after);
            int depth = 0;
            if (!cur) {
                snprintf(msg, sizeof msg, "call %s: after = %s names no loaded call (unreachable)", c->key, c->after);
                if (problem) problem(user, fname, m->line, msg);
                ++bad;
            } else {
                while (cur && depth < 16) {
                    if (!strcmp(cur->call.key, c->key)) {
                        snprintf(msg, sizeof msg, "call %s: after chain loops back to itself (unreachable)", c->key);
                        if (problem) problem(user, fname, m->line, msg);
                        ++bad;
                        break;
                    }
                    cur = cur->call.after ? pe_find_msg(st, cur->call.after) : NULL;
                    ++depth;
                }
            }
            if (c->until && !strcmp(c->after, c->until)) {
                snprintf(msg, sizeof msg, "call %s: after and until name the same call %s (unreachable)", c->key, c->after);
                if (problem) problem(user, fname, m->line, msg);
                ++bad;
            }
        }
        if (m->stale) {
            snprintf(msg, sizeof msg, "call %s: English changed since translated", c->key);
            if (problem) problem(user, fname, m->line, msg);
            ++bad;
        }
        if ((!c->game || !strcmp(c->game, pe_phone_default_game())) && c->rooms) {
            int k;
            for (k = 0; k < c->room_count; ++k)
                if (pe_non_phone_room(c->rooms[k])) {
                    snprintf(msg, sizeof msg, "call %s: room %d is a story save with no phone", c->key, c->rooms[k]);
                    if (problem) problem(user, fname, m->line, msg);
                    ++bad;
                }
        }
    }
    return bad;
}
