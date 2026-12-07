/* Links every shared and guest layer (docs/CROSS_GAME_HOSTING.md) with no host: none of a host
 * engine's headers, defines or libraries. It links the mod framework's core (pe_mod_core.c,
 * pe_mod_menu.c) and, for the rest a host supplies, tests/pe_re_headless_host.c, tests/pe_null_host.c
 * and the backend below. A symbol only an engine defines fails the link. Then the core starts the
 * guest mods, and the test checks Manage mods, services and events. */
#include <stdio.h>
#include <string.h>

#include "pe_mod_api.h"
#include "pe_mod_core.h"
#include "pe_mod_menu.h"
#include "re_play_api.h"
#include "pe_imp.h"
#include "pe_imp_rig.h"
#include "pe_re_play_runtime.h"

extern const PeMod pe_mod_pe_src_re1, pe_mod_pe_src_re2, pe_mod_pe_src_re3, pe_mod_pe_src_dc1,
    pe_mod_pe_src_ff7, pe_mod_pe_import;

static const PeMod *const s_mods[] = { &pe_mod_pe_src_re1, &pe_mod_pe_src_re2, &pe_mod_pe_src_re3,
                                        &pe_mod_pe_src_dc1, &pe_mod_pe_src_ff7, &pe_mod_pe_import, NULL };

/* A host with no hooks of its own; FF7's reader starts off, as a host's default would have it. */
static int default_on(const PeMod *mod) { return strcmp(mod->id, "pe_src_ff7") != 0; }
const PeModBackend *pe_mod_backend(void) {
    static const PeModBackend backend = { sizeof(PeModBackend), 0, NULL, NULL, NULL, -1, 1,
                                          default_on, NULL };
    return &backend;
}

/* A host skeleton that isn't PE1's: every joint a bone of its own, numbered apart. */
static const PeImpSkeleton k_other = {
    "test/other", {100, 101, 102, 103, 104, 105, 106, 107, 108, 109, 110, 111, 112, 113, 114, 115}};

static int failures, heard;
static int hear(void *ctx, void *user) { (void)user; heard += *(int *)ctx; return 1; }
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); failures++; } } while (0)

int main(void) {
    pe_imp_mkdirs(PE_HOST_FREE_DIR);                         /* the "preferences" folder: the build's */
    pe_mod_core_open(PE_HOST_FREE_DIR "/prefs.ini", 0);
    pe_mod_core_start_mods(s_mods);                          /* every init, in dependency order */
    CHECK(pe_mod_core_count() == 6);
    CHECK(pe_mod_core_running_count() == 5);                 /* all but FF7's reader */
    /* The import menu needs only the guest readers: it runs on a host with none of PE1's mods. */
    CHECK(pe_mod_is_running("pe_src_re2") && pe_mod_is_running("pe_import") && !pe_mod_is_running("pe_src_ff7"));
    CHECK(pe_mod_requested("pe_src_re1") && !pe_mod_requested("pe_src_ff7"));
    CHECK(pe_menu_row_count() >= 20);                          /* Manage mods: All mods and a row each */
    CHECK(pe_imp_readers() > 0);
    {   /* every guest's person rig fits a host skeleton that isn't Aya's */
        const char *games[] = {"re1", "re2", "re3", "dc1"};
        for (unsigned i = 0; i < sizeof games / sizeof games[0]; i++) {
            const struct PeImpRig *rig = pe_imp_rig_for_game(games[i]);
            PeImpRig out;
            CHECK(rig && pe_imp_rig_resolve(rig, &k_other, &out) == 0);
            for (int p = 0; rig && p < out.parts; p++)
                CHECK(out.part[p].bone >= 100 && out.part[p].dst[0].a >= 100 && out.part[p].dst[1].a >= 100);
        }
        PeImpSkeleton no_hands = k_other;
        no_hands.bone[PE_JOINT_HAND_R] = -1;                   /* a host without one: refused, not guessed */
        PeImpRig out;
        CHECK(pe_imp_rig_resolve(pe_imp_rig_for_game("re2"), &no_hands, &out) == -1);
    }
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
    CHECK(pe_mod_active("pe_src_re3") && !pe_mod_active("pe_src_ff7") && pe_mod_active(NULL));
    if (failures) return 1;
    printf("host-free link passed: %d readers\n", pe_imp_readers());
    return 0;
}
