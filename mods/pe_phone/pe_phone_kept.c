/* The companion record "pe_phone/kept": tagged entries for what the v1 heard record can't hold
 * (the design's section 8). Pure: the record itself lives in pe_phone_service.c. */
#include <string.h>

#include "pe_phone_core.h"

#define PE_KEPT_VERSION 1

void pe_phone_kept_clear(PePhoneKept *k) {
    memset(k, 0, sizeof *k);
    k->magic[0] = 'P';
    k->magic[1] = 'K';
    k->version = PE_KEPT_VERSION;
}

static int pe_empty(const PePhoneKept *k) {
    static const PePhoneKept zero;
    return !memcmp(k, &zero, sizeof zero);
}

int pe_phone_kept_valid(const PePhoneKept *k) {
    if (!k) return 0;
    if (pe_empty(k)) return 1;
    return k->magic[0] == 'P' && k->magic[1] == 'K' && k->version >= 1 && k->count <= PE_KEPT_ENTRIES;
}

int pe_phone_kept_find(const PePhoneKept *k, int type, uint32_t key) {
    int i;
    for (i = 0; k && i < k->count && i < PE_KEPT_ENTRIES; ++i)
        if (k->entry[i].type == type && k->entry[i].key == key) return i;
    return -1;
}

static void pe_remove(PePhoneKept *k, int at) {
    if (at < 0 || at >= k->count) return;
    memmove(&k->entry[at], &k->entry[at + 1], (size_t)(k->count - at - 1) * sizeof k->entry[0]);
    --k->count;
    memset(&k->entry[k->count], 0, sizeof k->entry[0]);
}

/* How readily an entry type gives up its place when the record is full: lower goes first. */
static int pe_rank(int type) {
    switch (type) {
    case PE_KEPT_LOG_ENTRY: return 0;
    case PE_KEPT_POOL:      return 1;
    case PE_KEPT_GROUP:     return 2;
    case PE_KEPT_MESSAGE:   return 4;
    case PE_KEPT_FINISHED:
    case PE_KEPT_ACTIONS:   return 5;
    default:                return 3;      /* a newer build's: kept before counters, after ours */
    }
}

/* The entry to drop to make room: the lowest rank; among logs the oldest, else the first. */
static int pe_victim(const PePhoneKept *k) {
    int i, best = -1;
    for (i = 0; i < k->count; ++i) {
        const PePhoneKeptEntry *e = &k->entry[i];
        if (e->type == PE_KEPT_ACTIONS) continue; /* never replay a granted reward */
        if (best < 0 || pe_rank(e->type) < pe_rank(k->entry[best].type)) best = i;
        else if (e->type == PE_KEPT_LOG_ENTRY && k->entry[best].type == PE_KEPT_LOG_ENTRY &&
                 (uint16_t)(e->b - k->entry[best].b) > 0x8000u) best = i;          /* older, across wraps */
    }
    return best;
}

int pe_phone_kept_put(PePhoneKept *k, int type, uint32_t key, uint8_t a, uint16_t b) {
    int at;
    if (!k || type <= PE_KEPT_FREE || type > 255) return -1;
    if (pe_empty(k)) pe_phone_kept_clear(k);
    if (k->count > PE_KEPT_ENTRIES) k->count = PE_KEPT_ENTRIES;
    at = pe_phone_kept_find(k, type, key);
    if (at < 0) {
        if (k->count >= PE_KEPT_ENTRIES) {
            const int v = pe_victim(k);
            if (v < 0 || pe_rank(k->entry[v].type) > pe_rank(type)) return -1;   /* everything kept matters more */
            pe_remove(k, v);
        }
        at = k->count++;
    }
    k->entry[at].type = (uint8_t)type;
    k->entry[at].key = key;
    k->entry[at].a = a;
    k->entry[at].b = b;
    return at;
}

void pe_phone_kept_drop(PePhoneKept *k, int type, uint32_t key) { pe_remove(k, pe_phone_kept_find(k, type, key)); }

void pe_phone_kept_drop_type(PePhoneKept *k, int type) {
    int i;
    for (i = k ? k->count - 1 : -1; i >= 0; --i) if (k->entry[i].type == type) pe_remove(k, i);
}

void pe_phone_kept_log(PePhoneKept *k, uint32_t key) {
    int i, logs = 0, oldest;
    if (!k) return;
    if (pe_empty(k)) pe_phone_kept_clear(k);
    pe_phone_kept_drop(k, PE_KEPT_LOG_ENTRY, key);                     /* heard again: to the front */
    if (pe_phone_kept_put(k, PE_KEPT_LOG_ENTRY, key, 0, ++k->log_serial) < 0) return;
    for (;;) {
        logs = 0;
        oldest = -1;
        for (i = 0; i < k->count; ++i) {
            if (k->entry[i].type != PE_KEPT_LOG_ENTRY) continue;
            ++logs;
            if (oldest < 0 || (uint16_t)(k->entry[i].b - k->entry[oldest].b) > 0x8000u) oldest = i;
        }
        if (logs <= PE_KEPT_LOG) break;
        pe_remove(k, oldest);
    }
}

int pe_phone_kept_log_list(const PePhoneKept *k, uint32_t *keys, int cap) {
    int i, j, n = 0;
    uint16_t order[PE_KEPT_LOG];
    for (i = 0; k && i < k->count; ++i) {
        const PePhoneKeptEntry *e = &k->entry[i];
        if (e->type != PE_KEPT_LOG_ENTRY || n >= cap || n >= PE_KEPT_LOG) continue;
        /* insertion by age, newest first (serials compared across a wrap) */
        for (j = n; j > 0 && (uint16_t)(k->log_serial - order[j - 1]) > (uint16_t)(k->log_serial - e->b); --j) {
            order[j] = order[j - 1];
            keys[j] = keys[j - 1];
        }
        order[j] = e->b;
        keys[j] = e->key;
        ++n;
    }
    return n;
}

/* ---- pool counters ---- */

static int pe_cap(int v, int most) { return v < 0 ? 0 : v > most ? most : v; }

void pe_phone_kept_pool_save(PePhoneKept *k, uint32_t key, const PePhonePoolCount *c) {
    uint16_t b;
    if (!c->ever && !c->total) { if (k) pe_phone_kept_drop(k, PE_KEPT_POOL, key); return; }
    b = (uint16_t)(pe_cap(c->day_count, 15) | pe_cap(c->since, 63) << 4 | pe_cap(c->total, 63) << 10);
    (void)pe_phone_kept_put(k, PE_KEPT_POOL, key, (uint8_t)pe_cap(c->day, 255), b);
}

int pe_phone_kept_pool_load(const PePhoneKept *k, uint32_t key, PePhonePoolCount *c) {
    const int at = pe_phone_kept_find(k, PE_KEPT_POOL, key);
    const PePhoneKeptEntry *e;
    if (at < 0) return 0;
    e = &k->entry[at];
    c->day = e->a;
    c->day_count = e->b & 15;
    c->since = (e->b >> 4) & 63;
    c->total = (e->b >> 10) & 63;
    c->ever = 1;
    return 1;
}
