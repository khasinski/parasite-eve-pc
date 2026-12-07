#ifndef PE1_CARD_STORE_H
#define PE1_CARD_STORE_H
/* Card store: the memory-card folders on the host (bu00 is card 1, bu10 card 2).
 *
 * Step 1 of the save-import design keeps the game's slot list to real saves. The game lists every
 * file whose name starts with the release's save name and whose 20th character is a slot letter
 * (A..O); PsyZ cuts longer names to 20 characters and reports the file's real size. A memory card
 * image or an emulator's single-save file copied in under a save name therefore showed as a slot
 * full of garbage, and a name such as "BASLUS-006620000000A.mcd" took Slot A without being
 * openable. Such files are moved into the "quarantine" folder beside the cards, with a note saying
 * why, and never deleted. Nothing else in a card folder is touched. */
#include <stdint.h>

#define CARD_SAVE_SIZE 0x2000      /* one PS1 memory card block: every Parasite Eve save */
#define CARD_PREFIX_LENGTH 12      /* "BASLUS-00662" (USA) or "BISLPS-01230" (Japan) */
#define CARD_NAME_LENGTH 20        /* the PS1 file-name length, and what the game's listing sees */

/* Whether the game's listing takes this file for a save of the release whose name starts with
 * prefix: the first 12 characters match and the 20th is a slot letter. */
int Card_ClaimsSlot(const char *name, const char *prefix);

/* Why a file the listing takes for a save can't be one, in words for the note; NULL when it can
 * be, or when the listing doesn't take it for a save at all. Only what the game can never open
 * counts here: a name longer than a save's, or a size other than one block. A save-sized file
 * with damaged contents stays: the game's own CRC check refuses it with a dialog. */
const char *Card_SaveFileProblem(const char *name, const char *prefix, int64_t size);

/* Moves every file in card_dir that Card_SaveFileProblem rejects into <card_dir>/../quarantine/,
 * as "<label>-<name>" (a number added when taken) plus a ".txt" note. card_dir ends with a path
 * separator. Returns the number of files moved. */
unsigned Card_QuarantineSweep(const char *card_dir, const char *label, const char *prefix);

/* ---- Step 3: the store every change to the cards goes through. ----
 *
 * Layout under <config>/memory-cards/:  bu00/ (card 1)  bu10/ (card 2)  quarantine/  history/  .lock
 * Rules: a save is only ever added under a letter free on its card, written to a dot-named temp
 * file and renamed in, and only ever taken away when its bytes still match what was put there.
 * Taking away moves the file, it never deletes it. */
#include "pe1/card_plan.h"

typedef struct CardStore {
    char root[4096];        /* the memory-cards folder, ending with '/' or '\\' */
} CardStore;

/* Path separator for store->root: '\\' under Windows extended-length \\?\ paths, else '/'. */
static inline char CardStore_Sep(const char *root) {
    return (root && root[0] == '\\' && root[1] == '\\' && root[2] == '?' && root[3] == '\\')
               ? '\\' : '/';
}

/* Points the store at a memory-cards folder (a trailing separator is optional) and creates it
 * and both card folders when missing. Returns 0 when the path is too long or can't be made. */
int CardStore_Init(CardStore *store, const char *memory_cards_dir);

/* "<root>bu00/" or "<root>bu10/". */
void CardStore_CardDir(const CardStore *store, int card, char *out, size_t size);
const char *CardStore_CardLabel(int card);     /* "bu00" / "bu10" */

/* One operation at a time, across processes: <root>.lock, created exclusively and holding the
 * time it was taken. A lock older than CARD_LOCK_STALE_SECONDS was left by a crash and is
 * taken over. Hold it only for the length of one operation. */
#define CARD_LOCK_STALE_SECONDS 60
typedef enum CardLockResult { CARD_LOCK_OK, CARD_LOCK_BUSY, CARD_LOCK_ERROR } CardLockResult;
CardLockResult CardStore_Lock(const CardStore *store);
void CardStore_Unlock(const CardStore *store);

/* What the two cards hold for this release, for the planner. A file the game's listing takes
 * for a slot but that isn't a readable save still marks its letter used (hash 0). */
int CardStore_Scan(const CardStore *store, const CardProfile *profile, CardSlots *slots);

/* Whether any file on the card claims this slot letter (0 = A) for the release. */
int CardStore_LetterUsed(const CardStore *store, int card, const char *prefix, int letter);

/* Adds a save as a new file. Refused (0) when the name isn't a 20-character save name of the
 * release or its letter is already used on that card: never an overwrite. */
int CardStore_WriteNew(const CardStore *store, const char *prefix, int card, const char *name,
                       const uint8_t block[CARD_BLOCK_SIZE]);

/* Moves the save at card/name to to_path, but only if its bytes still hash to hash. */
typedef enum CardTakeResult { CARD_TAKE_MOVED, CARD_TAKE_GONE, CARD_TAKE_CHANGED, CARD_TAKE_ERROR } CardTakeResult;
CardTakeResult CardStore_TakeIfSame(const CardStore *store, int card, const char *name,
                                    uint64_t hash, const char *to_path);

/* Small file helpers shared with the journal. */
int64_t CardStore_Now(void);                                            /* Unix seconds */
int CardStore_Exists(const char *path);
int CardStore_CreateExclusive(const char *path, const void *data, size_t size);
int CardStore_WriteAtomic(const char *path, const void *data, size_t size);  /* temp + rename */

#endif
