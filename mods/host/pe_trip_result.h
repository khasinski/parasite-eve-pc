#ifndef PE_TRIP_RESULT_H
#define PE_TRIP_RESULT_H
/* A battle trip from an imported room (pe_re_play's "re_play" service, re_play_api.h): the fight
 * stands in for a group of the room's enemies. Arm it before pausing the room.
 * Report any recorded defeats once that room runs again. Each defeated slot is
 * beaten through defeated_slot(), its killed flag set, or for a boss with none its death seen by
 * the scripts (5-09's G, the lab lift's, 7-04's). Portable: only the service API. */
#include <stddef.h>
#include <stdint.h>

#include "re_play_api.h"

#define PE_TRIP_FOES_MAX PE_RE_BATTLE_MAX_FOES
#define PE_TRIP_SLOTS_MAX 16   /* full-wave battles can roll through all 16 room slots */
#define PE_TRIP_GROUP_MAX 3    /* pe_trip_approach's group, by distance (without a camera to ask) */

typedef struct {
    int armed;                  /* a room to report to */
    int count;
    unsigned defeated;          /* bit per selected placement that actually spawned and died */
    int canister_detonated;
    unsigned session;           /* the imported game's session the battle began in (0: not known) */
    uint32_t stage, room;
    char game[16];
    uint8_t slot[PE_TRIP_SLOTS_MAX];
} PeTripResult;

/* Keep up to PE_TRIP_FOES_MAX mapped placements whose packs the caller accepts, in room order.
 * Pass NULL for prepare to accept all mapped placements. */
int pe_trip_arm(PeTripResult *t, const PeReRoomEvent *room,
                int (*prepare)(const char *asset, int already_selected, const char *entrance,
                               const PeReEnemyPlacement *placement, void *ctx), void *ctx);
/* Nearest eligible enemy and neighbors on the same floor. An indoor approach
 * uses the host's collision callback for the lead and each neighbor. */
#define PE_TRIP_APPROACH_REARM 2600
int pe_trip_approach(const PeReRoomEvent *room, double x, double z, int floor,
                     int (*reachable)(double, double, double, double), PeReEnemyPlacement *out);
/* Select from the source-room snapshot using the same rules on each native host. */
int pe_trip_select_approach(const PeRePlayApi *api, const PeReRoomEvent *room, double x, double z, int floor,
                            PeReEnemyPlacement *out);
/* The scripted boss the session has ready, then what rides on it (pe_imp_enemy_mount_seat); 0: none. */
int pe_trip_select_boss(const PeRePlayApi *api, const PeReRoomEvent *room, PeReEnemyPlacement *out);
/* The imported game's session now (PeRePlayApi.session_id), 0 when none or not told. Set a trip's
 * `session` from it when arming: a result is reported only to the session it was fought for. */
unsigned pe_trip_session(const PeRePlayApi *api);
/* Append a room slot that joined mid-battle (wave reinforcement) if not already recorded. */
int pe_trip_add_slot(PeTripResult *t, uint8_t slot);
void pe_trip_defeated(PeTripResult *t, unsigned defeated);
/* Records consecutive defeats for callers that only have a count. */
void pe_trip_won(PeTripResult *t, int defeated);
/* Each frame after the trip: report the recorded defeats. Returns the number reported,
 * 0 while the room isn't back yet, -1 when there's nothing to
 * report or it can't be (another room, no defeated_slot). */
int pe_trip_report(PeTripResult *t, const PeRePlayApi *api);

#endif
