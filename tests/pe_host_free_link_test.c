/* Links every shared and guest layer (docs/CROSS_GAME_HOSTING.md) with no host: none of a host
 * engine's headers, defines or libraries, the mod framework's core (pe_mod_core.c) and stubs for what a host supplies
 * (tests/pe_re_headless_host.c, tests/pe_null_host.c). A symbol only an engine defines fails the
 * link. Then it starts the guests and the runtime, and checks the core's services and events. */
#include <stdio.h>
#include <string.h>

#include "pe_mod_api.h"
#include "pe_mod_core.h"
#include "re_play_api.h"
#include "pe_imp.h"
#include "pe_re_play_runtime.h"

extern const PeMod pe_mod_pe_src_re1, pe_mod_pe_src_re2, pe_mod_pe_src_re3, pe_mod_pe_src_dc1,
    pe_mod_pe_src_ff7, pe_mod_pe_import;

static int failures, heard;
static int hear(void *ctx, void *user) { (void)user; heard += *(int *)ctx; return 1; }
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); failures++; } } while (0)

int main(void) {
    const PeMod *guests[] = { &pe_mod_pe_src_re1, &pe_mod_pe_src_re2, &pe_mod_pe_src_re3, &pe_mod_pe_src_dc1,
                              &pe_mod_pe_src_ff7 };
    for (unsigned i = 0; i < sizeof guests / sizeof guests[0]; i++)
        CHECK(guests[i]->init && guests[i]->init() == 0);     /* readers register with the importer */
    CHECK(pe_imp_readers() > 0);
    CHECK(pe_mod_pe_import.init != NULL);
    CHECK(pe_re_play_init(".") == 0);                       /* the runtime starts on the headless host */
    CHECK(pe_service_get(RE_PLAY_SERVICE, RE_PLAY_SERVICE_VERSION) != NULL);   /* published to the core */
    int room = pe_event_id("test.link"), two = 2;
    CHECK(room >= PE_EVENT_FIRST && pe_event_id("test.link") == room);
    CHECK(pe_hook_add(room, hear, NULL, PE_PRIORITY_NORMAL, "test") == 0);
    CHECK(pe_hook_add(0, hear, NULL, PE_PRIORITY_NORMAL, "test") == -1);      /* this host has no hooks */
    CHECK(pe_event_emit(room, &two) == 0 && heard == 0);                       /* not started yet */
    pe_mod_core_start();
    CHECK(pe_event_emit(room, &two) == 1 && heard == 2);
    if (failures) return 1;
    printf("host-free link passed: %d readers\n", pe_imp_readers());
    return 0;
}
