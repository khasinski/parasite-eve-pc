#include "pe_re_reach.h"

#include <string.h>

#include "pe_re_scd.h"

/* RE2. The numbers are as its enemy routines use them; read for behaviour, the code is RE-Play's.
 * - The wall arms, kind 0x2D (EM2D): the model holds both arms, parts 1 to 7 and 8 to 14; type bit 0
 *   picks the right one and the other never shows. Hidden 400 back in the wall for up to 15 frames;
 *   out at its spot with the player under 2500 away and within 0x400 of its facing, or breaking
 *   through on its move 0 under 3000 and within 0x2F8 (pushing 50 a frame for 11 frames). Reaching on
 *   move 1 or 2 for 60 to 91 frames, 0x20 a frame toward her, at most 0x180 off its wall; its hand
 *   (the arm's third part) under 900 from her swings (move 3, 0x30 a frame); under 600 from frame 5 on
 *   it takes hold (move 5) unless another arm let go less than 120 frames ago. The hold lasts 150, each
 *   frame 1 off and 2 more while she presses aim, run, fire or a direction. Then it draws back on move
 *   4, 30 a frame, and is gone. Its sounds are enemy bank 42's: 4 out, 0 or 1 reaching, 5 or 7
 *   holding, 6 drawing back. It takes no life of its own.
 * - Zombies, kinds 0x10 to 0x1F (EM10): type 0x0A comes in on the room's move 0 once Sce_free0 bit 0
 *   is set, held for the scene by type bit 0x4000 until then, and walks after her from the move's end.
 *   With Sce_free0 0xC000 set, one walking into a wall turns 0x20 a frame toward Sce_free0's low 12
 *   bits, then plays room moves 0 or 1 (2 to 5 when 0x4000 picks the further ones, 2 and 3 or 4 and
 *   5), each from a random frame up to 7, for 60 to 187 frames, with Sce_free1 0x4000 set and 0x8000
 *   on its marked frames.
 * - Crows, kind 0x21 (EM21), placed for the scene with type bit 0x4000, the form by type & 0xF: 0
 *   perched on its own move 0 until Sce_free0 bit 0, then awake; 1 rushing once bit 1 is set: its own
 *   move 4, 300 forward and 20 up a frame, turned 0x60 a frame toward (-0x30D4, -0x3234) for 4 frames
 *   and then (-0xF4F, -0x3000) for 61, its sound 1 (enemy bank 7) at each start, then free; 2 out of
 *   sight until bit 2, then shown on move 4 at 300 forward, 10 less each frame, for 7 frames, then
 *   free. Others wake with the player within 1800. */
static const PeReWallArmRule k_re2_arms[] = {{
    .kind = 0x2D, .bank = PE_RE_CLIP_OWN, .arm_part = {1, 8}, .arm_parts = 7, .hand = 2, .side_bit = 1,
    .wait_mask = 0xF, .inset = 400, .hand_ahead = 800,
    .out_range = 2500, .out_arc = 0x400, .burst_range = 3000, .burst_arc = 0x2F8,
    .burst_move = 0, .burst_steps = 11, .burst_step = 50,
    .reach_move = {1, 2}, .reach_min = 60, .reach_mask = 0x1F, .reach_turn = 0x20, .reach_limit = 0x180,
    .swing_range = 900, .swing_move = 3, .swing_turn = 0x30,
    .grab_range = 600, .grab_frame = 5,
    .hold_move = 5, .hold_time = 150, .free_keys = 0x034F, .cooldown = 120,
    .pull_move = 4, .pull_step = 30,
    .sound_bank = 42, .se_out = 4, .se_out_gap = 60, .se_reach = {0, 1}, .se_hold = {5, 7}, .se_pull = 6,
}};

static const PeReBreakInRule k_re2_break_in[] = {{
    .kind_lo = 0x10, .kind_hi = 0x1F, .type = 0x0A, .type_mask = 0x3F, .release = 1, .held = 0x4000,
    .move = 0, .then = 6,
}};

static const PeReWindowReachRule k_re2_windows[] = {{
    .kind_lo = 0x10, .kind_hi = 0x1F, .when = 0xC000, .wide = 0x4000, .dir_mask = 0xFFF, .turn = 0x20,
    .turn_move = 0, .base = {0, 2, 4}, .frame_mask = 7, .min = 60, .mask = 0x7F,
    .reaching = 0x4000, .reached = 0x8000,
}};

static const PeReFlyInRule k_re2_fly_in[] = {{
    .kind = 0x21, .bank = PE_RE_CLIP_OWN, .held = 0x4000, .form_mask = 0xF,
    .perch_form = 0, .rush_form = 1, .crash_form = 2,
    .perch_release = 1, .rush_release = 2, .crash_release = 4,
    .perch_move = 0, .fly_move = 4, .sound_bank = 7, .se_wing = 1,
    .rush_speed = 300, .rush_climb = -20, .rush_turn = 0x60,
    .rush_point = {{-0x30D4, -0x3234}, {-0xF4F, -0x3000}}, .rush_frames = {4, 61},
    .crash_speed = 300, .crash_slow = 10, .crash_frames = 7, .wake_range = 1800,
}};

static const PeReReachRules k_re2 = {
    "re2",
    k_re2_arms, (int)(sizeof k_re2_arms / sizeof *k_re2_arms),
    k_re2_break_in, (int)(sizeof k_re2_break_in / sizeof *k_re2_break_in),
    k_re2_windows, (int)(sizeof k_re2_windows / sizeof *k_re2_windows),
    k_re2_fly_in, (int)(sizeof k_re2_fly_in / sizeof *k_re2_fly_in),
};

const PeReReachRules *pe_re_reach_rules(const char *game) {
    static const PeReReachRules *const k_rules[] = {&k_re2};
    for (size_t i = 0; game && i < sizeof k_rules / sizeof *k_rules; i++)
        if (!strcmp(k_rules[i]->game, game)) return k_rules[i];
    return NULL;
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
