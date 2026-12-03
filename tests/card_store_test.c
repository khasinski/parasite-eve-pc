/* Card store, step 1 of the save-import design: files named like saves that can't be one are moved
 * out of the card folder into quarantine/ with a note; real saves, other releases' saves and every
 * other file stay where they are. Usage: test-card-store <empty scratch folder>. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <SDL3/SDL.h>
#include "pe1/card_store.h"

static const char *USA = "BASLUS-00662";
static const char *JAPAN = "BISLPS-01230";
static char s_cards[4096], s_quarantine[4096];

static void put(const char *name, size_t size, const char *head) {
    char path[4352];
    static unsigned char data[0x20F40];
    memset(data, 0, size);
    if (head) memcpy(data, head, strlen(head));
    snprintf(path, sizeof(path), "%s%s", s_cards, name);
    assert(SDL_SaveFile(path, data, size));
}

static int in(const char *dir, const char *name) {
    char path[4352];
    SDL_PathInfo info;
    snprintf(path, sizeof(path), "%s/%s", dir, name);
    return SDL_GetPathInfo(path, &info);
}

static int card_has(const char *name) {
    char dir[4096];
    snprintf(dir, sizeof(dir), "%.*s", (int)strlen(s_cards) - 1, s_cards);
    return in(dir, name);
}

int main(int argc, char **argv) {
    char note[4352];
    assert(argc == 2);

    /* What the listing takes for a slot: the release's 12 characters and a slot letter at 20. */
    assert(Card_ClaimsSlot("BASLUS-006620000000A", USA));
    assert(Card_ClaimsSlot("BASLUS-006620000001O", USA));
    assert(Card_ClaimsSlot("BASLUS-006620000000A.mcd", USA));      /* PsyZ cuts it to 20 */
    assert(!Card_ClaimsSlot("BASLUS-006620000000P", USA));
    assert(!Card_ClaimsSlot("BASLUS-00662", USA));
    assert(!Card_ClaimsSlot("BISLPS-012300000000A", USA));
    assert(Card_ClaimsSlot("BISLPS-012300000000A", JAPAN));
    assert(!Card_ClaimsSlot(".pe-save-0-1.tmp", USA));

    /* Reasons, and none for a real save or a file the listing ignores. */
    assert(!Card_SaveFileProblem("BASLUS-006620000000A", USA, 0x2000));
    assert(!Card_SaveFileProblem("notes.txt", USA, 5));
    assert(strstr(Card_SaveFileProblem("BASLUS-006620000000A", USA, 0x20000), "memory card image"));
    assert(strstr(Card_SaveFileProblem("BASLUS-006620000000A", USA, 0x20F40), "memory card image"));
    assert(strstr(Card_SaveFileProblem("BASLUS-006620000000A", USA, 0x2080), "header"));
    assert(strstr(Card_SaveFileProblem("BASLUS-006620000000A", USA, 100), "size"));
    assert(strstr(Card_SaveFileProblem("BASLUS-006620000000A.mcd", USA, 0x2000), "name"));
    /* Damaged contents in a save-sized file are the game's CRC check's to refuse, not ours. */
    assert(!Card_SaveFileProblem("BASLUS-006620000000A", USA, 0x2000));

    /* A card folder as a player leaves it after copying emulator files in by hand. */
    snprintf(s_cards, sizeof(s_cards), "%s/memory-cards/bu00/", argv[1]);
    snprintf(s_quarantine, sizeof(s_quarantine), "%s/memory-cards/quarantine", argv[1]);
    assert(SDL_CreateDirectory(s_cards));
    assert(!in(s_quarantine, ""));
    put("BASLUS-006620000000A", 0x2000, "SC");          /* a real save */
    put("BASLUS-006620000001G", 0x2000, "SC");          /* a real clear-data save */
    put("BASLUS-006620000000B", 0x20000, "MC");         /* a DuckStation .mcd renamed */
    put("BASLUS-006620000000C", 0x2080, "Q");           /* an .mcs renamed */
    put("BASLUS-006620000000D.mcd", 0x2000, "SC");      /* right bytes, wrong name */
    put("BASLUS-006620000000E", 0x2000, NULL);          /* damaged contents: left for the CRC check */
    put("BISLPS-012300000000A", 3, NULL);               /* the Japanese release's: not ours */
    put("notes.txt", 5, "hello");
    put(".pe-save-0-1.tmp", 0x2000, NULL);              /* a save being written */

    assert(Card_QuarantineSweep(s_cards, "bu00", USA) == 3);
    assert(card_has("BASLUS-006620000000A") && card_has("BASLUS-006620000001G"));
    assert(card_has("BISLPS-012300000000A") && card_has("notes.txt") && card_has(".pe-save-0-1.tmp"));
    assert(!card_has("BASLUS-006620000000B") && !card_has("BASLUS-006620000000C"));
    assert(!card_has("BASLUS-006620000000D.mcd") && card_has("BASLUS-006620000000E"));
    assert(in(s_quarantine, "bu00-BASLUS-006620000000B") && in(s_quarantine, "bu00-BASLUS-006620000000C"));
    assert(in(s_quarantine, "bu00-BASLUS-006620000000D.mcd") && !in(s_quarantine, "bu00-BASLUS-006620000000E"));

    /* The file is moved whole, and its note says where from and why. */
    {
        char path[4352];
        size_t size = 0;
        snprintf(path, sizeof(path), "%s/bu00-BASLUS-006620000000B", s_quarantine);
        void *moved = SDL_LoadFile(path, &size);
        assert(moved && size == 0x20000 && !memcmp(moved, "MC", 2));
        SDL_free(moved);
        snprintf(note, sizeof(note), "%s/bu00-BASLUS-006620000000B.txt", s_quarantine);
        char *text = SDL_LoadFile(note, &size);
        assert(text && strstr(text, "bu00") && strstr(text, "BASLUS-006620000000B") &&
               strstr(text, "memory card image") && strstr(text, "Nothing was deleted"));
        SDL_free(text);
    }

    /* A second sweep finds nothing; the same mistake again keeps both copies. */
    assert(Card_QuarantineSweep(s_cards, "bu00", USA) == 0);
    put("BASLUS-006620000000B", 0x20000, "MC");
    assert(Card_QuarantineSweep(s_cards, "bu00", USA) == 1);
    assert(in(s_quarantine, "bu00-BASLUS-006620000000B") && in(s_quarantine, "bu00-BASLUS-006620000000B-2"));
    assert(in(s_quarantine, "bu00-BASLUS-006620000000B-2.txt"));

    /* Playing the Japanese release sweeps its own names only. */
    put("BISLPS-012300000000B", 0x20000, "MC");
    assert(Card_QuarantineSweep(s_cards, "bu00", JAPAN) == 2);       /* its A (3 bytes) and B */
    assert(card_has("BASLUS-006620000000A"));

    /* Bad arguments change nothing. */
    assert(Card_QuarantineSweep("", "bu00", USA) == 0);
    assert(Card_QuarantineSweep(s_cards, "bu00", NULL) == 0);

    puts("Card store: broken save-named files moved to quarantine with a note; saves, other releases and other files kept.");
    return 0;
}
