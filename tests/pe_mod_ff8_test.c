/* pe_src_ff8's battle character reader (mods/pe_src_ff8/pe_src_ff8_model.c) and FF8DISC?.IMG
 * virtual disc expander (mods/import/core/pe_imp_ff8_img.c).
 *   synthetic   a minimal 23-bone 7-section battle .DAT: skeleton classified into the canonical
 *               15-bone human tree, 8-bit TIMs combined into 128x256, faces mapped to bones,
 *               passes pe_imp_fit_model(..., PE_IMP_USE_COSTUME); bad/truncated inputs refused.
 *   weapons     a made-up held weapon and a made-up pair of gloves, whole, cut short and damaged;
 *               with the disc, all 32, and the 13 guns checked to be held at their owner's hand.
 *   disc        with PE_TEST_FF8_DISC (Final Fantasy VIII CD1 .cue): scans all 17 playable party
 *               character battle models into a catalog store, fits each for PE_IMP_USE_COSTUME,
 *               and with PE_TEST_DISC builds real PE1 Wardrobe costume packs via pe_skin_build(),
 *               and the own-proportions fits of Squall (SeeD), whose knee opened, and Edea, whose
 *               halo was squashed with her chest. Every costume built is whole (pe_costume_check.h),
 *               and only Edea's veil is half see-through. PE_TEST_FF8_ALL builds all 17, not six. */
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pe_imp.h"
#include "pe_imp_fit.h"
#include "pe_imp_internal.h"
#include "pe_src_ff8.h"
#ifdef PE_FF8_SKIN_BUILD
#include "pe_costume_check.h"
#include "pe_imp_pe.h"
#include "pe_skin_build.h"
#include "adapters/pe1/pe1_fit_check.h"
#endif

static uint8_t s_buf[1 << 18];
static uint32_t s_at;

static void w8(unsigned v) { s_buf[s_at++] = (uint8_t)v; }
static void w16(unsigned v) { w8(v & 255u); w8((v >> 8) & 255u); }
static void w32(uint32_t v) { w16(v & 0xFFFFu); w16(v >> 16); }
static void put32(uint32_t where, uint32_t v) {
    for (int i = 0; i < 4; i++) s_buf[where + (uint32_t)i] = (uint8_t)(v >> (8 * i));
}
/* an LSB-first bit stream, as FF8's animation frames are */
static uint32_t s_bit;
static void wbits(uint32_t v, int count) {
    for (int i = 0; i < count; i++, s_bit++)
        if ((v >> i) & 1u) s_buf[s_at + (s_bit >> 3)] |= (uint8_t)(1u << (s_bit & 7));
}

/* Build a minimal valid 7-section, 23-bone Squall-like FF8 battle character .DAT. */
static uint32_t build_synthetic_dat(void) {
    static const int16_t k_par[23] = {
        -1, 0, 0,
        1, 1, 1,
        2, 2,
        3, 4, 5,
        6, 7,
        8, 10,
        11, 12,
        13, 14,
        15, 16,
        17, 18
    };
    static const int16_t k_len[23] = {
        0, -4300, -3200,
        -1400, -1200, -1400,
        -1100, -1100,
        -1500, -2600, -1500,
        -5400, -5400,
        -3700, -3700,
        -7700, -7700,
        -3300, -3300,
        -1900, -1900,
        -1400, -1100
    };
    memset(s_buf, 0, sizeof s_buf);
    s_at = 0;

    w32(7);
    uint32_t sec_hdr = s_at;
    for (int i = 0; i < 8; i++) w32(0);

    /* Sec 0: Skeleton (16 + 23 * 48 bytes). */
    put32(sec_hdr + 0 * 4, s_at);
    w16(23); w16(175);
    for (int i = 0; i < 6; i++) w16(0);
    for (int b = 0; b < 23; b++) {
        w16((uint16_t)k_par[b]);
        w16((uint16_t)k_len[b]);
        for (int k = 0; k < 22; k++) w16(0);
    }

    /* Sec 1: Geometry (1 object, 5 vertex groups: chest=1, head=9, hips=2, then one toe on each
     * foot (19, 20) to say which way the body faces; 2 tris + 1 quad). */
    uint32_t s1 = s_at;
    put32(sec_hdr + 1 * 4, s1);
    w32(1);
    w32(8);
    w16(5);
    /* Group 0: bone 1 (chest), 3 verts */
    w16(1); w16(3);
    w16((uint16_t)0); w16((uint16_t)0); w16((uint16_t)-100);
    w16((uint16_t)500); w16((uint16_t)0); w16((uint16_t)-100);
    w16((uint16_t)0); w16((uint16_t)500); w16((uint16_t)-400);
    /* Group 1: bone 9 (head), 3 verts */
    w16(9); w16(3);
    w16((uint16_t)0); w16((uint16_t)0); w16((uint16_t)-100);
    w16((uint16_t)400); w16((uint16_t)0); w16((uint16_t)-100);
    w16((uint16_t)0); w16((uint16_t)400); w16((uint16_t)-500);
    /* Group 2: bone 2 (hips), 4 verts */
    w16(2); w16(4);
    w16((uint16_t)0); w16((uint16_t)0); w16((uint16_t)-100);
    w16((uint16_t)400); w16((uint16_t)0); w16((uint16_t)-100);
    w16((uint16_t)0); w16((uint16_t)400); w16((uint16_t)-500);
    w16((uint16_t)400); w16((uint16_t)400); w16((uint16_t)-500);
    /* Groups 3, 4: the feet (bones 19, 20), a toe each */
    for (int f = 0; f < 2; f++) { w16((uint16_t)(19 + f)); w16(1); w16((uint16_t)-600); w16(0); w16(0); }
    while ((s_at - s1) & 3u) w8(0);
    w16(2); w16(1); w32(0); w32(0);
    w16(0); w16(1); w16(2); w8(10); w8(10); w8(20); w8(10); w16(0x3800); w8(10); w8(20); w16(0x00aa);
    w16(3); w16(4); w16(5); w8(10); w8(140); w8(20); w8(140); w16(0x3840); w8(10); w8(150); w16(0x02aa);   /* half see-through */
    w16(6); w16(7); w16(8); w16(9); w8(30); w8(30); w16(0x3800); w8(40); w8(30); w16(0x00aa); w8(30); w8(40); w8(40); w8(40);

    /* Sec 2: one animation of one frame: the root at 0, then every bone unturned but the hips
     * (bone 2) and the clavicles (3, 5), half a turn about X so legs and arms hang down. */
    uint32_t s2 = s_at;
    put32(sec_hdr + 2 * 4, s2);
    w32(1); w32(8); w8(1);
    s_bit = 0;
    for (int c = 0; c < 3; c++) wbits(0, 2), wbits(0, 3);             /* position: 3-bit zeros */
    wbits(0, 1);                                                       /* no extra values */
    for (int b = 0; b < 23; b++)
        for (int c = 0; c < 3; c++) {
            if ((b == 2 || b == 3 || b == 5) && c == 0) wbits(1, 1), wbits(3, 2), wbits(0x800, 12);   /* -180 degrees */
            else wbits(0, 1);
        }
    s_at += (s_bit + 7) / 8;
    put32(sec_hdr + 3 * 4, s_at);
    put32(sec_hdr + 4 * 4, s_at);

    /* Sec 5: 2 8-bit TIMs (128x128 @ y=0 clut=(0,224), 128x96 @ y=128 clut=(0,225)). */
    uint32_t s5 = s_at;
    put32(sec_hdr + 5 * 4, s5);
    w32(2);
    uint32_t tim_tbl = s_at;
    w32(0); w32(0);
    for (int t = 0; t < 2; t++) {
        put32(tim_tbl + (uint32_t)t * 4, s_at - s5);
        w32(0x10);
        w32(9);
        w32(12 + 256 * 2);
        w16(0); w16((uint16_t)(224 + t)); w16(256); w16(1);
        for (int c = 0; c < 256; c++) w16((uint16_t)(c + t * 32));
        uint32_t ih = t == 0 ? 128u : 96u;
        w32(12 + 128u * ih);
        w16(640); w16((uint16_t)(t * 128)); w16(64); w16((uint16_t)ih);
        for (uint32_t p = 0; p < 128u * ih; p++) w8((uint8_t)((p + (uint32_t)t) & 255u));
    }

    put32(sec_hdr + 6 * 4, s_at);
    put32(sec_hdr + 7 * 4, s_at);
    return s_at;
}

static void test_synthetic(void) {
    uint32_t sz = build_synthetic_dat();
    PeImpModel m;
    char why[160] = "";
    assert(ff8_battle_char_parse(s_buf, sz, &m, why, sizeof why) == 0);
    assert(m.bones == 15 && m.parts == 15);
    assert(m.w == 128 && m.h == 256 && m.pal_rows == 2);
    assert(m.part[0].tris == 1 && m.part[8].tris == 1 && m.part[1].quads == 1);
    assert(m.part[8].tri[0].page & PE_IMP_FACE_BLEND);
    assert(!(m.part[0].tri[0].page & PE_IMP_FACE_BLEND) && !(m.part[1].quad[0].page & PE_IMP_FACE_BLEND));
    assert(m.pos[4][1] > m.pos[1][1] && m.pos[1][1] > m.pos[8][1]);   /* posed: feet below hips below neck */

    PeImpModel fitted;
    PeImpFitInfo info;
    assert(pe_imp_fit_model(&m, "ff8:player/squall", PE_IMP_USE_COSTUME, &fitted, &info, why, sizeof why) == 0);
    assert(info.person == 1 && info.skinned == 0 && info.faces == 3);
    assert(info.height >= 1800 && info.height <= 2000);
    pe_imp_model_free(&fitted);
    pe_imp_model_free(&m);

    assert(ff8_battle_char_parse(s_buf, 16, &m, why, sizeof why) == -1);
    assert(ff8_battle_char_parse(s_buf, sz / 2, &m, why, sizeof why) == -1);
}

/* A made-up held weapon on build_synthetic_dat's person: two bones, one triangle on the second, a
 * 128x32 picture at row 224. `worn`: the 5-section kind, a triangle on each hand bone (21, 22). */
static uint8_t s_owner[1 << 17];
static uint32_t s_owner_size;
static uint32_t build_weapon_dat(int worn) {
    const int nsec = worn ? 5 : 8;
    memset(s_buf, 0, sizeof s_buf);
    s_at = 0;
    w32((uint32_t)nsec);
    const uint32_t hdr = s_at;
    int sec = 0;
    for (int i = 0; i <= nsec; i++) w32(0);
    if (!worn) {
        put32(hdr + 4 * (uint32_t)sec++, s_at);
        w16(2);
        for (int i = 0; i < 7; i++) w16(0);
        for (int b = 0; b < 2; b++) {
            w16(b ? 0 : 0xFFFF), w16(b ? (uint16_t)-5000 : (uint16_t)-1000);
            for (int k = 0; k < 22; k++) w16(0);
        }
    }
    const uint32_t mesh = s_at;
    put32(hdr + 4 * (uint32_t)sec++, s_at);
    w32(1), w32(8), w16(worn ? 2 : 1);
    for (int g = 0; g < (worn ? 2 : 1); g++) {
        w16((unsigned)(worn ? 21 + g : 1)), w16(3);
        static const int16_t v[3][3] = {{100, 0, 0}, {0, 200, 0}, {0, 0, -3000}};
        for (int i = 0; i < 3; i++) for (int c = 0; c < 3; c++) w16((uint16_t)v[i][c]);
    }
    while ((s_at - mesh) & 3u) w8(0);
    w16(worn ? 2 : 1), w16(0), w32(0), w32(0);
    for (unsigned g = 0; g < (worn ? 2u : 1u); g++) {
        w16(3 * g), w16(3 * g + 1), w16(3 * g + 2);
        w8(127), w8(255), w8(0), w8(224), w16(0x3800), w8(5), w8(230), w16(0x00aa);
    }
    if (!worn) {                                                           /* one frame, nothing turned */
        put32(hdr + 4 * (uint32_t)sec++, s_at);
        w32(1), w32(8), w8(1), w32(0), w32(0), w32(0);
    }
    while (sec < (worn ? 4 : 6)) put32(hdr + 4 * (uint32_t)sec++, s_at);
    put32(hdr + 4 * (uint32_t)sec++, s_at);
    w32(1), w32(8), w32(0x10), w32(9), w32(12 + 512), w16(0), w16(224), w16(256), w16(1);
    for (unsigned c = 0; c < 256; c++) w16(c);
    w32(12 + 128 * 32), w16(640), w16(224), w16(64), w16(32);
    for (unsigned p = 0; p < 128 * 32; p++) w8(p & 255u);
    while (sec <= nsec) put32(hdr + 4 * (uint32_t)sec++, s_at);
    return s_at;
}

static void test_weapon_synthetic(void) {
    char why[200] = "";
    PeImpModel m;
    s_owner_size = build_synthetic_dat();
    memcpy(s_owner, s_buf, s_owner_size);
    double scale = 0;
    assert(!ff8_battle_char_scale(s_owner, s_owner_size, &scale, why, sizeof why) && scale > 0);
    for (int worn = 0; worn < 2; worn++) {
        const uint32_t size = build_weapon_dat(worn);
        if (ff8_weapon_parse(s_buf, size, s_owner, s_owner_size, &m, why, sizeof why)) { fprintf(stderr, "%s\n", why); abort(); }
        assert(m.parts == (worn ? 2u : 1u) && m.bones == m.parts && m.part[0].tris == 1 && !m.part[0].quads);
        assert(m.w == 128 && m.h == 32 && m.pal_rows == 1 && m.pal[0][77] == 77);
        const PeImpFace *f = m.part[0].tri;                               /* corners 0, 2, 1 of the file */
        const int bone = worn ? 0 : -1000;                                 /* the second bone, straight along -z */
        assert(f->v[0][0] == 0 && f->v[0][1] == (int)llround(-100 * scale) && f->v[0][2] == (int)llround(bone * scale));
        assert(f->v[1][2] == (int)llround((bone - 3000) * scale) && !f->v[1][0] && !f->v[1][1]);   /* ahead */
        assert(f->v[2][0] == (int)llround(200 * scale) && !f->v[2][1]);
        /* a triangle's file holds corner 2's place first, then 0's and 1's; rows count from the picture's top */
        assert(!f->uv[0][0] && !f->uv[0][1] && f->uv[1][0] == 127 && f->uv[1][1] == 31 && f->uv[2][0] == 5 && f->uv[2][1] == 6);
        PeImpModel fitted;
        assert(!pe_imp_fit_model(&m, "ff8:weapon/revolver", PE_IMP_USE_PROP, &fitted, NULL, why, sizeof why));
        pe_imp_model_free(&fitted);
        pe_imp_model_free(&m);
        Ff8Grip grip;
        assert(ff8_weapon_grip(s_buf, size, s_owner, s_owner_size, &grip, why, sizeof why) == (worn ? -1 : 0));
        if (!worn) assert(grip.anims == 1 && grip.agree == 1);
        /* cut short anywhere, or any one byte of the layout damaged: refused or read, never past the end */
        uint8_t *exact = malloc(size);
        assert(exact);
        for (uint32_t cut = 0; cut < size; cut += cut < 700 ? 1 : 97) {
            uint8_t *part = malloc(cut ? cut : 1);
            assert(part);
            memcpy(part, s_buf, cut);
            assert(ff8_weapon_parse(part, cut, s_owner, s_owner_size, &m, why, sizeof why) == -1);
            free(part);
        }
        for (uint32_t at = 0; at < 700 && at < size; at++)
            for (int k = 0; k < 3; k++) {
                static const uint8_t bad[3] = {0x00, 0x7F, 0xFF};
                memcpy(exact, s_buf, size);
                exact[at] = bad[k];
                if (!ff8_weapon_parse(exact, size, s_owner, s_owner_size, &m, why, sizeof why)) pe_imp_model_free(&m);
                (void)ff8_weapon_grip(exact, size, s_owner, s_owner_size, &grip, why, sizeof why);
            }
        free(exact);
        assert(ff8_weapon_parse(s_buf, size, s_owner, 16, &m, why, sizeof why) == -1);      /* a broken owner */
    }
    assert(ff8_weapon_parse(s_owner, s_owner_size, s_owner, s_owner_size, &m, why, sizeof why) == -1);   /* a person */
}

/* Every weapon on the disc: read, described, in the neutral frame, and held where the hand is. */
static void test_weapons_disc(const char *disc_path) {
    const char *store = "pe-ff8-test/weapons";
    char why[300] = "";
    PeImpScan sc;
    PeImpAsset *a = NULL;
    pe_imp_registry_reset();
    assert(!pe_imp_add_game("ff8", "Final Fantasy VIII", "Final Fantasy VIII") && !pe_imp_add_reader(&g_ff8_weapon_ps1) &&
           !pe_imp_set_naming("ff8", g_ff8_naming) && !pe_imp_add_weapons(&g_ff8_weapon_source));
    const int rc = pe_imp_scan(store, disc_path, "ff8", &sc);
    if (sc.last_error[0]) printf("  weapons: %s\n", sc.last_error);
    assert(!rc && !sc.refused && sc.items + sc.skipped == 32);
    const int n = pe_imp_catalog_assets(store, "ff8", &a);
    int weapons = 0, guns = 0, melee = 0;
    for (int i = 0; i < n; i++) {
        PeImpWeaponInfo in;
        PeImpModel m;
        assert(!pe_imp_weapon_info(a[i].id, &in));                        /* every slot is named */
        assert(!pe_imp_fit(store, a[i].id, PE_IMP_USE_PROP, &m, NULL, why, sizeof why));
        assert((int)m.parts == in.hands && m.w == 128);
        int lo[3] = {32767, 32767, 32767}, hi[3] = {-32768, -32768, -32768};
        uint32_t faces = 0;
        for (int quad = 0; quad < 2; quad++)
            for (uint32_t f = 0; f < (quad ? m.part[0].quads : m.part[0].tris); f++, faces++)
                for (int j = 0; j < 3 + quad; j++)
                    for (int c = 0; c < 3; c++) {
                        const int v = (quad ? m.part[0].quad : m.part[0].tri)[f].v[j][c];
                        if (v < lo[c]) lo[c] = v;
                        if (v > hi[c]) hi[c] = v;
                    }
        printf("  OK %-28s %-28s faces=%-3u x %d..%d  y %d..%d  z %d..%d\n", a[i].id, a[i].name, (unsigned)faces, lo[0], hi[0], lo[1], hi[1], lo[2], hi[2]);
        if (in.uses & PE_IMP_WEAPON_GUN) {                                 /* the first version's 13 */
            assert(2 * -lo[2] > 3 * hi[2] && -lo[2] > in.owner_height / 4);   /* further ahead of the grip than its stock behind */
            assert(hi[0] - lo[0] < hi[1] - lo[1]);                         /* thinner than it is tall */
            guns++;
        }
        if (in.uses & PE_IMP_WEAPON_MELEE) melee++;
        weapons++;
        pe_imp_model_free(&m);
    }
    free(a);
    assert(weapons == 32 && guns == 13 && melee == 27);

    static const char *const k_held[] = {"D0W000", "D0W001", "D0W002", "D0W003", "D0W004", "D0W005", "D0W006", "D2W000",
                                         "D2W001", "D2W002", "D2W003", "D6W000", "D8W000"};
    PeImpDisc *d = pe_imp_disc_open(disc_path, why, sizeof why);
    assert(d);
    for (size_t i = 0; i < sizeof k_held / sizeof k_held[0]; i++) {
        uint8_t *w = NULL, *o = NULL;
        uint32_t ws, os;
        char path[64];
        Ff8Grip g;
        snprintf(path, sizeof path, "FF8/BATTLE/%s.DAT", k_held[i]);
        assert(!pe_imp_disc_read(d, pe_imp_disc_find(d, path), &w, &ws, why, sizeof why));
        snprintf(path, sizeof path, "FF8/BATTLE/%.2sC000.DAT", k_held[i]);
        assert(!pe_imp_disc_read(d, pe_imp_disc_find(d, path), &o, &os, why, sizeof why));
        assert(!ff8_weapon_grip(w, ws, o, os, &g, why, sizeof why));
        printf("  %s held at bone %d (%.0f, %.0f, %.0f), %d of %d animations, %.1f off\n", k_held[i], g.bone, g.at[0], g.at[1], g.at[2], g.agree, g.anims, g.miss);
        assert(g.agree * 4 >= g.anims * 3);                                /* its origin is its grip ... */
        assert(g.at[2] < -0.03 * FF8_TARGET_HEIGHT && g.at[2] > -0.12 * FF8_TARGET_HEIGHT);   /* ... a palm past the wrist */
        free(w), free(o);
    }
    pe_imp_disc_close(d);
    printf("test-mod-ff8 disc: all 32 weapons read, 13 guns held at the hand\n");
}

#ifdef PE_FF8_SKIN_BUILD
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

#ifdef PE_FF8_SKIN_BUILD
/* The chest part's width in a built costume, across its bone. */
static int chest_width(const PeImpBuf *model) {
    PeImpRec *recs = NULL;
    PeImpMd md;
    assert(pe_imp_records(model, 0x0C, &recs) > 0 && !pe_imp_md_decode(model, recs[0].off, &md));
    free(recs);
    const PeImpPtab *t = &md.ptab[g_pe1_skeleton.bone[PE_JOINT_CHEST]];
    int lo = 32767, hi = -32768;
    for (int i = t->vs; i < t->vs + t->vc; i++) {
        if (md.V[i][0] < lo) lo = md.V[i][0];
        if (md.V[i][0] > hi) hi = md.V[i][0];
    }
    pe_imp_md_free(&md);
    return hi - lo;
}

static void test_own_fit(PeImpPe *pe, const char *id, const PeImpModel *m, const int16_t (*normals)[4]) {
    const PeSkinFitOptions opt[2] = {{.proportions = 1, .bind = 1}, {.proportions = 1, .bind = 1, .width = 1}};
    const int edea = strstr(id, "edea") != NULL;
    PeImpBuf aya;
    Pe1FitCheck c[2];
    int chest[2];
    char why[300] = "";
    assert(!pe_imp_pe_image(pe, 20, &aya));
    for (int i = 0; i < 2; i++) {
        PeSkinOut o;
        assert(!pe_skin_build_with(pe, m, &g_ff8_human_rig, normals, &opt[i], NULL, &o, why, sizeof why));
        assert(costume_whole(&o) && (costume_blended(&o.model) > 0) == edea);
        assert(!pe1_fit_check(&aya, &o.model, 0, NULL, &c[i], why, sizeof why));
        chest[i] = chest_width(&o.model);
        pe_skin_files_free(&o);
    }
    pe_imp_buf_free(&aya);
    printf("     own proportions: joint gap %.2f%% bound, %.2f%% sized; chest and what's on it %d wide, %d sized\n",
           100 * c[0].gap, 100 * c[1].gap, chest[0], chest[1]);
    assert(c[1].gap < 0.02);                                   /* Squall (SeeD)'s knee: 4.9% when its two sides were cut apart */
    if (edea) assert(chest[0] > 500 && abs(chest[1] - chest[0]) <= 2);   /* her halo, whole: it was 0.6 of its width */
}
#endif

static void test_disc(const char *disc_path) {
    const char *store = "pe-ff8-test/store";
    pe_imp_registry_reset();
    assert(!pe_imp_add_game("ff8", "Final Fantasy VIII", "Final Fantasy VIII"));
    assert(!pe_imp_add_reader(&g_ff8_battle_char_ps1));
    assert(!pe_imp_set_naming("ff8", g_ff8_naming));
    assert(!pe_imp_add_rig("ff8", "player/", &g_ff8_human_rig));

    PeImpScan sc;
    int rc = pe_imp_scan(store, disc_path, "ff8", &sc);
    printf("  scan: %d files read, %d items, %d skipped, %d refused%s%s\n", sc.files_read, sc.items, sc.skipped, sc.refused,
           sc.last_error[0] ? ", last: " : "", sc.last_error);
    assert(!rc && sc.refused == 0 && sc.items + sc.skipped == 17);

    static const char *k_ids[17] = {
        "ff8:player/squall", "ff8:player/squall_seed",
        "ff8:player/zell", "ff8:player/zell_seed",
        "ff8:player/irvine", "ff8:player/quistis", "ff8:player/rinoa",
        "ff8:player/selphie", "ff8:player/selphie_seed",
        "ff8:player/seifer", "ff8:player/edea",
        "ff8:player/laguna_soldier", "ff8:player/laguna",
        "ff8:player/kiros_soldier", "ff8:player/kiros",
        "ff8:player/ward_soldier", "ff8:player/ward"
    };

#ifdef PE_FF8_SKIN_BUILD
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
    }
#endif

    for (size_t i = 0; i < 17; i++) {
        PeImpModel fitted;
        PeImpFitInfo info;
        char why[300] = "";
        rc = pe_imp_fit(store, k_ids[i], PE_IMP_USE_COSTUME, &fitted, &info, why, sizeof why);
        if (rc) fprintf(stderr, "pe_imp_fit(%s) failed: %s\n", k_ids[i], why);
        assert(!rc && info.person == 1 && info.faces >= 500);
        printf("  OK %-26s  faces=%u  height=%d  pages=%u\n", k_ids[i], (unsigned)info.faces, (int)info.height, (unsigned)info.pages);
#ifdef PE_FF8_SKIN_BUILD
        if (pe && (i < 6 || getenv("PE_TEST_FF8_ALL"))) {
            PeSkinOut o;
            char folder[300];
            snprintf(folder, sizeof folder, "pe-ff8-test/skins/%s.ff8", strchr(k_ids[i], '/') + 1);
            int b = pe_skin_build(pe, &fitted, &g_ff8_human_rig, (const int16_t (*)[4])normals, NULL, &o, why, sizeof why);
            if (b) fprintf(stderr, "pe_skin_build(%s) failed: %s\n", k_ids[i], why);
            assert(!b && o.vertices > 0 && o.groups > 0 && costume_whole(&o));
            assert((costume_blended(&o.model) > 0) == (strstr(k_ids[i], "edea") != NULL));
            printf("     costume built: %d verts, %d quads, %d tris, %d groups\n", o.vertices, o.quads, o.tris, o.groups);
            assert(!pe_imp_mkdirs(folder) && !pe_skin_write(&o, folder, why, sizeof why));
            pe_skin_files_free(&o);
        }
        if (pe && (!strcmp(k_ids[i], "ff8:player/squall_seed") || !strcmp(k_ids[i], "ff8:player/edea")))
            test_own_fit(pe, k_ids[i], &fitted, (const int16_t (*)[4])normals);
#endif
        pe_imp_model_free(&fitted);
    }

#ifdef PE_FF8_SKIN_BUILD
    if (pe) pe_imp_pe_close(pe);
#endif
    printf("test-mod-ff8 disc: all 17 playable battle characters scanned, fitted, and verified!\n");
}

int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    test_synthetic();
    test_weapon_synthetic();
    const char *disc = getenv("PE_TEST_FF8_DISC");
    if (disc && *disc) test_disc(disc), test_weapons_disc(disc);
    printf("test-mod-ff8: PASS\n");
    return 0;
}
