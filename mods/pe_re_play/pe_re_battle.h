#ifndef PE_RE_BATTLE_H
#define PE_RE_BATTLE_H

#include "pe_re_battle_rules.h"

typedef enum {
    PE_RE_BATTLE_IDLE, PE_RE_BATTLE_STARTING, PE_RE_BATTLE_RUNNING,
    PE_RE_BATTLE_ENDING, PE_RE_BATTLE_GRACE
} PeReBattlePhase;

typedef enum {
    PE_RE_BATTLE_FOE_NONE, PE_RE_BATTLE_FOE_QUEUED, PE_RE_BATTLE_FOE_JOINED,
    PE_RE_BATTLE_FOE_DEAD, PE_RE_BATTLE_FOE_LEFT
} PeReBattleFoeState;

typedef struct {
    uint8_t slot;
    PeReBattleFoeState state;
    double x, z;
    int visible;
} PeReBattleFoe;

typedef struct {
    double seconds, distance;
    int halve_on_repeat;
} PeReBattleSettings;

typedef struct {
    unsigned escapes;
    int frames;
    double distance;
} PeReBattleGrace;

typedef struct {
    PeReBattlePhase phase;
    const PeReBattleRules *rules;
    uint32_t stage, room;
    int floor;
    double aya_x, aya_z;
    int camera;
    PeReBattleFoe foe[PE_RE_ENEMIES_MAX]; /* indexed by room slot */
    uint8_t initial_slots[PE_RE_ENEMIES_MAX]; /* first roster, in join order */
    int initial_count;
    int joined;
    unsigned alert[PE_RE_ENEMIES_MAX];
    uint32_t field_ready, pending_actors;
    unsigned victory_left;
    uint32_t field_generation[PE_RE_ENEMIES_MAX];
    uint8_t field_kind[PE_RE_ENEMIES_MAX], field_flag[PE_RE_ENEMIES_MAX];
    unsigned investigating[PE_RE_ENEMIES_MAX];
    double sound_x, sound_z;
    int sound_pending;
    int (*reachable)(double x, double z, double target_x, double target_z);
    uint8_t waiting[PE_RE_ENEMIES_MAX];
    int waiting_count;
    PeReBattleSettings settings;
    PeReBattleGrace grace[PE_RE_ENEMIES_MAX];
    int grace_frames; /* longest active grace remaining */
    int boss_fight;
    PeReBossFight boss;
} PeReBattle;

typedef enum {
    PE_RE_BATTLE_EV_NONE, PE_RE_BATTLE_EV_JOIN, PE_RE_BATTLE_EV_CAMERA, PE_RE_BATTLE_EV_END
} PeReBattleEventKind;
typedef struct { PeReBattleEventKind kind; uint8_t slot; int camera; } PeReBattleEvent;

/* Initialize before use to set the grace defaults. The adapter may override settings from F1. */
void pe_re_battle_init(PeReBattle *);
/* A new session's director: no battle, grace, alert or room of the one before; the settings stay
 * (they are the player's, set from F1). */
void pe_re_battle_reset(PeReBattle *);
/* Advance only on free field ticks. The return mask marks investigating
 * or approaching enemies. field_ready is the subset eligible to start combat. */
uint32_t pe_re_battle_field(PeReBattle *, const PeReSession *, const PeReBattleRules *,
                            const PeReEnemyPlacement *, int count, double x, double z, int floor);

/* A zero-initialized director is also usable with grace disabled. The lead is already selected by the encounter adapter.
 * Visibility affects targeting. Ordinary joins use distance and the optional reachability check. */
int pe_re_battle_begin(PeReBattle *, PeReSession *, const PeReBattleRules *,
                       const PeReEnemyPlacement *lead, int (*in_view)(const PeReEnemyPlacement *));
/* Drive once per frame, including during field grace. The visibility callback uses the
 * current backdrop. A JOIN is committed only when there is room for its event. */
int pe_re_battle_step(PeReBattle *, PeReSession *, double aya_x, double aya_z, int time_runs,
                      int (*in_view)(const PeReEnemyPlacement *), PeReBattleEvent *, int max);
/* A shot is sampled on the next running tick. A rejected actor stays in the field
 * for the rest of the encounter and must never count as a defeat. */
void pe_re_battle_noise(PeReBattle *, double x, double z);
/* A pending actor occupies capacity but stays field-owned until confirmed. */
int pe_re_battle_handoff(PeReBattle *, uint8_t slot, int ready);
int pe_re_battle_reject(PeReBattle *, uint8_t slot);
void pe_re_battle_foe_moved(PeReBattle *, uint8_t slot, double x, double z);
/* 1 when this marked a joined foe dead (its kill counts once), else 0 */
int pe_re_battle_foe_died(PeReBattle *, uint8_t slot);
/* On escape, retain survivors' room positions and start their individual grace periods. */
void pe_re_battle_end(PeReBattle *, PeReSession *, int escaped);
/* Global gate allows other foes during grace. Use the slot gate when choosing a lead. */
int pe_re_battle_encounter_allowed(const PeReBattle *);
int pe_re_battle_encounter_allowed_for(const PeReBattle *, const PeReSession *, uint8_t slot);
/* Live joined slots, visible first and then by distance to Aya. Writes at most max slots. */
int pe_re_battle_target_order(const PeReBattle *, uint8_t *slots, int max);

typedef struct { double x, z; } PeReBattlePoint;
typedef struct { PeReBattlePoint min, max; } PeReBattleBounds;

/* Room bounds relative to Aya at battle start, in room units. Host bounds and zone clearance
 * use host units. Returns 1 if the scaled room fits beside the zones. */
int pe_re_battle_anchor(PeReBattleBounds room, PeReBattleBounds host, PeReBattleBounds zones,
                        double scale, double clearance, PeReBattlePoint *out);
PeReBattlePoint pe_re_battle_to_host(PeReBattlePoint room, PeReBattlePoint origin,
                                    PeReBattlePoint anchor, double scale);
PeReBattlePoint pe_re_battle_to_room(PeReBattlePoint host, PeReBattlePoint origin,
                                    PeReBattlePoint anchor, double scale);

/* Room units per host unit (k). In the field it follows the player's size setting (percent):
 * size 200 makes the room twice as big around her. Battles always use size 100's k (S5, D16):
 * weapon ranges, foe reach and positions are in host units, so a battle plays the same at every
 * size. Clamped to 1..40; 0 if the heights aren't known. */
double pe_re_battle_room_scale(double person_height, double player_height, int size_percent, int in_battle);

#endif
