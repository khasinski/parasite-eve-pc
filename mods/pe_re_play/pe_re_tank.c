#include "pe_re_tank.h"

#include <stdlib.h>
#include <string.h>

/* RE2's numbers (behaviour, read from how its player moves; RE-Play's own code). Turns a frame by move
 * and life class: standing 80/48/32, walking 40/32/16, running 56/48/24, stepping back 40/16/16. The pad
 * turns by them as listed. Its stick counts past 48 of 128 sideways and past 80 up or down, in steps of
 * 8, each step a scale, and divides by 100 standing, 90 walking or stepping back, 80 running; the pad's
 * buttons are the stick pushed all the way, divided by the same 105, so as listed. Caution below 101 of
 * 200 life or while poisoned, danger below 21. RE2's step back is its own animation's; Aya has none, so
 * a share of her walk stands in for it (RE-Play's own number, to check on a disc). */
static const unsigned char k_re2_stick_scale[] = {0, 16, 31, 45, 58, 72, 82, 90, 94, 98, 105};

static const PeReTankRule k_re2 = {
    .game = "re2",
    .turn = {{80, 48, 32}, {40, 32, 16}, {56, 48, 24}, {40, 16, 16}},
    .stick_div = {100, 90, 80, 90},
    .button_div = 105,
    .button_scale = 105,
    .walk_dead = 80,
    .turn_dead = 48,
    .stick_step = 8,
    .stick_scale = k_re2_stick_scale,
    .stick_steps = (int)(sizeof k_re2_stick_scale / sizeof *k_re2_stick_scale),
    .life_full = 200,
    .life_caution = 101,
    .life_danger = 21,
    .back_share = 0.6,
};

const PeReTankRule *pe_re_tank_rule(const char *game) {
    static const PeReTankRule *const k_rules[] = {&k_re2};
    for (size_t i = 0; game && i < sizeof k_rules / sizeof *k_rules; i++)
        if (!strcmp(k_rules[i]->game, game)) return k_rules[i];
    return NULL;
}

int pe_re_tank_life_class(const PeReTankRule *r, int life, int life_max, int poisoned) {
    if (!r) return PE_RE_TANK_FINE;
    int cls = poisoned ? PE_RE_TANK_CAUTION : PE_RE_TANK_FINE;
    if (life_max <= 0) return cls;
    /* The host's life as the game's: the same share of its full life. */
    const long long scaled = (long long)life * r->life_full / life_max;
    if (scaled < r->life_caution) cls = PE_RE_TANK_CAUTION;
    if (scaled < r->life_danger) cls = PE_RE_TANK_DANGER;
    return cls;
}

/* How far the stick is pushed sideways, as the game's stick step: -1 when it doesn't count. */
static int stick_step(const PeReTankRule *r, int offset) {
    const int o = abs(offset);
    if (o <= r->turn_dead) return -1;
    if (o >= 127) return r->stick_steps - 1;          /* pushed all the way */
    int step = (o - r->turn_dead) / r->stick_step;
    if (step > r->stick_steps - 2) step = r->stick_steps - 2;
    return step;
}

PeReTankStep pe_re_tank_step(const PeReTankRule *r, const PeReTankInput *in) {
    PeReTankStep out = {PE_RE_TANK_STAND, 0, PE_RE_TANK_FINE};
    if (!r || !in) return out;
    out.life_class = pe_re_tank_life_class(r, in->life, in->life_max, in->poisoned);
    const int up = in->up || in->stick_y < -r->walk_dead;
    const int down = in->down || in->stick_y > r->walk_dead;
    if (up) out.move = in->running ? PE_RE_TANK_RUN : PE_RE_TANK_WALK;   /* up first, as in the game */
    else if (down) out.move = PE_RE_TANK_BACK;
    const int rate = r->turn[out.move][out.life_class];
    const int buttons = (in->right ? 1 : 0) - (in->left ? 1 : 0);
    if (in->left || in->right) {
        /* A button held: the pad's own turn, whatever the stick says (the game reads buttons first). */
        out.turn = buttons * (rate * r->button_scale / r->button_div);
    } else {
        const int step = stick_step(r, in->stick_x);
        if (step >= 0) {
            const int amount = rate * r->stick_scale[step] / r->stick_div[out.move];
            out.turn = in->stick_x > 0 ? amount : -amount;
        }
    }
    return out;
}
