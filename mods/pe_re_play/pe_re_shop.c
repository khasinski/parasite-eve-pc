/* RE-Play's BP shop. See pe_re_shop.h. */
#include "pe_re_shop.h"
#include "pe_re_game_pack.h"
#include "pe_re_tuning.h"

#include <stddef.h>

static const PeReCombatTuning *active(const char *game) { return game ? pe_re_tuning_active(game) : NULL; }

int pe_re_shop_price(const char *game, int buy) {
    const PeReCombatTuning *t = active(game);
    if (!t) return 0;
    switch (buy) {
    case PE_RE_BUY_GUN_ATTACK: return t->bp_gun_attack;
    case PE_RE_BUY_MELEE_ATTACK: return t->bp_melee_attack;
    case PE_RE_BUY_CAPACITY: return t->bp_capacity;
    case PE_RE_BUY_OTHER: return t->bp_other;
    default: return 0;
    }
}

int pe_re_shop_open(const char *game) {
    for (int buy = 0; buy < PE_RE_BUY_KINDS; buy++)
        if (pe_re_shop_price(game, buy) > 0) return 1;
    return 0;
}

int pe_re_shop_bag_ok(const char *game, int slots_after) {
    const PeReCombatTuning *t = active(game);
    if (!t || !t->bp_capacity) return 0;
    return !t->bag_cap || slots_after <= t->bag_cap;
}

int pe_re_kill_points(const char *game, int kind) {
    const PeReGamePack *pack = game ? pe_re_game_pack(game) : NULL;
    if (!pack || !pack->kill_points || kind < 0 || !pe_re_shop_open(game)) return 0;
    const int bp = pack->kill_points(kind);
    return bp > 0 ? bp : 0;
}
