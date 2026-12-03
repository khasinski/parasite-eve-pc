#ifndef PE1_CARD_IMPORT_H
#define PE1_CARD_IMPORT_H
/* Import runner: the one path from a file the player picked to saves on the port's cards.
 * Front ends (the CLI now; the import screen, drop and folder later) only call these:
 *     CardImport_Load   read and recognise the file (codecs)
 *     CardImport_Plan   what would happen, changing nothing: the dry run and the screen's list
 *     CardImport_Apply  take the lock, roll back any crashed operation, plan again against the
 *                       cards as they are now, and write the plan as one journaled operation. */
#include "pe1/card_journal.h"

typedef struct CardImportSource {
    char path[1024];
    CardFormat format;
    uint64_t hash;                      /* of the whole file, for the journal */
    int count;
    CardCandidate *candidates;          /* CARD_PLAN_MAX of them */
} CardImportSource;

/* 1 read; 0 the file couldn't be read; -1 it is no format we know. Free with CardImport_Free
 * whatever it returns. */
int CardImport_Load(const char *path, CardImportSource *source);
/* The same from bytes already in memory (a picker on Android or iOS hands over bytes). */
int CardImport_LoadBytes(const uint8_t *bytes, size_t size, const char *name, CardImportSource *source);
void CardImport_Free(CardImportSource *source);

/* The release its saves are for: Japan when it holds Japanese saves and no American ones. */
const CardProfile *CardImport_GuessProfile(const CardImportSource *source);

/* The plan against the cards as they are; nothing is changed. */
int CardImport_Plan(const CardStore *store, const CardProfile *profile, const CardImportSource *source,
                    const CardChoices *choices, CardPlan *plan);

typedef enum CardImportStatus {
    CARD_IMPORT_DONE,           /* op_id names the operation; plan says what went where */
    CARD_IMPORT_NOTHING,        /* nothing in the plan to import; nothing changed */
    CARD_IMPORT_BUSY,           /* another import or undo is running */
    CARD_IMPORT_FAILED,         /* couldn't write: what had been written was taken back */
} CardImportStatus;

CardImportStatus CardImport_Apply(const CardStore *store, const CardProfile *profile,
                                  const CardImportSource *source, const CardChoices *choices,
                                  CardPlan *plan, char op_id[CARD_OP_ID_SIZE]);

#endif
