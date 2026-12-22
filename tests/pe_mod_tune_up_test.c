/* Issue #366: Tune-up opened from the game's own menu handler counts every stacked Tool, with the real
 * mod host and pe_stacks. The menu counts slots itself, and a stack is one slot. */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <SDL3/SDL.h>
#include "common.h"
#include "pe_hooks.h"
#include "../mods/host/pe_mod_host.h"
#include "../mods/host/pe_mod_menu.h"
#include "../mods/host/pe_services.h"
#include "pe1/asset_table.h"
#include "pe1/cdrom.h"
#include "pe1/inventory.h"
#include "pe1/inventory_state.h"
#include "pe1/item_ids.h"
#include "pe1/menu_equipment.h"
#include "pe1/menu_inventory.h"
#include "pe1/menu_widget.h"
#include "pe1/resident_tables.h"
#include "pe1/save.h"
#include "pe1/text.h"

/* As the other tests on the test-disc object: no disc here. */
int CdRom_ReadSectorsFromLba(u32 lba, void *buffer, u32 count) { (void)lba; (void)buffer; (void)count; return -1; }
int CdRom_PollReady(void) { return -1; }
int Asset_Find08w(int id, int mode, int x, int y, int z) { (void)id; (void)mode; (void)x; (void)y; (void)z; return 0; }

extern int g_MenuEquipMode, g_MenuLayoutLocked;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "line %d: %s (tools %d %d, storage %d %d)\n", __LINE__, #c, \
    g_StatBaseTable[0], g_StatBaseTable[1], g_StatBaseTable[2], g_StatBaseTable[3]); return 1; } } while (0)

/* The items and menu widths this needs, in the tables the disc fills (text/tables.c). */
static void item_table(void) {
    for (int i = 0; i < 0x41; ++i) g_MenuWidgetGridDescriptors[i].gridWidth = 1;   /* a list divides by it */
    g_ResidentDataPack.directory.itemBaseData = 256;
    g_ResidentDataPack.directory.statGrowth = 256 + 255 * (int)sizeof(ItemDataRecord);
    for (int id = 1; id <= 255; ++id) {
        ItemDataRecord *item = Item_LookupBaseData((unsigned)id - 1);
        memset(item, 0, sizeof *item);
        item->itemId = (u8)id;
        item->iconId = 1;
        item->kind = id == ITEM_TOOL ? 12 : id == ITEM_SUPER_TOOL ? 13 : 10;
    }
}

/* The equipment screen's option list with Tune-up (row 2) picked and Cross pressed. */
static void open_tune_up(int equip_mode) {
    MenuWidget_InitPool();
    g_MenuEquipMode = equip_mode;
    g_MenuLayoutLocked = 0;
    MenuWidgetNode *panel = MenuWidget_CreateSimpleNode(50, 0, 0, 0);
    MenuWidgetNode *list = MenuWidget_CreateNode(50, panel, panel);
    MenuWidget_SetCurrentNode(list);
    list->grid_width = 1;
    list->cursor_x = 0;
    list->cursor_y = 2;
    Menu_StepInventoryCategory(panel, 0x10000);
}

int main(int argc, char **argv) {
    char path[4096];
    if (argc != 2 || !SDL_CreateDirectory(argv[1])) return 2;
    snprintf(path, sizeof path, "%s/pe_mods.ini", argv[1]);
    FILE *ini = fopen(path, "w");
    if (!ini) return 2;
    fputs("Manage mods/All mods=1\n", ini);
    fclose(ini);
    snprintf(path, sizeof path, "%s/parasite-eve.toml", argv[1]);
    item_table();
    PeHookInit init = {0, path};
    if (pe_host_init(&init) || !pe_mod_is_running("pe_stacks")) return 2;
    int *stacked = NULL;
    for (int i = 0; i < pe_menu_row_count(); ++i) {
        PeMenuRow *row = pe_menu_row(i);
        if (row->label && !strcmp(row->label, "Stacked items")) stacked = row->value;
    }
    if (!stacked) return 2;

    g_AyaSaveState.max_hp = 100;
    g_AyaSaveState.inventory_slot_count = 20;
    g_AyaSaveState.equipped_weapon_slot = g_AyaSaveState.equipped_armor_slot = -1;
    Inv_ResetActiveList();
    PE_HOOK(PE_HOOK_NEW_GAME, (&(PeHookNewGame){PE_NEW_GAME_TITLE}));   /* stacks need a save to hold their counts */
    for (int i = 0; i < 5; ++i) g_AyaInventoryItems[i] = ITEM_TOOL;
    for (int i = 0; i < 3; ++i) g_WayneStorageItems[i] = ITEM_SUPER_TOOL;

    *stacked = 0;                                  /* as the game: one per slot */
    open_tune_up(0);
    CHECK(g_StatBaseTable[0] == 5 && g_StatBaseTable[1] == 0 && g_StatBaseTable[2] == 0 && g_StatBaseTable[3] == 0);

    *stacked = 1;
    Inv_RebuildSelectableMask();                   /* folds them into one slot */
    CHECK(g_AyaInventoryItems[0] == ITEM_TOOL && !g_AyaInventoryItems[1] && !g_WayneStorageItems[1]);
    open_tune_up(0);
    CHECK(g_StatBaseTable[0] == 5 && g_StatBaseTable[1] == 0 && g_StatBaseTable[2] == 0 && g_StatBaseTable[3] == 0);
    open_tune_up(2);                               /* with storage */
    CHECK(g_StatBaseTable[0] == 5 && g_StatBaseTable[1] == 0 && g_StatBaseTable[2] == 0 && g_StatBaseTable[3] == 3);
    puts("Tune-up tool counts: stacked, unstacked and storage passed");
    return 0;
}
