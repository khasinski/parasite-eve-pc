/* The null host: the parts of a host's contract the headless RE host (tests/pe_re_headless_host.c)
 * doesn't already stub. With the mod framework's core (pe_mod_core.c) they are everything the shared
 * and guest layers need from a host (docs/CROSS_GAME_HOSTING.md): the backend's half of the mod
 * framework (pe_mod_backend(), which mods run, the F1 menu), import_host() for the import menu and
 * re_host() for the RE runtime. */
#include <stddef.h>

#include "pe_mod_api.h"
#include "pe_mod_core.h"
#include "pe_mod_menu.h"
#include "import_host.h"

/* No host hooks; every mod's data is always there. */
const PeModBackend *pe_mod_backend(void) {
    static const PeModBackend backend = { sizeof(PeModBackend), 0, NULL, NULL, NULL };
    return &backend;
}

int pe_mod_active(const char *mod_id) { (void)mod_id; return 1; }
int pe_mod_requested(const char *mod_id) { (void)mod_id; return 1; }
int pe_menu_confirm(const char *title, const char *help) { (void)title, (void)help; return -1; }
int pe_menu_page(const char *sub, const char *description, int order) { (void)sub, (void)description, (void)order; return 0; }

static void bind_frame(const char *mod_id, int (*frame)(void *event, void *user)) { (void)mod_id, (void)frame; }
const ImportHost *import_host(void) {
    static const ImportHost host = { sizeof(ImportHost), NULL, NULL, NULL, bind_frame };
    return &host;
}
