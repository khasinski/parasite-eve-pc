/* The shared enemy jump (pe_enemy_jump.c): the lickers' leap keeps the path it had before the jump was
 * made data, G4's jump takes off, falls and lands where RE2's does, and each bite opens only in its
 * phase, frames and height, once. */
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "pe_enemy_jump.h"

/* the lickers' numbers, as the battle's k_licker_jump */
static const PeJump k_licker = {
    .windup_turn = 6, .air_turn = 0x20, .windup_add = -10, .takeoff_frame = -1,
    .rise = 0x72F, .spd = 550, .spd_y = -245, .add = -8, .add_y = 35,
    .hold_frame = 28, .land_below = 0x60F, .land_add = -60,
    .bite = {{PE_JUMP_AIR, 11, 14, .test = PE_JUMP_TEST_BODY, .near = 2200, .cone_lo = -199, .cone_hi = 712,
              .move = 32, .damage = 100, .damage_low = 80, .split = 111, .floor = 40}}};

/* G4's, as the battle's k_g4_jump */
static const PeJump k_g4 = {
    .windup_turn = 0x10, .takeoff_frame = 19, .spd_short = 1500, .spd_div = 16, .spd_low = 400, .spd_low_coin = 1,
    .spd_high = 600, .spd_y = -900, .add_y = 120, .add_y_step = -2, .fall_on_drop = 1, .hold_frame = -1,
    .land_below = 1, .land_stop = 1, .rest = 90,
    .bite = {{PE_JUMP_WINDUP, 16, 19, .below = 1500, .test = PE_JUMP_TEST_PART, .near = 1500, .part = 10, .out = 1400,
              .move = 6, .damage = 15},
             {PE_JUMP_FALL, 0, -1, .below = 2000, .test = PE_JUMP_TEST_PART, .near = 2000, .part = 10, .out = 1000,
              .move = 14, .damage = 30}}};

/* The licker's leap as the battle stepped it before (phases 1 wind-up, 2 air, 3 fall, 4 land, 5 done),
 * kept here only to compare against. */
typedef struct { int leap, spd, spd_y, add, add_y, rise, moved; } OldLeap;
static void old_step(OldLeap *o, int done) {
    switch (o->leap) {
    case 1:
        if (done) o->leap = 2, o->spd = 550, o->spd_y = -245, o->add = -8, o->add_y = 35, o->rise += 0x72F;
        break;
    case 2: if (done) o->leap = 3; break;
    case 3:
        if (o->rise >= 0x60F) break;
        o->add = -60, o->spd_y = 0, o->add_y = 0, o->rise = 0, o->leap = 4;
        break;
    case 4: if (done) o->leap = 5; break;
    }
    o->rise -= o->spd_y;
    o->moved = o->spd;   /* it travels by this frame's speed, then the speed changes */
    o->spd += o->add;
    o->spd_y += o->add_y;
    if (o->spd < 0) o->add = 0, o->spd = 0;
}

static void test_licker_same_path(void) {
    /* wind-up 12 frames, air clip 30, landing 10: frame counters restart on each new clip */
    const int lens[] = {12, 30, 0, 10};
    OldLeap o = {1, 0, 0, -10, 0, 0, 0};
    PeJumpState s;
    assert(pe_jump_start(&k_licker, &s, 1, 4000, 0.3) == PE_JUMP_KEEP);
    int clip = 0, frame = 0, steps = 0, bites = 0;
    while (o.leap != 5 && steps < 400) {
        const int done = frame >= lens[clip] - 1;
        old_step(&o, done);
        const int play = pe_jump_step(&k_licker, &s, frame, done, 4000, 0.3);
        assert(s.rise == o.rise);
        assert(s.spd == o.spd);
        assert(s.moved == o.moved);
        if (play == PE_JUMP_PLAY_AIR) clip = 1, frame = 0;
        else if (play == PE_JUMP_PLAY_LAND) clip = 3, frame = 0;
        else if (play == PE_JUMP_KEEP) {
            if (frame < lens[clip] - 1) frame++;
            /* its bite: frames 11..14 of the air clip only */
            const int k = pe_jump_bite_open(&k_licker, &s, frame);
            if (k >= 0) {
                assert(k == 0 && s.was == PE_JUMP_AIR && frame >= 11 && frame <= 14);
                if (frame == 13) pe_jump_bit(&s, k), bites++;
            }
        }
        /* the old phases, one to one */
        static const int phase_of[] = {0, PE_JUMP_WINDUP, PE_JUMP_AIR, PE_JUMP_FALL, PE_JUMP_LAND, PE_JUMP_DONE};
        assert(s.phase == phase_of[o.leap]);
        steps++;
    }
    assert(o.leap == 5 && s.phase == PE_JUMP_DONE && bites == 1);
    assert(pe_jump_bite_damage(&k_licker.bite[0], 111) == 100);
    assert(pe_jump_bite_damage(&k_licker.bite[0], 110) == 80);
    /* with no wind-up clip it leaves at once */
    assert(pe_jump_start(&k_licker, &s, 0, 4000, 0.3) == PE_JUMP_PLAY_AIR);
    assert(s.phase == PE_JUMP_AIR && s.rise == 0x72F && s.spd == 550 && s.spd_y == -245);
}

static void test_g4_jump(void) {
    PeJumpState s;
    /* 9000 out: (9000 - 1500) / 16 = 468 forward */
    assert(pe_jump_start(&k_g4, &s, 1, 9000, 0.9) == PE_JUMP_KEEP);
    int frame = 0, play, wind_bite = -1, fall_bite = -1, top = 0;
    for (frame = 0; frame < 25; frame++) {
        play = pe_jump_step(&k_g4, &s, frame, frame == 24, 9000, 0.9);
        if (frame < 19) assert(!s.up && s.rise == 0 && s.moved == 0);
        if (frame == 19) assert(s.up && s.spd == 468 && s.rise == 900);
        const int k = pe_jump_bite_open(&k_g4, &s, frame);
        if (frame >= 16 && frame <= 18) assert(k == 0);         /* on the ground, below 1500 */
        if (frame == 19) assert(k == 0 && s.rise < 1500);
        if (frame > 19 && frame < 24) assert(k != 0);
        if (k == 0 && wind_bite < 0) wind_bite = frame;
    }
    assert(wind_bite == 16);
    assert(play == PE_JUMP_PLAY_AIR && s.phase == PE_JUMP_AIR);
    /* the flight: it falls once it comes down, then lands at the ground */
    int fell = 0, landed = 0, n = 0, bites = 0;
    for (n = 0; n < 200 && s.phase != PE_JUMP_DONE; n++) {
        const int spd_y = s.spd_y;
        play = pe_jump_step(&k_g4, &s, n, s.phase == PE_JUMP_LAND && n > landed + 8, 3000, 0.9);
        if (s.rise > top) top = s.rise;
        if (play == PE_JUMP_PLAY_FALL) { assert(spd_y > 0 && !fell); fell = n; }
        if (play == PE_JUMP_PLAY_LAND) { assert(fell && !landed); landed = n; assert(s.rise == 0 && s.spd == 0); continue; }
        const int k = pe_jump_bite_open(&k_g4, &s, n);
        if (k == 1) {
            assert(s.was == PE_JUMP_FALL && s.rise < 2000);
            if (fall_bite < 0) fall_bite = n, pe_jump_bit(&s, 1), bites++;
        }
        assert(k != 0);
    }
    assert(fell && landed && fall_bite > fell && bites == 1 && s.phase == PE_JUMP_DONE && play == PE_JUMP_PLAY_IDLE);
    assert(top > 2000);
    assert(pe_jump_bite_open(&k_g4, &s, 0) < 0);
    /* close in, the slow jump is raised to 400 on one coin in two; never past 600 */
    pe_jump_start(&k_g4, &s, 0, 6000, 0.2);
    assert(s.spd == 400);
    pe_jump_start(&k_g4, &s, 0, 6000, 0.7);
    assert(s.spd == (6000 - 1500) / 16 || s.spd == 281);
    pe_jump_start(&k_g4, &s, 0, 30000, 0.7);
    assert(s.spd == 600);
}

int main(void) {
    test_licker_same_path();
    test_g4_jump();
    printf("enemy jump: ok\n");
    return 0;
}
