/* The sounds, blood and pad shakes of what a battle does to the player (pe_re_feedback.h). RE-Play's
 * own code. */
#include <string.h>

#include "pe_re_feedback.h"
#include "pe_re_game_pack.h"

/* ---- shared ---- */

static const PeReCueRules *cue_rules(const char *game) {
    const PeReGamePack *pack = pe_re_game_pack(game);
    return pack ? pack->cues : NULL;
}

#define HAS(st, field) ((st)->struct_size >= offsetof(PeRePlayerState, field) + sizeof (st)->field)

int pe_re_cues_due(const char *game, const PeRePlayerState *st, int kind, PeReCueMemo *memo,
                   const PeReCue **out, int max) {
    const PeReCueRules *rules = cue_rules(game);
    if (!st || !memo || !out || max <= 0) return 0;
    const int blow = HAS(st, blow) ? st->blow : -1;
    const unsigned hits = HAS(st, hits) ? st->hits : 0;
    /* a state begins: a new one, the same one again from its start, or the same one by another enemy */
    const int begun = !memo->seen || st->state != memo->state || st->frames < memo->frames ||
                      (st->frames == 0 && memo->frames != 0) || kind != memo->kind || blow != memo->blow;
    const unsigned from = begun ? 0 : memo->frames + 1;
    const int struck = !begun && hits > memo->hits;
    memo->seen = 1, memo->state = st->state, memo->kind = kind, memo->blow = blow;
    memo->frames = st->frames, memo->hits = hits;
    int n = 0;
    if (!rules || st->state == PE_RE_PLAYER_FREE) return 0;
    for (size_t i = 0; i < rules->cues && n < max; i++) {
        const PeReCue *c = &rules->cue[i];
        if (c->state != st->state || (c->blow >= 0 && c->blow != blow)) continue;
        if (!(c->lo == 0 && c->hi == 0xFF) && (kind < c->lo || kind > c->hi)) continue;
        if (c->what == PE_RE_CUE_STOP) break;
        const int due = c->when == PE_RE_CUE_START ? begun
                      : c->when == PE_RE_CUE_FRAME ? c->at >= from && c->at <= st->frames
                      : struck;
        if (due) out[n++] = c;
    }
    return n;
}

void pe_re_rumble_start(PeReRumble *r, int motor, int frames, int from, int to, int delay) {
    if (!r || motor < 0 || motor > 1 || frames <= 0) return;
    /* a free slot, or the one with the least left */
    int k = 0;
    for (int i = 0; i < PE_RE_RUMBLE_REQS; i++) {
        if (r->req[motor][i].frames <= 0) { k = i; break; }
        const struct PeReRumbleReq *a = &r->req[motor][i], *b = &r->req[motor][k];
        if (a->frames + a->delay < b->frames + b->delay) k = i;
    }
    from = from < 0 ? 0 : from > 255 ? 255 : from;
    to = to < 0 ? 0 : to > 255 ? 255 : to;
    r->req[motor][k].frames = frames, r->req[motor][k].delay = delay > 0 ? delay : 0;
    r->req[motor][k].strength = from * 256, r->req[motor][k].step = (to - from) * 256 / frames;
}

int pe_re_rumble_step(PeReRumble *r, int *small, int *large) {
    int level[2] = {0, 0}, running = 0;
    for (int m = 0; r && m < 2; m++)
        for (int i = 0; i < PE_RE_RUMBLE_REQS; i++) {
            struct PeReRumbleReq *q = &r->req[m][i];
            if (q->frames <= 0) continue;
            running = 1;
            if (q->delay > 0) { q->delay--; continue; }
            const int v = q->strength / 256;
            if (v > level[m]) level[m] = v;
            q->strength += q->step;
            q->frames--;
        }
    if (small) *small = level[0] > 0;
    if (large) *large = level[1];
    return running;
}

void pe_re_rumble_clear(PeReRumble *r) {
    if (r) memset(r, 0, sizeof *r);
}
