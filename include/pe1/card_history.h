#ifndef PE1_CARD_HISTORY_H
#define PE1_CARD_HISTORY_H
/* Slot history and Restore (save import design, step 5).
 *
 * Before the game replaces a save, a copy of the old one goes to
 * <memory-cards>/history/slots/<bu00|bu10>-<letter>/<UTC time>-<save name>, newest last; the last
 * CARD_HISTORY_KEEP per slot are kept, and a copy identical to the newest one isn't made twice.
 * The game's own save code calls CardHistory_KeepFile and nothing else changes for it.
 *
 * Restore puts a kept version back as a journaled operation ("restore"): the save it replaces is
 * kept as a version first and moved into the operation's folder, so a restore can be undone and
 * nothing is ever deleted. */
#include "pe1/card_journal.h"

#define CARD_HISTORY_KEEP 10
#define CARD_HISTORY_MAX (CARD_PORTS * CARD_SLOTS * CARD_HISTORY_KEEP)

/* Keeps a copy of the save at path (inside a card folder) before it is replaced. Returns 1 when a
 * copy was made, 0 when there was nothing to keep (no file, not a save, same as the newest). */
int CardHistory_KeepFile(const char *path);

typedef struct CardVersion {
    int card, letter;                       /* where it was */
    char name[CARD_NAME_LENGTH + 1];        /* its save name */
    char file[64];                          /* "<time>-<name>" in the slot's history folder */
    int64_t time;                           /* when it was replaced (Unix seconds, UTC) */
    char title[72];                         /* the save's own title */
    uint64_t hash;
} CardVersion;

/* Every kept version of this release's saves, newest first. Returns how many (at most max). */
int CardHistory_List(const CardStore *store, const CardProfile *profile, CardVersion *out, int max);

typedef enum CardRestoreResult {
    CARD_RESTORE_OK,
    CARD_RESTORE_SAME,          /* the slot already holds exactly this version */
    CARD_RESTORE_NOT_FOUND,
    CARD_RESTORE_BUSY,
    CARD_RESTORE_FAILED,        /* nothing was changed */
} CardRestoreResult;

/* Puts a version back in its slot. op_id (optional) names the operation, for Undo. */
CardRestoreResult CardHistory_Restore(const CardStore *store, const CardProfile *profile,
                                      const CardVersion *version, char op_id[CARD_OP_ID_SIZE]);

#endif
