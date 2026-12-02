#ifndef PE1_CARD_JOURNAL_H
#define PE1_CARD_JOURNAL_H
/* Operation journal: every change to the cards is one operation with a record in
 * <memory-cards>/history/<id>/op.txt, so any of them can be listed, undone, or rolled back after
 * a crash. Step 3 records imports; later kinds (a game save's history, quarantine, restore) are
 * new "kind" values in the same record, not new mechanisms.
 *
 * The record is plain text, one "key value" line each, written whole to a temp file and renamed:
 *     format 1
 *     kind import
 *     state started | done | undone | rolled-back
 *     time <Unix seconds>
 *     source <path the player picked>
 *     source-hash <FNV-1a 64 of the source file>
 *     add <card 1|2> <save name> <hash> [removed|kept|gone]
 *     was <card 1|2> <save name> <hash> [returned|kept]    (a save it replaced; kept in its folder)
 * It is written as "started", listing every save about to be added, before the first one is
 * written; "done" once they all are. A record still "started" when the store is next opened is a
 * crash: its saves are taken away again. Undo and rollback only take a save whose bytes still
 * match its hash, and move it into the operation's own folder instead of deleting it. Unknown
 * keys are ignored; a record of a newer format is listed but never acted on. */
#include "pe1/card_store.h"

#define CARD_JOURNAL_FORMAT 1
#define CARD_OP_ID_SIZE 40

typedef enum CardOpState {
    CARD_OP_STARTED,
    CARD_OP_DONE,
    CARD_OP_UNDONE,
    CARD_OP_ROLLED_BACK,
} CardOpState;

typedef enum CardOpOutcome {
    CARD_FILE_ADDED,        /* put there by the operation, and not taken away since */
    CARD_FILE_REMOVED,      /* taken away by undo or rollback (kept in the operation's folder) */
    CARD_FILE_KEPT,         /* changed since (the game saved over it): left where it is */
    CARD_FILE_GONE,         /* no longer there */
    CARD_FILE_RETURNED,     /* a replaced save ("was"), put back by undo or rollback */
} CardOpOutcome;

typedef struct CardOpFile {
    int card;                           /* 0 or 1 */
    char name[CARD_NAME_LENGTH + 1];
    uint64_t hash;
    CardOpOutcome outcome;
    int replaced;                       /* a "was" line: the save the operation replaced, kept in
                                           the operation's folder as "was-<bu00|bu10>-<name>" */
} CardOpFile;

typedef struct CardOp {
    int format;
    char id[CARD_OP_ID_SIZE];           /* its folder's name, UTC: "20261202-143005", "-2" when taken */
    char kind[24];                      /* "import" */
    CardOpState state;
    int64_t time;
    char source[1024];
    uint64_t source_hash;
    int count;
    CardOpFile files[CARD_PLAN_MAX];
} CardOp;

/* Gives op a new id and folder and writes it (state "started"). Needs the lock. */
int CardJournal_Begin(const CardStore *store, CardOp *op);

/* Writes op's record in place of the old one. */
int CardJournal_Save(const CardStore *store, const CardOp *op);

/* 1 read, 0 missing or unreadable, -1 from a newer format (op->format says which). */
int CardJournal_Load(const CardStore *store, const char *id, CardOp *op);

/* Operation ids, newest first. Returns how many were written (at most max). */
int CardJournal_List(const CardStore *store, char (*ids)[CARD_OP_ID_SIZE], int max);

/* Takes the operation's saves away again (those whose bytes still match), puts back the saves it
 * replaced where their slot is free, and sets its state to `to`. Needs the lock. Returns 0 when
 * the record couldn't be written. */
int CardJournal_Revert(const CardStore *store, CardOp *op, CardOpState to);

/* Rolls back every operation left "started" by a crash. Needs the lock. Returns how many. */
unsigned CardJournal_Recover(const CardStore *store);

typedef enum CardUndoResult {
    CARD_UNDO_OK,
    CARD_UNDO_NOT_FOUND,
    CARD_UNDO_NOT_DONE,     /* already undone or rolled back */
    CARD_UNDO_NEWER,        /* written by a newer version */
    CARD_UNDO_FAILED,
} CardUndoResult;

/* Undoes a finished operation; op (optional) gets its record afterwards. Needs the lock. */
CardUndoResult CardJournal_Undo(const CardStore *store, const char *id, CardOp *op);

const char *CardJournal_StateText(CardOpState state);
const char *CardJournal_OutcomeText(CardOpOutcome outcome);

#endif
