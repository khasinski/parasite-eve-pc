/* Rows left out of Aya's main menu (main_menu_rows_api.h), on the real menu code: the list is that much
 * shorter, the rows after a missing one keep their own icon, title and screen, and everything is back once
 * the last owner lets go. The game's widgets come from the Catalog menu's test. */
#define main catalog_menu_test_main
#include "pe_mod_catalog_menu_test.c"
#undef main
#include "../mods/host/pe_main_menu_rows.c"

static const PeMainMenuRowsApi *rows;
int pe_service_publish(const char *name, int version, const void *api, const char *mod) {
    (void)mod;
    assert(!strcmp(name, PE_MAIN_MENU_ROWS_SERVICE) && version == PE_MAIN_MENU_ROWS_VERSION);
    rows = api;
    return 0;
}

static int opened;
static void open_a(MenuWidgetNode *n) { (void)n; opened = 1; }
static void open_b(MenuWidgetNode *n) { (void)n; opened = 2; }
static void open_c(MenuWidgetNode *n) { (void)n; opened = 3; }
static int b_there = 1;
static int b_shown(void) { return b_there; }
static const PeMainMenuRow row_a = {"Mod Catalog", 0, NULL, open_a}, row_b = {"Key Items", 0, b_shown, open_b},
                           row_c = {"Wardrobe", 0, NULL, open_c};

static MenuWidgetNode list;
static int count(void) {
    int n = 2;
    PeHookListRows r = {&list, &n};
    pe_on_list_rows(&r, NULL);
    return n;
}
/* What confirming list row `at` opens: 1 to 3, or 0 for nothing of ours. */
static int opens(int at) {
    PeHookMenuAction a = {0};
    opened = 0;
    list.grid_width = 1, list.cursor_x = 0, list.cursor_y = at;
    a.action = 9, a.list = &list;
    assert(pe_on_main_action(&a, NULL) == (opened != 0));
    return opened;
}

int main(void) {
    g_MenuItemContextFlag = 3;                       /* two rows of the game's own */
    list.draw = (void (*)())Menu_DrawItemList;
    pe_main_menu_add(&row_c, 30), pe_main_menu_add(&row_a, 10), pe_main_menu_add(&row_b, 20);
    pe_main_menu_rows_install();
    assert(rows && rows->struct_size == sizeof *rows);
    assert(count() == 5 && opens(1) == 0 && opens(2) == 1 && opens(3) == 2 && opens(4) == 3 && opens(5) == 0);

    /* The first out: the others move up with their own screens. Asking twice is asking once. */
    assert(!rows->set_aside("game", "Mod Catalog", 1) && !rows->set_aside("game", "Mod Catalog", 1));
    assert(rows->aside("Mod Catalog") && !rows->aside("Key Items"));
    assert(count() == 4 && opens(2) == 2 && opens(3) == 3 && opens(4) == 0);
    assert(!rows->set_aside("game", "Key Items", 1));
    assert(count() == 3 && opens(2) == 3 && opens(3) == 0);

    /* A second owner: back only once both let go. Letting go of nothing is fine. */
    assert(!rows->set_aside("other", "Mod Catalog", 1) && !rows->set_aside("game", "Mod Catalog", 0));
    assert(count() == 3 && rows->aside("Mod Catalog"));
    assert(!rows->set_aside("other", "Mod Catalog", 0) && !rows->set_aside("other", "Mod Catalog", 0));
    assert(count() == 4 && opens(2) == 1 && opens(3) == 3);
    assert(!rows->set_aside("game", "Key Items", 0) && count() == 5);
    b_there = 0;                                     /* a row its own mod hides stays hidden */
    assert(count() == 4 && opens(3) == 3);
    b_there = 1;

    /* The game's own rows, and names that can't be kept */
    assert(!rows->set_aside("game", "Use Item", 1) && count() == 5);
    assert(rows->set_aside(NULL, "Key Items", 1) == -1 && rows->set_aside("", "Key Items", 1) == -1);
    assert(rows->set_aside("game", NULL, 1) == -1 && rows->set_aside("game", "", 1) == -1 && !rows->aside(NULL));
    assert(rows->set_aside("game", "A title far too long to be kept", 1) == -1);
    assert(rows->set_aside("an owner far too long to keep", "Key Items", 1) == -1 && count() == 5);

    /* Full: refused, and what was kept still holds. */
    char name[24];
    int kept = 1;                                    /* "Use Item" */
    for (int i = 0; i < 40; i++) { snprintf(name, sizeof name, "Row %d", i); kept += !rows->set_aside("game", name, 1); }
    assert(kept == PE_ROWS_ASIDE_MAX && rows->set_aside("game", "Key Items", 1) == -1 && count() == 5);
    assert(!rows->set_aside("game", "Row 0", 0) && !rows->set_aside("game", "Key Items", 1) && count() == 4);
    puts("main menu rows: left out, moved up, back again");
    return 0;
}
