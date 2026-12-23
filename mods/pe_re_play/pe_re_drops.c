/* RE-Play's rare ammo drop. See pe_re_drops.h. */
#include "pe_re_drops.h"
#include "pe_re_game_pack.h"
#include "pe_re_tuning.h"

#include <stddef.h>

uint32_t pe_re_drop_rand(uint32_t *state) {
    uint32_t x = *state ? *state : 0x9E3779B9u;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    return *state = x;
}

int pe_re_drop_roll(const PeReDropRules *rules, unsigned one_in, uint32_t *rng, PeReDropCarried carried,
                    void *user, PeReDrop *out) {
    if (!rules || !rules->entries || !rules->count || !one_in || !rng || !out) return 0;
    if (pe_re_drop_rand(rng) % one_in) return 0;
    unsigned total = 0;
    for (unsigned i = 0; i < rules->count; i++)
        if (rules->entries[i].weight && (!carried || carried(rules->entries[i].item, user)))
            total += rules->entries[i].weight;
    if (!total) return 0;
    unsigned pick = pe_re_drop_rand(rng) % total;
    for (unsigned i = 0; i < rules->count; i++) {
        const PeReDropEntry *e = &rules->entries[i];
        if (!e->weight || (carried && !carried(e->item, user))) continue;
        if (pick >= e->weight) { pick -= e->weight; continue; }
        const unsigned lo = e->rounds_min ? e->rounds_min : 1;
        const unsigned hi = e->rounds_max > lo ? e->rounds_max : lo;
        out->item = e->item;
        out->rounds = (uint8_t)(lo + pe_re_drop_rand(rng) % (hi - lo + 1));
        return 1;
    }
    return 0;
}

int pe_re_drop_roll_game(const char *game, uint32_t *rng, PeReDropCarried carried, void *user, PeReDrop *out) {
    const PeReGamePack *pack = game ? pe_re_game_pack(game) : NULL;
    const PeReCombatTuning *t = game ? pe_re_tuning_active(game) : NULL;
    if (!pack || !pack->drops || !t) return 0;
    return pe_re_drop_roll(pack->drops, t->drop_one_in, rng, carried, user, out);
}
