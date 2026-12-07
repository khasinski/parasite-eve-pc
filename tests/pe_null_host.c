/* The null host: the parts of a host's contract the headless RE host (tests/pe_re_headless_host.c)
 * doesn't already stub. With the mod framework's core (pe_mod_core.c, pe_mod_menu.c) and the test's
 * pe_mod_backend() they are everything the shared and guest layers need from a host
 * (docs/CROSS_GAME_HOSTING.md): the F1 panel's confirm box, toasts, import_host() for the import menu
 * and re_host() for the RE runtime. */
#include <stddef.h>

#include "pe_mod_api.h"
#include "pe_mod_menu.h"
#include "import_host.h"

int pe_menu_confirm(const char *title, const char *help) { (void)title, (void)help; return -1; }

/* An import host with no callbacks at all: every one is optional (import_host.h). */
const ImportHost *import_host(void) {
    static const ImportHost host = { sizeof(ImportHost) };
    return &host;
}
