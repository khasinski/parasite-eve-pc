/* The Wardrobe's weapons on view: an imported Model turned into a viewer model (pe_model_imp.h) on a
 * made-up model, then, with the player's discs, Parasite Eve's held gun and Resident Evil 2's
 * weapons drawn the way the Wardrobe screen draws them. Each picture must show textured pixels.
 *   PE_TEST_DISC       Parasite Eve (USA) disc 1 .cue: the held gun
 *   PE_TEST_RE2_DISC   Resident Evil 2 (USA) .cue: every weapon listed, three drawn
 *   PE_TEST_RE1_DISC, PE_TEST_RE3_DISC, PE_TEST_FF7_DISC, PE_TEST_FF8_DISC   their weapons the same way
 *   PE_TEST_DIR        optional: the pictures written there as .ppm, to look at
 * Without the discs only the made-up model is checked. No disc data is kept. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pe_disc_assets.h"
#include "pe_imp.h"
#include "pe_imp_fit.h"
#include "pe_imp_internal.h"
#include "pe_imp_weapon.h"
#include "pe_model.h"
#include "pe_model_imp.h"
#include "pe_model_view.h"
#include "pe_src_re1.h"
#include "pe_src_re2.h"
#include "pe_src_re3.h"
#include "pe_src_ff7.h"
#include "pe_src_ff8.h"
#include "pe_wardrobe.h"
#include "adapters/pe1/pe1_wardrobe_adapter.h"

static int s_fail;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); s_fail = 1; } } while (0)

/* ---- the host, as the game would give it ---- */
void pe_mod_log(const char *mod, const char *fmt, ...) { (void)mod; (void)fmt; }
int pe_disc_room(int map, PeRoomBlobs *out) { (void)map; memset(out, 0, sizeof *out); return 0; }
int pe_disc_player(int bank, PeRoomBlobs *out) { (void)bank; memset(out, 0, sizeof *out); return 0; }
void pe_disc_room_free(PeRoomBlobs *r) { free(r->scratch); free(r->texture); free(r->data); memset(r, 0, sizeof *r); }
int pe_model_skin_load(const PeModelSource *src, PeModel *out) { (void)src; (void)out; return 0; }
static const char *s_store = "pe-weapon-view-test/store";
int pe_mod_path(char *out, size_t size, const char *file) {
    if (strcmp(file, "import/store")) return -1;
    return snprintf(out, size, "%s", s_store) < (int)size ? 0 : -1;
}

/* PE.IMG's runs as the game's sector table has them: [12..13] the gun, [39..40] its texture. */
static const char *s_pe_disc;
static int s_gun_reads;
static int read_run(PeImpDisc *d, uint32_t base, uint32_t first, uint32_t end, uint8_t **buf, uint32_t *size) {
    char why[200];
    *size = (end - first) * 2048u;
    *buf = malloc(*size);
    return *buf && !pe_imp_disc_sectors(d, base + first, end - first, *buf, why, sizeof why);
}
int pe_disc_held_gun(PeRoomBlobs *out) {
    char why[200];
    memset(out, 0, sizeof *out);
    ++s_gun_reads;
    PeImpDisc *d = s_pe_disc ? pe_imp_disc_open(s_pe_disc, why, sizeof why) : NULL;
    if (!d) return 0;
    const int img = pe_imp_disc_find(d, "PE.IMG");
    const int ok = img >= 0 && read_run(d, pe_imp_disc_lba(d, img), 537, 539, &out->texture, &out->texture_size) &&
                   read_run(d, pe_imp_disc_lba(d, img), 200, 203, &out->data, &out->data_size);
    pe_imp_disc_close(d);
    if (!ok) pe_disc_room_free(out);
    return ok;
}

/* ---- drawing ---- */
typedef struct { int drawn, colours; } Picture;

static Picture draw(const PeModel *m, const char *name, int yaw) {
    Picture p = {0, 0};
    PeViewFit fit;
    PeView v = {160, 160, yaw, 0, 0, 0, 0};
    PeImage img = {160, 160, calloc(160 * 160, 4)};
    uint32_t seen[64];
    if (!img.rgba || !pe_model_fit(m, &fit) || !pe_model_render(m, &fit, &v, &img)) { free(img.rgba); return p; }
    for (int i = 0; i < 160 * 160; i++) {
        const uint8_t *px = img.rgba + 4 * i;
        if (px[3] != 255) continue;
        const uint32_t c = (uint32_t)px[0] << 16 | (uint32_t)px[1] << 8 | px[2];
        int k = 0;
        p.drawn++;
        while (k < p.colours && seen[k] != c) k++;
        if (k == p.colours && p.colours < 64) seen[p.colours++] = c;
    }
    const char *dir = getenv("PE_TEST_DIR");
    if (dir && *dir) {
        char path[1200];
        char file[96];
        size_t k = 0;
        for (; name[k] && k + 1 < sizeof file; k++)                      /* names have spaces and brackets */
            file[k] = (char)((name[k] >= 'a' && name[k] <= 'z') || (name[k] >= 'A' && name[k] <= 'Z') || (name[k] >= '0' && name[k] <= '9') ? name[k] : '-');
        file[k] = 0;
        snprintf(path, sizeof path, "%s/weapon-view-%s.ppm", dir, file);
        FILE *f = fopen(path, "wb");
        if (f) {
            fprintf(f, "P6\n160 160\n255\n");
            for (int i = 0; i < 160 * 160; i++) {
                const uint8_t *px = img.rgba + 4 * i, bg[3] = {16, 24, 40};
                fwrite(px[3] ? px : bg, 1, 3, f);
            }
            fclose(f);
        }
    }
    free(img.rgba);
    printf("  %s: %d pixels, %d+ colours\n", name, p.drawn, p.colours);
    return p;
}

/* A two-bone "person": bone 1 holds a textured quad (the weapon), bone 0 a triangle. */
static void made_up(PeImpModel *m) {
    memset(m, 0, sizeof *m);
    m->bones = m->parts = 2;
    m->parent = malloc(2 * sizeof *m->parent), m->parent[0] = -1, m->parent[1] = 0;
    m->rel = calloc(2, sizeof *m->rel), m->pos = calloc(2, sizeof *m->pos);
    m->pos[1][0] = m->rel[1][0] = 500;
    m->part = calloc(2, sizeof *m->part);
    m->part[0].tris = 1, m->part[0].tri = calloc(1, sizeof(PeImpFace));
    PeImpFace *t = m->part[0].tri;
    t->v[1][1] = -100, t->v[2][2] = 100, t->page = 3, t->clut = 7 << 6;
    m->part[1].quads = 1, m->part[1].quad = calloc(1, sizeof(PeImpFace));
    PeImpFace *q = m->part[1].quad;
    static const int16_t corner[4][3] = {{0, -50, -50}, {0, -50, 50}, {0, 50, -50}, {0, 50, 50}};
    static const uint8_t uv[4][2] = {{0, 0}, {63, 0}, {0, 63}, {63, 63}};
    memcpy(q->v, corner, sizeof corner), memcpy(q->uv, uv, sizeof uv);
    q->page = 4, q->clut = 9 << 6;                                       /* page 4: texel x 128 + u */
    m->pal_rows = 2, m->pal = calloc(2, sizeof *m->pal);
    m->pal[1][5] = 31;                                                   /* row 9 (the second): red */
    m->w = 256, m->h = 64, m->image = calloc(256 * 64, 1);
    for (int y = 0; y < 64; y++) for (int x = 128; x < 192; x++) m->image[y * 256 + x] = 5;
}

/* The part that is the weapon, or -1 when `id` isn't one. */
static int part_of(const char *id, uint32_t uses) {
    PeImpWeaponInfo in;
    if (pe_imp_weapon_info(id, &in)) return -1;
    CHECK(in.uses == uses && in.hands == 1);
    return in.part;
}

static void sources_test(void) {
    const uint32_t gun = PE_IMP_WEAPON_GUN, melee = PE_IMP_WEAPON_MELEE;
    PeImpWeaponInfo in;
    pe_imp_registry_reset();
    CHECK(pe_imp_weapon_info("re2:weapon/pl00w02", &in));                /* nobody registered */
    CHECK(!pe_imp_add_weapons(&g_re1_weapon_source) && !pe_imp_add_weapons(&g_re2_weapon_source) &&
          !pe_imp_add_weapons(&g_re3_weapon_source) && !pe_imp_add_weapons(&g_ff8_weapon_source) &&
          !pe_imp_add_weapons(&g_ff7_weapon_source));
    CHECK(pe_imp_add_weapons(&g_re2_weapon_source) && pe_imp_add_weapons(NULL) && pe_imp_weapon_sources() == 5);
    /* Resident Evil's hand and weapon are one part: to look at, not to hold */
    CHECK(part_of("re2:weapon/pl00w02", gun | melee) == 11 && part_of("re3:weapon/pl08w02", gun | melee) == 11);
    CHECK(part_of("re1:weapon/w02", gun | melee) == 14 && part_of("re1:weapon/w1b", gun | melee) == 14);
    CHECK(!pe_imp_weapon_info("re2:weapon/pl00w02", &in) && !(in.traits & PE_IMP_WEAPON_GRIPPED));
    CHECK(part_of("re2:weapon/pl00w00", 0) < 0 && part_of("re3:weapon/pl08w00", 0) < 0 &&
          part_of("re1:weapon/w00", 0) < 0 && part_of("re1:weapon/w30", 0) < 0);   /* empty hands */
    CHECK(part_of("re2:weapon/pl00w02/moves", 0) < 0 && part_of("re2:player/leon", 0) < 0 &&
          part_of("dc1:weapon/x", 0) < 0 && part_of("weapon/w02", 0) < 0 && part_of(NULL, 0) < 0);
    CHECK(!pe_imp_weapon_info("ff8:weapon/revolver", &in) && in.uses == (gun | melee) && in.part == -1 &&
          in.traits == PE_IMP_WEAPON_GRIPPED && in.owner_height > 0);    /* a gunblade is both */
    CHECK(!pe_imp_weapon_info("ff8:weapon/exeter", &in) && in.uses == gun);
    CHECK(!pe_imp_weapon_info("ff8:weapon/gauntlet", &in) && in.uses == melee && in.hands == 2 && (in.traits & PE_IMP_WEAPON_WORN));
    CHECK(!pe_imp_weapon_info("ff8:weapon/chain_whip", &in) && (in.traits & PE_IMP_WEAPON_JOINTED));
    CHECK(pe_imp_weapon_info("ff8:player/squall", &in));
    CHECK(!pe_imp_weapon_info("ff7:weapon/cloud/01", &in) && in.uses == melee && in.part == -1 &&
          in.traits == PE_IMP_WEAPON_GRIPPED && in.owner_height > 0);
    CHECK(!pe_imp_weapon_info("ff7:weapon/vincent/16", &in) && in.uses == gun);
    CHECK(!pe_imp_weapon_info("ff7:weapon/barret/02", &in) && in.uses == gun && (in.traits & PE_IMP_WEAPON_WORN));
    CHECK(pe_imp_weapon_info("ff7:weapon/cloud/17", &in) && pe_imp_weapon_info("ff7:battle/cloud", &in));
    pe_imp_registry_reset();
    CHECK(pe_imp_weapon_sources() == 0);
}

/* ---- a weapon out of a made-up hand (pe_imp_weapon_take) ---- */
static void add_box(PeImpPart *p, const double lo[3], const double hi[3], int page, int clut) {
    static const int side[6][4] = {{0, 1, 2, 3}, {4, 5, 6, 7}, {0, 1, 4, 5}, {2, 3, 6, 7}, {0, 2, 4, 6}, {1, 3, 5, 7}};
    p->quad = realloc(p->quad, (p->quads + 6) * sizeof *p->quad);
    for (int s = 0; s < 6; s++) {
        PeImpFace *f = &p->quad[p->quads++];
        memset(f, 0, sizeof *f);
        f->page = (uint16_t)page, f->clut = (uint16_t)(clut << 6);
        for (int j = 0; j < 4; j++)
            for (int c = 0; c < 3; c++) f->v[j][c] = (int16_t)(side[s][j] >> c & 1 ? hi[c] : lo[c]);
    }
}
static void bounds(const PeImpModel *m, int lo[3], int hi[3]) {
    for (int c = 0; c < 3; c++) lo[c] = 99999, hi[c] = -99999;
    for (uint32_t i = 0; i < m->part[0].quads; i++)
        for (int j = 0; j < 4; j++)
            for (int c = 0; c < 3; c++) {
                const int v = m->part[0].quad[i].v[j][c];
                if (v < lo[c]) lo[c] = v;
                if (v > hi[c]) hi[c] = v;
            }
}
static void take_test(void) {
    static const PeImpHand hand = {{0, 1, 0}, {1, 0, 0}};
    char why[200] = "";
    PeImpModel m, w;
    int lo[3], hi[3];
    made_up(&m);
    m.pos[1][1] = 2400;                                                  /* its height: the units stay */
    free(m.part[1].quad), memset(&m.part[1], 0, sizeof m.part[1]);
    add_box(&m.part[1], (const double[]){-80, 0, -80}, (const double[]){80, 400, 80}, 3, 7);            /* the hand: page 3 */
    add_box(&m.part[1], (const double[]){20, 100, 60}, (const double[]){70, 200, 90}, 3, 7);            /* its thumb */
    CHECK(pe_imp_weapon_take(&m, 1, &hand, PE_IMP_WEAPON_GUN, &w, why, sizeof why) == 1 && strstr(why, "empty"));
    add_box(&m.part[1], (const double[]){100, 150, -20}, (const double[]){140, 900, 20}, 4, 9);         /* a barrel over the fist */
    CHECK(!pe_imp_weapon_take(&m, 1, &hand, PE_IMP_WEAPON_GUN, &w, why, sizeof why));
    CHECK(w.parts == 1 && w.part[0].quads == 6 && !w.part[0].tris);
    bounds(&w, lo, hi);                                                  /* the fist's middle (0, 256, 0): ahead -z, top -y */
    CHECK(lo[2] == -644 && hi[2] == 106 && lo[1] == -140 && hi[1] == -100 && lo[0] == -20 && hi[0] == 20);
    CHECK(w.w == 128 && w.pal_rows == 1 && w.pal[0][5] == 31 && w.image[0] == 5);          /* its own page and palette only */
    pe_imp_model_free(&w);
    m.part[1].quads = 12;                                                /* a rifle: a receiver and its handle in one, no longer */
    add_box(&m.part[1], (const double[]){100, 150, -20}, (const double[]){200, 550, 20}, 4, 9);        /* than high, a barrel apart */
    add_box(&m.part[1], (const double[]){-200, 150, -20}, (const double[]){100, 250, 20}, 4, 9);
    add_box(&m.part[1], (const double[]){140, 560, -10}, (const double[]){160, 900, 10}, 4, 9);
    CHECK(!pe_imp_weapon_take(&m, 1, &hand, PE_IMP_WEAPON_GUN, &w, why, sizeof why));
    bounds(&w, lo, hi);                                                  /* level as it is: not turned to the receiver's diagonal */
    CHECK(lo[2] == -644 && hi[2] == 106 && lo[1] == -200 && hi[1] == 200);
    pe_imp_model_free(&w);
    m.part[1].quads = 12;
    add_box(&m.part[1], (const double[]){-500, 240, -5}, (const double[]){60, 270, 5}, 4, 9);           /* a blade, held downward */
    CHECK(!pe_imp_weapon_take(&m, 1, &hand, PE_IMP_WEAPON_MELEE, &w, why, sizeof why));
    bounds(&w, lo, hi);
    CHECK(lo[2] == -500 && hi[2] == 60 && hi[1] - lo[1] == 30);
    pe_imp_model_free(&w);
    m.part[1].quads = 6, m.part[1].quad[0].v[0][1] = 2000;               /* no hand to be seen */
    CHECK(pe_imp_weapon_take(&m, 1, &hand, PE_IMP_WEAPON_GUN, &w, why, sizeof why) == -1 && strstr(why, "told"));
    CHECK(pe_imp_weapon_take(&m, 7, &hand, PE_IMP_WEAPON_GUN, &w, why, sizeof why) == -1);
    pe_imp_model_free(&m);
}

/* A game nobody has heard of, with more weapons than any fixed list would hold, through the same
 * path and with no host of its own: the shared list needs nothing from either. */
static int made_up_describe(const char *id, PeImpWeaponInfo *out) {
    if (strncmp(id, "weapon/", 7)) return -1;
    out->uses = PE_IMP_WEAPON_MELEE, out->part = 1;
    return 0;
}
static int made_up_read(const uint8_t *data, uint32_t size, const char *path, PeImpSink *sink, char *why, size_t n) {
    (void)data, (void)size, (void)path, (void)why, (void)n;
    for (int i = 0; i <= 300; i++) {
        PeImpModel *m = malloc(sizeof *m);
        char id[40], name[40];
        if (!m) return -1;
        made_up(m);
        snprintf(id, sizeof id, i < 300 ? "weapon/stick%03d" : "player/holder", i);
        snprintf(name, sizeof name, "Stick %d", i);
        if (pe_imp_emit(sink, PE_IMP_MODEL, id, name, m)) return -1;
    }
    return 0;
}
static const PeImpReader k_made_up_reader = {{PE_IMP_API_VERSION, sizeof(PeImpReader)}, "madeup", "ps1", "sticks", 1,
                                             PE_IMP_MODEL, "STICKS.BIN", "weapon", made_up_read};
static const PeImpWeaponSource k_made_up_source = {{PE_IMP_API_VERSION, sizeof(PeImpWeaponSource)}, "madeup", made_up_describe};

/* An .iso of one folder with one file. */
static int made_up_disc(const char *path) {
    static uint8_t iso[22 * 2048];
    uint8_t *pvd = iso + 16 * 2048, *dir = iso + 18 * 2048;
    static const char k_file[] = "STICKS.BIN;1";
    memcpy(pvd, "\001CD001\001", 7);
    pvd[128] = 0, pvd[129] = 8, pvd[130] = 8;                              /* 2048-byte sectors */
    pvd[80] = 22, pvd[87] = 22;
    uint8_t *recs[4] = {pvd + 156, dir, dir + 34, dir + 68};
    for (int i = 0; i < 4; i++) {
        const uint32_t lba = i < 3 ? 18 : 19, size = i < 3 ? 2048 : 16;
        uint8_t *r = recs[i];
        r[0] = (uint8_t)(i < 3 ? 34 : 33 + sizeof k_file);
        r[2] = (uint8_t)lba, r[9] = (uint8_t)lba;
        r[10] = (uint8_t)size, r[11] = (uint8_t)(size >> 8), r[16] = (uint8_t)(size >> 8), r[17] = (uint8_t)size;
        r[25] = i < 3 ? 2 : 0, r[28] = 1, r[31] = 1;
        r[32] = (uint8_t)(i < 3 ? 1 : sizeof k_file - 1);
        if (i == 3) memcpy(r + 33, k_file, sizeof k_file - 1);
        else r[33] = i == 2;
    }
    memcpy(iso + 17 * 2048, "\377CD001\001", 7);
    FILE *f = fopen(path, "wb");
    if (!f) return -1;
    const int ok = fwrite(iso, 1, sizeof iso, f) == sizeof iso;
    return fclose(f) || !ok ? -1 : 0;
}

static void made_up_game_test(void) {
    const char *was = s_store, *iso = "pe-weapon-view-test/madeup.iso";
    PeImpScan sc;
    PeModelSource src;
    s_store = "pe-weapon-view-test/madeup-store";
    CHECK(!pe_imp_mkdirs(s_store) && !made_up_disc(iso));
    pe_imp_registry_reset();
    pe_ward_weapons_host(NULL);
    CHECK(!pe_imp_add_game("madeup", "Made Up", "Made Up") && !pe_imp_add_reader(&k_made_up_reader));
    CHECK(!pe_imp_scan(s_store, iso, NULL, &sc));
    if (sc.last_error[0]) printf("made-up disc: %s\n", sc.last_error);
    pe_ward_weapons_refresh();
    CHECK(pe_ward_weapons_count() == 0);                                 /* imported, but no weapon source */
    CHECK(!pe_ward_weapons_stale() && !pe_imp_add_weapons(&k_made_up_source));
    CHECK(pe_ward_weapons_stale());                                      /* a game that registers after the list was made */
    pe_ward_weapons_refresh();
    CHECK(!pe_ward_weapons_stale());
    CHECK(pe_ward_weapons_count() == 300);                               /* the person isn't one */
    CHECK(!strcmp(pe_ward_weapon_group(299), "Made Up") && !strcmp(pe_ward_weapon_note(0), "Imported from Made Up"));
    CHECK(!pe_imp_scan(s_store, iso, "madeup", &sc) && pe_ward_weapons_stale());      /* and a scan while playing */
    pe_ward_weapons_refresh();
    CHECK(pe_ward_weapons_count() == 300);
    CHECK(pe_ward_weapon_source(299, &src) && !pe_ward_weapon_source(300, &src) && !pe_ward_weapon_source(-1, &src));
    CHECK(pe_ward_weapon_source(299, &src));
    const PeModel *w = pe_model_load(&src);
    CHECK(w && w->faces == 1 && w->verts == 4);                          /* its part alone */
    pe_ward_weapons_release();
    pe_model_release_all();
    pe_imp_registry_reset();
    pe1_weapons_register();                                              /* Parasite Eve's, from here on */
    s_store = was;
}

int main(void) {
    char why[300] = "";
    PeImpModel m;
    PeModel out;

    sources_test();
    take_test();
    made_up_game_test();

    made_up(&m);                                                          /* the whole model */
    CHECK(!pe_model_from_imp(&m, -1, &out, why, sizeof why));
    CHECK(out.parts == 1 && out.faces == 2 && out.verts == 7 && out.commands == 1 && !out.anim);
    CHECK(out.vert[0][0] == 0 && out.vert[3][0] == 500);                  /* the quad at its bone */
    CHECK(out.face[1].quad && out.face[1].tpage == (0x80 | 1) && out.face[1].clut == (257 << 6));
    CHECK(out.face[0].tpage == 0x80 && out.face[0].clut == (256 << 6));
    pe_model_free(&out);
    CHECK(!pe_model_from_imp(&m, 1, &out, why, sizeof why));             /* the weapon alone */
    CHECK(out.faces == 1 && out.verts == 4);
    Picture p = draw(&out, "made-up", 0);                                /* it stands in the y-z plane */
    CHECK(p.drawn > 1000 && p.colours == 1);                             /* all red: the texture found */
    pe_model_free(&out);
    CHECK(pe_model_from_imp(&m, 5, &out, why, sizeof why) && strstr(why, "no part"));
    pe_imp_model_free(&m);

    const char *pe1 = getenv("PE_TEST_DISC"), *re2 = getenv("PE_TEST_RE2_DISC");
    s_pe_disc = pe1 && *pe1 ? pe1 : NULL;
    if (s_pe_disc) {                                                     /* the gun Aya holds */
        PeRoomBlobs blobs;
        CHECK(pe_disc_held_gun(&blobs));
        CHECK(pe_model_decode_held_gun(&blobs, &out));
        pe_disc_room_free(&blobs);
        CHECK(out.parts == 2 && out.verts == 39 && out.faces == 34);
        p = draw(&out, "pe-held-gun", 3072);
        CHECK(p.drawn > 500 && p.colours > 8);
        pe_model_free(&out);
    } else printf("PE_TEST_DISC not set: the held gun skipped\n");

    if (re2 && *re2) {                                                   /* imported weapons, as the screen lists them */
        PeImpScan sc;
        pe_imp_registry_reset();
        CHECK(!pe_imp_add_game("re2", "Resident Evil 2", "Resident Evil") && !pe_imp_add_weapons(&g_re2_weapon_source));
        CHECK(!pe_imp_add_reader(&g_re2_weapons_ps1));
        CHECK(!pe_imp_set_naming("re2", g_re2_naming));
        CHECK(!pe_imp_scan(s_store, re2, NULL, &sc));
        pe_ward_weapons_refresh();
        int first = -1, listed = 0;
        for (int k = 0; k < pe_ward_weapons_count(); k++)
            if (!strcmp(pe_ward_weapon_group(k), "Resident Evil 2")) { if (first < 0) first = k; listed++; }
        printf("weapons listed: %d (Resident Evil 2: %d)\n", pe_ward_weapons_count(), listed);
        CHECK(!strcmp(pe_ward_weapon_name(0), "Aya's gun") && !strcmp(pe_ward_weapon_group(0), "Parasite Eve"));
        CHECK(listed >= 25 && first == 1);       /* disc 2: 32 files, empty hands left out */
        for (int k = first; k < first + listed; k++)                     /* named "<weapon> (<who>)" */
            CHECK(strchr(pe_ward_weapon_name(k), '(') && strncmp(pe_ward_weapon_name(k), "No weapon", 9));
        CHECK(!strcmp(pe_ward_weapon_name(first), "Knife (Claire)"));
        for (int k = first; k > 0 && k < first + 3; k++) {
            PeModelSource src;
            char name[64];
            CHECK(pe_ward_weapon_source(k, &src) && src.kind == PE_MODEL_CALLBACK);
            const PeModel *w = pe_model_load(&src);
            CHECK(w != NULL);
            if (!w) continue;
            CHECK(pe_model_load(&src) == w);                             /* cached */
            snprintf(name, sizeof name, "re2-%s", pe_ward_weapon_name(k));
            p = draw(w, name, 3072);
            CHECK(p.drawn > 100 && p.colours > 4);
        }
        PeModelSource gun;                                               /* the gun, through the list */
        CHECK(pe_ward_weapon_source(0, &gun));
        const int reads = s_gun_reads;
        const PeModel *g = pe_model_load(&gun);
        CHECK(s_pe_disc ? g && g->faces == 34 : g == NULL);
        pe_ward_weapons_release();                                       /* the screen closed */
        CHECK(pe_model_load(&gun) == g || !s_pe_disc);                   /* read again, same storage */
        CHECK(!s_pe_disc || s_gun_reads == reads + 2);
        pe_ward_weapons_release();
        pe_model_release_all();
    } else printf("PE_TEST_RE2_DISC not set: imported weapons skipped\n");

    /* RE1, RE3, FF7 and FF8 the same way: every weapon listed and named, some drawn (PE_TEST_WEAPONS_ALL: all) */
    static const struct { const char *env, *game, *group; const PeImpReader *reader; const char *naming;
                          const PeImpWeaponSource *source; int least; } k_more[] = {
        {"PE_TEST_RE1_DISC", "re1", "Resident Evil", &g_re1_weapons_ps1, g_re1_naming, &g_re1_weapon_source, 10},
        {"PE_TEST_RE3_DISC", "re3", "Resident Evil 3", &g_re3_weapons_ps1, g_re3_naming, &g_re3_weapon_source, 10},
        {"PE_TEST_FF7_DISC", "ff7", "Final Fantasy VII", &g_ff7_weapon_ps1, g_ff7_naming, &g_ff7_weapon_source, 7},
        {"PE_TEST_FF8_DISC", "ff8", "Final Fantasy VIII", &g_ff8_weapon_ps1, g_ff8_naming, &g_ff8_weapon_source, 32},
    };
    for (size_t g = 0; g < sizeof k_more / sizeof k_more[0]; g++) {
        const char *disc = getenv(k_more[g].env);
        if (!disc || !*disc) { printf("%s not set: skipped\n", k_more[g].env); continue; }
        PeImpScan sc;
        pe_imp_registry_reset();
        CHECK(!pe_imp_add_game(k_more[g].game, k_more[g].group, k_more[g].group) && !pe_imp_add_weapons(k_more[g].source));
        CHECK(!pe_imp_add_reader(k_more[g].reader));
        CHECK(!pe_imp_set_naming(k_more[g].game, k_more[g].naming));
        CHECK(!pe_imp_scan(s_store, disc, NULL, &sc));
        pe_ward_weapons_refresh();
        int listed = 0;
        const int all = getenv("PE_TEST_WEAPONS_ALL") != NULL;
        for (int k = 0; k < pe_ward_weapons_count(); k++) {
            if (strcmp(pe_ward_weapon_group(k), k_more[g].group)) continue;
            printf("  %s\n", pe_ward_weapon_name(k));
            CHECK(strchr(pe_ward_weapon_name(k), '(') && strncmp(pe_ward_weapon_name(k), "No weapon", 9));
            if (listed++ >= 3 && !all) continue;
            PeModelSource src;
            char name[80];
            CHECK(pe_ward_weapon_source(k, &src));
            const PeModel *w = pe_model_load(&src);
            CHECK(w != NULL);
            if (!w) continue;
            snprintf(name, sizeof name, "%s-%s", k_more[g].game, pe_ward_weapon_name(k));
            p = draw(w, name, 3072);
            CHECK(p.drawn > 100);
        }
        printf("%s weapons listed: %d\n", k_more[g].game, listed);
        CHECK(listed >= k_more[g].least);
        pe_ward_weapons_release();
        pe_model_release_all();
    }

    printf(s_fail ? "weapon view FAILED\n" : "weapon view passed\n");
    return s_fail;
}
