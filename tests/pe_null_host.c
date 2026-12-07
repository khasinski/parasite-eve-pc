/* The null host: the parts of a host's contract the headless RE host (tests/pe_re_headless_host.c)
 * doesn't already stub. Together they are everything the shared and guest layers need from a host
 * (docs/CROSS_GAME_HOSTING.md): the mod framework API (pe_mod_api.h, pe_mod_menu.h), import_host()
 * for the import menu and re_host() for the RE runtime. */
#include <stddef.h>

#include "pe_mod_api.h"
#include "pe_mod_menu.h"
#include "import_host.h"

int pe_mod_active(const char *mod_id) { (void)mod_id; return 1; }
int pe_mod_requested(const char *mod_id) { (void)mod_id; return 1; }
int pe_menu_confirm(const char *title, const char *help) { (void)title, (void)help; return -1; }
int pe_menu_page(const char *sub, const char *description, int order) { (void)sub, (void)description, (void)order; return 0; }

static void bind_frame(const char *mod_id, int (*frame)(void *event, void *user)) { (void)mod_id, (void)frame; }
const ImportHost *import_host(void) {
    static const ImportHost host = { sizeof(ImportHost), NULL, NULL, NULL, bind_frame };
    return &host;
}
