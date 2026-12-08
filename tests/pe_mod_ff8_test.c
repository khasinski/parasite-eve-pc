/* pe_src_ff8's battle character reader (mods/pe_src_ff8/pe_src_ff8_model.c) and FF8DISC?.IMG
 * virtual disc expander (mods/import/core/pe_imp_ff8_img.c).
 *   synthetic   a minimal 23-bone 7-section battle .DAT: skeleton classified into the canonical
 *               15-bone human tree, 8-bit TIMs combined into 128x256, faces mapped to bones,
 *               passes pe_imp_fit_model(..., PE_IMP_USE_COSTUME); bad/truncated inputs refused.
 *   disc        with PE_TEST_FF8_DISC (Final Fantasy VIII CD1 .cue): all 17 playable party
 *               character battle models discovered, parsed, and pass PE_IMP_USE_COSTUME fit. */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pe_imp.h"
#include "pe_imp_fit.h"
#include "pe_imp_internal.h"
#include "pe_src_ff8.h"

static uint8_t s_buf[1 << 18];
static uint32_t s_at;

static void w8(unsigned v) { s_buf[s_at++] = (uint8_t)v; }
static void w16(unsigned v) { w8(v & 255u); w8((v >> 8) & 255u); }
static void w32(uint32_t v) { w16(v & 0xFFFFu); w16(v >> 16); }
static void put32(uint32_t where, uint32_t v) {
    for (int i = 0; i < 4; i++) s_buf[where + (uint32_t)i] = (uint8_t)(v >> (8 * i));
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

    /* Header: nsec = 7, then 8 section offsets. */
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

    /* Sec 1: Geometry (1 object, 3 vertex groups: chest=1, head=9, hips=2; 2 tris + 1 quad). */
    uint32_t s1 = s_at;
    put32(sec_hdr + 1 * 4, s1);
    w32(1);   /* nobjs */
    w32(8);   /* obj[0] offset relative to s1 */
    w16(3);   /* nvdata */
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
    /* Align to 4 bytes relative to s1 */
    while ((s_at - s1) & 3u) w8(0);
    w16(2); w16(1); w32(0); w32(0); /* 2 tris, 1 quad, 8 bytes pad */
    /* Tri 0 (chest, clut 0x3800) */
    w16(0); w16(1); w16(2); w8(10); w8(10); w8(20); w8(10); w16(0x3800); w8(10); w8(20); w16(0x00aa);
    /* Tri 1 (head, clut 0x3840) */
    w16(3); w16(4); w16(5); w8(10); w8(140); w8(20); w8(140); w16(0x3840); w8(10); w8(150); w16(0x00aa);
    /* Quad 0 (hips, clut 0x3800) */
    w16(6); w16(7); w16(8); w16(9); w8(30); w8(30); w16(0x3800); w8(40); w8(30); w16(0x00aa); w8(30); w8(40); w8(40); w8(40);

    /* Sec 2..4: empty */
    put32(sec_hdr + 2 * 4, s_at);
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
        w32(9); /* 8-bit + CLUT */
        w32(12 + 256 * 2);
        w16(0); w16((uint16_t)(224 + t)); w16(256); w16(1);
        for (int c = 0; c < 256; c++) w16((uint16_t)(c + t * 32));
        uint32_t ih = t == 0 ? 128u : 96u;
        w32(12 + 128u * ih);
        w16(640); w16((uint16_t)(t * 128)); w16(64); w16((uint16_t)ih);
        for (uint32_t p = 0; p < 128u * ih; p++) w8((uint8_t)((p + (uint32_t)t) & 255u));
    }

    /* Sec 6: empty + end offset */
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

    /* Must pass PE_IMP_USE_COSTUME fit! */
    PeImpModel fitted;
    PeImpFitInfo info;
    assert(pe_imp_fit_model(&m, "ff8:player/squall", PE_IMP_USE_COSTUME, &fitted, &info, why, sizeof why) == 0);
    assert(info.person == 1 && info.skinned == 0 && info.faces == 3);
    assert(info.height >= 1800 && info.height <= 2000);
    pe_imp_model_free(&fitted);
    pe_imp_model_free(&m);

    /* Truncated inputs must be refused cleanly. */
    assert(ff8_battle_char_parse(s_buf, 16, &m, why, sizeof why) == -1);
    assert(ff8_battle_char_parse(s_buf, sz / 2, &m, why, sizeof why) == -1);
}

static void test_disc(const char *disc_path) {
    char why[160] = "";
    PeImpDisc *d = pe_imp_disc_open(disc_path, why, sizeof why);
    if (!d) {
        fprintf(stderr, "pe_imp_disc_open(%s) failed: %s\n", disc_path, why);
        assert(0);
    }

    int found = 0;
    int nfiles = pe_imp_disc_files(d);
    for (int i = 0; i < nfiles; i++) {
        const char *name = pe_imp_disc_name(d, i);
        if (!pe_imp_match(g_ff8_battle_char_ps1.match, name)) continue;
        uint8_t *data = NULL;
        uint32_t size = 0;
        assert(pe_imp_disc_read(d, i, &data, &size, why, sizeof why) == 0);

        PeImpModel m, fitted;
        PeImpFitInfo info;
        if (ff8_battle_char_parse(data, size, &m, why, sizeof why) != 0) {
            fprintf(stderr, "ff8_battle_char_parse(%s) failed: %s\n", name, why);
            assert(0);
        }
        if (pe_imp_fit_model(&m, "ff8:player/test", PE_IMP_USE_COSTUME, &fitted, &info, why, sizeof why) != 0) {
            fprintf(stderr, "pe_imp_fit_model(%s) failed: %s\n", name, why);
            assert(0);
        }
        assert(info.person == 1 && info.faces >= 500);
        printf("  OK %-24s  faces=%u  height=%d  pages=%u\n", name, (unsigned)info.faces, (int)info.height, (unsigned)info.pages);
        pe_imp_model_free(&fitted);
        pe_imp_model_free(&m);
        free(data);
        found++;
    }
    assert(found == 17);
    pe_imp_disc_close(d);
    printf("test-mod-ff8 disc: all %d playable battle characters parsed and fitted!\n", found);
}

int main(void) {
    test_synthetic();
    const char *disc = getenv("PE_TEST_FF8_DISC");
    if (disc && *disc) test_disc(disc);
    printf("test-mod-ff8: PASS\n");
    return 0;
}
