/* A worn skin's texture in an extra page: what is asked for, where its faces end up, and the model as built
 * whenever there is no place, so that its TIMs can go over Aya's. */
#include <assert.h>
#include <stdio.h>
#include "../mods/pe_wardrobe/adapters/pe1/pe1_skin_texture.h"
Pe1GameState g_GameState;
FieldActor *g_PlayerEntity;
void pe_log(const char *tag, const char *fmt, ...) { (void)tag; (void)fmt; }

static PeTexRequest s_asked;
static uint16_t s_asked_pixels[PE_SKIN_PAGE_W * PE_SKIN_PAGE_H * 4];
static uint16_t s_asked_cluts[PE_SKIN_PAL_W * PE_SKIN_PAL_ROWS * 4];
static PeTexHandle s_live, s_next = 1;
static int s_full, s_absent, s_second;
static PeTexHandle test_alloc(const PeTexRequest *req, PeTexPlacement *out) {
    if (s_full) return PE_TEX_INVALID;
    assert(!s_live);
    s_asked = *req;
    if (req->pixels && req->tex_w > 0 && req->tex_h > 0) {
        const size_t n = (size_t)req->tex_w * (size_t)req->tex_h;
        assert(n <= sizeof s_asked_pixels / sizeof *s_asked_pixels);
        memcpy(s_asked_pixels, req->pixels, n * sizeof *s_asked_pixels);
        s_asked.pixels = s_asked_pixels;
    }
    if (req->cluts && req->clut_count > 0) {
        const size_t n = (size_t)req->clut_count * PE_SKIN_PAL_W;
        assert(n <= sizeof s_asked_cluts / sizeof *s_asked_cluts);
        memcpy(s_asked_cluts, req->cluts, n * sizeof *s_asked_cluts);
        s_asked.cluts = s_asked_cluts;
    }
    out->tpage = (uint16_t)((s_second ? 3 : 2) << 9 | 0x80 | (s_second ? 0x12 : 5));   /* 8 bits, as asked */
    out->clut_base = s_second ? 17 << 6 : 400 << 6;
    return s_live = s_next++;
}
static int test_get(PeTexHandle h, PeTexPlacement *out) { (void)out; return h == s_live ? 0 : -1; }
static void test_release(PeTexHandle h) { if (h == s_live) s_live = PE_TEX_INVALID; }
static const PeTexApi s_api = {.alloc = test_alloc, .get = test_get, .release = test_release};
const void *pe_service_get(const char *name, int version) {
    assert(!strcmp(name, PE_TEX_SERVICE) && version == PE_TEX_SERVICE_VERSION);
    return s_absent ? NULL : &s_api;
}

static void put(u8 *b, u32 at, u32 v) { memcpy(b + at, &v, 4); }
static u32 rect(u32 x, u32 y, u32 w) { return y << 21 | x << 10 | w; }

enum { QUADS = 2, TRIS = 3, PARTS = 2, VERTS = 4, MODEL_AT = 128 };
static u8 s_model[4096], s_built[4096], s_tims[40000];
static const u16 k_page[QUADS + TRIS] = {31, 31 | 0x20, 31, 31 | 0x40, 31};
static const u16 k_clut[QUADS + TRIS] = {448 << 6, 448 << 6 | 15, 449 << 6 | 3, 449 << 6, 448 << 6 | 7};

static u8 s_two[sizeof s_tims + PE_SKIN_PAGE_BYTES + PE_SKIN_PAGES_END];

/* A skin as the packer writes it. */
static PeSkin build(void) {
    PeSkin k = {.model = {s_model, sizeof s_model}, .tex = {s_tims, sizeof s_tims}, .pages = 1};
    RenderObjectHeader h = {.part_count = PARTS, .vertex_count = VERTS, .packet34_count = QUADS, .packet28_count = TRIS, .matrix_command_bytes = 5};
    unsigned q, t;
    u8 *uv;
    memset(s_model, 0xEE, sizeof s_model);
    memset(s_tims, 0, sizeof s_tims);
    put(s_model, 4, 8);
    put(s_model, 8 + 12, 1u << 22 | 64);
    put(s_model, 64 + 4, MODEL_AT);
    memcpy(s_model + MODEL_AT, &h, sizeof h);
    assert((uv = pe_skin_faces(&k.model, &q, &t)) && q == QUADS && t == TRIS);
    assert(uv == s_model + MODEL_AT + sizeof h + PARTS * 12 + VERTS * 12 + (QUADS + TRIS) * sizeof(RenderPrimitiveDescriptor) + 7 * 8 + 8);
    for (unsigned i = 0; i < QUADS + TRIS; ++i) {
        memcpy(pe_skin_face(uv, q, i) + 2, &k_clut[i], 2);
        memcpy(pe_skin_face(uv, q, i) + 6, &k_page[i], 2);
    }
    memcpy(s_built, s_model, sizeof s_model);
    put(s_tims, 4, 8);
    put(s_tims, 8 + 0x28, 3u << 22 | 64);
    const u32 pal = 256 + 64 * 255 * 2, last = pal + 1024;
    put(s_tims, 64 + 4, 255u << 24 | 256), put(s_tims, 64 + 8, rect(960, 256, 64));
    put(s_tims, 84 + 4, 2u << 24 | pal), put(s_tims, 84 + 8, rect(0, 448, 256));
    put(s_tims, 104 + 4, 1u << 24 | last), put(s_tims, 104 + 8, rect(960, 511, 64));
    for (u32 i = 0; i < 64 * 256; ++i) { const u16 v = (u16)(i + 1); memcpy(s_tims + (i < 64 * 255 ? 256 + i * 2 : last + (i - 64 * 255) * 2), &v, 2); }
    for (u32 i = 0; i < 512; ++i) { const u16 v = (u16)(0x8000 | i); memcpy(s_tims + pal + i * 2, &v, 2); }
    return k;
}

static void check_at(PeSkin *k, unsigned page, unsigned clut_row) {
    unsigned q, t;
    u8 *uv = pe_skin_faces(&k->model, &q, &t);
    for (unsigned i = 0; i < q + t; ++i) {
        u16 p, c;
        memcpy(&p, pe_skin_face(uv, q, i) + 6, 2);
        memcpy(&c, pe_skin_face(uv, q, i) + 2, 2);
        assert(p == (page | (k_page[i] & 0x60)));             /* its own depth (4 bits) and blending */
        assert(c == ((clut_row + (k_clut[i] >> 6) - 448) << 6 | (k_clut[i] & 63)));
        memcpy(pe_skin_face(uv, q, i) + 6, &k_page[i], 2);    /* and nothing else of the model changed */
        memcpy(pe_skin_face(uv, q, i) + 2, &k_clut[i], 2);
    }
    assert(!memcmp(s_model, s_built, sizeof s_model));
    assert(pe_skin_point_faces(k, &(PeTexPlacement){.tpage = (u16)page, .clut_base = (u16)(clut_row << 6)}));
}

int main(void) {
    PeSkin k = build();
    assert(pe_skin_texture_take(&k) && k.texture.handle == s_live);
    assert(s_asked.tex_w == 64 && s_asked.tex_h == 256 && s_asked.clut_count == 2 && s_asked.bpp == PE_TEX_8BPP);
    assert(!s_asked.flags && s_asked.scope == PE_TEX_SCOPE_SESSION);
    for (unsigned i = 0; i < 64 * 256; ++i) assert(s_asked.pixels[i] == i + 1);
    for (unsigned i = 0; i < 512; ++i) assert(s_asked.cluts[i] == (0x8000 | i));
    check_at(&k, 2 << 9 | 5, 400);
    const PeTexHandle first = k.texture.handle;
    assert(pe_skin_texture_take(&k) && k.texture.handle == first);    /* worn already */

    /* A save was loaded: the manager let go, and the next load gets another place. */
    s_live = PE_TEX_INVALID;
    assert(!pe_tex_held(&k.texture));
    s_second = 1;
    assert(pe_skin_texture_take(&k) && k.texture.handle != first);
    check_at(&k, 3 << 9 | 0x12, 17);

    /* Taken off and put on again with no place left, then with no such service: as built. */
    pe_skin_texture_release(&k);
    assert(!s_live && !k.texture.handle);
    s_full = 1;
    assert(!pe_skin_texture_take(&k) && !memcmp(s_model, s_built, sizeof s_model));
    s_full = 0;
    assert(pe_skin_texture_take(&k));
    pe_skin_texture_forget(&k);
    assert(!s_live && !k.faces);
    k = build();
    s_absent = 1;
    assert(!pe_skin_texture_take(&k) && !memcmp(s_model, s_built, sizeof s_model));
    s_absent = 0;

    /* A face or a TIM somewhere else, or a file cut short: not moved, and the place given back. */
    unsigned q, t;
    u8 *uv = pe_skin_faces(&k.model, &q, &t);
    const u16 elsewhere = 30, row450 = 450 << 6, own_page = 31, own_clut = k_clut[4];
    memcpy(pe_skin_face(uv, q, 4) + 6, &elsewhere, 2);
    assert(!pe_skin_texture_take(&k) && !s_live && !k.faces);
    memcpy(pe_skin_face(uv, q, 4) + 6, &own_page, 2);
    memcpy(pe_skin_face(uv, q, 4) + 2, &row450, 2);
    assert(!pe_skin_texture_take(&k) && !s_live && !k.faces);
    memcpy(pe_skin_face(uv, q, 4) + 2, &own_clut, 2);
    assert(!memcmp(s_model, s_built, sizeof s_model));
    put(s_tims, 104 + 8, rect(896, 511, 64));
    assert(!pe_skin_texture_take(&k));
    put(s_tims, 104 + 8, rect(960, 511, 64));
    k.tex.size = 2000;
    assert(!pe_skin_texture_take(&k));
    k.tex.size = sizeof s_tims;
    k.model.size = (u32)(uv - s_model) + 20;
    assert(!pe_skin_texture_take(&k) && !s_live);
    k.model.size = sizeof s_model;
    assert(pe_skin_texture_take(&k));
    pe_skin_texture_forget(&k);

    /* Two pages: side by side with their palette rows in turn, each face on its own page's. */
    k = build();
    memcpy(s_two, s_tims, sizeof s_tims);
    for (u32 i = 0; i < PE_SKIN_PAGE_BYTES / 2; ++i) { const u16 v = (u16)(0x4000 + i % 0x3000); memcpy(s_two + sizeof s_tims + i * 2, &v, 2); }
    memcpy(s_two + sizeof s_two - 8, "PEXT\1\0\0", 8);
    assert(pe_skin_pages(s_tims, sizeof s_tims) == 1 && pe_skin_pages(s_two, sizeof s_two) == 2);
    k.tex.data = s_two, k.tex.size = sizeof s_two, k.pages = 2;
    const u16 second = 30 | 0x20, second_clut = 451 << 6 | 9;
    uv = pe_skin_faces(&k.model, &q, &t);
    memcpy(pe_skin_face(uv, q, 3) + 6, &second, 2);
    assert(!pe_skin_texture_take(&k) && !s_live);              /* page 1 with page 0's palettes */
    memcpy(pe_skin_face(uv, q, 3) + 2, &second_clut, 2);
    s_second = 0;
    assert(pe_skin_texture_take(&k) && s_asked.tex_w == 128 && s_asked.tex_h == 256 && s_asked.clut_count == 4);
    for (int i = 0; i < 5; ++i) {
        u16 p, c;
        memcpy(&p, pe_skin_face(uv, q, (unsigned)i) + 6, 2);
        memcpy(&c, pe_skin_face(uv, q, (unsigned)i) + 2, 2);
        assert(p == (2 << 9 | (i == 3 ? 6 | 0x20 : 5 | (k_page[i] & 0x60))));
        assert(c == (i == 3 ? 403 << 6 | 9 : ((400 + (k_clut[i] >> 6) - 448) << 6 | (k_clut[i] & 63))));
    }
    pe_skin_texture_forget(&k);
    uint16_t *px = pe_skin_pixels(&k.tex, 2);
    assert(px && px[0] == 1 && px[63] == 64 && px[64] == 0x4000 && px[128] == 65 && px[128 + 64] == 0x4000 + 64);
    assert(px[128 * 256] == 0x8000 && px[128 * 256 + 512] == 0x4000 + PE_SKIN_PAGE_HALFWORDS % 0x3000);
    free(px);
    assert(!pe_skin_pixels(&k.tex, 1));                        /* a file that disagrees with the skin */
    s_two[sizeof s_two - 4] = 3;
    assert(!pe_skin_pages(s_two, sizeof s_two));               /* more pages than it holds */
    puts("Passed skin texture tests: extra page, faces, reload, no place, refused files, and two pages.");
    return 0;
}
