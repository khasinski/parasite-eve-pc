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

#endif
