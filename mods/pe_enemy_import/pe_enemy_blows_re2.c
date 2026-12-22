/* RE2's enemy blows (pe_enemy_blows_re2.h): numbers read from the decompilation as behaviour facts, in
 * RE-Play's own tables; no RE2 code is copied. */
#include "pe_enemy_blows_re2.h"

/* EM30.C: move 2 20, move 8 30. Its catch (move 6, the named clip "catch"): while Aya reels within 3300
 * of it and 0x100 of its facing it lunges, and on the frames its clip marks its hand (the part chain
 * ending at part 6) catches her within reach and kills her (PE_BLOW_KILLS). RE2 tests two points
 * along the hand within 600; RE-Play tests the hand within 1300. Not followed: its walk up first and its
 * hand missing in the ground. */
const PeBlow pe_re2_g1_blows[] = {{2, 20}, {8, 30},
                                  {6, PE_BLOW_KILLS, .reach = 3300, .test = PE_TEST_NEAR, .part = 6, .near = 1300,
                                   .marked = 1, .face = 0x100, .when = PE_WHEN_REELING, .clip = "catch"},
                                  PE_BLOWS_END};
/* EM31.C: move 7 20. Its grab (move 5, the named clip "grab"): within 2500 and 0x4C8 of its facing,
 * while Aya isn't reeling; on the frames its clip marks, its left hand (the chain ending at part 11)
 * within 800 holds her, and its follow-up takes 15, or kills her with less than 21 of her life. RE-Play
 * takes the hold and the strike as one blow. */
const PeBlow pe_re2_g2_blows[] = {{7, 20},
                                  {5, 15, .reach = 2500, .test = PE_TEST_NEAR, .part = 11, .near = 800, .marked = 1,
                                   .face = 0x4C8, .when = PE_WHEN_STEADY, .kill_below = 21, .clip = "grab"},
                                  PE_BLOWS_END};
/* EM34.C: its swipe (move 0) 20 and its lunge (move 26) 20.
 * Its claws (Em34_mv02, moves 3 and 4): within 4000 and 0x200 of its facing, within 2500 only move 4;
 * on the frames each clip marks, the right hand (part 18) for move 3, the left (part 13) for move 4,
 * within 1700 takes 15. Not followed: its switch to the other claw part way through. Its bite (Em34_mv0f,
 * move 27, the named clip "bite"): within 3800 and 0x100 of its facing while Aya isn't reeling, once 3 to
 * 6 of its attacks have started since the last (RE2 counts its lunges only) or her life is below 30; it
 * lands on its first frame, taking 70, or leaving her at 100 when she has more than 170. */
const PeBlow pe_re2_g4_blows[] = {{0, 20}, {26, 20},
                                  {3, 15, .reach = 4000, .least = 2500, .test = PE_TEST_NEAR, .part = 18, .near = 1700,
                                   .marked = 1, .face = 0x200},
                                  {4, 15, .reach = 4000, .test = PE_TEST_NEAR, .part = 13, .near = 1700, .marked = 1,
                                   .face = 0x200},
                                  {27, 70, .reach = 3800, .test = PE_TEST_NEAR, .part = 0, .from = 0, .to = 0,
                                   .near = 3800, .face = 0x100, .when = PE_WHEN_STEADY, .every = 3,
                                   .every_spread = 3, .low = 30, .down_to = 100, .clip = "bite"},
                                  PE_BLOWS_END};
