#include "pe_re_question.h"
#include "pe_re_game_pack.h"

#include <string.h>
const PeReQuestionRules *pe_re_question_rules(const char *game) {
    const PeReGamePack *pack = pe_re_game_pack(game);
    return pack ? pack->questions : NULL;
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
