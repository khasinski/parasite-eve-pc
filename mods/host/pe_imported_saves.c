/* Imported games' saves (pe_imported_saves.h): the providers, what they said about each card slot, and
 * the game an imported dialog is for. The dialog itself is the game's card dialog (save_screens.c). */
#include <string.h>

#include "pe_extension_store.h"
#include "pe_hooks.h"
#include "pe_imported_saves.h"
#include "pe_mod_api.h"
#include "pe1/memcard.h"

enum { PORTS = 2, SLOTS = 15 };

static struct {
    const PeImportedSaveProvider *p;
    const char *mod;              /* the mod that added it: off, it isn't asked */
} s_providers[PE_IMPORTED_SAVES_MAX];
static int s_count;
static int s_selected = -1;
static struct {
    signed char game;             /* index in s_providers, -1 none */
    PeImportedSave save;
} s_slots[PORTS][SLOTS];

static int id_ok(const char *id) {
    if (!id || !*id || strlen(id) > 32) return 0;
    for (const char *c = id; *c; c++)
        if (!((*c >= 'a' && *c <= 'z') || (*c >= '0' && *c <= '9') || *c == '_')) return 0;
    return 1;
}
static int find(const char *game) {
    for (int i = 0; game && i < s_count; i++)
        if (!strcmp(s_providers[i].p->game, game)) return i;
    return -1;
}
static int asked(int i) { return !s_providers[i].mod || pe_mod_active(s_providers[i].mod); }

/* 1 and `out` if provider i says the file is its save */
static int describe(int i, const char *path, const unsigned char *block, PeImportedSave *out) {
    memset(out, 0, sizeof *out);
    if (!asked(i) || s_providers[i].p->describe(path, block, out) != 1) return 0;
    out->location[sizeof out->location - 1] = 0;
    return 1;
}

/* ---- the card code's side (pe_hooks.h) ---- */

void pe_imported_saves_forget(unsigned port, int slot) {
    if (port < PORTS && slot >= 0 && slot < SLOTS) s_slots[port][slot].game = -1;
}

void pe_imported_saves_scan(unsigned port, int slot, const char *mapped_path) {
    static unsigned char block[8192];
    pe_imported_saves_forget(port, slot);
    if (port >= PORTS || slot < 0 || slot >= SLOTS || !s_count || pe_checkpoint_read_legacy(mapped_path, block)) return;
    for (int i = 0; i < s_count; i++)
        if (describe(i, mapped_path, block, &s_slots[port][slot].save)) {
            s_slots[port][slot].game = (signed char)i;
            return;
        }
}

const char *pe_imported_saves_location(unsigned port, int slot) {
    if (port >= PORTS || slot < 0 || slot >= SLOTS || s_slots[port][slot].game < 0) return NULL;
    return s_slots[port][slot].save.location[0] ? s_slots[port][slot].save.location : NULL;
}

int pe_imported_saves_selected(unsigned port, int slot) {
    return port < PORTS && slot >= 0 && slot < SLOTS && s_selected >= 0 && s_slots[port][slot].game == s_selected;
}

int pe_imported_saves_admit(const char *mapped_path, const unsigned char *block) {
    PeImportedSave save;
    if (!Menu_ImportedCardMode()) return 0;                    /* PE's own load: as before */
    return s_selected >= 0 && describe(s_selected, mapped_path, block, &save) ? 0 : -1;
}

/* ---- the service ---- */

static int add_provider(const PeImportedSaveProvider *p) {
    if (!p || !p->describe || !id_ok(p->game) || find(p->game) >= 0 || s_count == PE_IMPORTED_SAVES_MAX) return -1;
    s_providers[s_count].p = p;
    s_providers[s_count].mod = pe_mod_current();
    s_count++;
    return 0;
}

static int select_game(const char *game) {
    const int i = find(game);
    if (i < 0 || !asked(i)) return -1;
    s_selected = i;
    return 0;
}

static void open_save(void) { if (s_selected >= 0) Menu_OpenImportedCardSave(); }
static void open_load(void) { if (s_selected >= 0) Menu_OpenImportedCardLoad(); }

static const PeImportedSave *slot(unsigned port, int index, const char **game) {
    if (port >= PORTS || index < 0 || index >= SLOTS || s_slots[port][index].game < 0) return NULL;
    if (game) *game = s_providers[(int)s_slots[port][index].game].p->game;
    return &s_slots[port][index].save;
}

static const PeImportedSavesApi s_api = {
    sizeof(PeImportedSavesApi), add_provider, select_game, open_save, open_load, slot,
    Menu_GetImportedCardView, Menu_SetImportedCardArt, pe_extension_peek,
};

void pe_imported_saves_install(void) {
    s_count = 0;
    s_selected = -1;
    for (int p = 0; p < PORTS; p++)
        for (int i = 0; i < SLOTS; i++) s_slots[p][i].game = -1;
    pe_service_publish(PE_IMPORTED_SAVES, PE_IMPORTED_SAVES_VERSION, &s_api, NULL);
}
