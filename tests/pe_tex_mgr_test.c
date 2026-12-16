/* The texture manager (mods/host/pe_tex_mgr.c) over banks in plain memory: where textures go, that
 * nothing lands on anything else, and that a refusal leaves everything as it was. No game, no GPU. */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pe_tex_mgr.h"

enum { W = PE_TEX_BANK_W, H = PE_TEX_BANK_H };

static struct {
    int banks;
    int fail;                      /* this upload from now fails (1: the next one); 0: none */
    int cleared[PE_TEX_BANKS + 1];
    uint16_t px[PE_TEX_BANKS + 1][W * H];
} gpu;

static int gpu_banks(void *user) { (void)user; return gpu.banks; }
static int gpu_upload(void *user, int bank, int x, int y, int w, int h, const uint16_t *px) {
    (void)user;
    assert(bank >= 1 && bank <= gpu.banks && x >= 0 && y >= 0 && w > 0 && h > 0 && x + w <= W && y + h <= H);
    if (gpu.fail && !--gpu.fail) return -1;
    for (int r = 0; r < h; ++r) memcpy(&gpu.px[bank][(y + r) * W + x], px + r * w, (size_t)w * 2);
    return 0;
}
static void gpu_clear(void *user, int bank) {
    (void)user;
    assert(bank >= 1 && bank <= gpu.banks);
    gpu.cleared[bank]++;
    memset(gpu.px[bank], 0, sizeof gpu.px[bank]);
}

static PeTexMgr *start(int banks) {
    memset(&gpu, 0, sizeof gpu);
    gpu.banks = banks;
    PeTexMgr *m = pe_tex_mgr_create(&(PeTexBackend){gpu_banks, gpu_upload, gpu_clear, NULL});
    assert(m);
    return m;
}

static uint16_t s_tex[W * 256], s_clut[64 * 256];
static void paint(unsigned seed) {
    for (unsigned i = 0; i < W * 256; ++i) s_tex[i] = (uint16_t)(seed * 7919u + i * 31u + 1u);
    for (unsigned i = 0; i < 64 * 256; ++i) s_clut[i] = (uint16_t)(seed * 104729u + i * 17u + 2u);
}

static PeTexRequest ask(uint32_t scope, uint32_t bpp, int w, int h, int palettes) {
    return (PeTexRequest){.struct_size = sizeof(PeTexRequest), .owner = "test", .tag = "picture", .scope = scope, .bpp = bpp,
        .tex_w = w, .tex_h = h, .pixels = s_tex, .clut_count = palettes, .cluts = palettes ? s_clut : NULL};
}

static PeTexPlacement none(void) { return (PeTexPlacement){.struct_size = sizeof(PeTexPlacement)}; }
static PeTexStats stats(const PeTexMgr *m) { PeTexStats s = {.struct_size = sizeof s}; pe_tex_mgr_stats(m, &s); return s; }
static int bank_of(const PeTexPlacement *at) { return (at->tpage & PE_TEX_TPAGE_BANK_MASK) >> 9; }

/* What a polygon would read at its place is what was asked for, as painted last. */
static void check_pixels(const PeTexRequest *r, const PeTexPlacement *at) {
    const uint16_t *px = gpu.px[bank_of(at)];
    const int x = (at->tpage & 15) * 64 + (at->u_offset >> (2 - r->bpp)), y = (at->tpage >> 4 & 1) * 256 + at->v_offset;
    const int row = r->bpp == PE_TEX_4BPP ? 16 : 256;
    assert((at->tpage >> 7 & 3) == r->bpp && !(at->tpage & 0x60));
    for (int i = 0; i < r->tex_h; ++i) assert(!memcmp(&px[(y + i) * W + x], &s_tex[i * r->tex_w], (size_t)r->tex_w * 2));
    for (int i = 0; i < r->clut_count; ++i) {
        const uint16_t c = pe_tex_clut_row(at->clut_base, i);
        assert(!memcmp(&px[(c >> 6) * W + (c & 63) * 16], &s_clut[i * row], (size_t)row * 2));
    }
}

static void test_every_depth_lands_where_it_says(void) {
    PeTexMgr *m = start(7);
    const PeTexRequest r[] = {ask(PE_TEX_SCOPE_SESSION, PE_TEX_4BPP, 64, 128, 4), ask(PE_TEX_SCOPE_SESSION, PE_TEX_8BPP, 256, 256, 2),
        ask(PE_TEX_SCOPE_SESSION, PE_TEX_15BPP, 160, 240, 0), ask(PE_TEX_SCOPE_SESSION, PE_TEX_8BPP, 1024, 256, 0)};
    PeTexHandle h[4];
    PeTexPlacement at[4];
    for (int i = 0; i < 4; ++i) {
        at[i] = none();
        paint((unsigned)i);
        h[i] = pe_tex_mgr_alloc(m, &r[i], &at[i]);
        assert(h[i] && at[i].handle == h[i] && !at[i].u_offset && !at[i].v_offset);
    }
    for (int i = 0; i < 4; ++i) { paint((unsigned)i); check_pixels(&r[i], &at[i]); }
    assert(!at[2].clut_base && stats(m).held == 4);
    pe_tex_mgr_destroy(m);
}

static void test_banks_fill_in_turn_and_empty(void) {
    PeTexMgr *m = start(2);
    const PeTexRequest r = ask(PE_TEX_SCOPE_SESSION, PE_TEX_15BPP, 512, 256, 0);       /* four to a bank */
    PeTexHandle h[8];
    for (int i = 0; i < 8; ++i) {
        PeTexPlacement at = none();
        h[i] = pe_tex_mgr_alloc(m, &r, &at);
        assert(h[i] && bank_of(&at) == (i < 4 ? 1 : 2));
    }
    PeTexPlacement at = none();
    assert(!pe_tex_mgr_alloc(m, &r, &at) && !at.handle && !at.tpage);
    PeTexStats s = stats(m);
    assert(s.banks == 2 && s.banks_used == 2 && s.held == 8 && s.refused == 1);        /* and all eight still there */
    for (int i = 0; i < 4; ++i) pe_tex_mgr_release(m, h[i]);
    assert(gpu.cleared[1] == 1 && !gpu.cleared[2] && stats(m).banks_used == 1);
    assert(pe_tex_mgr_alloc(m, &r, &at) && bank_of(&at) == 1);
    pe_tex_mgr_destroy(m);
    assert(gpu.cleared[1] == 2 && gpu.cleared[2] == 1);
}

/* Palettes share one corner, so they cost a bank of eight large textures one of them, not four. */
static void test_large_textures_pack_tightly(void) {
    PeTexMgr *m = start(1);
    const PeTexRequest large = ask(PE_TEX_SCOPE_ROOM, PE_TEX_8BPP, 256, 256, 12);
    PeTexRequest small = ask(PE_TEX_SCOPE_ROOM, PE_TEX_4BPP, 64, 128, 2);
    PeTexPlacement at[7], in_corner = none();
    for (int i = 0; i < 7; ++i) {
        at[i] = none();
        paint((unsigned)i);
        assert(pe_tex_mgr_alloc(m, &large, &at[i]));
    }
    assert(!pe_tex_mgr_alloc(m, &large, NULL));
    small.flags = PE_TEX_FLAG_ALLOW_SUBPAGE;
    assert(pe_tex_mgr_alloc(m, &small, &in_corner));
    for (int i = 0; i < 7; ++i) { paint((unsigned)i); check_pixels(&large, &at[i]); }
    pe_tex_mgr_destroy(m);
}

/* Many small ones of every depth inside shared pages: each still reads its own pixels, also after
 * every other one made way for new ones. */
static void test_small_textures_share_pages(void) {
    enum { N = 300 };
    static PeTexPlacement at[N];
    static PeTexRequest r[N];
    static unsigned seed[N];
    PeTexMgr *m = start(7);
    int shared = 0;
    for (int round = 0; round < 2; ++round) {
        for (int i = round; i < N; i += 1 + round) {
            if (round) pe_tex_mgr_release(m, at[i].handle);
            seed[i] = (unsigned)(i + round * N);
            r[i] = ask(PE_TEX_SCOPE_ROOM, (uint32_t)(i % 3), 1 + i * 7 % 64, 1 + i * 13 % 60, i % 3 == 2 ? 0 : i % 4);
            r[i].flags = PE_TEX_FLAG_ALLOW_SUBPAGE;
            at[i] = none();
            paint(seed[i]);
            assert(pe_tex_mgr_alloc(m, &r[i], &at[i]));
            shared += at[i].u_offset || at[i].v_offset;
        }
        for (int i = 0; i < N; ++i) { paint(seed[i]); check_pixels(&r[i], &at[i]); }
    }
    assert(shared > N / 2 && stats(m).held == N);
    pe_tex_mgr_destroy(m);
}

static void test_each_scope_ends_the_shorter_ones(void) {
    PeTexMgr *m = start(7);
    for (int end = PE_TEX_SCOPE_BATTLE; end <= PE_TEX_SCOPE_SESSION; ++end) {
        PeTexHandle h[3];
        for (int s = 0; s < 3; ++s) {
            const PeTexRequest r = ask((uint32_t)s, PE_TEX_8BPP, 64, 256, 1);
            h[s] = pe_tex_mgr_alloc(m, &r, NULL);
            assert(h[s]);
        }
        pe_tex_mgr_end(m, (PeTexScope)end);
        for (int s = 0; s < 3; ++s) {
            PeTexPlacement at = none();
            assert((pe_tex_mgr_get(m, h[s], &at) == 0) == (s > end) && !!at.handle == (s > end));
            pe_tex_mgr_release(m, h[s]);                                              /* gone already: nothing */
        }
        assert(!stats(m).held && !stats(m).banks_used);
    }
    pe_tex_mgr_destroy(m);
}

/* A handle kept too long never reaches the texture that took its place. */
static void test_an_old_handle_stays_dead(void) {
    PeTexMgr *m = start(1);
    const PeTexRequest r = ask(PE_TEX_SCOPE_ROOM, PE_TEX_4BPP, 64, 64, 1);
    const PeTexHandle old = pe_tex_mgr_alloc(m, &r, NULL);
    pe_tex_mgr_release(m, old);
    const PeTexHandle now = pe_tex_mgr_alloc(m, &r, NULL);
    assert(now && now != old && pe_tex_mgr_get(m, old, NULL) == -1);
    pe_tex_mgr_release(m, old);
    assert(pe_tex_mgr_get(m, now, NULL) == 0);
    pe_tex_mgr_release(m, PE_TEX_INVALID);
    pe_tex_mgr_release(m, 0xFFFFFFFFu);
    assert(stats(m).held == 1);
    pe_tex_mgr_destroy(m);
}

static void test_a_failed_upload_leaves_nothing(void) {
    PeTexMgr *m = start(1);
    const PeTexRequest r = ask(PE_TEX_SCOPE_ROOM, PE_TEX_4BPP, 64, 64, 1);
    for (int at = 1; at <= 2; ++at) {                                                 /* its pixels, its palettes */
        gpu.fail = at;
        assert(!pe_tex_mgr_alloc(m, &r, NULL));
        assert(!stats(m).held && gpu.cleared[1] == at);
    }
    const PeTexHandle kept = pe_tex_mgr_alloc(m, &r, NULL);
    gpu.fail = 2;
    assert(kept && !pe_tex_mgr_alloc(m, &r, NULL) && stats(m).held == 1 && gpu.cleared[1] == 2);
    pe_tex_mgr_destroy(m);
}

static void test_wrong_requests_are_refused_with_the_reason(void) {
    PeTexMgr *m = start(7);
    const PeTexRequest good = ask(PE_TEX_SCOPE_ROOM, PE_TEX_8BPP, 64, 64, 1);
    PeTexRequest bad[13];
    for (int i = 0; i < 13; ++i) bad[i] = good;
    bad[0].struct_size = 0;      bad[1].owner = "";          bad[2].scope = 3;    bad[3].flags = 1u << 9; bad[4].bpp = 3;
    bad[5].pixels = NULL;        bad[6].tex_w = 0;           bad[7].tex_w = 1025; bad[8].tex_h = 257;     bad[9].clut_count = 65;
    bad[10].bpp = PE_TEX_15BPP;  bad[11].cluts = NULL;       bad[12].owner = NULL;
    for (int i = 0; i < 13; ++i) {
        PeTexPlacement at = none();
        assert(pe_tex_mgr_fault(&bad[i], &at) && !pe_tex_mgr_alloc(m, &bad[i], &at) && !at.handle);
    }
    PeTexPlacement unset = {0};
    assert(!pe_tex_mgr_fault(&good, NULL) && pe_tex_mgr_fault(&good, &unset) && !pe_tex_mgr_alloc(m, &good, &unset));
    assert(!pe_tex_mgr_alloc(m, NULL, NULL) && !pe_tex_mgr_alloc(NULL, &good, NULL) && !stats(m).held);
    pe_tex_mgr_destroy(m);

    m = start(0);                                                                     /* a renderer without banks */
    assert(!pe_tex_mgr_alloc(m, &good, NULL) && !stats(m).banks);
    pe_tex_mgr_destroy(m);
}

/* A mod built against another version of the structs. A smaller one isn't written past; a larger one
 * keeps its new fields to itself. */
static void test_other_versions_of_the_structs(void) {
    PeTexMgr *m = start(1);
    struct { PeTexRequest r; int later; } newer = {ask(PE_TEX_SCOPE_ROOM, PE_TEX_8BPP, 64, 64, 1), 77};
    struct { PeTexPlacement at; uint32_t after[4]; } place = {{0}, {1, 2, 3, 4}};
    struct { PeTexStats st; uint32_t after[4]; } count = {{0}, {1, 2, 3, 4}};
    newer.r.struct_size = sizeof newer;
    place.at.struct_size = sizeof place;
    count.st.struct_size = sizeof count;
    const PeTexHandle h = pe_tex_mgr_alloc(m, &newer.r, &place.at);
    assert(h && place.at.handle == h && place.at.struct_size == sizeof place && place.after[0] == 1 && place.after[3] == 4);
    pe_tex_mgr_stats(m, &count.st);
    assert(count.st.held == 1 && count.st.struct_size == sizeof count && count.after[0] == 1 && count.after[3] == 4);

    /* too small for even the first version: untouched */
    unsigned char bytes[sizeof(PeTexPlacement)];
    const uint32_t four = 4;
    memset(bytes, 0xAB, sizeof bytes);
    memcpy(bytes, &four, 4);
    PeTexPlacement tiny;
    memcpy(&tiny, bytes, sizeof tiny);
    assert(pe_tex_mgr_get(m, h, &tiny) == -1 && !pe_tex_mgr_alloc(m, &newer.r, &tiny) && !memcmp(&tiny, bytes, sizeof tiny));
    pe_tex_mgr_destroy(m);
}

static void see(const PeTexEntry *e, void *user) {
    assert(!strcmp(e->owner, "test") && e->bank == 1 && e->tex_w == 64 && e->clut_count == 1);
    ++*(int *)user;
}

static void test_a_list_of_what_is_held(void) {
    PeTexMgr *m = start(1);
    const PeTexRequest r = ask(PE_TEX_SCOPE_ROOM, PE_TEX_4BPP, 64, 64, 1);
    const PeTexHandle first = pe_tex_mgr_alloc(m, &r, NULL);
    assert(first && pe_tex_mgr_alloc(m, &r, NULL) && pe_tex_mgr_alloc(m, &r, NULL));
    pe_tex_mgr_release(m, first);
    int n = 0;
    pe_tex_mgr_each(m, see, &n);
    assert(n == 2);
    pe_tex_mgr_destroy(m);
}

static void test_moving_a_face(void) {
    const PeTexPlacement at = {.struct_size = sizeof at, .tpage = 3u << 9 | PE_TEX_8BPP << 7 | 1 << 4 | 5, .clut_base = 300 << 6 | 48};
    const uint16_t page = PE_TEX_4BPP << 7 | 2 << 5 | 0x1F;                           /* 4-bit, blended, the game's last page */
    assert(pe_tex_face_page(&at, page, 2) == (3u << 9 | PE_TEX_4BPP << 7 | 2 << 5 | 1 << 4 | 7));
    assert(pe_tex_face_clut(&at, 4, 0) == (304 << 6 | 48) && pe_tex_face_clut(&at, 0, 3) == (300 << 6 | 51));
    assert(pe_tex_tpage_col(at.tpage, -1) == (at.tpage ^ 1) && pe_tex_clut_row(at.clut_base, -1) == (299 << 6 | 48));
}

int main(void) {
    test_every_depth_lands_where_it_says();
    test_banks_fill_in_turn_and_empty();
    test_large_textures_pack_tightly();
    test_small_textures_share_pages();
    test_each_scope_ends_the_shorter_ones();
    test_an_old_handle_stays_dead();
    test_a_failed_upload_leaves_nothing();
    test_wrong_requests_are_refused_with_the_reason();
    test_other_versions_of_the_structs();
    test_a_list_of_what_is_held();
    test_moving_a_face();
    puts("pe_tex_mgr_test: all tests passed");
    return 0;
}
