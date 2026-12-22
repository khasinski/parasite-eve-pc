/* RE2's part of the question family, listed in RE2's game pack (pe_re_game_re2.c). */

#include "pe_re_question.h"
#include "pe_re_game_pack.h"
#include <string.h>
#include "pe_re_game_re2.h"

/* RE2 (MOJIDISP.C Branch_disp): the choice code's low nibble picks one of seven answer lists, each
 * shown as its options in a row; the cursor starts on the first and the confirm key takes the one under
 * it (cancel does nothing). The English labels, as the disc shows them. */
static int re2_answers(uint8_t code, const char *answer[], int max) {
    static const struct { int count; const char *label[PE_RE_QUESTION_ANSWERS]; } k_lists[] = {
        {2, {"Yes", "No"}},
        {3, {"Left", "Right", "No"}},
        {6, {"1", "2", "3", "4", "5", "6"}},
        {2, {"Up", "Down"}},
        {3, {"Left", "Right", "Cancel"}},
        {3, {"Yes", "No", "Original"}},
        {2, {"Machine Gun", "Side Pack"}},
    };
    const unsigned list = code & 0xFu;
    if (list >= sizeof k_lists / sizeof *k_lists) return 0;
    int n = k_lists[list].count < max ? k_lists[list].count : max;
    for (int i = 0; i < n; i++) answer[i] = k_lists[list].label[i];
    return n;
}

const PeReQuestionRules pe_re_question_re2_rules = {"re2", re2_answers};
