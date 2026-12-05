/* Game adapter registry for pe_fonts (zero pe1/ includes). */
#include <stddef.h>

#include "pe_fonts_adapter.h"

static void stub_init(const char *mod_id, const PeFontSheet *(*fn)(void)) { (void)mod_id; (void)fn; }
static void stub_apply(const PeFontSheet *sheet) { (void)sheet; }
static void stub_shutdown(void) {}

static const PeFontsHost k_plain = {"plain", stub_init, stub_apply, stub_shutdown};
static PeFontsHost s_host;
static int s_registered;

void pe_fonts_host_register(const PeFontsHost *host) {
    s_host = k_plain;
    if (host) {
        if (host->game_id && *host->game_id) s_host.game_id = host->game_id;
        if (host->init) s_host.init = host->init;
        if (host->apply_live) s_host.apply_live = host->apply_live;
        if (host->shutdown) s_host.shutdown = host->shutdown;
    }
    s_registered = 1;
}

const PeFontsHost *pe_fonts_host(void) {
    if (!s_registered) { s_host = k_plain; s_registered = 1; }
    return &s_host;
}
