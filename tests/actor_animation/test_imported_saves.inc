/* --imported-saves: an imported game's saves on PE's cards (mods/host/pe_imported_saves.h). A made-up
 * provider says which card files are its saves; PE remembers what it said for each slot, shows its text,
 * and its game's load dialog admits only its saves. */
#ifdef PE_MODS
#include "../mods/host/pe_imported_saves.h"
#include "../mods/host/pe_extension_store.h"
void Menu_OpenMemCardSelectDialog(int);   /* menu/save_screens.c */

static int imported_describe(const char *path, const unsigned char *block, PeImportedSave *out) {
    (void)path;
    if (block[0x1F00] != 0xA5) return 0;
    snprintf(out->location, sizeof out->location, "Made-up room %u", block[0x1F01]);
    out->fields[0] = block[0x1F02];
    return 1;
}
static const PeImportedSaveProvider k_imported = {"made_up", imported_describe};
static const PeImportedSaveProvider k_imported_bad = {"Bad-Id", imported_describe};
static const PeImportedSaveProvider k_imported_none = {"no_reader", NULL};

static int imported_write(const char *path, int mine, int room) {
    unsigned char block[8192] = {0};
    if (mine) block[0x1F00] = 0xA5, block[0x1F01] = (unsigned char)room, block[0x1F02] = 7;
    FILE *f = fopen(path, "wb");
    if (!f) return 0;
    const int ok = fwrite(block, 1, sizeof block, f) == sizeof block;
    return fclose(f) == 0 && ok;
}
#endif

static int native_imported_saves(void) {
#ifndef PE_MODS
    puts("imported saves: a build without mods has no providers");
    return 77;
#else
    PeHookInit init = {0, "/tmp/pe-imported-saves-test/parasite-eve.toml"};
    pe_host_init(&init);
    const PeImportedSavesApi *api = pe_service_get(PE_IMPORTED_SAVES, PE_IMPORTED_SAVES_VERSION);
    if (!api || api->struct_size != sizeof *api) { fputs("imported saves: no service\n", stderr); return 1; }
    if (api->peek != pe_extension_peek) return 1;
    if (api->add_provider(&k_imported) || !api->add_provider(&k_imported) || !api->add_provider(&k_imported_bad) ||
        !api->add_provider(&k_imported_none) || !api->add_provider(NULL)) return 1;

    char mine[] = "/tmp/pe-imported-saves-mine.bin", other[] = "/tmp/pe-imported-saves-other.bin";
    if (!imported_write(mine, 1, 12) || !imported_write(other, 0, 0)) return 1;
    pe_imported_saves_scan(0, 2, mine);
    pe_imported_saves_scan(0, 3, other);
    pe_imported_saves_scan(1, 2, "/tmp/pe-imported-saves-missing.bin");
    const char *location = pe_imported_saves_location(0, 2), *game = NULL;
    if (!location || strcmp(location, "Made-up room 12") || pe_imported_saves_location(0, 3) ||
        pe_imported_saves_location(1, 2) || pe_imported_saves_location(2, 0) || pe_imported_saves_location(0, 15)) return 1;
    const PeImportedSave *save = api->slot(0, 2, &game);
    if (!save || save->fields[0] != 7 || !game || strcmp(game, "made_up") || api->slot(0, 3, NULL)) return 1;
    pe_imported_saves_forget(0, 2);
    if (pe_imported_saves_location(0, 2)) return 1;
    pe_imported_saves_scan(0, 2, mine);

    /* Selecting the game: its saves are the ones its dialog takes. */
    if (api->select("nobody") != -1 || pe_imported_saves_selected(0, 2)) return 1;
    if (api->select("made_up") || !pe_imported_saves_selected(0, 2) || pe_imported_saves_selected(0, 3)) return 1;

    /* PE's own load admits anything as before; the game's load dialog only its saves. */
    unsigned char block[8192] = {0};
    if (pe_imported_saves_admit(other, block)) return 1;
    PeCardDialogView view;
    if (api->dialog(&view)) return 1;                           /* none open */
    MenuWidget_InitPool();
    api->open_load();
    if (Menu_ImportedCardMode() != 1 || !api->dialog(&view) || !view.load) { fputs("imported saves: no dialog\n", stderr); return 1; }
    if (pe_imported_saves_admit(other, block) != -1) return 1;
    block[0x1F00] = 0xA5;
    if (pe_imported_saves_admit(mine, block)) return 1;
    MenuWidgetNode *cards = MenuWidget_FindByModeAndSelectedBase(1, 0x24);
    if (!cards || Menu_ImportedCardHidesNode(cards)) return 1;   /* art off: its boxes show */
    api->set_art(1);
    if (!Menu_ImportedCardHidesNode(cards)) return 1;
    Menu_OpenMemCardSelectDialog(0);                             /* PE's own dialog: not the game's */
    if (Menu_ImportedCardMode() || Menu_ImportedCardHidesNode(cards)) return 1;
    MenuWidget_InitPool(); g_MenuDeferredCallback = NULL;

    /* A save without a companion file has no section to read. */
    unsigned version = 0, size = 0;
    unsigned char section[64];
    if (pe_extension_peek(mine, block, "made_up/progress", 1, &version, section, sizeof section, &size) != 0) return 1;

    remove(mine), remove(other);
    puts("Imported saves: a provider's saves are recognised, shown, and the only ones its load dialog takes");
    return 0;
#endif
}
