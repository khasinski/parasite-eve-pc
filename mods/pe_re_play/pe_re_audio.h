#ifndef PE_RE_AUDIO_H
#define PE_RE_AUDIO_H
/* The RE-Play sound audit: every imported clip through the game-neutral checks (pe_imp_audit.h) and every
 * effect table (EDT) checked against its VAB header and the waves the import actually kept. It reads
 * through a PeReAudioSource, so the same audit runs on a player's store (pe_re_audio_store) or on made-up
 * banks in a test. Read-only: it reports, it never changes a bank. */
#include <stdint.h>
#include "pe_imp.h"
#include "pe_imp_audit.h"

/* One effect table: the wave bank it plays from (clips "sound/<bank>/waveNN") with its EDT and VAB header.
 * where names it in reports (an asset ID). */
typedef struct {
    const char *where, *bank;
    const uint8_t *edt, *vh;
    uint32_t edt_len, vh_len;
} PeReAudioTable;

typedef void (*PeReAudioEachId)(void *u, const char *id);
typedef void (*PeReAudioEachTable)(void *u, const PeReAudioTable *t);
typedef struct {
    void *ctx;
    /* each clip ID ("sound/<bank>/waveNN") once; 0, or -1 if the list can't be read */
    int (*sounds)(void *ctx, PeReAudioEachId each, void *u);
    /* one clip, malloc'd (the caller frees it); NULL if it doesn't load */
    PeImpSound *(*sound)(void *ctx, const char *id);
    /* each effect table once; 0, or -1 */
    int (*tables)(void *ctx, PeReAudioEachTable each, void *u);
} PeReAudioSource;

typedef struct {
    unsigned waves, unreadable, flagged_waves;
    unsigned flags[PE_IMP_AUDIT_FLAGS];              /* clips with each PE_IMP_AUDIT_* flag, by bit */
    unsigned tables, effects, empty, ok, partial, broken;
    unsigned missing;                                /* waves a table plays that the import didn't keep */
    unsigned unplayed_silent;                        /* silent clips no effect plays (filler slots): not faults */
} PeReAudioSummary;

/* One line per finding (a flagged clip, a partial or broken effect, a missing wave); NULL for none. */
typedef void (*PeReAudioReport)(void *u, const char *line);

/* Runs the audit; 0, or -1 if the source can't be listed. A clean import has no flagged waves, no
 * partial or broken effects and nothing missing (pe_re_audio_clean). */
int pe_re_audio_audit(const PeReAudioSource *src, const PeImpAuditLimits *limits, PeReAudioReport report, void *u,
                      PeReAudioSummary *out);
int pe_re_audio_clean(const PeReAudioSummary *s);

/* A source over an imported store: Sound assets, "soundtable/*" records, door scenes' sound heads and,
 * for games with a room rule (RE2: RDT sections 0 and 1, bank room<stage><room><player>), each room's
 * own table. NULL if the game's catalog can't be read; free it with pe_re_audio_store_free. */
PeReAudioSource *pe_re_audio_store(const char *root, const char *game);
void pe_re_audio_store_free(PeReAudioSource *src);
#endif
