#ifndef PE_IMPORTED_SAVES_H
#define PE_IMPORTED_SAVES_H

/* The "imported_saves" service: the saves of a game a mod plays inside PE, on PE's own memory cards.
 *
 * A mod that plays another game keeps that game's progress in a section of the save's companion file
 * (pe_extension_register), so its saves are ordinary card saves. It adds a provider, which looks at one
 * card file and says whether it is one of the game's saves and what to show for it. PE asks every
 * provider about every save on a card as it reads the card:
 *
 *   - PE's own card list shows the provider's location text in that save's row.
 *   - The game's own load and save dialogs (open_load, open_save; on the title, PE_TITLE_LOAD_IMPORTED
 *     after select) are PE's card dialog, where only the game's saves can be loaded and PE's own
 *     saves can't be written over.
 *   - While one is open, dialog() says where its cursor is and set_art() hides its boxes, for a mod
 *     that draws the game's own save screen in their place.
 *
 * Main thread only. A provider whose mod is off isn't asked. */

#include <stdint.h>
#include "pe_hooks.h"   /* PeCardDialogView */

const void *pe_service_get(const char *name, int version);   /* pe_mod_host.h */

#define PE_IMPORTED_SAVES "imported_saves"
#define PE_IMPORTED_SAVES_VERSION 1
#define PE_IMPORTED_SAVES_MAX 8

/* What a provider says about one of its saves. PE shows `location`; `fields` are the provider's own
 * (its player, its difficulty, a save count...), kept for its own screen and never read by PE. */
typedef struct PeImportedSave {
    char location[32];
    int32_t fields[8];
} PeImportedSave;

typedef struct PeImportedSaveProvider {
    const char *game;    /* a short id, a-z 0-9 _: one provider for each */
    /* 1 and `out` (zeroed first) if the card file at `path` (its 8 KB block) is one of the game's saves,
     * else 0. Read the game's section with peek (below; pe_extension_peek). Must not change any state. */
    int (*describe)(const char *path, const unsigned char *block, PeImportedSave *out);
} PeImportedSaveProvider;

typedef struct PeImportedSavesApi {
    uint32_t struct_size;
    /* In init. 0, or -1: a bad or taken id, or no room. `provider` must stay valid. */
    int (*add_provider)(const PeImportedSaveProvider *provider);
    /* The game the next imported dialog is for: 0, or -1 if no provider has that id. */
    int (*select)(const char *game);
    /* In a field: open the selected game's save or load dialog over the game, as PE's own card menu
     * opens. On the title, select and then return PE_TITLE_LOAD_IMPORTED from PE_HOOK_TITLE_FRAME. */
    void (*open_save)(void);
    void (*open_load)(void);
    /* The save a provider described in this card slot (and its game), or NULL. As of the card's last read. */
    const PeImportedSave *(*slot)(unsigned port, int slot, const char **game);
    /* 1 and `view` while an imported dialog is open, else 0. */
    int (*dialog)(PeCardDialogView *view);
    /* On: the open imported dialog's own boxes (cards, files, help line) aren't shown, questions and
     * errors still are. Off again each time a dialog opens. */
    void (*set_art)(int on);
    /* pe_extension_peek, for a provider built outside the repository: a card save's companion section,
     * read without loading it. 1 and the section in `out` (its layout version and size), 0 if the save
     * has none, -1 if it can't be read, is too large or needs a newer reader than `reader`. */
    int (*peek)(const char *path, const unsigned char *block, const char *key, unsigned reader, unsigned *version,
                void *out, unsigned capacity, unsigned *size);
} PeImportedSavesApi;

/* The PE1 host publishes it at start. */
void pe_imported_saves_install(void);

#endif
