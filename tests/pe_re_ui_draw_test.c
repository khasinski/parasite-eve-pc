/* RE-Play's menus drawn into a picture (hosts/pe1/pe_re_ui_draw.c), with no window: item icons in the
 * status screen and the item box, the category tag when a game has none, the memory given back.
 * PE_TEST_RE2_DISC also draws them with the disc's own icons; PE_TEST_RE_UI_OUT=<folder> keeps the
 * pictures (.ppm). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#if defined(__GLIBC__) && (__GLIBC__ > 2 || __GLIBC_MINOR__ >= 33)
#include <malloc.h>
#define HELD() mallinfo2().uordblks
#else
#define HELD() ((size_t)0)
#endif

#include "pe_imp_logic.h"
#include "pe_imp_pictures.h"
#include "pe_imp.h"
#include "pe_re_inv.h"
#include "pe_re_item_rules.h"
#include "pe_re_menu.h"
#include "pe_re_ui_draw.h"
#include "pe_src_re2.h"
#include "re_host.h"

const ReHost *re_host(void) { return NULL; }

static int s_fail;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); s_fail++; } } while (0)

static void keep(const PeSurface *s, const char *name) {
    const char *folder = getenv("PE_TEST_RE_UI_OUT");
    char path[400];
    if (!folder || snprintf(path, sizeof path, "%s/%s.ppm", folder, name) >= (int)sizeof path) return;
    FILE *f = fopen(path, "wb");
    if (!f) return;
    fprintf(f, "P6\n%d %d\n255\n", s->w, s->h - 1);
    for (int i = 0; i < s->w * (s->h - 1); i++) fwrite(s->pixels + 4 * i, 1, 3, f);
    fclose(f);
}

/* pixels of about this colour in the picture */
static int count_near(const PeSurface *s, int r, int g, int b) {
    int n = 0;
    for (int i = 0; i < s->w * (s->h - 1); i++) {
        const uint8_t *p = s->pixels + 4 * i;
        n += abs(p[0] - r) < 6 && abs(p[1] - g) < 6 && abs(p[2] - b) < 6;
    }
    return n;
}

/* A record already decoded: items as flat squares, one colour each half. */
static void fake_icon(PeRePics *p, int index, uint8_t r, uint8_t g, uint8_t b) {
    uint8_t *px = malloc(40 * 30 * 4);
    for (int i = 0; i < 40 * 30; i++) px[4 * i] = r, px[4 * i + 1] = g, px[4 * i + 2] = b, px[4 * i + 3] = 255;
    p->pic[index].rgba = px, p->pic[index].w = 40, p->pic[index].h = 30;
}

static void pocket(PeReSession *s, const uint16_t *items, int n) {
    memset(s, 0, sizeof *s);
    for (int i = 0; i < n; i++) s->progress.pocket[i].item = items[i], s->progress.pocket[i].count = 1;
    s->progress.held = n;
}

static void test_rules(void) {
    const PeReItemRules *r = pe_re_item_rules("re2");
    CHECK(r && r->icon);
    if (!r || !r->icon) return;
    CHECK(r->icon(0, 0) == -1 && r->icon(0x68, 0) == -1);               /* nothing, a file */
    CHECK(r->icon(1, 0) == 1 && r->icon(1, 1) == -1);
    for (uint16_t i = 0x0E; i <= 0x12; i++) CHECK(r->icon(i, 0) == i && r->icon(i, 1) == i + 0x56 && r->slot_width(i) == 2);
    CHECK(r->icon(0x13, 1) == -1);
}

static void test_draw(void) {
    static PeReSession s;
    static PeReUiFrame f;
    PeReInvState inv;
    PeReMenu m;
    PeSurface pic = {0};
    PeRePics icons = {0};
    const PeReItemRules *rules = pe_re_item_rules("re2");
    CHECK(pe_ui_font_ready());
    pocket(&s, (const uint16_t[]){1, 0x0F, 0x26}, 3);
    pe_re_inv_reset(&inv);
    pe_re_menu_init(&m);
    pe_re_menu_open_status(&m, 0);
    pe_re_menu_build_frame(&m, &inv, &s, rules, NULL, &f);
    CHECK(!strcmp(f.icons, "re2:items/icons") && f.rows[0].icon[0] == 1 && f.rows[1].icon[1] == 0x0F + 0x56);
    CHECK(f.rows[f.row_count - 1].icon[0] == -1);                       /* the map row is no item */

    PeReUiDraw d = {.store = "no-such-store", .icons = &icons};
    CHECK(pe_ui_surface_begin(&pic, 480, 380));
    pe_re_ui_draw(&pic, &f, 480, 380, 1, &d);
    CHECK(icons.asset[0] && !icons.record && !count_near(&pic, 255, 0, 255));   /* none imported: tags */
    keep(&pic, "status-tags");

    snprintf(icons.asset, sizeof icons.asset, "%s", f.icons);
    icons.record = calloc(1, 64);
    fake_icon(&icons, 1, 255, 0, 255), fake_icon(&icons, 0x0F, 0, 255, 255), fake_icon(&icons, 0x0F + 0x56, 255, 255, 0);
    icons.pic[0x26].bad = 1;                                             /* a damaged one: its tag */
    CHECK(pe_ui_surface_begin(&pic, 480, 380));
    pe_re_ui_draw(&pic, &f, 480, 380, 1, &d);
    const int one = count_near(&pic, 255, 0, 255), left = count_near(&pic, 0, 255, 255), right = count_near(&pic, 255, 255, 0);
    CHECK(one > 1000 && abs(one - left) < 60 && abs(one - right) < 60);  /* 40 x 30 each, the wide one twice that */
    keep(&pic, "status-made-up");
    pe_re_pics_clear(&icons);
    CHECK(!icons.record && !icons.asset[0] && !icons.pic[1].rgba);
    pe_ui_surface_free(&pic);
}

static void test_image(void) {
    PeSurface pic = {0};
    static const uint8_t two[8] = {255, 0, 0, 255, 0, 0, 255, 0};        /* red, then see-through */
    CHECK(pe_ui_surface_begin(&pic, 20, 10));
    pe_ui_draw_image(&pic, 0, 0, 20, 10, two, 2, 1);
    CHECK(count_near(&pic, 255, 0, 0) == 100 && pic.pixels[3] == 255 && pic.pixels[4 * 15 + 3] == 0);
    pe_ui_draw_image(&pic, -5, -5, 400, 400, two, 2, 1);                 /* past every edge */
    pe_ui_draw_image(&pic, 0, 0, 0, 10, two, 2, 1);
    pe_ui_surface_free(&pic);
}

static void test_disc(const char *disc) {
    static PeReSession s;
    static PeReUiFrame f;
    PeImpScan sc;
    PeReInvState inv;
    PeReMenu m;
    PeSurface pic = {0};
    PeRePics icons = {0};
    static const char *const store = "pe-re-ui-draw-test";
    const PeReItemRules *rules = pe_re_item_rules("re2");
    CHECK(!pe_imp_add_reader(&g_re2_items_ps1) && !pe_imp_add_reader(&g_re2_item_icons_ps1) && !pe_imp_scan(store, disc, NULL, &sc));
    pocket(&s, (const uint16_t[]){2, 0x0F, 0x14, 0x26, 0x23, 0x35, 0x59}, 7);
    s.progress.pocket[2].count = 30;
    CHECK(!pe_imp_catalog_itemtable(store, "re2:items/all", &s.items, NULL, 0));
    for (int i = 0; i < 6; i++) s.progress.box[i].item = (uint16_t)(7 + 9 * i), s.progress.box[i].count = 1;
    s.progress.boxed = 6;
    pe_re_inv_reset(&inv);
    pe_re_menu_init(&m);
    PeReUiDraw d = {.store = store, .icons = &icons, .life = 45, .life_max = 60};
    for (int box = 0; box < 2; box++)
        for (int small = 0; small < 2; small++) {
            const float sc_ = small ? 0.62f : 1.5f;
            const int w = (int)((box ? 660 : 480) * sc_), h = (int)((box ? 430 : 380) * sc_);
            char name[40];
            if (box) pe_re_menu_open_item_box(&m); else pe_re_menu_open_status(&m, 0);
            pe_re_menu_build_frame(&m, &inv, &s, rules, NULL, &f);
            CHECK(pe_ui_surface_begin(&pic, w, h));
            pe_re_ui_draw(&pic, &f, w, h, sc_, &d);
            snprintf(name, sizeof name, "%s-%s", box ? "box" : "status", small ? "small" : "large");
            keep(&pic, name);
        }
    unsigned w = 0, h = 0;
    for (int i = 1; i < 0x64; i++) CHECK(pe_re_pics_get(&icons, store, "re2:items/icons", i, &w, &h) && w == 40 && h == 30);
    printf("ok: every item icon of the disc decodes, 40 x 30\n");
    size_t held = 0;
    for (int open = 0; open < 50; open++) {                              /* opened and closed: nothing piles up */
        pe_re_pics_clear(&icons);
        if (open == 1) held = HELD(), printf("menu closed: %zu bytes held\n", held);
        CHECK(open < 2 || HELD() == held);
        CHECK(pe_ui_surface_begin(&pic, 990, 645));
        pe_re_ui_draw(&pic, &f, 990, 645, 1.5f, &d);
        CHECK(icons.record && icons.pic[2].rgba);
    }
    pe_re_pics_clear(&icons);
    pe_ui_surface_free(&pic);
    free(s.items);
}

int main(void) {
    const char *disc = getenv("PE_TEST_RE2_DISC");
    test_rules();
    test_image();
    test_draw();
    if (disc && *disc) test_disc(disc);
    printf(s_fail ? "%d checks failed\n" : "re ui draw passed\n", s_fail);
    return s_fail != 0;
}
