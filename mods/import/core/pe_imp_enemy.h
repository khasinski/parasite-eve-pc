#ifndef PE_IMP_ENEMY_H
#define PE_IMP_ENEMY_H
/* An enemy profile: how a source game's monster fights in the host game. Data owned by the source
 * game's mod (pe_src_re3 holds Nemesis's), the counterpart of a rig for costumes; the host's enemies
 * builder (PE1: pe_enemy_import) turns the asset's Model + Animation + sounds into an enemy pack.
 * Sizes are in the host's field units: the host says how big a person is there (see
 * pe_imp_enemy_defaults). The profile's balance (hp, speed, radius) is PE1's battle format today. */
#include <stddef.h>
#include <stdint.h>

#define PE_IMP_ENEMY_ANIMS 16
#define PE_IMP_ENEMY_NAMED 6
#define PE_IMP_ENEMY_ATTACKS 4
#define PE_IMP_ENEMY_SEATS 8
enum { PE_IMP_CUE_ATTACK, PE_IMP_CUE_HURT, PE_IMP_CUE_DIE, PE_IMP_CUE_COUNT };
typedef struct { const char *sound[PE_IMP_CUE_COUNT]; } PeImpEnemyCues;

typedef struct PeImpEnemyProfile {
    const char *name;                         /* "Nemesis" */
    const char *moves;                        /* the Animation's local ID ("enemy/nemesis/moves") */
    const char *sounds;                       /* sound IDs: this followed by the number (two digits,
                                               * "sound/e_34/tone"), NULL: none */
    int sound_count;
    int hp, exp, defense;
    int height;                               /* floor to the top of the head, host field units */
    int yaw;                                  /* turn so +z faces the player (4096 = a full turn) */
    /* roles idle, walk, hurt, die and every attack's own name -> a move of the Animation */
    struct { const char *name; int move; } anim[PE_IMP_ENEMY_ANIMS];
    /* power: the game's attack power; range: reach in host field units (0: measured, how far in front
     * the model gets at the blow frame, at least its radius, plus the player's half width); hit: the frame
     * the blow lands
     * (0: the move's first frame marked PE_IMP_EVENT_HIT, else where it reaches furthest forward) */
    struct { const char *anim; int power, range, hit; } attack[PE_IMP_ENEMY_ATTACKS];
    int speed, charge, radius, stagger;       /* as the pack's "behavior" (pe_enemy_pack.h) */
    const char *next_form;                    /* full asset ID; empty or NULL ends the fight */
    const PeImpEnemyCues *cues;                /* source defaults for profiles without an event bank */
} PeImpEnemyProfile;

/* Assets "<game>:<local ID>" fight with this profile ("re3", "enemy/nemesis"): exact match. */
int pe_imp_add_enemy(const char *game, const char *local_id, const PeImpEnemyProfile *p);
const PeImpEnemyProfile *pe_imp_enemy_for(const char *asset_id);

/* A game's monsters that no profile names fight with a guessed one (pe_imp_guess.c); what the
 * guess can't see comes from both sides. The guest's frame: `yaw` turns its models to face +z (the
 * player), `person` is how tall a grown man stands in its own units. The host's: how tall that man
 * stands in its field units (`host_person`). pe_imp_enemy_defaults gives the guess its yaw and
 * scale (per mille, host units per guest unit). A game without a frame still builds (yaw 0, scale 0:
 * the guess's own size). */
int pe_imp_set_enemy_frame(const char *game, int yaw, int person);
int pe_imp_enemy_defaults(const char *game, int host_person, int *yaw, int *scale);   /* 0, or -1: none set */

/* A monster's strength as its own game sets it, where that's known: `life` (its hit points) and,
 * optionally, `power` for its attacks (0: guessed). It overrides the guess's height rule (a story
 * boss isn't just a tall zombie); unknown models keep the guess. Assets "<game>:<local ID>"
 * ("re2:enemy/em31"); a variant ("re2:enemy/em31-cdemd2") takes its base model's. */
int pe_imp_add_enemy_strength(const char *asset_id, int life, int power);
int pe_imp_enemy_strength(const char *asset_id, int *life, int *power);   /* 0, or -1: not known */

/* Which model a room's enemy placement of `kind` is (the number the game's room scripts place it by,
 * RE2's enemy id): a game registers its own ("re2", 0x31, "enemy/em31"), so a fight started from an
 * imported room can bring that room's creature. `asset_id` gets "<game>:<local ID>". 0, or -1. */
int pe_imp_add_enemy_kind(const char *game, unsigned kind, const char *local_id);
int pe_imp_enemy_kind_asset(const char *game, unsigned kind, char *asset_id, size_t n);
/* For games with a placement table, only mapped models and their variants are eligible. */
int pe_imp_enemy_model_allowed(const char *asset_id);
int pe_imp_set_enemy_next_form(const char *game, unsigned kind, unsigned next);
int pe_imp_enemy_next_form(const char *asset_id, char *out, size_t size);
/* Original moves the source reader has identified. -1 guesses and -2 means no separate clip. */
enum { PE_IMP_MOVE_GUESS = -1, PE_IMP_MOVE_NONE = -2 };
/* What a named clip is for in the source's own code, so a checker knows how it can land (0: not said,
 * which a checker reports for review): moving the body only (a leap's wind-up or landing), a blow that
 * lands on source frames from..to of the clip (to < from: on any frame, by the source's own test),
 * played on the player once she is dead, or the source's own death. */
enum { PE_IMP_CLIP_UNSAID, PE_IMP_CLIP_TRAVEL, PE_IMP_CLIP_BLOW, PE_IMP_CLIP_AFTER_KILL, PE_IMP_CLIP_DEATH };
typedef struct {
    unsigned parent, type_mask, type;
    int part, seats, unhurt;
    int seat[PE_IMP_ENEMY_SEATS][3];
} PeImpEnemyMount;
typedef struct {
    int attack, hurt, walk, die;
    unsigned attack_frames; /* minimum duration for a source pose held by the AI */
    int leap_height, leap_reach; /* optional procedural hop in source model units */
    /* The source's own further attacks ("attack2".."attack4") and its flinches from behind
     * ("hurt_back") and a second one from the front ("hurt_alt"), by move; 0: none (a move 0 is
     * never one of these). Unlike the four above, these are never guessed. */
    int more_attacks[3];
    int hurt_back, hurt_alt;
    /* Further clips the host's battle looks up by name (a licker's leap: "leap_start", "leap",
     * "leap_land"), by move, and what each is for (PE_IMP_CLIP_*, with a blow's frames); a NULL
     * name ends the list. Never guessed. */
    struct { const char *name; int move, use, from, to; } named[PE_IMP_ENEMY_NAMED];
    const char *bank; /* optional catalog suffix; move numbers are local to this animation bank */
    unsigned idle_move_plus_one; /* source idle move + 1; zero leaves it to the guesser */
    /* The frames on which the source's own code lets an attack move land, first and last, where its
     * clip doesn't mark them: the hit frame (and its cue) is picked from these only. `to` 0 ends the list. */
    struct { int move, from, to; } hit_window[PE_IMP_ENEMY_ATTACKS];
    /* Attack moves that land when the source's body touches the player on any frame of the clip (a moth
     * flying into her), so no frame of the pose is the contact one; by move, 0 ends the list. */
    int touch[PE_IMP_ENEMY_ATTACKS];
    /* An enemy the source keeps on another one's body (RE2's G arms on its last form): the parent's
     * kind, the part of the parent's model it rides on, and its seats, each an offset in source model
     * units in that part's own axes. Seat n is the rider that stands n + 1 places after its parent in
     * the room's list; only riders whose behaviour word gives `type` under `type_mask` ride (others
     * stay as the source places them). `unhurt`: the source gives the rider no life of its own, so a
     * shot doesn't hurt it, it isn't a foe to beat and it goes when its parent dies. seats 0: none. */
    PeImpEnemyMount mount;
} PeImpEnemyMoveHints;
int pe_imp_set_enemy_move_hints(const char *game, unsigned kind, PeImpEnemyMoveHints hints);
PeImpEnemyMoveHints pe_imp_enemy_move_hints(const char *asset_id);
/* The seat a game's `rider` placement (its kind, behaviour word and room slot) takes on a `parent`
 * placement by the rider's mount hints, or -1 when it doesn't ride on that one. */
int pe_imp_enemy_mount_seat(const char *game, unsigned rider_kind, unsigned behaviour, int rider_slot,
                            unsigned parent_kind, int parent_slot);
/* Catalog animation for the source combat move numbers, defaulting to /moves. */
int pe_imp_enemy_moves_id(const char *asset_id, char *out, size_t size);
int pe_imp_add_enemy_cues(const char *asset_id, const PeImpEnemyCues *cues);
const PeImpEnemyCues *pe_imp_enemy_cues(const char *asset_id);

/* Optional opening poses for a placed creature. A source reader owns the static table,
 * terminated by a NULL name. Move indices use the catalogued animation's order. */
typedef struct {
    const char *name;
    uint16_t mask, value;
    int move, wake_move;            /* -1 when there is no get-up move */
} PeImpEnemyStart;
#define PE_IMP_ENEMY_WAKE_SUFFIX "_wake"
int pe_imp_set_enemy_starts(const char *game, unsigned kind, const PeImpEnemyStart *starts);
const PeImpEnemyStart *pe_imp_enemy_starts(const char *asset_id);

typedef enum {
    PE_IMP_ENEMY_UPRIGHT, PE_IMP_ENEMY_CRAWLER, PE_IMP_ENEMY_FLYER, PE_IMP_ENEMY_FIXED, PE_IMP_ENEMY_SCENE
} PeImpEnemyBody;
int pe_imp_set_enemy_body(const char *game, unsigned kind, PeImpEnemyBody body);
PeImpEnemyBody pe_imp_enemy_body(const char *asset_id);

/* The Resident Evil games' frame (1, 2 and 3 share the EMD's axes and units): their models face +x,
 * and a grown man stands about 2900 units tall. */
#define PE_RE_ENEMY_YAW 3072
#define PE_RE_PERSON 2900

#endif
