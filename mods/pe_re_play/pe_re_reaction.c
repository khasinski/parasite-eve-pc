/* The player's own clips in a battle (pe_re_reaction.h). RE-Play's own code. */
#include <stddef.h>
#include <stdio.h>
#include <string.h>

#include "pe_re_reaction.h"

/* ---- shared ---- */

static const PeReReactRules *const k_rules[] = {&pe_re_react_re2_rules};

const PeReReactRules *pe_re_react_rules(const char *game) {
    for (size_t i = 0; game && i < sizeof k_rules / sizeof *k_rules; i++)
        if (!strcmp(game, k_rules[i]->game)) return k_rules[i];
    return NULL;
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

/* ---- RE2 ----
 * An enemy that takes hold of the player hands her its second sub move set and she plays it as its
 * routine for her says (its PLDAMEGE and PLDIE); a zombie that borrows another model's move sets
 * (Model_type 0x80) hands her the borrowed one:
 * - a zombie (EM10, kinds 0x10 to 0x1F) standing: from the front moves 0 (taken), 1 (the struggle,
 *   until it lets go) and 2 (pushed off); from behind 3, 4 and 5. Lying (its type word's bit 1, the
 *   crawling grab, Em10_pldm02): 6, 7 and 8 from the front, 10, 11 and 12 from behind. Killed while
 *   it holds her, standing or lying: 13 then 14 over and over (15 and 16 from behind).
 * - the roaches (EM29, 0x29), clinging to her: 0 then 1 over and over until the last lets go, with no
 *   clip of their own for that; killed by them, her own death (they set her own death routine).
 * - the plants (EM2E, 0x2E and 0x39), their catch: 0 (pulled in) then 1 (held, squeezed), pushed off
 *   with 4; killed while caught, 2, lying still at its end (Em2e_Pl_die20).
 * Struck by a blow she lives through (Pl_damage, Routine_1 from the enemy: 0 or 1 a stagger, 2 or 3 a
 * push to the side, 4 knocked back, 5 knocked forward; or the enemy's own routine on its second sub set):
 * - a stagger, her own move 5 (pl_dm00): a small spider (EM26), a licker's tongue (move 7), Mr. X's swing
 *   (move 12, Em2a_att_w) and the Super Tyrant's single swings (moves 2 and 9, Pl_dm_set).
 * - pushed to the side, her own move 3 from the front, 4 from behind (pl_dm01): dogs (EM20), a licker's
 *   leap (move 32), the spiders (EM25) and moths (EM3A), and G's second to last forms and its arm (EM31,
 *   EM33, EM34, EM36, EM37: dir + 2).
 * - Mr. X's punches and swings (moves 6, 7, 3 and 2, Pl_dm_set: Em2a_pl_dm and pl_dm_b on his sub set):
 *   from the front his 2 then 3 at twice the speed and she is up; from behind 4, then 1 at twice the
 *   speed, then her own 6 (getting up).
 * - the Super Tyrant's two-handed blow and its dash (moves 4 and 8, Pl_dm_set_push: Em2b_pl_dm_f and
 *   pl_dm_b): from the front its 3 then 4 at twice the speed; from behind 6, then 2 at twice the speed,
 *   then her own 6.
 * - G's first form (EM30, Routine_1 4 + Cdir_ck on its sub set): from the front knocked back (pl_dm02):
 *   2, 3, lying in 4, 1 getting up, her own 6; from behind knocked forward (pl_dm03): 5, lying in 4, 1,
 *   her own 6. She lies (Timer0) 30 frames, 60 below 150 of her 200, 50 more below 70, 50 more below 30,
 *   100 more at 0; each frame she presses one of Gacha_ch's keys takes 5 off it (3 knocked forward).
 * Killed by a dog's bite from the front, the dog's 0 (Em20's kill), lying still at its end.
 * The bosses' and G's own kills (each enemy's routine that the player runs once it has killed her, its
 * PLDIE or its damage routine with her life gone), the same from either side and lying still at the end:
 * - the alligator (EM23): its lunge (move 4, Em23_Chit and Em23_Pl_die) holds her on the first frame of her
 *   own move 2 for 14 frames, until its jaws close (its move 4's frame 13), then its 1; walking into its
 *   body (Player_stumble_ck, any other way it kills her) its 0 from frame 3 (Em23_Pl_stumble).
 * - Mr. X's swing at a weakened Aya (move 2, att_c; its grab, Em2a_pl_dm_c): his 3 to frame 5, then at
 *   half the speed to frame 26 (RE2 moves it on every other frame from 6), his 0 from frame 16 to its end
 *   and still 36 frames more, then his 5 to frame 12.
 * - the Super Tyrant's held blow (move 9 with its hold, att_t2, and the two-handed blow, 4, which this
 *   port's battle finishes her with; Em2b_pl_die): its 0 to frame 108.
 * - G's first form's catch (EM30 Em30_mv04, move 6): its 7 (Em30_pldie00). The second form's grab (EM31
 *   Em31_mv04, move 5, with her life below 21): its 0 (Em31_pldie00). The third form, any blow that leaves
 *   her below 0 (EM33 Mv_kill_ck, Em33_Mv_critical10): its 6 (Pldie_Em133). The fourth form's bite (EM34
 *   Em34_mv0f, move 27): its 1 then 2 (Em34_pldie01); its claws (moves 3 and 4, Em34_mv02): its 0
 *   (Em34_pldie00). The last form, its catch (EM36 Em36_mv04): its 0 (Em36_pldie00).
 * Struck and living through it, on the enemy's own routine for her (its PLDAMEGE):
 * - the alligator's bite (Em23_Bite, Pl_bite_dm): from the front the room's own player moves 0x12 while
 *   RE2 blends into it (4 frames) then 0x13 at twice the speed; from behind 0x14, then 0x11 at twice the
 *   speed, then her own 6 (EM23's Em2a_pl_dm_f and pl_dm_b, on the room's moves, not its own set).
 * - the adult G's strike (EM28 Em28_pldm00): its 0.
 * - G's fourth form's bite (move 27, Em34_pldm00): its 1, 2, then her own 6.
 * Held by crows (EM21 Em21_pldm00, clinging to her): 0 then 1 over and over; let go, 2; killed while they
 * hold her, her own death (they set her own death routine).
 * Mr. X's punches from the front play his 2 only while RE2 blends into it (4 frames, Hokan_flg 3).
 * Killed any other way, her own death: move 2 of her own moves (PLAYER.C Pl_die), lying still at its
 * end. Not followed: the pauses RE2 puts between the repeats of 14 and 16; the slides RE2 gives a
 * knocked player (Spd_x) and hitting a wall on the way (a sub move of its own), so she falls where she
 * stands; the side of the adult G's strike (RE2 plays 1 when G stands on her other side, which the battle
 * doesn't tell: 0 from either); G's second form holding her up before it lets go or kills her (it lasts as
 * long as its own move 5 shows her held); the enemies' kills starting their clips in step with the enemy's
 * own frame (G's third form, Move_cnt - 1). A licker's claw strikes her with no clip of her own
 * (Em22_mv0b only takes life). */
#define N PE_RE_REACT_NONE
#define S(m) {m, 0}
#define O(m) {m, PE_RE_STEP_OWN}
#define L(m) {m, PE_RE_STEP_LIE}
#define F(m) {m, PE_RE_STEP_FAST}
#define E {N, 0}
#define RG(m, fl, a, b, p) {m, fl, a, b, p}   /* frames a..b-1 (b 0: to its end), then held p frames */
#define R(m) {m, PE_RE_STEP_ROOM}
#define RF(m) {m, PE_RE_STEP_ROOM | PE_RE_STEP_FAST}
/* killed by `kind`'s blow: the same steps from either side, its last frame held */
#define KILL(kind, blow, ...) {PE_RE_PLAYER_DIED, kind, kind, 0, 0, blow, SUB1, {{__VA_ARGS__}, {__VA_ARGS__}}, \
                               PE_RE_REACT_END_HOLD, {0, 0}}
#define ANY PE_RE_REACT_ANY_BLOW
#define SUB1 PE_RE_REACT_FOE_SUB1
#define OWN PE_RE_REACT_PLAYER_OWN
#define STAGGER(lo, hi, blow) {PE_RE_PLAYER_STRUCK, lo, hi, 0, 0, blow, OWN, {{S(5), E}, {S(5), E}}, PE_RE_REACT_END_NONE, {0, 0}}
#define PUSH(lo, hi, blow) {PE_RE_PLAYER_STRUCK, lo, hi, 0, 0, blow, OWN, {{S(3), E}, {S(4), E}}, PE_RE_REACT_END_NONE, {0, 0}}
#define MR_X(blow) {PE_RE_PLAYER_STRUCK, 0x2A, 0x2A, 0, 0, blow, SUB1, {{RG(2, 0, 0, 4, 0), F(3), E}, {S(4), F(1), O(6), E}}, \
                    PE_RE_REACT_END_NONE, {0, 0}}
#define TYRANT(blow) {PE_RE_PLAYER_STRUCK, 0x2B, 0x2B, 0, 0, blow, SUB1, {{S(3), F(4), E}, {S(6), F(2), O(6), E}}, \
                      PE_RE_REACT_END_NONE, {0, 0}}
static const PeReReactRule k_re2[] = {
    {PE_RE_PLAYER_HELD, 0x10, 0x1F, 1, 0, ANY, SUB1, {{S(0), S(1), E}, {S(3), S(4), E}}, PE_RE_REACT_END_LOOP, {0, 0}},
    {PE_RE_PLAYER_HELD, 0x10, 0x1F, 1, 1, ANY, SUB1, {{S(6), S(7), E}, {S(10), S(11), E}}, PE_RE_REACT_END_LOOP, {0, 0}},
    {PE_RE_PLAYER_LET_GO, 0x10, 0x1F, 1, 0, ANY, SUB1, {{S(2), E}, {S(5), E}}, PE_RE_REACT_END_NONE, {0, 0}},
    {PE_RE_PLAYER_LET_GO, 0x10, 0x1F, 1, 1, ANY, SUB1, {{S(8), E}, {S(12), E}}, PE_RE_REACT_END_NONE, {0, 0}},
    {PE_RE_PLAYER_DIED_HELD, 0x10, 0x1F, 0, 0, ANY, SUB1, {{S(13), S(14), E}, {S(15), S(16), E}}, PE_RE_REACT_END_LOOP, {0, 0}},
    {PE_RE_PLAYER_HELD, 0x29, 0x29, 0, 0, ANY, SUB1, {{S(0), S(1), E}, {S(0), S(1), E}}, PE_RE_REACT_END_LOOP, {0, 0}},
    {PE_RE_PLAYER_HELD, 0x2E, 0x2E, 0, 0, ANY, SUB1, {{S(0), S(1), E}, {S(0), S(1), E}}, PE_RE_REACT_END_LOOP, {0, 0}},
    {PE_RE_PLAYER_HELD, 0x39, 0x39, 0, 0, ANY, SUB1, {{S(0), S(1), E}, {S(0), S(1), E}}, PE_RE_REACT_END_LOOP, {0, 0}},
    {PE_RE_PLAYER_LET_GO, 0x2E, 0x2E, 0, 0, ANY, SUB1, {{S(4), E}, {S(4), E}}, PE_RE_REACT_END_NONE, {0, 0}},
    {PE_RE_PLAYER_LET_GO, 0x39, 0x39, 0, 0, ANY, SUB1, {{S(4), E}, {S(4), E}}, PE_RE_REACT_END_NONE, {0, 0}},
    {PE_RE_PLAYER_DIED_HELD, 0x2E, 0x2E, 0, 0, ANY, SUB1, {{S(2), E}, {S(2), E}}, PE_RE_REACT_END_HOLD, {0, 0}},
    {PE_RE_PLAYER_DIED_HELD, 0x39, 0x39, 0, 0, ANY, SUB1, {{S(2), E}, {S(2), E}}, PE_RE_REACT_END_HOLD, {0, 0}},
    {PE_RE_PLAYER_DIED_HELD, 0x00, 0xFF, 0, 0, ANY, OWN, {{S(2), E}, {S(2), E}}, PE_RE_REACT_END_HOLD, {0, 0}},
    {PE_RE_PLAYER_HELD, 0x21, 0x21, 0, 0, ANY, SUB1, {{S(0), S(1), E}, {S(0), S(1), E}}, PE_RE_REACT_END_LOOP, {0, 0}},
    {PE_RE_PLAYER_LET_GO, 0x21, 0x21, 0, 0, ANY, SUB1, {{S(2), E}, {S(2), E}}, PE_RE_REACT_END_NONE, {0, 0}},
    {PE_RE_PLAYER_DIED, 0x20, 0x20, 0, 0, ANY, SUB1, {{S(0), E}, {O(2), E}}, PE_RE_REACT_END_HOLD, {0, 0}},
    KILL(0x23, 4, RG(2, PE_RE_STEP_OWN, 0, 1, 13), S(1), E),
    KILL(0x23, ANY, RG(0, 0, 3, 0, 0), E),
    KILL(0x2A, 2, RG(3, 0, 0, 6, 0), RG(3, PE_RE_STEP_SLOW, 6, 27, 0), RG(0, 0, 16, 0, 36), RG(5, 0, 0, 13, 0), E),
    KILL(0x2B, 4, RG(0, 0, 0, 109, 0), E), KILL(0x2B, 9, RG(0, 0, 0, 109, 0), E),
    KILL(0x30, 6, S(7), E),
    KILL(0x31, 5, S(0), E),
    KILL(0x33, ANY, S(6), E),
    KILL(0x34, 27, S(1), S(2), E), KILL(0x34, 3, S(0), E), KILL(0x34, 4, S(0), E),
    KILL(0x36, ANY, S(0), E),
    {PE_RE_PLAYER_DIED, 0x00, 0xFF, 0, 0, ANY, OWN, {{S(2), E}, {S(2), E}}, PE_RE_REACT_END_HOLD, {0, 0}},
    {PE_RE_PLAYER_STRUCK, 0x23, 0x23, 0, 0, ANY, SUB1, {{RG(0x12, PE_RE_STEP_ROOM, 0, 4, 0), RF(0x13), E},
                                                        {R(0x14), RF(0x11), O(6), E}}, PE_RE_REACT_END_NONE, {0, 0}},
    {PE_RE_PLAYER_STRUCK, 0x28, 0x28, 0, 0, ANY, SUB1, {{S(0), E}, {S(0), E}}, PE_RE_REACT_END_NONE, {0, 0}},
    {PE_RE_PLAYER_STRUCK, 0x34, 0x34, 0, 0, 27, SUB1, {{S(1), S(2), O(6), E}, {S(1), S(2), O(6), E}},
     PE_RE_REACT_END_NONE, {0, 0}},
    STAGGER(0x26, 0x26, ANY),
    STAGGER(0x22, 0x22, 7), STAGGER(0x24, 0x24, 7),
    PUSH(0x22, 0x22, 32), PUSH(0x24, 0x24, 32),
    PUSH(0x20, 0x20, ANY), PUSH(0x25, 0x25, ANY), PUSH(0x3A, 0x3A, ANY),
    PUSH(0x31, 0x31, ANY), PUSH(0x33, 0x34, ANY), PUSH(0x36, 0x37, ANY),
    STAGGER(0x2A, 0x2A, 12), MR_X(6), MR_X(7), MR_X(3), MR_X(2),
    STAGGER(0x2B, 0x2B, 2), STAGGER(0x2B, 0x2B, 9), TYRANT(4), TYRANT(8),
    {PE_RE_PLAYER_STRUCK, 0x30, 0x30, 0, 0, ANY, SUB1, {{S(2), S(3), L(4), S(1), O(6), E}, {S(5), L(4), S(1), O(6), E}},
     PE_RE_REACT_END_NONE, {5, 3}},
};
#undef MR_X
#undef KILL
#undef RF
#undef R
#undef RG
#undef TYRANT
#undef STAGGER
#undef PUSH
#undef OWN
#undef SUB1
#undef ANY
#undef E
#undef F
#undef L
#undef O
#undef S
#undef N

/* The importer files a player's moves under its PLD's own number ("player/pl00/moves"): only the models
 * have the people's names ("player/leon"). */
int pe_re2_player_moves(unsigned player, char *out, size_t size) {
    const int n = snprintf(out, size, "re2:player/pl%02x/moves", player == 12 ? 0x0Cu : player ? 1u : 0u);
    return n >= 0 && (size_t)n < size ? 0 : -1;
}

static int re2_asset(int bank, unsigned model, unsigned player, char *out, size_t size) {
    int n;
    if (bank == PE_RE_REACT_FOE_SUB1) {
        if (model < 0x10 || model > 0xFF) return -1;
        n = snprintf(out, size, "re2:enemy/em%02x/sub1", model);
    } else {
        return pe_re2_player_moves(player, out, size);
    }
    return n >= 0 && (size_t)n < size ? 0 : -1;
}

/* PLAYER.C pl_dm02 and pl_dm03: Timer0 for her life of 200 */
static int re2_down_time(int life) {
    const int l = life * 200 / 1000;
    int t = l < 150 ? 60 : 30;
    if (l < 70) t += 50;
    if (l < 30) t += 50;
    if (l <= 0) t += 100;
    return t;
}

const PeReReactRules pe_re_react_re2_rules = {"re2", k_re2, sizeof k_re2 / sizeof *k_re2, re2_asset, re2_down_time};
