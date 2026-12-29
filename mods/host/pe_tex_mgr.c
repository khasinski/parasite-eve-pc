/* Who has which part of the renderer's extra texture banks (pe_tex_mgr.h). Plain C.
 *
 * Each bank in use has a map of its 1024x512 halfwords, one bit for 16 halfwords of one row (the
 * step a palette can start at), so a place is checked with one AND a row however many textures there
 * are. Textures fill a bank from the upper left, in whole pages unless the request says otherwise;
 * palettes stack from the lower right, so they cost one corner and not a page here and there. */
#include "pe_tex_mgr.h"

#include <stddef.h>
#include <stdlib.h>
#include <string.h>

enum { STEP = 16, SLOTS_FIRST = 32, SLOTS_MAX = 0xFFFF, NAME_MAX_LEN = 48 };

/* The first version's sizes: what any caller has at least. */
#define REQUEST_SIZE_V1 (offsetof(PeTexRequest, cluts) + sizeof(const uint16_t *))
#define PLACEMENT_SIZE_V1 (offsetof(PeTexPlacement, v_offset) + sizeof(uint16_t))
#define STATS_SIZE_V1 (offsetof(PeTexStats, refused) + sizeof(unsigned))

typedef struct { int x, y, w, h; } Rect;

typedef struct {
    int bank;                      /* 0: free */
    uint16_t generation;           /* a released handle's is an earlier one */
    int retired;                   /* no handle finds it; the pixels stay until a sweep */
    uint32_t scope, bpp;
    Rect tex, clut;                /* clut.h 0: no palettes */
    char owner[NAME_MAX_LEN], tag[NAME_MAX_LEN];
} Slot;

typedef struct {
    uint64_t row[PE_TEX_BANK_H];
    int held;
} Bank;

struct PeTexMgr {
    PeTexBackend backend;
    Slot *slot;
    int slots;
    Bank *bank[PE_TEX_BANKS + 1];  /* from 1; NULL: empty */
    unsigned refused;
};

/* ---- a bank's map ---- */

static uint64_t columns(int x, int w) {
    const int first = x / STEP, n = (x + w - 1) / STEP - first + 1;
    return (n >= 64 ? ~UINT64_C(0) : (UINT64_C(1) << n) - 1) << first;
}

static int is_free(const Bank *b, const Rect *r) {
    const uint64_t mask = columns(r->x, r->w);
    if (b)
        for (int y = r->y; y < r->y + r->h; ++y)
            if (b->row[y] & mask) return 0;
    return 1;
}

static void mark(Bank *b, const Rect *r, int used) {
    if (!r->h) return;
    const uint64_t mask = columns(r->x, r->w);
    for (int y = r->y; y < r->y + r->h; ++y) b->row[y] = used ? b->row[y] | mask : b->row[y] & ~mask;
}

static int overlap(const Rect *a, const Rect *b) {
    return a->x < b->x + b->w && b->x < a->x + a->w && a->y < b->y + b->h && b->y < a->y + a->h;
}

/* A place for the palettes clear of `tex` (NULL: anywhere): the lower right corner first, upwards and
 * then to the left, and the lower page row before the upper. */
static int place_palettes(const Bank *b, const Rect *tex, Rect *r) {
    for (int bottom = PE_TEX_BANK_H; bottom > 0; bottom -= PE_TEX_PAGE_H)
        for (r->x = PE_TEX_BANK_W - r->w; r->x >= 0; r->x -= STEP)
            for (r->y = bottom - r->h; r->y >= bottom - PE_TEX_PAGE_H; --r->y)
                if (!(tex && overlap(r, tex)) && is_free(b, r)) return 1;
    return 0;
}

/* A place for a texture and its palettes, whose sizes are set. A texture stays in one page row, and one
 * that starts inside a page stays in that page. */
static int place(const Bank *b, int subpage, Rect *tex, Rect *clut) {
    const int step_x = subpage && tex->w <= PE_TEX_PAGE_W ? STEP : PE_TEX_PAGE_W;
    const int step_y = subpage ? STEP : PE_TEX_PAGE_H;
    if (clut->h && !place_palettes(b, NULL, clut)) return 0;
    for (int top = 0; top < PE_TEX_BANK_H; top += PE_TEX_PAGE_H)
        for (int dy = 0; dy + tex->h <= PE_TEX_PAGE_H; dy += step_y)
            for (tex->x = 0; tex->x + tex->w <= PE_TEX_BANK_W; tex->x += step_x) {
                tex->y = top + dy;
                if (step_x < PE_TEX_PAGE_W && tex->x % PE_TEX_PAGE_W + tex->w > PE_TEX_PAGE_W) continue;
                if (is_free(b, tex) && (!clut->h || place_palettes(b, tex, clut))) return 1;
            }
    return 0;
}

/* ---- textures held ---- */

static PeTexHandle handle_of(const PeTexMgr *m, const Slot *s) {
    return (PeTexHandle)s->generation << 16 | (PeTexHandle)(s - m->slot + 1);
}

static Slot *find(const PeTexMgr *m, PeTexHandle handle) {
    const int i = (int)(handle & 0xFFFFu) - 1;
    Slot *s = m && i >= 0 && i < m->slots ? &m->slot[i] : NULL;
    return s && s->bank && s->generation == handle >> 16 ? s : NULL;
}

static Slot *free_slot(PeTexMgr *m) {
    for (int i = 0; i < m->slots; ++i)
        if (!m->slot[i].bank) return &m->slot[i];
    if (m->slots == SLOTS_MAX) return NULL;
    const int old = m->slots, now = !old ? SLOTS_FIRST : old > SLOTS_MAX / 2 ? SLOTS_MAX : old * 2;
    Slot *grown = realloc(m->slot, (size_t)now * sizeof *grown);
    if (!grown) return NULL;
    memset(grown + old, 0, (size_t)(now - old) * sizeof *grown);
    for (int i = old; i < now; ++i) grown[i].generation = 1;       /* no handle is ever PE_TEX_INVALID */
    m->slot = grown;
    m->slots = now;
    return &m->slot[old];
}

static void drop_if_empty(PeTexMgr *m, int bank) {
    if (m->bank[bank]->held) return;
    free(m->bank[bank]);
    m->bank[bank] = NULL;
    if (m->backend.clear) m->backend.clear(m->backend.user, bank);
}

static void end_handle(Slot *s) {
    if (!++s->generation) s->generation = 1;
}

static void release(PeTexMgr *m, Slot *s) {
    const int bank = s->bank;
    mark(m->bank[bank], &s->tex, 0);
    mark(m->bank[bank], &s->clut, 0);
    --m->bank[bank]->held;
    s->bank = 0;
    s->retired = 0;
    end_handle(s);
    drop_if_empty(m, bank);
}

/* ---- callers' structs, of any version ---- */

/* As much of `from` as the caller has room for; its struct_size stays. */
static void give(void *to, const void *from, size_t ours) {
    uint32_t theirs;
    memcpy(&theirs, to, sizeof theirs);
    memcpy((char *)to + sizeof theirs, (const char *)from + sizeof theirs, (theirs < ours ? theirs : ours) - sizeof theirs);
}

static PeTexPlacement placement_of(const PeTexMgr *m, const Slot *s) {
    const unsigned halfwords_in = (unsigned)s->tex.x % PE_TEX_PAGE_W;
    PeTexPlacement at = {.struct_size = sizeof at, .handle = handle_of(m, s)};
    at.tpage = (uint16_t)((unsigned)s->bank << 9 | s->bpp << 7 | (unsigned)(s->tex.y / PE_TEX_PAGE_H) << 4 |
                          (unsigned)(s->tex.x / PE_TEX_PAGE_W));
    at.clut_base = s->clut.h ? (uint16_t)((unsigned)s->clut.y << 6 | (unsigned)(s->clut.x / STEP)) : 0;
    at.u_offset = (uint16_t)(halfwords_in << (2 - s->bpp));       /* 4, 2 or 1 texels a halfword */
    at.v_offset = (uint16_t)(s->tex.y % PE_TEX_PAGE_H);
    return at;
}

static int bank_count(const PeTexMgr *m) {
    const int n = m->backend.bank_count && m->backend.upload ? m->backend.bank_count(m->backend.user) : 0;
    return n < 0 ? 0 : n > PE_TEX_BANKS ? PE_TEX_BANKS : n;
}

/* ---- the manager ---- */

PeTexMgr *pe_tex_mgr_create(const PeTexBackend *backend) {
    PeTexMgr *m = calloc(1, sizeof *m);
    if (m) m->backend = *backend;
    return m;
}

void pe_tex_mgr_destroy(PeTexMgr *m) {
    if (!m) return;
    pe_tex_mgr_end(m, PE_TEX_SCOPE_SESSION);
    free(m->slot);
    free(m);
}

const char *pe_tex_mgr_fault(const PeTexRequest *req, const PeTexPlacement *out) {
    if (!req) return "no request";
    if (req->struct_size < REQUEST_SIZE_V1) return "the request's struct_size isn't set";
    if (out && out->struct_size < PLACEMENT_SIZE_V1) return "the placement's struct_size isn't set";
    if (!req->owner || !req->owner[0]) return "no owner";
    if (req->scope > PE_TEX_SCOPE_SESSION) return "unknown scope";
    if (req->flags & ~(uint32_t)PE_TEX_FLAG_ALLOW_SUBPAGE) return "unknown flag";
    if (req->bpp > PE_TEX_15BPP) return "unknown depth";
    if (!req->pixels) return "no pixels";
    if (req->tex_w < 1 || req->tex_w > PE_TEX_BANK_W || req->tex_h < 1 || req->tex_h > PE_TEX_PAGE_H)
        return "a texture is 1 to 1024 halfwords wide and 1 to 256 rows high";
    if (req->clut_count < 0 || req->clut_count > PE_TEX_PALETTES_MAX) return "0 to 64 palettes";
    if (req->clut_count && req->bpp == PE_TEX_15BPP) return "a 15-bit texture has no palettes";
    if (req->clut_count && !req->cluts) return "no palette colors";
    return NULL;
}

/* The first bank with a place for a request, or `banks` + 1. */
static int find_bank(const PeTexMgr *m, const PeTexRequest *req, int banks, Rect *tex, Rect *clut) {
    int bank = 1;
    while (bank <= banks && !place(m->bank[bank], (req->flags & PE_TEX_FLAG_ALLOW_SUBPAGE) != 0, tex, clut)) ++bank;
    return bank;
}

PeTexHandle pe_tex_mgr_alloc(PeTexMgr *m, const PeTexRequest *req, PeTexPlacement *out) {
    if (out && out->struct_size >= PLACEMENT_SIZE_V1) give(out, &(PeTexPlacement){0}, sizeof *out);
    if (!m) return PE_TEX_INVALID;
    ++m->refused;                                                  /* taken back at the end */
    if (pe_tex_mgr_fault(req, out)) return PE_TEX_INVALID;

    Rect tex = {0, 0, req->tex_w, req->tex_h};
    Rect clut = {0, 0, req->bpp == PE_TEX_4BPP ? 16 : 256, req->clut_count};
    const int banks = bank_count(m);
    int bank = find_bank(m, req, banks, &tex, &clut);
    if (bank > banks) {
        pe_tex_mgr_sweep(m);
        bank = find_bank(m, req, banks, &tex, &clut);
    }
    Slot *s = free_slot(m);
    if (!s || bank > banks) return PE_TEX_INVALID;
    if (!m->bank[bank] && !(m->bank[bank] = calloc(1, sizeof(Bank)))) return PE_TEX_INVALID;
    if (m->backend.upload(m->backend.user, bank, tex.x, tex.y, tex.w, tex.h, req->pixels) ||
        (clut.h && m->backend.upload(m->backend.user, bank, clut.x, clut.y, clut.w, clut.h, req->cluts))) {
        drop_if_empty(m, bank);                                    /* else: free space, whatever is in it */
        return PE_TEX_INVALID;
    }

    s->bank = bank;
    s->scope = req->scope;
    s->bpp = req->bpp;
    s->tex = tex;
    s->clut = clut;
    strncpy(s->owner, req->owner, sizeof s->owner - 1);
    strncpy(s->tag, req->tag ? req->tag : "", sizeof s->tag - 1);
    mark(m->bank[bank], &tex, 1);
    mark(m->bank[bank], &clut, 1);
    ++m->bank[bank]->held;
    --m->refused;
    const PeTexPlacement at = placement_of(m, s);
    if (out) give(out, &at, sizeof at);
    return at.handle;
}

int pe_tex_mgr_get(const PeTexMgr *m, PeTexHandle handle, PeTexPlacement *out) {
    const Slot *s = find(m, handle);
    if (!s || (out && out->struct_size < PLACEMENT_SIZE_V1)) return -1;
    if (out) {
        const PeTexPlacement at = placement_of(m, s);
        give(out, &at, sizeof at);
    }
    return 0;
}

static PeTexEntry entry_of(const Slot *s) {
    return (PeTexEntry){s->owner, s->tag, s->scope, s->bank, s->tex.w, s->tex.h, s->clut.h};
}

int pe_tex_mgr_entry(const PeTexMgr *m, PeTexHandle handle, PeTexEntry *out) {
    const Slot *s = find(m, handle);
    if (!s) return -1;
    *out = entry_of(s);
    return 0;
}

void pe_tex_mgr_release(PeTexMgr *m, PeTexHandle handle) {
    Slot *s = find(m, handle);
    if (s) release(m, s);
}

void pe_tex_mgr_end(PeTexMgr *m, PeTexScope scope) {
    for (int i = 0; m && i < m->slots; ++i)
        if (m->slot[i].bank && m->slot[i].scope <= (uint32_t)scope) release(m, &m->slot[i]);
}

void pe_tex_mgr_retire(PeTexMgr *m) {
    for (int i = 0; m && i < m->slots; ++i)
        if (m->slot[i].bank && !m->slot[i].retired) {
            m->slot[i].retired = 1;
            end_handle(&m->slot[i]);
        }
}

void pe_tex_mgr_sweep(PeTexMgr *m) {
    for (int i = 0; m && i < m->slots; ++i)
        if (m->slot[i].bank && m->slot[i].retired) release(m, &m->slot[i]);
}

void pe_tex_mgr_stats(const PeTexMgr *m, PeTexStats *out) {
    PeTexStats st = {.struct_size = sizeof st};
    if (!out || out->struct_size < STATS_SIZE_V1) return;
    if (m) {
        st.banks = bank_count(m);
        st.refused = m->refused;
        for (int b = 1; b <= PE_TEX_BANKS; ++b)
            if (m->bank[b]) ++st.banks_used;
        for (int i = 0; i < m->slots; ++i)
            if (m->slot[i].bank && !m->slot[i].retired) ++st.held;
    }
    give(out, &st, sizeof st);
}

void pe_tex_mgr_each(const PeTexMgr *m, void (*visit)(const PeTexEntry *entry, void *user), void *user) {
    for (int i = 0; m && i < m->slots; ++i) {
        const Slot *s = &m->slot[i];
        if (!s->bank || s->retired) continue;
        const PeTexEntry entry = entry_of(s);
        visit(&entry, user);
    }
}
