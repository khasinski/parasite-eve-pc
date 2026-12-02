#ifndef PE1_CARD_SESSION_H
#define PE1_CARD_SESSION_H
/* One import screen's worth of state, without drawing: the file, its rows, what the player ticked,
 * where the saves go, and the words for each part. The settings overlay draws it and feeds it
 * input; tests drive it the same way. Every change goes through the import runner. */
#include "pe1/card_history.h"
#include "pe1/card_import.h"

typedef enum CardSessionPhase {
    CARD_SESSION_EMPTY,     /* no file, or one that couldn't be read: message says why */
    CARD_SESSION_CHOOSE,    /* rows ticked, waiting for Import */
    CARD_SESSION_RESULT,    /* imported (or failed); Undo offered */
    CARD_SESSION_HISTORY,   /* Save history: kept versions and past operations */
} CardSessionPhase;

#define CARD_SESSION_OPS 50

typedef struct CardSessionOp {
    char id[CARD_OP_ID_SIZE];
    char kind[24];
    CardOpState state;
    int count;              /* saves it added */
    int card, letter;       /* a restore's slot */
    int64_t time;
    char source[160];
} CardSessionOp;

typedef enum CardTone { CARD_TONE_NORMAL, CARD_TONE_GOOD, CARD_TONE_MUTED, CARD_TONE_WARN } CardTone;

typedef struct CardSession {
    CardStore store;
    const CardProfile *profile;         /* the release the game runs: only its saves import */
    CardImportSource source;
    CardSessionPhase phase;
    char file[256];                     /* the source's base name */
    uint8_t take[CARD_PLAN_MAX];        /* per candidate: the player's tick */
    int dest;                           /* -1 Card 1 then Card 2; 0 or 1 that card only */
    CardPlan plan;
    int order[CARD_PLAN_MAX];           /* row -> plan item: importable first, then the rest */
    int rows;
    char message[320];
    char op_id[CARD_OP_ID_SIZE];        /* the import, once done */
    int undone;
    CardOp undo;                        /* what Undo did, for the rows */
    /* Save history */
    CardVersion *versions;              /* CARD_HISTORY_MAX, while the history is open */
    int version_count, op_count;
    CardSessionOp ops[CARD_SESSION_OPS];
    int history[CARD_HISTORY_MAX + CARD_SESSION_OPS];  /* row -> version (>= 0) or op (-1 - i) */
} CardSession;

void CardSession_Init(CardSession *session, const CardStore *store, const CardProfile *profile);
void CardSession_Free(CardSession *session);

/* Reads a file (or bytes from a picker) and plans it against the cards. */
int CardSession_Open(CardSession *session, const char *path);
int CardSession_OpenBytes(CardSession *session, const uint8_t *bytes, size_t size, const char *name);

/* Plans again against the cards as they are now (after a tick or a card change). */
void CardSession_Replan(CardSession *session);

int CardSession_Tickable(const CardSession *session, int row);
int CardSession_Ticked(const CardSession *session, int row);
void CardSession_Toggle(CardSession *session, int row);
void CardSession_CycleDest(CardSession *session, int step);
const char *CardSession_DestText(const CardSession *session);

/* "Memory card (.mcd, .mcr, .srm) · 7 saves found, 7 Parasite Eve". */
void CardSession_Summary(const CardSession *session, char *out, size_t size);

/* A row's two columns: "Slot A  PE-01/00:59:59/DAY2" and "-> Card 1, Slot C". */
void CardSession_RowText(const CardSession *session, int row, char *label, size_t label_size,
                         char *value, size_t value_size, CardTone *tone);

/* What the footer says now. busy: the game is using the cards, so Import waits. */
const char *CardSession_Message(CardSession *session, int busy);

/* Import what is ticked. Writes session->message. */
CardImportStatus CardSession_Import(CardSession *session);

/* Undo the import just made. Returns 1 when undone. */
int CardSession_Undo(CardSession *session);

/* Save history: every kept version of this release's saves and every import and restore, newest
 * first. Enter on a version restores it; on a finished operation, undoes it. */
int CardSession_OpenHistory(CardSession *session);
const char *CardSession_HistoryHint(const CardSession *session, int row);
int CardSession_HistoryActivate(CardSession *session, int row);

#endif
