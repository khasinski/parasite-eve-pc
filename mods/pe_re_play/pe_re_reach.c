#include "pe_re_reach.h"

#include <string.h>

#include "pe_re_scd.h"
#include "pe_re_game_pack.h"

const PeReReachRules *pe_re_reach_rules(const char *game) {
    const PeReGamePack *pack = pe_re_game_pack(game);
    return pack ? pack->reaches : NULL;
}

const PeReWallArmRule *pe_re_wall_arm(const PeReReachRules *r, unsigned kind) {
    for (int i = 0; r && i < r->arms; i++)
        if (r->arm[i].kind == kind) return &r->arm[i];
    return NULL;
}

const PeReBreakInRule *pe_re_break_in(const PeReReachRules *r, unsigned kind, unsigned type) {
    for (int i = 0; r && i < r->break_ins; i++) {
        const PeReBreakInRule *b = &r->break_in[i];
        if (kind >= b->kind_lo && kind <= b->kind_hi && (type & b->type_mask) == b->type) return b;
    }
    return NULL;
}

const PeReWindowReachRule *pe_re_window_reach(const PeReReachRules *r, unsigned kind) {
    for (int i = 0; r && i < r->windows; i++)
        if (kind >= r->window[i].kind_lo && kind <= r->window[i].kind_hi) return &r->window[i];
    return NULL;
}

const PeReFlyInRule *pe_re_fly_in(const PeReReachRules *r, unsigned kind) {
    for (int i = 0; r && i < r->fly_ins; i++)
        if (r->fly_in[i].kind == kind) return &r->fly_in[i];
    return NULL;
}
