#include "pe_re_tank.h"
#include "pe_re_game_pack.h"

#include <stdlib.h>
#include <string.h>

const PeReTankRule *pe_re_tank_rule(const char *game) {
    const PeReGamePack *pack = pe_re_game_pack(game);
    return pack ? pack->tank : NULL;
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
