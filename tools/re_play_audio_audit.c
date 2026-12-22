/* pe-re-audio-audit: the RE-Play sound audit (pe_re_audio.h) over an imported store.
 *   pe-re-audio-audit <store root> [game]      game defaults to re2
 * Prints one line per finding, then a summary. Exit 0 when clean, 1 with findings, 2 if the store
 * can't be read or holds no clips. Read-only. */
#include <stdio.h>
#include <string.h>
#include "pe_re_audio.h"
#include "pe_imp.h"
#include "pe_imp_world.h"
#include "pe_src_re2.h"

/* The readers that decode what the audit reads (clips, effect tables, door and room banks): a catalog
 * only says where each asset is on the disc, and loading one needs its reader and the game's names
 * (which file an asset id is). One row per game. */
static int re2_readers(void) {
    return pe_imp_add_reader(&g_re2_sound_ps1) || pe_imp_add_reader(&g_re2_enemy_sound_ps1) ||
           pe_imp_add_reader(&g_re2_logic_ps1) || pe_imp_add_reader(&g_re2_door_ps1) ||
           pe_imp_set_naming("re2", g_re2_naming);
}
static const struct { const char *game; int (*readers)(void); } k_games[] = {{"re2", re2_readers}};

static void line(void *u, const char *text) {
    (void)u;
    printf("  %s\n", text);
}

int main(int argc, char **argv) {
    if (argc < 2 || argc > 3) {
        fprintf(stderr, "usage: %s <store root> [game]\n", argv[0]);
        return 2;
    }
    const char *game = argc > 2 ? argv[2] : "re2";
    if (pe_imp_world_types_register()) {          /* room logic, door scenes: the types those readers emit */
        fprintf(stderr, "can't register the room asset types\n");
        return 2;
    }
    int known = 0;
    for (size_t i = 0; i < sizeof k_games / sizeof *k_games; i++)
        if (!strcmp(k_games[i].game, game)) {
            known = 1;
            if (k_games[i].readers()) {
                fprintf(stderr, "can't register the %s readers\n", game);
                return 2;
            }
        }
    if (!known) {
        fprintf(stderr, "no readers for %s in this tool\n", game);
        return 2;
    }
    PeReAudioSource *src = pe_re_audio_store(argv[1], game);
    PeReAudioSummary s;
    if (!src || pe_re_audio_audit(src, NULL, line, NULL, &s)) {
        fprintf(stderr, "can't read the %s catalog under %s\n", game, argv[1]);
        pe_re_audio_store_free(src);
        return 2;
    }
    pe_re_audio_store_free(src);
    printf("%s: %u clips (%u flagged, %u unreadable", game, s.waves, s.flagged_waves, s.unreadable);
    for (unsigned b = 0; b < PE_IMP_AUDIT_FLAGS; b++)
        printf(", %s %u", pe_imp_audit_flag_name(1u << b), s.flags[b]);
    printf("; %u silent ones no effect plays, not counted); %u effect tables, %u effects (%u empty, %u ok, %u partial,"
           " %u broken), %u waves missing\n", s.unplayed_silent, s.tables, s.effects, s.empty, s.ok, s.partial, s.broken,
           s.missing);
    if (!s.waves) {
        printf("no clips found: import the discs first\n");
        return 2;
    }
    return pe_re_audio_clean(&s) ? 0 : 1;
}
