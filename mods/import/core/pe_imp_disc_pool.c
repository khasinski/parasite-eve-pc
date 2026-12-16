/* Per-thread LRU pool of open PeImpDisc* handles (pe_imp_disc_pool.h). */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

#include "pe_imp_disc_pool.h"

enum { PE_IMP_DISC_POOL_MAX = 8 };

typedef struct {
    char path[PE_IMP_PATH_MAX];
    PeImpDisc *disc;
    long long size, mtime;
    unsigned generation;
    uint64_t tick;
} PoolSlot;

static _Thread_local PoolSlot s_pool[PE_IMP_DISC_POOL_MAX];
static _Thread_local uint64_t s_pool_tick;

static void slot_clear(PoolSlot *s) {
    if (s->disc) pe_imp_disc_close(s->disc);
    memset(s, 0, sizeof *s);
}

PeImpDisc *pe_imp_disc_pool_get(const char *path, unsigned generation, char *why, size_t n) {
    struct stat st;
    int found_stat;
    long long size, mtime;
    int i, empty = -1, lru = 0;

    if (!path || !*path) {
        if (why && n) snprintf(why, n, "empty disc path");
        return NULL;
    }
    found_stat = stat(path, &st) == 0;
    size = found_stat ? (long long)st.st_size : -1;
    mtime = found_stat ? (long long)st.st_mtime : -1;

    for (i = 0; i < PE_IMP_DISC_POOL_MAX; i++) {
        if (s_pool[i].disc && strcmp(s_pool[i].path, path) == 0) {
            if (found_stat && s_pool[i].size == size && s_pool[i].mtime == mtime &&
                s_pool[i].generation == generation) {
                s_pool[i].tick = ++s_pool_tick;
                return s_pool[i].disc;
            }
            slot_clear(&s_pool[i]);
            empty = i;
            break;
        }
        if (!s_pool[i].disc && empty < 0) empty = i;
        if (s_pool[i].disc && (!s_pool[lru].disc || s_pool[i].tick < s_pool[lru].tick)) lru = i;
    }

    PeImpDisc *d = pe_imp_disc_open(path, why, n);
    if (!d) return NULL;

    int slot = empty >= 0 ? empty : lru;
    if (s_pool[slot].disc) slot_clear(&s_pool[slot]);
    snprintf(s_pool[slot].path, sizeof s_pool[slot].path, "%s", path);
    s_pool[slot].disc = d;
    s_pool[slot].size = size;
    s_pool[slot].mtime = mtime;
    s_pool[slot].generation = generation;
    s_pool[slot].tick = ++s_pool_tick;
    return d;
}

void pe_imp_disc_pool_release(void) {
    for (int i = 0; i < PE_IMP_DISC_POOL_MAX; i++) slot_clear(&s_pool[i]);
}

int pe_imp_disc_pool_count(void) {
    int n = 0;
    for (int i = 0; i < PE_IMP_DISC_POOL_MAX; i++)
        if (s_pool[i].disc) n++;
    return n;
}
