#ifndef PE_RE_QUESTION_H
#define PE_RE_QUESTION_H

#include <stdint.h>

/* A room message that asks the player something (RE2: a yes or no question, a choice of six). The
 * message's choice code (pe_re_message_choice) names one of the game's answer lists; the answer, counted
 * from 0, goes back where the game's scripts read it (pe_re_scd_message_answer). Game-neutral: each game
 * gives its answer lists here, and a game with none shows its questions as plain messages. */
enum { PE_RE_QUESTION_ANSWERS = 6 };

typedef struct PeReQuestion {
    int asks;                                   /* 1 while the player is being asked */
    uint8_t code;                               /* the message's choice code */
    int count;                                  /* how many answers */
    const char *answer[PE_RE_QUESTION_ANSWERS]; /* their labels, in the game's order */
} PeReQuestion;

typedef struct PeReQuestionRules {
    const char *game;
    /* The answers choice code `code` offers: up to `max` labels into `answer`, and how many (0: no list
     * for that code, so the message is shown as said). */
    int (*answers)(uint8_t code, const char *answer[], int max);
} PeReQuestionRules;

const PeReQuestionRules *pe_re_question_rules(const char *game);
/* Fill `q` for choice code `code` in `game`: 1 with q->asks set, or 0 when the game has no answers for
 * it (q cleared). */
int pe_re_question_for(const char *game, int code, PeReQuestion *q);

extern const PeReQuestionRules pe_re_question_re2_rules;   /* RE2's, listed in its game pack */

#endif
