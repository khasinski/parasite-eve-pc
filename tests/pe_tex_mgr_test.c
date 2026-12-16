/* Unit tests for the host-neutral shared texture memory manager (mods/host/pe_tex_mgr.c).
 * Uses an in-memory mock PeTexBackend with configurable extra banks and a 1024x512 sentinel-filled
 * bank-0 VRAM. No engine headers, SDL, GPU, or disc images required. */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pe_tex_mgr.h"

typedef struct MockGpu {
    int extra_banks;
    int fail_extra_once;    /* if >= 0, fail upload_extra only on this exact call index */
    int fail_vram_once;     /* if >= 0, fail upload_vram only on this exact call index */
    int prefer_right_half;  /* when 1, bank0_cost returns 0 for x >= 512 and 100 for x < 512 */
    int upload_extra_calls;
    int upload_vram_calls;
    int clear_calls[PE_TEX_MAX_EXTRA_BANKS + 1];
    uint16_t vram[PE_TEX_VRAM_H * PE_TEX_VRAM_W];
    uint16_t extra[PE_TEX_MAX_EXTRA_BANKS + 1][PE_TEX_VRAM_H * PE_TEX_VRAM_W];
    int extra_populated[PE_TEX_MAX_EXTRA_BANKS + 1];
} MockGpu;

static uint16_t sentinel_pixel(int x, int y) {
    return (uint16_t)(((unsigned)(y * 37 + x * 13 + 0x1234) & 0x7FFFu) | 1u);
}

static void mock_init(MockGpu *g, int extra_banks) {
    memset(g, 0, sizeof *g);
    g->extra_banks = extra_banks;
    g->fail_extra_once = -1;
    g->fail_vram_once = -1;
    for (int y = 0; y < PE_TEX_VRAM_H; ++y)
        for (int x = 0; x < PE_TEX_VRAM_W; ++x)
            g->vram[y * PE_TEX_VRAM_W + x] = sentinel_pixel(x, y);
}

static int mock_bank_count(void *user) { return ((MockGpu *)user)->extra_banks; }

static int mock_upload_extra(void *user, int bank, int x, int y, int w, int h, const uint16_t *px) {
    MockGpu *g = user;
    assert(bank >= 1 && bank <= g->extra_banks);
    assert(x >= 0 && y >= 0 && w > 0 && h > 0 && x + w <= PE_TEX_VRAM_W && y + h <= PE_TEX_VRAM_H);
    const int call = g->upload_extra_calls++;
    if (g->fail_extra_once >= 0 && call == g->fail_extra_once) return -1;
    g->extra_populated[bank] = 1;
    for (int r = 0; r < h; ++r)
        memcpy(&g->extra[bank][(y + r) * PE_TEX_VRAM_W + x], px + (size_t)r * (size_t)w,
               (size_t)w * sizeof(uint16_t));
    return 0;
}

static int mock_clear_extra(void *user, int bank) {
    MockGpu *g = user;
    assert(bank >= 1 && bank <= g->extra_banks);
    g->clear_calls[bank]++;
    g->extra_populated[bank] = 0;
    memset(g->extra[bank], 0, sizeof g->extra[bank]);
    return 0;
}

static int mock_save_vram(void *user, int x, int y, int w, int h, uint16_t *out) {
    MockGpu *g = user;
    assert(x >= 0 && y >= 0 && w > 0 && h > 0 && x + w <= PE_TEX_VRAM_W && y + h <= PE_TEX_VRAM_H);
    for (int r = 0; r < h; ++r)
        memcpy(out + (size_t)r * (size_t)w, &g->vram[(y + r) * PE_TEX_VRAM_W + x],
               (size_t)w * sizeof(uint16_t));
    return 0;
}

static int mock_upload_vram(void *user, int x, int y, int w, int h, const uint16_t *px) {
    MockGpu *g = user;
    assert(x >= 0 && y >= 0 && w > 0 && h > 0 && x + w <= PE_TEX_VRAM_W && y + h <= PE_TEX_VRAM_H);
    const int call = g->upload_vram_calls++;
    if (g->fail_vram_once >= 0 && call == g->fail_vram_once) return -1;
    for (int r = 0; r < h; ++r)
        memcpy(&g->vram[(y + r) * PE_TEX_VRAM_W + x], px + (size_t)r * (size_t)w,
               (size_t)w * sizeof(uint16_t));
    return 0;
}

static int64_t mock_bank0_cost(void *user, int x, int y, int w, int h) {
    const MockGpu *g = user;
    (void)y;
    (void)w;
    (void)h;
    if (!g->prefer_right_half) return 0;
    return x >= 512 ? 0 : 100;
}

static PeTexBackend mock_backend(MockGpu *g) {
    PeTexBackend b;
    memset(&b, 0, sizeof b);
    b.struct_size = sizeof(PeTexBackend);
    b.extra_bank_count = mock_bank_count;
    b.upload_extra = mock_upload_extra;
    b.clear_extra_bank = mock_clear_extra;
    b.save_vram = mock_save_vram;
    b.upload_vram = mock_upload_vram;
    b.bank0_cost = g->prefer_right_half ? mock_bank0_cost : NULL;
    b.user = g;
    return b;
}

static int vram_all_sentinel(const MockGpu *g) {
    for (int y = 0; y < PE_TEX_VRAM_H; ++y)
        for (int x = 0; x < PE_TEX_VRAM_W; ++x)
            if (g->vram[y * PE_TEX_VRAM_W + x] != sentinel_pixel(x, y)) return 0;
    return 1;
}

static void fill_pattern(uint16_t *buf, size_t n, uint16_t seed) {
    for (size_t i = 0; i < n; ++i) buf[i] = (uint16_t)((seed + i * 31u) & 0x7FFFu);
}

static PeTexRequest make_req(const char *owner, const char *tag, uint32_t kind, uint32_t scope,
                             uint32_t flags, uint32_t bpp, uint32_t abr, int tw, int th,
                             const uint16_t *px, int clut_count, const uint16_t *cluts) {
    PeTexRequest r;
    memset(&r, 0, sizeof r);
    r.struct_size = sizeof(PeTexRequest);
    r.owner = owner;
    r.tag = tag;
    r.kind = kind;
    r.scope = scope;
    r.flags = flags;
    r.bpp = bpp;
    r.abr = abr;
    r.tex_w = tw;
    r.tex_h = th;
    r.pixels = px;
    r.clut_count = clut_count;
    r.cluts = cluts;
    r.priority = PE_TEX_PRI_NORMAL;
    return r;
}

static void test_extra_banks_preferred_and_encoding(void) {
    static MockGpu g;
    static uint16_t tex[256 * 256], cluts[4 * 256];
    mock_init(&g, 7);
    PeTexBackend b = mock_backend(&g);
    PeTexMgr *m = pe_tex_mgr_create(&b, NULL);
    assert(m != NULL);

    fill_pattern(tex, 64 * 128, 0x1111);
    fill_pattern(cluts, 4 * 16, 0x2222);

    PeTexRequest req4 = make_req("pe_wardrobe", "gun_0", PE_TEX_KIND_MODEL, PE_TEX_SCOPE_SESSION, 0,
                                 PE_TEX_4BPP, 2, 64, 128, tex, 4, cluts);
    PeTexPlacement p4;
    PeTexHandle h4 = pe_tex_mgr_alloc(m, &req4, &p4);
    assert(h4 != PE_TEX_INVALID);
    assert(p4.in_extra_bank == 1);
    assert(((p4.tpage & PE_TEX_TPAGE_BANK_MASK) >> 9) == 1u);
    assert(((p4.tpage >> 7) & 3u) == PE_TEX_4BPP);
    assert(((p4.tpage >> 5) & 3u) == 2u);
    assert(p4.u_offset == 0 && p4.v_offset == 0);
    assert(p4.clut_count == 4);
    assert(vram_all_sentinel(&g));

    const int tx = (p4.tpage & 15) * 64;
    const int ty = ((p4.tpage >> 4) & 1) * 256;
    assert(g.extra[1][ty * PE_TEX_VRAM_W + tx] == tex[0]);
    for (int r = 0; r < 4; ++r) {
        const uint16_t cw = pe_tex_clut_row(p4.clut_base, r);
        const int cx = (cw & 0x3F) * 16;
        const int cy = (cw >> 6) & 511;
        assert(g.extra[1][cy * PE_TEX_VRAM_W + cx] == cluts[r * 16]);
    }

    fill_pattern(tex, 256 * 256, 0x3333);
    fill_pattern(cluts, 2 * 256, 0x4444);
    PeTexRequest req8 = make_req("pe_enemy_import", "foe_0", PE_TEX_KIND_MODEL, PE_TEX_SCOPE_BATTLE, 0,
                                 PE_TEX_8BPP, 0, 256, 256, tex, 2, cluts);
    PeTexPlacement p8;
    PeTexHandle h8 = pe_tex_mgr_alloc(m, &req8, &p8);
    assert(h8 != PE_TEX_INVALID && p8.in_extra_bank == 1);
    const uint16_t col3 = pe_tex_tpage_col(p8.tpage, 3);
    assert(((col3 & PE_TEX_TPAGE_BANK_MASK) >> 9) == 1u);
    assert((col3 & 15) == ((p8.tpage & 15) + 3));

    PeTexRequest req15 = make_req("pe_re_play", "bg_0", PE_TEX_KIND_MODEL, PE_TEX_SCOPE_ROOM, 0,
                                  PE_TEX_15BPP, 1, 160, 240, tex, 0, NULL);
    PeTexPlacement p15;
    PeTexHandle h15 = pe_tex_mgr_alloc(m, &req15, &p15);
    assert(h15 != PE_TEX_INVALID && p15.in_extra_bank == 1 && p15.clut_base == 0);

    pe_tex_mgr_release(m, h4);
    assert(g.clear_calls[1] == 0);
    pe_tex_mgr_release(m, h8);
    assert(g.clear_calls[1] == 0);
    pe_tex_mgr_release(m, h15);
    assert(g.clear_calls[1] == 1 && !g.extra_populated[1]);

    pe_tex_mgr_destroy(m);
}

static void test_multibank_spillover_and_reuse(void) {
    static MockGpu g;
    static uint16_t tex[512 * 256];
    mock_init(&g, 2);
    PeTexBackend b = mock_backend(&g);
    PeTexMgr *m = pe_tex_mgr_create(&b, NULL);
    fill_pattern(tex, 512 * 256, 0x5555);

    PeTexRequest req = make_req("mod_big", "tile", PE_TEX_KIND_MODEL, PE_TEX_SCOPE_SESSION,
                                PE_TEX_FLAG_EXTRA_ONLY, PE_TEX_15BPP, 0, 512, 256, tex, 0, NULL);
    PeTexHandle hs[9];
    PeTexPlacement ps[9];
    for (int i = 0; i < 8; ++i) {
        hs[i] = pe_tex_mgr_alloc(m, &req, &ps[i]);
        assert(hs[i] != PE_TEX_INVALID);
        assert(((ps[i].tpage & PE_TEX_TPAGE_BANK_MASK) >> 9) == (unsigned)(i < 4 ? 1 : 2));
    }
    hs[8] = pe_tex_mgr_alloc(m, &req, &ps[8]);
    assert(hs[8] == PE_TEX_INVALID && vram_all_sentinel(&g));

    PeTexStats st;
    pe_tex_mgr_stats(m, &st);
    assert(st.active_count == 8 && st.extra_allocs == 8 && st.fallback_allocs == 0);
    assert(st.active_banks_mask == ((UINT64_C(1) << 1) | (UINT64_C(1) << 2)));
    assert(st.alloc_failures == 1);

    for (int i = 0; i < 4; ++i) pe_tex_mgr_release(m, hs[i]);
    assert(g.clear_calls[1] == 1 && g.clear_calls[2] == 0);
    PeTexPlacement reused;
    PeTexHandle hr = pe_tex_mgr_alloc(m, &req, &reused);
    assert(hr != PE_TEX_INVALID && ((reused.tpage & PE_TEX_TPAGE_BANK_MASK) >> 9) == 1u);

    pe_tex_mgr_destroy(m);
    assert(g.clear_calls[1] == 2 && g.clear_calls[2] == 1);
}

static void test_fallback_vram_reservations_cost_and_suspend_resume(void) {
    static MockGpu g;
    static uint16_t tex[128 * 256], cluts[2 * 256];
    mock_init(&g, 0);
    g.prefer_right_half = 1; /* Custom host bank0_cost scorer prefers x >= 512 */
    PeTexBackend b = mock_backend(&g);
    PeTexMgr *m = pe_tex_mgr_create(&b, NULL);

    assert(pe_tex_mgr_reserve(m, 0, 0, 320, 448, 0) == 0);
    assert(pe_tex_mgr_reserve(m, 0, 448, 320, 64, 0) == 0);
    assert(pe_tex_mgr_reserve(m, 320, 0, 192, 256, 0) == 0);
    assert(pe_tex_mgr_reserve(m, 832, 256, 192, 256, 0) == 0);
    /* Redundant rect inside (0,0,320,448) must be subsumed without growing reserved_count. */
    assert(pe_tex_mgr_reserve(m, 16, 16, 64, 64, 1) == 0);
    PeTexStats st0;
    pe_tex_mgr_stats(m, &st0);
    assert(st0.reserved_count == 4);

    fill_pattern(tex, 128 * 256, 0x6100);
    fill_pattern(cluts, 2 * 256, 0x7200);
    PeTexRequest req = make_req("pe_enemy_import", "foe", PE_TEX_KIND_MODEL, PE_TEX_SCOPE_BATTLE, 0,
                                PE_TEX_8BPP, 0, 128, 256, tex, 2, cluts);
    PeTexPlacement p;
    PeTexHandle h = pe_tex_mgr_alloc(m, &req, &p);
    assert(h != PE_TEX_INVALID && p.in_extra_bank == 0);
    const int tx = (p.tpage & 15) * 64;
    const int ty = ((p.tpage >> 4) & 1) * 256;
    assert(tx >= 512); /* bank0_cost hook steered placement into right half! */
    assert(g.vram[ty * PE_TEX_VRAM_W + tx] == tex[0]);

    for (int y = 0; y < 512; ++y)
        for (int x = 0; x < 320; ++x)
            assert(g.vram[y * PE_TEX_VRAM_W + x] == sentinel_pixel(x, y));

    pe_tex_mgr_suspend_fallback(m);
    assert(vram_all_sentinel(&g));
    g.vram[ty * PE_TEX_VRAM_W + tx] = 0x7E00;
    pe_tex_mgr_resume_fallback(m);
    assert(g.vram[ty * PE_TEX_VRAM_W + tx] == tex[0]);

    g.vram[ty * PE_TEX_VRAM_W + tx] = 0x0000;
    pe_tex_mgr_on_event(m, PE_TEX_EVENT_GRAPHICS_RESET);
    assert(g.vram[ty * PE_TEX_VRAM_W + tx] == tex[0]);

    tex[0] = 0x1357;
    assert(pe_tex_mgr_update(m, h, tex, NULL) == 0);
    assert(g.vram[ty * PE_TEX_VRAM_W + tx] == 0x1357);

    pe_tex_mgr_release(m, h);
    assert(g.vram[ty * PE_TEX_VRAM_W + tx] == 0x0000);
    pe_tex_mgr_destroy(m);
}

typedef struct EvictLog {
    int count;
    PeTexHandle handles[16];
    PeTexEvictReason reasons[16];
} EvictLog;

static void record_evict(PeTexHandle h, PeTexEvictReason reason, void *user) {
    EvictLog *log = user;
    assert(log->count < 16);
    log->handles[log->count] = h;
    log->reasons[log->count] = reason;
    log->count++;
}

static void test_priority_eviction_and_atomic_batch(void) {
    static MockGpu g;
    static uint16_t tex[512 * 256];
    mock_init(&g, 1); /* 1 extra bank holds exactly 4 blocks of 512x256 */
    PeTexBackend b = mock_backend(&g);
    PeTexMgr *m = pe_tex_mgr_create(&b, NULL);
    fill_pattern(tex, 512 * 256, 0x3300);

    EvictLog log;
    memset(&log, 0, sizeof log);

    /* Fill bank 1: 1 pinned (non-evictable), 1 HIGH evictable, 2 LOW evictable (oldest + newer). */
    PeTexRequest r_pin = make_req("m", "pin", PE_TEX_KIND_MODEL, PE_TEX_SCOPE_SESSION,
                                  PE_TEX_FLAG_EXTRA_ONLY, PE_TEX_15BPP, 0, 512, 256, tex, 0, NULL);
    PeTexRequest r_hi = make_req("m", "hi", PE_TEX_KIND_MODEL, PE_TEX_SCOPE_SESSION,
                                 PE_TEX_FLAG_EXTRA_ONLY | PE_TEX_FLAG_EVICTABLE, PE_TEX_15BPP, 0, 512, 256, tex, 0, NULL);
    r_hi.priority = PE_TEX_PRI_HIGH;
    r_hi.on_evict = record_evict;
    r_hi.evict_user = &log;

    PeTexRequest r_lo = r_hi;
    r_lo.priority = PE_TEX_PRI_LOW;
    r_lo.tag = "lo_old";

    PeTexHandle h_pin = pe_tex_mgr_alloc(m, &r_pin, NULL);
    PeTexHandle h_hi = pe_tex_mgr_alloc(m, &r_hi, NULL);
    PeTexHandle h_lo_old = pe_tex_mgr_alloc(m, &r_lo, NULL);
    r_lo.tag = "lo_new";
    PeTexHandle h_lo_new = pe_tex_mgr_alloc(m, &r_lo, NULL);
    assert(h_pin && h_hi && h_lo_old && h_lo_new);

    /* NORMAL request must evict oldest LOW first (h_lo_old), NOT h_pin or h_hi. */
    PeTexRequest r_norm = r_pin;
    r_norm.priority = PE_TEX_PRI_NORMAL;
    PeTexHandle h_n1 = pe_tex_mgr_alloc(m, &r_norm, NULL);
    assert(h_n1 != PE_TEX_INVALID);
    assert(log.count == 1 && log.handles[0] == h_lo_old && log.reasons[0] == PE_TEX_EVICT_PRESSURE);
    assert(pe_tex_mgr_get(m, h_lo_old, NULL) == -1);
    assert(pe_tex_mgr_get(m, h_lo_new, NULL) == 0);
    assert(pe_tex_mgr_get(m, h_hi, NULL) == 0 && pe_tex_mgr_get(m, h_pin, NULL) == 0);

    /* Next NORMAL request evicts h_lo_new; after that only pinned + HIGH remain so a NORMAL
     * request MUST fail cleanly without evicting HIGH! */
    PeTexHandle h_n2 = pe_tex_mgr_alloc(m, &r_norm, NULL);
    assert(h_n2 != PE_TEX_INVALID && log.count == 2 && log.handles[1] == h_lo_new);
    assert(pe_tex_mgr_alloc(m, &r_norm, NULL) == PE_TEX_INVALID);
    assert(pe_tex_mgr_get(m, h_hi, NULL) == 0);

    /* Atomic batch allocation: clear all, then attempt an oversized batch of 5 EVICTABLE items
     * into 4 slots -> must fail atomically without cannibalizing its own items and leave bank empty! */
    pe_tex_mgr_release_owner(m, "m");
    assert(g.clear_calls[1] == 1);
    PeTexRequest batch[5];
    PeTexPlacement bp[5];
    for (int i = 0; i < 5; ++i) {
        batch[i] = r_lo;
        batch[i].on_evict = NULL;
    }
    assert(pe_tex_mgr_alloc_batch(m, batch, 5, bp) == -1);
    PeTexStats st;
    pe_tex_mgr_stats(m, &st);
    assert(st.active_count == 0 && g.clear_calls[1] == 2);

    /* Batch of 4 succeeds atomically. */
    assert(pe_tex_mgr_alloc_batch(m, batch, 4, bp) == 0);
    pe_tex_mgr_stats(m, &st);
    assert(st.active_count == 4);

    pe_tex_mgr_destroy(m);
}

static int count_visitor(const PeTexEntryInfo *info, void *user) {
    int *n = user;
    assert(info->struct_size == sizeof(PeTexEntryInfo));
    assert(info->owner[0] != '\0');
    (*n)++;
    return 0;
}

static void test_scalability_dynamic_growth_and_inspect(void) {
    static MockGpu g;
    static uint16_t tex[16 * 32], clut[16];
    mock_init(&g, 7);
    PeTexBackend b = mock_backend(&g);
    PeTexMgr *m = pe_tex_mgr_create(&b, NULL);
    fill_pattern(tex, 16 * 32, 0x0900);
    fill_pattern(clut, 16, 0x0A00);

    /* Allocate 200 concurrent sub-page textures (> initial 32 cap and > old 128 fixed cap). */
    PeTexHandle handles[200];
    PeTexRequest req = make_req("mod_many", "prop", PE_TEX_KIND_MODEL, PE_TEX_SCOPE_SESSION,
                                PE_TEX_FLAG_ALLOW_SUBPAGE | PE_TEX_FLAG_EXTRA_ONLY,
                                PE_TEX_4BPP, 0, 16, 32, tex, 1, clut);
    for (int i = 0; i < 200; ++i) {
        handles[i] = pe_tex_mgr_alloc(m, &req, NULL);
        assert(handles[i] != PE_TEX_INVALID);
    }

    PeTexStats st;
    pe_tex_mgr_stats(m, &st);
    assert(st.active_count == 200 && st.extra_allocs == 200 && st.slot_capacity >= 200);

    int visited = 0;
    assert(pe_tex_mgr_inspect(m, count_visitor, &visited) == 200);
    assert(visited == 200);

    /* Reserve 60 disjoint dynamic rects (grows reserved array beyond initial 32 cap). */
    for (int i = 0; i < 60; ++i)
        assert(pe_tex_mgr_reserve(m, (i % 30) * 32, (i / 30) * 32, 16, 16, 1) == 0);
    pe_tex_mgr_stats(m, &st);
    assert(st.reserved_count == 60);

    /* Stale handle ABA check + rollback on bank-0 upload failure. */
    pe_tex_mgr_release(m, handles[0]);
    assert(pe_tex_mgr_get(m, handles[0], NULL) == -1);

    /* Lifecycle LOAD_SAVE clears all 199 remaining + all 60 dynamic reservations. */
    pe_tex_mgr_on_event(m, PE_TEX_EVENT_LOAD_SAVE);
    pe_tex_mgr_stats(m, &st);
    assert(st.active_count == 0 && st.reserved_count == 0 && st.active_banks_mask == 0);

    /* Test sprite restriction + bank-0 upload failure atomic rollback. */
    PeTexRequest spr_bad = make_req("ui", "s", PE_TEX_KIND_SPRITE, PE_TEX_SCOPE_ROOM,
                                    PE_TEX_FLAG_EXTRA_ONLY, PE_TEX_4BPP, 0, 16, 32, tex, 1, clut);
    assert(pe_tex_mgr_alloc(m, &spr_bad, NULL) == PE_TEX_INVALID);

    g.fail_vram_once = 1; /* Fail CLUT upload after texel upload succeeds -> rollback restores VRAM! */
    PeTexRequest spr = make_req("ui", "s", PE_TEX_KIND_SPRITE, PE_TEX_SCOPE_ROOM, 0,
                                PE_TEX_4BPP, 0, 16, 32, tex, 1, clut);
    assert(pe_tex_mgr_alloc(m, &spr, NULL) == PE_TEX_INVALID);
    assert(vram_all_sentinel(&g));

    pe_tex_mgr_destroy(m);
}

/* Palettes share one corner of a bank, so they cost it one texture's place, not a whole page row: seven of the
 * largest textures a bank, with every pixel and palette where its placement says. */
static void test_large_textures_pack_tightly(void) {
    static MockGpu g;
    static uint16_t tex[256 * 256], cluts[12 * 256];
    static PeTexPlacement at[8];
    mock_init(&g, 1);
    PeTexBackend b = mock_backend(&g);
    PeTexMgr *m = pe_tex_mgr_create(&b, NULL);
    assert(m != NULL);
    for (int i = 0; i < 8; ++i) {
        fill_pattern(tex, 256 * 256, (uint16_t)(0x0100 * i + 1));
        fill_pattern(cluts, 12 * 256, (uint16_t)(0x0100 * i + 0x55));
        PeTexRequest r = make_req("mod", "large", PE_TEX_KIND_MODEL, PE_TEX_SCOPE_ROOM, PE_TEX_FLAG_EXTRA_ONLY,
                                  PE_TEX_8BPP, 0, 256, 256, tex, 12, cluts);
        const PeTexHandle h = pe_tex_mgr_alloc(m, &r, &at[i]);
        assert((h != PE_TEX_INVALID) == (i < 7));
    }
    /* small ones still find the corner's free columns */
    fill_pattern(tex, 64 * 128, 0x7777);
    PeTexRequest small = make_req("mod", "small", PE_TEX_KIND_MODEL, PE_TEX_SCOPE_ROOM, PE_TEX_FLAG_EXTRA_ONLY | PE_TEX_FLAG_ALLOW_SUBPAGE,
                                  PE_TEX_4BPP, 0, 64, 128, tex, 2, cluts);
    assert(pe_tex_mgr_alloc(m, &small, &at[7]) != PE_TEX_INVALID);
    for (int i = 0; i < 7; ++i) {
        fill_pattern(tex, 256 * 256, (uint16_t)(0x0100 * i + 1));
        fill_pattern(cluts, 12 * 256, (uint16_t)(0x0100 * i + 0x55));
        const int tx = (at[i].tpage & 15) * 64, ty = ((at[i].tpage >> 4) & 1) * 256;
        for (int y = 0; y < 256; ++y)
            assert(!memcmp(&g.extra[1][(ty + y) * PE_TEX_VRAM_W + tx], &tex[y * 256], 512));
        for (int row = 0; row < 12; ++row) {
            const uint16_t cw = pe_tex_clut_row(at[i].clut_base, row);
            assert(!memcmp(&g.extra[1][(cw >> 6) * PE_TEX_VRAM_W + (cw & 63) * 16], &cluts[row * 256], 512));
        }
    }
    pe_tex_mgr_destroy(m);
}

/* A full battle: seven different imported enemies at the pack builder's limit (512x256 texels, 12
 * palettes) beside a weapon look. All in extra pages, and all of it gone with the battle. */
static void test_full_battle_of_imported_enemies(void) {
    static MockGpu g;
    static uint16_t tex[256 * 256], cluts[12 * 256];
    static int gone;
    mock_init(&g, 7);
    PeTexBackend b = mock_backend(&g);
    PeTexMgr *m = pe_tex_mgr_create(&b, NULL);
    PeTexPlacement at;
    assert(m != NULL);
    fill_pattern(tex, 256 * 256, 0x0101);
    fill_pattern(cluts, 12 * 256, 0x0202);
    PeTexRequest look = make_req("pe_wardrobe", "weapon look", PE_TEX_KIND_MODEL, PE_TEX_SCOPE_SESSION,
                                 PE_TEX_FLAG_EXTRA_ONLY, PE_TEX_4BPP, 0, 64, 256, tex, 8, cluts);
    PeTexHandle worn = pe_tex_mgr_alloc(m, &look, &at), foe[7];
    assert(worn != PE_TEX_INVALID);
    for (int i = 0; i < 7; ++i) {
        PeTexRequest r = make_req("pe_enemy_import", "foe", PE_TEX_KIND_MODEL, PE_TEX_SCOPE_BATTLE,
                                  PE_TEX_FLAG_EXTRA_ONLY, PE_TEX_8BPP, 0, 256, 256, tex, 12, cluts);
        foe[i] = pe_tex_mgr_alloc(m, &r, &at);
        assert(foe[i] != PE_TEX_INVALID && at.in_extra_bank && at.u_offset == 0 && at.v_offset == 0);
        assert((at.tpage & 15) + 3 <= 15);            /* its four page columns stay in one page row */
    }
    assert(vram_all_sentinel(&g));
    pe_tex_mgr_on_event(m, PE_TEX_EVENT_BATTLE_END);
    for (int i = 0; i < 7; ++i) gone += pe_tex_mgr_get(m, foe[i], &at) != 0;
    assert(gone == 7 && pe_tex_mgr_get(m, worn, &at) == 0 && vram_all_sentinel(&g));
    pe_tex_mgr_destroy(m);
}

int main(void) {
    test_large_textures_pack_tightly();
    test_full_battle_of_imported_enemies();
    test_extra_banks_preferred_and_encoding();
    test_multibank_spillover_and_reuse();
    test_fallback_vram_reservations_cost_and_suspend_resume();
    test_priority_eviction_and_atomic_batch();
    test_scalability_dynamic_growth_and_inspect();
    printf("pe_tex_mgr_test: all tests passed\n");
    return 0;
}
