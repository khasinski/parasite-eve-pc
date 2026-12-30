#ifndef MAIN_MENU_ROWS_API_H
#define MAIN_MENU_ROWS_API_H

/* "main_menu_rows" v1 (host): leave rows that mods add to Aya's main menu out of it while something
 * else is played, such as an imported game with no use for them.
 *
 * A row goes by the title its mod gave it in English ("Mod Catalog", "Key Items", "Bestiary",
 * "Wardrobe"), whatever the language shown. Several owners can leave the same row out; it is back once
 * each has let go with on = 0. The mod behind the row keeps working, and none of the player's settings
 * change. Nothing is saved: an owner asks again when its game plays again. Ask while the menu is
 * closed, as an open one keeps the rows it was opened with. The game's own rows can't be left out.
 * Main thread only. */

#include <stddef.h>

#define PE_MAIN_MENU_ROWS_SERVICE "main_menu_rows"
#define PE_MAIN_MENU_ROWS_VERSION 1

typedef struct PeMainMenuRowsApi {
    size_t struct_size;
    /* 0, or -1 for no owner, no title, a name of 24 letters or more, or no room for another. A title no
     * row has is kept: its mod may add it later. */
    int (*set_aside)(const char *owner, const char *title, int on);
    /* 1 while any owner leaves the row out. */
    int (*aside)(const char *title);
} PeMainMenuRowsApi;

#endif
