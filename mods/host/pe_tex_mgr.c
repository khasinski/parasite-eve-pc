/* Shared texture memory manager. See pe_tex_mgr.h and pe_tex_types.h.
 * Host-neutral (docs/CROSS_GAME_HOSTING.md, layer 1): no engine headers, globals or game names.
 *
 * Scalability & modularity internals:
 *   - Opaque PeTexMgr with dynamically growable slot and reservation tables (no fixed 128/256 cap).
 *   - Per-bank exact 64-bit-per-row occupancy bitgrid (uint64_t[512] = 4 KB per active bank,
 *     1 bit per 16-halfword column = 64 columns = 1024 halfwords). Collision tests run in O(h)
 *     single-instruction bitwise ANDs regardless of allocation or reservation count.
 *   - Extra banks (1..N) preferred for 3D models; bank-0 fallback with optional host cost scoring
 *     (backend.bank0_cost), automatic VRAM save/restore, suspend/resume, and upload rollback.
 *   - Opt-in priority-respecting eviction (PE_TEX_FLAG_EVICTABLE + on_evict callback) and atomic
 *     multi-request batch allocation (pe_tex_mgr_alloc_batch). */
#include "pe_tex_mgr.h"

#include <limits.h>
#include <stdlib.h>
#include <string.h>

enum {
    DEFAULT_MAX_ALLOCS = 4096,
    ABSOLUTE_MAX_ALLOCS = 65535,
    DEFAULT_MAX_RESERVED = 4096,
    INITIAL_SLOT_CAP = 32,
    INITIAL_RESERVED_CAP = 32,
    MAX_CLUT_ROWS = 64,
    MAX_BANKS_CAP = 32
};

typedef struct PeTexRect {
    int x, y, w, h;
} PeTexRect;

typedef struct PeTexSlot {
    int used;
    uint16_t generation;
    uint64_t seq;            /* monotonic allocation order for LRU/oldest-first eviction */
    char owner[PE_TEX_OWNER_MAX];
    char tag[PE_TEX_TAG_MAX];
    uint32_t kind, scope, flags, bpp, abr, priority;
    int bank;                /* 0 = normal VRAM fallback, 1..N = extra texture bank */
    PeTexRect tex;
    PeTexRect clut;          /* clut.h == 0 when no CLUT */
    uint16_t tpage;
    uint16_t clut_base;
    uint16_t u_offset, v_offset;
    PeTexEvictFn on_evict;
    void *evict_user;
    /* Retained only for bank-0 fallback allocations so release/suspend/resume/graphics-reset
     * restore original game VRAM and re-upload mod art cleanly. */
    uint16_t *saved_tex, *saved_clut;
    uint16_t *tex_copy, *clut_copy;
} PeTexSlot;

typedef struct PeTexReservedEntry {
    PeTexRect rect;
    int dynamic;
} PeTexReservedEntry;

/* Exact 16-halfword-column occupancy grid for one 1024x512 bank (64 columns x 512 rows = 4 KB). */
typedef struct PeTexBankGrid {
    uint64_t rows[PE_TEX_VRAM_H];
    int active_allocs;
} PeTexBankGrid;

struct PeTexMgr {
    PeTexBackend backend;
    int max_allocs;
    int max_reserved;
    int max_extra_banks;
    int fallback_suspended;
    uint64_t next_seq;
    uint64_t batch_pin_seq;  /* non-zero during alloc_batch: never evict entries from same batch */
    unsigned alloc_failures;
    unsigned evictions;

    PeTexSlot *slots;
    int slot_cap;

    PeTexReservedEntry *reserved;
    int reserved_count;
    int reserved_cap;

    /* Lazily allocated occupancy bitgrids: [0] = bank 0 (includes reserved + bank-0 allocs),
     * [1..max_extra_banks] = extra banks. */
    PeTexBankGrid *grids[MAX_BANKS_CAP + 1];
    int bank0_grid_dirty;
};

/* ---- helpers ---- */

static int rect_valid(int x, int y, int w, int h) {
    return x >= 0 && y >= 0 && w > 0 && h > 0 &&
           x <= PE_TEX_VRAM_W - w && y <= PE_TEX_VRAM_H - h;
}

static int rect_contains(const PeTexRect *outer, const PeTexRect *inner) {
    return outer->x <= inner->x && outer->y <= inner->y &&
           outer->x + outer->w >= inner->x + inner->w &&
           outer->y + outer->h >= inner->y + inner->h;
}

static uint64_t span_mask(int x, int w) {
    const unsigned c0 = (unsigned)(x >> 4);
    const unsigned c1 = (unsigned)((x + w - 1) >> 4);
    const unsigned bits = c1 - c0 + 1u;
    if (bits >= 64u) return ~UINT64_C(0);
    return ((UINT64_C(1) << bits) - 1u) << c0;
}

static PeTexBankGrid *ensure_grid(PeTexMgr *m, int bank) {
    if (bank < 0 || bank > MAX_BANKS_CAP) return NULL;
    if (!m->grids[bank]) {
        m->grids[bank] = calloc(1, sizeof(PeTexBankGrid));
    }
    return m->grids[bank];
}

static void grid_mark_rect(PeTexBankGrid *g, const PeTexRect *r) {
    if (!g || r->w <= 0 || r->h <= 0) return;
    const uint64_t mask = span_mask(r->x, r->w);
    for (int y = r->y; y < r->y + r->h; ++y) g->rows[y] |= mask;
}

static int grid_rect_free(const PeTexBankGrid *g, const PeTexRect *r, const PeTexRect *avoid) {
    if (!rect_valid(r->x, r->y, r->w, r->h)) return 0;
    if (avoid && avoid->w > 0 && avoid->h > 0 &&
        r->x < avoid->x + avoid->w && avoid->x < r->x + r->w &&
        r->y < avoid->y + avoid->h && avoid->y < r->y + r->h)
        return 0;
    if (!g) return 1;
    const uint64_t mask = span_mask(r->x, r->w);
    for (int y = r->y; y < r->y + r->h; ++y)
        if (g->rows[y] & mask) return 0;
    return 1;
}

static void rebuild_bank_grid(PeTexMgr *m, int bank) {
    PeTexBankGrid *g = m->grids[bank];
    if (!g) {
        if (bank == 0 && m->reserved_count > 0) g = ensure_grid(m, 0);
        if (!g) return;
    }
    memset(g->rows, 0, sizeof g->rows);
    g->active_allocs = 0;
    if (bank == 0) {
        for (int i = 0; i < m->reserved_count; ++i)
            grid_mark_rect(g, &m->reserved[i].rect);
        m->bank0_grid_dirty = 0;
    }
    for (int i = 0; i < m->slot_cap; ++i) {
        const PeTexSlot *s = &m->slots[i];
        if (!s->used || s->bank != bank) continue;
        grid_mark_rect(g, &s->tex);
        if (s->clut.h > 0) grid_mark_rect(g, &s->clut);
        g->active_allocs++;
    }
    if (bank > 0 && g->active_allocs == 0) {
        free(g);
        m->grids[bank] = NULL;
    }
}

static PeTexHandle make_handle(int index, uint16_t gen) {
    return ((uint32_t)gen << 16) | (uint32_t)(index + 1);
}

static PeTexSlot *lookup_slot(PeTexMgr *m, PeTexHandle h) {
    if (!m || h == PE_TEX_INVALID) return NULL;
    const unsigned idx = (unsigned)(h & 0xFFFFu);
    const uint16_t gen = (uint16_t)(h >> 16);
    if (idx == 0 || (int)idx > m->slot_cap) return NULL;
    PeTexSlot *s = &m->slots[idx - 1];
    if (!s->used || s->generation != gen) return NULL;
    return s;
}

static const PeTexSlot *lookup_slot_const(const PeTexMgr *m, PeTexHandle h) {
    return lookup_slot((PeTexMgr *)m, h);
}

static int grow_slots(PeTexMgr *m) {
    if (m->slot_cap >= m->max_allocs) return 0;
    int next = m->slot_cap ? m->slot_cap * 2 : INITIAL_SLOT_CAP;
    if (next > m->max_allocs) next = m->max_allocs;
    PeTexSlot *arr = realloc(m->slots, (size_t)next * sizeof(PeTexSlot));
    if (!arr) return 0;
    memset(arr + m->slot_cap, 0, (size_t)(next - m->slot_cap) * sizeof(PeTexSlot));
    for (int i = m->slot_cap; i < next; ++i) arr[i].generation = 1;
    m->slots = arr;
    m->slot_cap = next;
    return 1;
}

static int grow_reserved(PeTexMgr *m) {
    if (m->reserved_cap >= m->max_reserved) return 0;
    int next = m->reserved_cap ? m->reserved_cap * 2 : INITIAL_RESERVED_CAP;
    if (next > m->max_reserved) next = m->max_reserved;
    PeTexReservedEntry *arr = realloc(m->reserved, (size_t)next * sizeof(PeTexReservedEntry));
    if (!arr) return 0;
    m->reserved = arr;
    m->reserved_cap = next;
    return 1;
}

static int get_extra_bank_count(const PeTexMgr *m) {
    if (!m || !m->backend.extra_bank_count || !m->backend.upload_extra) return 0;
    int n = m->backend.extra_bank_count(m->backend.user);
    if (n < 0) return 0;
    if (n > m->max_extra_banks) n = m->max_extra_banks;
    return n;
}

static void fill_placement(const PeTexSlot *s, int index, PeTexPlacement *out) {
    if (!out) return;
    const uint32_t sz = out->struct_size;
    memset(out, 0, sizeof *out);
    out->struct_size = sz ? sz : (uint32_t)sizeof(PeTexPlacement);
    out->handle = make_handle(index, s->generation);
    out->tpage = s->tpage;
    out->clut_base = s->clut_base;
    out->u_offset = s->u_offset;
    out->v_offset = s->v_offset;
    out->in_extra_bank = (uint8_t)(s->bank > 0 ? 1 : 0);
    out->clut_count = (uint8_t)s->clut.h;
}

/* ---- 2D placement engine (O(h) per candidate using per-bank 64-bit bitgrids) ---- */

static int find_clut_rect(PeTexMgr *m, int bank, int clut_w, int clut_h,
                          const PeTexRect *tex_rect, PeTexRect *out) {
    if (bank == 0 && m->bank0_grid_dirty) rebuild_bank_grid(m, 0);
    const PeTexBankGrid *g = m->grids[bank];
    const int use_cost = (bank == 0 && m->backend.bank0_cost != NULL);
    int64_t best_cost = INT64_MAX;
    int found = 0;

    if (bank > 0) {
        /* Extra banks: stack the palettes in one corner, the lower right, a column at a time and upwards,
         * the lower page row before the upper. Textures fill from the upper left in whole pages, so a
         * palette out on its own would cost one a page. */
        for (int bottom = PE_TEX_VRAM_H; bottom > 0; bottom -= 256)
            for (int x = PE_TEX_VRAM_W - clut_w; x >= 0; x -= 16)
                for (int y = bottom - clut_h; y >= bottom - 256; --y) {
                    PeTexRect cand = {x, y, clut_w, clut_h};
                    if (!grid_rect_free(g, &cand, tex_rect)) continue;
                    *out = cand;
                    return 1;
                }
        return 0;
    }

    /* Search bottom-up so CLUT strips stay away from page-aligned textures anchored at y=0/256. */
    const int x_step = clut_w >= 256 ? 64 : 16;
    for (int y = PE_TEX_VRAM_H - clut_h; y >= 0; --y) {
        for (int x = 0; x <= PE_TEX_VRAM_W - clut_w; x += x_step) {
            PeTexRect cand = {x, y, clut_w, clut_h};
            if (!grid_rect_free(g, &cand, tex_rect)) continue;
            if (!use_cost) {
                *out = cand;
                return 1;
            }
            const int64_t c = m->backend.bank0_cost(m->backend.user, x, y, clut_w, clut_h);
            if (!found || c < best_cost) {
                best_cost = c;
                *out = cand;
                found = 1;
                if (c == 0) return 1;
            }
        }
    }
    if (!found && x_step > 16) {
        for (int y = PE_TEX_VRAM_H - clut_h; y >= 0; --y) {
            for (int x = 0; x <= PE_TEX_VRAM_W - clut_w; x += 16) {
                if ((x % x_step) == 0) continue;
                PeTexRect cand = {x, y, clut_w, clut_h};
                if (!grid_rect_free(g, &cand, tex_rect)) continue;
                if (!use_cost) {
                    *out = cand;
                    return 1;
                }
                const int64_t c = m->backend.bank0_cost(m->backend.user, x, y, clut_w, clut_h);
                if (!found || c < best_cost) {
                    best_cost = c;
                    *out = cand;
                    found = 1;
                    if (c == 0) return 1;
                }
            }
        }
    }
    return found;
}

static int find_in_bank(PeTexMgr *m, int bank, int tex_w, int tex_h,
                        int clut_w, int clut_h, uint32_t flags,
                        PeTexRect *out_tex, PeTexRect *out_clut) {
    if (bank == 0 && m->bank0_grid_dirty) rebuild_bank_grid(m, 0);
    const PeTexBankGrid *g = m->grids[bank];
    const int allow_sub = (flags & PE_TEX_FLAG_ALLOW_SUBPAGE) != 0;
    const int y_step = allow_sub ? 16 : 256;
    const int x_step = (allow_sub && tex_w <= 64) ? 16 : 64;
    const int use_cost = (bank == 0 && m->backend.bank0_cost != NULL);
    int64_t best_cost = INT64_MAX;
    int found = 0;

    for (int half = 0; half < 2; ++half) {
        const int y_base = half * 256;
        for (int dy = 0; dy + tex_h <= 256; dy += y_step) {
            const int y = y_base + dy;
            for (int x = 0; x <= PE_TEX_VRAM_W - tex_w; x += x_step) {
                if (x_step < 64 && ((x & 63) + tex_w > 64)) continue;
                PeTexRect tex_cand = {x, y, tex_w, tex_h};
                if (!grid_rect_free(g, &tex_cand, NULL)) continue;
                PeTexRect clut_cand = {0, 0, 0, 0};
                if (clut_h > 0 && !find_clut_rect(m, bank, clut_w, clut_h, &tex_cand, &clut_cand))
                    continue;
                if (!use_cost) {
                    *out_tex = tex_cand;
                    *out_clut = clut_cand;
                    return 1;
                }
                int64_t c = m->backend.bank0_cost(m->backend.user, x, y, tex_w, tex_h);
                if (clut_h > 0)
                    c += m->backend.bank0_cost(m->backend.user, clut_cand.x, clut_cand.y,
                                               clut_cand.w, clut_cand.h);
                if (!found || c < best_cost) {
                    best_cost = c;
                    *out_tex = tex_cand;
                    *out_clut = clut_cand;
                    found = 1;
                    if (c == 0) return 1;
                }
            }
        }
    }
    return found;
}

static uint16_t encode_tpage(uint32_t bpp, uint32_t abr, int bank, int x, int y) {
    const unsigned px = (unsigned)(x >> 6) & 0x0Fu;
    const unsigned py = (unsigned)((y >= 256) ? 1u : 0u);
    const unsigned base = ((bpp & 3u) << 7) | ((abr & 3u) << 5) | (py << 4) | px;
    return (uint16_t)(base | (bank > 0 ? PE_TEX_TPAGE_BANK(bank) : 0u));
}

static uint16_t encode_clut(int cx, int cy) {
    return (uint16_t)((((unsigned)cy & 0x1FFu) << 6) | (((unsigned)cx >> 4) & 0x3Fu));
}

static uint16_t compute_u_offset(uint32_t bpp, int x) {
    const unsigned sub_words = (unsigned)(x & 63);
    const unsigned shift = bpp == PE_TEX_4BPP ? 2u : (bpp == PE_TEX_8BPP ? 1u : 0u);
    return (uint16_t)(sub_words << shift);
}

static void free_slot_buffers(PeTexSlot *s) {
    free(s->saved_tex);
    free(s->saved_clut);
    free(s->tex_copy);
    free(s->clut_copy);
    s->saved_tex = NULL;
    s->saved_clut = NULL;
    s->tex_copy = NULL;
    s->clut_copy = NULL;
}

static void restore_fallback_slot(PeTexMgr *m, const PeTexSlot *s) {
    if (s->bank != 0 || m->fallback_suspended || !m->backend.upload_vram) return;
    if (s->saved_clut && s->clut.h > 0)
        m->backend.upload_vram(m->backend.user, s->clut.x, s->clut.y, s->clut.w, s->clut.h, s->saved_clut);
    if (s->saved_tex)
        m->backend.upload_vram(m->backend.user, s->tex.x, s->tex.y, s->tex.w, s->tex.h, s->saved_tex);
}

static void release_slot(PeTexMgr *m, int idx, int notify, PeTexEvictReason reason) {
    PeTexSlot *s = &m->slots[idx];
    if (!s->used) return;
    const PeTexHandle handle = make_handle(idx, s->generation);
    const PeTexEvictFn cb = notify ? s->on_evict : NULL;
    void *cb_user = s->evict_user;
    const int bank = s->bank;

    if (bank == 0) restore_fallback_slot(m, s);
    free_slot_buffers(s);
    s->used = 0;
    s->owner[0] = '\0';
    s->tag[0] = '\0';
    s->bank = 0;
    s->tex = (PeTexRect){0, 0, 0, 0};
    s->clut = (PeTexRect){0, 0, 0, 0};
    s->on_evict = NULL;
    s->evict_user = NULL;
    s->generation = (uint16_t)(s->generation + 1u);
    if (s->generation == 0) s->generation = 1;

    rebuild_bank_grid(m, bank);
    if (bank > 0 && !m->grids[bank] && m->backend.clear_extra_bank)
        m->backend.clear_extra_bank(m->backend.user, bank);

    if (cb) cb(handle, reason, cb_user);
}

/* Reclaim the oldest opt-in EVICTABLE allocation whose priority <= requester's priority in the
 * allowed bank range (extra banks for EXTRA_ONLY, bank 0 for sprites, any eligible bank otherwise).
 * Returns 1 if an allocation was evicted, 0 if no eligible victim exists. */
static int evict_one_victim(PeTexMgr *m, uint32_t kind, uint32_t flags, uint32_t req_priority) {
    int best = -1;
    uint32_t best_pri = UINT32_MAX;
    uint64_t best_seq = UINT64_MAX;
    const int allow_extra = (kind == PE_TEX_KIND_MODEL);
    const int allow_bank0 = !(flags & PE_TEX_FLAG_EXTRA_ONLY);

    for (int i = 0; i < m->slot_cap; ++i) {
        const PeTexSlot *s = &m->slots[i];
        if (!s->used || !(s->flags & PE_TEX_FLAG_EVICTABLE)) continue;
        if (m->batch_pin_seq && s->seq >= m->batch_pin_seq) continue;
        if (s->priority > req_priority) continue;
        if (s->bank > 0 && !allow_extra) continue;
        if (s->bank == 0 && !allow_bank0) continue;
        if (s->priority < best_pri || (s->priority == best_pri && s->seq < best_seq)) {
            best = i;
            best_pri = s->priority;
            best_seq = s->seq;
        }
    }
    if (best < 0) return 0;
    m->evictions++;
    release_slot(m, best, 1, PE_TEX_EVICT_PRESSURE);
    return 1;
}

static int try_place(PeTexMgr *m, const PeTexRequest *req, int clut_w,
                     int *out_bank, PeTexRect *out_tex, PeTexRect *out_clut) {
    /* Policy: extra pages are the first choice for 3D models. */
    if (req->kind == PE_TEX_KIND_MODEL) {
        const int extra_banks = get_extra_bank_count(m);
        for (int b = 1; b <= extra_banks; ++b) {
            if (find_in_bank(m, b, req->tex_w, req->tex_h, clut_w, req->clut_count,
                             req->flags, out_tex, out_clut)) {
                *out_bank = b;
                return 1;
            }
        }
    }
    /* Fallback: free space in bank-0 normal VRAM (unless EXTRA_ONLY or no VRAM backend). */
    if (!(req->flags & PE_TEX_FLAG_EXTRA_ONLY) && m->backend.save_vram && m->backend.upload_vram) {
        if (find_in_bank(m, 0, req->tex_w, req->tex_h, clut_w, req->clut_count,
                         req->flags, out_tex, out_clut)) {
            *out_bank = 0;
            return 1;
        }
    }
    return 0;
}

/* Normalize an incoming PeTexRequest honoring struct_size for forward/backward ABI compatibility. */
static void normalize_request(const PeTexRequest *src, PeTexRequest *dst) {
    memset(dst, 0, sizeof *dst);
    if (!src) return;
    size_t copy_n = src->struct_size;
    if (copy_n == 0 || copy_n > sizeof *dst) copy_n = sizeof *dst;
    memcpy(dst, src, copy_n);
    if (copy_n <= offsetof(PeTexRequest, priority)) dst->priority = PE_TEX_PRI_NORMAL;
}

/* ---- public lifecycle & host API ---- */

PeTexMgr *pe_tex_mgr_create(const PeTexBackend *backend, const PeTexConfig *config) {
    PeTexMgr *m = calloc(1, sizeof *m);
    if (!m) return NULL;
    if (backend) {
        size_t n = backend->struct_size;
        if (n == 0 || n > sizeof m->backend) n = sizeof m->backend;
        memcpy(&m->backend, backend, n);
    }
    m->max_allocs = DEFAULT_MAX_ALLOCS;
    m->max_reserved = DEFAULT_MAX_RESERVED;
    m->max_extra_banks = PE_TEX_MAX_EXTRA_BANKS;
    if (config) {
        PeTexConfig cfg;
        memset(&cfg, 0, sizeof cfg);
        size_t n = config->struct_size;
        if (n == 0 || n > sizeof cfg) n = sizeof cfg;
        memcpy(&cfg, config, n);
        if (cfg.max_allocs > 0)
            m->max_allocs = cfg.max_allocs > ABSOLUTE_MAX_ALLOCS ? ABSOLUTE_MAX_ALLOCS : cfg.max_allocs;
        if (cfg.max_reserved > 0) m->max_reserved = cfg.max_reserved;
        if (cfg.max_extra_banks > 0)
            m->max_extra_banks = cfg.max_extra_banks > MAX_BANKS_CAP ? MAX_BANKS_CAP : cfg.max_extra_banks;
    }
    return m;
}

void pe_tex_mgr_destroy(PeTexMgr *m) {
    if (!m) return;
    for (int i = m->slot_cap - 1; i >= 0; --i)
        if (m->slots[i].used) release_slot(m, i, 1, PE_TEX_EVICT_SHUTDOWN);
    for (int b = 0; b <= MAX_BANKS_CAP; ++b) {
        free(m->grids[b]);
        m->grids[b] = NULL;
    }
    free(m->slots);
    free(m->reserved);
    free(m);
}

void pe_tex_mgr_clear_reserved(PeTexMgr *m, int dynamic_only) {
    if (!m) return;
    if (!dynamic_only) {
        m->reserved_count = 0;
        m->bank0_grid_dirty = 1;
        return;
    }
    int out = 0;
    for (int i = 0; i < m->reserved_count; ++i)
        if (!m->reserved[i].dynamic) m->reserved[out++] = m->reserved[i];
    if (out != m->reserved_count) {
        m->reserved_count = out;
        m->bank0_grid_dirty = 1;
    }
}

int pe_tex_mgr_reserve(PeTexMgr *m, int x, int y, int w, int h, int dynamic) {
    if (!m || w <= 0 || h <= 0) return -1;
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x >= PE_TEX_VRAM_W || y >= PE_TEX_VRAM_H) return 0;
    if (x + w > PE_TEX_VRAM_W) w = PE_TEX_VRAM_W - x;
    if (y + h > PE_TEX_VRAM_H) h = PE_TEX_VRAM_H - y;
    if (w <= 0 || h <= 0) return 0;

    const PeTexRect r = {x, y, w, h};
    const int dyn = dynamic ? 1 : 0;
    /* Deduplicate and subsume: skip if already covered by an existing same-or-stronger rect. */
    for (int i = 0; i < m->reserved_count; ++i) {
        if (!m->reserved[i].dynamic && rect_contains(&m->reserved[i].rect, &r))
            return 0;
        if (dyn && rect_contains(&m->reserved[i].rect, &r))
            return 0;
        if (m->reserved[i].rect.x == r.x && m->reserved[i].rect.y == r.y &&
            m->reserved[i].rect.w == r.w && m->reserved[i].rect.h == r.h) {
            if (!dyn) m->reserved[i].dynamic = 0;
            return 0;
        }
    }
    if (m->reserved_count >= m->reserved_cap && !grow_reserved(m)) return -1;
    m->reserved[m->reserved_count].rect = r;
    m->reserved[m->reserved_count].dynamic = dyn;
    m->reserved_count++;
    PeTexBankGrid *g0 = ensure_grid(m, 0);
    if (g0 && !m->bank0_grid_dirty) grid_mark_rect(g0, &r);
    else m->bank0_grid_dirty = 1;
    return 0;
}

PeTexHandle pe_tex_mgr_alloc(PeTexMgr *m, const PeTexRequest *raw_req, PeTexPlacement *out) {
    if (out) {
        const uint32_t sz = out->struct_size;
        memset(out, 0, sizeof *out);
        out->struct_size = sz;
    }
    if (!m || !raw_req) {
        if (m) m->alloc_failures++;
        return PE_TEX_INVALID;
    }

    PeTexRequest req;
    normalize_request(raw_req, &req);

    if (!req.owner || !req.owner[0] || !req.pixels ||
        req.bpp > PE_TEX_15BPP || req.abr > 3u ||
        req.kind > PE_TEX_KIND_SPRITE || req.scope > PE_TEX_SCOPE_SESSION ||
        req.priority > PE_TEX_PRI_HIGH ||
        req.tex_w <= 0 || req.tex_w > PE_TEX_VRAM_W ||
        req.tex_h <= 0 || req.tex_h > 256) {
        m->alloc_failures++;
        return PE_TEX_INVALID;
    }
    const int clut_w = req.bpp == PE_TEX_4BPP ? 16 : (req.bpp == PE_TEX_8BPP ? 256 : 0);
    if (req.bpp == PE_TEX_15BPP) {
        if (req.clut_count != 0) { m->alloc_failures++; return PE_TEX_INVALID; }
    } else {
        if (req.clut_count < 0 || req.clut_count > MAX_CLUT_ROWS ||
            (req.clut_count > 0 && !req.cluts)) {
            m->alloc_failures++;
            return PE_TEX_INVALID;
        }
    }
    if (req.kind == PE_TEX_KIND_SPRITE && (req.flags & PE_TEX_FLAG_EXTRA_ONLY)) {
        m->alloc_failures++;
        return PE_TEX_INVALID;
    }

    int chosen_bank = -1;
    PeTexRect tex_rect = {0, 0, 0, 0}, clut_rect = {0, 0, 0, 0};

    /* Try placement; if full, reclaim opt-in EVICTABLE entries of <= priority until it fits. */
    while (!try_place(m, &req, clut_w, &chosen_bank, &tex_rect, &clut_rect)) {
        if (!evict_one_victim(m, req.kind, req.flags, req.priority)) {
            m->alloc_failures++;
            return PE_TEX_INVALID;
        }
    }

    /* Find or grow a free slot (evicting an opt-in victim if at max_allocs). */
    int slot_idx = -1;
    for (;;) {
        for (int i = 0; i < m->slot_cap; ++i)
            if (!m->slots[i].used) { slot_idx = i; break; }
        if (slot_idx >= 0) break;
        if (grow_slots(m)) continue;
        if (!evict_one_victim(m, req.kind, req.flags, req.priority)) {
            m->alloc_failures++;
            return PE_TEX_INVALID;
        }
    }

    PeTexBankGrid *grid = ensure_grid(m, chosen_bank);
    if (!grid) {
        m->alloc_failures++;
        return PE_TEX_INVALID;
    }

    PeTexSlot *s = &m->slots[slot_idx];
    const size_t tex_count = (size_t)tex_rect.w * (size_t)tex_rect.h;
    const size_t clut_count = (size_t)clut_rect.w * (size_t)clut_rect.h;

    if (chosen_bank > 0) {
        if (m->backend.upload_extra(m->backend.user, chosen_bank,
                                    tex_rect.x, tex_rect.y, tex_rect.w, tex_rect.h,
                                    req.pixels) != 0) {
            if (grid->active_allocs == 0) {
                free(m->grids[chosen_bank]);
                m->grids[chosen_bank] = NULL;
                if (m->backend.clear_extra_bank)
                    m->backend.clear_extra_bank(m->backend.user, chosen_bank);
            }
            m->alloc_failures++;
            return PE_TEX_INVALID;
        }
        if (clut_rect.h > 0 &&
            m->backend.upload_extra(m->backend.user, chosen_bank,
                                    clut_rect.x, clut_rect.y, clut_rect.w, clut_rect.h,
                                    req.cluts) != 0) {
            if (grid->active_allocs == 0) {
                free(m->grids[chosen_bank]);
                m->grids[chosen_bank] = NULL;
                if (m->backend.clear_extra_bank)
                    m->backend.clear_extra_bank(m->backend.user, chosen_bank);
            }
            m->alloc_failures++;
            return PE_TEX_INVALID;
        }
    } else {
        s->saved_tex = malloc(tex_count * sizeof(uint16_t));
        s->tex_copy = malloc(tex_count * sizeof(uint16_t));
        if (clut_count > 0) {
            s->saved_clut = malloc(clut_count * sizeof(uint16_t));
            s->clut_copy = malloc(clut_count * sizeof(uint16_t));
        }
        if (!s->saved_tex || !s->tex_copy || (clut_count > 0 && (!s->saved_clut || !s->clut_copy))) {
            free_slot_buffers(s);
            m->alloc_failures++;
            return PE_TEX_INVALID;
        }
        memcpy(s->tex_copy, req.pixels, tex_count * sizeof(uint16_t));
        if (clut_count > 0) memcpy(s->clut_copy, req.cluts, clut_count * sizeof(uint16_t));

        if (!m->fallback_suspended) {
            if (m->backend.save_vram(m->backend.user, tex_rect.x, tex_rect.y,
                                     tex_rect.w, tex_rect.h, s->saved_tex) != 0 ||
                (clut_count > 0 &&
                 m->backend.save_vram(m->backend.user, clut_rect.x, clut_rect.y,
                                      clut_rect.w, clut_rect.h, s->saved_clut) != 0)) {
                free_slot_buffers(s);
                m->alloc_failures++;
                return PE_TEX_INVALID;
            }
            if (m->backend.upload_vram(m->backend.user, tex_rect.x, tex_rect.y,
                                       tex_rect.w, tex_rect.h, s->tex_copy) != 0) {
                m->backend.upload_vram(m->backend.user, tex_rect.x, tex_rect.y,
                                       tex_rect.w, tex_rect.h, s->saved_tex);
                free_slot_buffers(s);
                m->alloc_failures++;
                return PE_TEX_INVALID;
            }
            if (clut_count > 0 &&
                m->backend.upload_vram(m->backend.user, clut_rect.x, clut_rect.y,
                                       clut_rect.w, clut_rect.h, s->clut_copy) != 0) {
                m->backend.upload_vram(m->backend.user, clut_rect.x, clut_rect.y,
                                       clut_rect.w, clut_rect.h, s->saved_clut);
                m->backend.upload_vram(m->backend.user, tex_rect.x, tex_rect.y,
                                       tex_rect.w, tex_rect.h, s->saved_tex);
                free_slot_buffers(s);
                m->alloc_failures++;
                return PE_TEX_INVALID;
            }
        }
    }

    s->used = 1;
    s->seq = ++m->next_seq;
    strncpy(s->owner, req.owner, PE_TEX_OWNER_MAX - 1);
    s->owner[PE_TEX_OWNER_MAX - 1] = '\0';
    if (req.tag) {
        strncpy(s->tag, req.tag, PE_TEX_TAG_MAX - 1);
        s->tag[PE_TEX_TAG_MAX - 1] = '\0';
    } else {
        s->tag[0] = '\0';
    }
    s->kind = req.kind;
    s->scope = req.scope;
    s->flags = req.flags;
    s->bpp = req.bpp;
    s->abr = req.abr;
    s->priority = req.priority;
    s->bank = chosen_bank;
    s->tex = tex_rect;
    s->clut = clut_rect;
    s->tpage = encode_tpage(req.bpp, req.abr, chosen_bank, tex_rect.x, tex_rect.y);
    s->clut_base = clut_rect.h > 0 ? encode_clut(clut_rect.x, clut_rect.y) : 0u;
    s->u_offset = compute_u_offset(req.bpp, tex_rect.x);
    s->v_offset = (uint16_t)(tex_rect.y & 255);
    s->on_evict = req.on_evict;
    s->evict_user = req.evict_user;

    grid_mark_rect(grid, &s->tex);
    if (s->clut.h > 0) grid_mark_rect(grid, &s->clut);
    grid->active_allocs++;

    fill_placement(s, slot_idx, out);
    return make_handle(slot_idx, s->generation);
}

int pe_tex_mgr_alloc_batch(PeTexMgr *m, const PeTexRequest *reqs, int count,
                           PeTexPlacement *out_placements) {
    if (!m || !reqs || count <= 0 || !out_placements) return -1;
    const uint64_t prev_pin = m->batch_pin_seq;
    if (!m->batch_pin_seq) m->batch_pin_seq = m->next_seq + 1u;
    for (int i = 0; i < count; ++i) {
        PeTexHandle h = pe_tex_mgr_alloc(m, &reqs[i], &out_placements[i]);
        if (h == PE_TEX_INVALID) {
            for (int j = i - 1; j >= 0; --j) {
                pe_tex_mgr_release(m, out_placements[j].handle);
                memset(&out_placements[j], 0, sizeof out_placements[j]);
            }
            m->batch_pin_seq = prev_pin;
            return -1;
        }
    }
    m->batch_pin_seq = prev_pin;
    return 0;
}

int pe_tex_mgr_update(PeTexMgr *m, PeTexHandle h, const uint16_t *pixels, const uint16_t *cluts) {
    PeTexSlot *s = lookup_slot(m, h);
    if (!s) return -1;
    if (pixels) {
        if (s->bank > 0) {
            if (!m->backend.upload_extra ||
                m->backend.upload_extra(m->backend.user, s->bank,
                                        s->tex.x, s->tex.y, s->tex.w, s->tex.h, pixels) != 0)
                return -1;
        } else {
            const size_t n = (size_t)s->tex.w * (size_t)s->tex.h;
            if (s->tex_copy) memcpy(s->tex_copy, pixels, n * sizeof(uint16_t));
            if (!m->fallback_suspended) {
                if (!m->backend.upload_vram ||
                    m->backend.upload_vram(m->backend.user, s->tex.x, s->tex.y,
                                           s->tex.w, s->tex.h, pixels) != 0)
                    return -1;
            }
        }
    }
    if (cluts) {
        if (s->clut.h <= 0) return -1;
        if (s->bank > 0) {
            if (!m->backend.upload_extra ||
                m->backend.upload_extra(m->backend.user, s->bank,
                                        s->clut.x, s->clut.y, s->clut.w, s->clut.h, cluts) != 0)
                return -1;
        } else {
            const size_t n = (size_t)s->clut.w * (size_t)s->clut.h;
            if (s->clut_copy) memcpy(s->clut_copy, cluts, n * sizeof(uint16_t));
            if (!m->fallback_suspended) {
                if (!m->backend.upload_vram ||
                    m->backend.upload_vram(m->backend.user, s->clut.x, s->clut.y,
                                           s->clut.w, s->clut.h, cluts) != 0)
                    return -1;
            }
        }
    }
    return 0;
}

int pe_tex_mgr_get(const PeTexMgr *m, PeTexHandle h, PeTexPlacement *out) {
    const PeTexSlot *s = lookup_slot_const(m, h);
    if (!s) return -1;
    const int idx = (int)((h & 0xFFFFu) - 1u);
    fill_placement(s, idx, out);
    return 0;
}

void pe_tex_mgr_release(PeTexMgr *m, PeTexHandle h) {
    PeTexSlot *s = lookup_slot(m, h);
    if (!s) return;
    release_slot(m, (int)((h & 0xFFFFu) - 1u), 0, PE_TEX_EVICT_SCOPE);
}

void pe_tex_mgr_release_owner(PeTexMgr *m, const char *owner) {
    if (!m || !owner || !owner[0]) return;
    for (int i = m->slot_cap - 1; i >= 0; --i)
        if (m->slots[i].used && strcmp(m->slots[i].owner, owner) == 0)
            release_slot(m, i, 0, PE_TEX_EVICT_SCOPE);
}

void pe_tex_mgr_release_scope(PeTexMgr *m, PeTexScope scope) {
    if (!m) return;
    for (int i = m->slot_cap - 1; i >= 0; --i)
        if (m->slots[i].used && m->slots[i].scope == (uint32_t)scope)
            release_slot(m, i, 1, PE_TEX_EVICT_SCOPE);
}

void pe_tex_mgr_on_event(PeTexMgr *m, PeTexEvent ev) {
    if (!m) return;
    switch (ev) {
    case PE_TEX_EVENT_BATTLE_START:
        break;
    case PE_TEX_EVENT_BATTLE_END:
        pe_tex_mgr_release_scope(m, PE_TEX_SCOPE_BATTLE);
        break;
    case PE_TEX_EVENT_ROOM_CHANGE:
        for (int i = m->slot_cap - 1; i >= 0; --i)
            if (m->slots[i].used &&
                (m->slots[i].scope == PE_TEX_SCOPE_BATTLE || m->slots[i].scope == PE_TEX_SCOPE_ROOM))
                release_slot(m, i, 1, PE_TEX_EVICT_SCOPE);
        pe_tex_mgr_clear_reserved(m, 1);
        break;
    case PE_TEX_EVENT_LOAD_SAVE:
    case PE_TEX_EVENT_RESET:
        for (int i = m->slot_cap - 1; i >= 0; --i)
            if (m->slots[i].used) release_slot(m, i, 1, PE_TEX_EVICT_SCOPE);
        pe_tex_mgr_clear_reserved(m, 1);
        m->fallback_suspended = 0;
        break;
    case PE_TEX_EVENT_GRAPHICS_RESET:
        if (!m->fallback_suspended && m->backend.upload_vram) {
            for (int i = 0; i < m->slot_cap; ++i) {
                PeTexSlot *s = &m->slots[i];
                if (!s->used || s->bank != 0) continue;
                if (m->backend.save_vram) {
                    if (s->saved_tex)
                        m->backend.save_vram(m->backend.user, s->tex.x, s->tex.y,
                                             s->tex.w, s->tex.h, s->saved_tex);
                    if (s->saved_clut && s->clut.h > 0)
                        m->backend.save_vram(m->backend.user, s->clut.x, s->clut.y,
                                             s->clut.w, s->clut.h, s->saved_clut);
                }
                if (s->tex_copy)
                    m->backend.upload_vram(m->backend.user, s->tex.x, s->tex.y,
                                           s->tex.w, s->tex.h, s->tex_copy);
                if (s->clut_copy && s->clut.h > 0)
                    m->backend.upload_vram(m->backend.user, s->clut.x, s->clut.y,
                                           s->clut.w, s->clut.h, s->clut_copy);
            }
        }
        break;
    }
}

void pe_tex_mgr_suspend_fallback(PeTexMgr *m) {
    if (!m || m->fallback_suspended) return;
    if (m->backend.upload_vram) {
        for (int i = m->slot_cap - 1; i >= 0; --i) {
            const PeTexSlot *s = &m->slots[i];
            if (!s->used || s->bank != 0) continue;
            if (s->saved_clut && s->clut.h > 0)
                m->backend.upload_vram(m->backend.user, s->clut.x, s->clut.y,
                                       s->clut.w, s->clut.h, s->saved_clut);
            if (s->saved_tex)
                m->backend.upload_vram(m->backend.user, s->tex.x, s->tex.y,
                                       s->tex.w, s->tex.h, s->saved_tex);
        }
    }
    m->fallback_suspended = 1;
}

void pe_tex_mgr_resume_fallback(PeTexMgr *m) {
    if (!m || !m->fallback_suspended) return;
    m->fallback_suspended = 0;
    if (!m->backend.upload_vram) return;
    for (int i = 0; i < m->slot_cap; ++i) {
        PeTexSlot *s = &m->slots[i];
        if (!s->used || s->bank != 0) continue;
        if (m->backend.save_vram) {
            if (s->saved_tex)
                m->backend.save_vram(m->backend.user, s->tex.x, s->tex.y,
                                     s->tex.w, s->tex.h, s->saved_tex);
            if (s->saved_clut && s->clut.h > 0)
                m->backend.save_vram(m->backend.user, s->clut.x, s->clut.y,
                                     s->clut.w, s->clut.h, s->saved_clut);
        }
        if (s->tex_copy)
            m->backend.upload_vram(m->backend.user, s->tex.x, s->tex.y,
                                   s->tex.w, s->tex.h, s->tex_copy);
        if (s->clut_copy && s->clut.h > 0)
            m->backend.upload_vram(m->backend.user, s->clut.x, s->clut.y,
                                   s->clut.w, s->clut.h, s->clut_copy);
    }
}

void pe_tex_mgr_stats(const PeTexMgr *m, PeTexStats *out) {
    if (!out) return;
    const uint32_t sz = out->struct_size;
    memset(out, 0, sizeof *out);
    out->struct_size = sz ? sz : (uint32_t)sizeof(PeTexStats);
    if (!m) return;
    out->extra_bank_count = get_extra_bank_count(m);
    out->alloc_failures = m->alloc_failures;
    out->evictions = m->evictions;
    out->fallback_suspended = m->fallback_suspended;
    out->reserved_count = m->reserved_count;
    out->slot_capacity = m->slot_cap;
    for (int i = 0; i < m->slot_cap; ++i) {
        const PeTexSlot *s = &m->slots[i];
        if (!s->used) continue;
        out->active_count++;
        if (s->bank > 0) {
            out->extra_allocs++;
            if (s->bank < 64) out->active_banks_mask |= UINT64_C(1) << (unsigned)s->bank;
        } else {
            out->fallback_allocs++;
        }
    }
}

int pe_tex_mgr_inspect(const PeTexMgr *m, PeTexVisitFn visit, void *user) {
    if (!m || !visit) return 0;
    int visited = 0;
    for (int i = 0; i < m->slot_cap; ++i) {
        const PeTexSlot *s = &m->slots[i];
        if (!s->used) continue;
        PeTexEntryInfo info;
        memset(&info, 0, sizeof info);
        info.struct_size = (uint32_t)sizeof(PeTexEntryInfo);
        info.handle = make_handle(i, s->generation);
        memcpy(info.owner, s->owner, sizeof info.owner);
        memcpy(info.tag, s->tag, sizeof info.tag);
        info.kind = s->kind;
        info.scope = s->scope;
        info.flags = s->flags;
        info.bpp = s->bpp;
        info.priority = s->priority;
        info.tex_w = s->tex.w;
        info.tex_h = s->tex.h;
        info.clut_count = s->clut.h;
        info.in_extra_bank = (uint8_t)(s->bank > 0 ? 1 : 0);
        visited++;
        if (visit(&info, user) != 0) break;
    }
    return visited;
}
