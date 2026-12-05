/* Which call plays. Pure: the calls, the record and the random number come from the caller. */
#include <string.h>

#include "pe_phone_core.h"

#define PE_PICK_MAX 512

static int pe_name_char(char ch) {
    return (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9') ||
           ch == '.' || ch == '_' || ch == '-';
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

/* A call's kind, v1 calls (kind 0) by their priority as before. */
static int pe_kind(const PePhoneCall *c) {
    if (c->kind) return c->kind;
    return c->priority > 0 ? PE_CALL_KIND_STORY : PE_CALL_KIND_CHATTER;
}

int pe_phone_fits(const PePhoneCall *c, const PePhoneContext *x, const PePhoneRecord *r, PePhoneHolds holds) {
    int i;
    if (c->game && strcmp(c->game, "pe1")) return 0;                     /* another game's (its adapter picks) */
    if (c->tone < 0 || c->tone > 1) return 0;
    if (pe_kind(c) != PE_CALL_KIND_GAMEPLAY && !(x->tone_mask & (1 << c->tone))) return 0;
    if (c->day_from && (x->day < c->day_from || x->day > (c->day_to ? c->day_to : c->day_from))) return 0;
    if ((c->story_from || c->story_to) && (x->story < c->story_from || x->story > c->story_to)) return 0;
    if (c->rooms) {                                                        /* a room list, even empty: only there */
        for (i = 0; i < c->room_count && c->rooms[i] != x->room; ++i) {}
        if (i == c->room_count) return 0;
    }
    if (c->after && !pe_phone_record_heard(r, c->after)) return 0;
    if (c->until && pe_phone_record_heard(r, c->until)) return 0;
    if (c->once && pe_phone_record_once(r, c->key)) return 0;
    return pe_phone_needs_hold(c->needs, holds);
}

static unsigned pe_weight(const PePhoneCall *c) { return c->weight > 0 ? (unsigned)c->weight : 1u; }

const PePhoneCall *pe_phone_pick(const PePhoneCall *const *calls, int count, const PePhoneContext *x,
                                 const PePhoneRecord *r, PePhoneHolds holds, uint32_t roll) {
    const PePhoneCall *fit[PE_PICK_MAX], *pool[PE_PICK_MAX], *best = NULL;
    unsigned total = 0;
    int n = 0, m = 0, i, pass, kind;
    if (!calls || !x || !r) return NULL;
    for (i = 0; i < count && n < PE_PICK_MAX; ++i) if (calls[i] && pe_phone_fits(calls[i], x, r, holds)) fit[n++] = calls[i];
    /* gameplay calls, then story (set) calls: the highest priority not heard yet; a tie goes to the
     * one read first */
    for (kind = PE_CALL_KIND_GAMEPLAY; kind >= PE_CALL_KIND_STORY && !best; --kind)
        for (i = 0; i < n; ++i)
            if (pe_kind(fit[i]) == kind && !pe_phone_record_heard(r, fit[i]->key) && (!best || fit[i]->priority > best->priority))
                best = fit[i];
    if (best) return best;
    /* the random pool (chatter): not the last five; failing that, not the last one; failing that, any */
    for (pass = 0; pass < 3 && !m; ++pass)
        for (i = 0; i < n; ++i) {
            const int at = pe_phone_record_recent(r, fit[i]->key);
            if (pe_kind(fit[i]) != PE_CALL_KIND_CHATTER || (pass == 0 && at) || (pass == 1 && at == 1)) continue;
            pool[m++] = fit[i];
        }
    for (i = 0; i < m; ++i) total += pe_weight(pool[i]);
    if (!total) return NULL;
    roll %= total;
    for (i = 0; i < m; ++i) {
        if (roll < pe_weight(pool[i])) return pool[i];
        roll -= pe_weight(pool[i]);
    }
    return pool[m - 1];
}
