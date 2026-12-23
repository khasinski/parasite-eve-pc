#ifndef PE_ENEMY_CONTROL_H
#define PE_ENEMY_CONTROL_H

/* "enemy_control" v1 (pe_enemy_import): a mod fights an imported enemy its own way.
 *
 * An imported enemy fights by PE's own rules (pe_enemy_battle.c): it turns to Aya, walks up and plays
 * its attacks in turn when its time bar is full. A mod that knows how the enemy fought in its own game
 * adds a controller. As each imported enemy joins a battle (and at each new form) every controller
 * is asked, in the order they were added, whether it takes that enemy; the first that does gets its
 * `think` each battle frame from then on, while the enemy lives and the battle's time runs, in place
 * of PE's own choices. PE still advances its clip, plays the clips' sounds, keeps the game's targets
 * on it, and runs its death (its die clip or the one set_death chose, the game's fade, the next form).
 *
 * In `think` the mod looks at the view and acts through this service: play a clip, move, turn, raise
 * the body, strike Aya through the game's own enemy-hit path, spend its turn, hold her. The actions
 * take the enemy's number (`foe`) and work only during that enemy's think (set_death excepted);
 * outside it they do nothing and return -1. It can also end itself: leave (gone, unbeaten) or defeat
 * (beaten now).
 *
 * Units are PE's: field units, 4096 a turn (0 faces +z, a quarter turn faces +x), the battle's 30
 * frames a second, the game's HP. A pack's clips, bones and sizes are in pe_enemy_pack.h; a mod reads
 * them from `pack` (its clips by name, an attack's source `move`, a clip's `travel`).
 *
 * Main thread only. Add controllers in init: list "pe_enemy_import" in the mod's requires. */

#include <stdint.h>
#include "pe_enemy_pack.h"

#define PE_ENEMY_CONTROL "enemy_control"
#define PE_ENEMY_CONTROL_VERSION 1
#define PE_ENEMY_CONTROLLERS_MAX 8

/* What think returns */
enum {
    PE_CONTROL_DONE,     /* the controller has done this frame */
    PE_CONTROL_OWN       /* PE's own rules run this frame (the controller has nothing to do just now) */
};

typedef struct PeEnemyFoeView {
    uint32_t struct_size;
    const PeEnemyPack *pack;      /* its pack (this form's) */
    int form;                     /* 0 its first form */
    double x, z;                  /* where it stands */
    int lift;                     /* drawn this far above its floor */
    int facing;
    int anim;                     /* the clip playing (pack->anim), -1 none */
    double frame;                 /* and its frame, already advanced for this battle frame */
    int clip_done;                /* a clip that doesn't loop is on its last frame */
    int hp, hp_max;
    int hurt;                     /* the HP it lost since its last think (0: none) */
    int ready;                    /* its time bar is full (spend_turn empties it) */
    unsigned frames;              /* battle frames it has been thought for */
    double aya_x, aya_z;          /* where Aya stands */
    double aya_dist;              /* how far she is, centre to centre */
    int aya_bearing;              /* her bearing off its facing, -2048..2047: face(facing + aya_bearing) faces her */
    int aya_hp, aya_hp_max;       /* 0 hp: she is down */
    int holding;                  /* this enemy holds her (hold) */
    int slot;                     /* the slot a mod's battle gave it (pe_enemy_battle_api.h), -1: none */
} PeEnemyFoeView;

typedef struct PeEnemyController {
    const char *name;             /* for the log */
    void *user;                   /* passed back to every call */
    /* 1 if it takes enemy `foe`, made from `pack` (its source in pack->source), else 0. */
    int (*claim)(void *user, int foe, const PeEnemyPack *pack);
    /* One battle frame for the enemy: PE_CONTROL_DONE, or PE_CONTROL_OWN. */
    int (*think)(void *user, int foe, const PeEnemyFoeView *view);
    /* The enemy is no longer this controller's: dead, a new form (asked again), or the battle over.
     * Optional. */
    void (*release)(void *user, int foe);
} PeEnemyController;

typedef struct PeEnemyControlApi {
    uint32_t struct_size;
    /* In init. 0, or -1: no room, or no claim or think. `c` must stay valid. */
    int (*add_controller)(const PeEnemyController *c);
    /* Plays clip `anim` of its pack from frame 0, looping or holding its last frame. 0, or -1. */
    int (*play)(int foe, int anim, int loop);
    /* Puts the clip playing on frame `frame` (to hold a pose, or to skip). 0, or -1. */
    int (*set_frame)(int foe, double frame);
    /* Moves it by dx, dz; the game's floor and wall checks apply, as to a walk. 0, or -1. */
    int (*move)(int foe, double dx, double dz);
    /* Turns it to face `facing`. 0, or -1. */
    int (*face)(int foe, int facing);
    /* Draws it `lift` above its floor from now on (a leap, a flyer); PE's own altitude rule stops for
     * this enemy until the battle ends. 0, or -1. */
    int (*set_lift)(int foe, int lift);
    /* Where the point `local` of bone `bone` stands now (`local` in that bone's own axes, pack units;
     * {0,0,0}: its joint), in the field: x, y (down), z. 0, or -1. */
    int (*bone_point)(int foe, int bone, const double local[3], double out[3]);
    /* A blow lands on Aya through the game's enemy-hit path: her hit reaction, the number shown. With
     * `loss` -1 she loses what the game works out from `power` (her defense and armor come off it);
     * else exactly `loss` HP (0: a touch that takes none). With `floor`, a blow she lives through
     * leaves her at least `floor` HP. 1 if it landed, 0 if she can't be struck now (down, or a blow
     * already on its way), -1 outside think. */
    int (*strike)(int foe, int power, int loss, int floor);
    /* Its time bar empties, as when it attacks. 0, or -1. */
    int (*spend_turn)(int foe);
    /* While `distance` > 0, Aya is kept `distance` in front of it every frame (a grab); 0 lets her go.
     * One enemy holds her at a time: -1 while another does. She is let go when it dies or the battle
     * ends. 0, or -1. */
    int (*hold)(int foe, double distance);
    /* Plays sound `sound` of its pack (its "sounds"), as a clip's events do. 0, or -1. */
    int (*sound)(int foe, int sound);
    /* It leaves the battle now, unbeaten: no death, no EXP, and it no longer counts toward the
     * victory (a part that goes with its body). Its controller is released. 0, or -1. */
    int (*leave)(int foe);
    /* It is beaten now: its HP goes to 0 without a number shown, and its death runs (its next form
     * comes, if it has one). Its EXP is given. 0, or -1. */
    int (*defeat)(int foe);
    /* The clip its death plays, held on its last frame until the game's fade: `anim` of its pack, or
     * -1 for its pack's die clip. Unlike the other actions this works on a standing enemy at any
     * time, so a damage hook that kills it can pick its death too. 0, or -1. */
    int (*set_death)(int foe, int anim);
    /* With `on`, its think goes on once Aya is down (0 HP), until the battle ends, even while the
     * battle's time is stopped, and a hold keeps her where it holds her (a finishing move). strike
     * returns 0 while she is down. 0, or -1. */
    int (*think_after_aya)(int foe, int on);
    /* Its death holds the pose it is beaten in (the clip and frame it had) for `frames` battle frames,
     * 1..250, in place of a death clip, then the game's fade (a body blown apart, its parts flying).
     * Like set_death it works on a standing enemy at any time; the later of the two is the one kept.
     * 0, or -1. */
    int (*set_death_pose)(int foe, int frames);
} PeEnemyControlApi;

#endif
