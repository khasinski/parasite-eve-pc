/* The sounds, blood and pad shakes of what a battle does to the player (pe_re_feedback.h). RE-Play's
 * own code. */
#include <string.h>

#include "pe_re_feedback.h"

/* ---- shared ---- */

static const PeReCueRules *const k_rules[] = {&pe_re_cue_re2_rules};

static const PeReCueRules *cue_rules(const char *game) {
    for (size_t i = 0; game && i < sizeof k_rules / sizeof *k_rules; i++)
        if (!strcmp(game, k_rules[i]->game)) return k_rules[i];
    return NULL;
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

/* ---- RE2 ----
 * Pad_vib_set0(time, delay): the small motor on for `time` frames; Pad_vib_set1(time, power, delay): the
 * large one; Pad_vib_fade_set(time, from, to, delay): the large one from one power to another. Sounds
 * are Snd_se_enem's, numbered in the enemy's set; the sets here are those the importer reads for each
 * kind (pe_src_re2_enemies.c), the solo ones (a room pairing two kinds plays the second's 16 on).
 * - a zombie (EM10) taking hold: its sound 10, the large motor rising 0 to 250 over 20 frames; each bite:
 *   its sound 3, the large motor 250 for 6 frames and again for 4 after 15, the small one for 10 and
 *   again for 4 after 13; letting go, the large motor 250 for 4 after 10. Killing her as it feeds: its
 *   blood (Esp_call 0x1000).
 * - a licker's (EM22, EM24) tongue: the small motor 3 frames, the large 255 to 50 over 4 after 2 and 140
 *   to 50 over 10 after 2; its leap: its sound 10, the small motor 10 frames, the large 255 to 50 over 22
 *   after 3 and 55 to 40 over 12 after 22; its claw: blood (Esp_call 0x2400), the small motor 5 frames,
 *   the large 200 to 40 over 11 after 3.
 * - Mr. X's swing (EM2A att_w, move 12): his sound 2. The Super Tyrant's dash (EM2B, move 8): its sound 5.
 * - a crow's peck (EM21 Em21_mv_peck_i, move 5): its sound 2 (set 7), the small motor 6 frames, the large
 *   150 for 4 after 1. The adult G's strike (EM28 Em28_mv03): its sound 6 (22 in set 59,
 *   which it shares with its young: theirs come first and its own from 16 on), the small motor 3
 *   frames, the large 200 for 10. G's second form's blow (EM31 Em31_mv02, move 7, the form's only blow of
 *   20): its sound 3 (set 21), the small motor 8 frames, the large 250 for 8 after 4; the third form's arm
 *   and combo (EM33 Arm_atck_ck, Combo_atck_ck): no sound, the same two shakes. G's arm's two swings
 *   (EM37 Em37_mv03, moves 7 and 8): its sound 3 (set 25), the small motor 3 frames, the large 250 for 10.
 *   The moth's body strike (EM3A Bodyatck_ck, move 4): its sound 4 (set 18), the small motor 3 frames, the
 *   large 250 for 8. (tools: the decomp's every Pl_life_down with the sounds and shakes beside it.)
 * - her death (PLAYER.C Pl_die): the small motor 3 frames, the large 200 for 8 and 200 to 0 over 90 after
 *   8.
 * Not here: the player's own core bank sounds (Leon's and Claire's voices and falls) and the rooms'
 * thuds, which aren't hers or this room's. */
#define V0(when, state, lo, hi, blow, time, delay) \
    {state, lo, hi, blow, when, 0, PE_RE_CUE_SHAKE, 0, PE_RE_MOTOR_SMALL, time, 255, 255, delay}
#define V1(when, state, lo, hi, blow, time, power, delay) \
    {state, lo, hi, blow, when, 0, PE_RE_CUE_SHAKE, 0, PE_RE_MOTOR_LARGE, time, power, power, delay}
#define VF(when, state, lo, hi, blow, time, from, to, delay) \
    {state, lo, hi, blow, when, 0, PE_RE_CUE_SHAKE, 0, PE_RE_MOTOR_LARGE, time, from, to, delay}
#define SE(when, state, lo, hi, blow, bank, se) {state, lo, hi, blow, when, 0, PE_RE_CUE_SOUND, bank, se, 0, 0, 0, 0}
#define BLOOD(when, state, lo, hi, blow, bit, up) {state, lo, hi, blow, when, 0, PE_RE_CUE_BLOOD, 0, bit, up, 0, 0, 0}
#define ON PE_RE_CUE_START
#define HIT PE_RE_CUE_HIT
#define HELD PE_RE_PLAYER_HELD
#define STRUCK PE_RE_PLAYER_STRUCK
static const PeReCue k_re2[] = {
    SE(ON, HELD, 0x10, 0x1F, -1, 0, 10),
    VF(ON, HELD, 0x10, 0x1F, -1, 20, 0, 250, 0),
    SE(HIT, HELD, 0x10, 0x1F, -1, 0, 3),
    V1(HIT, HELD, 0x10, 0x1F, -1, 6, 250, 0),
    V0(HIT, HELD, 0x10, 0x1F, -1, 10, 0),
    V1(HIT, HELD, 0x10, 0x1F, -1, 4, 250, 15),
    V0(HIT, HELD, 0x10, 0x1F, -1, 4, 13),
    V1(ON, PE_RE_PLAYER_LET_GO, 0x10, 0x1F, -1, 4, 250, 10),
    BLOOD(ON, PE_RE_PLAYER_DIED_HELD, 0x10, 0x1F, -1, 0x1000, 1500),
    V0(ON, STRUCK, 0x22, 0x22, 7, 3, 0), V0(ON, STRUCK, 0x24, 0x24, 7, 3, 0),
    VF(ON, STRUCK, 0x22, 0x22, 7, 4, 255, 50, 2), VF(ON, STRUCK, 0x24, 0x24, 7, 4, 255, 50, 2),
    VF(ON, STRUCK, 0x22, 0x22, 7, 10, 140, 50, 2), VF(ON, STRUCK, 0x24, 0x24, 7, 10, 140, 50, 2),
    SE(ON, STRUCK, 0x22, 0x22, 32, 8, 10), SE(ON, STRUCK, 0x24, 0x24, 32, 9, 10),
    V0(ON, STRUCK, 0x22, 0x22, 32, 10, 0), V0(ON, STRUCK, 0x24, 0x24, 32, 10, 0),
    VF(ON, STRUCK, 0x22, 0x22, 32, 22, 255, 50, 3), VF(ON, STRUCK, 0x24, 0x24, 32, 22, 255, 50, 3),
    VF(ON, STRUCK, 0x22, 0x22, 32, 12, 55, 40, 22), VF(ON, STRUCK, 0x24, 0x24, 32, 12, 55, 40, 22),
    BLOOD(ON, STRUCK, 0x22, 0x22, 21, 0x2400, 1100), BLOOD(ON, STRUCK, 0x24, 0x24, 15, 0x2400, 1100),
    V0(ON, STRUCK, 0x22, 0x22, 21, 5, 0), V0(ON, STRUCK, 0x24, 0x24, 15, 5, 0),
    VF(ON, STRUCK, 0x22, 0x22, 21, 11, 200, 40, 3), VF(ON, STRUCK, 0x24, 0x24, 15, 11, 200, 40, 3),
    SE(ON, STRUCK, 0x2A, 0x2A, 12, 12, 2),
    SE(ON, STRUCK, 0x2B, 0x2B, 8, 26, 5),
    SE(ON, STRUCK, 0x21, 0x21, 5, 7, 2), V0(ON, STRUCK, 0x21, 0x21, 5, 6, 0), V1(ON, STRUCK, 0x21, 0x21, 5, 4, 150, 1),
    SE(ON, STRUCK, 0x28, 0x28, -1, 59, 22), V0(ON, STRUCK, 0x28, 0x28, -1, 3, 0), V1(ON, STRUCK, 0x28, 0x28, -1, 10, 200, 0),
    SE(ON, STRUCK, 0x31, 0x31, 7, 21, 3), V0(ON, STRUCK, 0x31, 0x31, 7, 8, 0), V1(ON, STRUCK, 0x31, 0x31, 7, 8, 250, 4),
    V0(ON, STRUCK, 0x33, 0x33, -1, 8, 0), V1(ON, STRUCK, 0x33, 0x33, -1, 8, 250, 4),
    SE(ON, STRUCK, 0x37, 0x37, 7, 25, 3), SE(ON, STRUCK, 0x37, 0x37, 8, 25, 3),
    V0(ON, STRUCK, 0x37, 0x37, -1, 3, 0), V1(ON, STRUCK, 0x37, 0x37, -1, 10, 250, 0),
    SE(ON, STRUCK, 0x3A, 0x3A, 4, 18, 4), V0(ON, STRUCK, 0x3A, 0x3A, 4, 3, 0), V1(ON, STRUCK, 0x3A, 0x3A, 4, 8, 250, 0),
    V0(ON, PE_RE_PLAYER_DIED, 0, 0xFF, -1, 3, 0),
    V1(ON, PE_RE_PLAYER_DIED, 0, 0xFF, -1, 8, 200, 0),
    VF(ON, PE_RE_PLAYER_DIED, 0, 0xFF, -1, 90, 200, 0, 8),
};
#undef STRUCK
#undef HELD
#undef HIT
#undef ON
#undef BLOOD
#undef SE
#undef VF
#undef V1
#undef V0

const PeReCueRules pe_re_cue_re2_rules = {"re2", k_re2, sizeof k_re2 / sizeof *k_re2};
