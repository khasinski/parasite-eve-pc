/* Links every shared and guest layer (docs/CROSS_GAME_HOSTING.md) with no host: none of a host
 * engine's headers, defines or libraries, only stubs for what a host supplies (tests/pe_re_headless_host.c, tests/pe_null_host.c). A
 * symbol only an engine defines fails the link. Then it starts the guests and the runtime. */
#include <stdio.h>
#include <string.h>

#include "pe_mod_api.h"
#include "pe_imp.h"
#include "pe_re_play_runtime.h"

extern const PeMod pe_mod_pe_src_re1, pe_mod_pe_src_re2, pe_mod_pe_src_re3, pe_mod_pe_src_dc1,
    pe_mod_pe_src_ff7, pe_mod_pe_import;

static int failures;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); failures++; } } while (0)

int main(void) {
    const PeMod *guests[] = { &pe_mod_pe_src_re1, &pe_mod_pe_src_re2, &pe_mod_pe_src_re3, &pe_mod_pe_src_dc1,
                              &pe_mod_pe_src_ff7 };
    for (unsigned i = 0; i < sizeof guests / sizeof guests[0]; i++)
        CHECK(guests[i]->init && guests[i]->init() == 0);     /* readers register with the importer */
    CHECK(pe_imp_readers() > 0);
    CHECK(pe_mod_pe_import.init != NULL);
    CHECK(pe_re_play_init(".") == 0);                       /* the runtime starts on the headless host */
    if (failures) return 1;
    printf("host-free link passed: %d readers\n", pe_imp_readers());
    return 0;
}
