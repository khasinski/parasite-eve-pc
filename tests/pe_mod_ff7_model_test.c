/* Final Fantasy VII's people (mods/pe_src_ff7/pe_src_ff7_model.c) and colour faces
 * (pe_imp_bake.c, model.bin v3).
 *   bake      flat faces share a tile, shaded faces get their gradient, textured faces keep
 *             their place; the copy has no colour faces left
 *   battle    a made-up Cloud-shaped battle model: bones in RE2's order, the right side on -x,
 *             a toe's faces in the foot's part, the face texture's palette, posed at frame 0;
 *             fits as a costume with its colour faces baked; v3 round trip; cut copies refused
 *   field     the same for a made-up field model
 *   weapons   made-up weapon sections after a battle model's face (pe_src_ff7_weapon.c): both forms
 *             read, the slot ids, a repeated slot and a faceless one passed over, each turned into
 *             the neutral frame (no mirror: faces still face out) at its owner's scale, described,
 *             fitted as a prop with its colours baked; cut copies refused, never read past
 *   disc      with PE_TEST_FF7_DISC (FF7 disc 1 .cue): the disc scanned, Cloud's battle and field
 *             models catalogued and fitted as costumes; with PE_TEST_DISC (Parasite Eve disc 1 .cue)
 *             too, both built as costumes into pe-ff7-model-test/ (PE_TEST_FF7_SKINS: a packs folder
 *             to put them in, as the Wardrobe loads them) */
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pe_imp.h"
#include "pe_imp_fit.h"
#include "pe_imp_internal.h"
#include "pe_src_ff7.h"
#ifdef PE_FF7_SKIN_BUILD
#include "pe_costume_check.h"
#include "pe_imp_pe.h"
#include "pe_skin_build.h"
#endif

#ifndef PE_SOURCE_DIR
#define PE_SOURCE_DIR "."
#endif

static uint8_t buf[1 << 16];
static uint32_t at;
static void u8(unsigned v) { buf[at++] = (uint8_t)v; }
static void u16(unsigned v) { u8(v & 255), u8(v >> 8 & 255); }
static void u32(uint32_t v) { u16(v & 0xffff), u16(v >> 16); }
static void put16(uint32_t where, unsigned v) { buf[where] = (uint8_t)v, buf[where + 1] = (uint8_t)(v >> 8); }
static void put32(uint32_t where, uint32_t v) { for (int i = 0; i < 4; i++) buf[where + (uint32_t)i] = (uint8_t)(v >> 8 * i); }
static void align4(void) { while (at & 3) u8(0); }

static const int16_t k_human[15] = {-1, 0, 1, 2, 3, 1, 5, 6, 0, 0, 9, 10, 0, 12, 13};

static uint32_t faces_of(const PeImpModel *m, int colour) {
    uint32_t c = 0;
    for (uint32_t p = 0; p < m->parts; p++)
        for (uint32_t i = 0; i < m->part[p].tris + m->part[p].quads; i++) {
            const PeImpFace *f = i < m->part[p].tris ? &m->part[p].tri[i] : &m->part[p].quad[i - m->part[p].tris];
            c += (f->page == PE_IMP_PAGE_COLOUR) == colour;
        }
    return c;
}

/* ---- bake ---- */
static void test_bake(void) {
    PeImpModel m;
    memset(&m, 0, sizeof m);
    m.bones = 1, m.parts = 1;
    m.parent = malloc(sizeof *m.parent), m.parent[0] = -1;
    m.rel = calloc(1, sizeof *m.rel), m.pos = calloc(1, sizeof *m.pos);
    m.part = calloc(1, sizeof *m.part);
    m.part[0].tris = 4, m.part[0].tri = calloc(4, sizeof(PeImpFace));
    m.w = 100, m.h = 10, m.image = calloc(100 * 10, 1), m.image[5] = 7;
    m.pal_rows = 1, m.pal = calloc(1, sizeof *m.pal), m.pal[0][7] = 0x1234;
    PeImpFace *t = m.part[0].tri;
    for (int i = 0; i < 4; i++) t[i].v[1][0] = 100, t[i].v[2][1] = 100;          /* not flat */
    t[0].page = 0x0083, t[0].clut = 0, t[0].uv[0][0] = 5;                     /* textured, page 3 */
    for (int i = 1; i < 4; i++) t[i].page = PE_IMP_PAGE_COLOUR;
    for (int k = 0; k < 3; k++) t[1].rgb[k][0] = 255, t[2].rgb[k][0] = 255;   /* two flat reds */
    t[3].rgb[0][2] = 255, t[3].rgb[1][1] = 255, t[3].rgb[2][0] = 255;         /* blue, green, red */
    uint32_t baked = 0;
    char why[160];
    assert(pe_imp_model_has_colour(&m));
    assert(!pe_imp_bake_colour(&m, &baked, why, sizeof why));
    assert(baked == 3 && !pe_imp_model_has_colour(&m));
    assert(t[0].page == 0x0083 && t[0].uv[0][0] == 5 && m.image[5] == 7 && m.pal[0][7] == 0x1234);   /* kept */
    assert((t[1].page & 15) == 4 && t[1].page == 0x0084);                     /* the page after the picture */
    assert(!memcmp(t[1].uv, t[2].uv, sizeof t[1].uv));                         /* one tile for both reds */
    assert(memcmp(t[1].uv, t[3].uv, sizeof t[1].uv));
    assert(m.pal_rows == 2 && t[1].clut >> 6 == 1);
    /* the texel under each corner of the shaded face is that corner's colour */
    static const uint16_t want[3] = {0x7c00, 0x03e0, 0x001f};
    for (int k = 0; k < 3; k++) {
        uint32_t x = (t[3].page & 15u) * 128 - 3 * 128 + t[3].uv[k][0], y = t[3].uv[k][1];
        assert(x < m.w && y < m.h);
        assert(m.pal[t[3].clut >> 6][m.image[y * m.w + x]] == want[k]);
    }
    pe_imp_model_free(&m);
}

/* ---- a made-up battle model: Cloud's 23 bones ---- */
static const int k_bparent[23] = {0, 1, 2, 1, 4, 5, 6, 7, 1, 9, 10, 11, 12, 0, 14, 15, 16, 17, 0, 19, 20, 21, 22};
static const int k_blen[23] = {-40, -160, -140, -140, -60, -130, -110, -80, -140, -60, -130, -110, -80,
                               -40, -270, -250, -80, -100, -40, -270, -250, -80, -100};
static const int k_bmesh[23] = {1, 1, 1, 0, 0, 1, 1, 1, 0, 0, 1, 1, 1, 0, 1, 1, 1, 1, 0, 1, 1, 1, 1};

typedef struct { uint8_t *b; uint32_t bit; } BitW;
static void wbits(BitW *w, int v, int n) {
    for (int i = n - 1; i >= 0; i--, w->bit++)
        if ((unsigned)v >> i & 1) w->b[w->bit >> 3] |= (uint8_t)(0x80 >> (w->bit & 7));
}

static int s_twist;                    /* the chest turned this much over the hips, the head back by half */
static int s_weapons;                  /* weapon sections after the face, each written by s_weapon(slot) */
static void (*s_weapon)(int slot);
static uint32_t battle_fixture(int corrupt_layout) {
    memset(buf, 0, sizeof buf);
    at = 0;
    const uint32_t sections = 4 + (uint32_t)s_weapons;
    u32(sections);
    for (uint32_t i = 0; i < sections; i++) u32(0);
    /* 0: skeleton */
    uint32_t s0 = at;
    put32(4, s0);
    u32(23), u32(0), u32(0);
    uint32_t table = at;
    at += 8 * 23;
    for (int k = 0; k < 23; k++) {
        put16(table + 8 * (uint32_t)k, (unsigned)(corrupt_layout && k == 22 ? 0 : k_bparent[k]));
        put16(table + 8 * (uint32_t)k + 2, (unsigned)(uint16_t)k_blen[k]);
        if (!k_bmesh[k]) continue;
        put32(table + 8 * (uint32_t)k + 4, at - s0);
        int head = k == 2;
        u32(head ? 32 : 24);                                  /* vertex bytes */
        int16_t v[4][3] = {{0, 0, 0}, {30, 0, (int16_t)(k_blen[k] / 2)}, {-30, 0, (int16_t)(k_blen[k] / 2)}, {0, 30, (int16_t)k_blen[k]}};
        for (int i = 0; i < (head ? 4 : 3); i++) u16((uint16_t)v[i][0]), u16((uint16_t)v[i][1]), u16((uint16_t)v[i][2]), u16(0);
        /* textured triangles: the head has one (CLUT row 481: the TIM's second) */
        u16(head ? 1 : 0), u16(0);
        if (head) u16(0), u16(8), u16(16), u16(0), u8(1), u8(2), u16(481u << 6), u8(3), u8(1), u8(2), u8(3);
        u16(0), u16(0);                                       /* textured quads */
        u16(1), u16(0);                                       /* a colour triangle */
        u16(0), u16(8), u16(16), u16(0);
        for (int j = 0; j < 3; j++) u8(10u * (unsigned)k), u8(20u * (unsigned)j), u8(200), u8(0x30);
        u16(head ? 1 : 0), u16(0);                            /* colour quads */
        if (head) {
            u16(0), u16(8), u16(16), u16(24);
            for (int j = 0; j < 4; j++) u8(250), u8(250), u8(10), u8(0x38);
        }
    }
    /* 1: settings (unread; test_battle_tim points at this 4 x 4 image header) */
    put32(8, at), u32(12 + 32), u32(0), u16(4), u16(4);
    /* 2: the first animation: 1 frame, key 0 */
    uint32_t a = at;
    put32(12, a);
    u16(1), u16(0), u8(0);
    BitW w = {buf + at, 0};
    wbits(&w, 0, 16), wbits(&w, -500, 16), wbits(&w, 0, 16);
    wbits(&w, -1024, 12), wbits(&w, 0, 12), wbits(&w, 0, 12);    /* the root: stood up */
    for (int k = 0; k < 23; k++) {
        int r[3] = {0, 0, 0};
        /* battle models face -x: their sides are along z, spread by turns about x */
        if (k == 13 || k == 18) r[0] = k == 13 ? 2048 + 200 : 2048 - 200;  /* legs down, apart */
        if (k == 4 || k == 9) r[0] = k == 4 ? 1024 : -1024;                /* shoulders out */
        if (k == 1 || k == 2) r[2] = k == 1 ? s_twist : -s_twist / 2;
        for (int c = 0; c < 3; c++) wbits(&w, r[c], 12);
    }
    at += (w.bit + 7) / 8;
    put16(a + 2, at - a - 5);
    align4();
    /* 3: the TIM: 4-bit, CLUTs at (0, 480) 16 x 2, 16 x 4 pixels at (320, 0) */
    put32(16, at);
    u32(0x10), u32(8);
    u32(12 + 64), u16(0), u16(480), u16(16), u16(2);
    for (int i = 0; i < 32; i++) u16(i == 16 + 3 ? 0x7fff : 0x0010 + (unsigned)i);
    u32(12 + 32), u16(320), u16(0), u16(4), u16(4);
    for (int i = 0; i < 32; i++) u8(0x33);
    for (int i = 0; i < s_weapons; i++) {             /* 4..: the weapons */
        align4();
        put32(4 + 4 * (4 + (uint32_t)i), at);
        s_weapon(i);
    }
    return at;
}

static void check_people(const PeImpModel *m, uint32_t colour, uint32_t textured) {
    assert(m->bones == 15 && m->parts == 15);
    for (int b = 0; b < 15; b++) assert(m->parent[b] == k_human[b]);
    assert(faces_of(m, 1) == colour && faces_of(m, 0) == textured);
    assert(m->pos[9][0] < m->pos[12][0]);                     /* the right arm on -x */
    assert(m->pos[2][0] < m->pos[5][0]);                      /* the right leg too */
    assert(m->pos[8][1] < m->pos[0][1] && m->pos[0][1] < m->pos[4][1]);   /* head above chest above foot (y down) */
}

static void fit_and_round_trip(const PeImpModel *m, const char *id, const char *folder) {
    PeImpModel out, back;
    PeImpFitInfo info;
    char why[200] = "";
    int rc = pe_imp_fit_model(m, id, PE_IMP_USE_COSTUME, &out, &info, why, sizeof why);
    if (rc) fprintf(stderr, "%s: %s\n", id, why);
    assert(!rc && info.person && info.baked_colour == faces_of(m, 1) && !pe_imp_model_has_colour(&out));
    printf("  %s: height %d, %u faces, %u baked from colour, %u pages\n", id, (int)info.height, (unsigned)info.faces,
           (unsigned)info.baked_colour, (unsigned)info.pages);
    pe_imp_model_free(&out);
    assert(!pe_imp_mkdirs(folder));
    assert(!pe_imp_model_save(m, folder, why, sizeof why));
    assert(!pe_imp_model_load(folder, &back, why, sizeof why));
    assert(faces_of(&back, 1) == faces_of(m, 1));
    for (uint32_t p = 0; p < m->parts; p++)
        for (uint32_t i = 0; i < m->part[p].tris; i++) assert(!memcmp(&m->part[p].tri[i], &back.part[p].tri[i], sizeof(PeImpFace)));
    pe_imp_model_free(&back);
}

/* block sizes near 4 GiB: at + size wraps past the end check, so a larger palette or picture than
 * the file holds would be read */
static void test_battle_tim(void) {
    PeImpModel m;
    char why[200] = "";
    uint32_t size = battle_fixture(0), settings = buf[8] | (uint32_t)buf[9] << 8, tim = buf[16] | (uint32_t)buf[17] << 8;
    put32(tim + 8 + 12 + 64, 0xFFFFFFF0u), put16(tim + 8 + 12 + 64 + 8, 256), put16(tim + 8 + 12 + 64 + 10, 256);
    assert(ff7_battle_parse(buf, size, &m, why, sizeof why) == -1 && strstr(why, "no texture"));
    size = battle_fixture(0);
    put32(tim + 8, settings - (tim + 8)), put16(tim + 8 + 8, 256), put16(tim + 8 + 10, 4);
    assert(ff7_battle_parse(buf, size, &m, why, sizeof why) == -1 && strstr(why, "no texture"));
}

/* Whether the head's textured faces, its eyes and mouth, look straight ahead of the hips: the cosine. */
static double looks_ahead(const PeImpModel *m) {
    const double hx = m->pos[5][0] - m->pos[2][0], hz = m->pos[5][2] - m->pos[2][2];
    double x = 0, z = 0;
    for (int k = 0; k < 2; k++)
        for (uint32_t i = 0; i < (k ? m->part[8].quads : m->part[8].tris); i++) {
            const PeImpFace *f = &(k ? m->part[8].quad : m->part[8].tri)[i];
            if (f->page != PE_IMP_PAGE_COLOUR) x += f->n[0][0], z += f->n[0][2];
        }
    return fabs(x * hz - z * hx) / (hypot(x, z) * hypot(hx, hz));
}

/* A fighting stance is undone: chest, arms and head end up where they are with no twist. */
static void test_battle_stance(void) {
    PeImpModel straight, m;
    char why[200] = "";
    uint32_t size = battle_fixture(0);
    assert(!ff7_battle_parse(buf, size, &straight, why, sizeof why));
    for (s_twist = -800; s_twist <= 800; s_twist += 400) {
        size = battle_fixture(0);
        assert(!ff7_battle_parse(buf, size, &m, why, sizeof why));
        for (int b = 0; b < 15; b++) for (int c = 0; c < 3; c++) assert(abs(m.pos[b][c] - straight.pos[b][c]) <= 3);
        assert(looks_ahead(&m) > 0.99);
        pe_imp_model_free(&m);
    }
    s_twist = 0;
    pe_imp_model_free(&straight);
}

static void test_battle(void) {
    uint32_t size = battle_fixture(0);
    PeImpModel m;
    char why[200] = "";
    int rc = ff7_battle_parse(buf, size, &m, why, sizeof why);
    if (rc) fprintf(stderr, "battle: %s\n", why);
    assert(!rc);
    check_people(&m, 18, 1);
    /* the toe (bone 17 or 22) went to a foot part: two faces there */
    assert(m.part[4].tris == 2 && m.part[7].tris == 2);
    /* the head's textured face: page 0, the only palette row used, 16 colours of the second CLUT */
    const PeImpFace *f = &m.part[8].tri[0];
    assert(f->page == 0x0080 && f->clut == 0 && m.pal_rows == 1 && m.pal[0][3] == 0x7fff);
    assert(m.w == 16 && m.h == 4 && m.image[0] == 3);
    fit_and_round_trip(&m, "ff7:battle/test", "pe-ff7-model-test/battle");
    pe_imp_model_free(&m);
    /* every cut copy is refused, never read past */
    for (uint32_t cut = 0; cut < size; cut += 7) {
        PeImpModel c;
        if (!ff7_battle_parse(buf, cut, &c, why, sizeof why)) pe_imp_model_free(&c);
    }
    size = battle_fixture(1);
    assert(ff7_battle_parse(buf, size, &m, why, sizeof why) == -2 && strstr(why, "not read yet"));
}

/* ---- a made-up field model: the 22 bones of Cloud, Barret and Cid ---- */
static const int k_fparent[22] = {-1, 0, 1, 2, 1, 4, 5, 6, 7, 1, 9, 10, 11, 12, 0, 14, 15, 16, 0, 18, 19, 20};
static const int k_flen[22] = {0, 0, -50, -150, -50, -150, -70, -80, -140, -50, -150, -70, -80, -140, 0, -60, -160, -230, 0, -60, -160, -230};
static const int k_fpart[22] = {0, 1, 1, 1, 0, 0, 1, 1, 1, 0, 0, 1, 1, 1, 0, 1, 1, 1, 0, 1, 1, 1};

static uint32_t field_fixture(void) {
    memset(buf, 0, sizeof buf);
    at = 8;
    const uint32_t P = 0x80000000u;
    uint32_t sk = at;
    for (int k = 0; k < 22; k++) u16((uint16_t)k_flen[k]), u8((uint8_t)k_fparent[k]), u8((unsigned)k_fpart[k]);
    uint32_t hd = at;
    put32(4, hd);
    at += 36;
    int parts = 0;
    for (int k = 0; k < 22; k++) parts += k_fpart[k];
    buf[hd] = 0x01, buf[hd + 1] = 0xff, buf[hd + 2] = 22, buf[hd + 3] = (uint8_t)parts, buf[hd + 4] = 1;
    put32(hd + 28, P + sk);
    uint32_t parts_at = at;
    put16(hd + 24, parts_at - (hd + 36));
    at += 32 * (uint32_t)parts;
    uint32_t anim = at;
    put16(hd + 26, anim - (hd + 36));
    at += 16;
    uint32_t data = at;
    u32(0);
    for (int k = 0; k < 22; k++) {
        int r[3] = {0, 0, 0};
        if (k == 0) r[0] = -1024;
        if (k == 14 || k == 18) r[0] = 2048, r[1] = k == 14 ? 192 : -192;
        if (k == 5 || k == 10) r[1] = k == 5 ? 1024 : -1024;
        u8(0);
        for (int c = 0; c < 3; c++) u8((unsigned)(r[c] >> 4) & 255);
        u8(0xff), u8(k ? 0xff : 0), u8(0xff), u8(0);
    }
    uint32_t statics = at - data;
    u16((uint16_t)-400);
    align4();
    put16(anim, 1), buf[anim + 2] = 22, buf[anim + 4] = 1;
    put16(anim + 8, statics), put16(anim + 10, statics + 2);
    put32(anim + 12, P + data);
    int pi = 0;
    for (int k = 0; k < 22; k++) {
        if (!k_fpart[k]) continue;
        uint32_t h = parts_at + 32 * (uint32_t)pi++, d = at;
        int head = k == 3, nv = head ? 4 : 3;
        buf[h] = 1, buf[h + 1] = (uint8_t)k, buf[h + 2] = (uint8_t)nv;
        buf[h + 4 + 6] = 1;                                   /* a Gouraud triangle */
        if (head) buf[h + 4 + 5] = 1;                         /* and a flat quad */
        put16(h + 14, 4 + 8 * (uint32_t)nv);
        put32(h + 24, P + d);
        u32(0);
        int16_t v[4][3] = {{0, 0, 0}, {30, 0, (int16_t)(k_flen[k] / 2)}, {-30, 0, (int16_t)(k_flen[k] / 2)}, {0, 30, -40}};
        for (int i = 0; i < nv; i++) u16((uint16_t)v[i][0]), u16((uint16_t)v[i][1]), u16((uint16_t)v[i][2]), u16(0);
        if (head) { u8(0), u8(1), u8(2), u8(3), u8(200), u8(150), u8(100), u8(0x28); }    /* F4: 8 bytes */
        u8(0), u8(1), u8(2), u8(0);                                                      /* G3: 16 bytes */
        for (int j = 0; j < 3; j++) u8(10u * (unsigned)k), u8(40u * (unsigned)j), u8(90), u8(0x30);
    }
    put32(0, at);
    return at;
}

static void test_field(void) {
    uint32_t size = field_fixture();
    PeImpModel m;
    char why[200] = "";
    int rc = ff7_field_parse(buf, size, NULL, 0, -1, &m, why, sizeof why);
    if (rc) fprintf(stderr, "field: %s\n", why);
    assert(!rc);
    check_people(&m, 16, 0);
    assert(m.part[8].quads == 1 && m.part[8].quad[0].rgb[3][0] == 200);
    fit_and_round_trip(&m, "ff7:field/test", "pe-ff7-model-test/field");
    pe_imp_model_free(&m);
    for (uint32_t cut = 0; cut < size; cut += 5) {
        PeImpModel c;
        if (!ff7_field_parse(buf, cut, NULL, 0, -1, &c, why, sizeof why)) pe_imp_model_free(&c);
    }
}

/* ---- the disc ---- */
#ifdef PE_FF7_SKIN_BUILD
/* g_RenderNormalTable from the game's source, as the skin-build test reads it */
static int normal_table(int16_t out[240][4]) {
    FILE *f = fopen(PE_SOURCE_DIR "/src/main/render/object.c", "rb");
    if (!f) return -1;
    static char text[1 << 21];
    size_t n = fread(text, 1, sizeof text - 1, f);
    fclose(f);
    text[n] = 0;
    char *p = strstr(text, "g_RenderNormalTable[240] = {");
    if (!p) return -1;
    p = strchr(p, '{') + 1;
    for (int i = 0; i < 240; i++) {
        int x, y, z, w;
        p = strchr(p, '{');
        if (!p || sscanf(p, "{%d,%d,%d,%d}", &x, &y, &z, &w) != 4) return -1;
        out[i][0] = (int16_t)x, out[i][1] = (int16_t)y, out[i][2] = (int16_t)z, out[i][3] = (int16_t)w;
        p++;
    }
    return 0;
}
#endif

/* How much of the body's surface faces away from its inside, -1 to 1: below 0 it is inside out. */
static double faces_out(const PeImpModel *m) {
    double out = 0, all = 0;
    for (uint32_t p = 0; p < m->parts; p++) {
        double mid[3] = {0, 0, 0};
        int n = 0;
        for (int pass = 0; pass < 2; pass++)
            for (uint32_t i = 0; i < m->part[p].tris + m->part[p].quads; i++) {
                const int quad = i >= m->part[p].tris;
                const PeImpFace *f = quad ? &m->part[p].quad[i - m->part[p].tris] : &m->part[p].tri[i];
                double d = 0;
                if (!pass) {
                    for (int j = 0; j < 3 + quad; j++, n++) for (int c = 0; c < 3; c++) mid[c] += f->v[j][c];
                    continue;
                }
                for (int c = 0; c < 3; c++) d += f->n[0][c] * (f->v[0][c] - mid[c] / n);
                out += d, all += fabs(d);
            }
    }
    return all > 0 ? out / all : 0;
}

/* ---- weapons ---- */
/* A closed box of colour quads, outward as FF7 winds them ((c2 - c0) x (c1 - c0) points out), each
 * corner turned into the source's frame by `to`. Its vertex indexes start at `first`. */
typedef void (*ToSource)(const double n[3], int16_t out[3]);
static int16_t s_box_v[64][3];
static uint16_t s_box_q[64][4];
static int s_box_vs, s_box_qs;
static void box(const double lo[3], const double hi[3], ToSource to) {
    const int first = s_box_vs;
    double c[8][3];
    for (int k = 0; k < 8; k++) {
        for (int a = 0; a < 3; a++) c[k][a] = k >> a & 1 ? hi[a] : lo[a];
        to(c[k], s_box_v[s_box_vs++]);
    }
    for (int a = 0; a < 3; a++)
        for (int side = 0; side < 2; side++) {
            const int u = (a + 1) % 3, v = (a + 2) % 3;
            int q[4] = {side << a, side << a | 1 << u, side << a | 1 << v, side << a | 1 << u | 1 << v};
            double e1[3], e2[3], nrm[3], out[3] = {0, 0, 0};
            for (int k = 0; k < 3; k++) e1[k] = c[q[2]][k] - c[q[0]][k], e2[k] = c[q[1]][k] - c[q[0]][k];
            nrm[0] = e1[1] * e2[2] - e1[2] * e2[1], nrm[1] = e1[2] * e2[0] - e1[0] * e2[2], nrm[2] = e1[0] * e2[1] - e1[1] * e2[0];
            out[a] = side ? 1 : -1;
            if (nrm[0] * out[0] + nrm[1] * out[1] + nrm[2] * out[2] < 0) { int t = q[1]; q[1] = q[2], q[2] = t; }
            for (int k = 0; k < 4; k++) s_box_q[s_box_qs][k] = (uint16_t)(first + q[k]);
            s_box_qs++;
        }
}
/* Box corners are in the neutral frame; `to` must be a turn for the test's faces to face out. */
static void mesh_of_boxes(void) {
    u32(8u * (uint32_t)s_box_vs);
    for (int i = 0; i < s_box_vs; i++) u16((uint16_t)s_box_v[i][0]), u16((uint16_t)s_box_v[i][1]), u16((uint16_t)s_box_v[i][2]), u16(0);
    u16(0), u16(0), u16(0), u16(0), u16(0), u16(0);       /* no textured faces, no colour triangles */
    u16((unsigned)s_box_qs), u16(0);
    for (int i = 0; i < s_box_qs; i++) {
        for (int k = 0; k < 4; k++) u16(8u * s_box_q[i][k]);
        for (int k = 0; k < 4; k++) u8(200), u8(40u * (unsigned)k), u8(30), u8(0x38);
    }
    s_box_vs = s_box_qs = 0;
}

/* Cloud's sword, as a lone mesh: in the source its blade runs along +x to the tip at 500, its pommel
 * at -60, 60 wide along z and 10 thick along y, its axis 40 along z from the hand's origin. */
static void sword_src(const double n[3], int16_t o[3]) { o[0] = (int16_t)n[0], o[1] = (int16_t)n[1], o[2] = (int16_t)n[2]; }
static void cloud_weapon(int slot) {
    if (slot == 2) {                                   /* vertices but no faces: passed over */
        u32(24);
        for (int i = 0; i < 3; i++) u16(10), u16(20), u16(30), u16(0);
        for (int k = 0; k < 4; k++) u16(0), u16(0);
        return;
    }
    if (slot == 3) u32(0), u16(0), u16((unsigned)-25 & 0xffff), u32(12);   /* as on the disc: the root alone, its mesh at 12 */
    const double lo[3] = {-60, -5, 10}, hi[3] = {slot == 3 ? 700 : 500, 5, 70};
    box(lo, hi, sword_src);
    mesh_of_boxes();                                   /* slots 0 and 1 the same: 1 passed over */
}

/* Vincent's gun, as a skeleton: two bones, the barrel, a sight and a catch on the first, the handle
 * on the second (40 along the first's z). Stored as the disc's are: barrel toward -z, top toward -y,
 * which is the neutral frame already. */
static void gun_src(const double n[3], int16_t o[3]) { o[0] = (int16_t)n[0], o[1] = (int16_t)n[1], o[2] = (int16_t)n[2]; }
static void gun_src_handle(const double n[3], int16_t o[3]) {
    const double m[3] = {n[0], n[1], n[2] - 40};     /* the second bone's mesh sits 40 further back */
    gun_src(m, o);
}
static void vincent_weapon(int slot) {
    (void)slot;
    const uint32_t s = at;
    u32(2), u32(0), u32(0);
    u16(0), u16(40), u32(0);                            /* bone 0: the root, 40 long */
    u16(1), u16(0), u32(0);                             /* bone 1: on bone 0 */
    put32(s + 12 + 4, at - s);
    const double blo[3] = {-12, -70, -420}, bhi[3] = {12, -40, 30};          /* the barrel, above the hand */
    const double slo[3] = {12, -66, -410}, shi[3] = {40, -60, -380};        /* a sight on its left, at the muzzle */
    const double clo[3] = {-40, -66, 0}, chi[3] = {-12, -60, 30};            /* a catch on its right, at the back */
    box(blo, bhi, gun_src), box(slo, shi, gun_src), box(clo, chi, gun_src);
    mesh_of_boxes();
    put32(s + 20 + 4, at - s);
    const double hlo[3] = {-10, 0, -20}, hhi[3] = {10, 80, 20};             /* the handle, through the hand */
    box(hlo, hhi, gun_src_handle);
    mesh_of_boxes();
}

/* A file as literal-only LZS, then a made-up disc of ENEMY6/<name>.LZS files */
static uint32_t lzs_literal(const uint8_t *in, uint32_t size, uint8_t *out) {
    uint32_t o = 4;
    for (uint32_t i = 0; i < size; i += 8) {
        out[o++] = 0xff;
        for (uint32_t k = i; k < i + 8 && k < size; k++) out[o++] = in[k];
    }
    out[0] = (uint8_t)(o - 4), out[1] = (uint8_t)((o - 4) >> 8), out[2] = (uint8_t)((o - 4) >> 16), out[3] = 0;
    return o;
}

static void iso_record(uint8_t *d, uint32_t pos, const char *name, unsigned len, unsigned extent, unsigned size, int dir) {
    unsigned record = 33 + len + !(len % 2);
    d[pos] = (uint8_t)record;
    for (int i = 0; i < 4; i++) d[pos + 2 + (uint32_t)i] = (uint8_t)(extent >> 8 * i), d[pos + 10 + (uint32_t)i] = (uint8_t)(size >> 8 * i);
    d[pos + 25] = dir ? 2 : 0;
    d[pos + 32] = (uint8_t)len;
    memcpy(d + pos + 33, name, len);
}

static double body_height_of_fixture(void) {
    PeImpModel m;
    char why[200];
    s_weapons = 0;
    assert(!ff7_battle_parse(buf, battle_fixture(0), &m, why, sizeof why));
    int32_t lo = 0, hi = 0;
    for (uint32_t b = 0; b < m.bones; b++) {
        if (!b || m.pos[b][1] < lo) lo = m.pos[b][1];
        if (!b || m.pos[b][1] > hi) hi = m.pos[b][1];
    }
    pe_imp_model_free(&m);
    return hi - lo;
}

static void range_of(const PeImpModel *m, int lo[3], int hi[3]) {
    for (int c = 0; c < 3; c++) lo[c] = 32767, hi[c] = -32768;
    for (uint32_t i = 0; i < m->part[0].tris + m->part[0].quads; i++) {
        const int quad = i >= m->part[0].tris;
        const PeImpFace *f = quad ? &m->part[0].quad[i - m->part[0].tris] : &m->part[0].tri[i];
        for (int j = 0; j < 3 + quad; j++)
            for (int c = 0; c < 3; c++) {
                if (f->v[j][c] < lo[c]) lo[c] = f->v[j][c];
                if (f->v[j][c] > hi[c]) hi[c] = f->v[j][c];
            }
    }
}

static void test_weapons(void) {
    const char *dir = "pe-ff7-model-test/weapons", *root = "pe-ff7-model-test/weapons/store", *image = "pe-ff7-model-test/weapons/ff7.iso";
    const double s = 3.0 * FF7_WEAPON_HEIGHT / body_height_of_fixture();
    char why[200] = "";
    enum { S = 2048, SECTORS = 80 };
    uint8_t *iso = calloc(SECTORS, S), *lzs = malloc(1 << 17);
    assert(iso && lzs);
    /* each file read directly first */
    static const struct { const char *name; int weapons; void (*w)(int); } files[2] = {
        {"CLOUD.LZS;1", 4, cloud_weapon}, {"VINSENT.LZS;1", 1, vincent_weapon}};
    uint32_t sector = 20, entry = 19 * S;
    memcpy(iso + 16 * S, "\1CD001\1", 7);
    memcpy(iso + 17 * S, "\377CD001\1", 7);
    iso_record(iso, 16 * S + 156, "\0", 1, 18, S, 1);
    iso_record(iso, 18 * S, "ENEMY6", 6, 19, S, 1);
    for (int i = 0; i < 2; i++) {
        s_weapons = files[i].weapons, s_weapon = files[i].w;
        const uint32_t size = battle_fixture(0);
        uint32_t first, count, where[16][2];
        assert(!ff7_weapon_slots(buf, size, &first, &count, where) && first == 4 && count == (uint32_t)files[i].weapons);
        PeImpModel m;
        int rc = ff7_weapon_mesh(buf + where[0][0], where[0][1] - where[0][0], s, i == 0, &m, why, sizeof why);
        if (rc) fprintf(stderr, "weapon %d: %s\n", i, why);
        assert(!rc && m.bones == 1 && m.parts == 1 && m.parent[0] == -1 && faces_of(&m, 1) == (i ? 24u : 6u));
        printf("  weapon %d: faces out %.2f\n", i, faces_out(&m));
        assert(faces_out(&m) > 0.2);              /* turned, never mirrored: a mirror would turn every face inward */
        int lo[3], hi[3];
        range_of(&m, lo, hi);
        printf("  weapon %d: x %d..%d, y %d..%d, z %d..%d (scale %.2f)\n", i, lo[0], hi[0], lo[1], hi[1], lo[2], hi[2], s);
        if (i == 0) {   /* the sword: tip ahead (-z) at 500, pommel behind at 60, gripped on its axis */
            assert(abs(lo[2] - (int)lround(-500 * s)) <= 2 && abs(hi[2] - (int)lround(60 * s)) <= 2);
            for (int c = 0; c < 2; c++) assert(abs(lo[c] + hi[c]) <= 2 && hi[c] <= (int)lround(30 * s) + 2);
        } else {        /* the gun: as designed, its handle not tilting it */
            static const double want_lo[3] = {-40, -70, -420}, want_hi[3] = {40, 80, 30};
            const double slack = 2;
            for (int c = 0; c < 3; c++)
                assert(fabs(lo[c] - want_lo[c] * s) <= slack && fabs(hi[c] - want_hi[c] * s) <= slack);
        }
        pe_imp_model_free(&m);
        if (i == 0) {   /* the repeated slot is skipped by the reader; the faceless one is no weapon */
            assert(where[1][1] - where[1][0] == where[0][1] - where[0][0] && !memcmp(buf + where[1][0], buf + where[0][0], where[0][1] - where[0][0]));
            assert(ff7_weapon_mesh(buf + where[2][0], where[2][1] - where[2][0], s, 1, &m, why, sizeof why) == -2);
            for (uint32_t cut = 0; cut < where[3][1] - where[3][0]; cut += 3) {
                if (!ff7_weapon_mesh(buf + where[3][0], cut, s, 1, &m, why, sizeof why)) pe_imp_model_free(&m);
            }
        } else {
            for (uint32_t cut = 0; cut < where[0][1] - where[0][0]; cut += 3)
                if (!ff7_weapon_mesh(buf + where[0][0], cut, s, 0, &m, why, sizeof why)) pe_imp_model_free(&m);
        }
        const uint32_t packed = lzs_literal(buf, size, lzs), sectors = (packed + S - 1) / S;
        assert(sector + sectors <= SECTORS);
        memcpy(iso + sector * S, lzs, packed);
        const unsigned len = (unsigned)strlen(files[i].name);
        iso_record(iso, entry, files[i].name, len, sector, packed, 0);
        entry += iso[entry];
        sector += sectors;
    }
    s_weapons = 0;
    assert(!pe_imp_mkdirs(dir));
    FILE *f = fopen(image, "wb");
    assert(f && fwrite(iso, S, sector, f) == sector && !fclose(f));
    free(iso), free(lzs);
    /* the disc scanned: the people and their weapons, by slot */
    pe_imp_registry_reset();
    assert(!pe_imp_add_game("ff7", "Final Fantasy VII", "Final Fantasy VII"));
    assert(!pe_imp_add_reader(&g_ff7_battle_ps1) && !pe_imp_add_reader(&g_ff7_weapon_ps1));
    assert(!pe_imp_add_weapons(&g_ff7_weapon_source));
    PeImpScan sc;
    int rc = pe_imp_scan(root, image, "ff7", &sc);
    if (rc || sc.refused) fprintf(stderr, "weapons scan: %d refused, %s\n", sc.refused, sc.last_error);
    assert(!rc && !sc.refused);
    PeImpAsset *a;
    const int n = pe_imp_catalog_assets(root, "ff7", &a);
    static const char *want[] = {"ff7:weapon/cloud/01", "ff7:weapon/cloud/04", "ff7:weapon/vincent/01"};
    int weapons = 0, found = 0;
    for (int i = 0; i < n; i++) {
        if (!strstr(a[i].id, ":weapon/")) continue;
        weapons++;
        for (size_t k = 0; k < sizeof want / sizeof *want; k++)
            if (!strcmp(a[i].id, want[k])) found++, assert(strchr(a[i].name, '(') && strstr(a[i].tags, "weapon"));
        printf("  %s: %s\n", a[i].id, a[i].name);
    }
    free(a);
    assert(weapons == 3 && found == 3);
    /* described as their owner's kind; the rest isn't a weapon */
    PeImpWeaponInfo info;
    memset(&info, 0, sizeof info), info.part = -1, info.hands = 1;
    assert(!pe_imp_weapon_info("ff7:weapon/cloud/04", &info) && info.uses == PE_IMP_WEAPON_MELEE &&
           info.traits == PE_IMP_WEAPON_GRIPPED && info.owner_height == (int32_t)FF7_WEAPON_HEIGHT);
    assert(!pe_imp_weapon_info("ff7:weapon/vincent/01", &info) && info.uses == PE_IMP_WEAPON_GUN);
    assert(!pe_imp_weapon_info("ff7:weapon/barret/02", &info) && (info.traits & PE_IMP_WEAPON_WORN));
    assert(!pe_imp_weapon_info("ff7:weapon/tifa/16", &info) && (info.traits & PE_IMP_WEAPON_WORN));
    assert(pe_imp_weapon_info("ff7:weapon/cloud/17", &info) && pe_imp_weapon_info("ff7:weapon/cloud", &info) &&
           pe_imp_weapon_info("ff7:weapon/red/01", &info) && pe_imp_weapon_info("ff7:battle/cloud", &info));
    /* fitted as a prop: its colours baked */
    for (size_t k = 0; k < sizeof want / sizeof *want; k++) {
        PeImpModel m;
        PeImpFitInfo fi;
        rc = pe_imp_fit(root, want[k], PE_IMP_USE_PROP, &m, &fi, why, sizeof why);
        if (rc) fprintf(stderr, "%s: %s\n", want[k], why);
        assert(!rc && !pe_imp_model_has_colour(&m) && fi.baked_colour > 0);
        pe_imp_model_free(&m);
    }
}

static void disc(const char *cue) {
    const char *store = "pe-ff7-model-test/store";
    pe_imp_registry_reset();
    assert(!pe_imp_add_game("ff7", "Final Fantasy VII", "Final Fantasy VII"));
    assert(!pe_imp_add_reader(&g_ff7_battle_ps1) && !pe_imp_add_reader(&g_ff7_field_ps1));
    assert(!pe_imp_set_naming("ff7", g_ff7_naming));
    assert(!pe_imp_add_rig("ff7", "battle/", &g_ff7_human_rig) && !pe_imp_add_rig("ff7", "field/", &g_ff7_human_rig));
    {   /* Cloud's two files read directly first, for a clear reason if they fail */
        char why[300] = "";
        PeImpDisc *d = pe_imp_disc_open(cue, why, sizeof why);
        assert(d);
        static const char *files[2] = {"ENEMY6/CLOUD.LZS", "FIELD/CLOUD.BCX"};
        uint8_t *tdb_lzs, *tdb;                                 /* the field faces' eyes and mouth */
        uint32_t tdb_lzs_size, tdb_size;
        int kt = pe_imp_disc_find(d, "FIELD/FIELD.TDB");
        assert(kt >= 0 && !pe_imp_disc_read(d, kt, &tdb_lzs, &tdb_lzs_size, why, sizeof why));
        assert(!ff7_lzs(tdb_lzs, tdb_lzs_size, &tdb, &tdb_size));
        assert(ff7_field_face("FIELD/CLOUD.BCX") == 0 && ff7_field_face("FIELD/VINCENT.BCX") == 8 && ff7_field_face("FIELD/X.BCX") < 0);
        for (int i = 0; i < 2; i++) {
            uint8_t *data, *raw;
            uint32_t size, raw_size;
            int k = pe_imp_disc_find(d, files[i]);
            assert(k >= 0 && !pe_imp_disc_read(d, k, &data, &size, why, sizeof why));
            assert(!ff7_lzs(data, size, &raw, &raw_size));
            PeImpModel m;
            int r = i ? ff7_field_parse(raw, raw_size, tdb, tdb_size, 0, &m, why, sizeof why)
                      : ff7_battle_parse(raw, raw_size, &m, why, sizeof why);
            printf("  %s: %s%s\n", files[i], r ? "refused: " : "read", r ? why : "");
            assert(!r);
            printf("    %u colour faces, %u textured, joints from y %d (head) to %d (foot)\n", (unsigned)faces_of(&m, 1),
                   (unsigned)faces_of(&m, 0), (int)m.pos[8][1], (int)m.pos[4][1]);
            if (i) {                                            /* the field face: 6 decals on a 64 x 192 picture */
                assert(faces_of(&m, 0) == 6 && m.w == 64 && m.h == 192 && m.pal_rows == 1);
                int eye = 0;
                for (uint32_t t = 0; t < 64u * 32u; t++) eye += m.image[t] != 0;
                assert(eye > 200 && m.pal[0][0] != 0);          /* the eyes drawn; colour 0 the skin */
            } else {                                            /* battle: no palette row left see-through */
                assert(looks_ahead(&m) > 0.98);                 /* his stance undone */
                for (uint32_t r = 0; r < m.pal_rows; r++) assert(m.pal[r][0] != 0);
            }
            pe_imp_model_free(&m);
            free(raw), free(data);
        }
        free(tdb), free(tdb_lzs);
        pe_imp_disc_close(d);
    }
    PeImpScan sc;
    int rc = pe_imp_scan(store, cue, "ff7", &sc);
    printf("  disc: %d files read, %d items, %d refused%s%s\n", sc.files_read, sc.items, sc.refused,
           sc.last_error[0] ? ", last: " : "", sc.last_error);
    assert(!rc && sc.refused == 0);
    /* the party but Red XIII and Cait Sith (not shaped like a person) */
    static const char *ids[] = {"ff7:battle/cloud", "ff7:field/cloud",   "ff7:battle/cloud_hires", "ff7:battle/barret",
                                "ff7:field/barret", "ff7:battle/tifa",   "ff7:field/tifa",         "ff7:battle/aerith",
                                "ff7:field/aerith", "ff7:battle/yuffie", "ff7:field/yuffie",       "ff7:battle/vincent",
                                "ff7:field/vincent", "ff7:battle/cid",   "ff7:field/cid"};
#ifdef PE_FF7_SKIN_BUILD
    const char *pe1 = getenv("PE_TEST_DISC");
    PeImpPe *pe = NULL;
    int16_t normals[240][4];
    char why0[300] = "";
    if (pe1 && *pe1) {
        char pe2[1200];
        snprintf(pe2, sizeof pe2, "%s", pe1);
        char *d1 = strstr(pe2, "Disc 1");
        if (d1) d1[5] = '2';
        assert(!normal_table(normals));
        pe = pe_imp_pe_open(pe1, d1 ? pe2 : NULL, why0, sizeof why0);
        if (!pe) fprintf(stderr, "PE disc: %s\n", why0);
    } else printf("  PE_TEST_DISC not set: costumes not built\n");
#endif
    for (size_t i = 0; i < sizeof ids / sizeof *ids; i++) {
        PeImpModel m;
        PeImpFitInfo info;
        char why[300] = "";
        rc = pe_imp_fit(store, ids[i], PE_IMP_USE_COSTUME, &m, &info, why, sizeof why);
        printf("  %s: %s%s (height %d, %u faces, %u baked, %u pages)\n", ids[i], rc ? "not fitted: " : "fitted", rc ? why : "",
               (int)info.height, (unsigned)info.faces, (unsigned)info.baked_colour, (unsigned)info.pages);
        assert(!rc);
        printf("    faces out %.2f\n", faces_out(&m));
        assert(faces_out(&m) > 0.3);
#ifdef PE_FF7_SKIN_BUILD
        if (pe) {
            PeSkinOut o;
            char folder[300], name[64];
            const char *packs = getenv("PE_TEST_FF7_SKINS");
            snprintf(name, sizeof name, "%s", strchr(ids[i], ':') + 1);
            *strchr(name, '/') = '_';                                       /* battle_cloud, field_cloud */
            snprintf(folder, sizeof folder, "%s/%s.ff7", packs && *packs ? packs : "pe-ff7-model-test/skins", name);
            int b = pe_skin_build(pe, &m, &g_ff7_human_rig, (const int16_t (*)[4])normals, NULL, &o, why, sizeof why);
            printf("    costume: %s%s\n", b ? "not built: " : "built", b ? why : "");
            assert(!b && costume_whole(&o));
            printf("    %d vertices, %d quads, %d triangles, %d texture groups -> %s\n", o.vertices, o.quads, o.tris, o.groups, folder);
            assert(!pe_imp_mkdirs(folder) && !pe_skin_write(&o, folder, why, sizeof why));
            pe_skin_files_free(&o);
        }
#endif
        pe_imp_model_free(&m);
    }
}

int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    test_bake();
    test_battle();
    test_battle_tim();
    test_battle_stance();
    test_field();
    test_weapons();
    const char *cue = getenv("PE_TEST_FF7_DISC");
    if (cue && *cue) disc(cue);
    else printf("PE_TEST_FF7_DISC not set: disc part skipped\n");
    printf("ff7 models passed\n");
    return 0;
}
