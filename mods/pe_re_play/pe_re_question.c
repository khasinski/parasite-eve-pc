#include "pe_re_question.h"

#include <string.h>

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

static const PeReQuestionRules k_re2 = {"re2", re2_answers};

const PeReQuestionRules *pe_re_question_rules(const char *game) {
    static const PeReQuestionRules *const k_rules[] = {&k_re2};
    for (size_t i = 0; game && i < sizeof k_rules / sizeof *k_rules; i++)
        if (!strcmp(k_rules[i]->game, game)) return k_rules[i];
    return NULL;
}

int pe_re_question_for(const char *game, int code, PeReQuestion *q) {
    memset(q, 0, sizeof *q);
    const PeReQuestionRules *r = pe_re_question_rules(game);
    if (!r || !r->answers || code < 0 || code > 0xFF) return 0;
    q->count = r->answers((uint8_t)code, q->answer, PE_RE_QUESTION_ANSWERS);
    if (q->count < 2) { memset(q, 0, sizeof *q); return 0; }
    q->code = (uint8_t)code, q->asks = 1;
    return 1;
}
