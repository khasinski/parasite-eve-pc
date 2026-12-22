/* Enemy import: an imported enemy joins a picked fight as an enemy of its own.
 *
 * Nothing of the room is replaced. The imported enemy is a new actor taken from the game's actor
 * pool and given an enemy record of its own in the battle's table (Entity_AllocSlot), so the
 * battle sees one more enemy:
 *   - Aya can target it, her shots hit it through the game's own rules (evasion, damage numbers,
 *     the impact effect), its time bar fills like any enemy's, and when its HP reaches 0 the
 *     game's own death steps count it down, fade it, give its EXP and free the actor; the battle
 *     is won when every enemy, the room's and the imported ones, is beaten;
 *   - it has no PE model: the actor is drawn by this mod (PE_HOOK_ACTOR_RENDER), posed with the
 *     pack's bones (every vertex on its bone, joint vertices half and half on two);
 *   - it fights by itself (pe_foe_think, every battle frame): it turns to Aya and walks to her
 *     (the game's floor and wall checks still apply to the move), and when its time bar is full
 *     and Aya is in reach it plays one of its attacks; at the attack's blow frame, if Aya is still
 *     in reach and in front, the blow lands through the game's own enemy-hit path (the flags an
 *     enemy's hit sphere sets): the game takes the HP (attack power less Aya's defense and armor,
 *     a chance of a critical), plays her hit reaction and shows the number. Shots stop it for its
 *     hurt anim (not mid-attack); at 0 HP it plays its death anim before the game fades it;
 *   - while the game stops enemies (Aya's command menu) it stands still.
 * The room's own enemies fight too, unless Fights > Room's enemies is "Sent away": they are taken
 * out of the battle as it opens (no EXP for them), and the imported enemy stands where the first
 * one was. When the opening outlasts PE_OPEN_LIMIT (a story line the player has not pressed
 * through yet, as M118's), the imported enemy joins then but the room's enemies stay until the
 * clock runs (Aya's time bar moves): the opening's scene uses them (M118's Giant Dogman), and
 * sent away mid-scene it never ends, nor the battle.
 * The texture and palettes are held by the host's texture manager ("texture_memory") in extra
 * pages the game never reads or writes, so nothing of the room's has to be saved or put back. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <SDL3/SDL.h>

#include "pe_enemy_battle.h"
#include "re_play_api.h"
#include "pe_crowd.h"
#include "../../pe_enemy_blow.h"
#include "../../pe_enemy_blows_re2.h"
#include "../../pe_enemy_build.h"
#include "../../pe_enemy_jump.h"
#include "../../pe_enemy_jump_re2.h"
#include "../../pe_enemy_pack.h"
#include "pe_imp_enemy.h"
#include "pe_imp_json.h"
#include "pe_game.h"
#include "pe_mod_host.h"
#include "pe_services.h"
#include "pe_tex_api.h"
#include "pe1/battle.h"
#include "pe1/battle_entity_anim.h"
#include "pe1/battle_runtime.h"
#include "pe1/battle_start.h"
#include "pe1/battle_turn.h"
#include "pe1/memcard.h"
#include "pe1/menu_inventory.h"
#include "pe1/draw_buffers.h"
#include "pe1/entity_allocation.h"
#include "pe1/entity_frame_update.h"
#include "pe1/field_actor.h"
#include "pe1/field_collision.h"
#include "pe1/game_state.h"
#include "pe1/game_state_types.h"
#include "pe1/gte_types.h"
#include "pe1/player_entity.h"
#include "pe1/psyq_gpu.h"
#include "pe1/render_camera.h"
#include "pe1/render_object.h"
#include "pe1/render_packets.h"

#define MOD_ID "pe_enemy_import"
#define PE_FOES_MAX PE_RE_BATTLE_MAX_FOES
_Static_assert(PE_FOES_MAX <= sizeof g_BattleEnemySlots / sizeof *g_BattleEnemySlots, "Imported foes must fit native enemy slots");
_Static_assert(PE_FOES_MAX <= BATTLE_TARGET_CAPACITY, "All imported foes must fit the native target list");
#define PE_FORMS_MAX 5
#define PE_TEX_W 256          /* 16-bit words: 512 8-bit texels, the pack builder's limit */
#define PE_TEX_H 256
#define PE_CLUTS_MAX 12
#define PE_PI 3.14159265358979323846
#define PE_FOE_TYPE 0xEE      /* actor type no room uses: no PE model, voice or script tables */
#define PE_CHARGE_FULL 0x2328 /* the battle's full time bar */
#define PE_HIT_PENDING_STEPS 3 /* native hit resolution acknowledgement window */
#define PE_OPEN_FRAMES 10     /* battle frames after the opening before joining */
#define PE_OPEN_LIMIT 900     /* an opening that never ends: join anyway, and start the clock */
#define PE_TURN_STEP 0x60     /* turning per frame, 4096 = a full turn */
#define PE_BATTLE_SQUARE 0x2000u /* Square after Boot_BuildRenderFlagTable maps the pad */

typedef struct {
    RenderNativeTag tag;
    u32 color, xy0, uv0, xy1, uv1, xy2, uv2;
} PeFt3;

enum { ROLE_ATTACK = PE_ANIM_ROLES, ROLE_ENTRANCE, ROLE_WAKE, ROLE_SUMMON };

typedef struct PeBattlePack {
    PeEnemyPack pack;
    struct PeBattlePack *next;
    char path[1200];
    PeTexHold texture;
    int height;
    int refused;                     /* no room for it: not asked for again until a foe joins with it */
} PeBattlePack;

typedef struct {
    FieldActor *actor;
    PeBattlePack *resource;
    unsigned serial;                 /* the actor's field_sfx_id: a reused actor has another */
    int anim, role, attack;          /* attack: index + 1 while attacking */
    double frame;
    int blow_done, stagger, last_hp, dead;
    int entrance_frames, entrance_loop, wake_anim, forms, lift;
    int drawn_frames, tris, hits, damage_done, attacks_started;
    int event_frame, sounds;         /* last frame whose events ran; sounds played */
    unsigned seen;                   /* bit per role: idle walk hurt die, attack = 1 << 4 */
    int room_slot;                   /* the imported room's enemy slot it stands for; -1: a summon */
    const struct PeHabit *habit;     /* RE-Play's own habits for its kind (zombie, dog, licker), or NULL */
    int hold, holding;               /* the hold's timer (RE2 units), and 1 while it holds Aya */
    double reach_pe;                 /* the habit's reach in PE field units, 0: none */
    double per;                      /* RE2 units per PE field unit, 0: not known */
    const struct PeBlow *blow;       /* the habit's numbers for the attack under way, or NULL */
    int still;                       /* 1 while its clipless attack (PeHabit.still) plays */
    int pending_frames, pending_move; /* HP commits identify the attacker, even in a flock */
    int pending_blow;                /* ... and its blow's move, for Aya's reaction (PeRePlayerState.blow) */
    int blast_frame;
    int blow_damage;                 /* RE2 life points the blow being taken now takes, 0: PE's rule, -1: none */
    int hold_frame;                  /* frames into the hold */
    int flinch_count, flinch_timer;  /* PE_FLINCH_COUNT: the hits' count, and frames to its next fall */
    int flinch_low_done;             /* its low-life flinch has come */
    /* its jump (PeHabit.jump, PeLeap): 1 while it jumps, the jump's own state (RE2 units and frames), and
     * the frames left before it may jump again */
    int leap;
    PeJumpState jump;
    int leap_rest;
    int leap_rolled;                 /* its one roll for a leap on this approach is spent */
    int blow_floor;                  /* RE2 life a surviving Aya is kept at, for the blow being taken */
    int travel_at;                   /* the clip frame its travel was last taken to (-1: none yet) */
    int move;                        /* the RE2 move of the attack under way (PeBlow.move), -1 none */
    int wait[4], tally, memo;        /* its kind's RE2 timers (PeHabit.choose), falling 1 a frame to 0, a
                                      * count rising 1 a frame (0 again when it's hit), and a value its
                                      * choice keeps from one frame to the next */
    double part_old[2][2];           /* where the tested parts stood the frame before (field x, z) */
    int part_old_ok;
    int kind;                        /* the room's id for its kind (PeRePlayApi.battle_foe_kind), -1: not known */
    PeImpEnemyMount mount;           /* it rides on another foe's body (its source's hints), seats 0: not */
    int every_left;                  /* its other attacks still to start before a PeBlow.every blow may */
} PeFoe;
/* life an unhurt rider (PeImpEnemyMount.unhurt) is kept at, beyond any one blow */
#define PE_UNHURT_HP 30000
#define PE_ATTACK_NAMED 100          /* PeFoe.attack for a named clip (PeBlow.clip), not one of the pack's attacks */

/* What RE2 does, per kind of enemy, as numbers read from the decompilation (the routines themselves are
 * not copied: RE-Play's own code below uses only these values). Distances are RE2 units, frames are RE2's
 * 30 a second, damage is RE2 life points out of the player's 200 (0: the shared battle rule; -1: RE2's
 * blow takes no life). */

/* PeBlow, one of its attacks, and its tests: pe_enemy_blow.h */
#define PE_RE2_PLAYER_WIDTH 450      /* PLAYER.C: Leon's and Claire's Atd[0].At_w, 0x1C2 */
/* PeHabit.during's answers besides a move to go on into */
enum { PE_GO_ON = -1, PE_STOP = -2 };
struct PeHabit;

/* An attack with no clip of its own in RE2 (a morph or an effect from a still pose): it plays the idle
 * clip once and lands half way through it. */
typedef struct {
    int least, reach;                /* it starts it with Aya between these */
    int cone;                        /* ... and within this turn of its facing */
    int land;                        /* it lands with her within this */
    int damage, poison;              /* as PeBlow */
} PeStill;

/* Keys that count as struggling in a hold: Gacha_ch's (RE2's aim, run, fire and the d-pad, on Aya's
 * buttons: R1, Cross, Circle and the d-pad), or any button (the roaches read G.Padd1_trg). */
enum { PE_KEYS_GACHA = 1, PE_KEYS_ANY };
#define PE_PAD_GACHA (0x08u | 0x10u | 0x20u | 0x40u | 0x200u | 0x400u | 0x08000000u | 0x20000000u | 0x40000000u)

/* When a licker leaps (EM22.C Em22_mv0a, EM24.C the same with its own moves): its choosing routine
 * (Em22's and Em24_mv0f) sorts Aya by distance (bands at 2500, 4500 and 6500, and none past 10000) and by
 * her bearing off its facing either way (0x100, 0x200, 0x600); in a band and bearing listed here it
 * leaps `chance8` times in 8 while her life is `split` or more of 200, `chance8_low` in 8 below. A
 * `least` of 0 ends the list. The jump's own numbers are its habit's PeJump (pe_enemy_jump.h). */
typedef struct {
    int least, most, cone_lo, cone_hi, chance8, chance8_low, split;
} PeLeap;

typedef struct PeHabit {
    const char *name;
    int reach;                       /* it starts its attack within this distance of Aya */
    int cone;                        /* ... and with her within this turn of its facing (4096 a turn) */
    int damage;                      /* a landed blow takes this share of 200 from Aya's life */
    const PeBlow *blows;             /* or, per attack clip, its own (NULL: every clip takes `damage`) */
    PeStill still;                   /* an attack without a clip (reach 0: none) */
    /* a landed blow is a hold: its timer starts at `hold` (plus up to `hold_spread` at random), falls
     * `hold_fall` a frame and `hold_press` more on a frame she presses one of `hold_keys` */
    int hold, hold_spread, hold_fall, hold_press, hold_keys;
    int bite_frame, bite_damage;     /* ... biting at this frame of each round of its attack clip */
    /* ... or, with bite_every, first on frame bite_first of the hold and then every bite_every; and
     * letting go on frame hold_max (0: only when the timer runs out) */
    int bite_first, bite_every, hold_max;
    int cling;                       /* ... holding on to her where she stands (the roaches): see pe_step_hold */
    int bleed;                       /* flecks per hit (RE-Play's own), where `blood` is 0 */
    uint32_t blood;                  /* RE2's blood effect for a hit (Esp_call's bit), started in RE-Play's
                                      * effect pool when it runs in the battle; 0: flecks */
    /* When a hit makes it flinch (PE_FLINCH_*), and which clip: a hit from behind plays hurt_back where
     * the pack has it, one from the front hurt; `flinch_alt16` in 16 play hurt_alt instead (from the
     * front, or from either side with `flinch_alt_any`). */
    int flinch, flinch_alt16, flinch_alt_any;
    const unsigned char *flinch_by_weapon; /* PE_FLINCH_WEAPON: per RE2 weapon number, 0 none, 1 hurt_alt, 2 a side's */
    /* PE_FLINCH_COUNT: a hit adds flinch_add[weapon - 1] (flinch_add_low below flinch_low of its RE2 life
     * flinch_life); it flinches at flinch_need and starts again from 0. The count falls 1 every
     * flinch_decay frames (0: it doesn't). flinch_low_force: going below flinch_low flinches it once;
     * flinch_low_alt: below it, a flinch plays hurt_alt. */
    int flinch_need, flinch_decay, flinch_life, flinch_low, flinch_low_force, flinch_low_alt;
    const unsigned char *flinch_add, *flinch_add_low;
    int young;                       /* the kind it gives birth to, which doesn't stand in its way (0: none) */
    const PeLeap *leap;              /* NULL: it doesn't leap */
    const PeJump *jump;              /* ... and the leap itself, as data */
    /* Its own choice of attack, as its RE2 routine makes it (NULL: the clips in turn, within reach):
     * the RE2 move to use now, or -1; given Aya's distance (RE2 units), her bearing off its facing and
     * her life of 200. `during` runs each frame of an attack (PE_GO_ON, PE_STOP, or a move to go on
     * into), `landed` when one lands and `ended` when one ends. */
    int (*choose)(PeFoe *f, int dist, int bearing, int life);
    int (*during)(PeFoe *f, int move, int count, int dist, int bearing, int life);
    void (*landed)(PeFoe *f, int move);
    void (*ended)(PeFoe *f, int move);
} PeHabit;

enum { PE_FLINCH_EVERY, PE_FLINCH_NONE, PE_FLINCH_WEAPON, PE_FLINCH_COUNT };

/* EM10.C: grabs within 1200 when Aya is within 0x100 of its facing either side; the hold's timer starts
 * at 148 and falls 2 a frame, 5 more when Gacha_ch sees a key; it bites on frame 16 for 20. Its blood is
 * Esp_call(0x17D0) at the part hit. */
static const PeHabit k_zombie = {"zombie", .reach = 1200, .cone = 0x100, .hold = 148, .hold_fall = 2, .hold_press = 5,
                                 .hold_keys = PE_KEYS_GACHA, .bite_frame = 16, .bite_damage = 20, .bleed = 10, .blood = 0x17D0};
/* EM20.C: every bite takes 20; a hit plays move 17 (Em20_Dmg_nml00) and bleeds blood_id_tbl[0] (id 0,
 * type 1, zoom 0x1000) */
static const PeHabit k_dog = {"dog", .damage = 20, .bleed = 8, .blood = 0x11000};
/* EM21.C: its peck (move 5) takes 5; a hit plays move 9 and Em_21_blood_call's Esp_call(0x12800) */
static const PeHabit k_crow = {"crow", .damage = 5, .bleed = 4, .blood = 0x12800};
/* EM22.C: its claw (move 21) takes 15, its tongue (move 7, after 6) 25; it attacks within 2000 */
static const PeBlow k_licker_blows[] = {{21, 15}, {7, 25}, PE_BLOWS_END};
/* Em22_damage_ck: by RE2 weapon, no flinch (the handguns 1-3, 13, 16, 18, 19), its small one (move 8: 4,
 * 10, 12, 14, 15, 17), or one by side (5-9, 11: from behind move 10, from the front move 9), 5 in 16 of
 * those its small one instead. Its blood for a handgun's hit is Wep_blood_tbl[2]: id 0, type 6, 0x2000. */
static const unsigned char k_licker_flinch[20] = {0, 0, 0, 0, 1, 2, 2, 2, 2, 2, 1, 2, 1, 0, 1, 1, 0, 1, 0, 0};
/* Em22's choosing: facing her (within 0x100), 3 in 8 from 2500 to 4500 and 5 in 8 from 4500 to 6500;
 * from 6500 to 10000 within 0x600, 5 in 8; 2 in 8 in each once her life is below 100 */
static const PeLeap k_licker_leap[] = {{2500, 4500, 0, 0x100, 3, 2, 100}, {4500, 6500, 0, 0x100, 5, 2, 100},
                                       {6500, 10000, 0, 0x600, 5, 2, 100}, {0}};
static const PeHabit k_licker = {"licker", .reach = 2000, .blows = k_licker_blows, .bleed = 12, .blood = 0x62000,
                                 .flinch = PE_FLINCH_WEAPON, .flinch_by_weapon = k_licker_flinch,
                                 .flinch_alt16 = 5, .flinch_alt_any = 1, .leap = k_licker_leap,
                                 .jump = &pe_re2_licker_jump};
/* EM24.C: the same, its claw being move 15 */
static const PeBlow k_licker2_blows[] = {{15, 15}, {7, 25}, PE_BLOWS_END};
/* Em24_damage_ck: the same by weapon, without the 5 in 16 */
/* Em24_mv0f: from 4500 to 6500, 3 in 8 facing her (half the time, then 6 in 8), and 3 in 8 within 0x100
 * to 0x200 once her life is 100 or less (3 in 4, then half); from 6500 to 10000 within 0x600, 5 in 8 */
static const PeLeap k_licker2_leap[] = {{4500, 6500, 0, 0x100, 3, 3, 0}, {4500, 6500, 0x100, 0x200, 0, 3, 101},
                                        {6500, 10000, 0, 0x600, 5, 5, 0}, {0}};
static const PeHabit k_licker2 = {"licker", .reach = 2000, .blows = k_licker2_blows, .bleed = 12, .blood = 0x62000,
                                  .flinch = PE_FLINCH_WEAPON, .flinch_by_weapon = k_licker_flinch,
                                  .leap = k_licker2_leap, .jump = &pe_re2_licker_jump};
/* EM23.C: its bite (move 4) takes 60; Dm_eff_blood(1, id 0, type 6, zoom 0x2800) */
static const PeBlow k_alligator_blows[] = {{4, 60}, PE_BLOWS_END};
static const PeHabit k_alligator = {"Alligator", .blows = k_alligator_blows, .bleed = 10, .blood = 0x62800};
/* EM25.C: its strike (move 7) takes 20 within 1500; from 1000 to 6000 out it may spit (move 11), which
 * takes no life and poisons (Set_poison 0x88/0x89: ESP_R.C sets the poison when it hits) */
static const PeBlow k_spider_blows[] = {{7, 20}, {11, 0, 1, 6000, 1000}, PE_BLOWS_END};
/* a hit plays move 1 (Em25_dm_nml00) and bleeds blood_id_tbl[0]: id 0, type 25, zoom 8192 */
static const PeHabit k_spider = {"spider", .reach = 1500, .blows = k_spider_blows, .bleed = 8, .blood = 0x192000};
/* EM26.C: its leap takes 1; a handgun's hit kills it with blood_id_tbl[0] (id 0, type 25, zoom 4096) */
static const PeHabit k_small_spider = {"small spider", .damage = 1, .bleed = 2, .blood = 0x191000};
/* EM27.C: within 700, 10; a hit kills it with Esp_call(0x817D0) (Em27_die00) */
static const PeHabit k_embryo = {"G young", .reach = 700, .damage = 10, .bleed = 6, .blood = 0x817D0};
/* EM28.C: within 2000, 30; a hit bleeds Esp_call(0x91FA0 + Rnd() * 8) (Em28_Damage) */
static const PeHabit k_g_adult = {"G adult", .reach = 2000, .damage = 30, .bleed = 14, .blood = 0x91FA0,
                                 .young = 0x27};
/* EM29.C: a roach clings (no life): its hold lasts 90 + Rnd()/16 frames, falling 1 a frame, 8 on a frame
 * any button is pressed */
static const PeHabit k_roach = {"roaches", .damage = -1, .hold = 90, .hold_spread = 15, .hold_fall = 1, .hold_press = 7,
                                .hold_keys = PE_KEYS_ANY, .cling = 1, .bleed = 2,
                                .blood = 0x101000};   /* a handgun's hit: Dm_eff_disp(id 0, type 16, 0x1000) */
static int pe_mr_x_choose(PeFoe *f, int dist, int bearing, int life);
static int pe_mr_x_during(PeFoe *f, int move, int count, int dist, int bearing, int life);
static void pe_mr_x_ended(PeFoe *f, int move);
static int pe_tyrant_choose(PeFoe *f, int dist, int bearing, int life);
static int pe_tyrant_during(PeFoe *f, int move, int count, int dist, int bearing, int life);
static void pe_tyrant_landed(PeFoe *f, int move);
/* EM2A.C, each blow as its routine tests it, part 12 his right hand and 15 his left: the right punch
 * (Em2a_att2_r, move 6) and the left (att2_l, move 7) 20 on frames 5 to 14 within 0x258 of their swing
 * and twice her width; the swing (att_w, move 12) 40 with his hand within 0x226 on frames 0x2F to 0x32;
 * the long punch (att_cf, move 3) 30 within 0x2EE on 0x15 to 0x19; and the swing at a weakened Aya
 * (att_c, move 2) 50 within 0x352 on 0x38 to 0x3B, which in RE2 grabs her only when it kills. Its
 * blood, Dm_eff_blood(1, id 0, type 6, zoom 0x1000) for a handgun's hit. (att_t, move 15, two blows of
 * 10, is in EM2A.C but nothing chooses it.) */
static const PeBlow k_mr_x_blows[] = {
    {6, 20, .test = PE_TEST_ARC, .part = 12, .from = 5, .to = 14, .near = 0x258, .width = 2, .turn = 8},
    {7, 20, .test = PE_TEST_ARC, .part = 15, .from = 5, .to = 14, .near = 0x258, .width = 2, .turn = 8},
    {12, 40, .test = PE_TEST_NEAR, .part = 12, .from = 0x2F, .to = 0x32, .near = 0x226, .turn = 8},
    {3, 30, .test = PE_TEST_NEAR, .part = 12, .from = 0x15, .to = 0x19, .near = 0x2EE, .turn = 0x18},
    {2, 50, .test = PE_TEST_NEAR, .part = 12, .from = 0x38, .to = 0x3B, .near = 0x352, .turn = 4, .clip = "grab"},
    PE_BLOWS_END};
static const PeHabit k_mr_x = {"Mr. X", .reach = 2200, .blows = k_mr_x_blows, .bleed = 4, .blood = 0x61000,
                               .flinch_alt16 = 8, .choose = pe_mr_x_choose, .during = pe_mr_x_during,
                               .ended = pe_mr_x_ended};
/* EM2B.C, part 10 its right hand and 16 its left: the swing (Em2a_att_t, move 2) 15 on frames 14 to 19
 * within 200 of its swing and her width; a second swing (att_t2, move 9) 10 on 6 to 10, the same; the
 * two-handed blow (att_w, move 4) 25 on 15 to 19 within 170 and three times her width; the dash
 * (Em2b_dash, move 8) 30 on 27 to 33 within 400 and twice her width. Its choice is pe_tyrant_choose. */
static const PeBlow k_super_tyrant_blows[] = {
    {2, 15, .test = PE_TEST_ARC, .part = 10, .from = 14, .to = 19, .near = 200, .width = 1, .turn = 0x10},
    {4, 25, .test = PE_TEST_ARC, .part = 10, .part2 = 16, .from = 15, .to = 19, .near = 170, .width = 3, .turn = 8},
    {8, 30, .test = PE_TEST_ARC, .part = 10, .from = 27, .to = 33, .near = 400, .width = 2, .turn = 0x10},
    {9, 10, .test = PE_TEST_ARC, .part = 10, .from = 6, .to = 10, .near = 200, .width = 1, .turn = 0x20},
    PE_BLOWS_END};
/* its blood for a handgun's hit: Dm_eff_blood(1, id 0, type 6, zoom 0x2000) */
static const PeHabit k_super_tyrant = {"Super Tyrant", .reach = 2300, .blows = k_super_tyrant_blows, .bleed = 6,
                                       .blood = 0x62000, .flinch_alt16 = 8, .choose = pe_tyrant_choose,
                                       .during = pe_tyrant_during, .landed = pe_tyrant_landed};
/* EM2E.C: its arm strike (move 2) 15, its catch (move 9) a hold */
static const PeBlow k_ivy_blows[] = {{2, 15}, {9, 20, .hold = 1}, PE_BLOWS_END};
/* a hit doesn't stop it (Em2e_dmg_nml: no move of its own) and bleeds blood_id_tbl[1]: id 0, type 1, 0x1000.
 * Its catch (Em2e_Mv_catch00 to 20) holds her: a timer of 30 that falls 1 a frame Gacha_ch sees a key; it
 * squeezes for 20 at 45 frames and then 25 frames after each squeeze (three bites 4 frames apart, the life
 * on the third: frames 54 and 88), and lets go when the third round would start (frame 113). RE-Play counts
 * from the catch landing; RE2 from the end of its pull (move 8). */
#define PE_IVY_HOLD .hold = 30, .hold_press = 1, .hold_keys = PE_KEYS_GACHA, .bite_damage = 20, .bite_first = 54, \
                    .bite_every = 34, .hold_max = 113
static const PeHabit k_ivy = {"plant", .blows = k_ivy_blows, .bleed = 8, .blood = 0x11000, .flinch = PE_FLINCH_NONE,
                              PE_IVY_HOLD};
/* EM2E.C for 0x39: the same, and its breath from 4000 to 9000 out within 0x100 of its facing, a cloud
 * whose type has 8 added for this kind (Em2e_Mv_poison00), so it poisons (ESP_R.C); 0x2E's doesn't */
static const PeHabit k_poison_ivy = {"poison plant", .blows = k_ivy_blows, .bleed = 8, .blood = 0x11000,
                                     .flinch = PE_FLINCH_NONE, PE_IVY_HOLD,
                                     .still = {.least = 4000, .reach = 9000, .cone = 0x100, .land = 9000, .poison = 1}};
static const PeBlow k_vine_blows[] = {{4, 5}, PE_BLOWS_END};          /* EM2F.C: its strike (move 4), 5 */
/* a hit plays move 5 and bleeds blood_id_tbl[1]: id 0, type 17, 0x800 (Em2f_dmg_fall) */
static const PeHabit k_vine = {"vine", .blows = k_vine_blows, .bleed = 4, .blood = 0x110800};
/* EM30.C: its blows are pe_re2_g1_blows. A hit adds Em30_Dm_cnt[weapon - 1], which falls 1 every 15 frames; at 12 it flinches, from behind
 * move 9, from the front move 10; below 200 of its 500 life the count jumps to 50 once. Its blood is
 * Esp_call(0x117D0 + Rnd() * 8). */
static const unsigned char k_g1_flinch[18] = {1, 4, 4, 4, 10, 20, 6, 7, 10, 10, 20, 6, 4, 20, 1, 0, 20, 2};
static const PeHabit k_g1 = {"G first form", .blows = pe_re2_g1_blows, .bleed = 14, .blood = 0x117D0,
                             .flinch = PE_FLINCH_COUNT, .flinch_add = k_g1_flinch, .flinch_need = 12,
                             .flinch_decay = 15, .flinch_life = 500, .flinch_low = 200, .flinch_low_force = 1};
/* EM31.C: its blows are pe_re2_g2_blows; the same with Em31_Dm_cnt, from behind move 3, from the front move 4, life 700 */
static const unsigned char k_g2_flinch[18] = {1, 4, 4, 3, 10, 20, 6, 10, 8, 20, 8, 3, 2, 20, 1, 0, 20, 2};
static const PeHabit k_g2 = {"G second form", .blows = pe_re2_g2_blows, .bleed = 14, .blood = 0x117D0,
                             .flinch = PE_FLINCH_COUNT, .flinch_add = k_g2_flinch, .flinch_need = 12,
                             .flinch_decay = 15, .flinch_life = 700, .flinch_low = 200, .flinch_low_force = 1};
static const PeBlow k_g3_blows[] = {{7, 20}, {9, 10}, PE_BLOWS_END};  /* EM33.C: its arm (move 7) 20, a combo (move 9) 10 */
/* EM33.C (Em33_dmg_nml00): a hit takes yoro_tbl00[weapon - 1] from 40 while its life is 600 or more of
 * 900, yoro_tbl01 below; at 0 it staggers (move 4), below 600 it roars (move 6). Its blood is
 * blood_id_tbl[dieblood_type_tbl[1]]: id 0, type 1, 6144. */
static const unsigned char k_g3_flinch[20] = {10, 10, 10, 10, 20, 10, 10, 10, 10, 40, 10, 10, 10, 20, 4, 4, 40, 4, 10, 10};
static const unsigned char k_g3_flinch_low[20] = {10, 10, 10, 10, 20, 10, 20, 40, 20, 40, 40, 10, 10, 40, 10, 20, 40, 4, 10, 10};
static const PeHabit k_g3 = {"G third form", .blows = k_g3_blows, .bleed = 14, .blood = 0x11800,
                             .flinch = PE_FLINCH_COUNT, .flinch_add = k_g3_flinch, .flinch_add_low = k_g3_flinch_low,
                             .flinch_need = 40, .flinch_life = 900, .flinch_low = 600, .flinch_low_alt = 1};
/* EM34.C: its blows are pe_re2_g4_blows (its swipe, lunge, claws and bite); its blood Esp_call(0x17D0 +
 * Rnd() * 8). Moves 6, 13, 14 and 15 are its jump (Em34_mv05), below, not blows of their own. */
/* It jumps when Aya is more than 3000 out and within 712 of its facing, its 90-frame rest over. */
static const PeLeap k_g4_leap[] = {{3000, 1 << 30, 0, 712, 8, 8, 0}, {0}};
/* a hit doesn't stop it (Em34_Damage_34 only counts it) */
static const PeHabit k_g4 = {"G fourth form", .blows = pe_re2_g4_blows, .bleed = 14, .blood = 0x17D0, .flinch = PE_FLINCH_NONE,
                             .leap = k_g4_leap, .jump = &pe_re2_g4_jump};
/* EM36.C: its mouth reaches out (a morph, no clip) when Aya is within 6000 and 0x80 of its facing, and
 * takes 40 within 1500 of the mouth, which reaches 3700 out (Em37_K_mv01); its swallow is a death scene */
/* EM36.C: a hit adds Em36_Dm_cnt[weapon - 1], falling 1 every 15 frames; at 15 it recoils (move 8). Its
 * blood is Esp_call(0x11FA0 + Rnd() * 8). */
static const unsigned char k_g5_flinch[18] = {5, 5, 5, 5, 14, 20, 14, 20, 14, 14, 14, 5, 5, 20, 1, 1, 20, 1};
static const PeHabit k_g5 = {"G last form", .bleed = 14, .blood = 0x11FA0,
                             .flinch = PE_FLINCH_COUNT, .flinch_add = k_g5_flinch, .flinch_need = 15, .flinch_decay = 15,
                             .still = {.reach = 6000, .cone = 0x80, .land = 3700 + 1500, .damage = 40}};
/* EM37.C Em37_mv03: G's arm rears up, then whips down; either swing takes 15 once, on frames 61 to 69 (move
 * 7) or 53 to 59 (move 8), with Aya touching one of the boxes along it (Em37_ob_at1). Tested here: the tip
 * (part 3) and the first joint (part 1), which between them cover the arm's length, within 600 (the smaller
 * boxes' half-width) plus her own 450. It doesn't turn once it has begun, so she can step out of the way.
 * `reach` is this port's own: how far off the tip can still touch her in those frames. */
static const PeBlow k_g_arm_blows[] = {
    {7, 15, .reach = 7500, .test = PE_TEST_NEAR, .part = 3, .part2 = 1, .from = 61, .to = 69, .near = 1050},
    {8, 15, .reach = 6800, .test = PE_TEST_NEAR, .part = 3, .part2 = 1, .from = 53, .to = 59, .near = 1050},
    PE_BLOWS_END};
static const PeHabit k_g_arm = {"G's arm", .blows = k_g_arm_blows, .bleed = 6};
/* EM3A.C Bodyatck_ck: its flight (move 4) takes 20 once a pass when its body comes within 0x73A of Aya
 * with her within 0x180 of its facing, on any frame of the flight */
static const PeBlow k_moth_blows[] = {
    {4, 20, .test = PE_TEST_TOUCH, .from = 0, .to = 0x7FFF, .near = 0x73A, .cone = 0x180}, PE_BLOWS_END};
/* a hit doesn't stop it (only its last one does) and bleeds blood_id_tbl[0]: id 0, type 1, 0x2000 */
static const PeHabit k_moth = {"moth", .reach = 0x73A, .cone = 0x180, .blows = k_moth_blows, .bleed = 4, .blood = 0x12000,
                               .flinch = PE_FLINCH_NONE};

/* 0x2D, 0x3B and the scene-only kinds take no life in a blow of their own. */
static const PeHabit *pe_habit_of(int kind) {
    switch (kind) {
    case 0x20: return &k_dog;
    case 0x21: return &k_crow;
    case 0x22: return &k_licker;
    case 0x24: return &k_licker2;
    case 0x23: return &k_alligator;
    case 0x25: return &k_spider;
    case 0x26: return &k_small_spider;
    case 0x27: return &k_embryo;
    case 0x28: return &k_g_adult;
    case 0x29: return &k_roach;
    case 0x2A: return &k_mr_x;
    case 0x2B: return &k_super_tyrant;
    case 0x2E: return &k_ivy;
    case 0x39: return &k_poison_ivy;
    case 0x2F: return &k_vine;
    case 0x30: return &k_g1;
    case 0x31: return &k_g2;
    case 0x33: return &k_g3;
    case 0x34: return &k_g4;
    case 0x36: return &k_g5;
    case 0x37: return &k_g_arm;
    case 0x3A: return &k_moth;
    default: return kind >= 0x10 && kind <= 0x1F ? &k_zombie : NULL;
    }
}

/* Blood from a hit: small red flecks thrown from the wound that fall and fade (RE-Play's own effect). */
enum { PE_BLOOD_MAX = 48, PE_BLOOD_LIFE = 18 };
typedef struct {
    RenderNativeTag tag;
    u32 color, xy0, xy1, xy2;
} PeF3;
typedef struct { double x, y, z, vx, vy, vz; int life; } PeFleck;

static struct { char folder[64], name[32]; } s_list[PE_ENEMY_PACKS_MAX];
static int s_listed;
static char s_dir[1024];

static PeBattlePack s_resources[PE_FOES_MAX * PE_FORMS_MAX];
static int s_resource_count;
static PeBattlePack *s_roster[PE_FOES_MAX];
static struct { int pose, wake, loop; } s_entrance[PE_FOES_MAX];
static struct {
    PeBattlePack *offspring;
    int parent, anim, kind;
} s_summon;
static int s_armed, s_canister_armed, s_launcher_armed;
static int s_send_away, s_count = 1;
enum { LAUNCHER_NONE, LAUNCHER_WAITING, LAUNCHER_DROPPED, LAUNCHER_HELD, LAUNCHER_FIRED };

static struct {
    int active, frames, open_frames, joined, sent_away, room_enemies;
    int direct;                      /* started in place: no room enemies, the imported ones join at once */
    int away_later;                  /* joined during the opening: send the room's enemies away
                                      * once the clock runs */
    int stay;                        /* no imported enemy could join: the room's enemies stay */
    PeFoe foe[PE_FOES_MAX];
    int foes, placed_foes;
    int poisoned, poison_frames;     /* RE2's poison on Aya (pe_poison) */
    int cling_time;                  /* EM29.C's Hold_time (pe_start_hold) */
    PeFoe *killer;
    int finish_age;
    int canister_exposed, canister_detonated;
    int launcher;
    struct {                         /* how Aya stands, told to RE-Play for her own clips (pe_step_reaction) */
        int state, foe, behind, frames, shown;
        int blow;                    /* the move of the blow that struck or killed her, -1 unknown */
        unsigned hits, presses;      /* blows landed this battle; frames this state with a struggle key */
        int strike, strike_blow;     /* a blow she lives through landed this frame: its foe, -1 none */
        int killer, killer_blow;     /* the blow that took the last of her life (pe_on_hp_loss): its foe, -1 none */
        int pin_x, pin_z;            /* where she stood as it struck (16.16): kept while she is knocked about */
    } react;
    char result[96];
} s;

static int16_t s_posed[PE_ENEMY_MAX_VERTICES][3];
static PeFt3 s_prims[PE_FOES_MAX][2][PE_ENEMY_MAX_TRIANGLES];
static PeFleck s_flecks[PE_FOES_MAX][PE_BLOOD_MAX];       /* offsets from the foe's feet, PE field units */
static PeF3 s_fleck_prims[PE_FOES_MAX][2][PE_BLOOD_MAX];
static unsigned s_fleck_seed = 0x2545F491u;

static const char *const k_role_names[] = {"idle", "walk", "hurt", "die", "attack", "entrance", "wake", "summon"};

/* ---- the list of packs ---- */

static int pe_cmp(const void *a, const void *b) { return strcmp(*(char *const *)a, *(char *const *)b); }

static void pe_scan(void) {
    char **list;
    int count, i;
    s_listed = 0;
    if (pe_mod_path(s_dir, sizeof s_dir, "pe_enemies") != 0) return;
    if (!(list = SDL_GlobDirectory(s_dir, "*", 0, &count))) return;
    qsort(list, (size_t)count, sizeof *list, pe_cmp);
    for (i = 0; i < count && s_listed < PE_ENEMY_PACKS_MAX; ++i) {
        char path[1300];
        SDL_PathInfo info;
        if (list[i][0] == '.' || strlen(list[i]) >= sizeof s_list[0].folder) continue;
        snprintf(path, sizeof path, "%s/%s/enemy.json", s_dir, list[i]);
        if (!SDL_GetPathInfo(path, &info) || info.type != SDL_PATHTYPE_FILE) continue;
        snprintf(s_list[s_listed].folder, sizeof s_list[0].folder, "%s", list[i]);
        snprintf(s_list[s_listed].name, sizeof s_list[0].name, "%s", list[i]);
        PjNode *manifest = pj_load(path, NULL, 0);
        if (manifest) {
            const char *source = pj_str(pj_get(manifest, "source"), NULL);
            const char *name = pj_str(pj_get(manifest, "name"), NULL);
            const int scene = pe_imp_enemy_body(source) == PE_IMP_ENEMY_SCENE;
            if (name && *name && strlen(name) < sizeof s_list[0].name)
                snprintf(s_list[s_listed].name, sizeof s_list[0].name, "%s", name);
            pj_free(manifest);
            if (scene) continue;
        }
        pe_mod_log(MOD_ID, "enemy pack %s (%s) found", s_list[s_listed].folder, s_list[s_listed].name);
        s_listed++;
    }
    SDL_free(list);
}

unsigned pe_enemy_choice_count(void) { return 1u + (unsigned)s_listed; }

const char *pe_enemy_choice_name(unsigned i) {
    if (i == 0) return "None";
    return i <= (unsigned)s_listed ? s_list[i - 1].name : "";
}

int pe_enemy_battle_pack_path(int choice, char *out, size_t size) {
    if (choice <= 0 || choice > s_listed) return -1;
    const int written = snprintf(out, size, "%s/%s", s_dir, s_list[choice - 1].folder);
    return written < 0 || (size_t)written >= size ? -1 : 0;
}

/* ---- its texture ----
 * One 8-bit picture and its palettes per pack, shared by every foe made from it. The manager lets go
 * of it when the battle ends, the room changes or a save loads; a foe still drawn then asks again. */

static void pe_texture_release(PeBattlePack *resource) {
    pe_tex_drop(&resource->texture);
    resource->refused = 0;
}

/* 1 when the pack's texture is loaded. */
static int pe_texture_load(PeBattlePack *resource) {
    const PeEnemyPack *pack = &resource->pack;
    const PeTexRequest req = {.struct_size = sizeof req, .owner = MOD_ID, .tag = pack->name, .scope = PE_TEX_SCOPE_BATTLE,
        .bpp = PE_TEX_8BPP, .tex_w = pack->tex_w / 2, .tex_h = pack->tex_h,
        .pixels = (const uint16_t *)(const void *)pack->pixels, .clut_count = pack->palettes, .cluts = pack->palette};
    if (pe_tex_held(&resource->texture)) return 1;
    resource->refused = !pe_tex_hold(&resource->texture, &req);
    if (resource->refused)
        pe_mod_log(MOD_ID, "battle: no texture memory for %s: %s", pack->name, pe_tex_why_not());
    else
        pe_mod_log(MOD_ID, "battle: %s texture loaded (%dx%d, %d palettes)", pack->name, pack->tex_w, pack->tex_h, pack->palettes);
    return !resource->refused;
}

static void pe_free_resources(void) {
    for (int i = 0; i < s_resource_count; i++) {
        pe_texture_release(&s_resources[i]);
        pe_enemy_pack_free(&s_resources[i].pack);
    }
    s_resource_count = 0;
    s_summon.offspring = NULL;
}

static PeBattlePack *pe_load(const char *dir) {
    char err[200];
    for (int i = 0; i < s_resource_count; i++)
        if (!strcmp(s_resources[i].path, dir)) return &s_resources[i];
    if (s_resource_count == PE_FOES_MAX * PE_FORMS_MAX) return NULL;
    PeBattlePack *resource = &s_resources[s_resource_count];
    PeEnemyPack *pack = &resource->pack;
    if (pe_enemy_pack_load(pack, dir, err, sizeof err)) {
        pe_mod_log(MOD_ID, "enemy pack %s refused: %s", dir, err);
        pe_toast("Fights: that enemy pack can't be used (see pe_mods.log)");
        return NULL;
    }
    if (pack->tex_w > 2 * PE_TEX_W || (pack->tex_w & 1) || pack->tex_h > PE_TEX_H ||
        pack->palettes > PE_CLUTS_MAX) {
        pe_mod_log(MOD_ID, "enemy pack %s refused: texture must fit %dx%d with even width and up to %d palettes",
                   dir, 2 * PE_TEX_W, PE_TEX_H, PE_CLUTS_MAX);
        pe_enemy_pack_free(pack);
        return NULL;
    }
    snprintf(resource->path, sizeof resource->path, "%s", dir);
    resource->height = pe_enemy_pack_height(pack);
    resource->next = NULL;
    resource->texture = (PeTexHold){0};
    resource->refused = 0;
    s_resource_count++;
    pe_mod_log(MOD_ID, "enemy pack %s loaded: %s, %d bones, %d vertices, %d triangles, %d anims, %d attacks, hp %d",
               pack->folder, pack->name, pack->bones, pack->vertices, pack->triangles, pack->anims,
               pack->attacks, pack->hp);
    return resource;
}

int pe_enemy_battle_preview(PeEnemyPack *pack) {
    if (s.active || s_armed || pack->tex_w > 2 * PE_TEX_W || (pack->tex_w & 1) ||
        pack->tex_h > PE_TEX_H || pack->palettes > PE_CLUTS_MAX) return -1;
    pe_free_resources();
    PeBattlePack *resource = &s_resources[s_resource_count++];
    resource->pack = *pack;
    resource->path[0] = 0;
    resource->height = pe_enemy_pack_height(pack);
    resource->next = NULL;
    resource->texture = (PeTexHold){0};
    resource->refused = 0;
    s_roster[0] = resource;
    s_entrance[0].pose = s_entrance[0].wake = -1;
    s_entrance[0].loop = 0;
    s_send_away = s_count = s_armed = 1;
    return 0;
}

static PeBattlePack *pe_load_form(const char *asset) {
    char folder[64], dir[1200], manifest[1240], why[160];
    if (pe_enemy_pack_name(asset, folder, sizeof folder)) return NULL;
    snprintf(dir, sizeof dir, "%s/%s", s_dir, folder);
    const PeEnemyBuildApi *api = pe_service_get(PE_ENEMY_BUILD_SERVICE, PE_ENEMY_BUILD_SERVICE_VERSION);
    if (api && api->struct_size >= sizeof *api) api->ensure(asset, why, sizeof why);
    snprintf(manifest, sizeof manifest, "%s/enemy.json", dir);
    SDL_PathInfo info;
    return SDL_GetPathInfo(manifest, &info) && info.type == SDL_PATHTYPE_FILE ? pe_load(dir) : NULL;
}

/* Resolve successors before combat. A missing form ends the chain at the last available model. */
static void pe_load_forms(PeBattlePack *first) {
    PeBattlePack *seen[PE_FORMS_MAX] = {first};
    PeBattlePack *current = first;
    for (int i = 1; i < PE_FORMS_MAX && current->pack.next_form[0]; i++) {
        PeBattlePack *next = current->next;
        if (!next) {
            const char *asset = current->pack.next_form;
            const char *source = current->pack.source;
            const char *archive = strstr(source, "-cdemd");
            const char *colon = strchr(source, ':');
            char variant[sizeof current->pack.next_form];
            if (archive && colon && !strstr(asset, "-cdemd") &&
                !strncmp(source, asset, (size_t)(colon - source + 1)) &&
                snprintf(variant, sizeof variant, "%s%s", asset, archive) < (int)sizeof variant)
                next = pe_load_form(variant);
            if (!next) next = pe_load_form(asset);
        }
        if (!next) {
            pe_mod_log(MOD_ID, "next form %s unavailable for %s", current->pack.next_form, current->pack.name);
            break;
        }
        for (int j = 0; j < i; j++)
            if (seen[j] == next) {
                current->next = NULL;
                pe_mod_log(MOD_ID, "next form cycle for %s", current->pack.name);
                return;
            }
        current->next = next;
        seen[i] = current = next;
    }
}

void pe_enemy_battle_arm(int choice, int count, int send_away) {
    if (s.active) return;
    s_armed = 0;
    pe_free_resources();
    if (choice <= 0 || choice > s_listed) return;
    s_count = count < 1 ? 1 : count > PE_FOES_MAX ? PE_FOES_MAX : count;
    s_send_away = send_away;
    char dir[1200];
    if (pe_enemy_battle_pack_path(choice, dir, sizeof dir)) return;
    PeBattlePack *resource = pe_load(dir);
    if (!resource) return;
    pe_load_forms(resource);
    for (int i = 0; i < s_count; ++i) {
        s_roster[i] = resource;
        s_entrance[i].pose = s_entrance[i].wake = -1;
        s_entrance[i].loop = 0;
    }
    s_armed = 1;
}

/* Where each roster enemy stood beside Aya in the imported room (PE field units from her), so
 * the battle opens with them there instead of in a row ahead of her. */
static struct { int set; double dx, dz; int slot, has_slot; } s_start[PE_FOES_MAX];

void pe_enemy_battle_set_start(int i, double dx, double dz) {
    if (i < 0 || i >= PE_FOES_MAX) return;
    s_start[i].set = 1, s_start[i].dx = dx, s_start[i].dz = dz;
}

/* A room slot's own walking pace in field units a frame (0: its pack's speed). Kept across battles
 * (a slot's pace is its kind's); a new room's enemies set theirs. */
static double s_slot_speed[32];

void pe_enemy_battle_set_slot_speed(int slot, double speed) {
    if ((unsigned)slot < 32) s_slot_speed[slot] = speed;
}

void pe_enemy_battle_set_room_slot(int i, int slot) {
    if (i < 0 || i >= PE_FOES_MAX) return;
    s_start[i].slot = slot, s_start[i].has_slot = 1;
}

static PeAttackPace s_attack_pace;
void pe_enemy_battle_set_gap(unsigned ticks) {
    s_attack_pace = (PeAttackPace){.gap = ticks};
}

void pe_enemy_battle_begin_roster(void) {
    if (s.active) return;
    memset(s_start, 0, sizeof s_start);
    s_armed = 0;
    s_count = 0;
    s.foes = s.placed_foes = 0;
    s_send_away = 1;
    pe_free_resources();
}

int pe_enemy_battle_add_pack(const char *pack, const char *entrance, const char *room_move, int follow_forms) {
    if (s.active || s_count >= PE_FOES_MAX) return 0;
    char dir[1200];
    const int written = snprintf(dir, sizeof dir, "%s/%s", s_dir, pack);
    if (written < 0 || (size_t)written >= sizeof dir) return 0;
    PeBattlePack *resource = pe_load(dir);
    if (!resource) return 0;
    if (follow_forms) pe_load_forms(resource);
    s_entrance[s_count].pose = entrance ? pe_enemy_pack_anim(&resource->pack, entrance) : -1;
    s_entrance[s_count].wake = -1;
    s_entrance[s_count].loop = 0;
    if (s_entrance[s_count].pose >= 0) {
        char wake[sizeof resource->pack.anim[0].name];
        const int written = snprintf(wake, sizeof wake, "%s" PE_IMP_ENEMY_WAKE_SUFFIX, entrance);
        if (written >= 0 && (size_t)written < sizeof wake)
            s_entrance[s_count].wake = pe_enemy_pack_anim(&resource->pack, wake);
    }
    const char *move_name = room_move ? strrchr(room_move, '/') : NULL;
    if (move_name) {
        char store[1100], why[160], name[24];
        snprintf(name, sizeof name, "feeding_%s", move_name + 1);
        int pose = pe_enemy_pack_anim(&resource->pack, name);
        PeImpAnimation moves;
        if (pose < 0 && !pe_mod_path(store, sizeof store, "import/store") &&
            !pe_imp_catalog_animation(store, room_move, &moves, why, sizeof why)) {
            pose = pe_enemy_add_room_move(&resource->pack, &moves, 0, name);
            pe_imp_animation_free(&moves);
        }
        if (pose >= 0) {
            s_entrance[s_count].pose = pose;
            s_entrance[s_count].wake = -1;
            s_entrance[s_count].loop = 1;
        }
    }
    s_roster[s_count++] = resource;
    s_armed = 1;
    return 1;
}

void pe_enemy_battle_arm_summon(int parent, const char *offspring, int kind, unsigned move) {
    if (!s_armed || s.active || parent < 0 || parent >= s_count || s_count >= PE_FOES_MAX) return;
    PeEnemyPack *pack = &s_roster[parent]->pack;
    char store[1100], asset[sizeof pack->source + sizeof "/moves"], why[160];
    PeImpAnimation moves;
    snprintf(asset, sizeof asset, "%s/moves", pack->source);
    if (pe_mod_path(store, sizeof store, "import/store") ||
        pe_imp_catalog_animation(store, asset, &moves, why, sizeof why)) return;
    const int anim = pe_enemy_add_room_move(pack, &moves, move, "summon");
    pe_imp_animation_free(&moves);
    if (anim < 0) return;
    const size_t length = strlen(offspring);
    for (int i = 0; i < s_count; ++i) {
        const char *source = s_roster[i]->pack.source;
        if (!strncmp(source, offspring, length) && (source[length] == '\0' || source[length] == '-')) {
            s_summon.offspring = s_roster[i];
            break;
        }
    }
    if (!s_summon.offspring) s_summon.offspring = pe_load_form(offspring);
    s_summon.parent = parent;
    s_summon.kind = kind;
    s_summon.anim = anim;
}

unsigned pe_enemy_battle_defeated_mask(void) {
    unsigned defeated = 0;
    for (int i = 0; i < s.placed_foes; i++)
        if (s.foe[i].dead) defeated |= 1u << i;
    return defeated;
}

void pe_enemy_battle_arm_canister(void) { s_canister_armed = 1; }
void pe_enemy_battle_arm_launcher(void) { s_launcher_armed = 1; }
int pe_enemy_battle_canister_detonated(void) { return s.canister_detonated; }
int pe_enemy_battle_joined(void) { return s.active && s.joined; }

/* A battle started where Aya is, without a room battle (no spot, no room enemies): the steps of
 * the game's battle-entry opcode 85 (Boot_MemCardStepInit, phases 0 and 0x37..0x3B), here instead
 * of in a room script, which the opcode rewinds to run again. The room script before it only
 * plays its sounds and wakes its own enemies, which a battle of imported enemies doesn't want. */
static int s_here_phase = -1, s_here_mode, s_here_direct;
/* The room's own actors when the battle started here (its people): not in the battle, so not drawn
 * in front of the imported room's picture. Aya, the battle's own and the imported enemies are. */
#define PE_HERE_HIDDEN_MAX 64
static const FieldActor *s_here_hidden[PE_HERE_HIDDEN_MAX];
static int s_here_hidden_n, s_here_seen;

int pe_enemy_battle_start_here(int mode) {
    if (s_here_phase >= 0 || s.active) return -1;
    if (s_armed && !pe_texture_load(s_roster[0])) return -1;     /* no room enemies to fall back on */
    s_here_phase = 0, s_here_mode = mode;
    s_here_direct = 1;
    s_here_hidden_n = s_here_seen = 0;
    for (const FieldActor *a = g_FieldActorListHead; a && s_here_hidden_n < PE_HERE_HIDDEN_MAX; a = a->next)
        if (a != g_PlayerEntity) s_here_hidden[s_here_hidden_n++] = a;
    return 0;
}

int pe_enemy_battle_here_step(void) {
    Pe1GameState *base = &g_GameState;
    int status;
    for (;;) switch (s_here_phase) {
    case 0:
        base->flags |= 0x800000;
        if (base->story_day_flags & 3) return 0;             /* the game is still busy: next frame */
        s_here_phase = 0x37;
        break;
    case 0x37:
        if (!(base->flags & 0x400000)) MemCard_InitSlotState();
        s_here_phase = 0x38;
        break;
    case 0x38:
        if ((status = CdRom_StepReadState(1)) < 0) goto failed;
        if (status == 1) return 0;                            /* still reading the battle's data */
        if (!(base->flags & 0x400000)) Menu_SaveBgStartFadeOut();
        s_here_phase = 0x39;
        break;
    case 0x39:
        if ((status = Asset_LoadTimTextures(1)) < 0) goto failed;
        if (status == 1) return 0;
        s_here_phase = 0x3A;
        break;
    case 0x3A:
        g_GameStateFlags |= 2;
        Battle_StartEncounter(s_here_mode);
        s_here_phase = 0x3B;
        return 0;
    case 0x3B:
        if (base->story_day_flags & 3) return 0;
        base->flags &= ~0x800000u;
        s_here_phase = -1;
        return 1;
    default:
        return -1;
    }
failed:
    base->flags &= ~0x800000u;
    s_here_phase = -1;
    s_here_direct = 0;
    return -1;
}
void pe_enemy_battle_disarm(void) { s_armed = s_canister_armed = s_launcher_armed = 0; }

/* ---- actors ---- */

static int pe_actor_live(const PeFoe *f) {
    FieldActor *a;
    if (!f->actor) return 0;
    for (a = g_FieldActorListHead; a; a = a->next)
        if (a == f->actor) return a->type_id == PE_FOE_TYPE && a->field_sfx_id == f->serial;
    return 0;
}

static EnemyCombatant *pe_core(const PeFoe *f) {
    return pe_actor_live(f) ? (EnemyCombatant *)f->actor->state : NULL;
}

static PeFoe *pe_foe_of(const void *actor) {
    for (int i = 0; i < s.foes; ++i)
        if (s.foe[i].actor == actor && pe_actor_live(&s.foe[i])) return &s.foe[i];
    return NULL;
}

static int pe_is_room_enemy(FieldActor *a) {
    if (a == g_PlayerEntity || !a->state || a->type_id == PE_FOE_TYPE) return 0;
    for (int i = 0; i < 7; ++i)
        if (g_BattleEnemySlots[i].active && a->state == (void *)&g_BattleEnemySlots[i].combatant) return 1;
    return 0;
}

/* A new actor at the end of the list, like Scene_LoadMap's but with no model, script or callbacks. */
static FieldActor *pe_new_actor(void) {
    FieldActor *a = g_EntityFreeListHead, *t;
    if (!a) return NULL;
    g_EntityFreeListHead = a->next;
    memset(a, 0, sizeof *a);
    for (t = g_FieldActorListHead; t && t->next; t = t->next) {}
    a->prev = t;
    if (t) t->next = a;
    else g_FieldActorListHead = a;
    g_EntityFreePoolCount++;
    a->type_id = PE_FOE_TYPE;
    a->flags = 0x10000000 | 0x20;   /* 0x20: no hit-sphere pairs (it has no model parts) */
    a->move_factor = 0x50000;
    a->move_speed = 0x1000;
    a->pad_010 = 0xC8;
    a->field_sfx_id = (unsigned short)g_EntitySerialCounter++;
    a->shadow_intensity = 0x80;
    return a;
}

static void pe_set_anim(PeFoe *f, int role, int anim) {
    if (anim < 0) anim = f->resource->pack.role[PE_ANIM_IDLE];
    if (f->role == role && f->anim == anim) return;
    f->role = role;
    f->anim = anim;
    f->frame = 0;
    f->event_frame = -1;
    f->travel_at = -1;
    f->seen |= 1u << role;
}

/* The anim's sound events from the last frame run up to `to` (wrapping when it loops), on the
 * audio service's effect voices (pe_assets): footsteps, swings. Silent without the service. */
static int pe_play_sound(PeFoe *f, unsigned sound) {
    const PeEnemyPack *pack = &f->resource->pack;
    if (!sound || sound >= (unsigned)pack->sounds || !pack->sound[sound].pcm || pack->sound[sound].frames <= 1) return 0;
    static const PeAudioApi *audio;
    if (!audio) {
        const PeAudioApi *a = pe_service_get("audio", 1);
        if (a && a->struct_size >= sizeof *a && a->play_effect) audio = a;
    }
    f->sounds++;
    if (audio) audio->play_effect(pack->sound[sound].pcm, (uint32_t)pack->sound[sound].frames,
                                  (uint32_t)pack->sound[sound].rate, 1.0f);
    return 1;
}

static void pe_play_events(PeFoe *f, int to) {
    const PeEnemyPack *pack = &f->resource->pack;
    const PeEnemyAnim *an = &pack->anim[f->anim];
    if (!an->event || to == f->event_frame) return;
    for (int guard = 0, k = f->event_frame; guard < an->frames && k != to; guard++) {
        k = k + 1 >= an->frames ? 0 : k + 1;
        if (pe_play_sound(f, an->event[k] & PE_ENEMY_EVENT_SOUND) && f->anim == pack->role[PE_ANIM_DIE])
            pe_mod_log(MOD_ID, "battle: %s played its death cue", pack->name);
    }
    f->event_frame = to;
}

static int pe_angle_to(const FieldActor *from, const FieldActor *to) {
    double dx = (to->pos_x - from->pos_x) / 65536.0, dz = (to->pos_z - from->pos_z) / 65536.0;
    if (dx == 0 && dz == 0) return from->rot_y & 0xFFF;
    return (int)lrint(atan2(dx, dz) * 4096.0 / (2 * PE_PI)) & 0xFFF;
}

static double pe_dist(const FieldActor *a, const FieldActor *b) {
    double dx = (b->pos_x - a->pos_x) / 65536.0, dz = (b->pos_z - a->pos_z) / 65536.0;
    return sqrt(dx * dx + dz * dz);
}

static int pe_turn_diff(int from, int to) { return ((to - from + 0x800) & 0xFFF) - 0x800; }

static int pe_reach(const PeEnemyPack *pack, int attack) {
    return pack->attack[attack].range ? pack->attack[attack].range : pack->radius * 4;
}

/* Where Aya aims and where hits and numbers show: its middle, at its body size. */
static void pe_place_targets(PeFoe *f) {
    FieldActor *a = f->actor;
    const int height = f->resource->height, radius = f->resource->pack.radius;
    RenderObjectEntity *o = &a->render_object;
    const int x = a->pos_x >> 16, y = (a->pos_y >> 16) - f->lift, z = a->pos_z >> 16;
    o->target_x = (s16)x;
    o->target_y = (s16)(y - height * 6 / 10);
    o->target_z = (s16)z;
    o->hit_cylinder.value0 = (s16)x;
    o->hit_cylinder.value1 = (s16)y;
    o->hit_cylinder.value2 = (s16)z;
    o->hit_cylinder.radius = (s16)radius;
    o->hit_body.value0 = (s16)x;
    o->hit_body.value1 = (s16)(y - height / 2);
    o->hit_body.value2 = (s16)z;
    o->hit_body.radius = (s16)radius;
}

static void pe_set_combat_stats(EnemyCombatant *core, const PeEnemyPack *pack) {
    core->hpAlive = core->hpAliveCap = core->previousHP = pack->hp;
    core->defense = (u16)(pack->defense >= 0 ? pack->defense : 0);
    core->chargeStep = (u16)pack->charge;
    core->hpMirror = (u16)(pack->exp > 0xFFFF ? 0xFFFF : pack->exp);
}

/* RE play's combat tuning (per-stage HP/EXP scaling) + Easy life share. */
static void pe_scale_life(PeFoe *f) {
    const PeRePlayApi *api = pe_service_get(RE_PLAY_SERVICE, RE_PLAY_SERVICE_VERSION);
    EnemyCombatant *core = pe_core(f);
    if (f->room_slot < 0 || !core || !api) return;
    if (api->struct_size >= offsetof(PeRePlayApi, battle_foe_tuning) + sizeof api->battle_foe_tuning &&
        api->battle_foe_tuning) {
        int hp = core->hpAlive, exp = core->hpMirror;
        api->battle_foe_tuning((uint8_t)f->room_slot, hp, exp, &hp, &exp);
        if (hp > 0) {
            core->hpAlive = core->hpAliveCap = core->previousHP = hp;
            f->last_hp = hp;
        }
        if (exp > 0) core->hpMirror = (u16)(exp > 0xFFFF ? 0xFFFF : exp);
    }
    if (api->struct_size < offsetof(PeRePlayApi, battle_foe_life_percent) + sizeof api->battle_foe_life_percent ||
        !api->battle_foe_life_percent) return;
    const int pct = api->battle_foe_life_percent((uint8_t)f->room_slot);
    if (pct == 100 || pct <= 0) return;
    int hp = (int)(((long long)core->hpAlive * pct + 50) / 100);
    if (hp < 1) hp = 1;
    core->hpAlive = core->hpAliveCap = core->previousHP = hp;
    f->last_hp = hp;
}

/* Its kind's habit, at the room's scale. */
static void pe_bind_kind(PeFoe *f, int kind) {
    const PeRePlayApi *api = pe_service_get(RE_PLAY_SERVICE, RE_PLAY_SERVICE_VERSION);
    f->kind = kind;
    f->habit = pe_habit_of(kind);
    f->per = api && api->struct_size >= offsetof(PeRePlayApi, units_per_pe_unit) + sizeof api->units_per_pe_unit &&
             api->units_per_pe_unit ? api->units_per_pe_unit() : 0;
    f->reach_pe = f->habit && f->habit->reach && f->per > 0 ? f->habit->reach / f->per : 0;
}

/* Apply the room's combat rules to initial actors and reinforcements alike. */
static void pe_bind_room_slot(PeFoe *f, int room_slot) {
    const PeRePlayApi *api = pe_service_get(RE_PLAY_SERVICE, RE_PLAY_SERVICE_VERSION);
    f->room_slot = room_slot;
    pe_bind_kind(f, api && api->battle_foe_kind ? api->battle_foe_kind((uint8_t)room_slot) : -1);
    if (f->habit) pe_mod_log(MOD_ID, "battle: room slot %d fights as RE2's %s", room_slot, f->habit->name);
    pe_scale_life(f);
    f->mount = pe_imp_enemy_move_hints(f->resource ? f->resource->pack.source : NULL).mount;
    EnemyCombatant *core = pe_core(f);
    if (f->mount.seats > 0 && f->mount.unhurt && core) {
        core->hpAlive = core->hpAliveCap = core->previousHP = PE_UNHURT_HP;
        f->last_hp = PE_UNHURT_HP;
    }
}

static int pe_foe_slot_free(const PeFoe *f) {
    return f->dead && (!f->actor || !pe_core(f) || (f->actor->flags & 0x10));
}

static int pe_alloc_foe_slot(void) {
    if (s.foes < PE_FOES_MAX) return s.foes;
    for (int i = 0; i < s.foes; i++)
        if (pe_foe_slot_free(&s.foe[i])) return i;
    return -1;
}

static int pe_spawn(PeBattlePack *resource, int entrance, int wake, int loop, int x, int y, int z) {
    const PeEnemyPack *pack = &resource->pack;
    const int idx = pe_alloc_foe_slot();
    FieldActor *a, *aya = g_PlayerEntity;
    EnemyCombatant *core;
    if (idx < 0 || !(a = pe_new_actor())) return 0;
    PeFoe *f = &s.foe[idx];
    a->pos_x = a->base_x = x;
    a->pos_y = a->base_y = y;
    a->pos_z = a->base_z = z;
    a->rot_y = (short)(aya ? pe_angle_to(a, aya) : 0);
    /* the floor under it, for the game's wall and floor checks when it moves; none found
     * (off the room's floor): it keeps out of those checks */
    Entity_FindFloor((BattleEntity *)a);
    if (!a->collision_face) a->flags |= 0x80;
    Entity_AllocSlot((BattleEntity *)a);
    if (!(core = (EnemyCombatant *)a->state)) {   /* all 7 enemy places taken */
        a->flags |= 0x10;
        return 0;
    }
    pe_set_combat_stats(core, pack);
    core->deathAssetEnabled = 0;
    core->deathAnimFrame = 0;
    core->effect = &core->records[0];
    core->effect->state = 0;
    memset(f, 0, sizeof *f);
    memset(s_flecks[f - s.foe], 0, sizeof s_flecks[0]);
    f->room_slot = -1;
    f->kind = -1;
    f->actor = a;
    f->resource = resource;
    f->serial = a->field_sfx_id;
    f->role = -1;
    f->last_hp = pack->hp;
    f->wake_anim = wake;
    f->entrance_loop = loop;
    if (entrance >= 0) {
        pe_set_anim(f, ROLE_ENTRANCE, entrance);
        f->entrance_frames = loop ? 90 : 24;
        pe_mod_log(MOD_ID, "battle: %s starts with %s", pack->name, pack->anim[entrance].name);
    } else {
        pe_set_anim(f, PE_ANIM_IDLE, pack->role[PE_ANIM_IDLE]);
    }
    pe_place_targets(f);
    if (idx == s.foes) s.foes++;
    pe_mod_log(MOD_ID, "battle: %s joins at %d,%d (slot %d, enemy place bit %d, hp %d%s)", pack->name, x >> 16, z >> 16,
               idx, core->slotBit, pack->hp, a->collision_face ? "" : ", no floor found");
    return idx + 1;
}

/* A room enemy out of the battle, as if never there: no EXP, no death steps. One already at 0 HP
 * (beaten before the room's enemies went, as by Cheats > Win this battle during an opening) is
 * left to the game's death steps: the last of those checks for the victory. */
static void pe_send_away(FieldActor *a) {
    EnemyCombatant *core = (EnemyCombatant *)a->state;
    FieldActor *c;
    if ((int)core->hpAlive <= 0) return;
    if (!(a->flags & 0x2000)) g_BattleLiveEnemyCount--;
    core->hpAlive = 0;
    a->flags |= 0x10;   /* freed at the end of the frame, with its scripts and parts */
    for (c = g_FieldActorListHead; c; c = c->next)
        if (c->parent == a) c->flags |= 0x10;
    Battle_SlotFree((BattleEntity *)a);
    s.sent_away++;
}

/* Let go of any pack whose foes have all finished dying and been freed by PE, so a long battle's
 * later enemies find room. */
static void pe_release_dead_packs(void) {
    for (int i = 0; i < s_resource_count; ++i) {
        PeBattlePack *r = &s_resources[i];
        int live = 0;
        if (!pe_tex_held(&r->texture)) continue;
        for (int f = 0; f < s.foes && !live; ++f) live = s.foe[f].resource == r && pe_actor_live(&s.foe[f]);
        if (live) continue;
        pe_texture_release(r);
        pe_mod_log(MOD_ID, "battle: %s texture released", r->pack.name);
    }
}

/* ---- the battle ---- */

static void pe_spawn_opening(int early) {
    FieldActor *a, *first = NULL, *aya = g_PlayerEntity;
    int x, y, z, i, count = 0;
    s.joined = 1;
    if (!aya) return;
    while (count < s_count && pe_texture_load(s_roster[count])) ++count;
    if (!count) {   /* nobody can come: the room's enemies stay and fight */
        pe_mod_log(MOD_ID, "battle: no foe joined for %s", s_roster[0]->pack.name);
        s.stay = 1;
        pe_toast("No texture memory for the imported enemy: the room's own fight.");
        return;
    }
    s.away_later = s_send_away && early;
    for (a = g_FieldActorListHead; a; a = a->next)
        if (pe_is_room_enemy(a) && !(a->flags & 0x4000) && ((EnemyCombatant *)a->state)->hpAlive > 0) {
            if (!first) first = a;
            s.room_enemies++;
        }
    if (first) { x = first->pos_x; y = first->pos_y; z = first->pos_z; }
    else {   /* no room enemy to stand by: in front of Aya */
        x = aya->pos_x + (int)(sin(aya->rot_y * 2 * PE_PI / 4096.0) * 2000.0 * 65536.0);
        y = aya->pos_y;
        z = aya->pos_z + (int)(cos(aya->rot_y * 2 * PE_PI / 4096.0) * 2000.0 * 65536.0);
    }
    if (s_send_away && !s.away_later)
        for (a = g_FieldActorListHead; a; a = a->next)
            if (pe_is_room_enemy(a)) pe_send_away(a);
    int radius = 0;
    for (i = 0; i < count; ++i)
        if (s_roster[i]->pack.radius > radius) radius = s_roster[i]->pack.radius;
    for (i = 0; i < count; ++i) {
        PeBattlePack *resource = s_roster[i];
        /* more than one: side by side across Aya's view of the spot; beside the room's enemy
         * when it stays */
        const double ang = atan2((x - aya->pos_x) / 65536.0, (z - aya->pos_z) / 65536.0) + PE_PI / 2;
        double side = (i - (count - 1) / 2.0) * (radius * 3.0);
        if ((!s_send_away || s.away_later) && first) side += radius * 3.0;
        int fx = x + (int)(sin(ang) * side * 65536.0), fz = z + (int)(cos(ang) * side * 65536.0);
        if (s_start[i].set)
            fx = aya->pos_x + (int)(s_start[i].dx * 65536.0), fz = aya->pos_z + (int)(s_start[i].dz * 65536.0);
        const int spawned = pe_spawn(resource, s_entrance[i].pose, s_entrance[i].wake, s_entrance[i].loop, fx, y, fz);
        if (!spawned) break;
        if (s_start[i].has_slot) pe_bind_room_slot(&s.foe[spawned - 1], s_start[i].slot);
    }
    s.placed_foes = s.foes;
    if (!s.foes) {
        pe_mod_log(MOD_ID, "battle: no foe joined for %s", s_roster[0]->pack.name);
    } else if (s.canister_exposed) {
        pe_toast("The Alligator has the canister. Shoot it.");
    }
}

static void pe_join(int early) {
    pe_spawn_opening(early);
    const PeRePlayApi *api = pe_service_get(RE_PLAY_SERVICE, RE_PLAY_SERVICE_VERSION);
    if (!api || api->struct_size < offsetof(PeRePlayApi, battle_handoff) + sizeof api->battle_handoff ||
        !api->battle_handoff) return;
    /* The opening loop stops at the first texture or actor allocation failure.
     * Resolve every requested slot, including the unspawned tail. */
    for (int i = 0; i < s_count; ++i) {
        if (!s_start[i].has_slot) continue;
        const uint8_t slot = (uint8_t)s_start[i].slot;
        if (i < s.placed_foes && s.foe[i].room_slot == slot)
            api->battle_handoff(slot, 1);
        else if (api->battle_reject)
            api->battle_reject(slot);
    }
}

static void pe_begin(void) {
    memset(&s, 0, sizeof s);
    s.active = 1;
    s.react.strike = s.react.blow = s.react.killer = s.react.killer_blow = -1;
    s.canister_exposed = s_canister_armed;
    if (s_here_direct) {        /* no room enemies to take their places and start the clock: now */
        s_here_direct = 0;
        s.direct = 1;
        g_BattleEnemyEscapeFlag = 1;
    }
    s.launcher = s_launcher_armed ? LAUNCHER_WAITING : LAUNCHER_NONE;
    s_canister_armed = s_launcher_armed = 0;
}

static void pe_tell_free(void);

static void pe_end(const char *why) {
    int beaten = 0, i;
    if (!s.active) return;
    if (s.react.shown) {        /* she's free of the battle's clips */
        pe_tell_free();
    }
    for (i = 0; i < s.foes; ++i) {
        PeFoe *f = &s.foe[i];
        if (pe_actor_live(f)) {   /* still standing (Aya ran, or lost): out with the battle */
            f->actor->flags |= 0x10;
            if (f->actor->state) Battle_SlotFree((BattleEntity *)f->actor);
        }
        beaten += f->dead;
    }
    for (i = 0; i < s_resource_count; ++i) pe_texture_release(&s_resources[i]);
    snprintf(s.result, sizeof s.result, "%s %s (beaten %d of %d)",
             s_resource_count == 1 ? s_roster[0]->pack.name : "Room enemies", why, beaten, s.foes);
    pe_mod_log(MOD_ID, "battle over: %s", s.result);
    s.active = 0;
}

static int pe_transform(PeFoe *f, EnemyCombatant *core) {
    PeBattlePack *old = f->resource, *next = old->next;
    if (!next || f->forms >= PE_FORMS_MAX - 1) return 0;
    if (!pe_texture_load(next)) return 0;    /* (the old form's goes with pe_release_dead_packs) */
    ++f->forms;
    f->resource = next;
    f->attack = f->stagger = f->entrance_frames = 0;
    f->wake_anim = -1;
    f->last_hp = next->pack.hp;
    pe_set_combat_stats(core, &next->pack);
    pe_scale_life(f);
    core->coreFlags &= 0x7FFFFFFFu;
    core->atbCharge = 0;
    pe_set_anim(f, PE_ANIM_IDLE, next->pack.role[PE_ANIM_IDLE]);
    pe_place_targets(f);
    pe_mod_log(MOD_ID, "battle: %s transforms into %s (form %d, hp %d)", old->pack.name, next->pack.name,
               f->forms + 1, core->hpAlive);
    return 1;
}

/* Keep the actor's floor anchor for the native wall checks. Rendering and targeting
 * use the same height, including the approach to a strike and the fall on death. */
static void pe_step_lift(PeFoe *f, const FieldActor *aya, int hp) {
    const int cruise = f->resource->pack.altitude;
    int target = cruise;
    int step = 12;
    if (hp <= 0) {
        target = 0;
        step = 30;
    } else if (f->attack && cruise) {
        const int floor_delta = aya ? (f->actor->pos_y >> 16) - (aya->pos_y >> 16) : 0;
        target = floor_delta + 300 - f->resource->height / 2;
        target = target < 0 ? 0 : target > cruise ? cruise : target;
        const int hit = f->attack <= f->resource->pack.attacks ? f->resource->pack.attack[f->attack - 1].hit : 0;
        const int swoop = hit > 0 && cruise > target ? (cruise - target + hit - 1) / hit : 24;
        step = swoop > 24 ? swoop : 24;
    }
    const int delta = target - f->lift;
    f->lift += delta < -step ? -step : delta > step ? step : delta;
}

/* The foe `f` rides on (PeFoe.mount: one of the parent's kind standing seat + 1 places before it in the
 * room's list), with its seat; NULL when its parent isn't in this fight (it stays where it stands). */
static PeFoe *pe_mount_parent(const PeFoe *f, int *seat) {
    if (f->mount.seats <= 0 || f->room_slot < 0) return NULL;
    for (int i = 0; i < s.foes; ++i) {
        PeFoe *g = &s.foe[i];
        const int n = f->room_slot - g->room_slot - 1;
        if (g == f || g->room_slot < 0 || g->kind < 0 || (unsigned)g->kind != f->mount.parent || !g->resource) continue;
        if (n < 0 || n >= f->mount.seats || n >= PE_IMP_ENEMY_SEATS) continue;
        *seat = n;
        return g;
    }
    return NULL;
}

/* An unhurt rider's life comes back before its turn, so a shot never hurts it (its source gives it none). */
static void pe_keep_unhurt(PeFoe *f) {
    EnemyCombatant *core = pe_core(f);
    if (f->mount.seats <= 0 || !f->mount.unhurt || f->dead || !core || (int)core->hpAlive >= f->last_hp) return;
    core->hpAlive = f->last_hp;
}

/* Each rider stands where its seat on its parent's part is on the parent's frame now (in the parent's
 * own axes, turned by its facing), at its height; when the parent dies or goes, an unhurt rider goes
 * with it, as nothing to beat. */
static void pe_step_mounts(void) {
    for (int i = 0; i < s.foes; ++i) {
        PeFoe *f = &s.foe[i];
        int seat = -1;
        if (f->dead || !pe_actor_live(f)) continue;
        PeFoe *parent = pe_mount_parent(f, &seat);
        if (!parent) continue;
        const EnemyCombatant *pc = pe_core(parent);
        if (parent->dead || !pe_actor_live(parent) || !pc || (int)pc->hpAlive <= 0) {
            if (!f->mount.unhurt) continue;
            pe_mod_log(MOD_ID, "battle: room slot %d goes with room slot %d", f->room_slot, parent->room_slot);
            pe_send_away(f->actor);
            f->dead = 1;
            continue;
        }
        const PeEnemyPack *pack = &parent->resource->pack;
        double p[3];
        if (pe_enemy_seat_point(pack, parent->anim, (int)parent->frame, f->mount.part, f->mount.seat[seat],
                                parent->per > 0 ? 1.0 / parent->per : 0, p)) continue;
        const FieldActor *pa = parent->actor;
        FieldActor *a = f->actor;
        const double yaw = ((pa->rot_y + pack->yaw) & 0xFFF) * 2 * PE_PI / 4096.0, cy = cos(yaw), sy = sin(yaw);
        a->pos_x = pa->pos_x + (int)lrint((cy * p[0] + sy * p[2]) * 65536.0);
        a->pos_z = pa->pos_z + (int)lrint((-sy * p[0] + cy * p[2]) * 65536.0);
        a->pos_y = pa->pos_y;
        f->lift = parent->lift - (int)lrint(p[1]);
        pe_place_targets(f);
    }
}

static void pe_summon(PeFoe *parent) {
    PeBattlePack *offspring = s_summon.offspring;
    s_summon.offspring = NULL;
    if (!pe_texture_load(offspring)) return;
    const FieldActor *a = parent->actor;
    const double angle = (a->rot_y + 768) * 2 * PE_PI / 4096.0;
    const double offset = (parent->resource->pack.radius + offspring->pack.radius) * 65536.0;
    const int born = pe_spawn(offspring, -1, -1, 0, a->pos_x + (int)(sin(angle) * offset), a->pos_y,
                              a->pos_z + (int)(cos(angle) * offset));
    if (born) {
        PeFoe *f = &s.foe[born - 1];
        EnemyCombatant *core = pe_core(f);
        pe_bind_kind(f, s_summon.kind);
        /* no room slot to tune its life by: as much as one of its kind which has one */
        for (int i = 0; core && i < s.foes; ++i) {
            const PeFoe *kin = &s.foe[i];
            const EnemyCombatant *from = kin->resource == offspring && kin->room_slot >= 0 && kin->actor ? pe_core(kin) : NULL;
            if (!from || from->hpAliveCap <= 0) continue;
            core->hpAlive = core->hpAliveCap = core->previousHP = from->hpAliveCap;
            f->last_hp = from->hpAliveCap;
            break;
        }
        pe_mod_log(MOD_ID, "battle: %s summoned %s", parent->resource->pack.name, offspring->pack.name);
    }
}


/* ---- Habits by kind (PeHabit): RE-Play's own code, driven by RE2's numbers ----
 * Reach and facing decide when it attacks, a blow takes RE2's share of Aya's life, a hold keeps her in
 * front of it and bites on RE2's frame. Blood flecks stand in for RE2's own blood effect, which runs in
 * the room's effect pool and not in a battle. */

static double pe_fleck_rand(void) {             /* 0..1, a private sequence: the game's own isn't touched */
    s_fleck_seed = s_fleck_seed * 1664525u + 1013904223u;
    return (s_fleck_seed >> 8) / 16777216.0;
}

static void pe_bleed(PeFoe *f, int count) {
    PeFleck *fl = s_flecks[f - s.foe];
    const double mid = -f->resource->height * 0.6 + f->lift * 0.0, r = f->resource->pack.radius * 0.4;
    const FieldActor *aya = g_PlayerEntity;
    /* thrown away from Aya, the way the shot went */
    const double away = aya ? atan2((f->actor->pos_x - aya->pos_x) / 65536.0, (f->actor->pos_z - aya->pos_z) / 65536.0) : 0;
    for (int i = 0, made = 0; i < PE_BLOOD_MAX && made < count; i++) {
        if (fl[i].life > 0) continue;
        const double a = away + (pe_fleck_rand() - 0.5) * 2.0, speed = 6.0 + pe_fleck_rand() * 10.0;
        fl[i] = (PeFleck){(pe_fleck_rand() - 0.5) * r, mid - f->lift + (pe_fleck_rand() - 0.5) * r, (pe_fleck_rand() - 0.5) * r,
                          sin(a) * speed, -6.0 - pe_fleck_rand() * 8.0, cos(a) * speed, PE_BLOOD_LIFE};
        made++;
    }
}

static void pe_step_flecks(PeFoe *f) {
    PeFleck *fl = s_flecks[f - s.foe];
    for (int i = 0; i < PE_BLOOD_MAX; i++) {
        if (fl[i].life <= 0) continue;
        fl[i].x += fl[i].vx, fl[i].y += fl[i].vy, fl[i].z += fl[i].vz;
        fl[i].vy += 1.6;                             /* falls (PE's y grows downward) */
        fl[i].vx *= 0.9, fl[i].vz *= 0.9;
        if (fl[i].y > 0) fl[i].y = 0, fl[i].vy = 0, fl[i].vx = fl[i].vz = 0;   /* settles on the floor */
        fl[i].life--;
    }
}

/* The flecks, drawn with the foe: `view` places world points, (x, y, z) is the foe's feet. */
static void pe_draw_flecks(PeFoe *f, const GteMatrix *view, double x, double y, double z) {
    PeFleck *fl = s_flecks[f - s.foe];
    PeF3 *prims = s_fleck_prims[f - s.foe][g_ActiveDrawSlot & 1];
    GteMatrix at;
    for (int r = 0; r < 3; ++r) {
        const double t[3] = {x, y, z};
        double tr = view->t[r];
        for (int c = 0; c < 3; ++c) at.m[r][c] = view->m[r][c], tr += view->m[r][c] * t[c] / 4096.0;
        at.t[r] = (s32)lrint(tr);
    }
    SetRotMatrix(&at);
    SetTransMatrix(&at);
    for (int i = 0, n = 0; i < PE_BLOOD_MAX; i++) {
        if (fl[i].life <= 0) continue;
        const int size = 10, p = (int)fl[i].x, q = (int)fl[i].y, w = (int)fl[i].z;
        const GteShortVector v[3] = {{(s16)(p - size), (s16)q, (s16)w, 0}, {(s16)(p + size), (s16)q, (s16)w, 0},
                                     {(s16)p, (s16)(q - size * 2), (s16)w, 0}};
        int sxy[3], zz = 0, pp, flag, k;
        for (k = 0; k < 3; k++) {
            int d = (int)RotTransPers(&v[k], &sxy[k], &pp, &flag);
            if (d <= 0) break;
            zz += d;
        }
        if (k < 3) continue;
        const int otz = zz / 3 - 2;                  /* just in front of the body it comes from */
        if (otz <= 0 || otz >= 0x1000) continue;
        const int fade = 0x30 + 0x50 * fl[i].life / PE_BLOOD_LIFE;
        PeF3 *prim = &prims[n++];
        RenderNativeTag *entry = &D_800B0E38.ordering[g_ActiveDrawSlot][otz];
        prim->tag.length = 4;
        prim->color = (u32)(fade * 0xC0 >> 7) | (u32)(fade * 0x10 >> 7) << 8 | 0x20u << 24;   /* flat, red */
        prim->xy0 = (u32)sxy[0], prim->xy1 = (u32)sxy[1], prim->xy2 = (u32)sxy[2];
        prim->tag.address = entry->address;
        entry->address = (uintptr_t)&prim->tag;
    }
}

/* The RE2 move of the blow it lands: its blow's, its choice's, or the one its pack's clip came from (a kind
 * with no list of blows: a crow's peck, the adult G's strikes). -1: not known. */
static int pe_blow_move(const PeFoe *f) {
    if (f->blow) return f->blow->move;
    if (f->move >= 0 || f->attack < 1 || !f->resource || f->attack > f->resource->pack.attacks) return f->move;
    return f->resource->pack.attack[f->attack - 1].move;
}

/* A held bite: the same blow through the game's enemy-hit path. */
static void pe_land_blow(PeFoe *f, int power) {
    FieldActor *aya = g_PlayerEntity;
    EnemyCombatant *core = pe_core(f);
    if (!aya || !aya->state || !core) return;
    Combatant *ayc = (Combatant *)aya->state;
    core->effect = &core->records[0];
    core->effect->state = 1;
    core->effect->effectType = 0;
    core->effect->category = 0;
    /* Source-defined damage is applied by the HP hook. Ensure the native
     * defense calculation reaches that hook even for named attacks and bites
     * whose nominal PE power is only 1. */
    if (f->blow_damage && ayc->attributes && !(ayc->stateFlags & 0x200)) {
        const int minimum = (u16)ayc->stat20 / 5 + ayc->attributes->parameterWord.fields.first + 4;
        if (power < minimum) power = minimum;
    }
    core->effect->power = (u16)power;
    core->coreFlags = (core->coreFlags & ~(7u << 21)) | 0x80000000u;
    ayc->stateFlags |= 0x4000;
    f->hits++;
    s.react.hits++;
    if (!f->holding && f->blow_damage >= 0)       /* one that takes no life (poison alone) doesn't move her */
        s.react.strike = (int)(f - s.foe), s.react.strike_blow = pe_blow_move(f);
    f->pending_move = f->move;
    f->pending_blow = pe_blow_move(f);
    f->pending_frames = PE_HIT_PENDING_STEPS;
    int native_slot = -1;
    for (int slot = 0; slot < PE_FOES_MAX; ++slot)
        if (core == &g_BattleEnemySlots[slot].combatant) native_slot = slot;
    pe_mod_log(MOD_ID, "battle: %s impact %s frame %d (battle frame %d, slot %d)",
               f->resource->pack.name, f->resource->pack.anim[f->anim].name,
               (int)f->frame, g_BattleFrameCounter, native_slot);
}

/* RE2's poison (ESP_R.C sets it, PLAYER.C runs it): no life when it lands, then 1 of 200 every 30 frames
 * while she has more than 1, until she's cured; here until the battle ends. */
static void pe_poison(void) {
    if (!s.poisoned) pe_mod_log(MOD_ID, "battle: Aya is poisoned");
    s.poisoned = 1;
}

static void pe_step_poison(void) {
    Combatant *ayc = g_PlayerEntity ? (Combatant *)g_PlayerEntity->state : NULL;
    if (!s.poisoned || !ayc || ayc->curHP <= 1 || g_BattleModeState != 0 || (g_GameStateFlags & (4 | 0x100))) return;
    if (++s.poison_frames < 30) return;
    s.poison_frames = 0;
    long loss = ayc->maxHP ? lround(ayc->maxHP / 200.0) : 1;
    if (loss < 1) loss = 1;
    ayc->curHP = (u16)(ayc->curHP - loss < 1 ? 1 : ayc->curHP - loss);
}

/* Roaches holding on to her now (EM29.C's Hold_num) */
static int pe_clinging(void) {
    int n = 0;
    for (int i = 0; i < s.foes; i++)
        n += s.foe[i].holding && s.foe[i].habit && s.foe[i].habit->cling && !s.foe[i].dead;
    return n;
}

/* Tells RE-Play how Aya stands, for the game's own clips of her (re_play_api.h battle_player_state).
 * 1 while it shows one. */
static void pe_tell_player(const PeRePlayerState *st) {
    const PeRePlayApi *api = pe_service_get(RE_PLAY_SERVICE, RE_PLAY_SERVICE_VERSION);
    s.react.shown = api && api->struct_size >= offsetof(PeRePlayApi, battle_player_state) + sizeof api->battle_player_state &&
                    api->battle_player_state && api->battle_player_state(st);
}

/* Aya's life in thousandths of her most */
static int pe_aya_life1000(void) {
    const Combatant *ayc = g_PlayerEntity ? (const Combatant *)g_PlayerEntity->state : NULL;
    return ayc && ayc->maxHP ? (int)(ayc->curHP * 1000L / ayc->maxHP) : 1000;
}

static void pe_tell_free(void) {
    const PeRePlayerState st = {sizeof st, PE_RE_PLAYER_FREE, -1, 0, 0, -1, s.react.hits, pe_aya_life1000(), 0};
    pe_tell_player(&st);
    s.react.shown = 0;
}

/* Each battle frame: Aya held (by one that holds her up, or ones clinging to her), let go, struck by a
 * blow she lives through (knocked about, down or thrown, as the game's rules show it), killed while
 * held or killed. The foe that held her is remembered from the frame before, since a hold ends on her
 * death (pe_step_hold); one clinging foe taking over from another goes on with the same clip. While the
 * game shows her held up, she faces her holder, or away from it when it took her from behind (more than a
 * quarter turn off her facing when it took hold). Struck, she stays where she stood while the game
 * shows it, and is free once it no longer does; the side it came from as for a hold. */
static void pe_step_reaction(void) {
    FieldActor *aya = g_PlayerEntity;
    const Combatant *ayc = aya ? (const Combatant *)aya->state : NULL;
    if (!ayc) return;
    int held = -1;
    for (int i = 0; i < s.foes && held < 0; i++) {
        const PeFoe *f = &s.foe[i];
        if (f->holding && !f->dead && f->habit && f->actor) held = i;
    }
    int state = s.react.state, foe = s.react.foe, fresh = 0;
    const int strike = s.react.strike, strike_blow = s.react.strike_blow;
    s.react.strike = -1;
    if (ayc->curHP) s.react.killer = s.react.killer_blow = -1;   /* alive, or revived */
    if (!ayc->curHP) {
        if (state != PE_RE_PLAYER_DIED && state != PE_RE_PLAYER_DIED_HELD) {
            state = state == PE_RE_PLAYER_HELD ? PE_RE_PLAYER_DIED_HELD : PE_RE_PLAYER_DIED;
            if (state == PE_RE_PLAYER_DIED) {
                foe = s.react.killer;
                s.react.blow = s.react.killer_blow;
            }
        }
    } else if (held >= 0) {
        state = PE_RE_PLAYER_HELD, foe = held;
    } else if (state == PE_RE_PLAYER_HELD) {
        state = PE_RE_PLAYER_LET_GO;
    } else if (strike >= 0 && strike < s.foes && !(state == PE_RE_PLAYER_STRUCK && s.react.shown)) {
        state = PE_RE_PLAYER_STRUCK, foe = strike, fresh = 1;   /* a new blow starts her reaction again */
        s.react.blow = strike_blow;
    } else if (state != PE_RE_PLAYER_LET_GO && state != PE_RE_PLAYER_STRUCK) {
        state = PE_RE_PLAYER_FREE;   /* back on her feet (revived) */
    }
    if (state == PE_RE_PLAYER_HELD && s.react.state == PE_RE_PLAYER_HELD && foe != s.react.foe &&
        s.react.foe >= 0 && s.react.foe < s.foes && s.foe[s.react.foe].habit && s.foe[s.react.foe].habit->cling &&
        s.foe[foe].habit->cling)
        s.react.foe = foe;
    if (state != s.react.state || foe != s.react.foe || fresh) {
        if (state == PE_RE_PLAYER_HELD || state == PE_RE_PLAYER_STRUCK) {   /* one clinging to her has no side */
            const PeFoe *f = &s.foe[foe];
            const int cling = f->habit && f->habit->cling;
            s.react.behind = !cling && f->actor &&
                             abs(pe_turn_diff(aya->rot_y & 0xFFF, pe_angle_to(aya, f->actor))) > 0x400;
        }
        if (state == PE_RE_PLAYER_STRUCK) s.react.pin_x = aya->pos_x, s.react.pin_z = aya->pos_z;
        if (state != PE_RE_PLAYER_STRUCK && state != PE_RE_PLAYER_DIED) s.react.blow = -1;
        s.react.state = state, s.react.foe = foe, s.react.frames = 0, s.react.presses = 0;
    }
    if (g_FieldPadPressed & PE_PAD_GACHA) s.react.presses++;
    if (state == PE_RE_PLAYER_FREE) {
        if (s.react.shown) {
            pe_tell_free();
        }
        return;
    }
    const PeFoe *f = foe >= 0 && foe < s.foes ? &s.foe[foe] : NULL;
    const PeRePlayerState st = {sizeof st, state, f ? f->room_slot : -1, s.react.behind, (unsigned)s.react.frames,
                                s.react.blow, s.react.hits, pe_aya_life1000(), s.react.presses};
    pe_tell_player(&st);
    if (!s.react.shown && (state == PE_RE_PLAYER_LET_GO || state == PE_RE_PLAYER_STRUCK)) {
        s.react.state = PE_RE_PLAYER_FREE;   /* its clip is over, or the game shows none: she is free */
        pe_tell_free();
    }
    if (s.react.shown && state == PE_RE_PLAYER_STRUCK) aya->pos_x = s.react.pin_x, aya->pos_z = s.react.pin_z;
    if (s.react.shown && state == PE_RE_PLAYER_HELD && f && f->actor && !f->habit->cling)
        aya->rot_y = (pe_angle_to(aya, f->actor) + (s.react.behind ? 0x800 : 0)) & 0xFFF;
    s.react.frames++;
}

/* Only one ground grab can position Aya. Clinging enemies leave her
 * position alone and keep their separate group behavior. */
static int pe_grab_busy(const PeFoe *f) {
    if (!f->habit || !f->habit->hold || f->habit->cling) return 0;
    for (int i = 0; i < s.foes; ++i) {
        const PeFoe *other = &s.foe[i];
        if (other != f && other->holding && other->hold >= 0 && !other->dead &&
            other->habit && !other->habit->cling) return 1;
    }
    return 0;
}

/* A landed hold. A roach that takes hold once three of them have held her for 226 of their frames
 * between them (EM29.C: each holding roach adds 1 a frame while three or more hold; fewer clear it)
 * ends her: the whole of her life. */
static void pe_start_hold(PeFoe *f) {
    if (pe_grab_busy(f)) return;
    const PeHabit *h = f->habit;
    f->hold = h->hold + (h->hold_spread ? (int)(pe_fleck_rand() * (h->hold_spread + 1)) : 0);
    f->holding = 1, f->hold_frame = 0;
    if (!h->cling) {
        /* The grab itself has a visible contact but takes no life. */
        f->blow_damage = -1;
        pe_land_blow(f, 1);
    } else if (s.cling_time >= 226) {
        pe_mod_log(MOD_ID, "battle: the %s have held Aya too long", h->name);
        f->blow_damage = 200;
        pe_land_blow(f, 1);
    }
}

/* Holding Aya: she stays in front of it for the habit's hold (a clinging one leaves her where she is),
 * and it bites on the habit's frame of each round of its attack clip. 1 while it holds. */
static int pe_step_hold(PeFoe *f, const PeEnemyPack *pack, double previous_frame) {
    FieldActor *a = f->actor, *aya = g_PlayerEntity;
    const PeHabit *h = f->habit;
    if (!f->holding) return 0;
    if (!aya || !aya->state || !((Combatant *)aya->state)->curHP) { f->holding = 0; return 0; }
    if (f->hold < 0 || (h->hold_max && f->hold_frame >= h->hold_max)) {
        f->holding = 0;
        f->attack = 0;
        f->move = -1;
        pe_set_anim(f, PE_ANIM_IDLE, pack->role[PE_ANIM_IDLE]);
        return 1;
    }
    if (!h->cling) {
        const double ang = a->rot_y * 2 * PE_PI / 4096.0, arm = pack->radius * 1.6;
        aya->pos_x = a->pos_x + (int)(sin(ang) * arm * 65536.0);
        aya->pos_z = a->pos_z + (int)(cos(ang) * arm * 65536.0);
    } else if (pe_clinging() >= 3) {
        s.cling_time++;
    } else {
        s.cling_time = 0;
    }
    /* Bites reuse the imported attack clip. Its impact marker is the
     * visible contact, whereas the source hold timer belongs to a different
     * motion. Check for that frame across the loop boundary as well. A hold with its own
     * schedule (bite_every) keeps that instead. */
    double bite = h->bite_frame * pack->fps / 30.0;
    if (f->attack > 0 && f->attack <= pack->attacks)
        bite = pack->attack[f->attack - 1].hit;
    const int crossed = h->bite_every ?
                        f->hold_frame >= h->bite_first && (f->hold_frame - h->bite_first) % h->bite_every == 0 :
                        f->frame < previous_frame ? bite > previous_frame || bite <= f->frame :
                        bite > previous_frame && bite <= f->frame;
    if (h->bite_damage && crossed) {
        f->blow_damage = h->bite_damage;
        pe_land_blow(f, 1);
    }
    /* she struggles free: the timer falls each frame, and more on a frame she presses a key that counts */
    const u32 keys = h->hold_keys == PE_KEYS_ANY ? 0xFFFFFFFFu : PE_PAD_GACHA;
    f->hold -= h->hold_fall + ((g_FieldPadPressed & keys) ? h->hold_press : 0);
    f->hold_frame++;
    return 1;
}

/* The habit's numbers for attack clip `c`: its RE2 move's (an old pack, built before the importer kept
 * the moves, has only its first clip's: RE2's own move), NULL for a clip RE2's move isn't known for.
 * Without a list, every clip is the habit's own. */
static const PeBlow *pe_blow_of(const PeFoe *f, const PeEnemyPack *pack, int c) {
    if (!f->habit || !f->habit->blows) return NULL;
    const int move = pack->attack[c].move;
    if (move < 0) return c == 0 ? &f->habit->blows[0] : NULL;
    for (const PeBlow *b = f->habit->blows; b->move >= 0; b++)
        if (b->move == move) return b;
    return NULL;
}

/* How far attack clip `c` reaches (PE field units): its blow's own reach, else the habit's, else what
 * the importer measured */
static double pe_attack_reach(const PeFoe *f, const PeEnemyPack *pack, int c) {
    const PeBlow *b = pe_blow_of(f, pack, c);
    if (b && b->reach && f->per > 0) return b->reach / f->per;
    return f->reach_pe > 0 ? f->reach_pe : pe_reach(pack, c);
}

/* The measured reach is local to the contact pose. A moving clip can start
 * farther away by the distance it will have travelled at that frame. Source
 * rules which already specify the starting reach keep that value. */
static double pe_attack_start_reach(const PeFoe *f, const PeEnemyPack *pack, int c) {
    const double reach = pe_attack_reach(f, pack, c);
    const PeBlow *blow = pe_blow_of(f, pack, c);
    if (f->reach_pe > 0 || (blow && blow->reach && f->per > 0)) return reach;
    return fmax(pack->radius, reach + pe_enemy_attack_advance(pack, c));
}

/* The flinch for a hit: from behind (Aya more than a quarter turn off its facing) its "hurt_back" where
 * RE2 has one, from the front its "hurt" or, half the time, its "hurt_alt" (EM2A.C and EM2B.C pick one
 * of two at random for a hit from the front, and a third for one from behind) */
/* The RE2 weapon number of the gun in Aya's hand (RE-Play's rule for a hit's weapon): a mounted RE2 gun
 * is its own; of Aya's own guns her shotguns count as RE2's shotgun (7), her launchers as its grenade
 * launcher (9) and the rest as its handgun (2). */
static int pe_re2_weapon(void) {
    const ItemDataRecord *gun = pe_equipped(0);
    const PeRePlayApi *api = pe_service_get(RE_PLAY_SERVICE, RE_PLAY_SERVICE_VERSION);
    if (gun && api && api->struct_size >= offsetof(PeRePlayApi, weapon_item) + sizeof api->weapon_item &&
        api->weapon_item) {
        const int item = api->weapon_item(gun);
        if (item > 0 && item < 20) return item;
    }
    return gun && gun->kind == 2 ? 7 : gun && gun->kind == 5 ? 9 : 2;
}

/* A hit that took life: the clip it flinches with, or -1 (its habit's rule says it doesn't). Counts the
 * hit for a PE_FLINCH_COUNT habit even when it then can't flinch. */
static int pe_flinch(PeFoe *f, const PeEnemyPack *pack, int hp) {
    const PeHabit *h = f->habit;
    const FieldActor *aya = g_PlayerEntity;
    const int hurt = pack->role[PE_ANIM_HURT];
    const int back = pe_enemy_pack_anim(pack, "hurt_back"), alt = pe_enemy_pack_anim(pack, "hurt_alt");
    const double alt_chance = h ? h->flinch_alt16 / 16.0 : 0.5;
    if (h && h->flinch == PE_FLINCH_NONE) return -1;
    if (h && h->flinch == PE_FLINCH_WEAPON) {
        const int w = pe_re2_weapon();
        const int k = h->flinch_by_weapon[w];
        if (!k) return -1;
        if (k == 1) return alt >= 0 ? alt : hurt;
    }
    if (h && h->flinch == PE_FLINCH_COUNT) {
        const EnemyCombatant *core = pe_core(f);
        const int cap = core ? core->hpAliveCap : 0;
        const int low = h->flinch_low > 0 && cap > 0 && (long long)hp * h->flinch_life < (long long)h->flinch_low * cap;
        const unsigned char *add = low && h->flinch_add_low ? h->flinch_add_low : h->flinch_add;
        const int w = pe_re2_weapon();
        if (low && h->flinch_low_force && !f->flinch_low_done) {
            f->flinch_low_done = 1;
            f->flinch_count = 50;
        }
        f->flinch_count += w >= 1 && w <= 18 ? add[w - 1] : 0;
        if (f->flinch_timer <= 0) f->flinch_timer = h->flinch_decay;
        if (f->flinch_count < h->flinch_need) return -1;
        f->flinch_count = 0;
        if (low && h->flinch_low_alt) return alt >= 0 ? alt : hurt;
    }
    if (alt >= 0 && h && h->flinch_alt_any && pe_fleck_rand() < alt_chance) return alt;
    if (aya) {
        const int diff = pe_turn_diff(f->actor->rot_y, pe_angle_to(f->actor, aya));
        if (abs(diff) > 0x400) {
            if (back >= 0) return back;
        } else if (alt >= 0 && pe_fleck_rand() < alt_chance) {
            return alt;
        }
    }
    return hurt;
}

/* A PE_FLINCH_COUNT habit's count falls with time, while the battle runs */
static void pe_step_flinch(PeFoe *f) {
    const PeHabit *h = f->habit;
    if (!h || h->flinch != PE_FLINCH_COUNT || !h->flinch_decay || !f->flinch_count) return;
    if (--f->flinch_timer <= 0) {
        f->flinch_count--;
        f->flinch_timer = h->flinch_decay;
    }
}

/* Aya's life as RE2's share of 200 */
static int pe_aya_life200(void) {
    const Combatant *ayc = g_PlayerEntity ? (const Combatant *)g_PlayerEntity->state : NULL;
    return ayc && ayc->maxHP ? (int)(ayc->curHP * 200L / ayc->maxHP) : 200;
}

/* What a landed blow takes: the attack's own numbers, else the habit's */
static void pe_hit_with(PeFoe *f, int power) {
    const PeBlow *b = f->blow;
    if (b && b->poison) pe_poison();
    f->blow_damage = b ? (b->damage ? b->damage : -1) : f->habit ? f->habit->damage : 0;
    if (b && b->damage > 0) f->blow_damage = pe_blow_damage(b, pe_aya_life200());
    pe_land_blow(f, power);
}

/* RE2's blood for a hit, in RE-Play's effect pool at its chest: 1, or 0 when that can't run */
static int pe_blood(PeFoe *f) {
    if (!f->habit || !f->habit->blood || f->per <= 0) return 0;
    const PeRePlayApi *api = pe_service_get(RE_PLAY_SERVICE, RE_PLAY_SERVICE_VERSION);
    if (!api || api->struct_size < offsetof(PeRePlayApi, battle_effect) + sizeof api->battle_effect || !api->battle_effect)
        return 0;
    const FieldActor *a = f->actor, *aya = g_PlayerEntity;
    /* thrown away from Aya, the way the shot went (RE2's turn: 0 faces +x, 4096 a turn) */
    const double away = aya ? atan2((a->pos_z - aya->pos_z) / 65536.0, (a->pos_x - aya->pos_x) / 65536.0) : 0;
    const int dir = (int)lround(-away * 2048 / PE_PI) & 4095;
    const double up = (f->resource->height * 0.7 + f->lift) * f->per;
    return api->battle_effect(a->pos_x / 65536.0, a->pos_z / 65536.0, up, f->habit->blood, dir) == 0;
}

/* Turn toward `want` by up to `step` (4096 a turn) */
static void pe_turn_by(FieldActor *a, int want, int step) {
    const int diff = pe_turn_diff(a->rot_y, want);
    a->rot_y = (short)((a->rot_y + (diff > step ? step : diff < -step ? -step : diff)) & 0xFFF);
}

/* RE2 moves an enemy by its clip's own travel while the clip plays (Mot_play_sp: Spd_get, then
 * Add_speedXZ until the clip ends): the clip's running total since the frame last taken, turned with
 * its facing as its model is drawn */
static void pe_step_travel(PeFoe *f, const PeEnemyPack *pack) {
    FieldActor *a = f->actor;
    const PeEnemyAnim *an = &pack->anim[f->anim];
    const int k = (int)f->frame;
    if (!an->travel || f->leap || k <= f->travel_at || k >= an->frames) return;
    double dx = an->travel[3 * k], dz = an->travel[3 * k + 2];
    if (f->travel_at >= 0) dx -= an->travel[3 * f->travel_at], dz -= an->travel[3 * f->travel_at + 2];
    f->travel_at = k;
    const double yaw = ((a->rot_y + pack->yaw) & 0xFFF) * 2 * PE_PI / 4096.0, cy = cos(yaw), sy = sin(yaw);
    a->base_x = a->pos_x;
    a->base_y = a->pos_y;
    a->base_z = a->pos_z;
    a->pos_x += (int)lrint((cy * dx + sy * dz) * 65536.0);
    a->pos_z += (int)lrint((-sy * dx + cy * dz) * 65536.0);
}

/* Where RE2 body part `part` (the pack's bone) of its pose now stands on the floor (field x, z) */
/* Where body part `part` stands now in the field (x, z), or, with `out_re2`, the point that far (RE2
 * units) out along the part's own x axis, as RE2 reaches out from a part (L_pos_ckXZM). */
static int pe_part_point_xz(const PeFoe *f, const PeEnemyPack *pack, int part, int out_re2, double out[2]) {
    double p[3];
    if (out_re2 && f->per > 0) {
        const double local[3] = {out_re2 / f->per, 0, 0};
        if (pe_enemy_bone_point(pack, f->anim, (int)f->frame, part, local, p)) return -1;
    } else if (pe_enemy_bone_at(pack, f->anim, (int)f->frame, part, p)) {
        return -1;
    }
    const FieldActor *a = f->actor;
    const double yaw = ((a->rot_y + pack->yaw) & 0xFFF) * 2 * PE_PI / 4096.0, cy = cos(yaw), sy = sin(yaw);
    out[0] = a->pos_x / 65536.0 + cy * p[0] + sy * p[2];
    out[1] = a->pos_z / 65536.0 - sy * p[0] + cy * p[2];
    return 0;
}

static int pe_part_xz(const PeFoe *f, const PeEnemyPack *pack, int part, double out[2]) {
    return pe_part_point_xz(f, pack, part, 0, out);
}

static int pe_dir_xz(double fx, double fz, double tx, double tz) {
    return (int)lrint(atan2(tx - fx, tz - fz) * 4096.0 / (2 * PE_PI)) & 0xFFF;
}

/* Whether blow `b` may land on this frame of its clip (pe_blow_window) */
static int pe_blow_window_now(const PeFoe *f, const PeEnemyPack *pack, const PeBlow *b, int count) {
    if (f->anim < 0 || f->anim >= pack->anims) return 0;
    const int hit = f->attack >= 1 && f->attack <= pack->attacks ? pack->attack[f->attack - 1].hit : -1;
    return pe_blow_window(b, &pack->anim[f->anim], (int)f->frame, count, hit);
}

/* Whether blow `b` lands now, on RE2 frame `count` of its clip, by its own test (PeBlow.test). Each
 * tested part's place is kept for the next frame's swing, as RE2 keeps Pold_x and Pold_z. */
static int pe_blow_test(PeFoe *f, const PeEnemyPack *pack, const PeBlow *b, int count, double dist) {
    const FieldActor *a = f->actor, *aya = g_PlayerEntity;
    const int parts[2] = {b->part, b->part2};
    const double bx = a->pos_x / 65536.0, bz = a->pos_z / 65536.0;
    int hit = 0;
    if (b->test == PE_TEST_TOUCH)
        return !f->blow_done && aya && aya->state && pe_aya_life200() > 0 && pe_blow_window_now(f, pack, b, count) &&
               f->per > 0 && dist * f->per < b->near && abs(pe_turn_diff(a->rot_y, pe_angle_to(a, aya))) <= b->cone;
    for (int i = 0; i < 2 && (i == 0 || b->part2); i++) {
        double now[2], old[2];
        if (pe_part_xz(f, pack, parts[i], now)) return 0;
        old[0] = f->part_old_ok ? f->part_old[i][0] : now[0];
        old[1] = f->part_old_ok ? f->part_old[i][1] : now[1];
        f->part_old[i][0] = now[0];
        f->part_old[i][1] = now[1];
        if (hit || f->blow_done || !aya || !aya->state || pe_aya_life200() <= 0 ||
            !pe_blow_window_now(f, pack, b, count) || f->per <= 0)
            continue;
        const double ax = aya->pos_x / 65536.0, az = aya->pos_z / 65536.0;
        if (b->test == PE_TEST_NEAR) {
            hit = hypot(now[0] - ax, now[1] - az) * f->per <= b->near;
            continue;
        }
        const double reach = (hypot(now[0] - bx, now[1] - bz) + hypot(old[0] - bx, old[1] - bz)) * f->per + 500 +
                             (double)b->width * PE_RE2_PLAYER_WIDTH;
        if (dist * f->per >= reach / 2) continue;
        int d0 = pe_dir_xz(bx, bz, old[0], old[1]), d1 = pe_dir_xz(bx, bz, now[0], now[1]);
        if (d1 < d0) { const int t = d0; d0 = d1; d1 = t; }
        d1 = (d1 - d0) & 0xFFF;
        if (d1 >= 0x800) d0 = d1 + d0 - 0x1000, d1 = 0x1000 - d1;
        d0 -= b->near;
        d1 += b->near * 2;
        const int d2 = (pe_dir_xz(bx, bz, ax, az) - d0) & 0xFFF;
        hit = d2 > 0 && d2 < d1;
    }
    f->part_old_ok = 1;
    return hit;
}

/* Whether blow `b` may start now by its own gates: Aya within its face (else the habit's `cone`), reeling
 * or not as its `when` asks (reeling: the battle shows her struck), and its `every` count run out or her
 * life below its `low`. A clip without a blow has only the cone. */
static int pe_blow_may_start(const PeFoe *f, const PeBlow *b, int diff, int cone, int life) {
    if (!b) return abs(diff) < cone;
    if (b->face ? abs(diff) > b->face : abs(diff) >= cone) return 0;
    const int reeling = s.react.state == PE_RE_PLAYER_STRUCK;
    if (b->when == PE_WHEN_REELING && !reeling) return 0;
    if (b->when == PE_WHEN_STEADY && (reeling || s.react.state == PE_RE_PLAYER_HELD)) return 0;
    if (b->every && f->every_left > 0 && !(b->low && life < b->low)) return 0;
    return 1;
}

/* An attack started: a PeBlow.every blow sets its count again, any other counts down toward it */
static void pe_blow_started(PeFoe *f, const PeBlow *b) {
    if (b && b->every) f->every_left = b->every + (int)(pe_fleck_rand() * (b->every_spread + 1));
    else if (f->every_left > 0) f->every_left--;
}

/* Starts RE2 move `move` as an attack: its attack clip, else the named clip its blow gives. 1 if it could. */
static int pe_start_move(PeFoe *f, const PeEnemyPack *pack, int move) {
    const PeBlow *b = f->habit ? f->habit->blows : NULL;
    int c, anim;
    while (b && b->move >= 0 && b->move != move) b++;
    if (!b || b->move < 0) return 0;
    for (c = 0; c < pack->attacks && pack->attack[c].move != move; ++c) {}
    if (c < pack->attacks) anim = pack->attack[c].anim, f->attack = c + 1;
    else if (b->clip && (anim = pe_enemy_pack_anim(pack, b->clip)) >= 0) f->attack = PE_ATTACK_NAMED;
    else return 0;
    f->blow = b;
    f->move = move;
    f->blow_done = 0;
    f->part_old_ok = 0;
    f->attacks_started++;
    pe_blow_started(f, b);
    f->role = -1;
    pe_set_anim(f, ROLE_ATTACK, anim);
    pe_mod_log(MOD_ID, "battle: %s uses its move %d", pack->name, move);
    return 1;
}

/* EM2A.C Em2a_brain, as Mr. X chooses each frame. Its timers: his punches' pause (LRpunch_wait), the
 * long punch's (Cfpunch_wait), the swing's after a swing (Att_w_wait) and the weakened-Aya swing's after
 * he gives it up (Att_c_wait). Not here: below 71 of her life, with a wall close behind her, he swings
 * (RE-Play's battles have no walls), Damage_cnt (he waits while she reels) and his walk's own rules. */
enum { X_PUNCH, X_LONG, X_SWING, X_GRAB };
static int pe_mr_x_choose(PeFoe *f, int dist, int bearing, int life) {
    const int b = abs(bearing);
    if (life < 0x33 && !f->wait[X_GRAB] && b < 0x2AA && dist < 0x898) return 2;
    if (f->wait[X_PUNCH] && !f->wait[X_SWING] && b < 0x2AA && dist < 0x898) return 12;
    if (life >= 0x29) {
        if (!f->wait[X_PUNCH] && dist < 0x898 && b < 0x320 && (b >= 0x24 || dist < 0x640)) return bearing > 0 ? 6 : 7;
    } else if (!f->wait[X_PUNCH] && dist < 0x7D0 && b < 0x1F4) {
        return bearing > 0 ? 6 : 7;
    }
    if (!f->wait[X_LONG] && life > 0x50 && (int)(pe_fleck_rand() * 32) == 8 && dist > 0xC80 && dist < 0xE74 &&
        b < 0xC8) {
        f->wait[X_LONG] = 200;
        return 3;
    }
    return -1;
}

/* Em2a_att_c: on its frames 1 to 0x33 he gives the swing up when Aya is 0x353 or more off his facing or
 * 0x1069 or further away, and tries again 30 frames later at the soonest */
static int pe_mr_x_during(PeFoe *f, int move, int count, int dist, int bearing, int life) {
    (void)life;
    if (move == 2 && count && count < 0x34 && (abs(bearing) >= 0x353 || dist >= 0x1069)) {
        f->wait[X_GRAB] = 30;
        return PE_STOP;
    }
    return PE_GO_ON;
}

static void pe_mr_x_ended(PeFoe *f, int move) {
    if (move == 6 || move == 7) f->wait[X_PUNCH] = 0x23;
    if (move == 12) f->wait[X_SWING] = 50;
}

/* EM2B.C Em2b_walk, as the Super Tyrant chooses each frame: wait[0] its pause after a blow (At_wait, read
 * as a signed byte), `tally` the frames since it last hit Aya or was hit (Escape_cnt), `memo` her bearing
 * the frame before (Old_dir, read back as a signed byte as RE2 does). */
static int pe_tyrant_choose(PeFoe *f, int dist, int bearing, int life) {
    const int b = abs(bearing), old = (signed char)(f->memo & 0xFF);
    int near, far;
    f->memo = bearing;
    if (f->tally > 220 && b < 300 && dist > 3500) {
        f->tally = 0;
        return 8;
    }
    if ((signed char)f->wait[0]) return -1;
    near = (int)(pe_fleck_rand() * 64) == 1 ? 0xA28 : 0x8FC;
    if (life < 81) near = 0x76C;
    if (dist < near) {
        if (life < 41) return 4;
        if (b < 400) {
            if (old < bearing && (int)(pe_fleck_rand() * 4) < 3) return 4;
            return bearing < 140 && (int)(pe_fleck_rand() * 4) < 3 ? 2 : 4;
        }
    }
    far = (int)(pe_fleck_rand() * 64) == 0x17 ? 0x157C : 0x1964;
    return far < dist && dist < 7500 && b < 300 ? 8 : -1;
}

/* Em2a_att_t: a swing that landed goes on into the second (move 9) at frame 20 when Aya is from -150 to
 * 300 off its facing and within 1800; att_t2 ends at frame 15 with a pause of 30. att_w ends early on
 * frames 10 to 12 when she has more than 80 and is beyond 2900, and at 30 when it hasn't landed. The dash
 * turns toward her by up to 0x40 a frame before its frame 20 (0x10 after) and goes straight to its blow
 * (frame 27) once she is 700 or more off its facing. */
static int pe_tyrant_during(PeFoe *f, int move, int count, int dist, int bearing, int life) {
    if (move == 2 && count == 20 && f->blow_done && life > 0 && bearing > -150 && bearing < 300 && dist < 1800)
        return 9;
    if (move == 9 && count >= 15) {
        f->wait[0] = 30;
        return PE_STOP;
    }
    if (move == 4 && ((life > 80 && count >= 10 && count < 13 && dist > 2900) || (count >= 30 && !f->blow_done)))
        return PE_STOP;
    if (move == 8 && count < 27) {
        const PeEnemyPack *pack = &f->resource->pack;
        if (bearing >= 700 || bearing < -700) {
            f->frame = 27 * pack->fps / 30.0;
            f->travel_at = (int)f->frame;
        } else if (count < 20 && g_PlayerEntity) {
            pe_turn_by(f->actor, pe_angle_to(f->actor, g_PlayerEntity), 0x30);
        }
    }
    return PE_GO_ON;
}

static void pe_tyrant_landed(PeFoe *f, int move) {
    f->tally = 0;
    if (move == 2) f->wait[0] = 30;
    if (move == 4) f->wait[0] = 48;
}

/* Whether it starts a leap now: once per approach, from the habit's distance, by its chance, once its
 * last jump's rest is over */
static int pe_leap_start(PeFoe *f, const PeEnemyPack *pack, double dist, int bearing) {
    const PeLeap *l = f->habit ? f->habit->leap : NULL;
    const PeJump *j = f->habit ? f->habit->jump : NULL;
    if (!l || !j || f->per <= 0 || f->leap_rest > 0) return 0;
    const double re2 = dist * f->per;
    const int off = abs(bearing);
    int k = 0;
    while (l[k].least && !(re2 >= l[k].least && re2 < l[k].most && off >= l[k].cone_lo && off < l[k].cone_hi)) k++;
    if (!l[k].least) { f->leap_rolled = 0; return 0; }
    /* one roll for each band and bearing it comes into, as the choosing routine runs once a choice */
    if (f->leap_rolled == k + 1 || pe_enemy_pack_anim(pack, pe_jump_clip_name(PE_JUMP_AIR)) < 0) return 0;
    f->leap_rolled = k + 1;
    const int chance = pe_aya_life200() >= l[k].split ? l[k].chance8 : l[k].chance8_low;
    if ((int)(pe_fleck_rand() * 8) >= chance) return 0;
    const int start = pe_enemy_pack_anim(pack, pe_jump_clip_name(PE_JUMP_WINDUP));
    f->leap = 1;
    if (pe_jump_start(j, &f->jump, start >= 0, re2, pe_fleck_rand()) == PE_JUMP_PLAY_AIR)
        pe_set_anim(f, ROLE_ATTACK, pe_enemy_pack_anim(pack, pe_jump_clip_name(PE_JUMP_AIR)));
    else
        pe_set_anim(f, ROLE_ATTACK, start);
    f->role = -1;
    pe_mod_log(MOD_ID, "battle: %s leaps", pack->name);
    return 1;
}

/* Whether jump bite `b` reaches Aya now: her distance and bearing off its facing, or a point out from
 * one of its parts */
static int pe_jump_bite_reaches(PeFoe *f, const PeEnemyPack *pack, const PeJumpBite *b) {
    const FieldActor *a = f->actor, *aya = g_PlayerEntity;
    if (!aya || !aya->state || pe_aya_life200() <= 0 || f->per <= 0) return 0;
    if (b->test == PE_JUMP_TEST_PART) {
        double p[2];
        if (pe_part_point_xz(f, pack, b->part, b->out, p)) return 0;
        return hypot(p[0] - aya->pos_x / 65536.0, p[1] - aya->pos_z / 65536.0) * f->per < b->near;
    }
    const int bearing = pe_turn_diff(a->rot_y, pe_angle_to(a, aya));
    return bearing >= b->cone_lo && bearing < b->cone_hi && pe_dist(a, aya) * f->per < b->near;
}

/* One frame of its jump (PeHabit.jump: the numbers and the phases are in pe_enemy_jump.c): the clip it
 * asks for, its turn, its travel along its facing and its height, and its bites. 1 while it jumps. */
static int pe_step_leap(PeFoe *f, const PeEnemyPack *pack, int done, int want) {
    FieldActor *a = f->actor;
    EnemyCombatant *core = pe_core(f);
    const PeJump *j = f->habit ? f->habit->jump : NULL;
    if (f->leap_rest > 0 && !f->leap) f->leap_rest--;
    if (!f->leap || !core || !j) return 0;
    const int leap_clip = pe_enemy_pack_anim(pack, pe_jump_clip_name(PE_JUMP_AIR));
    const double dist = g_PlayerEntity && f->per > 0 ? pe_dist(a, g_PlayerEntity) * f->per : 0;
    int play = pe_jump_step(j, &f->jump, (int)(f->frame * 30.0 / pack->fps), done, dist, pe_fleck_rand());
    int clip = -1;
    if (play == PE_JUMP_PLAY_AIR) clip = leap_clip;
    else if (play == PE_JUMP_PLAY_FALL && (clip = pe_enemy_pack_anim(pack, pe_jump_clip_name(PE_JUMP_FALL))) < 0) clip = leap_clip;
    else if (play == PE_JUMP_PLAY_LAND && (clip = pe_enemy_pack_anim(pack, pe_jump_clip_name(PE_JUMP_LAND))) < 0) {
        f->jump.phase = PE_JUMP_DONE;
        play = PE_JUMP_PLAY_IDLE;
    }
    if (clip >= 0) pe_set_anim(f, ROLE_ATTACK, clip), f->role = -1;
    pe_turn_by(a, want, f->jump.phase == PE_JUMP_WINDUP ? j->windup_turn : j->air_turn);
    /* falling with no fall clip, it holds a frame of its flight clip */
    if (f->jump.phase == PE_JUMP_FALL && j->hold_frame >= 0 && leap_clip >= 0 && f->anim == leap_clip &&
        pack->anim[leap_clip].frames > 0) {
        const double at = j->hold_frame * pack->fps / 30.0;
        f->frame = at < pack->anim[leap_clip].frames - 1 ? at : pack->anim[leap_clip].frames - 1;
    }
    if (f->per > 0 && f->jump.moved) {
        const double ang = a->rot_y * 2 * PE_PI / 4096.0, step = f->jump.moved / f->per;
        a->base_x = a->pos_x, a->base_y = a->pos_y, a->base_z = a->pos_z;
        a->pos_x += (int)(sin(ang) * step * 65536.0);
        a->pos_z += (int)(cos(ang) * step * 65536.0);
    }
    f->lift = f->per > 0 && f->jump.rise > 0 ? (int)lround(f->jump.rise / f->per) : 0;
    /* tested on the displayed frame of the clip it began the frame in, after this frame's travel, so a
     * lunge doesn't hit where it was */
    if (clip < 0) {
        const int k = pe_jump_bite_open(j, &f->jump, (int)(f->frame * 30.0 / pack->fps));
        if (k >= 0 && pe_jump_bite_reaches(f, pack, &j->bite[k])) {
            static PeBlow bite;
            pe_jump_bit(&f->jump, k);
            bite = (PeBlow){j->bite[k].move, pe_jump_bite_damage(&j->bite[k], pe_aya_life200()), 0, 0, 0};
            f->blow = &bite;
            f->blow_floor = j->bite[k].floor;
            pe_hit_with(f, 1);
        }
    }
    if (play == PE_JUMP_PLAY_IDLE) {
        f->leap = 0, f->lift = 0;
        f->leap_rest = j->rest;
        core->coreFlags &= 0x7FFFFFFFu;
        pe_set_anim(f, PE_ANIM_IDLE, pack->role[PE_ANIM_IDLE]);
    }
    pe_place_targets(f);
    return 1;
}

/* Forward first, then two short diagonals. Use pack radii and host
 * coordinates so this works with any source game's walking actors.
 * The spacing is at most `stop`, the distance it stops at: at that spacing
 * six can ring Aya, so wide bodies can't box each other out of reach. */
static int pe_walk_clear(PeFoe *f, double angle, double step, double stop) {
    FieldActor *a = f->actor;
    const double x = a->pos_x / 65536.0, z = a->pos_z / 65536.0;
    const double dx = sin(angle) * step, dz = cos(angle) * step;
    for (int side = 0; side < 3; ++side) {
        const double turn = !side ? 0 : (side == 1 ? 0.8 : -0.8);
        const double sx = side ? 0.6 * dx - turn * dz : dx;
        const double sz = side ? 0.6 * dz + turn * dx : dz;
        int clear = 1;
        for (int i = 0; i < s.foes; ++i) {
            const PeFoe *other = &s.foe[i];
            if (other == f || other->dead || other->lift || !other->resource || !pe_actor_live(other)) continue;
            if (f->habit && f->habit->young && other->kind == f->habit->young) continue;
            double gap = f->resource->pack.radius + other->resource->pack.radius;
            if (stop > 0 && gap > stop) gap = stop;
            if (!pe_crowd_clear(x, z, sx, sz, other->actor->pos_x / 65536.0,
                                other->actor->pos_z / 65536.0, gap)) {
                clear = 0;
                break;
            }
        }
        if (!clear) continue;
        a->pos_x += (int)(sx * 65536.0);
        a->pos_z += (int)(sz * 65536.0);
        return 1;
    }
    return 0;
}

static void pe_foe_think(PeFoe *f) {
    FieldActor *a = f->actor, *aya = g_PlayerEntity;
    EnemyCombatant *core = pe_core(f);
    const PeEnemyPack *pack = &f->resource->pack;
    const PeEnemyAnim *cur = &pack->anim[f->anim];
    int hp, loop, done, want, diff;
    double dist;

    a->flags |= 0x800000;   /* the game's anim step leaves it alone (it has no game anim) */
    a->anim_step = 0;
    if (!core) return;
    hp = core->hpAlive;
    if (hp <= 0 && !f->dead && pe_transform(f, core)) return;
    /* time stopped, as for the game's own enemies: they move only while the battle runs (mode 0);
     * Aya's command menu (mode 1, flag 4), her action and its aftermath, or an enemies-stop (0x100) */
    /* (a dying one plays on: the game's death steps run outside mode 0 and wait for its anim) */
    if ((g_GameStateFlags & 0x100) || (hp > 0 && ((g_GameStateFlags & 4) || g_BattleModeState != 0))) {
        pe_place_targets(f);
        return;
    }
    pe_step_lift(f, aya, hp);
    for (int i = 0; i < 4; i++)
        if (f->wait[i] > 0) f->wait[i]--;
    f->tally++;
    if (f->entrance_frames && hp > 0) {
        /* Hold the source pose through the battle opening or until a hit. */
        if (hp < f->last_hp || !--f->entrance_frames) {
            f->entrance_frames = 0;
            if (f->wake_anim >= 0) {
                pe_set_anim(f, ROLE_WAKE, f->wake_anim);
                pe_mod_log(MOD_ID, "battle: %s wakes with %s", pack->name, pack->anim[f->wake_anim].name);
            } else {
                pe_set_anim(f, PE_ANIM_IDLE, pack->role[PE_ANIM_IDLE]);
            }
        } else if (f->entrance_loop) {
            f->frame = fmod(f->frame + pack->fps / 30.0, cur->frames);
        }
        f->last_hp = hp;
        pe_place_targets(f);
        return;
    }

    /* Idle, walking and held attack clips loop; other clips hold their last frame. */
    const double previous_frame = f->frame;
    loop = f->role == PE_ANIM_IDLE || f->role == PE_ANIM_WALK || (hp > 0 && f->holding);
    if (!f->blast_frame) f->frame += pack->fps / 30.0;
    /* A fast clip may advance over the impact marker in a single host step.
     * Show that pose before resolving the attack and continuing recovery. */
    if (f->attack > 0 && f->attack <= pack->attacks && !f->blow_done &&
        (!f->blow || f->blow->test == PE_TEST_CLIP)) {
        const int impact = pack->attack[f->attack - 1].hit;
        if (previous_frame <= impact && f->frame > impact) f->frame = impact;
    }
    if (f->frame >= cur->frames) f->frame = loop ? fmod(f->frame, cur->frames) : cur->frames - 1;
    done = f->frame >= cur->frames - 1;
    if (!f->blast_frame) pe_play_events(f, (int)f->frame);
    if (hp > 0 && !f->holding && (f->role == ROLE_ATTACK || f->role == PE_ANIM_HURT)) pe_step_travel(f, pack);

    if (hp <= 0) {   /* death: its anim plays, then the game fades and frees it */
        if (!f->dead) {
            int die = pack->role[PE_ANIM_DIE];
            if (f->habit == &k_alligator && s.canister_detonated) {
                const int blast = pe_enemy_pack_anim(pack, "canister");
                if (blast >= 0) die = blast;
            }
            if (f->habit == &k_super_tyrant && s.launcher == LAUNCHER_FIRED) {
                die = f->anim;   /* freeze the hit pose as the parts fly */
                pe_bleed(f, 16);
                pe_blood(f);
            }
            if (die < 0 && pe_play_sound(f, (unsigned)pack->death_sound))
                pe_mod_log(MOD_ID, "battle: %s played its death cue", pack->name);
            const int frames = die >= 0 ? (int)(pack->anim[die].frames * 30.0 / pack->fps) : 1;
            f->dead = 1;
            f->holding = 0;
            f->attack = 0;
            core->coreFlags &= 0x7FFFFFFFu;
            const double hit_frame = f->frame;
            pe_set_anim(f, PE_ANIM_DIE, die);
            /* the game's death steps wait while the actor's frame is below deathAnimFrame */
            core->deathAnimFrame = (u8)(frames > 250 ? 250 : frames < 1 ? 1 : frames);
            if (f->habit == &k_super_tyrant && s.launcher == LAUNCHER_FIRED)
                core->deathAnimFrame = 16;
            core->deathPersist = 1;
            f->frame = f->habit == &k_super_tyrant && s.launcher == LAUNCHER_FIRED ? hit_frame : 0;
            a->anim.fixed = 0;
            done = 0;
        }
        int elapsed = (int)(f->frame * 30.0 / pack->fps);
        if (f->habit == &k_super_tyrant && s.launcher == LAUNCHER_FIRED) {
            if (f->blast_frame < 16) ++f->blast_frame;
            pe_step_flecks(f);
            a->anim.fixed = f->blast_frame << 16;
            return;
        }
        if (!done && (f->habit == &k_alligator || f->habit == &k_mr_x))
            pe_step_travel(f, pack);
        if (f->lift && elapsed >= core->deathAnimFrame) elapsed = core->deathAnimFrame - 1;
        a->anim.fixed = (done && !f->lift ? core->deathAnimFrame : elapsed) << 16;
        pe_place_targets(f);
        return;
    }

    if (f->role == ROLE_WAKE || f->role == ROLE_SUMMON) {
        if (f->role == ROLE_SUMMON && s_summon.offspring && f->frame >= (cur->frames - 1) / 2.0)
            pe_summon(f);
        if (done) pe_set_anim(f, PE_ANIM_IDLE, pack->role[PE_ANIM_IDLE]);
        f->last_hp = hp;
        pe_place_targets(f);
        return;
    }

    if (f->habit) {
        pe_step_flecks(f);
        if (hp < f->last_hp && !pe_blood(f)) pe_bleed(f, f->habit->bleed);
        if (pe_step_hold(f, pack, previous_frame)) {
            f->last_hp = hp;
            pe_place_targets(f);
            return;
        }
    }
    /* hurt: a shot stops it for its hurt anim, unless it is mid-attack or its habit says it doesn't */
    pe_step_flinch(f);
    if (hp < f->last_hp && pack->stagger && pack->role[PE_ANIM_HURT] >= 0) {
        const int flinch = pe_flinch(f, pack, hp);
        if (flinch >= 0 && !f->attack && !f->still && !f->leap) {
            f->role = -1;
            pe_set_anim(f, PE_ANIM_HURT, flinch);
            f->stagger = 1;
            done = 0;
        }
    }
    if (hp < f->last_hp && pack->role[PE_ANIM_HURT] < 0) pe_play_sound(f, (unsigned)pack->hurt_sound);
    if (hp < f->last_hp) f->tally = 0;   /* (the Super Tyrant's Escape_cnt starts again when it's hit) */
    f->last_hp = hp;
    if (f->stagger) {
        if (!done) { pe_place_targets(f); return; }
        f->stagger = 0;
    }

    dist = aya ? pe_dist(a, aya) : 1e9;
    want = aya ? pe_angle_to(a, aya) : a->rot_y;
    if (pe_step_leap(f, pack, done, want)) return;

    if (f->still) {                                     /* its clipless attack: lands half way through */
        const PeStill *st = &f->habit->still;
        if (!f->blow_done && f->frame >= (cur->frames - 1) / 2.0) {
            f->blow_done = 1;
            pe_play_sound(f, (unsigned)pack->attack_sound);   /* no clip to carry its cue */
            diff = pe_turn_diff(a->rot_y, want);
            if (aya && aya->state && f->per > 0 && dist * f->per <= st->land && abs(diff) <= st->cone) {
                static PeBlow still;
                still = (PeBlow){0, st->damage, st->poison, 0, 0};
                f->blow = &still;
                pe_hit_with(f, 1);
            }
        }
        if (!done || f->pending_frames == PE_HIT_PENDING_STEPS) { pe_place_targets(f); return; }
        f->still = 0;
        core->coreFlags &= 0x7FFFFFFFu;
    }
    if (f->attack) {
        const PeEnemyAttack *atk = f->attack <= pack->attacks ? &pack->attack[f->attack - 1] : NULL;
        const PeBlow *bl = f->blow;
        const int count = (int)(f->frame * 30.0 / pack->fps);   /* RE2's Move_cnt */
        if (bl && bl->test != PE_TEST_CLIP) {
            if (pe_blow_test(f, pack, bl, count, dist)) {
                f->blow_done = 1;
                pe_hit_with(f, atk ? atk->power : 1);
                if (f->habit->landed) f->habit->landed(f, bl->move);
            }
        } else if (atk && !f->blow_done && f->frame >= atk->hit) {
            f->blow_done = 1;
            diff = pe_turn_diff(a->rot_y, want);
            const int aim_y = aya ? (aya->pos_y >> 16) - 300 : 0;
            const int body_y = (a->pos_y >> 16) - f->lift - f->resource->height / 2;
            if (aya && aya->state && dist <= pe_attack_reach(f, pack, f->attack - 1) * 1.15 && abs(diff) < 0x300 &&
                (!pack->altitude || abs(aim_y - body_y) <= 180)) {
                /* the enemy-hit path: the attack record (power, ready), the hit bits on the
                 * enemy and on Aya; Menu_MainUpdate takes the HP with her defense and armor */
                /* a hold (every blow of a habit without a list, else the blows marked): the bites take the
                 * life, not the grab */
                if (f->habit && f->habit->hold && (!f->habit->blows || (bl && bl->hold))) pe_start_hold(f);
                else pe_hit_with(f, atk->power);
            }
        }
        /* Menu_MainUpdate consumes the strike later in this battle update.
         * Preserve the contact pose and hit flag until then, even if this is
         * the clip's last frame or a grab/combination starts here. */
        if (f->holding || f->pending_frames == PE_HIT_PENDING_STEPS) { pe_place_targets(f); return; }
        if (bl && bl->turn && aya) pe_turn_by(a, want, bl->turn);
        if (f->habit && f->habit->during && f->per > 0) {
            const int next = f->habit->during(f, f->move, count, (int)(dist * f->per),
                                              pe_turn_diff(a->rot_y, pe_angle_to(a, aya ? aya : a)), pe_aya_life200());
            if (next == PE_STOP) done = 1;
            else if (next >= 0) {
                if (f->habit->ended) f->habit->ended(f, f->move);
                core->coreFlags &= 0x7FFFFFFFu;
                if (pe_start_move(f, pack, next)) { pe_place_targets(f); return; }
                f->attack = 0;
                f->move = -1;
                done = 0;
            }
        }
        if (f->attack && !done) { pe_place_targets(f); return; }
        if (f->attack && f->habit && f->habit->ended) f->habit->ended(f, f->move);
        f->attack = 0;
        f->move = -1;
        core->coreFlags &= 0x7FFFFFFFu;   /* a blow the game did not take is over */
    }

    /* turn toward Aya */
    diff = pe_turn_diff(a->rot_y, want);
    a->rot_y = (short)((a->rot_y + (diff > PE_TURN_STEP ? PE_TURN_STEP : diff < -PE_TURN_STEP ? -PE_TURN_STEP : diff)) & 0xFFF);

    if (s_summon.offspring && s_summon.parent < s.placed_foes && f == &s.foe[s_summon.parent] &&
        core->curHP >= PE_CHARGE_FULL) {
        core->curHP = 0;
        pe_set_anim(f, ROLE_SUMMON, s_summon.anim);
        pe_place_targets(f);
        return;
    }

    /* Hold a full charge until another independent attack may start.
     * Existing grabs, combinations and scripted summons run above this gate. */
    const unsigned now = (unsigned)g_BattleFrameCounter;
    const int ready = pe_attack_ready(&s_attack_pace, now) && !pe_grab_busy(f);
    /* an enemy with a jump (the lickers, G4) jumps from far out when its time bar is full (PeLeap) */
    if (ready && core->curHP >= PE_CHARGE_FULL && pe_leap_start(f, pack, dist, diff)) {
        pe_attack_started(&s_attack_pace, now);
        core->curHP = 0;   /* its turn spent */
        pe_place_targets(f);
        return;
    }
    /* its own RE2 choice, where its habit has one and the pack knows its clips' moves, when its time bar
     * is full */
    const int chooses = f->habit && f->habit->choose && pack->attacks && pack->attack[0].move >= 0;
    if (ready && chooses && core->curHP >= PE_CHARGE_FULL && f->per > 0 && aya) {
        const int move = f->habit->choose(f, (int)(dist * f->per), diff, pe_aya_life200());
        if (move >= 0 && pe_start_move(f, pack, move)) {
            pe_attack_started(&s_attack_pace, now);
            core->curHP = 0;   /* its turn spent */
            pe_place_targets(f);
            return;
        }
    }
    /* attack when its time bar is full and Aya is in reach of one of its attacks, or of a blow its habit
     * plays from a named clip (one with its own reach, the pack's attacks being few); a blow kept for
     * while she reels is tried first, as RE2 turns to it whatever else it was doing */
    if (ready && !chooses && pack->attacks && core->curHP >= PE_CHARGE_FULL) {
        const int cone = f->habit && f->habit->cone ? f->habit->cone : 0x200;
        const int life = pe_aya_life200();
        const PeBlow *named[PE_ENEMY_MAX_ANIMS];
        int nn = 0;
        for (const PeBlow *b = f->habit && f->per > 0 ? f->habit->blows : NULL; b && b->move >= 0 && nn < PE_ENEMY_MAX_ANIMS; b++) {
            int c = 0;
            while (c < pack->attacks && pack->attack[c].move != b->move) c++;
            if (b->clip && b->reach && c == pack->attacks && pe_enemy_pack_anim(pack, b->clip) >= 0) named[nn++] = b;
        }
        const int n = pack->attacks + nn;
        for (int k = 0; k < 2 * n; ++k) {
            const int first = k < n;   /* the first round: only blows kept for while she reels */
            const int c = (f->attacks_started + k) % n;
            const PeBlow *b = c < pack->attacks ? pe_blow_of(f, pack, c) : named[c - pack->attacks];
            if (f->habit && f->habit->blows && !b) continue;   /* a clip RE2's move isn't known for */
            if (first && (!b || b->when != PE_WHEN_REELING)) continue;
            if (!pe_blow_may_start(f, b, diff, cone, life)) continue;
            const double least = b && b->least && f->per > 0 ? b->least / f->per : 0;
            const double reach = c < pack->attacks ? pe_attack_start_reach(f, pack, c) : b->reach / f->per;
            if (dist > reach || dist < least) continue;
            if (c >= pack->attacks) {
                if (!pe_start_move(f, pack, b->move)) continue;
                pe_attack_started(&s_attack_pace, now);
                core->curHP = 0;   /* its turn spent */
                pe_place_targets(f);
                return;
            }
            {
                pe_blow_started(f, b);
                f->attack = c + 1;
                f->blow = b;
                f->move = b ? b->move : -1;
                f->blow_done = 0;
                f->part_old_ok = 0;
                pe_attack_started(&s_attack_pace, now);
                f->attacks_started++;
                core->curHP = 0;   /* its turn spent */
                f->role = -1;
                pe_set_anim(f, ROLE_ATTACK, pack->attack[c].anim);
                pe_place_targets(f);
                return;
            }
        }
    }

    if (ready && f->habit && f->habit->still.reach && f->per > 0 && core->curHP >= PE_CHARGE_FULL &&
        abs(diff) <= f->habit->still.cone && dist * f->per <= f->habit->still.reach &&
        dist * f->per >= f->habit->still.least && pack->role[PE_ANIM_IDLE] >= 0) {
        pe_attack_started(&s_attack_pace, now);
        f->still = 1;
        f->blow_done = 0;
        core->curHP = 0;   /* its turn spent */
        f->role = -1;
        pe_set_anim(f, ROLE_ATTACK, pack->role[PE_ANIM_IDLE]);
        pe_place_targets(f);
        return;
    }

    {   /* walk to Aya, stopping a little inside its shortest reach */
        double reach = 0;
        for (int k = 0; k < pack->attacks; ++k) {
            if (f->habit && f->habit->blows && !pe_blow_of(f, pack, k)) continue;
            const double start_reach = pe_attack_start_reach(f, pack, k);
            if (!reach || start_reach < reach) reach = start_reach;
        }
        if (!reach && f->habit && f->habit->still.reach && f->per > 0) reach = f->habit->still.reach / f->per;
        if (!reach) reach = pack->radius * 3;
        const int moving = f->role == PE_ANIM_WALK;   /* starts a little further out than it stops */
        /* (at least a unit to go: steps shrink as it closes in, and would never quite end) */
        if (aya && dist > reach * (moving ? 0.8 : 0.9) && dist - reach * 0.8 >= 1.0 && pack->speed > 0 &&
            abs(diff) < 0x400) {
            const double left = dist - reach * 0.8;
            const double own = (unsigned)f->room_slot < 32 ? s_slot_speed[f->room_slot] : 0;
            const double speed = own > 0 ? own : pack->speed;
            const double step = speed < left ? speed : left;
            const double ang = a->rot_y * 2 * PE_PI / 4096.0;
            a->base_x = a->pos_x;
            a->base_y = a->pos_y;
            a->base_z = a->pos_z;
            const int role = pe_walk_clear(f, ang, step, reach * 0.8) ? PE_ANIM_WALK : PE_ANIM_IDLE;
            pe_set_anim(f, role, pack->role[role]);
        } else {
            pe_set_anim(f, PE_ANIM_IDLE, pack->role[PE_ANIM_IDLE]);
        }
    }
    pe_place_targets(f);
}

/* EM2B.C: damage opens the launcher sequence, and the Tyrant stays alive
 * until the finisher. Here the pickup and shot use a temporary battle action. */
static void pe_step_launcher(void) {
    if (s.launcher < LAUNCHER_WAITING || s.launcher >= LAUNCHER_FIRED || !s.foes || !g_PlayerEntity) return;
    EnemyCombatant *enemy = pe_core(&s.foe[0]);
    Combatant *aya = (Combatant *)g_PlayerEntity->state;
    if (!enemy || enemy->hpAlive <= 0 || !aya || !aya->curHP) return;
    if (s.launcher == LAUNCHER_WAITING && enemy->hpAlive <= enemy->maxHp / 2) {
        s.launcher = LAUNCHER_DROPPED;
        pe_toast("Rocket launcher dropped. Square to pick it up.");
        pe_mod_log(MOD_ID, "battle: Tyrant rocket launcher dropped");
        return;
    }
    if (s.launcher == LAUNCHER_WAITING || g_BattleModeState != 0 || !g_BattleEnemyEscapeFlag ||
        (g_GameStateFlags & 0x100) || !(g_FieldPadPressed & PE_BATTLE_SQUARE)) return;
    g_FieldPadPressed &= ~PE_BATTLE_SQUARE;
    if (s.launcher == LAUNCHER_DROPPED) {
        s.launcher = LAUNCHER_HELD;
        pe_toast("Rocket launcher ready. At full ATB, press Square to fire.");
        pe_mod_log(MOD_ID, "battle: Aya picked up the Tyrant rocket launcher");
    } else if (aya->atb >= PE_CHARGE_FULL) {
        s.launcher = LAUNCHER_FIRED;
        aya->atb = 0;
        enemy->hpAlive = 0;
        pe_toast("Rocket hit the Tyrant.");
        pe_mod_log(MOD_ID, "battle: Aya fired the Tyrant rocket launcher");
    } else {
        pe_toast("Wait for full ATB, then press Square to fire.");
    }
}

/* Only reached after PE has ruled out both kinds of revival. The original
 * player tracks are Leon/Claire skeletons. Keep Aya's native death pose. */
static int pe_player_defeat(void *ctx, void *user) {
    (void)ctx; (void)user;
    PeFoe *f = s.killer;
    FieldActor *aya = g_PlayerEntity;
    if (!s.active || !aya || !f || !pe_core(f) || f->dead || !aya->state ||
        (s16)((Combatant *)aya->state)->curHP > 0) return 0;
    const int crow = f->habit == &k_crow;
    const int age = s.finish_age++;
    if (age >= 300) { s.killer = NULL; return 0; }
    /* EM21: the flock waits 120 ticks before landing near the body. */

    for (int i = 0; i < s.foes; ++i) {
        PeFoe *g = &s.foe[i];
        if (g != f && !(crow && g->habit == &k_crow)) continue;
        if (!pe_core(g) || g->dead) continue;
        if (crow && g != f && (g->per <= 0 || pe_dist(g->actor, aya) * g->per >= 1800)) continue;
        const PeEnemyPack *p = &g->resource->pack;
        if (crow && age < 120) {
            pe_step_lift(g, aya, 1);
            pe_turn_by(g->actor, pe_angle_to(g->actor, aya), 0x90);
            pe_set_anim(g, PE_ANIM_WALK, p->role[PE_ANIM_WALK]);
            g->frame = fmod(g->frame + p->fps / 30.0, p->anim[g->anim].frames);
            continue;
        }
        if (crow) pe_step_lift(g, aya, 0);
        const int land = crow ? pe_enemy_pack_anim(p, "land") : -1;
        const int landing = land >= 0 && age - 120 < p->anim[land].frames * 30.0 / p->fps;
        const int clip = landing ? land : pe_enemy_pack_anim(p, crow ? "feed" : "finish");
        if (clip < 0) { if (g == f) { s.killer = NULL; return 0; } continue; }
        pe_set_anim(g, ROLE_ATTACK, clip);
        const int frames = p->anim[clip].frames;
        if (g->frame >= frames - 1) {
            if (!crow) { s.killer = NULL; return 0; }
            g->frame = 0;
        }
        pe_play_events(g, (int)g->frame);
        if (!crow) {
            pe_step_travel(g, p);
            double pos[2];
            const int part = g->habit == &k_mr_x ? 12 : 10;
            if (g->habit != &k_alligator && !pe_part_xz(g, p, part, pos)) {
                aya->pos_x = (s32)lround(pos[0] * 65536);
                aya->pos_z = (s32)lround(pos[1] * 65536);
            }
        }
        g->frame = fmin(frames - 1, g->frame + p->fps / 30.0);
    }
    return 1;
}

static int pe_on_battle(void *ctx, void *user) {
    (void)ctx; (void)user;
    if (s_here_phase == 0x3B) pe_enemy_battle_here_step();   /* the entry's last step, in the battle */
    if (!s.active && s_armed) {
        pe_begin();
        s_armed = 0;
    }
    if (!s.active) return 0;
    if (!s.joined && s.direct) {
        /* a battle started in place has no room enemies to wait for: the imported ones take over
         * from the room's on the battle's first frame (waiting the opening out, they vanished from
         * the picture for a third of a second, then came back) */
        pe_join(0);
        return 0;
    }
    if (!s.joined) {
        /* Join once the opening is over: the room's battle script starts the clock
         * (Script_SignalExit) when its enemies are in place. Sent away before that, they never
         * would, and no time bar would fill. */
        ++s.frames;
        if (g_BattleEnemyEscapeFlag) s.open_frames++;
        if (s.open_frames >= PE_OPEN_FRAMES) pe_join(0);
        else if (s.frames >= PE_OPEN_LIMIT) {
            pe_mod_log(MOD_ID, "battle: the opening is still on; %s joins%s", s_roster[0]->pack.name,
                       s_send_away ? ", the room's enemies go when the clock runs" : "");
            g_BattleEnemyEscapeFlag = 1;
            pe_join(1);
        }
        return 0;
    }
    if (s.away_later && g_PlayerEntity && g_PlayerEntity->state && ((Combatant *)g_PlayerEntity->state)->atb > 0) {
        pe_mod_log(MOD_ID, "battle: the clock runs; the room's enemies go");
        s.away_later = 0;
    }
    if (s_send_away && !s.away_later && !s.stay) {   /* a room enemy that turns up later goes too */
        for (FieldActor *a = g_FieldActorListHead; a; a = a->next)
            if (pe_is_room_enemy(a) && !(a->flags & 0x10)) pe_send_away(a);
    }
    if (s.killer && g_PlayerEntity && g_PlayerEntity->state &&
        (s16)((Combatant *)g_PlayerEntity->state)->curHP > 0) s.killer = NULL;
    pe_step_launcher();
    for (int i = 0; i < s.foes; ++i) pe_keep_unhurt(&s.foe[i]);
    for (int i = 0; i < s.foes; ++i)
        if (pe_actor_live(&s.foe[i])) pe_foe_think(&s.foe[i]);
    pe_step_mounts();
    pe_step_poison();
    pe_step_reaction();
    for (int i = 0; i < s.foes; ++i) {
        PeFoe *f = &s.foe[i];
        if (f->pending_frames && !--f->pending_frames) {
            EnemyCombatant *core = pe_core(f);
            if (core) core->coreFlags &= 0x7FFFFFFFu;
            f->blow_damage = 0;
            f->blow_floor = 0;
        }
    }
    return 0;
}

/* A pack was built (the importer's enemies target, maybe on its worker): list them again on the
 * main thread, between fights. */
static SDL_AtomicInt s_rescan;
void pe_enemy_packs_changed(void) { SDL_SetAtomicInt(&s_rescan, 1); }

static int pe_on_frame(void *ctx, void *user) {
    (void)ctx; (void)user;
    if (s_here_phase == 0x3B && !pe_in_battle()) {
        /* the battle is over and its entry's last step still waits: the field again, so that step
         * (clearing the entry's flag 0x800000, which keeps Aya from moving) can't wait any longer */
        pe_mod_log(MOD_ID, "battle: its entry hadn't finished (story flags %X); finished now",
                   (unsigned)g_GameState.story_day_flags);
        g_GameState.flags &= ~0x800000u;
        s_here_phase = -1;
    }
    if (!s.active && !s_armed && SDL_GetAtomicInt(&s_rescan)) {
        SDL_SetAtomicInt(&s_rescan, 0);
        pe_free_resources();
        pe_scan();
    }
    if (s.active && pe_in_battle()) pe_release_dead_packs();
    if (s.active && !pe_in_battle()) {
        int beaten = 0;
        for (int i = 0; i < s.foes; ++i) beaten += s.foe[i].dead;
        pe_end(s.foes && beaten == s.foes ? "beaten" : "left behind");
    }
    return 0;
}

/* ---- drawing ---- */

/* EM2B_SUB.C: the launcher throws fifteen rigid parts. Recompute the short
 * trajectory from the hit pose so drawing twice never advances the clock.
 * The seed belongs to the shot, not the battle or room random stream. */
static unsigned blast_random(uint16_t *state) {
    const unsigned carry = (*state >> 7) & 255;
    *state = (uint16_t)((carry << 8) | ((*state + carry) & 255));
    return *state & 255;
}

static int blast_part(int bone) {
    return bone >= 0 && bone <= 20 && bone != 0 && bone != 3 && bone != 5 &&
           bone != 7 && bone != 13 && bone != 20;
}

static void pe_tyrant_blast(const PeFoe *f, const PeEnemyPack *pack) {
    uint16_t random = 0x2de4;
    const double per = f->per;
    if (per <= 0) return;
    for (int bone = 0; bone < pack->bones && bone <= 20; ++bone) {
        if (!blast_part(bone)) continue;
        const double dir = blast_random(&random) * (2 * PE_PI / 256);
        int speed = 200 + (int8_t)blast_random(&random) / 2;
        int vy = -200 + (int8_t)blast_random(&random);
        int spin = (int8_t)blast_random(&random) * 2;
        double pivot[3];
        if (pe_enemy_bone_at(pack, f->anim, (int)f->frame, bone, pivot)) continue;
        double height = pivot[1] * per;
        int distance = 0, angle = 0, t = 0;
        for (int frame = 0; frame < f->blast_frame; ++frame) {
            vy += 98 * (t + 1) * (t + 1) / 20 - 98 * t * t / 20;
            ++t;
            if (height >= 0) {
                speed /= 20;
                vy /= -28;
                spin /= -20;
                height = 0;
                t = 0;
            }
            height += vy;
            distance += speed;
            angle += spin;
        }
        const double a = angle * (2 * PE_PI / 4096), c = cos(a), sn = sin(a);
        const double x = pivot[0] + cos(dir) * distance / per;
        const double z = -sin(dir) * distance / per;
        for (int i = 0; i < pack->vertices; ++i) {
            if (pack->vertex[i].bone != bone) continue;
            int16_t *v = s_posed[i];
            const double dx = v[0] - pivot[0], dy = v[1] - pivot[1];
            v[0] = (int16_t)lround(x + c * dx - sn * dy);
            v[1] = (int16_t)lround(height / per + sn * dx + c * dy);
            v[2] = (int16_t)lround(v[2] + z);
        }
    }
}

static void pe_draw(PeFoe *f, const u32 *view_words) {
    FieldActor *a = f->actor;
    PeBattlePack *resource = f->resource;
    const PeEnemyPack *pack = &resource->pack;
    EnemyCombatant *core = (EnemyCombatant *)a->state;
    const GteMatrix *view = (const GteMatrix *)view_words;
    PeFt3 *prims = s_prims[f - s.foe][g_ActiveDrawSlot & 1];
    GteMatrix eye;
    int i, r, c, n = 0, yaw, shade = 0x80;
    double cy, sy;

    pe_enemy_pose(pack, f->anim, (int)f->frame, s_posed);
    if (f->blast_frame) pe_tyrant_blast(f, pack);
    yaw = (a->rot_y + pack->yaw) & 0xFFF;
    cy = cos(yaw * 2 * PE_PI / 4096.0);
    sy = sin(yaw * 2 * PE_PI / 4096.0);
    {
        const double m[3][3] = {{cy, 0, sy}, {0, 1, 0}, {-sy, 0, cy}};
        const double t[3] = {a->pos_x / 65536.0, a->pos_y / 65536.0 - f->lift, a->pos_z / 65536.0};
        for (r = 0; r < 3; ++r) {   /* eye = view * world, in doubles (no GTE clamping) */
            double tr = view->t[r];
            for (c = 0; c < 3; ++c) {
                double e = 0;
                for (int k = 0; k < 3; ++k) e += view->m[r][k] * m[k][c];
                eye.m[r][c] = (s16)lrint(e);
                tr += view->m[r][c] * t[c] / 4096.0;
            }
            eye.t[r] = (s32)lrint(tr);
        }
    }
    SetRotMatrix(&eye);
    SetTransMatrix(&eye);
    SetGeomScreen((long)view_words[8]);
    if (!core) shade = 0;   /* freed: the game's fade is over */
    else if (core->deathAnimPhase >= 2) shade = 0x80 - core->deathFadeStep * 16;
    if (shade <= 0 || (!pe_tex_held(&resource->texture) && (resource->refused || !pe_texture_load(resource)))) { f->tris = 0; return; }

    {   /* screen points for the game's panels: feet, and the middle for damage numbers */
        GteShortVector feet = {0, 0, 0, 0}, mid = {0, (s16)(-resource->height * 6 / 10), 0, 0};
        int sxy = 0, p, flag;
        RotTransPers(&feet, &sxy, &p, &flag);
        a->render_object.projected_x = (s16)(sxy & 0xFFFF);
        a->render_object.projected_y = (s16)((unsigned)sxy >> 16);
        RotTransPers(&mid, &sxy, &p, &flag);
        a->render_object.projected_target_x = (s16)(sxy & 0xFFFF);
        a->render_object.projected_target_y = (s16)((unsigned)sxy >> 16);
    }

    for (i = 0; i < pack->triangles; ++i) {
        const PeEnemyTriangle *t = &pack->triangle[i];
        if (f->blast_frame >= 16 && !blast_part(pack->vertex[t->v[0]].bone)) continue;
        int sxy[3], z[3], p, flag, k, otz, base, umin, light;
        double e1[3], e2[3], nx, ny, nz, len;
        for (k = 0; k < 3; ++k) {
            const int16_t *v = s_posed[t->v[k]];
            GteShortVector sv = {v[0], v[1], v[2], 0};
            z[k] = (int)RotTransPers(&sv, &sxy[k], &p, &flag);
            if (z[k] <= 0) break;
        }
        if (k < 3) continue;
        otz = (z[0] + z[1] + z[2]) / 3;
        if (otz <= 0 || otz >= 0x1000) continue;
        for (k = 0; k < 3; ++k) {   /* light from above, turned with the yaw: a plain world light */
            e1[k] = s_posed[t->v[1]][k] - s_posed[t->v[0]][k];
            e2[k] = s_posed[t->v[2]][k] - s_posed[t->v[0]][k];
        }
        nx = e1[1] * e2[2] - e1[2] * e2[1];
        ny = e1[2] * e2[0] - e1[0] * e2[2];
        nz = e1[0] * e2[1] - e1[1] * e2[0];
        len = sqrt(nx * nx + ny * ny + nz * nz);
        light = len > 0 ? (int)(0.62 * shade + 0.38 * shade * fabs(-ny * 0.8 + (nx * sy + nz * cy) * 0.6) / len) : shade;
        if (light > 0xFF) light = 0xFF;
        umin = t->u[0] < t->u[1] ? t->u[0] : t->u[1];
        if (t->u[2] < umin) umin = t->u[2];
        base = umin / 128 * 128;
        {
            PeFt3 *q = &prims[n++];
            const u32 tpage = pe_tex_tpage_col(resource->texture.at.tpage, base / 128);   /* 128 texels: one page column */
            const u32 clut = pe_tex_clut_row(resource->texture.at.clut_base, t->palette);
            RenderNativeTag *entry = &D_800B0E38.ordering[g_ActiveDrawSlot][otz];
            q->tag.length = 7;
            q->color = (u32)light | (u32)light << 8 | (u32)light << 16 | 0x24u << 24;
            q->xy0 = (u32)sxy[0]; q->xy1 = (u32)sxy[1]; q->xy2 = (u32)sxy[2];
            q->uv0 = (u32)(t->u[0] - base) | (u32)t->t[0] << 8 | clut << 16;
            q->uv1 = (u32)(t->u[1] - base) | (u32)t->t[1] << 8 | tpage << 16;
            q->uv2 = (u32)(t->u[2] - base) | (u32)t->t[2] << 8;
            q->tag.address = entry->address;
            entry->address = (uintptr_t)&q->tag;
        }
    }
    f->tris = n;
    f->drawn_frames++;
    if (f->habit) pe_draw_flecks(f, view, a->pos_x / 65536.0, a->pos_y / 65536.0, a->pos_z / 65536.0);
}

static int pe_on_render(void *ctx, void *user) {
    PeHookActorDraw *d = (PeHookActorDraw *)ctx;
    FieldActor *a = (FieldActor *)d->actor;
    PeFoe *f;
    (void)user;
    if (a && s_here_hidden_n && a != g_PlayerEntity) {
        if (pe_in_battle()) s_here_seen = 1;
        else if (s_here_seen) s_here_hidden_n = 0;         /* the battle is over: the room's own again */
        if (s_here_hidden_n && pe_in_battle()) for (int i = 0; i < s_here_hidden_n; ++i) if (s_here_hidden[i] == a) return 1;
    }
    if (!a || a->type_id != PE_FOE_TYPE) return 0;
    if (s.active && (f = pe_foe_of(a))) pe_draw(f, (const u32 *)d->view);
    return 1;   /* an imported enemy's actor never goes through the game's model draw */
}

/* The HP Aya loses to an imported enemy's blow, for the status line (before cheats change it). */
static int pe_on_hp_loss(void *ctx, void *user) {
    PeHookHpLoss *h = (PeHookHpLoss *)ctx;
    (void)user;
    if (!s.active || !h->loss || h->source != 1 || !h->attacker_combatant) return 0;
    for (int i = 0; i < s.foes; ++i) {
        PeFoe *source = &s.foe[i];
        if (!source->pending_frames || pe_core(source) != h->attacker_combatant) continue;
        const Combatant *ayc = g_PlayerEntity ? (const Combatant *)g_PlayerEntity->state : NULL;
        if (source->blow_damage > 0 && ayc && ayc->maxHP) {   /* RE2's share of its 200, of her life */
            *h->loss = (int)lround((double)source->blow_damage * ayc->maxHP / 200.0);
            /* a blow she lives through that leaves her at least this (the leap's 40): RE2 ends her only
             * below 0 of its life */
            const int floor_hp = (int)lround((double)source->blow_floor * ayc->maxHP / 200.0);
            const int left = (int)ayc->curHP - *h->loss;
            if (source->blow_floor && left >= 0 && left < floor_hp) *h->loss = (int)ayc->curHP - floor_hp;
            if (*h->loss < 0) *h->loss = 0;
        }
        else if (source->blow_damage < 0)                   /* RE2's blow takes no life */
            *h->loss = 0;
        s.killer = NULL;
        if (h->current_hp > 0 && *h->loss >= h->current_hp) {
            s.react.killer = i, s.react.killer_blow = source->pending_blow;
            pe_mod_log(MOD_ID, "battle: %s took the last of Aya's life (move %d)", source->resource->pack.name,
                       source->pending_blow);
        }
        if (ayc && h->current_hp > 0 && *h->loss >= h->current_hp &&
            (source->habit == &k_crow || source->habit == &k_alligator ||
             (source->habit == &k_mr_x && source->pending_move == 2) ||
             (source->habit == &k_super_tyrant && source->pending_move == 4))) {
            s.killer = source;
            s.finish_age = 0;
        }
        source->blow_damage = 0;
        source->blow_floor = 0;
        source->damage_done += *h->loss;
        source->pending_frames = 0;
        break;
    }
    return 0;
}

static int room_zombie(const PeRePlayApi *api, const PeFoe *foe) {
    if (foe->room_slot < 0) return 0;
    const int kind = api->battle_foe_kind((uint8_t)foe->room_slot);
    return kind >= 0x10 && kind <= 0x1f;
}

/* Built-in area damage of an imported weapon (PE_RE_WEAPON_*), applied on the hit Aya aimed. The extra
 * targets ride on that one native hit (PeHookEnemyDamage.spread): no extra ammo, no extra hit hooks.
 * Distances are in the imported game's units. RE2 values; other games can add their own rows. */
typedef struct {
    int role;
    const char *name;
    double range;          /* the aimed foe: at most this far from Aya (0: any distance) */
    double reach;          /* extra foes: at most this far from Aya (cone) or from the aimed foe (blast) */
    int cone;              /* 1: extras inside a half-cone from Aya (cos^2 of its half-angle below); 0: a blast around the aimed foe */
    double cone_cos2;
    int zombies_only;      /* only zombie kinds take part (aimed and extra) */
    int kill;              /* 1: the aimed and extra foes take their remaining HP */
    int share_pct;         /* otherwise extras take this share of the aimed hit's damage */
} AreaRule;
static const AreaRule k_area_rules[] = {
    /* RE2: a close shell can kill up to three zombies (retail reference, "Shotgun"). */
    {PE_RE_WEAPON_CLOSE_SHOTGUN, "close shotgun spread", 1800.0, 1800.0, 1, 0.5, 1, 1, 0},
    /* RE2 explosive rounds: full damage to the aimed foe, half to up to two neighbours. The radius and
     * share are provisional (the simulation's assumption), pending a retail measurement. */
    {PE_RE_WEAPON_GRENADE_SPLASH, "grenade splash", 0.0, 1500.0, 0, 0.0, 0, 0, 50},
    /* RE2's Sparkshot: a short electric beam; the aimed foe within reach and up to two more in a
     * narrow 20-degree half-cone take the full hit (provisional, pending bio2-ds's own range). */
    {PE_RE_WEAPON_SPARK_BEAM, "sparkshot beam", 2600.0, 2600.0, 1, 0.883, 0, 0, 100},
};

/* One shell is one shot: PE's shotguns already hit several foes per command, natively, within a few
 * frames. The command's first hit is the aimed one and alone decides the area; its other native
 * hits keep their own damage. A new command needs the gauge to refill, far more than this window. */
enum { SHOT_FRAMES = 10 };
static const void *s_shot_action;
static int s_shot_frame = -1000;

static void area_hit(PeHookEnemyDamage *hit) {
    if (!hit->ordinary || !g_PlayerEntity || hit->source != g_PlayerEntity->state) return;
    const Combatant *aya = hit->source;
    const ItemDataRecord *gun = pe_equipped(0);
    /* a shot from the gun in hand: Aya's action id is the fired weapon's kind (2 shotgun, 5 launcher) */
    if (!gun || !aya->action || aya->action->actionCode.actionId != gun->kind) return;
    const PeRePlayApi *api = pe_service_get(RE_PLAY_SERVICE, RE_PLAY_SERVICE_VERSION);
    if (!api || api->struct_size < offsetof(PeRePlayApi, battle_foe_kind) + sizeof api->battle_foe_kind ||
        !api->weapon_role || !api->battle_foe_kind || !api->units_per_pe_unit) return;
    const int role = api->weapon_role(gun);
    const AreaRule *rule = NULL;
    for (unsigned i = 0; i < sizeof k_area_rules / sizeof *k_area_rules; i++)
        if (k_area_rules[i].role == role) rule = &k_area_rules[i];
    if (!rule) return;
    const int since = g_BattleFrameCounter - s_shot_frame;
    if (aya->action == s_shot_action && since >= 0 && since < SHOT_FRAMES) return;
    s_shot_action = aya->action;
    s_shot_frame = g_BattleFrameCounter;
    const PeFoe *primary = pe_foe_of(hit->target);
    const EnemyCombatant *core = primary ? pe_core(primary) : NULL;
    if (!core || core->hpAlive <= 0 || (rule->zombies_only && !room_zombie(api, primary))) return;
    const double scale = api->units_per_pe_unit() / 65536.0;
    if (scale <= 0) return;
    const double dx = ((double)primary->actor->pos_x - g_PlayerEntity->pos_x) * scale;
    const double dz = ((double)primary->actor->pos_z - g_PlayerEntity->pos_z) * scale;
    const double distance2 = dx * dx + dz * dz;
    /* the Sparkshot's arc to the aimed foe, also when the beam can't reach it */
    const int bolts = rule->role == PE_RE_WEAPON_SPARK_BEAM &&
                      api->struct_size >= offsetof(PeRePlayApi, battle_bolt) + sizeof api->battle_bolt && api->battle_bolt;
    if (bolts)
        api->battle_bolt(g_PlayerEntity->pos_x / 65536.0, g_PlayerEntity->pos_z / 65536.0,
                         primary->actor->pos_x / 65536.0, primary->actor->pos_z / 65536.0, 18);
    if (rule->range > 0 && distance2 > rule->range * rule->range) {
        pe_mod_log(MOD_ID, "battle: %s: foe %d at %.0f, out of range", rule->name, (int)(primary - s.foe), sqrt(distance2));
        return;
    }
    if (rule->kill) *hit->damage = core->hpAlive;
    const int share = rule->kill ? 0 : (*hit->damage * rule->share_pct + 99) / 100;
    const double reach2 = rule->reach * rule->reach;
    double nearest[2] = {reach2, reach2};
    for (int i = 0; i < s.foes; i++) {
        const PeFoe *foe = &s.foe[i];
        const EnemyCombatant *enemy = pe_core(foe);
        if (foe == primary || !enemy || enemy->hpAlive <= 0 || (rule->zombies_only && !room_zombie(api, foe))) continue;
        const double x = ((double)foe->actor->pos_x - g_PlayerEntity->pos_x) * scale;
        const double z = ((double)foe->actor->pos_z - g_PlayerEntity->pos_z) * scale;
        double d2;
        if (rule->cone) {
            /* from Aya, inside a 45-degree half-cone around the aimed foe */
            const double dot = dx * x + dz * z;
            d2 = x * x + z * z;
            if (distance2 <= 0 || dot <= 0 || dot * dot < rule->cone_cos2 * distance2 * d2) continue;
        } else {
            d2 = (x - dx) * (x - dx) + (z - dz) * (z - dz);   /* from the aimed foe */
        }
        if (d2 > nearest[1]) continue;
        const int at = d2 < nearest[0] ? 0 : 1;
        if (!at) {
            hit->spread[1] = hit->spread[0];
            nearest[1] = nearest[0];
        }
        hit->spread[at].target = foe->actor;
        hit->spread[at].damage = rule->kill ? enemy->hpAlive : (share > 0 ? share : 1);
        nearest[at] = d2;
    }
    int extra[2] = {-1, -1};
    for (int i = 0; i < s.foes; i++)
        for (int k = 0; k < 2; k++)
            if (hit->spread[k].target && hit->spread[k].target == s.foe[i].actor) extra[k] = i;
    for (int k = 0; bolts && k < 2; k++)      /* the beam's arcs to the extra foes */
        if (extra[k] >= 0)
            api->battle_bolt(g_PlayerEntity->pos_x / 65536.0, g_PlayerEntity->pos_z / 65536.0,
                             s.foe[extra[k]].actor->pos_x / 65536.0, s.foe[extra[k]].actor->pos_z / 65536.0, 18);
    pe_mod_log(MOD_ID, "battle: %s hit %d foes (foe %d at %.0f, hp %d, damage %d; extra foes %d, %d for %d, %d)",
               rule->name, 1 + (hit->spread[0].target != NULL) + (hit->spread[1].target != NULL),
               (int)(primary - s.foe), sqrt(distance2), core->hpAlive, *hit->damage, extra[0], extra[1],
               hit->spread[0].damage, hit->spread[1].damage);
}

static int pe_weapon_class_for_headshot(const PeRePlayApi *api, const ItemDataRecord *gun) {
    if (!gun) return -1;
    if (api && api->struct_size >= offsetof(PeRePlayApi, weapon_item) + sizeof api->weapon_item &&
        api->weapon_item && api->weapon_item(gun) == 0x0C) return 7; /* PE_RE_WCLASS_BOWGUN */
    switch (gun->kind) {
    case 0: return 6; /* Club */
    case 1: return 0; /* Handgun */
    case 2: return 1; /* Shotgun */
    case 3: return 2; /* SMG */
    case 4: return 3; /* Rifle / Magnum */
    case 5: return 4; /* Grenade */
    case 6: return 5; /* Rocket */
    default: return -1;
    }
}

static void headshot_hit(PeHookEnemyDamage *hit) {
    if (!hit->ordinary || !g_PlayerEntity || hit->source != g_PlayerEntity->state || *hit->damage <= 0) return;
    const PeFoe *primary = pe_foe_of(hit->target);
    const EnemyCombatant *core = primary ? pe_core(primary) : NULL;
    if (!primary || primary->room_slot < 0 || !core || core->hpAlive <= 0) return;
    const PeRePlayApi *api = pe_service_get(RE_PLAY_SERVICE, RE_PLAY_SERVICE_VERSION);
    if (!api || api->struct_size < offsetof(PeRePlayApi, battle_headshot) + sizeof api->battle_headshot ||
        !api->battle_headshot) return;
    const ItemDataRecord *gun = pe_equipped(0);
    const int wclass = pe_weapon_class_for_headshot(api, gun);
    if (wclass < 0) return;
    int hs = 0, decap = 0;
    const int next = api->battle_headshot((uint8_t)primary->room_slot, wclass,
                                          core->hpAlive, core->hpAliveCap, *hit->damage, &hs, &decap);
    if (!hs) return;
    *hit->damage = next;
    pe_mod_log(MOD_ID, "battle: %s on foe %d (wclass=%d, dmg=%d, hp=%d/%d)",
               decap ? "HEADSHOT DECAP" : "HEADSHOT", (int)(primary - s.foe),
               wclass, next, core->hpAlive, core->hpAliveCap);
    pe_toast(decap ? "Headshot! Decapitated!" : "Headshot!");
}

static int pe_on_enemy_damage(void *ctx, void *user) {
    PeHookEnemyDamage *hit = ctx;
    (void)user;
    if (!s.active || !s.foes || *hit->damage <= 0) return 0;
    headshot_hit(hit);
    area_hit(hit);
    if (hit->target != s.foe[0].actor) return 0;
    EnemyCombatant *enemy = pe_core(&s.foe[0]);
    if (!enemy || enemy->hpAlive <= 0) return 0;
    if (s.launcher >= LAUNCHER_WAITING && s.launcher < LAUNCHER_FIRED) {
        /* The native turn update applies instant death separately from damage.
         * Keep the scripted finisher reachable even after a lethal weapon proc. */
        enemy->coreFlags &= ~0x400u;
        if (*hit->damage >= enemy->hpAlive) *hit->damage = enemy->hpAlive - 1;
    }
    if (!s.canister_exposed || !g_PlayerEntity || hit->source != g_PlayerEntity->state || !hit->ordinary) return 0;
    const Combatant *aya = hit->source;
    const ItemDataRecord *weapon = pe_equipped(0);
    if (!weapon || weapon->kind < 1 || weapon->kind >= 8 || !aya->action ||
        aya->action->actionCode.actionId == 8) return 0;
    if (*hit->damage < enemy->hpAlive) *hit->damage = enemy->hpAlive;
    s.canister_exposed = 0;
    s.canister_detonated = 1;
    pe_toast("The gas canister exploded.");
    pe_mod_log(MOD_ID, "battle: Aya shot the Alligator's gas canister");
    return 0;
}

void pe_enemy_status_text(char *out, unsigned size) {
    const PeFoe *f = &s.foe[0];
    char seen[64] = "";
    EnemyCombatant *core;
    int i, dist = -1;
    if (!s.active) { snprintf(out, size, "%s", s.result[0] ? s.result : s_armed ? "ready for the next fight" : "none"); return; }
    if (!s.foes) { snprintf(out, size, "%s joining", s_roster[0]->pack.name); return; }
    const PeBattlePack *resource = f->resource;
    for (i = 0; i <= ROLE_SUMMON; ++i)
        if (f->seen & (1u << i)) snprintf(seen + strlen(seen), sizeof seen - strlen(seen), "%s%s", seen[0] ? "+" : "", k_role_names[i]);
    core = pe_core(f);
    if (core && g_PlayerEntity) dist = (int)pe_dist(f->actor, g_PlayerEntity);
    snprintf(out, size, "%s hp=%d/%d anim=%s lift=%d frames=%d tris=%d seen=%s hits=%d damage=%d dist=%d charge=%d foes=%d room=%d sent=%d sounds=%d texture=%s rot=%d to_aya=%d",
             resource->pack.name, core ? core->hpAlive : 0, resource->pack.hp, f->role >= 0 ? k_role_names[f->role] : "-",
             f->lift, f->drawn_frames, f->tris, seen, f->hits, f->damage_done, dist, core ? (int)core->curHP : 0, s.foes,
             s.room_enemies, s.sent_away, f->sounds, pe_tex_held(&resource->texture) ? "loaded" : "none", f->actor ? f->actor->rot_y & 0xFFF : -1,
             f->actor && g_PlayerEntity ? pe_angle_to(f->actor, g_PlayerEntity) : -1);
}

void pe_enemy_battle_init(void) {
    pe_scan();
    pe_hook_add(PE_HOOK_PLAYER_DEFEAT, pe_player_defeat, NULL, PE_PRIORITY_EARLY, MOD_ID);
    pe_hook_add(PE_HOOK_BATTLE_UPDATE, pe_on_battle, NULL, PE_PRIORITY_EARLY, MOD_ID);
    pe_hook_add(PE_HOOK_FRAME, pe_on_frame, NULL, PE_PRIORITY_NORMAL, MOD_ID);
    pe_hook_add(PE_HOOK_ACTOR_RENDER, pe_on_render, NULL, PE_PRIORITY_NORMAL, MOD_ID);
    pe_hook_add(PE_HOOK_HP_LOSS, pe_on_hp_loss, NULL, PE_PRIORITY_EARLY, MOD_ID);
    pe_hook_add(PE_HOOK_ENEMY_DAMAGE, pe_on_enemy_damage, NULL, PE_PRIORITY_LATE + 50, MOD_ID);
}

/* An imported room's enemy joins the running battle (docs/RE_PLAY_BATTLES.md, D6, D19): its pack
 * (shared with any of the same kind already in it), its texture, and an actor at x, z (16.16)
 * walking in from where it stood, its attack clock empty. The foe's index, or -1. */
int pe_enemy_battle_join(const char *pack, int room_slot, int x, int z) {
    char dir[1200];
    FieldActor *aya = g_PlayerEntity;
    if (!s.active || !s.joined || !aya || pe_alloc_foe_slot() < 0) return -1;
    const int written = snprintf(dir, sizeof dir, "%s/%s", s_dir, pack);
    if (written < 0 || (size_t)written >= sizeof dir) return -1;
    PeBattlePack *resource = pe_load(dir);
    if (!resource) return -1;
    if (!pe_texture_load(resource)) return -1;
    const int spawned = pe_spawn(resource, -1, -1, 0, x, aya->pos_y, z);
    if (!spawned) return -1;
    const int idx = spawned - 1;
    pe_bind_room_slot(&s.foe[idx], room_slot);
    pe_mod_log(MOD_ID, "battle: room slot %d (%s) joins in slot %d at %d,%d", room_slot, resource->pack.name, idx,
               x >> 16, z >> 16);
    return idx;
}

int pe_enemy_battle_foe_slots(PeEnemyBattleFoe *out, int max) {
    int n = 0;
    for (int i = 0; i < s.foes && n < max; i++) {
        const PeFoe *f = &s.foe[i];
        if (f->room_slot < 0 || !f->actor) continue;
        const EnemyCombatant *core = pe_core(f);
        out[n].room_slot = f->room_slot;
        out[n].winding_up = (f->attack || f->still || f->leap) && !f->blow_done;
        out[n].x = core ? f->actor->pos_x / 65536.0 : 0;
        out[n].z = core ? f->actor->pos_z / 65536.0 : 0;
        out[n].alive = pe_foe_slot_free(f) ? 0 : f->dead ? -2 : core ? core->hpAlive > 0 : -1;
        n++;
    }
    return n;
}

/* D10: the battle's targets in the director's order (on screen first, nearest first; `order` holds room
 * slots), the rest after them as PE sorted them, and unhurt riders (PeImpEnemyMount) last of all. A list PE has just built starts on the first; one already
 * shown keeps the target the player has chosen. */
void pe_enemy_battle_order_targets(const uint8_t *order, int n) {
    static BattleEntity *s_written[BATTLE_TARGET_CAPACITY];
    static int s_written_n;
    const int count = g_BattleTargetCount;
    if (!s.active || count < 2 || count > BATTLE_TARGET_CAPACITY) return;
    int fresh = count != s_written_n;
    for (int i = 0; i < count && !fresh; i++) fresh = g_BattleTargetList[i].actor != s_written[i];
    BattleEntity *const chosen = g_BattleTargetList[g_BattleTargetIndex].actor;
    int rank[BATTLE_TARGET_CAPACITY];
    for (int i = 0; i < count; i++) {
        rank[i] = n + i;
        for (int f = 0; f < s.foes; f++) {
            if ((BattleEntity *)s.foe[f].actor != g_BattleTargetList[i].actor || s.foe[f].room_slot < 0) continue;
            if (s.foe[f].mount.seats > 0 && s.foe[f].mount.unhurt) { rank[i] = n + count + i; break; }   /* nothing to beat: last */
            for (int k = 0; k < n; k++)
                if (order[k] == s.foe[f].room_slot) { rank[i] = k; break; }
            break;
        }
    }
    for (int i = 1; i < count; i++)                    /* stable: ties keep PE's nearest-first */
        for (int j = i; j > 0 && rank[j] < rank[j - 1]; j--) {
            const BattleTarget t = g_BattleTargetList[j];
            const int r = rank[j];
            g_BattleTargetList[j] = g_BattleTargetList[j - 1], rank[j] = rank[j - 1];
            g_BattleTargetList[j - 1] = t, rank[j - 1] = r;
        }
    if (fresh) {
        char line[96];
        int at = 0;
        g_BattleTargetIndex = 0;
        for (int i = 0; i < count && at < (int)sizeof line - 8; i++)
            at += snprintf(line + at, sizeof line - at, " %d", rank[i] < n ? order[rank[i]] : -1);
        static char s_last[96];
        if (strcmp(line, s_last)) pe_mod_log(MOD_ID, "battle: targets in order (room slots):%s", line);
        snprintf(s_last, sizeof s_last, "%s", line);
    }
    else
        for (int i = 0; i < count; i++)
            if (g_BattleTargetList[i].actor == chosen) { g_BattleTargetIndex = (s8)i; break; }
    for (int i = 0; i < count; i++) s_written[i] = g_BattleTargetList[i].actor;
    s_written_n = count;
}

/* The chosen target's position (16.16), for its marker: 0, or -1 with no target shown. */
int pe_enemy_battle_chosen_target(int *x, int *z) {
    if (!s.active || g_BattleModeState == 0 || g_BattleTargetCount <= 0 ||
        g_BattleTargetIndex < 0 || g_BattleTargetIndex >= g_BattleTargetCount) return -1;
    const BattleEntity *a = g_BattleTargetList[g_BattleTargetIndex].actor;
    if (!a) return -1;
    *x = ((const FieldActor *)a)->pos_x, *z = ((const FieldActor *)a)->pos_z;
    return 0;
}
