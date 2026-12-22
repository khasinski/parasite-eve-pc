/* pe-re-audio-audit: the RE-Play sound audit (pe_re_audio.h) over an imported store.
 *   pe-re-audio-audit <store root> [game]      game defaults to re2
 * Prints one line per finding, then a summary. Exit 0 when clean, 1 with findings, 2 if the store
 * can't be read or holds no clips. Read-only. */
#include <stdio.h>
#include "pe_re_audio.h"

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
    printf("); %u effect tables, %u effects (%u empty, %u ok, %u partial, %u broken), %u waves missing\n",
           s.tables, s.effects, s.empty, s.ok, s.partial, s.broken, s.missing);
    if (!s.waves) {
        printf("no clips found: import the discs first\n");
        return 2;
    }
    return pe_re_audio_clean(&s) ? 0 : 1;
}
