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

int pe_re_player_reaction(const char *game, const PeRePlayerState *st, int kind, unsigned player,
                          PeReClipLength length, void *ctx, PeRePlayerClip *out) {
    const PeReReactRules *rules = pe_re_react_rules(game);
    if (!rules || !st || !out || !length || st->state == PE_RE_PLAYER_FREE) return 0;
    const PeReReactRule *r = NULL;
    for (size_t i = 0; i < rules->rules && !r; i++) {
        const PeReReactRule *c = &rules->rule[i];
        if (c->state != st->state) continue;
        const int any = c->lo == 0 && c->hi == 0xFF;
        if (any || (kind >= c->lo && kind <= c->hi)) r = c;
    }
    if (!r) return 0;
    const int side = st->behind ? 1 : 0;
    memset(out, 0, sizeof *out);
    if (rules->asset(r->bank, kind < 0 ? 0u : (unsigned)kind, player, out->asset, sizeof out->asset)) return 0;
    const int first = length(ctx, out->asset, r->first[side]);
    if (first <= 0) return 0;
    if (st->frames < (unsigned)first) {
        out->move = r->first[side], out->frame = st->frames;
        return 1;
    }
    if (r->then[side] != PE_RE_REACT_NONE) {
        const int then = length(ctx, out->asset, r->then[side]);
        if (then > 0) {
            const unsigned f = st->frames - (unsigned)first;
            out->move = r->then[side];
            out->loop = r->loop_then;
            out->frame = r->loop_then ? f % (unsigned)then : f < (unsigned)then ? f : (unsigned)then - 1;
            return 1;
        }
    }
    if (!r->hold_end) return 0;
    out->move = r->first[side], out->frame = (unsigned)first - 1;
    return 1;
}

/* ---- RE2 ----
 * A zombie that takes hold of the player hands her its second sub move set (EM10's grab) and she plays
 * it as its routine for her says: from the front moves 0 (taken), 1 (the struggle, until it lets go)
 * and 2 (pushed off); from behind 3, 4 and 5. Killed while held: 13 then 14 from the front, 15 then 16
 * from behind, the second over and over. Killed any other way, her own death: move 2 of her own moves
 * (PLAYER.C Pl_die), lying still at its end. Not followed: a crawling zombie's hold (moves 6 to 12,
 * the battle doesn't tell a crawler apart), the pauses RE2 puts between the repeats of 14 and 16, and
 * the other enemies' holds and kills (dogs, lickers, Mr. X, G), which use their own sets. */
static const PeReReactRule k_re2[] = {
    {PE_RE_PLAYER_HELD, 0x10, 0x1F, PE_RE_REACT_FOE_SUB1, {0, 3}, {1, 4}, 1, 0},
    {PE_RE_PLAYER_LET_GO, 0x10, 0x1F, PE_RE_REACT_FOE_SUB1, {2, 5}, {PE_RE_REACT_NONE, PE_RE_REACT_NONE}, 0, 0},
    {PE_RE_PLAYER_DIED_HELD, 0x10, 0x1F, PE_RE_REACT_FOE_SUB1, {13, 15}, {14, 16}, 1, 0},
    {PE_RE_PLAYER_DIED_HELD, 0x00, 0xFF, PE_RE_REACT_PLAYER_OWN, {2, 2}, {PE_RE_REACT_NONE, PE_RE_REACT_NONE}, 0, 1},
    {PE_RE_PLAYER_DIED, 0x00, 0xFF, PE_RE_REACT_PLAYER_OWN, {2, 2}, {PE_RE_REACT_NONE, PE_RE_REACT_NONE}, 0, 1},
};

static int re2_asset(int bank, unsigned kind, unsigned player, char *out, size_t size) {
    int n;
    if (bank == PE_RE_REACT_FOE_SUB1) {
        if (kind < 0x10 || kind > 0xFF) return -1;
        n = snprintf(out, size, "re2:enemy/em%02x/sub1", kind);
    } else {
        n = snprintf(out, size, "re2:player/%s/moves", player == 12 ? "hunk" : player ? "claire" : "leon");
    }
    return n >= 0 && (size_t)n < size ? 0 : -1;
}

const PeReReactRules pe_re_react_re2_rules = {"re2", k_re2, sizeof k_re2 / sizeof *k_re2, re2_asset};
