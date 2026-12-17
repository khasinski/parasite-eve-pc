/* The player's own clips in a battle (pe_re_reaction.h). RE-Play's own code. */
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

int pe_re_player_reaction(const char *game, const PeRePlayerState *st, const PeReReactFoe *foe, unsigned player,
                          PeReClipLength length, void *ctx, PeRePlayerClip *out) {
    const PeReReactRules *rules = pe_re_react_rules(game);
    const int kind = foe ? foe->kind : -1;
    const unsigned type = foe ? foe->type : 0, model = foe && foe->model ? foe->model : kind < 0 ? 0u : (unsigned)kind;
    if (!rules || !st || !out || !length || st->state == PE_RE_PLAYER_FREE) return 0;
    const PeReReactRule *r = NULL;
    for (size_t i = 0; i < rules->rules && !r; i++) {
        const PeReReactRule *c = &rules->rule[i];
        if (c->state != st->state || (type & c->type_mask) != c->type_is) continue;
        const int any = c->lo == 0 && c->hi == 0xFF;
        if (any || (kind >= c->lo && kind <= c->hi)) r = c;
    }
    if (!r) return 0;
    const uint8_t *moves = r->move[st->behind ? 1 : 0];
    memset(out, 0, sizeof *out);
    if (rules->asset(r->bank, model, player, out->asset, sizeof out->asset)) return 0;
    unsigned f = st->frames, n = 0;
    int len = 0;
    for (; n < 3 && moves[n] != PE_RE_REACT_NONE; n++) {
        len = length(ctx, out->asset, moves[n]);
        if (len <= 0) return 0;            /* not imported: show nothing rather than half of it */
        if (f < (unsigned)len) {
            out->move = moves[n], out->frame = f;
            out->loop = r->end == PE_RE_REACT_END_LOOP && (n == 2 || moves[n + 1] == PE_RE_REACT_NONE);
            return 1;
        }
        f -= (unsigned)len;
    }
    if (!n || r->end == PE_RE_REACT_END_NONE) return 0;
    out->move = moves[n - 1];
    out->loop = r->end == PE_RE_REACT_END_LOOP;
    out->frame = out->loop ? f % (unsigned)len : (unsigned)len - 1;
    return 1;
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
 * Killed any other way, her own death: move 2 of her own moves (PLAYER.C Pl_die), lying still at its
 * end. Not followed: the pauses RE2 puts between the repeats of 14 and 16, and the holds and kills of
 * the enemies that only knock her down or throw her (dogs, lickers, Mr. X, G), which the battle doesn't
 * hold her for. */
#define N PE_RE_REACT_NONE
static const PeReReactRule k_re2[] = {
    {PE_RE_PLAYER_HELD, 0x10, 0x1F, 1, 0, PE_RE_REACT_FOE_SUB1, {{0, 1, N}, {3, 4, N}}, PE_RE_REACT_END_LOOP},
    {PE_RE_PLAYER_HELD, 0x10, 0x1F, 1, 1, PE_RE_REACT_FOE_SUB1, {{6, 7, N}, {10, 11, N}}, PE_RE_REACT_END_LOOP},
    {PE_RE_PLAYER_LET_GO, 0x10, 0x1F, 1, 0, PE_RE_REACT_FOE_SUB1, {{2, N, N}, {5, N, N}}, PE_RE_REACT_END_NONE},
    {PE_RE_PLAYER_LET_GO, 0x10, 0x1F, 1, 1, PE_RE_REACT_FOE_SUB1, {{8, N, N}, {12, N, N}}, PE_RE_REACT_END_NONE},
    {PE_RE_PLAYER_DIED_HELD, 0x10, 0x1F, 0, 0, PE_RE_REACT_FOE_SUB1, {{13, 14, N}, {15, 16, N}}, PE_RE_REACT_END_LOOP},
    {PE_RE_PLAYER_HELD, 0x29, 0x29, 0, 0, PE_RE_REACT_FOE_SUB1, {{0, 1, N}, {0, 1, N}}, PE_RE_REACT_END_LOOP},
    {PE_RE_PLAYER_HELD, 0x2E, 0x2E, 0, 0, PE_RE_REACT_FOE_SUB1, {{0, 1, N}, {0, 1, N}}, PE_RE_REACT_END_LOOP},
    {PE_RE_PLAYER_HELD, 0x39, 0x39, 0, 0, PE_RE_REACT_FOE_SUB1, {{0, 1, N}, {0, 1, N}}, PE_RE_REACT_END_LOOP},
    {PE_RE_PLAYER_LET_GO, 0x2E, 0x2E, 0, 0, PE_RE_REACT_FOE_SUB1, {{4, N, N}, {4, N, N}}, PE_RE_REACT_END_NONE},
    {PE_RE_PLAYER_LET_GO, 0x39, 0x39, 0, 0, PE_RE_REACT_FOE_SUB1, {{4, N, N}, {4, N, N}}, PE_RE_REACT_END_NONE},
    {PE_RE_PLAYER_DIED_HELD, 0x2E, 0x2E, 0, 0, PE_RE_REACT_FOE_SUB1, {{2, N, N}, {2, N, N}}, PE_RE_REACT_END_HOLD},
    {PE_RE_PLAYER_DIED_HELD, 0x39, 0x39, 0, 0, PE_RE_REACT_FOE_SUB1, {{2, N, N}, {2, N, N}}, PE_RE_REACT_END_HOLD},
    {PE_RE_PLAYER_DIED_HELD, 0x00, 0xFF, 0, 0, PE_RE_REACT_PLAYER_OWN, {{2, N, N}, {2, N, N}}, PE_RE_REACT_END_HOLD},
    {PE_RE_PLAYER_DIED, 0x00, 0xFF, 0, 0, PE_RE_REACT_PLAYER_OWN, {{2, N, N}, {2, N, N}}, PE_RE_REACT_END_HOLD},
};
#undef N

static int re2_asset(int bank, unsigned model, unsigned player, char *out, size_t size) {
    int n;
    if (bank == PE_RE_REACT_FOE_SUB1) {
        if (model < 0x10 || model > 0xFF) return -1;
        n = snprintf(out, size, "re2:enemy/em%02x/sub1", model);
    } else {
        n = snprintf(out, size, "re2:player/%s/moves", player == 12 ? "hunk" : player ? "claire" : "leon");
    }
    return n >= 0 && (size_t)n < size ? 0 : -1;
}

const PeReReactRules pe_re_react_re2_rules = {"re2", k_re2, sizeof k_re2 / sizeof *k_re2, re2_asset};
