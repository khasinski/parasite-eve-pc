/* RE2's enemy jumps as data for the shared jump (pe_enemy_jump.h): numbers read from the RE2
 * decompilation's routines (EM22.C, EM24.C, EM34.C), which are not copied. The importer's move hints
 * (pe_src_re2_enemies.c) give the same bite frames for its checker; the enemy guess test keeps the two
 * in step. */
#include "pe_enemy_jump_re2.h"

/* Em22_mv0a (and Em24's the same): the wind-up clip, turning 6 a frame toward Aya; then off the ground
 * 0x72F up, at 550 forward and 245 up a frame, forward falling 8 and up 35 a frame, turning 0x20; on
 * frames 11 to 14 of the leap clip, with Aya within 2200 and her bearing from -199 to 711 of its
 * facing, it bites once (move 32): 100 of her 200 when she has 111 or more, else 80, leaving at least
 * 40 if she lives. Once the clip ends it holds its frame 28 until it is below 0x60F, lands, slows 60 a
 * frame and plays its landing clip. */
const PeJump pe_re2_licker_jump = {
    .windup_turn = 6, .air_turn = 0x20, .windup_add = -10, .takeoff_frame = -1,
    .rise = 0x72F, .spd = 550, .spd_y = -245, .add = -8, .add_y = 35,
    .hold_frame = 28, .land_below = 0x60F, .land_add = -60,
    .bite = {{PE_JUMP_AIR, 11, 14, .test = PE_JUMP_TEST_BODY, .near = 2200, .cone_lo = -199, .cone_hi = 712,
              .move = 32, .damage = 100, .damage_low = 80, .split = 111, .floor = 40}}};
/* Em34_mv05 and _mv06: the wind-up (move 6), turning 0x10 toward her, leaves the ground on its frame 19
 * at (her distance less 1500) / 16 forward, at most 600 and on one coin in two at least 400, and 900 up,
 * falling by 120 less 2 more each frame; the flight clip (move 13) after the wind-up, the fall clip
 * (move 14) once it comes down, the landing (move 15) at the ground, then 90 frames' rest. Its head
 * (part 10) bites twice: 15 on wind-up frames 16 to 19 below 1500 up, a point 1400 out along it within
 * 1500 of her, and 30 falling below 2000, a point 1000 out within 2000. */
const PeJump pe_re2_g4_jump = {
    .windup_turn = 0x10, .takeoff_frame = 19, .spd_short = 1500, .spd_div = 16, .spd_low = 400, .spd_low_coin = 1,
    .spd_high = 600, .spd_y = -900, .add_y = 120, .add_y_step = -2, .fall_on_drop = 1, .hold_frame = -1,
    .land_below = 1, .land_stop = 1, .rest = 90,
    .bite = {{PE_JUMP_WINDUP, 16, 19, .below = 1500, .test = PE_JUMP_TEST_PART, .near = 1500, .part = 10, .out = 1400,
              .move = 6, .damage = 15},
             {PE_JUMP_FALL, 0, -1, .below = 2000, .test = PE_JUMP_TEST_PART, .near = 2000, .part = 10, .out = 1000,
              .move = 14, .damage = 30}}};
