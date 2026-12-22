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

#include <SDL3/SDL.h>
#include "pe_imp_logic.h"
#include "pe_imp_pictures.h"
#include "pe_imp.h"
#include "pe_re_inv.h"
#include "pe_re_item_rules.h"
#include "pe_re_menu.h"
#include "pe_re_save.h"
#include "pe_re_story.h"
#include "pe_re_ui_draw.h"
#include "pe_src_re2.h"
#include "re_host.h"
#include "pe_re_game_re2.h"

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

static void put16(uint8_t *p, unsigned v) { p[0] = (uint8_t)v, p[1] = (uint8_t)(v >> 8); }

/* A session with a made-up room table: every page has rooms from the start of the table, room i a 10 x 10 square
 * at (20 i, 0), seen with flag i. */
static void made_up_map(PeReSession *s) {
    memset(s, 0, sizeof *s);
    s->game = pe_re_game_named("re2");
    uint8_t *t = s->exe_tables.map;
    for (unsigned i = 0; i < PE_IMP_EXE_MAP_ROOMS; i++) {
        uint8_t *e = t + 16 * i;
        e[2] = e[3] = 10, put16(e + 4, 20 * (i % 16)), e[12] = (uint8_t)i, e[13] = 31;
    }
    for (unsigned i = 0; i < PE_IMP_EXE_MAP_PAGES; i++) {
        uint8_t *e = t + 16 * PE_IMP_EXE_MAP_ROOMS + 8 * i;
        e[2] = 0x0A, e[3] = 0x80, e[4] = 4, e[5] = (uint8_t)i, put16(e + 6, i);
    }
    s->exe_tables.have_map = s->exe_tables_read = 1;
}

static void test_map_rules(void) {
    static PeReSession s;
    PeReMapView v;
    /* the game's room numbers: a stage's follow the one before's, and there are no gaps to fall in */
    CHECK(pe_re2_map_bit(0, 0) == 0 && pe_re2_map_bit(1, 0) == 0x1E && pe_re2_map_bit(4, 4) == 0x5D && pe_re2_map_bit(6, 4) == 0x7F);
    CHECK(pe_re2_map_bit(0, 0x1E) < 0 && pe_re2_map_bit(6, 5) < 0 && pe_re2_map_bit(7, 0) < 0);
    made_up_map(&s);
    s.stage = 0, s.room = 0x16, s.floor = 4;
    CHECK(pe_re_map_page(&s) == 3 && (s.floor = 1, pe_re_map_page(&s) == 2));
    s.stage = 5, s.room = 1;
    CHECK(pe_re_map_page(&s) == 16);
    s.progress.flags.work[PE_RE_WORK_ROOM_OLD] = 0x602;
    CHECK(pe_re_map_page(&s) == 13);
    s.stage = 6, s.room = 2;
    CHECK(pe_re_map_page(&s) == 18);
    pe_re_flag_set(&s.progress.flags, 4, 0x89, 1);
    CHECK(pe_re_map_page(&s) == 19 && pe_re_map_room(19, 3) == 0 && pe_re_map_room(3, 0x1B) == 14 && pe_re_map_room(5, 8) == 2);

    /* page 0: the player's room, one seen, nothing else until the map is found; then all, less what is hidden */
    made_up_map(&s);
    s.room = 1, s.x = -28000, s.z = -28000;
    s.facing = pe_re_facing_of(0x400);
    pe_re_flag_set(&s.progress.flags, PE_RE_FG_MAP, 3, 1);
    CHECK(!pe_re_map_view(&s, -1, &v) && v.on && v.page == 0 && v.count == 2 + 2);
    CHECK(v.piece[0].x == 20 && v.piece[0].now && v.piece[0].pal == 0x1F6 - 0x1EA && v.piece[1].x == 60 && v.piece[1].pal == 0x1F5 - 0x1EA);
    CHECK(v.arrow && v.heading == 2 && !v.arrow_x && !v.arrow_y);
    pe_re_flag_set(&s.progress.flags, 33, 0, 1);
    CHECK(!pe_re_map_view(&s, -1, &v) && v.count == 4 + 2 && v.piece[0].pal == 0x1F2 - 0x1EA);
    s.exe_tables.map[14] = 1;                                            /* room 0 not for Leon's scenario A */
    CHECK(!pe_re_map_view(&s, -1, &v) && v.count == 3 + 2);
    s.player = 1;
    CHECK(!pe_re_map_view(&s, -1, &v) && v.count == 4 + 2);
    /* locked doors: only with that page's map, until unlocked, and for who has them */
    {
        const uint8_t locks[4][8] = {{4, 0, 3, 1, 0x34, 1, 7, 0}, {5, 0, 0x40, 0, 9, 0, 9, 0}, {6, 0, 0x81, 0, 9, 0, 9, 0}, {7, 2, 0, 0, 9, 0, 9, 0}};
        memset(s.exe_tables.map_locks, 0xFF, sizeof s.exe_tables.map_locks);
        memcpy(s.exe_tables.map_locks, locks, sizeof locks);
        CHECK(!pe_re_map_view(&s, -1, &v) && !v.locks);                  /* imported before there were any */
        s.exe_tables.have_map_locks = 1;
        CHECK(!pe_re_map_view(&s, -1, &v) && v.locks == 2 && v.count == 4 + 2 + 2);
        const PeReMapPiece *a = &v.piece[6], *b = &v.piece[7];
        CHECK(a->u == 24 && a->v == 0xF8 && a->w == 8 && a->h == 8 && a->pal == 0x1FC - 0x1EA && a->x == 0x134 && a->y == 7 && b->u == 0x28);
        pe_re_flag_set(&s.progress.flags, PE_RE_FG_KEY, 4, 1);           /* unlocked */
        CHECK(!pe_re_map_view(&s, -1, &v) && v.locks == 1);
        CHECK(!pe_re_map_view(&s, 2, &v) && !v.locks);                   /* page 2's map isn't found */
        pe_re_flag_set(&s.progress.flags, 33, 2, 1);
        CHECK(!pe_re_map_view(&s, 2, &v) && v.locks == 1);
        pe_re_flag_set(&s.progress.flags, 33, 2, 0);
        pe_re_flag_set(&s.progress.flags, PE_RE_FG_STATUS, 1, 1);        /* scenario B, as Claire, then as Leon */
        CHECK(!pe_re_map_view(&s, -1, &v) && !v.locks);
        s.player = 0;
        CHECK(!pe_re_map_view(&s, -1, &v) && v.locks == 1 && v.piece[v.count - 1].u == 0x20);
        pe_re_flag_set(&s.progress.flags, PE_RE_FG_STATUS, 6, 1);        /* the special run has none */
        CHECK(!pe_re_map_view(&s, -1, &v) && !v.locks);
        pe_re_flag_set(&s.progress.flags, PE_RE_FG_STATUS, 1, 0), pe_re_flag_set(&s.progress.flags, PE_RE_FG_STATUS, 6, 0);
        s.player = 1;
    }
    /* another floor, once it's been on */
    CHECK(!pe_re_map_view(&s, 2, &v) && !v.arrow && !v.up && !v.down);
    pe_re_flag_set(&s.progress.flags, PE_RE_FG_MAP_OPENED, 3, 1);
    CHECK(!pe_re_map_view(&s, 2, &v) && v.up == 3 && !v.down);
    CHECK(pe_re_map_view(&s, 20, &v) < 0);
    put16(s.exe_tables.map + 16 * PE_IMP_EXE_MAP_ROOMS + 8 * 5, 0x7FF0);   /* a page pointing past the table */
    CHECK(pe_re_map_view(&s, 5, &v) < 0 && !v.on);
    s.exe_tables.have_map = 0;
    CHECK(pe_re_map_view(&s, -1, &v) < 0);
}

/* Tries door `d`, made the room's only one, from where it stands. */
static int take_through(PeReSession *s, const PeImpDoor *d) {
    PeImpRoomLogic *room = s->logic;
    PeImpDoor here = *d;
    char why[80];
    here.zone.sce = PE_RE_ZONE_DOOR;
    here.zone.x[0] = here.zone.x[1] = 0, here.zone.x[2] = here.zone.x[3] = 1000;
    here.zone.z[0] = here.zone.z[3] = 0, here.zone.z[1] = here.zone.z[2] = 1000;
    PeImpLogicBuilder *b = pe_imp_logic_begin(PE_IMP_RE2, 1, 0, 0);
    pe_imp_logic_add_door(b, &here, 1);
    s->logic = pe_imp_logic_finish(b);
    const PeReChange c = pe_re_session_step(s, NULL, 500, 500, 1, why, sizeof why);
    free(s->logic);
    s->logic = room;
    return c == PE_RE_SAID;
}

/* "Items left": counted as the room has them, remembered for the map, said and shown only when it's on. */
static void test_items_left(void) {
    static PeReSession s;
    static PeReUiFrame f;
    PeReInvState inv;
    PeReMenu m;
    PeReFieldPrompt say;
    char why[80];
    PeReMenuHostInfo host = {.map_pictures = 1};
    made_up_map(&s);
    s.stage = 1, s.room = 0;
    PeImpLogicBuilder *b = pe_imp_logic_begin(PE_IMP_RE2, 1, 0, 0);
    const PeImpPickup pk[4] = {
        {.item = 0x23, .count = 1, .flag = 5, .zone = {.id = 1, .sce = PE_RE_ZONE_ITEM}},
        {.item = 0x23, .count = 1, .flag = 5, .zone = {.id = 2, .sce = PE_RE_ZONE_ITEM}},     /* the same one, from its other side */
        {.item = 0x26, .count = 1, .flag = 6, .zone = {.id = 3, .sce = PE_RE_ZONE_ITEM}},
        {.item = 0, .count = 0, .flag = 7, .zone = {.id = 4, .sce = PE_RE_ZONE_ITEM}},
    };
    pe_imp_logic_add_pickup(b, pk, 4);
    s.logic = pe_imp_logic_finish(b);
    CHECK(s.logic && pe_re_pickups_left(s.logic, &s.run, &s.progress) == 2);
    CHECK(pe_re_session_items_prompt(&s, &say) && !strcmp(say.label, "2 items still here") && !say.hint[0]);
    const unsigned here = (unsigned)pe_re2_map_bit(1, 0);
    pe_re_session_step(&s, NULL, 9000, 9000, 0, why, sizeof why);
    CHECK(pe_re2_room_left(&s.progress.flags, here) && !pe_re2_room_left(&s.progress.flags, here + 1));

    /* seen from another room: marked when the option is on only */
    pe_re_inv_reset(&inv);
    pe_re_menu_init(&m);
    pe_re_menu_open_status(&m, 1);
    s.exe_tables.map[16 * 1 + 12] = (uint8_t)here;                       /* the page's room 1 is this one */
    pe_re_flag_set(&s.progress.flags, PE_RE_FG_MAP, here, 1);
    for (int on = 0; on < 2; on++) {
        host.items_left = (uint8_t)on;
        pe_re_menu_build_frame(&m, &inv, &s, pe_re_item_rules("re2"), &host, &f);
        int left = 0;
        for (int i = 0; i < f.map.count; i++) left += f.map.piece[i].left;
        CHECK(f.map.on && left == on && !!strstr(f.description, "(items left)") == on);
    }
    /* a door that has said which key it needs is named, and only that one; both can be switched off */
    memset(s.exe_tables.map_locks, 0xFF, sizeof s.exe_tables.map_locks);
    static const uint8_t two[3][8] = {{4, 2, 0, 0, 50, 0, 60, 0}, {5, 2, 1, 0, 90, 0, 60, 0}, {5, 2, 1, 0, 92, 0, 60, 0}};
    memcpy(s.exe_tables.map_locks, two, sizeof two);
    s.exe_tables.have_map_locks = 1;
    pe_re_flag_set(&s.progress.flags, 33, 2, 1);
    pe_re_menu_build_frame(&m, &inv, &s, pe_re_item_rules("re2"), &host, &f);
    CHECK(f.map.locks == 3 && !f.map_keys);
    host.map_keys = 1;
    pe_re_menu_build_frame(&m, &inv, &s, pe_re_item_rules("re2"), &host, &f);
    CHECK(f.map.locks == 3 && !f.map_keys);                              /* none tried yet */
    {
        const PeImpDoor far_side = {.lock_id = 0x84, .lock_type = PE_RE_LOCK_OTHER_SIDE, .zone = {.id = 9}};
        const PeImpDoor spade = {.lock_id = 0x85, .lock_type = 0x59, .zone = {.id = 8}};
        CHECK(take_through(&s, &far_side) && strstr(s.said, "other side"));
        pe_re_menu_build_frame(&m, &inv, &s, pe_re_item_rules("re2"), &host, &f);
        CHECK(!f.map_keys);
        CHECK(take_through(&s, &spade) && strstr(s.said, "It needs the"));
    }
    pe_re2_room_left_set(&s.progress.flags, here, 1);
    pe_re_menu_build_frame(&m, &inv, &s, pe_re_item_rules("re2"), &host, &f);
    CHECK(f.map_keys == 1 && f.map_key[0].x == 90 && f.map_key[0].y == 60 && strstr(s.said, f.map_key[0].name));   /* a wide door once */
    {
        static uint8_t kept[PE_RE_SAVE_SIZE];                            /* and it's in the save */
        static PeReSaved back;
        s.progress.flags.bits[PE_RE_FG_KEY][0] = 0;
        pe_re_save_encode(&s, 1, kept);
        CHECK(!pe_re_save_decode(kept, &back) && !memcmp(back.progress.flags.bits[PE_RE_FG_KEY], s.progress.flags.bits[PE_RE_FG_KEY], 16));
    }
    host.map_keys = 0;
    pe_re_menu_build_frame(&m, &inv, &s, pe_re_item_rules("re2"), &host, &f);
    CHECK(!f.map_keys);
    host.map_keys = 1;
    pe_re_flag_set(&s.progress.flags, PE_RE_FG_KEY, 5, 1);
    pe_re_menu_build_frame(&m, &inv, &s, pe_re_item_rules("re2"), &host, &f);
    CHECK(!f.map_keys && f.map.locks == 1);                              /* unlocked: mark and name gone */
    /* the line under the map at its longest fits the panel (480 wide, 16 at each side, 11.5 text) */
    s.exe_tables.map_locks[0][0] = 4, s.exe_tables.map_locks[0][1] = 2;
    s.exe_tables.have_map_locks = 1;
    pe_re_flag_set(&s.progress.flags, 33, 2, 1);
    pe_re_menu_build_frame(&m, &inv, &s, pe_re_item_rules("re2"), &host, &f);
    CHECK(f.map.locks == 1 && strstr(f.description, "locked") && strstr(f.description, "Orange") && strstr(f.description, "(items left)"));
    const float wide = pe_ui_text_width(f.description, 11.5f);
    CHECK(wide > 100 && wide <= 480 - 2 * 16);
    printf("ok: \"%s\" is %.0f wide\n", f.description, (double)wide);
    char said[80];
    CHECK(!pe_re_take(&s.progress, s.logic, &pk[0], NULL, said, sizeof said));
    CHECK(pe_re_session_items_prompt(&s, &say) && !strcmp(say.label, "1 item still here"));
    CHECK(!pe_re_take(&s.progress, s.logic, &pk[2], NULL, said, sizeof said));
    CHECK(!pe_re_session_items_prompt(&s, &say) && !say.active);
    pe_re_session_step(&s, NULL, 9000, 9000, 0, why, sizeof why);
    CHECK(!pe_re2_room_left(&s.progress.flags, here));
    free(s.logic);
    /* no room's mark is another's, or a flag of the game's */
    PeReFlags g;
    for (unsigned bit = 0; bit < 128; bit++) {
        memset(&g, 0, sizeof g);
        pe_re2_room_left_set(&g, bit, 1);
        for (unsigned k = 0; k < 128; k++) CHECK(pe_re2_room_left(&g, k) == (k == bit));
        for (unsigned k = 0; k < 64; k++) CHECK(!pe_re_flag(&g, 33, k) && !pe_re_flag(&g, 35, k));
    }
}

static void test_map_menu(void) {
    static PeReSession s;
    static PeReUiFrame f;
    PeReInvState inv;
    PeReMenu m;
    PeReMenuEvent ev;
    const PeReItemRules *rules = pe_re_item_rules("re2");
    PeReMenuHostInfo host = {.map_pictures = 1};
    made_up_map(&s);
    s.stage = 1, s.room = 0;                                             /* page 2 */
    pe_re_flag_set(&s.progress.flags, PE_RE_FG_MAP_OPENED, 3, 1);
    pe_re_inv_reset(&inv);
    pe_re_menu_init(&m);
    pe_re_menu_open_status(&m, 1);
    pe_re_menu_build_frame(&m, &inv, &s, rules, NULL, &f);
    CHECK(!f.map.on && f.row_count > 0);                                 /* a host that can't: the list */
    pe_re_menu_build_frame(&m, &inv, &s, rules, &host, &f);
    CHECK(f.map.on && f.map.page == 2 && f.row_count > 0);
    pe_re_menu_move_in_frame(&m, &f, 1);                                 /* no floor down yet */
    pe_re_menu_build_frame(&m, &inv, &s, rules, &host, &f);
    CHECK(f.map.page == 2);
    pe_re_menu_move_in_frame(&m, &f, -1);
    pe_re_menu_build_frame(&m, &inv, &s, rules, &host, &f);
    CHECK(f.map.on && f.map.page == 3 && !f.map.arrow);
    CHECK(pe_re_menu_confirm_in_frame(&m, &f));                          /* the list, and back */
    pe_re_menu_build_frame(&m, &inv, &s, rules, &host, &f);
    CHECK(!f.map.on && f.rows[0].action == PE_RE_MENU_ACT_MAP_PICTURE && !pe_re_menu_confirm_in_frame(&m, &f));
    pe_re_menu_select(&m, &inv, &s, rules, &host, 0, &ev);
    pe_re_menu_build_frame(&m, &inv, &s, rules, &host, &f);
    CHECK(f.map.on && f.map.page == 2);
}

static int s_told;
static void told(void *user, const char *file, int line, const char *what) {
    (void)user;
    s_told++, printf("%s line %d: %s\n", file, line, what);
}
static const PeReSession *s_note_session;
static int note_title(uint16_t item, char *out, size_t n) { return pe_re_story_note_title(s_note_session->game->game, item, out, n); }

/* A story pack changes every note of the disc: each is found by its own name, shows the pack's title and all of its
 * pages, and the rest of the reader stays. Then the example pack's note, and long and crowded pages, as pictures. */
static void test_written_docs(const char *store, const PeReItemRules *rules, const PeReDocs *docs, PeReSession *s, PeRePics *art) {
    static PeReUiFrame f;
    static char text[60000];
    PeReInvState inv;
    PeReMenu m;
    PeReMenuEvent ev;
    PeSurface pic = {0};
    PeRePics icons = {0};
    const PeReMenuHostInfo host = {.docs = docs, .note = pe_re_story_note};
    PeReUiDraw d = {.store = store, .icons = &icons, .docs = art};
    size_t at = (size_t)snprintf(text, sizeof text, "format = 1\ngame = re2\n");
    for (int i = 0; i < docs->count; i++) {
        char name[48];
        pe_re_item_own_name(s->items, docs->doc[i].item, name, sizeof name);
        at += (size_t)snprintf(text + at, sizeof text - at, "[note %s]\ntitle = Note %d\n", name, i);
        for (int p = 0; p < 1 + i % 12; p++) at += (size_t)snprintf(text + at, sizeof text - at, "page = Page %d of note %d\nline =\nline = End.\n", p, i);
    }
    s_told = 0, s_note_session = s;
    pe_re_story_begin();
    CHECK(pe_re_story_add("all", "all.txt", text, at, told, NULL) == docs->count);
    pe_re_story_end(store, told, NULL);
    pe_re_item_renamer(note_title);
    CHECK(!s_told && pe_re_story_rules() == docs->count);
    pe_re_inv_reset(&inv);
    for (int i = 0; i < docs->count; i++) {
        char want[48];
        s->progress.held = 1, s->progress.pocket[0] = (PeReHeld){docs->doc[i].item, 1};
        pe_re_menu_init(&m);
        pe_re_menu_open_status(&m, 2);
        pe_re_menu_build_frame(&m, &inv, s, rules, &host, &f);
        snprintf(want, sizeof want, "Note %d", i);
        CHECK(!strcmp(f.rows[0].label, want));
        pe_re_menu_select(&m, &inv, s, rules, &host, 0, &ev);
        for (int p = 0; p < 1 + i % 12; p++) {
            pe_re_menu_build_frame(&m, &inv, s, rules, &host, &f);
            snprintf(want, sizeof want, "Page %d of note %d\n\nEnd.", p, i);
            CHECK(f.doc.on && f.doc.written && f.doc.page == p && f.doc.pages == 1 + i % 12 && !strcmp(f.doc.words, want));
            pe_re_menu_pane_in_frame(&m, &f, 1);
        }
    }
    *pe_re_story_switch() = 0;                                       /* off: the game's own */
    pe_re_menu_build_frame(&m, &inv, s, rules, &host, &f);
    CHECK(f.doc.on && !f.doc.written && strncmp(f.title, "Note", 4));
    *pe_re_story_switch() = 1;

    static const char crowded[] = "format = 1\ngame = re2\n[note 104]\npage = 0123456789012345678901234567890123456789012345678901234567890123456789 "
        "wider than a line\nline = Two\nline = Three\nline = Four\nline = Five\nline = Six\nline = Seven\nline = Eight\nline = Nine\nline = Ten\n"
        "line = Eleven: many lines and long ones on one page, so the letters have to be smaller than on the other pages for all of it to fit. "
        "Nothing may run past the bottom, or be left out, however much a writer puts here, up to the six hundred letters a page can hold.\nline = LAST\n";
    size_t size = 0;
    char *example = SDL_LoadFile(PE_RE_STORY_EXAMPLE, &size);
    CHECK(example);
    pe_re_story_begin();
    CHECK(pe_re_story_add("example", "pack.txt", example ? example : "", size, told, NULL) == 10);
    CHECK(pe_re_story_add("crowded", "crowded.txt", crowded, sizeof crowded - 1, told, NULL) == 1);
    pe_re_story_end(NULL, NULL, NULL);                               /* people need RE1 too: only the notes are looked at here */
    pe_re_story_begin();
    pe_re_story_add("example", "pack.txt", example ? example : "", size, NULL, NULL);
    pe_re_story_add("crowded", "crowded.txt", crowded, sizeof crowded - 1, NULL, NULL);
    pe_re_story_end(store, NULL, NULL);
    SDL_free(example);
    static const struct { uint16_t item; int page, small; } shown[] = {{0x6A, 0, 0}, {0x6A, 1, 0}, {0x6A, 0, 1}, {0x68, 0, 0}, {0x68, 0, 1}};
    for (size_t i = 0; i < sizeof shown / sizeof *shown; i++) {
        const float sc = shown[i].small ? 0.62f : 1.5f;
        const int pw = (int)(480 * sc), ph = (int)(380 * sc);
        char name[24];
        s->progress.pocket[0] = (PeReHeld){shown[i].item, 1};
        pe_re_menu_init(&m);
        pe_re_menu_open_status(&m, 2);
        pe_re_menu_select(&m, &inv, s, rules, &host, 0, &ev);
        pe_re_menu_build_frame(&m, &inv, s, rules, &host, &f);
        for (int p = 0; p < shown[i].page; p++) pe_re_menu_pane_in_frame(&m, &f, 1), pe_re_menu_build_frame(&m, &inv, s, rules, &host, &f);
        CHECK(f.doc.written && f.doc.page == shown[i].page);
        CHECK(pe_ui_surface_begin(&pic, pw, ph));
        pe_re_ui_draw(&pic, &f, pw, ph, sc, &d);
        snprintf(name, sizeof name, "note-%d", (int)i);
        keep(&pic, name);
    }
    pe_re_item_renamer(NULL);
    pe_re_story_begin();
    pe_re_pics_clear(&icons);
    pe_ui_surface_free(&pic);
}

/* The disc's files: every document's pages, its cover, and the reader as the player sees it. */
static void test_disc_docs(const char *store, const PeReItemRules *rules) {
    static PeReSession s;
    static PeReUiFrame f;
    PeReInvState inv;
    PeReMenu m;
    PeSurface pic = {0};
    PeRePics art = {0}, icons = {0};
    static PeReDocs docs;
    CHECK(!pe_re_docs_read(&docs, "no-such-store", "re2") && !docs.count);
    CHECK(pe_re_docs_read(&docs, store, "re2") == 25);
    memset(&s, 0, sizeof s);
    s.game = pe_re_game_named("re2"), s.store = store;
    CHECK(!pe_imp_catalog_itemtable(store, "re2:items/all", &s.items, NULL, 0));
    int pages = 0;
    for (int i = 0; i < docs.count; i++) {
        const PeReDoc *d = &docs.doc[i];
        unsigned w = 0, h = 0, cw = 0, ch = 0;
        CHECK(d->item == 0x68 + i && pe_re_docs_find(&docs, d->item) == d && d->pages >= 2);
        CHECK(pe_re_pics_get(&art, store, docs.asset, d->cover, &cw, &ch) && cw == 128 && ch == 256);
        for (int p = 0; p < d->pages; p++) CHECK(pe_re_pics_get(&art, store, docs.asset, d->first + p, &w, &h) && w == 256 && h < ch);
        pages += d->pages;
        pe_re_pics_keep(&art, -1, -1);
    }
    CHECK(pages == 166);
    pe_re_inv_reset(&inv);
    const PeReMenuHostInfo host = {.docs = &docs};
    PeReUiDraw d = {.store = store, .icons = &icons, .docs = &art};
    static const struct { uint16_t item; int page, small; } shown[] = {{0x68, 0, 0}, {0x68, 1, 0}, {0x72, 1, 0}, {0x6F, 1, 0}, {0x7F, 2, 0}, {0x68, 1, 1}};
    for (size_t i = 0; i < sizeof shown / sizeof *shown; i++) {
        const float sc = shown[i].small ? 0.62f : 1.5f;
        const int pw = (int)(480 * sc), ph = (int)(380 * sc);
        s.progress.held = 1, s.progress.pocket[0] = (PeReHeld){shown[i].item, 1};
        PeReMenuEvent ev;
        pe_re_menu_init(&m);
        pe_re_menu_open_status(&m, 2);
        pe_re_menu_select(&m, &inv, &s, rules, &host, 0, &ev);
        pe_re_menu_build_frame(&m, &inv, &s, rules, &host, &f);
        for (int p = 0; p < shown[i].page; p++) {
            pe_re_menu_pane_in_frame(&m, &f, 1);
            pe_re_menu_build_frame(&m, &inv, &s, rules, &host, &f);
        }
        CHECK(f.doc.on && f.doc.page == shown[i].page);
        CHECK(pe_ui_surface_begin(&pic, pw, ph));
        pe_re_ui_draw(&pic, &f, pw, ph, sc, &d);
        char name[24];
        snprintf(name, sizeof name, "doc-%d", (int)i);
        keep(&pic, name);
    }
    test_written_docs(store, rules, &docs, &s, &art);
    size_t held = 0;
    for (int open = 0; open < 100; open++) {                         /* opened and closed: nothing kept. The C library's */
        pe_re_pics_clear(&art);                                      /* small blocks settle in the first rounds; a block */
        if (open == 20) held = HELD();                               /* lost each time would be past 1 KB by the end */
        CHECK(open < 99 || HELD() <= held + 1024);
        CHECK(pe_re_pics_get(&art, store, docs.asset, 0, NULL, NULL) != NULL);
    }
    pe_re_pics_clear(&art), pe_re_pics_clear(&icons);
    pe_ui_surface_free(&pic);
    free(s.items);
    printf("ok: %d files, %d pages\n", docs.count, pages);
}

/* The disc's maps: every page drawn whole, and the Map tab as the player sees it. */
static void test_disc_maps(const char *store, const PeReItemRules *rules) {
    static PeReSession s;
    static PeReUiFrame f;
    PeReInvState inv;
    PeReMenu m;
    PeReMapView v;
    PeReMapArt art = {0};
    PeSurface pic = {0};
    PeRePics icons = {0};
    const PeReMenuHostInfo host = {.map_pictures = 1};
    int w = 0, h = 0;
    CHECK(pe_re_map_art_there(store) && !pe_re_map_art_there("no-such-store"));
    memset(&s, 0, sizeof s);
    s.game = pe_re_game_named("re2"), s.store = store;
    CHECK(!pe_imp_catalog_itemtable(store, "re2:items/all", &s.items, NULL, 0));
    CHECK(pe_re_session_exe_tables(&s) && s.exe_tables.have_map && s.exe_tables.have_map_locks);
    memset(s.progress.flags.bits[PE_RE_FG_MAP], 0xFF, 32);
    int locks = 0;
    for (int page = 0; page < PE_RE_MAP_PAGES; page++) pe_re_flag_set(&s.progress.flags, 33, (unsigned)page, 1);
    memset(s.progress.flags.bits[PE_RE_FG_MAP_OPENED], 0xFF, 4);
    for (int page = 0; page < PE_RE_MAP_PAGES; page++) {
        CHECK(!pe_re_map_view(&s, page, &v));
        const uint8_t *px = pe_re_map_art(&art, store, &v, &w, &h);
        CHECK(px && w > 60 && h > 40);
        locks += v.locks;
        for (int i = 0; i < v.count; i++) CHECK(v.piece[i].x >= 0 && v.piece[i].x + v.piece[i].w <= PE_RE_MAP_WIDE && v.piece[i].y + v.piece[i].h <= PE_RE_MAP_TALL);
        if (!px || !pe_ui_surface_begin(&pic, 640, 480)) continue;
        pe_ui_draw_image(&pic, 0, 0, (float)w * 2, (float)h * 2, px, w, h);
        char name[24];
        snprintf(name, sizeof name, "map-%02d", page);
        keep(&pic, name);
    }
    CHECK(locks == 13);                                                  /* all but the scenario B one */
    /* the police station's hall, some rooms seen, the floor's map found */
    memset(&s.progress, 0, sizeof s.progress);
    s.stage = 1, s.room = 0, s.x = 0, s.z = 0, s.facing = pe_re_facing_of(0xC00), s.floor = 1;
    const uint8_t been[] = {0, 1, 5, 6, 10, 12, 15};
    for (size_t i = 0; i < sizeof been; i++) pe_re_flag_set(&s.progress.flags, PE_RE_FG_MAP, (unsigned)pe_re2_map_bit(1, been[i]), 1);
    pe_re_flag_set(&s.progress.flags, 33, 2, 1);
    pe_re_flag_set(&s.progress.flags, PE_RE_FG_MAP_OPENED, 2, 1), pe_re_flag_set(&s.progress.flags, PE_RE_FG_MAP_OPENED, 3, 1);
    pe_re_inv_reset(&inv);
    pe_re_menu_init(&m);
    pe_re_menu_open_status(&m, 1);
    pe_re_menu_build_frame(&m, &inv, &s, rules, &host, &f);
    CHECK(f.map.on && f.map.arrow && f.map.up == 3 && f.map.locks == 6 && strstr(f.description, "locked"));
    for (int i = 0; i < f.map.count; i++) f.map.piece[i].left = f.map.piece[i].pal == 0x1F5 - 0x1EA && i > 8;   /* some with items left */
    /* every mark of the floor with its key known */
    static const uint8_t needs[][2] = {{4, 0x5B}, {5, 0x59}, {8, 0x5A}, {12, 0x5C}, {13, 0x5A}, {19, 0x5C},
                                       {9, 0x59}, {14, 0x5C}, {22, 0x5F}, {24, 0x62}, {21, 0x61}, {23, 0x61}};
    PeReMenuHostInfo named = host;
    named.map_keys = 1;
    for (size_t i = 0; i < sizeof needs / sizeof *needs; i++) pe_re_map_learn_key(&s, needs[i][0] | 0x80, needs[i][1]);
    pe_re_menu_build_frame(&m, &inv, &s, rules, &named, &f);
    CHECK(f.map_keys == 6);
    for (int i = 0; i < f.map_keys; i++) CHECK(strstr(f.map_key[i].name, "Key") != NULL);
    PeReUiDraw d = {.store = store, .icons = &icons, .map = &art, .life = 45, .life_max = 60};
    for (int small = 0; small < 2; small++) {
        const float sc = small ? 0.62f : 1.5f;
        const int pw = (int)(480 * sc), ph = (int)(380 * sc);
        CHECK(pe_ui_surface_begin(&pic, pw, ph));
        pe_re_ui_draw(&pic, &f, pw, ph, sc, &d);
        CHECK(count_near(&pic, 107, 8, 8) > 200);                        /* her room, red */
        keep(&pic, small ? "maptab-small" : "maptab-large");
    }
    /* the other floors that have locked doors */
    static const uint8_t floors[][2] = {{3, 1}, {5, 1}, {13, 1}, {16, 2}, {17, 1}};
    static PeReUiFrame other;
    for (size_t i = 0; i < sizeof floors / sizeof *floors; i++) {
        pe_re_flag_set(&s.progress.flags, 33, floors[i][0], 1);
        pe_re_flag_set(&s.progress.flags, PE_RE_FG_STATUS, 1, floors[i][0] == 16);
        m.stack[m.depth - 1].map_page = (uint8_t)(floors[i][0] + 1);
        pe_re_menu_build_frame(&m, &inv, &s, rules, &named, &other);
        CHECK(other.map.page == floors[i][0] && other.map_keys == floors[i][1]);
        CHECK(pe_ui_surface_begin(&pic, 720, 570));
        pe_re_ui_draw(&pic, &other, 720, 570, 1.5f, &d);
        char name[24];
        snprintf(name, sizeof name, "keys-%02d", floors[i][0]);
        keep(&pic, name);
    }
    size_t held = 0;
    for (int open = 0; open < 50; open++) {
        pe_re_map_art_clear(&art);
        if (open == 1) held = HELD();
        CHECK(open < 2 || HELD() == held);
        CHECK(pe_re_map_art(&art, store, &f.map, &w, &h) != NULL);
    }
    pe_re_map_art_clear(&art);
    pe_re_pics_clear(&icons);
    pe_ui_surface_free(&pic);
    free(s.items);
    printf("ok: all 20 map pages draw from the disc\n");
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
    CHECK(!pe_imp_add_reader(&g_re2_items_ps1) && !pe_imp_add_reader(&g_re2_item_icons_ps1) &&
          !pe_imp_add_reader(&g_re2_maps_ps1) && !pe_imp_add_reader(&g_re2_files_ps1) && !pe_imp_add_reader(&g_re2_exe_tables_ps1) && !pe_imp_scan(store, disc, NULL, &sc));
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
    test_disc_maps(store, rules);
    test_disc_docs(store, rules);
}

/* A voice line's subtitle: one line when it fits, wrapped when it doesn't, never wider than the window. */
static void test_caption(void) {
    static PeSurface s;
    const char *longer = "Barry: S.T.A.R.S. tried to warn them about Umbrella, and nobody listened. Now the whole city is paying for it.";
    CHECK(pe_re_ui_draw_caption(&s, "Barry: Hold it!", 960, 1.0f) && s.w < 300 && s.h < 50 && s.pixels);
    const int one = s.h;
    keep(&s, "caption_short");
    CHECK(pe_re_ui_draw_caption(&s, longer, 960, 1.0f) && s.w <= 960 && s.h > one && s.h < 3 * one);
    keep(&s, "caption_long");
    CHECK(pe_re_ui_draw_caption(&s, longer, 320, 0.44f) && s.w <= 320);
    keep(&s, "caption_small");
    char word[190];
    memset(word, 'W', sizeof word - 1), word[sizeof word - 1] = 0;      /* one endless word: cut off, not looped on */
    CHECK(pe_re_ui_draw_caption(&s, word, 320, 1.0f) && s.w <= 320);
    CHECK(!pe_re_ui_draw_caption(&s, "", 320, 1.0f) && !pe_re_ui_draw_caption(&s, NULL, 320, 1.0f));
    pe_ui_surface_free(&s);
}

int main(void) {
    const char *disc = getenv("PE_TEST_RE2_DISC");
    test_rules();
    test_image();
    test_draw();
    test_map_rules();
    test_map_menu();
    test_items_left();
    test_caption();
    if (disc && *disc) test_disc(disc);
    printf(s_fail ? "%d checks failed\n" : "re ui draw passed\n", s_fail);
    return s_fail != 0;
}
