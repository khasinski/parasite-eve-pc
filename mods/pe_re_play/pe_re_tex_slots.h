/* Who holds which slot of a fixed table of textures. A user keeps a PeReTexRef, never a pointer into the
 * table: once the slot is dropped or the table cleared, every reference to it reads as gone (-1), also
 * after the slot has been given to something else. So clearing the table needs no list of its users, and
 * a user added later can't be left with a stale one. Plain C, no host types: it runs in tests. */
#ifndef PE_RE_TEX_SLOTS_H
#define PE_RE_TEX_SLOTS_H

#include <stdint.h>
#include <string.h>

#define PE_RE_TEX_SLOTS_MAX 64

typedef struct { uint32_t slot, serial; } PeReTexRef;       /* all zero: none */
typedef struct {
    uint32_t serial[PE_RE_TEX_SLOTS_MAX];                   /* 0: the slot is free */
    uint32_t last;                                          /* the last serial given out */
    uint32_t cleared;                                       /* times the table was cleared */
} PeReTexSlots;

/* A free slot of the first `count`, taken. serial 0 when there is none. */
static inline PeReTexRef pe_re_tex_take(PeReTexSlots *t, unsigned count) {
    for (uint32_t i = 0; i < count && i < PE_RE_TEX_SLOTS_MAX; i++) {
        if (t->serial[i]) continue;
        if (!++t->last) ++t->last;
        t->serial[i] = t->last;
        return (PeReTexRef){i, t->last};
    }
    return (PeReTexRef){0, 0};
}

/* The slot `r` holds, -1 once it has been dropped, cleared or given to something else */
static inline int pe_re_tex_slot(const PeReTexSlots *t, PeReTexRef r) {
    return r.serial && r.slot < PE_RE_TEX_SLOTS_MAX && t->serial[r.slot] == r.serial ? (int)r.slot : -1;
}

/* Let go of `r`'s slot. A stale reference does nothing: the slot may be someone else's by now. */
static inline void pe_re_tex_drop(PeReTexSlots *t, PeReTexRef r) {
    const int slot = pe_re_tex_slot(t, r);
    if (slot >= 0) t->serial[slot] = 0;
}

static inline void pe_re_tex_clear(PeReTexSlots *t) {
    memset(t->serial, 0, sizeof t->serial);
    t->cleared++;
}

/* A user whose texture didn't fit keeps pe_re_tex_failure() and doesn't ask again until the table is
 * cleared, which makes room. 0 is "hasn't failed". */
static inline uint32_t pe_re_tex_failure(const PeReTexSlots *t) { return t->cleared + 1u; }
static inline int pe_re_tex_failed(const PeReTexSlots *t, uint32_t failure) { return failure == t->cleared + 1u; }

#endif
