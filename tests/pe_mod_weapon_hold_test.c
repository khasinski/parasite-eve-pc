/* Aya holding weapons from other games (pe_wardrobe/adapters/pe1/pe1_weapon_fit.c): a made-up weapon
 * through the arithmetic and every refusal; with PE_TEST_FF8_DISC that game's 13 gun and 8 blade looks,
 * handle in her fist and barrel level, and packed as one of her models (pe1_weapon_pack.c); with PE_TEST_DISC as well, a picture of each beside her own
 * weapon, in her own battle moves (PE_TEST_DIR/weapon-hold.ppm: a row a look, a column a kind, the
 * club last). The disc's layout is read here, not by the game. Also a made-up Final Fantasy VII
 * weapon section (pe_src_ff7_weapon.c) read, described, baked, held and packed: colour only, no picture.
 * With PE_TEST_RE1/2/3_DISC and PE_TEST_FF7_DISC, every weapon of those games she can hold, held and
 * packed, and with PE_TEST_DISC a picture of each (weapon-hold-<game>.ppm, 8 to a row: a gun as her
 * handgun, a blade as her club). */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pe_imp_internal.h"
#include "pe_imp_weapon.h"
#include "pe_model_imp.h"
#include "pe_src_ff7.h"
#include "pe_src_ff8.h"
#include "pe_src_re1.h"
#include "pe_src_re2.h"
#include "pe_src_re3.h"
#include "adapters/pe1/pe1_bodies.h"
#include "adapters/pe1/pe1_weapon_fit.h"
#include "adapters/pe1/pe1_weapon_pack.h"
#include "pe1/render_object.h"
/* for the weapon files' records and the pose */
#include "../mods/host/pe_model.c"
#include "../mods/host/pe_model_view.c"

static int s_fail;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); s_fail = 1; } } while (0)
#define NEAR(a, b, by) CHECK(fabs((double)(a) - (double)(b)) <= (by))

void pe_mod_log(const char *mod, const char *fmt, ...) { (void)mod; (void)fmt; }
int pe_disc_room(int map, PeRoomBlobs *out) { (void)map; memset(out, 0, sizeof *out); return 0; }
int pe_disc_player(int bank, PeRoomBlobs *out) { (void)bank; memset(out, 0, sizeof *out); return 0; }
int pe_disc_held_gun(PeRoomBlobs *out) { memset(out, 0, sizeof *out); return 0; }
void pe_disc_room_free(PeRoomBlobs *r) { (void)r; }
int pe_model_skin_load(const PeModelSource *src, PeModel *out) { (void)src; (void)out; return 0; }

static const char *const k_store = "pe-weapon-hold-test/store";
static const char *const k_looks[13] = {                  /* the blades first */
    "revolver", "shear_trigger", "cutting_trigger", "flame_saber", "twin_lance", "punishment", "lion_heart", "hyperion",
    "valiant", "ulysses", "bismarck", "exeter", "machine_gun"};
#define BLADES 8

/* ---- the arithmetic ---- */
static void made_up_test(void) {
    /* One triangle on one bone that rests at z -10: muzzle 100 ahead of the grip, butt 20 behind, top 5 up. */
    PeImpFace t = {0};
    PeImpPart part = {.tri = &t, .tris = 1};
    int32_t pos[1][3] = {{0, 0, -10}};
    PeImpModel m = {.bones = 1, .pos = pos, .parts = 1, .part = &part};
    PeImpWeaponInfo in = {PE_IMP_WEAPON_GUN | PE_IMP_WEAPON_MELEE, PE_IMP_WEAPON_GRIPPED, -1, 1, 555, {0, 0, 0}, 0};
    Pe1WeaponHold h;
    char why[200] = "";
    t.v[0][2] = -90, t.v[1][2] = 30, t.v[2][0] = 3, t.v[2][1] = -5, t.v[2][2] = 10;
    CHECK(!pe1_weapon_hold(&m, &in, PE1_WEAPON_HANDGUN, &h, why, sizeof why));
    NEAR(h.scale, 1, 1e-9);
    NEAR(h.length, 120, 1e-9);
    int16_t v[3][3] = {{0, 0, -100}, {0, 0, 20}, {3, -5, 0}};
    pe1_weapon_place(&h, v, 3);
    CHECK(v[0][0] == 0 && v[0][1] == 100 && v[0][2] == 0);             /* the barrel along +Y */
    CHECK(v[1][1] == -20 && v[2][0] == 3 && v[2][1] == 0 && v[2][2] == -5);      /* its top at -Z, left stays left */
    CHECK(!pe1_weapon_hold(&m, &in, PE1_WEAPON_CLUB, &h, why, sizeof why));
    int16_t b[2][3] = {{0, 0, -100}, {3, -5, 0}};
    pe1_weapon_place(&h, b, 2);
    CHECK(b[0][1] == -100 && b[0][2] == 0 && b[1][0] == -3 && b[1][2] == -5);    /* a blade where the club strikes */
    for (int kind = 1; kind < PE1_WEAPON_KINDS; kind++) {                        /* turned, never mirrored */
        CHECK(!pe1_weapon_hold(&m, &in, kind, &h, why, sizeof why));
        const double (*r)[3] = h.turn;
        NEAR(r[0][0] * (r[1][1] * r[2][2] - r[1][2] * r[2][1]) - r[0][1] * (r[1][0] * r[2][2] - r[1][2] * r[2][0]) +
             r[0][2] * (r[1][0] * r[2][1] - r[1][1] * r[2][0]), 1, 1e-9);
    }
    /* grip and droop: a barrel that points 30 degrees down comes out level, the grip at the fist */
    in.grip[1] = 8, in.grip[2] = 6, in.droop = 300;
    CHECK(!pe1_weapon_hold(&m, &in, PE1_WEAPON_RIFLE, &h, why, sizeof why));
    int16_t g[2][3] = {{0, 8, 6}, {0, 58, -81}};                                 /* 100 on, at 30 degrees */
    pe1_weapon_place(&h, g, 2);
    CHECK(!g[0][0] && !g[0][1] && !g[0][2] && abs(g[1][1] - 100) <= 1 && abs(g[1][2]) <= 1);
    in.grip[1] = in.grip[2] = 0, in.droop = 0;
    in.owner_height = 1110;                                                      /* a giant's: half the size */
    CHECK(!pe1_weapon_hold(&m, &in, PE1_WEAPON_SMG, &h, why, sizeof why));
    NEAR(h.scale, 0.5, 1e-9);
    in.owner_height = 111;                                                       /* a doll's: no further than the limit */
    CHECK(!pe1_weapon_hold(&m, &in, PE1_WEAPON_SMG, &h, why, sizeof why));
    NEAR(h.scale * 100, pe1_weapon_kind(PE1_WEAPON_SMG)->reach, 1e-6);
    in.owner_height = 555;

    static const struct { uint32_t uses, traits; int hands, height, kind; const char *why; } k_no[] = {
        {PE_IMP_WEAPON_MELEE, PE_IMP_WEAPON_GRIPPED, 1, 555, PE1_WEAPON_HANDGUN, "isn't a gun"},
        {PE_IMP_WEAPON_GUN, PE_IMP_WEAPON_GRIPPED, 1, 555, PE1_WEAPON_CLUB, "isn't a melee"},
        {PE_IMP_WEAPON_MELEE, PE_IMP_WEAPON_GRIPPED | PE_IMP_WEAPON_WORN, 1, 555, PE1_WEAPON_CLUB, "worn"},
        {PE_IMP_WEAPON_MELEE, PE_IMP_WEAPON_GRIPPED | PE_IMP_WEAPON_JOINTED, 1, 555, PE1_WEAPON_CLUB, "bends"},
        {PE_IMP_WEAPON_MELEE, PE_IMP_WEAPON_GRIPPED, 2, 555, PE1_WEAPON_CLUB, "pair"},
        {PE_IMP_WEAPON_GUN, 0, 1, 555, PE1_WEAPON_RIFLE, "grip isn't known"},
        {PE_IMP_WEAPON_GUN, PE_IMP_WEAPON_GRIPPED, 1, 0, PE1_WEAPON_RIFLE, "size"},
        {PE_IMP_WEAPON_GUN, PE_IMP_WEAPON_GRIPPED, 1, 555, 0, "no such kind"},
        {PE_IMP_WEAPON_GUN, PE_IMP_WEAPON_GRIPPED, 1, 555, PE1_WEAPON_KINDS, "no such kind"}};
    for (size_t i = 0; i < sizeof k_no / sizeof k_no[0]; i++) {
        const PeImpWeaponInfo bad = {k_no[i].uses, k_no[i].traits, -1, k_no[i].hands, k_no[i].height, {0, 0, 0}, 0};
        why[0] = 0;
        CHECK(pe1_weapon_hold(&m, &bad, k_no[i].kind, &h, why, sizeof why) && strstr(why, k_no[i].why));
    }
    t.v[0][2] = 40;                                                              /* all of it behind the hand */
    CHECK(pe1_weapon_hold(&m, &in, PE1_WEAPON_RIFLE, &h, why, sizeof why) && strstr(why, "ahead"));
}

/* ---- a look as one of her models ---- */
static int16_t s_normals[240][4];
static void normals_make(void) {                         /* 240 directions all round, as the game's table has */
    for (int i = 0; i < 240; i++) {
        const double y = 1 - (i + .5) / 120, r = sqrt(1 - y * y), a = i * 2.399963;
        s_normals[i][0] = (int16_t)(4096 * r * cos(a)), s_normals[i][1] = (int16_t)(4096 * y), s_normals[i][2] = (int16_t)(4096 * r * sin(a));
    }
}
static int near_normal(const double n[3]) {
    int at = 0;
    double best = -1e30;
    for (int i = 0; i < 240; i++) {
        const double d = n[0] * s_normals[i][0] + n[1] * s_normals[i][1] + n[2] * s_normals[i][2];
        if (d > best) best = d, at = i;
    }
    return at;
}
/* a tetrahedron of hers, corners running the way `dir` says */
static size_t own_make(uint8_t *out, int dir) {
    static const int16_t v[4][3] = {{0, 50, 0}, {10, -20, 10}, {-10, -20, 10}, {0, -20, -15}};
    static const int f[4][3] = {{0, 2, 1}, {0, 1, 3}, {0, 3, 2}, {1, 2, 3}};
    RenderObjectHeader *h = (void *)out;
    memset(h, 0, sizeof *h);
    h->part_count = 2, h->animation_entry_count = 1, h->vertex_count = 5, h->packet28_count = 4, h->matrix_command_bytes = 2;
    h->visible_part_count = 9;
    RenderObjectPart *p = (void *)(h + 1);
    memset(p, 0, 2 * sizeof *p);
    p[0].vertex_count = 1, p[1].vertex_start = 1, p[1].vertex_count = 4, p[1].visible = 1;
    RenderVec3s *q = (void *)(p + 2);
    memset(q, 0, 5 * sizeof *q);
    for (int i = 0; i < 4; i++) {
        const double n[3] = {v[i][0], v[i][1], v[i][2]};
        q[i + 1] = (RenderVec3s){v[i][0], v[i][1], v[i][2], (int16_t)near_normal(n)};
    }
    uint32_t *c = (void *)(q + 5);
    for (int i = 0; i < 5; i++) c[i] = 0x808080;
    RenderPrimitiveDescriptor *d = (void *)(c + 5);
    for (int i = 0; i < 4; i++) {
        d[i] = (RenderPrimitiveDescriptor){{128, 128, 128}, 0x0f, {(u16)(f[i][0] + 1), (u16)(f[i][1] + 1), (u16)(f[i][2] + 1), 0}};
        /* which way these run is worked out, then set to what was asked for */
        const int16_t *a = v[f[i][0]], *b = v[f[i][1]], *e = v[f[i][2]];
        double x[3], s = 0;
        for (int k = 0; k < 3; k++) {
            const int k1 = (k + 1) % 3, k2 = (k + 2) % 3;
            x[k] = (double)(b[k1] - a[k1]) * (e[k2] - a[k2]) - (double)(b[k2] - a[k2]) * (e[k1] - a[k1]);
            s += x[k] * (a[k] + b[k] + e[k]);
        }
        if ((s > 0 ? 1 : -1) != dir) { const u16 t = d[i].lookup_indices[1]; d[i].lookup_indices[1] = d[i].lookup_indices[2], d[i].lookup_indices[2] = t; }
    }
    RenderVec3s *s = (void *)(d + 4);
    for (int i = 0; i < 7; i++) s[i] = (RenderVec3s){(s16)(i + 1), (s16)(10 * i), 3, 4};
    uint8_t *cmd = (void *)(s + 7);
    cmd[0] = 0, cmd[1] = 1, cmd[2] = cmd[3] = 0xfd;
    memset(cmd + 4, 0, 4 * 12);
    return (size_t)(cmd + 4 + 4 * 12 - out);
}

/* Read a block back the way Render_SetupEntityPrims walks it; *out_area: how much of it faces out of `mid`. */
static int block_check(const Pe1WeaponBlock *b, const void *own, const Pe1WeaponArt *art, double *facing) {
    const RenderObjectHeader *h = b->model, *oh = own;
    const RenderObjectPart *p = (const void *)(h + 1);
    const RenderVec3s *v = (const void *)(p + 2);
    const uint32_t *c = (const void *)(v + h->vertex_count);
    const RenderPrimitiveDescriptor *d = (const void *)(c + h->vertex_count);
    const int faces = h->packet34_count + h->packet28_count;
    const RenderVec3s *s = (const void *)(d + faces);
    const uint8_t *t = (const uint8_t *)(s + 7) + 4;
    int ok = h->part_count == 2 && p[0].visible == 0 && p[1].visible == 1 && p[1].vertex_start == 1 &&
             p[1].vertex_count + 1 == h->vertex_count && !h->packet24_count && !h->packet1c_count;
    const int own_faces = oh->packet34_count + oh->packet28_count + oh->packet24_count + oh->packet1c_count;
    ok &= !memcmp(s, (const uint8_t *)own + sizeof *h + 2 * sizeof *p + oh->vertex_count * (size_t)12 + (size_t)own_faces * sizeof *d, 58);
    double mid[3] = {0}, in = 0, all = 0;
    for (int i = 1; i < h->vertex_count; i++) mid[0] += v[i].x, mid[1] += v[i].y, mid[2] += v[i].z, ok &= v[i].pad >= 0 && v[i].pad < 240;
    for (int i = 0; i < faces; i++) {
        const int quad = i < h->packet34_count;
        ok &= d[i].kind == (quad ? 0x0a : 0x0f);
        for (int j = 0; j < (quad ? 4 : 3); j++) {
            ok &= d[i].lookup_indices[j] >= 1 && d[i].lookup_indices[j] < h->vertex_count;
            const uint8_t *uv = t + 4 * j;
            int held = 0;
            for (int g = 0; g < art->pages; g++) held |= uv[0] / 2 < art->page[g].w && uv[1] < art->page[g].h;
            ok &= held;
        }
        ok &= (t[2] | t[3] << 8) >= 0x1000 && (t[6] | t[7] << 8) >= 0x80;
        t += quad ? 16 : 12;
        const RenderVec3s *a = &v[d[i].lookup_indices[0]], *e = &v[d[i].lookup_indices[1]], *f = &v[d[i].lookup_indices[2]];
        const double x[3] = {(double)(e->y - a->y) * (f->z - a->z) - (double)(e->z - a->z) * (f->y - a->y),
                             (double)(e->z - a->z) * (f->x - a->x) - (double)(e->x - a->x) * (f->z - a->z),
                             (double)(e->x - a->x) * (f->y - a->y) - (double)(e->y - a->y) * (f->x - a->x)};
        const double n = h->vertex_count - 1, l = sqrt(x[0] * x[0] + x[1] * x[1] + x[2] * x[2]);
        const double s2 = x[0] * (a->x - mid[0] / n) + x[1] * (a->y - mid[1] / n) + x[2] * (a->z - mid[2] / n);
        all += l, in += s2 > 0 ? l : s2 < 0 ? -l : 0;
    }
    *facing = all > 0 ? in / all : 0;
    return ok && (size_t)(t - (const uint8_t *)b->model) == b->size;
}

static void pack_test(void) {
    /* A box gun 100 long: six quads, one page of picture, two palettes. */
    static const int c8[8][3] = {{-5, -5, -90}, {5, -5, -90}, {-5, 5, -90}, {5, 5, -90}, {-5, -5, 10}, {5, -5, 10}, {-5, 5, 10}, {5, 5, 10}};
    static const int f6[6][4] = {{0, 2, 1, 3}, {4, 5, 6, 7}, {0, 1, 4, 5}, {2, 6, 3, 7}, {0, 4, 2, 6}, {1, 3, 5, 7}};
    PeImpFace q[6] = {0};
    for (int i = 0; i < 6; i++) {
        for (int j = 0; j < 4; j++) {
            for (int a = 0; a < 3; a++) q[i].v[j][a] = (int16_t)c8[f6[i][j]][a];
            q[i].uv[j][0] = (uint8_t)(j & 1 ? 63 : 0), q[i].uv[j][1] = (uint8_t)(j & 2 ? 31 : 0);
        }
        q[i].page = 7, q[i].clut = (uint16_t)((i < 3 ? 480 : 483) << 6);
    }
    PeImpPart part = {.quad = q, .quads = 6};
    uint8_t image[128 * 32];
    uint16_t pal[2][256];
    int32_t pos[1][3] = {{0, 0, 0}};
    for (int i = 0; i < 128 * 32; i++) image[i] = (uint8_t)(i * 7);
    for (int i = 0; i < 512; i++) pal[i / 256][i % 256] = (uint16_t)(i + 1);
    PeImpModel m = {.bones = 1, .pos = pos, .parts = 1, .part = &part, .pal_rows = 2, .pal = pal, .w = 128, .h = 32, .image = image};
    PeImpWeaponInfo in = {PE_IMP_WEAPON_GUN | PE_IMP_WEAPON_MELEE, PE_IMP_WEAPON_GRIPPED, -1, 1, 555, {0, 0, 0}, 0};
    Pe1WeaponArt art;
    Pe1WeaponHold h;
    Pe1WeaponBlock b;
    _Alignas(8) uint8_t own[2][1024];
    const Pe1WeaponSpot spot = {0x0283, 0x4010};
    char why[200] = "";
    CHECK(!pe1_weapon_art(&m, -1, &art, why, sizeof why));
    CHECK(art.pages == 1 && art.page[0].w == 32 && art.page[0].h == 32 && art.page[0].rows == 2);
    CHECK(art.page[0].pixels[33] == (image[130] | image[131] << 8));
    CHECK(art.page[0].cluts[0] == 1 && art.page[0].cluts[256] == 257);
    double facing[2];
    for (int d = 0; d < 2; d++) {
        own_make(own[d], d ? 1 : -1);
        CHECK(!pe1_weapon_hold(&m, &in, PE1_WEAPON_HANDGUN, &h, why, sizeof why));
        CHECK(!pe1_weapon_pack(&m, -1, &h, &art, &spot, own[d], (const int16_t (*)[4])s_normals, PE1_WEAPON_HANDGUN, 0, &b, why, sizeof why));
        CHECK(b.verts == 9 && b.quads == 6 && !b.tris && b.tip == 90 && b.own_tip == 50);   /* 24 corners, 8 places */
        CHECK(block_check(&b, own[d], &art, &facing[d]));
        const uint8_t *t = (const uint8_t *)b.model + b.size - 6 * 16;
        CHECK((t[6] | t[7] << 8) == 0x0283 && (t[2] | t[3] << 8) == 0x4010 && (t[5 * 16 + 2] | t[5 * 16 + 3] << 8) == 0x4050);
        CHECK(b.packets >= 2 * 6 * sizeof(RenderPacket34) + 2 * sizeof(RenderMatrix));
        free(b.model);
    }
    CHECK(facing[0] < -0.99 && facing[1] > 0.99);                       /* turned to run as hers do, either way */
    /* for a body with no grip: the same weapon, moved to where the hand has it; how far it reaches stays */
    Pe1WeaponBlock hand;
    CHECK(!pe1_weapon_pack(&m, -1, &h, &art, &spot, own[0], (const int16_t (*)[4])s_normals, PE1_WEAPON_HANDGUN, 0, &b, why, sizeof why));
    CHECK(!pe1_weapon_pack(&m, -1, &h, &art, &spot, own[0], (const int16_t (*)[4])s_normals, PE1_WEAPON_HANDGUN, 1, &hand, why, sizeof why));
    const RenderVec3s *gv = (const void *)((const RenderObjectPart *)((const RenderObjectHeader *)b.model + 1) + 2);
    const RenderVec3s *hv = (const void *)((const RenderObjectPart *)((const RenderObjectHeader *)hand.model + 1) + 2);
    for (int i = 1; i < 9; i++) CHECK(hv[i].x == gv[i].x + 5 && hv[i].y == gv[i].z && hv[i].z == -gv[i].y - 26);
    CHECK(hand.tip == b.tip && hand.own_tip == b.own_tip && block_check(&hand, own[0], &art, &facing[0]) && facing[0] < -0.99);
    free(b.model), free(hand.model);
    /* a club's look is measured along the way the club strikes */
    CHECK(!pe1_weapon_hold(&m, &in, PE1_WEAPON_CLUB, &h, why, sizeof why));
    CHECK(!pe1_weapon_pack(&m, -1, &h, &art, &spot, own[0], (const int16_t (*)[4])s_normals, PE1_WEAPON_CLUB, 0, &b, why, sizeof why));
    CHECK(b.tip == 90 && b.own_tip == 20);
    free(b.model);
    own[0][2] = 3;                                                       /* not one of hers */
    CHECK(pe1_weapon_pack(&m, -1, &h, &art, &spot, own[0], (const int16_t (*)[4])s_normals, 1, 0, &b, why, sizeof why) && !b.model);
    CHECK(pe1_weapon_pack(&m, -1, &h, &art, &spot, NULL, (const int16_t (*)[4])s_normals, 1, 0, &b, why, sizeof why));
    pe1_weapon_art_free(&art);
    q[0].page = PE_IMP_PAGE_COLOUR;
    CHECK(pe1_weapon_art(&m, -1, &art, why, sizeof why) && strstr(why, "colours"));
    q[0].page = 7, m.pal_rows = 1;
    CHECK(pe1_weapon_art(&m, -1, &art, why, sizeof why) && strstr(why, "missing"));
}

/* ---- the looks, off the disc ---- */
static int load_look(int look, int kind, PeModel *out, Pe1WeaponHold *hold) {
    char id[80], why[300] = "";
    PeImpModel m;
    PeImpWeaponInfo in;
    snprintf(id, sizeof id, "ff8:weapon/%s", k_looks[look]);
    if (pe_imp_weapon_info(id, &in) || pe_imp_catalog_model(k_store, id, &m, why, sizeof why)) { printf("%s: %s\n", id, why); return 0; }
    /* as one of her models: its faces face out as a tetrahedron's do, its picture is one page's corner */
    _Alignas(8) uint8_t own[1024];
    const Pe1WeaponSpot spots[PE1_WEAPON_PAGES] = {{0x0283, 0x4010}, {0x0284, 0x4010}, {0x0285, 0x4010}, {0x0286, 0x4010}};
    Pe1WeaponArt art;
    Pe1WeaponBlock b;
    double facing = 0;
    own_make(own, -1);
    CHECK(!pe1_weapon_art(&m, in.part, &art, why, sizeof why) && art.pages == 1 && art.page[0].w <= 64 && art.page[0].h <= 32);
    CHECK(!pe1_weapon_hold(&m, &in, kind, hold, why, sizeof why) &&
          !pe1_weapon_pack(&m, in.part, hold, &art, spots, own, (const int16_t (*)[4])s_normals, kind, 0, &b, why, sizeof why));
    if (s_fail) printf("%s, kind %d: %s\n", id, kind, why);
    else {
        CHECK(block_check(&b, own, &art, &facing) && facing < -0.6 && b.tip >= 225 && b.tip <= 266);
        free(b.model);
    }
    pe1_weapon_art_free(&art);
    const int ok = !pe1_weapon_hold(&m, &in, kind, hold, why, sizeof why) && !pe_model_from_imp(&m, in.part, out, why, sizeof why);
    pe_imp_model_free(&m);
    if (!ok) { printf("%s, kind %d: %s\n", id, kind, why); return 0; }
    pe1_weapon_place(hold, out->vert, out->verts);
    return 1;
}

static void looks_test(void) {
    for (int look = 0; look < 13; look++)
        for (int kind = 1; kind < PE1_WEAPON_KINDS; kind++) {
            PeModel w;
            Pe1WeaponHold h;
            if (kind == PE1_WEAPON_CLUB && look >= BLADES) continue;
            if (!load_look(look, kind, &w, &h)) { s_fail = 1; continue; }
            const int forward = kind == PE1_WEAPON_CLUB ? -1 : 1;
            int lo[3] = {999, 999, 999}, hi[3] = {-999, -999, -999}, near = 0;
            for (int i = 0; i < w.verts; i++) {
                const int y = w.vert[i][1] * forward, z = w.vert[i][2], x = w.vert[i][0];
                if (y < lo[1]) lo[1] = y;
                if (y > hi[1]) hi[1] = y;
                if (x < lo[0]) lo[0] = x;
                if (x > hi[0]) hi[0] = x;
                near |= abs(y) < 45 && abs(z) < 30;                              /* something to hold */
            }
            CHECK(hi[1] >= 225 && hi[1] <= 266 && near);                         /* reach; and the fist closes on it */
            CHECK(lo[0] >= -25 && hi[0] <= 25);                                  /* upright, not on its side */
            if (kind == 1) printf("  %s: %.0f long, %.2f of its true size\n", k_looks[look], h.length, h.scale * FF8_TARGET_HEIGHT / 555);
            pe_model_free(&w);
        }
}

/* ---- pictures ---- */
#define CELL 200
static uint16_t s_table[46];                                                     /* runs 0 .. 45 */
static PeBuf run_of(PeImpDisc *d, uint32_t base, int run) {
    char why[200];
    const uint32_t n = s_table[run + 1] - s_table[run];
    uint8_t *p = malloc(n * 2048u);
    if (!p || pe_imp_disc_sectors(d, base + s_table[run], n, p, why, sizeof why)) { free(p); return (PeBuf){NULL, 0}; }
    return (PeBuf){p, n * 2048u};
}

static PeBuf record_of(PeBuf b, uint32_t field, uint32_t id) {
    uint32_t at, n;
    if (pe_records(b, field, &at, &n))
        for (uint32_t i = 0; i < n; i++) {
            const uint32_t w = pe_u32(b, at + 12 * i + 4);
            if (w >> 24 == id && (w & 0xFFFFFF) < b.n) return (PeBuf){b.p + (w & 0xFFFFFF), b.n - (w & 0xFFFFFF)};
        }
    return (PeBuf){NULL, 0};
}

/* Draw `body`, moved by `row`, holding `w`. The viewer draws one model, so the two become one, an
 * imported weapon's texels moved clear of hers. */
static int draw_held(uint8_t *sheet, int width, int cx, int cy, const PeModel *body, const PeModel *w, int imported,
                     PeBuf row, int frame, int yaw) {
    PeModel o = *body;
    const int np = body->parts;
    const uint32_t len = pe_row_length(row, 0);
    static uint32_t big[4 * CELL * CELL];
    PeViewFit fit;
    float origin[3];
    int n = 0, seen = 0;
    if (!row.p || !len) return 0;
    o.parts++, o.verts += w->verts, o.faces += w->faces, o.commands += 3, o.anims = NULL, o.anim_count = 0;
    o.part = calloc((size_t)o.parts, sizeof *o.part), o.vert = calloc((size_t)o.verts, sizeof *o.vert);
    o.face = calloc((size_t)o.faces, sizeof *o.face), o.command = calloc((size_t)o.commands, 1);
    o.vram = malloc(PE_VRAM_W * PE_VRAM_H * 2), o.anim = malloc(len), o.anim_size = len;
    memcpy(o.part, body->part, (size_t)np * sizeof *o.part);
    o.part[np] = (PeModelPart){(uint16_t)body->verts, (uint16_t)w->verts, 1, 0};
    memcpy(o.vert, body->vert, (size_t)body->verts * sizeof *o.vert), memcpy(o.vert + body->verts, w->vert, (size_t)w->verts * sizeof *o.vert);
    memcpy(o.face, body->face, (size_t)body->faces * sizeof *o.face), memcpy(o.face + body->faces, w->face, (size_t)w->faces * sizeof *o.face);
    memcpy(o.vram, body->vram, PE_VRAM_W * PE_VRAM_H * 2), memcpy(o.anim, row.p, len);
    for (int i = body->faces; i < o.faces; i++) {
        for (int k = 0; k < 4; k++) o.face[i].v[k] = (uint16_t)(o.face[i].v[k] + body->verts);
        if (imported) o.face[i].clut = (uint16_t)((o.face[i].clut + ((494 - 256) << 6)) | 32);      /* to row 494, x 512 */
    }
    for (int y = 0; imported && y < 256; y++) memcpy(o.vram + y * PE_VRAM_W, w->vram + y * PE_VRAM_W, 512 * 2);
    for (int y = 0; imported && y < 16; y++) memcpy(o.vram + (494 + y) * PE_VRAM_W + 512, w->vram + (256 + y) * PE_VRAM_W, 256 * 2);
    for (int i = 0; !imported && i < PE_VRAM_W * PE_VRAM_H; i++) if (w->vram[i]) o.vram[i] = w->vram[i];
    for (int i = 0; i < body->commands; i++) {
        o.command[n++] = body->command[i];
        if (body->command[i] == PE1_PART_GRIP_R) o.command[n++] = -1, o.command[n++] = (int8_t)np, o.command[n++] = -2;
    }
    float (*world)[3] = malloc((size_t)o.verts * sizeof *world);
    pe_pose(&o, 0, frame, 0, world);
    memcpy(origin, s_pose_mat[np].t, sizeof origin);
    free(world);
    pe_model_fit(&o, &fit);                                                      /* on her hand, all at one size */
    fit.cx = origin[0], fit.cz = origin[2], fit.y0 = origin[1] - 190, fit.y1 = origin[1] + 190, fit.radius = 190, fit.laid = 0;
    const PeView v = {2 * CELL, 2 * CELL, yaw, frame, 0, 0, 1, 0, 0};
    PeImage img = {2 * CELL, 2 * CELL, (uint8_t *)big};
    if (pe_model_render(&o, &fit, &v, &img))
        for (int y = 1; y < CELL; y++)
            for (int x = 1; x < CELL; x++)
                for (int k = 0; k < 3; k++) {
                    static const uint8_t bg[3] = {120, 130, 150};
                    int sum = 0;
                    for (int j = 0; j < 4; j++) {
                        const uint8_t *px = (const uint8_t *)&big[(2 * y + j / 2) * 2 * CELL + 2 * x + j % 2];
                        sum += px[3] ? px[k] : bg[k];
                        seen += px[3] && !k;
                    }
                    sheet[3 * ((cy * CELL + y) * width + cx * CELL + x) + k] = (uint8_t)(sum / 4);
                }
    o.anims = NULL;
    pe_model_free(&o);
    return seen;
}

static void pictures(const char *disc) {
    /* g_PeImageSectorTable's first runs (cdrom/scene_assets.c): 15 / 20 Aya in her jacket, 31-38 her
     * weapons with the moves for each, 39-44 their textures. */
    static const uint16_t k_table[46] = {
        0, 71, 72, 87, 121, 126, 131, 153, 156, 157, 180, 197, 200, 203, 220, 237, 254, 271, 288, 316, 340, 368, 396,
        428, 434, 442, 448, 456, 464, 472, 478, 483, 489, 497, 503, 510, 519, 526, 532, 537, 539, 541, 544, 547, 550, 553};
    char why[200];
    PeImpDisc *d = pe_imp_disc_open(disc, why, sizeof why);
    const int img = d ? pe_imp_disc_find(d, "PE.IMG") : -1;
    CHECK(img >= 0);
    if (img < 0) return;
    memcpy(s_table, k_table, sizeof s_table);
    const uint32_t base = pe_imp_disc_lba(d, img);
    const PeBuf tex = run_of(d, base, 15), data = run_of(d, base, 20), shared = run_of(d, base, 39);
    const PeRoomBlobs player = {NULL, (uint8_t *)tex.p, (uint8_t *)data.p, 0, tex.n, data.n};
    PeModel aya;
    CHECK(pe_model_decode_player(&player, &aya) && aya.parts > PE1_PART_GRIP_R);
    const int cols = PE1_WEAPON_KINDS - 1, width = cols * CELL, height = 14 * CELL;
    uint8_t *sheet = calloc((size_t)width * (size_t)height, 3);
    for (int kind = 1; kind <= cols && sheet; kind++) {
        const PeBuf file = run_of(d, base, 30 + kind), own_tex = kind >= 2 && kind <= 6 ? run_of(d, base, 38 + kind) : (PeBuf){NULL, 0};
        const PeBuf at = record_of(file, PE_DIR_MODELS, 0);
        const int club = kind == PE1_WEAPON_CLUB;
        const PeBuf row = record_of(file, PE_DIR_ROWS, club ? 7 : 8);            /* the strike; aiming level */
        PeModel own;
        memset(&own, 0, sizeof own);
        CHECK(at.p && row.p && pe_parse(file, (uint32_t)(at.p - file.p), &own));
        if (!own.verts || !row.p) continue;
        int lo = 0, hi = 0;
        for (int i = 0; i < own.verts; i++) { const int y = own.vert[i][1]; if (y < lo) lo = y; if (y > hi) hi = y; }
        CHECK(hi - lo == pe1_weapon_kind(kind)->length);                         /* the table is the disc's */
        CHECK(club ? -lo > hi : hi > -lo || kind == PE1_WEAPON_ROCKET);          /* which end strikes or fires */
        own.vram = calloc(PE_VRAM_W * PE_VRAM_H, 2);
        pe_upload_tims(own.vram, shared), pe_upload_tims(own.vram, file), pe_upload_tims(own.vram, own_tex);
        const int frame = row.p[2] / (club ? 3 : 2);
        CHECK(draw_held(sheet, width, kind - 1, 0, &aya, &own, 0, row, frame, club ? 2560 : 3584) > 2000);
        for (int look = 0; look < 13; look++) {
            PeModel w;
            Pe1WeaponHold h;
            if (club && look >= BLADES) continue;
            if (!load_look(look, kind, &w, &h)) { s_fail = 1; continue; }
            CHECK(draw_held(sheet, width, kind - 1, look + 1, &aya, &w, 1, row, frame, club ? 2560 : 3584) > 2000);
            pe_model_free(&w);
        }
        pe_model_free(&own), free((void *)file.p), free((void *)own_tex.p);
    }
    const char *dir = getenv("PE_TEST_DIR");
    char path[1200];
    snprintf(path, sizeof path, "%s/weapon-hold.ppm", dir && *dir ? dir : ".");
    FILE *f = sheet ? fopen(path, "wb") : NULL;
    if (f) fprintf(f, "P6\n%d %d\n255\n", width, height), fwrite(sheet, 3, (size_t)width * (size_t)height, f), fclose(f), printf("drew %s\n", path);
    free(sheet), pe_model_free(&aya), free((void *)tex.p), free((void *)data.p), free((void *)shared.p);
    pe_imp_disc_close(d);
}

/* ---- the other games: every weapon she can hold ---- */
static void game_test(const char *game, const char *env, const PeImpReader *reader, const PeImpWeaponSource *source,
                      const char *naming, int least, const char *disc) {
    enum { COLS = 8 };
    const char *from = getenv(env);
    char why[300] = "";
    PeImpScan sc;
    PeImpAsset *a = NULL;
    if (!from || !*from) { printf("%s not set: skipped\n", env); return; }
    pe_imp_registry_reset();
    CHECK(!pe_imp_add_game(game, game, game) && !pe_imp_add_reader(reader) && !pe_imp_add_weapons(source) && !pe_imp_set_naming(game, naming));
    CHECK(!pe_imp_scan(k_store, from, NULL, &sc));
    const int n = pe_imp_catalog_assets(k_store, game, &a);

    /* her, and a file of hers for the aim and one for the strike */
    PeImpDisc *d = disc && *disc ? pe_imp_disc_open(disc, why, sizeof why) : NULL;
    PeModel aya = {0};
    PeBuf tex = {0}, data = {0}, file[2] = {{0}}, row[2] = {{0}};
    if (d) {
        static const int k_run[2] = {30 + PE1_WEAPON_HANDGUN, 30 + PE1_WEAPON_CLUB};
        const uint32_t base = pe_imp_disc_lba(d, pe_imp_disc_find(d, "PE.IMG"));
        tex = run_of(d, base, 15), data = run_of(d, base, 20);
        const PeRoomBlobs player = {NULL, (uint8_t *)tex.p, (uint8_t *)data.p, 0, tex.n, data.n};
        CHECK(pe_model_decode_player(&player, &aya));
        for (int i = 0; i < 2; i++) file[i] = run_of(d, base, k_run[i]), row[i] = record_of(file[i], PE_DIR_ROWS, i ? 7 : 8);
    }
    const int rows = n / COLS + 1, width = COLS * CELL, height = rows * CELL;
    uint8_t *sheet = d ? calloc((size_t)width * (size_t)height, 3) : NULL;
    int held = 0, refused = 0;
    for (int i = 0; i < n; i++) {
        PeImpWeaponInfo in;
        PeImpModel m;
        PeModel w;
        Pe1WeaponHold h;
        Pe1WeaponArt art;
        Pe1WeaponBlock b;
        _Alignas(8) uint8_t own[1024];
        const Pe1WeaponSpot spots[PE1_WEAPON_PAGES] = {{0x0283, 0x4010}, {0x0284, 0x4010}, {0x0285, 0x4010}, {0x0286, 0x4010}};
        double facing = 0;
        if (strcmp(a[i].type, "Model") || pe_imp_weapon_info(a[i].id, &in)) continue;
        const int blade = !(in.uses & PE_IMP_WEAPON_GUN), kind = blade ? PE1_WEAPON_CLUB : PE1_WEAPON_HANDGUN;
        if (!pe1_weapon_suits(&in, kind, why, sizeof why)) { refused++; continue; }
        CHECK(!pe_imp_catalog_model(k_store, a[i].id, &m, why, sizeof why));
        if (pe_imp_model_has_colour(&m)) CHECK(!pe_imp_bake_colour(&m, NULL, why, sizeof why));
        own_make(own, -1);
        why[0] = 0;
        const int ok = !pe1_weapon_art(&m, in.part, &art, why, sizeof why) && !pe1_weapon_hold(&m, &in, kind, &h, why, sizeof why) &&
            !pe1_weapon_pack(&m, in.part, &h, &art, spots, own, (const int16_t (*)[4])s_normals, kind, 0, &b, why, sizeof why);
        printf("  %2d %s: %s: %s, %.0f long, %.2f of its true size %s\n", held, a[i].id, a[i].name, blade ? "blade" : "gun", h.length,
               h.scale * in.owner_height / 555, why);
        CHECK(ok && h.length > 30 && b.tip > 20 && b.tip <= 266);
        if (ok) { CHECK(block_check(&b, own, &art, &facing)); free(b.model); }
        pe1_weapon_art_free(&art);
        CHECK(!pe_model_from_imp(&m, in.part, &w, why, sizeof why));
        pe1_weapon_place(&h, w.vert, w.verts);
        if (sheet) CHECK(draw_held(sheet, width, held % COLS, held / COLS, &aya, &w, 1, row[blade], row[blade].p[2] / (blade ? 3 : 2),
                                   blade ? 2560 : 3584) > 2000);
        pe_model_free(&w), pe_imp_model_free(&m), held++;
    }
    printf("%s: %d she can hold, %d she can't\n", game, held, refused);
    CHECK(held >= least);
    if (sheet) {
        const char *dir = getenv("PE_TEST_DIR");
        char path[1200];
        snprintf(path, sizeof path, "%s/weapon-hold-%s.ppm", dir && *dir ? dir : ".", game);
        FILE *f = fopen(path, "wb");
        if (f) fprintf(f, "P6\n%d %d\n255\n", width, (held / COLS + 1) * CELL), fwrite(sheet, 3, (size_t)width * (size_t)(held / COLS + 1) * CELL, f), fclose(f);
        pe_model_free(&aya);
    }
    free(sheet), free(a), free((void *)tex.p), free((void *)data.p), free((void *)file[0].p), free((void *)file[1].p);
    if (d) pe_imp_disc_close(d);
    pe_imp_registry_reset();
}

/* ---- a Final Fantasy VII weapon: its own reader's output, held and packed ---- */
static void ff7_test(void) {
    /* One colour box, 120 long along the source's +x (the far end ahead), as FF7 stores a weapon mesh:
     * u32 vertex bytes, vertices, then textured triangles and quads and colour triangles (none), then
     * colour quads (FF7 winding: (c2 - c0) x (c1 - c0) points out). */
    uint8_t sec[4 + 8 * 8 + 4 * 4 + 6 * 24];
    uint32_t o = 0;
#define W16(v) (sec[o] = (uint8_t)(v), sec[o + 1] = (uint8_t)((unsigned)(v) >> 8), o += 2)
    const int lo[3] = {-20, -5, -5}, hi[3] = {100, 5, 5};
    int c[8][3];
    W16(64), W16(0);
    for (int k = 0; k < 8; k++) {
        for (int a = 0; a < 3; a++) c[k][a] = k >> a & 1 ? hi[a] : lo[a];
        W16(c[k][0]), W16(c[k][1]), W16(c[k][2]), W16(0);
    }
    for (int i = 0; i < 3; i++) W16(0), W16(0);
    W16(6), W16(0);
    for (int a = 0; a < 3; a++)
        for (int side = 0; side < 2; side++) {
            const int u = (a + 1) % 3, w = (a + 2) % 3;
            int q[4] = {side << a, side << a | 1 << u, side << a | 1 << w, side << a | 1 << u | 1 << w};
            double e1[3], e2[3];
            for (int k = 0; k < 3; k++) e1[k] = c[q[2]][k] - c[q[0]][k], e2[k] = c[q[1]][k] - c[q[0]][k];
            const double out = e1[u] * e2[w] - e1[w] * e2[u];          /* the normal along axis a */
            if ((out > 0) != side) { const int t = q[1]; q[1] = q[2], q[2] = t; }
            for (int k = 0; k < 4; k++) W16(8 * q[k]);
            for (int k = 0; k < 4; k++) sec[o++] = 180, sec[o++] = (uint8_t)(20 * a), sec[o++] = 40, sec[o++] = 0x38;
        }
#undef W16
    CHECK(o == sizeof sec);
    PeImpModel m;
    PeImpWeaponInfo in = {0, 0, -1, 1, 0, {0, 0, 0}, 0};
    Pe1WeaponHold h;
    Pe1WeaponArt art;
    Pe1WeaponBlock b;
    char why[200] = "";
    uint32_t baked = 0;
    CHECK(!ff7_weapon_mesh(sec, sizeof sec, 1.0, 0, &m, why, sizeof why));
    CHECK(!g_ff7_weapon_source.describe("weapon/vincent/01", &in) && in.uses == PE_IMP_WEAPON_GUN);
    CHECK(pe1_weapon_art(&m, -1, &art, why, sizeof why) && strstr(why, "colours"));   /* baked first, as worn looks are */
    CHECK(!pe_imp_bake_colour(&m, &baked, why, sizeof why) && baked == 6);
    CHECK(!pe1_weapon_hold(&m, &in, PE1_WEAPON_HANDGUN, &h, why, sizeof why));
    NEAR(h.scale, 555.0 / FF7_WEAPON_HEIGHT, 1e-9);
    NEAR(h.length, 120 * 555.0 / FF7_WEAPON_HEIGHT, 1);
    int16_t tip[1][3] = {{0, 0, -100}};                                          /* the far end, in her hand's frame */
    pe1_weapon_place(&h, tip, 1);
    NEAR(tip[0][1], 100 * 555.0 / FF7_WEAPON_HEIGHT, 1);
    CHECK(!pe1_weapon_art(&m, -1, &art, why, sizeof why));
    _Alignas(8) uint8_t own[1024];
    own_make(own, -1);
    const Pe1WeaponSpot spot = {0x0283, 0x4010};
    double facing = 0;
    CHECK(!pe1_weapon_pack(&m, -1, &h, &art, &spot, own, (const int16_t (*)[4])s_normals, PE1_WEAPON_HANDGUN, 0, &b, why, sizeof why));
    CHECK(b.quads == 6 && block_check(&b, own, &art, &facing) && facing < -0.99);  /* every face out, run as hers do */
    free(b.model);
    pe1_weapon_art_free(&art);
    pe_imp_model_free(&m);
    /* the rest of the party: a sword is a club's look, never a gun's; gun-arms and gloves are worn */
    memset(&in, 0, sizeof in), in.part = -1, in.hands = 1;
    CHECK(!g_ff7_weapon_source.describe("weapon/cloud/03", &in) && pe1_weapon_suits(&in, PE1_WEAPON_CLUB, why, sizeof why));
    CHECK(!pe1_weapon_suits(&in, PE1_WEAPON_HANDGUN, why, sizeof why) && strstr(why, "isn't a gun"));
    CHECK(!g_ff7_weapon_source.describe("weapon/barret/01", &in) && !pe1_weapon_suits(&in, PE1_WEAPON_HANDGUN, why, sizeof why) &&
          strstr(why, "worn"));
    CHECK(!g_ff7_weapon_source.describe("weapon/tifa/01", &in) && !pe1_weapon_suits(&in, PE1_WEAPON_CLUB, why, sizeof why));
    CHECK(g_ff7_weapon_source.describe("weapon/cloud", &in) && g_ff7_weapon_source.describe("battle/cloud", &in));
}

int main(void) {
    made_up_test();
    normals_make();
    pack_test();
    ff7_test();
    const char *ff8 = getenv("PE_TEST_FF8_DISC"), *pe1 = getenv("PE_TEST_DISC");
    if (ff8 && *ff8) {
        PeImpScan sc;
        pe_imp_registry_reset();
        CHECK(!pe_imp_add_game("ff8", "Final Fantasy VIII", "Final Fantasy") && !pe_imp_add_reader(&g_ff8_weapon_ps1));
        CHECK(!pe_imp_add_weapons(&g_ff8_weapon_source) && !pe_imp_set_naming("ff8", g_ff8_naming));
        CHECK(!pe_imp_scan(k_store, ff8, NULL, &sc));
        looks_test();
        if (pe1 && *pe1) pictures(pe1);
        else printf("PE_TEST_DISC not set: no pictures\n");
        pe_imp_registry_reset();
    } else printf("PE_TEST_FF8_DISC not set: its looks skipped\n");
    game_test("ff7", "PE_TEST_FF7_DISC", &g_ff7_weapon_ps1, &g_ff7_weapon_source, g_ff7_naming, 30, pe1);
    game_test("re1", "PE_TEST_RE1_DISC", &g_re1_weapons_ps1, &g_re1_weapon_source, g_re1_naming, 10, pe1);
    game_test("re2", "PE_TEST_RE2_DISC", &g_re2_weapons_ps1, &g_re2_weapon_source, g_re2_naming, 10, pe1);
    game_test("re3", "PE_TEST_RE3_DISC", &g_re3_weapons_ps1, &g_re3_weapon_source, g_re3_naming, 10, pe1);
    if (!s_fail) printf("weapon hold: ok\n");
    return s_fail;
}
