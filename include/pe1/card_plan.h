#ifndef PE1_CARD_PLAN_H
#define PE1_CARD_PLAN_H
/* Import planner: a pure function from what the source holds, what the port's cards hold and
 * what the player chose, to a plan saying where each save goes or why it doesn't. Nothing here
 * reads or writes a file, so the same plan backs the import screen, a dry run and the CLI.
 *
 * Rules (save import design, "Player experience"):
 *   - never overwrite: a slot is taken by its letter on that card, whatever the rest of the name
 *     (the game lists "...0000000A" and "...0000001A" both as Slot A);
 *   - keep the source's slot letter on the first card with room, so one taken letter never
 *     shifts the others; otherwise the first free letter on Card 1, then Card 2. A letter read
 *     from a damaged directory entry isn't trusted;
 *   - a save whose bytes are already on either card, or earlier in the same import, is skipped. */
#include "pe1/card_profile.h"

#define CARD_PORTS 2
#define CARD_PLAN_MAX (CARD_SLOTS * 4)

/* The port's two cards, by slot letter (0 = A). */
typedef struct CardSlots {
    uint8_t used[CARD_PORTS][CARD_SLOTS];
    uint64_t hash[CARD_PORTS][CARD_SLOTS];     /* CardPlan_Hash of the save there */
} CardSlots;

typedef struct CardChoices {
    const uint8_t *take;    /* per candidate, 1 to import it; NULL imports every one that can be */
    int card;               /* -1: Card 1, then Card 2; 0 or 1: only that card */
} CardChoices;

/* Non-fatal notes on an item, for the import screen to show beside it. */
#define CARD_NOTE_DIRECTORY 1u   /* the card's entry for it was damaged: the save's own CRC checked
                                    out, but its slot letter wasn't trusted (first free slot used) */

typedef struct CardPlanItem {
    int candidate;                          /* index into the candidates */
    CardVerdict verdict;
    unsigned notes;                         /* CARD_NOTE_* */
    int card, letter;                       /* where it goes (CARD_OK) or already is (ALREADY_THERE) */
    char target[CARD_NAME_LENGTH + 1];      /* the file name it gets (CARD_OK) */
} CardPlanItem;

typedef struct CardPlan {
    int count;          /* one item per candidate, in order */
    int imports;        /* items with CARD_OK */
    CardPlanItem items[CARD_PLAN_MAX];
} CardPlan;

/* FNV-1a 64 of a save block: how "the same save" is told apart. */
uint64_t CardPlan_Hash(const uint8_t block[CARD_BLOCK_SIZE]);

/* Records a save already on a card (for building CardSlots from the card folders). Returns 0
 * when the name isn't a slot of this profile's release. */
int CardPlan_NoteExisting(CardSlots *slots, const CardProfile *profile, int card,
                          const char *name, const uint8_t block[CARD_BLOCK_SIZE]);

const char *CardPlan_NoteText(unsigned note);

void CardPlan_Make(const CardProfile *profile, const CardCandidate *candidates, int n,
                   const CardSlots *now, const CardChoices *choices, CardPlan *plan);

#endif
