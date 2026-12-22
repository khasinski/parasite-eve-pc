/* The player's own clips in a battle (pe_re_reaction.h). RE-Play's own code. */
#include <stddef.h>
#include <stdio.h>
#include <string.h>

#include "pe_re_reaction.h"
#include "pe_re_game_pack.h"

/* ---- shared ---- */

const PeReReactRules *pe_re_react_rules(const char *game) {
    const PeReGamePack *pack = pe_re_game_pack(game);
    return pack ? pack->reactions : NULL;
}

#define HAS(st, field) ((st)->struct_size >= offsetof(PeRePlayerState, field) + sizeof (st)->field)

static const PeReReactRule *find_rule(const PeReReactRules *rules, const PeRePlayerState *st, int kind,
                                      unsigned type) {
    const int blow = HAS(st, blow) ? st->blow : PE_RE_REACT_ANY_BLOW;
    for (size_t i = 0; i < rules->rules; i++) {
        const PeReReactRule *c = &rules->rule[i];
        if (c->state != st->state || (type & c->type_mask) != c->type_is) continue;
        if (c->blow != PE_RE_REACT_ANY_BLOW && c->blow != blow) continue;
        if ((c->lo == 0 && c->hi == 0xFF) || (kind >= c->lo && kind <= c->hi)) return c;
    }
    return NULL;
}

int pe_re_player_reaction_ex(const char *game, const PeRePlayerState *st, const PeReReactFoe *foe, unsigned player,
                             PeReClipLength length, void *ctx, PeReReactMemo *memo, PeRePlayerClip *out) {
    const PeReReactRules *rules = pe_re_react_rules(game);
    const int kind = foe ? foe->kind : -1;
    const unsigned type = foe ? foe->type : 0, model = foe && foe->model ? foe->model : kind < 0 ? 0u : (unsigned)kind;
    if (!rules || !st || !out || !length || st->state == PE_RE_PLAYER_FREE) return 0;
    const PeReReactRule *r = find_rule(rules, st, kind, type);
    if (!r) return 0;
    const PeReReactStep *steps = r->step[st->behind ? 1 : 0];
    const int life = HAS(st, life) ? st->life : 1000;
    const unsigned presses = HAS(st, presses) ? st->presses : 0;
    memset(out, 0, sizeof *out);
    char asset[PE_IMP_ID_MAX];
    unsigned f = st->frames, n = 0;
    int len = 0;
    unsigned first = 0;                     /* the frames of the last step played: first..len-1 */
    for (; n < PE_RE_REACT_STEPS && steps[n].move != PE_RE_REACT_NONE; n++) {
        const PeReReactStep *k = &steps[n];
        if (k->flags & PE_RE_STEP_ROOM) {
            if (!foe || !foe->room_moves || !*foe->room_moves || strlen(foe->room_moves) >= sizeof asset) return 0;
            snprintf(asset, sizeof asset, "%s", foe->room_moves);
        } else {
            const int bank = k->flags & PE_RE_STEP_OWN ? PE_RE_REACT_PLAYER_OWN : r->bank;
            if (rules->asset(bank, model, player, asset, sizeof asset)) return 0;
        }
        len = length(ctx, asset, k->move);
        if (len <= 0) return 0;            /* not imported: show nothing rather than half of it */
        unsigned span;
        if (k->flags & PE_RE_STEP_LIE) {
            first = 0;
            /* down at least a frame, until her down time, less down_press a press since she lay down,
             * has run out; with a memo, as long as she was down once she is up */
            if (memo && memo->lie_step != (int)n)
                memo->lie_step = (int)n, memo->lie_presses = presses, memo->lie_len = 0;
            const unsigned pressed =
                memo ? (presses >= memo->lie_presses ? presses - memo->lie_presses : 0) : presses;
            const long down = rules->down_time ? rules->down_time(life) : 0;
            const long left = down - (long)r->down_press[st->behind ? 1 : 0] * (long)pressed;
            if (memo && memo->lie_len) {
                span = memo->lie_len;
            } else if (!f || (long)f <= left) {
                memcpy(out->asset, asset, sizeof asset);
                out->move = k->move, out->frame = f % (unsigned)len, out->loop = 1;
                return 1;
            } else {
                span = memo ? (memo->lie_len = f) : (unsigned)(left < 0 ? 1 : left + 1);
            }
            if (f < span) {                 /* (with no memo, more presses can't stand her up sooner) */
                memcpy(out->asset, asset, sizeof asset);
                out->move = k->move, out->frame = f % (unsigned)len, out->loop = 1;
                return 1;
            }
        } else {
            /* its frames from..end-1, at its speed, then its last one held for its pause */
            const unsigned end = k->to && k->to < (unsigned)len ? k->to : (unsigned)len;
            first = k->from < end ? k->from : end - 1;
            const unsigned frames = end - first;
            const unsigned play = k->flags & PE_RE_STEP_FAST ? (frames + 1) / 2
                                  : k->flags & PE_RE_STEP_SLOW ? 2 * frames : frames;
            len = (int)end;
            span = play + k->pause;
            if (f < span) {
                const unsigned at = f >= play ? frames - 1
                                    : k->flags & PE_RE_STEP_FAST ? 2 * f
                                    : k->flags & PE_RE_STEP_SLOW ? f / 2 : f;
                memcpy(out->asset, asset, sizeof asset);
                out->move = k->move, out->frame = first + (at < frames ? at : frames - 1);
                const int last = n + 1 == PE_RE_REACT_STEPS || steps[n + 1].move == PE_RE_REACT_NONE;
                out->loop = r->end == PE_RE_REACT_END_LOOP && last && !k->from && !k->to && !k->pause;
                if (out->loop) out->frame = f % (unsigned)len;
                return 1;
            }
        }
        f -= span;
    }
    if (!n || r->end == PE_RE_REACT_END_NONE) return 0;
    memcpy(out->asset, asset, sizeof asset);
    out->move = steps[n - 1].move;
    out->loop = r->end == PE_RE_REACT_END_LOOP && !steps[n - 1].from && !steps[n - 1].to && !steps[n - 1].pause;
    out->frame = r->end == PE_RE_REACT_END_LOOP ? first + f % ((unsigned)len - first) : (unsigned)len - 1;
    return 1;
}

int pe_re_player_reaction(const char *game, const PeRePlayerState *st, const PeReReactFoe *foe, unsigned player,
                          PeReClipLength length, void *ctx, PeRePlayerClip *out) {
    return pe_re_player_reaction_ex(game, st, foe, player, length, ctx, NULL, out);
}
