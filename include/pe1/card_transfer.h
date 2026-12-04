#ifndef PE1_CARD_TRANSFER_H
#define PE1_CARD_TRANSFER_H
/* Save import step 6: the two ways saves move without the import screen's file picker.
 *
 * Export card: one of the port's cards as a raw 128 KB memory card image (.mcd), which every
 * PS1 emulator reads. Each save keeps its slot letter, so Slot C on Card 1 is Slot C in the
 * emulator. Both releases' saves are written; the game only ever lists its own.
 *
 * Import folder: memory-cards/import/. A card or save put there is offered on the import screen
 * at the title screen, for players with no file picker or drag-and-drop (Steam Deck game mode,
 * a USB drive, a file copied over the network). Once imported it moves to import/imported/, so
 * it is offered once; a file the player declines stays, and is offered again next launch. */
#include "pe1/card_store.h"

/* The card's saves as a card image. Returns how many saves it holds (0 for an empty card), or -1
 * when the card folder can't be read. */
int CardTransfer_ExportImage(const CardStore *store, int card, uint8_t out[CARD_IMAGE_SIZE]);

/* The import folder, "<root>import/", made if it isn't there. */
int CardTransfer_InboxDir(const CardStore *store, char *out, size_t size);

/* Files waiting in the import folder, by name (oldest-looking first: sorted by name). Folders
 * and dot files are skipped. Returns the count. */
#define CARD_INBOX_MAX 16
#define CARD_INBOX_NAME 256
int CardTransfer_InboxList(const CardStore *store, char (*names)[CARD_INBOX_NAME], int max);

/* Moves import/<name> to import/imported/ (with "-2", "-3"... when that name is taken). */
int CardTransfer_InboxDone(const CardStore *store, const char *name);

/* 1 when path is a file directly in the import folder; *name points at its name in path. */
int CardTransfer_InInbox(const CardStore *store, const char *path, const char **name);

#endif
