/* A scripted run through an RE-Play game with the real play session (mods/pe_re_play), without the
 * game: from its first room, it goes where a player can go and does what a player does. It takes doors (locks
 * included: a key opens what it opens), picks up what lies in reach, uses a held item where the
 * room arms it, and lets the room's scripts run between moves. Rooms are left only through their
 * doors. It manages its pocket at live item boxes and verifies saves at typewriters. It stops
 * when nothing new opens up, and reports how far it got: rooms reached, items
 * found, doors still locked and why, the first typewriter and the doors that lead to it.
 *
 * The route (the doors to the first typewriter, by room and door index) is written to
 * PE_TEST_RE_ROUTE when set, for the in-game replay. It also notes, room by room, which script
 * commands ran and what was drawn there (scene objects, see-through, water, colour and texture
 * changes, a mirror), and picks the fewest rooms that show all of it: a first playtest's list,
 * written to PE_TEST_RE_COVERAGE when set.
 *
 * Game by game (tests/pe_re_route_game.h): the first game whose disc variable is set runs (RE2:
 * PE_TEST_RE2_DISC, disc 1 Leon, disc 2 Claire), or the one PE_TEST_RE_GAME names ("re2"); skipped
 * with no disc. One game a run: the bot keeps what it learnt in statics. No disc data is kept beyond the test's own store. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <SDL3/SDL.h>

#include "pe_imp.h"
#include "pe_imp_world.h"
#include "pe_imp_internal.h"
#include "pe_imp_logic.h"
#include "pe_imp_room.h"
#include "pe_re_save.h"
#include "pe_re_session.h"
#include "pe_re_skip.h"
#include "pe_re_story.h"
#include "pe_re_zone.h"
#include "pe_re_objects.h"
#include "pe_re_route_game.h"
#include "pe_re_route_cover.h"
#include "re_encounter_rooms.h"
#include "pe_re_route_heap.h"
#include "pe_re_route_trace.h"
#include "pe_frame_cost.h"

static int s_fail;
static PeReEffectAudit s_effects;                /* every effect the room scripts start (T1-1 audit) */
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); s_fail = 1; } } while (0)

static const char *s_store = "pe-re-route-test/store";
static const PeReRouteGame *G;          /* the game being run */

#define ROOMS 2048                      /* stage << 8 | room */
#define DOORS 32
#define EVENTS 8                        /* zones that took her to another room, per room */
#define MOVES_MAX 3000
#define SETTLE 90                       /* frames of the room's scripts after coming in */

enum { DOOR_UNTRIED, DOOR_OPENS, DOOR_LOCKED, DOOR_NOT_SET };
typedef struct {
    int seen, parent, parent_door, order;
    int door_state[DOORS], door_tried_at[DOORS], door_to[DOORS], door_zone[DOORS], door_key[DOORS];
    char door_said[DOORS][160];
    int searched_at;                    /* progress when its pickups and item spots were last done */
    int typewriter, item_box;
    int nevent, event_zone[EVENTS], event_to[EVENTS];   /* examining zone event_zone took her to event_to */
    int checkpointed, reloaded, typed_reload;
    int unfinished;                     /* a zone took her away before search was done here */
    int foes, fight;                    /* enemies still standing here (last visit); go and fight them (when stuck) */
    unsigned char door_variable[DOORS]; /* took her somewhere else than it says (an elevator): tried again when stuck */
} Room;
static Room s_room[ROOMS];
static int s_progress = 1;              /* goes up with each item taken or used: locked doors are retried */
static int s_order;
static unsigned char s_needed[256];     /* items a door or an item spot asked for: never put away */
static int s_box_visits, s_saves, s_saved_box, s_reloads, s_typed_reloads;
static int s_box_item = -1, s_box_origin, s_box_return = -1;
static int s_tried_use[256];            /* progress when a use left the item in the pocket */

static int key_of(const PeReSession *s) { return (int)(s->stage << 8 | (s->room & 0xFF)); }
static int no_saves(const PeReSession *s) { return G->no_saves && G->no_saves(s); }

static void request_box(const PeReSession *s, int item) {
    if (no_saves(s) || s_box_item > 0 || s_box_item == item) return;
    s_box_item = item;
    s_box_origin = key_of(s);
}

static int boxed_item(const PeReProgress *p, unsigned item) {
    for (int i = 0; i < p->boxed; i++) if (p->box[i].item == item) return i;
    return -1;
}

static void request_box_item(const PeReSession *s, uint16_t item) {
    if (boxed_item(&s->progress, item) >= 0) request_box(s, item);
}
static void zone_centre(const PeImpZone *z, double *x, double *z_) {
    *x = *z_ = 0;
    for (int c = 0; c < 4; c++) *x += z->x[c] / 4.0, *z_ += z->z[c] / 4.0;
}
static FILE *s_log;
static const char *room_name(int key, char *out, size_t n);

/* A zone handed to the mod: a computer is answered yes (a card used when it asks). */
static void handed(PeReSession *s) {
    char here[8];
    if (s->zone.sce != PE_RE_ZONE_WINDOWS) return;
    const int wants = G->computer_item ? G->computer_item(s) : -1;   /* the card its question asks for */
    if (wants >= 0 && !pe_re_has(&s->progress, (uint16_t)wants)) request_box_item(s, (uint16_t)wants);
    PeReComputer c = pe_re_session_computer(s, 0);
    if (c == PE_RE_COMPUTER_ASK) c = pe_re_session_computer(s, 1);
    const char *word = G->computer_word ? G->computer_word(s) : NULL;
    if (c == PE_RE_COMPUTER_TYPE) c = pe_re_session_computer_typed(s, word ? word : "");
    if (c == PE_RE_COMPUTER_TYPE) fprintf(s_log, "  %s: computer wants a word this run doesn't know\n", room_name(key_of(s), here, sizeof here));
    fprintf(s_log, "  %s: computer: %s\n", room_name(key_of(s), here, sizeof here), s->said);
}

static int events_running(const PeReSession *s) {
    for (int t = 2; t < PE_RE_TASKS; t++) if (s->run.task[t].status) return 1;
    return 0;
}

/* Answers to the scripts' questions ("Will you move it?"): bit k of s_answers answers the k-th question
 * asked since it was set, 1 = No; the game's entry puts it where its scripts read it. Default: always Yes. */
static unsigned s_answers;
static int s_answered, s_asked;
static void set_answers(unsigned pattern) { s_answers = pattern, s_answered = 0; }
/* A frame with nothing answered, noted for the coverage report all the same */
static int s_heap_last_key = -1;
static void note_heap_frame(int key) {
    if (key == s_heap_last_key) return;
    s_heap_last_key = key;
    const size_t now = pe_re_heap_in_use();
    if (!now) return;
    const size_t cache = pe_imp_catalog_cache_bytes();
    pe_re_heap_enter(key, now > cache ? now - cache : 1);
}
/* What each frame of the room's scripts cost (T0-5): RE-Play's own code writing the log every frame is told
 * once a room, and fails the run. Read once a tick, room by room. */
static PeCostMeter s_cost;
static int s_cost_key = -1, s_cost_rooms;
static char s_cost_churn[1024];
static void note_cost_frame(int key) {
    uint32_t counts[PE_COST_KINDS];
    pe_cost_take(counts);
    if (key != s_cost_key) {
        if (s_cost_key < 0) pe_cost_meter_init(&s_cost, NULL);
        pe_cost_meter_scene(&s_cost, NULL);
        s_cost_key = key;
    }
    const uint32_t told = pe_cost_meter_frame(&s_cost, counts);
    if (told) {
        char here[8];
        int kind = 0;
        while (!(told & 1u << kind)) kind++;
        const size_t used = strlen(s_cost_churn);
        s_cost_rooms++;
        if (used + 32 < sizeof s_cost_churn)
            snprintf(s_cost_churn + used, sizeof s_cost_churn - used, " %s (%s)", room_name(key, here, sizeof here),
                     pe_cost_default_rules[kind].name);
    }
}
/* T0-6: the room's scripts run until they yield, as RE2's do (pe_re_run_guard.h). A room where a task never
 * yielded, or ran near the guard between two yields, is told once and fails the run. */
static int s_stuck_key = -1, s_stuck_rooms;
static char s_stuck_list[1024];
/* T0-17: every zone in a room is of a kind the session handles; once per room, the rooms that have
 * others listed. */
/* T0-18: why the room scripts' skipped commands were skipped (PeReSkipForm), room by room, against the
 * game's own list (pe_re_skip.h): each form's rooms, and a failure for a form the game says can't happen */
static int s_skip_key = -1, s_skip_rooms[PE_RE_SKIP_FORMS];
static unsigned s_skip_mask;
static char s_skip_list[PE_RE_SKIP_FORMS][512];
static int s_zone_kind_key = -1, s_zone_kind_rooms;
static char s_zone_kind_list[1024];
static void note_zone_kinds(const PeReSession *s) {
    const int key = key_of(s);
    if (key == s_zone_kind_key || !s->logic) return;
    s_zone_kind_key = key;
    uint32_t nt = 0;
    int odd = -1;
    pe_imp_logic_section(s->logic, PE_IMP_LOGIC_TRIG, &nt, NULL);
    for (uint32_t i = 0; i < nt && odd < 0; i++) {
        PeImpTrigger t;
        if (!pe_imp_logic_trigger(s->logic, i, &t) && !pe_re_zone_kind_handled(t.zone.sce)) odd = t.zone.sce;
    }
    if (odd < 0) return;
    char here[8];
    const size_t used = strlen(s_zone_kind_list);
    s_zone_kind_rooms++;
    if (used + 24 < sizeof s_zone_kind_list)
        snprintf(s_zone_kind_list + used, sizeof s_zone_kind_list - used, " %s (kind %d)", room_name(key, here, sizeof here), odd);
}
static void note_skips(const PeReSession *s) {
    const int key = key_of(s);
    if (key != s_skip_key) s_skip_key = key, s_skip_mask = 0;   /* the run's counts start again with the room */
    for (unsigned f = 0; f < PE_RE_SKIP_FORMS; f++) {
        if (!s->run.skipped_by_form[f] || (s_skip_mask >> f & 1u)) continue;
        s_skip_mask |= 1u << f;
        s_skip_rooms[f]++;
        char here[8];
        const size_t used = strlen(s_skip_list[f]);
        if (used + 16 < sizeof s_skip_list[f])
            snprintf(s_skip_list[f] + used, sizeof s_skip_list[f] - used, " %s", room_name(key, here, sizeof here));
    }
}
static void note_script_frame(const PeReSession *s) {
    const int key = key_of(s);
    if (key == s_stuck_key || (!s->run.stopped && pe_re_run_margin_ok(s->run.guard.longest, 0))) return;
    char here[8];
    const size_t used = strlen(s_stuck_list);
    s_stuck_key = key, s_stuck_rooms++;
    if (used + 48 < sizeof s_stuck_list)
        snprintf(s_stuck_list + used, sizeof s_stuck_list - used, " %s (%d stuck, at 0x%X, longest %u)",
                 room_name(key, here, sizeof here), s->run.stopped, (unsigned)s->run.hung_at,
                 (unsigned)s->run.guard.longest);
}
/* A question the session holds waits for the player (MOJIDISP.C Branch_disp), so every tick of the run answers
 * one it finds, as a player would: else an event that asks while the run only waits for it to end (a fight, a
 * scene) holds its room's scripts until the run gives up. */
static void answer_held(PeReSession *s) {
    if (!(s->run.asking && s->question.asks)) return;
    const int bit = (s_answers >> (s_answered & 31)) & 1;
    pe_re_session_answer(s, bit < s->question.count ? bit : 0);
    s_answered++, s_asked = s->run.messages;
}
static void plain_tick(PeReSession *s) {
    pe_re_session_tick(s);
    answer_held(s);
    pe_re_cover_frame(s, key_of(s));
    note_heap_frame(key_of(s));
    note_cost_frame(key_of(s));
    note_script_frame(s);
    note_zone_kinds(s);
    note_skips(s);
}
static PeReChange answer_tick(PeReSession *s) {
    const PeReChange c = pe_re_session_tick(s);
    if (s->run.messages < s_asked) s_asked = 0;           /* another room: its own count */
    if (s->run.messages != s_asked) {                     /* a message (maybe a question): answer it */
        s_asked = s->run.messages;
        const int bit = (s_answers >> (s_answered & 31)) & 1;
        if (s->run.asking && s->question.asks)            /* a question the session holds: answered as a player would */
            pe_re_session_answer(s, bit < s->question.count ? bit : 0);
        else if (G->answer) G->answer(s, bit);            /* a message with no answer list: the game's own flag */
        s_answered++;
    }
    answer_held(s);                                       /* one asked again in the same frame */
    pe_re_cover_frame(s, key_of(s));                      /* what ran and what shows here */
    note_heap_frame(key_of(s));                           /* what it keeps in memory */
    note_cost_frame(key_of(s));                           /* the log written every frame */
    note_script_frame(s);                                 /* a script that never yields */
    note_zone_kinds(s);                                   /* a zone of a kind nothing handles */
    note_skips(s);                                        /* why commands were skipped */
    return c;
}

/* `frames` of the room's scripts, then on while an event plays (a cutscene), up to 100 s */
static void settle(PeReSession *s, int frames) {
    char why[200];
    for (int f = 0; f < frames || (events_running(s) && f < 6000); f++) {
        /* a scene that waits for a button (sce_trg_ck after a message): a press every half second, as a
         * player moves a message on; nothing pressed otherwise */
        s->key_trg = events_running(s) && f % 30 == 15 ? 0xFFFFFFFFu : 0;
        const PeReChange c = answer_tick(s);
        if (c == PE_RE_ZONE) handed(s);
        else if (c == PE_RE_STAY && s->moved && !getenv("PE_TEST_RE_NOSTEP")) {           /* a scene walked her: the game's every-frame check */
            s->moved = 0;                                 /* where she stands (a door that needs no button) */
            if (pe_re_session_step(s, s_store, s->x, s->z, 0, why, sizeof why) == PE_RE_ZONE) handed(s);
        }
    }
}

/* The story's flags (the game's entry names the groups): one set for the first time is progress, and
 * locked doors are tried again (a flag a script flips every frame isn't). Room, enemy and map flags
 * change on every visit, so they don't count. */
static int flags_changed(const PeReSession *s) {
    static uint8_t last[PE_RE_ROUTE_GROUPS][32];
    int changed = 0;
    for (int g = 0; g < G->nprogress_groups && g < PE_RE_ROUTE_GROUPS; g++)   /* a bit set for the first time */
        for (int b = 0; b < 32; b++) {
            const uint8_t now = s->progress.flags.bits[G->progress_groups[g]][b];
            changed |= (now & ~last[g][b]) != 0;
            last[g][b] |= now;
        }
    return changed;
}

/* The camera a player walking to (x, z) would see her from: the switch zones from the current camera
 * followed until none holds the spot; if none does at first, in through a switch zone that holds it
 * (from another camera) and on from there. The bot teleports, so the camera doesn't follow her by
 * itself (a script that checks Cut_no, like 2-1B's stone panel, would never see it). */
static int camera_for(const PeReSession *s, double x, double z) {
    const PeReScdRun *run = s->run.ran ? &s->run : NULL;   /* with the scripts' cut_be_set switches */
    int camera = s->camera;
    for (int hop = 0; hop < 8; hop++) camera = pe_re_camera_at_run(s->logic, run, camera, s->floor, x, z);
    if (camera != s->camera) return camera;
    uint32_t n = 0;
    int group = -1;
    if (pe_imp_logic_section(s->logic, PE_IMP_LOGIC_CAMZ, &n, NULL))
        for (uint32_t i = 0; i < n; i++) {
            PeImpCameraZone c;
            if (pe_imp_logic_camera_zone(s->logic, i, &c)) continue;
            const int own = c.from != group;               /* each camera's first entry is its own area */
            group = c.from;
            if (own || c.to == c.from || pe_re_camera_at_run(s->logic, run, c.from, s->floor, x, z) != c.to) continue;
            camera = c.to;
            for (int hop = 0; hop < 8; hop++) camera = pe_re_camera_at_run(s->logic, run, camera, s->floor, x, z);
            return camera;
        }
    return s->camera;
}

/* Examine a zone as a player does: standing 620 units out on one side, facing its middle (the
 * game's front check), else standing in it. What the step said. */
static PeReChange examine(PeReSession *s, const PeImpZone *zone, char *why, size_t n) {
    double cx, cz;
    PeImpZone placed;                                     /* one on a shelf: where the shelf is now */
    if (pe_re_zone_placed(&s->run, zone, &placed)) return PE_RE_STAY;
    zone = &placed;
    zone_centre(zone, &cx, &cz);
    if (!(zone->floor & 0x80)) s->floor = zone->floor;      /* on its floor (the stairs walked), as Go to that door does */
    PeReChange c = PE_RE_STAY;
    int events_seen = s->events;
    const int is_event = pe_re_zone_kind(&s->run, zone->id, zone->sce, NULL) == PE_RE_ZONE_EVENT;
    unsigned sat = zone->sat;                             /* its check bits as the scripts left them (aot_reset) */
    for (int i = s->run.nreset - 1; i >= 0; i--)
        if (s->run.reset[i].id == zone->id) { sat = s->run.reset[i].sat; break; }
    if (getenv("PE_TEST_RE_SAT")) printf("    examine zone %u: sat %02x as left %02x, kind %d\n", (unsigned)zone->id, (unsigned)zone->sat, sat,
                                         pe_re_zone_kind(&s->run, zone->id, zone->sce, NULL));
    int sides[4] = {0, 1, 2, 3};                          /* the sides nearest her first, as a player walks up to it */
    for (int i = 1; i < 4; i++)                           /* (4-0E's scene walks her only from the south) */
        for (int j = i; j > 0; j--) {
            double ax, az, bx, bz;
            pe_re_front(cx, cz, sides[j] * 1024 + 2048, &ax, &az);
            pe_re_front(cx, cz, sides[j - 1] * 1024 + 2048, &bx, &bz);
            if (hypot(ax - s->x, az - s->z) >= hypot(bx - s->x, bz - s->z)) break;
            const int t = sides[j]; sides[j] = sides[j - 1], sides[j - 1] = t;
        }
    for (int k = 0; k < 5; k++) {
        double x = cx, z = cz;
        int facing = 0;
        if (k < 4) {                                      /* stand back, facing it (the stage's yaw) */
            facing = sides[k] * 1024;
            pe_re_front(cx, cz, facing + 2048, &x, &z);
        }
        s->facing = facing;
        s->said[0] = 0;
        if (!(s->run.ran && s->run.camera_lock)) s->camera = camera_for(s, x, z);   /* walked there: its camera */
        if (answer_tick(s) == PE_RE_ROOM) return PE_RE_ROOM;   /* a script took her through a door */
        int busy[PE_RE_TASKS];                            /* the events already going (a room's loops) */
        for (int t = 0; t < PE_RE_TASKS; t++) busy[t] = s->run.task[t].status != 0;
        /* a player zone with no button: walking into it; else a press (it may be another record of this id that's live) */
        c = pe_re_session_step(s, s_store, x, z, !((sat & PE_RE_SAT_PLAYER) && !(sat & PE_RE_SAT_MANUAL)), why, n);
        if (c == PE_RE_ZONE) handed(s);
        if (c == PE_RE_ROOM || c == PE_RE_ZONE || (c == PE_RE_SAID && s->said[0])) return c;
        if (is_event && s->events != events_seen) {            /* its event started: once, as one press (a switch toggles) */
            uint8_t before[3][32];                        /* unless it ends at once, changing nothing: the wrong spot */
            memcpy(before[0], s->progress.flags.bits[3], 32), memcpy(before[1], s->progress.flags.bits[4], 32);
            memcpy(before[2], s->progress.flags.bits[5], 32);
            const int messages = s->run.messages, from = key_of(s), held = s->progress.held;
            if (answer_tick(s) == PE_RE_ROOM || key_of(s) != from) return PE_RE_ROOM;
            int going = 0;
            for (int t = 2; t < PE_RE_TASKS; t++) going |= s->run.task[t].status && !busy[t];
            if (getenv("PE_TEST_RE_SPOT"))
                printf("    spot %d (camera %d, locked %d, at %.0f %.0f): going %d messages %d held %d f3 %d f4 %d f5 %d\n", k, s->camera, s->run.camera_lock, x, z, going, s->run.messages != messages,
                       s->progress.held != held, memcmp(before[0], s->progress.flags.bits[3], 32) != 0,
                       memcmp(before[1], s->progress.flags.bits[4], 32) != 0, memcmp(before[2], s->progress.flags.bits[5], 4) != 0);
            if (going || s->run.messages != messages || s->progress.held != held ||
                memcmp(before[0], s->progress.flags.bits[3], 32) || memcmp(before[1], s->progress.flags.bits[4], 32) ||
                memcmp(before[2], s->progress.flags.bits[5], 4))   /* Room_flg[0]: Room_flg[1] clears each frame */
                return c;
            events_seen = s->events;
        }
    }
    return c;
}

static const char *room_name(int key, char *out, size_t n);
static const char *room_name(int key, char *out, size_t n) {
    snprintf(out, n, "%x-%02X", (unsigned)(key >> 8) + 1, (unsigned)(key & 0xFF));
    return out;
}

/* Check the live action zone again, even when the room is already known to the planner. */
static int open_fixture(PeReSession *s, unsigned kind) {
    uint32_t count = 0;
    char why[200];
    pe_imp_logic_section(s->logic, PE_IMP_LOGIC_TRIG, &count, NULL);
    for (uint32_t i = 0; i < count; i++) {
        PeImpTrigger trigger;
        if (pe_imp_logic_trigger(s->logic, i, &trigger) || !pe_re_scd_live(&s->run, trigger.at) ||
            pe_re_zone_kind(&s->run, trigger.zone.id, trigger.zone.sce, NULL) != (int)kind) continue;
        if (examine(s, &trigger.zone, why, sizeof why) == PE_RE_ZONE && s->zone.sce == kind) return 1;
    }
    return 0;
}

static int visit_box(PeReSession *s) {
    if (!open_fixture(s, PE_RE_ZONE_ITEMBOX)) return 0;
    PeReProgress *p = &s->progress;
    const int slot = s_box_item > 0 ? boxed_item(p, (unsigned)s_box_item) : -1;
    if (s_box_item > 0 && slot < 0) return 0;
    if (s_box_item == 0 || p->held >= pe_re_pocket_capacity(p)) {
        int pick = -1;
        for (int i = 0; i < p->held; i++) {
            if (G->save_item && p->pocket[i].item == G->save_item && !s_saves) continue;
            if (pick < 0 || s_needed[p->pocket[i].item & 0xff] < s_needed[p->pocket[pick].item & 0xff]) pick = i;
        }
        if (pe_re_box_put(p, pick)) return 0;
    }
    if (s_box_item > 0 && pe_re_box_take(p, slot)) return 0;
    char room[8];
    fprintf(s_log, "  %s: used an item box%s\n", room_name(key_of(s), room, sizeof room),
            s_box_item > 0 ? " to retrieve a needed item" : " to make pocket space");
    s_box_visits++;
    s_box_return = s_box_origin;
    s_room[s_box_return].searched_at = 0;
    for (int i = 0; s_box_item > 0 && i < DOORS; i++)
        if (s_room[s_box_return].door_key[i] == s_box_item) s_room[s_box_return].door_tried_at[i] = 0;
    s_box_item = -1;
    return 1;
}

static int needs_save(const PeReSession *s) {
    return !no_saves(s) && (!s_saves || (s->progress.boxed && !s_saved_box));
}

static void save_at_typewriter(PeReSession *s) {
    if (!needs_save(s) || (G->save_item && !pe_re_has(&s->progress, (uint16_t)G->save_item)) ||
        !open_fixture(s, PE_RE_ZONE_SAVE)) return;
    uint8_t bytes[PE_RE_SAVE_SIZE];
    PeReSaved saved;
    PeReSession reloaded;
    char why[200], room[8];
    if (G->save_item) CHECK(!pe_re_lose(&s->progress, (uint16_t)G->save_item, 1));
    pe_re_save_encode(s, 1, bytes);
    if (pe_re_save_decode(bytes, &saved) || pe_re_session_resume(&reloaded, s_store, &saved, why, sizeof why)) {
        CHECK(0 && "typewriter save could not be resumed");
        return;
    }
    CHECK(key_of(s) == key_of(&reloaded));
    CHECK(s->progress.held == reloaded.progress.held && !memcmp(s->progress.pocket, reloaded.progress.pocket,
          sizeof *s->progress.pocket * (size_t)s->progress.held));
    CHECK(s->progress.boxed == reloaded.progress.boxed && !memcmp(s->progress.box, reloaded.progress.box,
          sizeof *s->progress.box * (size_t)s->progress.boxed));
    CHECK(!memcmp(s->progress.unlocked, reloaded.progress.unlocked, sizeof s->progress.unlocked));
    const unsigned banks[] = {PE_RE_FG_ENEMY, PE_RE_FG_ENEMY + 1, PE_RE_FG_KEY};
    for (size_t i = 0; i < sizeof banks / sizeof *banks; i++)
        CHECK(!memcmp(s->progress.flags.bits[banks[i]], reloaded.progress.flags.bits[banks[i]],
              sizeof s->progress.flags.bits[banks[i]]));
    pe_re_session_end(&reloaded);
    fprintf(s_log, "  %s: verified a typewriter save (%d items in the box)\n",
            room_name(key_of(s), room, sizeof room), s->progress.boxed);
    s_saves++;
    s_saved_box |= s->progress.boxed > 0;
}

/* In the room: everything in reach picked up, and held items used where the room takes them. */
/* Examining zone `zone` in room `from` took her to `to`: remember it (the planner can use it) */
static void note_event(int from, int zone, int to, FILE *log) {
    Room *r = &s_room[from];
    char a[8], b[8];
    int k = 0;
    while (k < r->nevent && r->event_zone[k] != zone) k++;
    if (k == r->nevent && r->nevent < EVENTS) r->nevent++;
    if (k < EVENTS) r->event_zone[k] = zone, r->event_to[k] = to;
    if (!s_room[to].seen) {
        s_room[to].seen = 1, s_room[to].parent = from, s_room[to].parent_door = -1, s_room[to].order = ++s_order;
        fprintf(log, "%s -> %s (zone %d)\n", room_name(from, a, sizeof a), room_name(to, b, sizeof b), zone);
    }
}

/* Examine zone `zone` of the room she's in again (a way found by search): 1 when she's elsewhere after */
static int take_event(PeReSession *s, int zone) {
    const int from = key_of(s);
    uint32_t n = 0;
    char why[200];
    pe_imp_logic_section(s->logic, PE_IMP_LOGIC_TRIG, &n, NULL);
    for (uint32_t i = 0; i < n; i++) {
        PeImpTrigger t;
        if (pe_imp_logic_trigger(s->logic, i, &t) || (int)t.zone.id != zone || !pe_re_scd_live(&s->run, t.at)) continue;
        examine(s, &t.zone, why, sizeof why);
        settle(s, 300);
        if (key_of(s) != from) { settle(s, SETTLE); return 1; }
    }
    return 0;
}

/* A zone of room `r` already known to take her elsewhere: the planner's, not search's */
static int known_way(const Room *r, unsigned zone) {
    for (int k = 0; k < r->nevent; k++) if (r->event_zone[k] == (int)zone) return 1;
    return 0;
}

/* A room puzzle of single questions (the library's shelves: each asks which way to move it, and the
 * stone shows only for one arrangement): random answers at random zones of `zones` until a story flag
 * this room hasn't shown before turns on. A test-bot step, like the answer patterns: a player reasons it
 * out. Bounded (a few walks a room, 400 moves each) and repeatable (a fixed seed). */
static void puzzle_walk(PeReSession *s, const uint8_t *zones, int nz, FILE *log) {
    static uint8_t seen[ROOMS][2][32];                    /* story bits this room has shown */
    static int walks[ROOMS];
    const int from = key_of(s);
    char why[200], here[8];
    if (walks[from] >= 4) return;
    walks[from]++;
    room_name(from, here, sizeof here);
    for (int g = 0; g < 2; g++)
        for (int b = 0; b < 32; b++) seen[from][g][b] |= s->progress.flags.bits[3 + g][b];
    uint32_t rng = 0x2545F491u ^ (uint32_t)from * 2654435761u, n = 0;
    pe_imp_logic_section(s->logic, PE_IMP_LOGIC_TRIG, &n, NULL);
    for (int step = 0; step < 400; step++) {
        rng = rng * 1664525u + 1013904223u;
        const unsigned zone = zones[(rng >> 8) % (uint32_t)nz], answer = rng >> 31;
        for (uint32_t i = 0; i < n; i++) {
            PeImpTrigger t;
            if (pe_imp_logic_trigger(s->logic, i, &t) || t.zone.id != zone || !pe_re_scd_live(&s->run, t.at)) continue;
            set_answers(answer);
            examine(s, &t.zone, why, sizeof why);
            settle(s, 300);
            set_answers(0);
            break;
        }
        if (key_of(s) != from) return;
        int news = 0;
        for (int g = 0; g < 2; g++)
            for (int b = 0; b < 32; b++) {
                news |= s->progress.flags.bits[3 + g][b] & ~seen[from][g][b];
                seen[from][g][b] |= s->progress.flags.bits[3 + g][b];
            }
        if (news) {
            fprintf(log, "  %s: its puzzle moved on after %d answers\n", here, step + 1);
            s_progress++;
            return;
        }
    }
    fprintf(log, "  %s: its puzzle didn't give in 400 answers\n", here);
}

static void search(PeReSession *s, FILE *log) {
    Room *r = &s_room[key_of(s)];
    char why[200], name[48], here[8];
    if (r->searched_at == s_progress) return;
    r->searched_at = s_progress;
    r->unfinished = r->item_box = 0;
    room_name(key_of(s), here, sizeof here);
    for (int pass = 0, took = 1; took && pass < 8; pass++) {
        uint32_t n = 0;
        took = 0;
        pe_imp_logic_section(s->logic, PE_IMP_LOGIC_PICK, &n, NULL);
        for (uint32_t i = 0; i < n; i++) {
            PeImpPickup pk;
            if (pe_imp_logic_pickup(s->logic, i, &pk) || !pe_re_scd_live(&s->run, pk.at) ||
                pe_re_pickup_gone(s->logic, &s->run, &s->progress, &pk))
                continue;
            /* Route exploration spends its slots on progression items and a ribbon for the save. */
            const int ribbon = G->save_item && pk.item == G->save_item;
            if (!ribbon && G->leads_on && !G->leads_on(pk.item)) continue;
            if (ribbon && (!needs_save(s) || pe_re_has(&s->progress, (uint16_t)G->save_item))) continue;
            {   /* a placeholder (no area): its script hands it over (aot_on), nobody stands there */
                int minx = pk.zone.x[0], maxx = minx, minz = pk.zone.z[0], maxz = minz;
                for (int c = 1; c < 4; c++) {
                    if (pk.zone.x[c] < minx) minx = pk.zone.x[c];
                    if (pk.zone.x[c] > maxx) maxx = pk.zone.x[c];
                    if (pk.zone.z[c] < minz) minz = pk.zone.z[c];
                    if (pk.zone.z[c] > maxz) maxz = pk.zone.z[c];
                }
                if (maxx - minx <= 1 || maxz - minz <= 1) continue;
            }
            const PeReChange got = examine(s, &pk.zone, why, sizeof why);
            if (getenv("PE_TEST_RE_PICKS"))
                printf("    pickup %u (item %02x) in %s: %d, %s\n", (unsigned)i, (unsigned)pk.item, here, (int)got, s->said[0] ? s->said : why);
            if (got == PE_RE_SAID && !strncmp(s->said, "Picked up", 9)) {
                fprintf(log, "  %s: %s (item 0x%02X x%u, flag %u)\n", here, s->said, (unsigned)pk.item,
                        (unsigned)pk.count, (unsigned)pk.flag);
                took = 1, s_progress++;
            } else if (!strncmp(s->said, "No room", 7)) request_box(s, 0);
        }
    }
    /* two halves held (pocket or box): put together, as a player does on the status screen */
    for (int i = 0; i < s->progress.held + s->progress.boxed; i++)
        for (int j = 0; j < s->progress.held + s->progress.boxed; j++) {
            const uint16_t a = i < s->progress.held ? s->progress.pocket[i].item : s->progress.box[i - s->progress.held].item;
            const uint16_t b = j < s->progress.held ? s->progress.pocket[j].item : s->progress.box[j - s->progress.held].item;
            if (a == b || !pe_re_combined(s, a, b)) continue;
            if (!pe_re_has(&s->progress, a)) { request_box_item(s, a); continue; }
            if (!pe_re_has(&s->progress, b)) { request_box_item(s, b); continue; }
            if (pe_re_session_combine(s, a, b)) {
                fprintf(log, "  %s: %s\n", here, s->said);
                s_progress++;
                i = j = 99;                               /* the lists moved: once a search */
            }
        }
    /* item spots: a walk-up flag zone arms an item (Use_flg); held, it's used */
    uint32_t n = 0;
    pe_imp_logic_section(s->logic, PE_IMP_LOGIC_TRIG, &n, NULL);
    for (uint32_t i = 0; i < n; i++) {
        PeImpTrigger t;
        if (pe_imp_logic_trigger(s->logic, i, &t) || !pe_re_scd_live(&s->run, t.at)) continue;
        const int kind = pe_re_zone_kind(&s->run, t.zone.id, t.zone.sce, t.data);
        if (kind == PE_RE_ZONE_SAVE) r->typewriter = 1;
        if (kind == PE_RE_ZONE_ITEMBOX) r->item_box = 1;
        if (kind != PE_RE_ZONE_FLAG || (t.data[0] | t.data[1] << 8) != PE_RE_FG_USE || !t.data[4]) continue;
        const uint16_t item = (uint16_t)(t.data[2] | t.data[3] << 8);
        s_needed[item & 0xFF] = 1;
        if (!pe_re_has(&s->progress, item)) { request_box_item(s, item); continue; }
        if (s_tried_use[item & 0xFF] == s_progress) continue;
        double cx, cz, x, z;
        zone_centre(&t.zone, &cx, &cz);
        if (!(t.zone.floor & 0x80)) s->floor = t.zone.floor;  /* on its floor */
        for (int k = 0; k < 4; k++) {
            s->facing = k * 1024;
            pe_re_front(cx, cz, s->facing + 2048, &x, &z);
            plain_tick(s);
            pe_re_session_step(s, s_store, x, z, 0, why, sizeof why);
            if (pe_re_flag(&s->progress.flags, PE_RE_FG_USE, item)) break;
        }
        pe_re_item_name(s->items, item, name, sizeof name);
        if (pe_re_session_use(s, item) == PE_RE_STAY) {
            settle(s, 300);
            fprintf(log, "  %s: used the %s%s\n", here, name, pe_re_has(&s->progress, item) ? " (still held)" : "");
            if (getenv("PE_TEST_RE_VERBOSE"))
                for (int k = 0; k < PE_RE_TASKS; k++)
                    if (s->run.task[k].status) printf("    task %d: proc %d at %u\n", k, s->run.task[k].proc, (unsigned)s->run.task[k].pc);
            if (pe_re_has(&s->progress, item)) s_tried_use[item & 0xFF] = s_progress;   /* not again until something changes */
            else s_progress++;
        }
    }
    if (s->progress.held >= pe_re_pocket_capacity(&s->progress)) request_box(s, 0);   /* a scene may hand her something */
    if (r->typewriter) save_at_typewriter(s);
    /* walk-on events: step into the middle of each (the game checks underfoot every frame) */
    for (uint32_t i = 0; i < n; i++) {
        PeImpTrigger t;
        if (pe_imp_logic_trigger(s->logic, i, &t) || !pe_re_scd_live(&s->run, t.at) || (t.zone.sat & PE_RE_SAT_MANUAL) ||
            !(t.zone.sat & PE_RE_SAT_UNDER))
            continue;
        if (pe_re_zone_kind(&s->run, t.zone.id, t.zone.sce, t.data) != PE_RE_ZONE_EVENT || known_way(r, t.zone.id)) continue;
        const int events = s->events, from = key_of(s);
        double cx, cz;
        zone_centre(&t.zone, &cx, &cz);
        if (!(t.zone.floor & 0x80)) s->floor = t.zone.floor;
        plain_tick(s);
        const PeReChange c = pe_re_session_step(s, s_store, cx, cz, 0, why, sizeof why);
        settle(s, 300);
        if (s->events != events) fprintf(log, "  %s: walked onto zone %u, its event played\n", here, (unsigned)t.zone.id);
        else if (getenv("PE_TEST_RE_VERBOSE"))
            printf("    walked onto %s zone %u at %.0f %.0f (floor %d): step %d, %s\n", here, (unsigned)t.zone.id, cx, cz, s->floor,
                   (int)c, s->said[0] ? s->said : why);
        if (key_of(s) != from) { note_event(from, (int)t.zone.id, key_of(s), log); r->searched_at = 0, r->unfinished = 1; return; }
    }
    /* a zone only an object sets off (a statue pushed onto it): run its event as the push would. A test-bot
     * step, like winning fights: pushing objects isn't built (in game either). Once per zone per room. */
    for (uint32_t i = 0; i < n; i++) {
        PeImpTrigger t;
        static uint32_t pushed[256];
        static int npushed;
        if (pe_imp_logic_trigger(s->logic, i, &t) || !pe_re_scd_live(&s->run, t.at) || (t.zone.sat & PE_RE_SAT_PLAYER) ||
            !(t.zone.sat & 0x04) || pe_re_zone_kind(&s->run, t.zone.id, t.zone.sce, t.data) != PE_RE_ZONE_EVENT)
            continue;
        const uint32_t key = (uint32_t)key_of(s) << 8 | t.zone.id;
        int k = 0;
        while (k < npushed && pushed[k] != key) k++;
        if (k < npushed || npushed >= 256) continue;
        pushed[npushed++] = key;
        for (int w = 18; w < 50; w++) s->run.works[w][PE_RE_MEMBER_AT_SCE_NO] = (int16_t)t.zone.id;   /* "it's on the zone" */
        pe_re_scd_exec(s->logic, &s->run, (unsigned)t.data[0] | (unsigned)t.data[1] << 8, t.data[3]);
        plain_tick(s);
        for (int w = 18; w < 50; w++) s->run.works[w][PE_RE_MEMBER_AT_SCE_NO] = 255;    /* cleared, as every frame */
        settle(s, 300);
        fprintf(log, "  %s: pushed something onto zone %u (its event played)\n", here, (unsigned)t.zone.id);
        s_progress++;
    }
    /* everything a player can examine: events, messages, computers */
    int npuzzle = 0, moved = 0;
    uint8_t puzzle[16];                                   /* zones that ask one thing; `moved`: one moved something (a shelf) */
    for (uint32_t i = 0; i < n; i++) {
        PeImpTrigger t;
        if (pe_imp_logic_trigger(s->logic, i, &t) || !pe_re_scd_live(&s->run, t.at) || !(t.zone.sat & PE_RE_SAT_MANUAL))
            continue;
        const int kind = pe_re_zone_kind(&s->run, t.zone.id, t.zone.sce, t.data);
        if ((kind != PE_RE_ZONE_EVENT && kind != PE_RE_ZONE_MESSAGE && kind != PE_RE_ZONE_WINDOWS) || known_way(r, t.zone.id))
            continue;
        const int events = s->events, from = key_of(s);
        uint8_t story[2][32];
        memcpy(story[0], s->progress.flags.bits[3], 32), memcpy(story[1], s->progress.flags.bits[4], 32);
        const int asked = s->run.messages;
        uint8_t room_flags[32];
        memcpy(room_flags, s->progress.flags.bits[5], 32);
        set_answers(0);
        examine(s, &t.zone, why, sizeof why);
        settle(s, 300);
        if (s->events != events) fprintf(log, "  %s: examined zone %u, its event played\n", here, (unsigned)t.zone.id);
        const int questions = s->run.messages - asked;
        if (getenv("PE_TEST_RE_VERBOSE"))
            printf("    examined %s zone %u: %d messages, room flags %s, at %.0f %.0f facing %d\n", here, (unsigned)t.zone.id,
                   questions, memcmp(room_flags, s->progress.flags.bits[5], 32) ? "changed" : "same", s->x, s->z, s->facing);
        if (questions >= 1 && questions < 3 && key_of(s) == from && npuzzle < 16) {
            puzzle[npuzzle++] = t.zone.id;
            moved |= memcmp(room_flags, s->progress.flags.bits[5], 32) != 0;
        }
        for (unsigned pattern = 1; questions >= 3 && key_of(s) == from && pattern < (1u << (questions < 6 ? questions : 6)); pattern++) {
            int news = 0;                                 /* a puzzle (a panel of switches): other answers, until a story flag turns on */
            for (int b = 0; b < 32; b++)
                news |= (s->progress.flags.bits[3][b] & ~story[0][b]) | (s->progress.flags.bits[4][b] & ~story[1][b]);
            if (news) {
                if (pattern > 1) fprintf(log, "  %s: zone %u solved with answers %x (1 = no)\n", here, (unsigned)t.zone.id, pattern - 1);
                break;
            }
            set_answers(pattern);
            examine(s, &t.zone, why, sizeof why);
            settle(s, 300);
        }
        set_answers(0);
        if (key_of(s) != from) {                          /* it took her somewhere: a way there, like a door */
            note_event(from, (int)t.zone.id, key_of(s), log);
            r->searched_at = 0, r->unfinished = 1;        /* the rest next time she's here */
            return;                                       /* this room's zones aren't the ones loaded now */
        }
    }
    if (npuzzle >= 2 && moved) puzzle_walk(s, puzzle, npuzzle, log);
    /* doors back into this room that a script made a scene (aot_reset to an event): 2-1B's becomes
     * Sherry's scene. The planner never takes a door to the room she's in, so it's tried here. */
    uint32_t nd = 0;
    pe_imp_logic_section(s->logic, PE_IMP_LOGIC_DOOR, &nd, NULL);
    for (uint32_t i = 0; i < nd && i < DOORS; i++) {
        PeImpDoor d;
        if (pe_imp_logic_door(s->logic, i, &d) || !pe_re_scd_live(&s->run, d.at) || r->door_state[i] != DOOR_OPENS || r->door_to[i] != key_of(s) ||
            pe_re_zone_kind(&s->run, d.zone.id, d.zone.sce, NULL) != PE_RE_ZONE_EVENT)
            continue;
        const int events = s->events, from = key_of(s);
        examine(s, &d.zone, why, sizeof why);
        settle(s, 300);
        if (s->events != events) fprintf(log, "  %s: door %u is a scene now: it played\n", here, (unsigned)i);
        if (key_of(s) != from) { r->door_to[i] = key_of(s), r->searched_at = 0, r->unfinished = 1; return; }
    }
}

/* Through door `i` of the room she's in: 1 when she came out in another room. */
static int take(PeReSession *s, int i, FILE *log) {
    const int from = key_of(s);
    Room *r = &s_room[from];
    PeImpDoor d;
    char why[200] = "", a[8], b[8];
    if (pe_imp_logic_door(s->logic, (uint32_t)i, &d)) return 0;
    r->door_tried_at[i] = s_progress;
    r->door_zone[i] = d.zone.id;
    r->door_key[i] = d.lock_type && d.lock_type < 254 ? d.lock_type : 0;
    if (r->door_state[i] != DOOR_OPENS) r->door_to[i] = (int)((d.stage == PE_RE_STAGE_HERE ? s->stage : d.stage) << 8 | d.room);
    const int kind = pe_re_zone_kind(&s->run, d.zone.id, d.zone.sce, NULL);
    if (pe_re_scd_live(&s->run, d.at) && (kind == PE_RE_ZONE_EVENT || kind == PE_RE_ZONE_MESSAGE)) {
        examine(s, &d.zone, why, sizeof why);             /* a door its script made a scene (aot_reset) */
        settle(s, 300);
        if (key_of(s) != from) {                          /* a way on, like a door: take() finds it again */
            r->door_state[i] = DOOR_OPENS, r->door_to[i] = key_of(s);
            if (!s_room[key_of(s)].seen) {
                s_room[key_of(s)].seen = 1, s_room[key_of(s)].parent = from, s_room[key_of(s)].parent_door = i;
                s_room[key_of(s)].order = ++s_order;
                fprintf(log, "%s -> %s (door %d, a scene)\n", room_name(from, a, sizeof a), room_name(key_of(s), b, sizeof b), i);
            }
            settle(s, SETTLE);
            return 1;
        }
    }
    if (!pe_re_scd_live(&s->run, d.at) || kind != d.zone.sce) {
        r->door_state[i] = DOOR_NOT_SET;                  /* the scripts haven't put it there (yet) */
        return 0;
    }
    PeReChange c = examine(s, &d.zone, why, sizeof why);
    if (key_of(s) != from) c = PE_RE_ROOM;                /* she's somewhere else, whatever the step said */
    if (c != PE_RE_ROOM && d.lock_type && d.lock_type < 254) {     /* a key: remember it, fetch it from the box */
        s_needed[d.lock_type] = 1;
        if (!pe_re_has(&s->progress, d.lock_type)) request_box_item(s, d.lock_type);
    }
    if (c != PE_RE_ROOM) settle(s, 30);                   /* a scene the door started may take her out */
    if (key_of(s) != from) c = PE_RE_ROOM;
    if (getenv("PE_TEST_RE_VERBOSE"))
        printf("    try %s door %d (progress %d): %s\n", room_name(from, a, sizeof a), i, s_progress,
               c == PE_RE_ROOM ? "through" : s->said);
    if (c != PE_RE_ROOM) {
        r->door_state[i] = DOOR_LOCKED;
        snprintf(r->door_said[i], sizeof r->door_said[i], "%s (lock %u/%u, zone sat %02x floor %u, she's on %d)",
                 s->said[0] ? s->said : why[0] ? why : "nothing happened", (unsigned)d.lock_id, (unsigned)d.lock_type,
                 (unsigned)d.zone.sat, (unsigned)d.zone.floor, s->floor);
        return 0;
    }
    r->door_state[i] = DOOR_OPENS;
    if (key_of(s) != (int)((d.stage == PE_RE_STAGE_HERE ? (unsigned)(from >> 8) : d.stage) << 8 | d.room)) r->door_variable[i] = 1;
    r->door_to[i] = key_of(s);
    Room *to = &s_room[key_of(s)];
    if (!to->seen) {
        to->seen = 1, to->parent = from, to->parent_door = i, to->order = ++s_order;
        fprintf(log, "%s -> %s (door %d)%s%s\n", room_name(from, a, sizeof a), room_name(key_of(s), b, sizeof b), i,
                s->said[0] ? ": " : "", s->said);
    }
    settle(s, SETTLE);
    return 1;
}

/* A locked door whose key she now has (pocket or box): go back to it before anything new, since the
 * way on may be one way. */
static int key_door(const PeReSession *s, const Room *r, int i) {
    const int key = r->door_key[i];
    if (!key || r->door_state[i] != DOOR_LOCKED || r->door_tried_at[i] >= s_progress) return 0;
    if (pe_re_has(&s->progress, (uint16_t)key)) return 1;
    return boxed_item(&s->progress, (unsigned)key) >= 0;
}

/* First step toward the nearest usable box, an interrupted room, or a door worth trying. */
enum { PLAN_EXPLORATION = -1, PLAN_ITEM_BOX = -2 };
static int plan(const PeReSession *s, int from, int target, int *first_door, int *goal) {
    static int prev[ROOMS], prev_door[ROOMS], queue[ROOMS];
    static unsigned char seen[ROOMS];
    for (int keys = target == PLAN_EXPLORATION; keys >= 0; keys--) {
    int head = 0, tail = 0;
    memset(seen, 0, sizeof seen);
    queue[tail++] = from, seen[from] = 1, prev[from] = -1;
    while (head < tail) {
        const int k = queue[head++];
        const Room *r = &s_room[k];
        int stops = target == PLAN_ITEM_BOX ? r->item_box : k == target;
        for (int i = 0; target == PLAN_EXPLORATION && !stops && i < DOORS; i++)
            if (keys ? key_door(s, r, i)
                     : ((r->unfinished || r->fight) && k != from) ? 1
                     : r->door_state[i] == DOOR_UNTRIED ? r->searched_at > 0
                                                       : r->door_state[i] != DOOR_OPENS && r->door_tried_at[i] < s_progress)
                stops = 1;
        if (stops) {
            *goal = k, *first_door = -1;
            if (k != from) {                              /* back to the first door out of `from` */
                int at = k;
                while (prev[at] != from) at = prev[at];
                *first_door = prev_door[at];
            }
            return 1;
        }
        for (int i = 0; i < DOORS + r->nevent; i++) {         /* doors that open, then zones that took her */
            const int to = i < DOORS ? (r->door_state[i] == DOOR_OPENS ? r->door_to[i] : -1) : r->event_to[i - DOORS];
            if (to >= 0 && !seen[to] && tail < ROOMS) seen[to] = 1, prev[to] = k, prev_door[to] = i, queue[tail++] = to;
        }
    }
    }
    return 0;
}

/* A scene waiting for her to walk somewhere: a running task on the player near a check of where she
 * stands (the game's entry reads it from the script). Put her where the check holds, as a player
 * walking there would, and let the scene go on. 1 if it moved her. (A test-bot step: it reads the bytes
 * around the task, so it may misread; it only runs when the route is stuck.) */
static int walk_where_waited(PeReSession *s, FILE *log) {
    uint32_t size = 0;
    const uint8_t *rdt = pe_imp_logic_section(s->logic, PE_IMP_LOGIC_RDT0, NULL, &size);
    char a[8];
    static int walks[ROOMS];                              /* a few a room: a scene whose wait she can't meet */
    if (!rdt || !G->waits_for_player || walks[key_of(s)] >= 8) return 0;   /* (two checks that undo each other) isn't walked forever */
    for (int k = 2; k < PE_RE_TASKS; k++) {
        const PeReScdTask *t = &s->run.task[k];
        if (!t->status || t->work != 0) continue;
        for (uint32_t at = t->pc > 96 ? t->pc - 96 : 0; at < size && at < t->pc + 32; at++) {
            int axis = 0, want = 0;
            if (!G->waits_for_player(rdt + at, size - at, s->x, s->z, &axis, &want)) continue;   /* none, or already holds */
            if (axis == 0) s->x = want; else s->z = want;
            walks[key_of(s)]++;
            fprintf(log, "  %s: walked to %s %d, where a scene waits for her\n", room_name(key_of(s), a, sizeof a),
                    axis == 0 ? "x" : "z", want);
            char why[200];
            pe_re_session_step(s, s_store, s->x, s->z, 0, why, sizeof why);
            settle(s, 300);
            return 1;
        }
    }
    return 0;
}

/* Walk through each of the room's camera views, as a player crossing it would: a scene may wait for a
 * view (3-09's G entrance starts on camera 1 in Claire A). Once a room; 1 when that started something. */
static int tour_cameras(PeReSession *s, FILE *log) {
    static int toured[ROOMS];
    uint32_t n = 0;
    char a[8], why[200];
    if (toured[key_of(s)]++ || !pe_imp_logic_section(s->logic, PE_IMP_LOGIC_CAMZ, &n, NULL)) return 0;
    const int from = key_of(s);
    for (uint32_t i = 0; i < n; i++) {
        PeImpCameraZone c;
        if (pe_imp_logic_camera_zone(s->logic, i, &c) || c.to == c.from) continue;
        if (s->run.ran && s->run.camera_lock) break;          /* the scripts hold the view */
        uint8_t before[2][32];
        int tasks = 0;
        memcpy(before[0], s->progress.flags.bits[3], 32), memcpy(before[1], s->progress.flags.bits[4], 32);
        for (int t = 2; t < PE_RE_TASKS; t++) tasks += s->run.task[t].status != 0;
        const double x = (c.x[0] + c.x[1] + c.x[2] + c.x[3]) / 4.0, z = (c.z[0] + c.z[1] + c.z[2] + c.z[3]) / 4.0;
        s->x = x, s->z = z;
        if (pe_re_session_step(s, s_store, x, z, 0, why, sizeof why) == PE_RE_ZONE) handed(s);
        settle(s, 60);
        if (key_of(s) != from) return 1;
        int now = 0;
        for (int t = 2; t < PE_RE_TASKS; t++) now += s->run.task[t].status != 0;
        if (now > tasks || memcmp(before[0], s->progress.flags.bits[3], 32) || memcmp(before[1], s->progress.flags.bits[4], 32)) {
            fprintf(log, "  %s: walked into camera %u's view, a scene went on\n", room_name(key_of(s), a, sizeof a), (unsigned)s->camera);
            return 1;
        }
    }
    return 0;
}

static int door_count(const PeReSession *s) {
    uint32_t n = 0;
    pe_imp_logic_section(s->logic, PE_IMP_LOGIC_DOOR, &n, NULL);
    return n > DOORS ? DOORS : (int)n;
}

/* The enemies standing in the room she's in: she beats them, as the game's battles would (a boss the
 * way on waits for). How many. */
static uint16_t s_beaten[ROOMS];                 /* enemy slots beaten in each room once (they may stand again) */
static int foes_here(PeReSession *s, int beat) {
    PeReEnemyPlacement foes[32];
    const int nfoes = pe_re_session_enemies(s, foes, 32);
    int n = 0;
    for (int k = 0; k < nfoes; k++) {                     /* each once (a boss has no killed flag) */
        if (foes[k].slot >= 16 || foes[k].kind >= 0x40 || s->run.em_dead[foes[k].slot]) continue;
        if (pe_re2_scene_only_enemy(&foes[k])) continue;
        if (!beat) { n += !(s_beaten[key_of(s)] >> foes[k].slot & 1); continue; }   /* not fought here yet */
        if (!pe_re_session_beaten(s, foes[k].slot, foes[k].killed_flag)) n++, s_beaten[key_of(s)] |= (uint16_t)(1u << foes[k].slot);
    }
    return n;
}

static void fight_here(PeReSession *s, FILE *log) {
    char a[8];
    const int beaten = foes_here(s, 1);
    s_room[key_of(s)].fight = 0, s_room[key_of(s)].foes = 0;
    if (!beaten) return;
    fprintf(log, "  %s: fought and beat %d enemies\n", room_name(key_of(s), a, sizeof a), beaten);
    settle(s, 300);
    s_progress++;
}

/* PE_TEST_RE_STORY=<pack.txt>: played with a story pack (docs/RE_STORY_PACKS.md). Its trace must be the same as
 * without: a pack in step 1 changes words, never what happens. */
static int s_retold, s_own_words;
static int retell(const PeReSession *s, uint32_t index, char *out, size_t n) {
    const int own = pe_re_story_text(s, index, out, n);
    if (own) s_own_words++;
    else s_retold++;
    return own;
}
static void story_problem(void *user, const char *file, int line, const char *what) {
    (void)user;
    printf("%s line %d: %s\n", file, line, what);
}

/* The whole run through one game; 0 when it passed. */
static int run_game(const char *disc) {
    char why[200] = "", a[8], b[8], who[64] = "";
    if (G->import(s_store, disc, why, sizeof why)) { printf("%s: %s\n", G->title, why); return 1; }
    const PeReGame *g = pe_re_game_named(G->game);
    if (!g) { printf("%s: no RE-Play game named %s\n", G->title, G->game); return 1; }
    const unsigned scenario = G->player ? G->player(s_store, g) : 0;

    static PeReSession s;
    pe_imp_catalog_release();
    if (getenv("PE_TEST_RE_STORY")) {                            /* a story pack: its words, and the same route */
        size_t size = 0;
        char *text = SDL_LoadFile(getenv("PE_TEST_RE_STORY"), &size);
        CHECK(text);
        pe_re_story_begin();
        if (text) printf("story pack: %d changes\n", pe_re_story_add("route", "pack.txt", text, size, story_problem, NULL));
        pe_re_story_end(s_store, story_problem, NULL);
        SDL_free(text);
    }
    s_heap_last_key = -1;
    pe_re_heap_begin(pe_re_heap_in_use());                       /* before the session takes any */
    CHECK(!pe_re_route_trace_begin(getenv("PE_TEST_RE_TRACE")));   /* for tools/re2_trace_diff.py */
    const char *ckpt = getenv("PE_TEST_RE_CHECKPOINTS"), *start = getenv("PE_TEST_RE_START");
    if (start && *start) {                                       /* from a checkpoint an earlier run saved */
        static uint8_t bytes[PE_RE_SAVE_SIZE];
        PeReSaved saved;
        FILE *f = fopen(start, "rb");
        const size_t got = f ? fread(bytes, 1, sizeof bytes, f) : 0;
        CHECK(f && fgetc(f) == EOF && !ferror(f));
        if (f) fclose(f);
        CHECK(!pe_re_save_decode_checkpoint(bytes, got, &saved) &&
              !pe_re_session_resume(&s, s_store, &saved, why, sizeof why));
        if (!s_fail) printf("started from %s\n", start);
    } else if (G->start) {                                       /* as the game's entry starts it */
        CHECK(!G->start(&s, s_store, g, scenario, why, sizeof why));
    } else {
        CHECK(!pe_re_session_start(&s, s_store, g, scenario, why, sizeof why));
    }
    if (s_fail) { printf("start: %s\n", why); return 1; }
    for (const char *f = getenv("PE_TEST_RE_SET"); f && *f;) {   /* PE_TEST_RE_SET="1:03=0": flags forced at the start (debugging) */
        unsigned g = 0, bit = 0, v = 0;
        int used = 0;
        if (sscanf(f, "%u:%x=%u%n", &g, &bit, &v, &used) != 3) break;
        pe_re_flag_set(&s.progress.flags, g, bit, v != 0);
        f += used;
        while (*f == ' ') f++;
    }
    if (getenv("PE_TEST_RE_STORY")) s.retell = retell;
    FILE *log = stdout;
    s_log = log;
    if (G->describe) G->describe(&s, scenario, who, sizeof who);
    pe_re_scd_effect_audit(&s_effects);
    printf("%s%s%s, from the start:\n", G->title, *who ? " " : "", who);
    pe_re_cover_begin(G->command_name);
    s_room[key_of(&s)].seen = 1, s_room[key_of(&s)].parent = -1, s_room[key_of(&s)].order = ++s_order;
    settle(&s, SETTLE);
    int moves = 0, first_typewriter = -1, ended = -1;
    static unsigned char researched[256];                   /* searches of a room in a row (bounded) */
    while (moves < MOVES_MAX) {
        const int here = key_of(&s);
        if (flags_changed(&s)) s_progress++;
        {   /* PE_TEST_RE_WATCH="1:03": say where that flag changes (debugging a route) */
            static int was = -1;
            unsigned g = 0, bit = 0;
            const char *w = getenv("PE_TEST_RE_WATCH");
            if (w && sscanf(w, "%u:%x", &g, &bit) == 2 && pe_re_flag(&s.progress.flags, g, bit) != was) {
                was = pe_re_flag(&s.progress.flags, g, bit);
                fprintf(log, "  %s: flag %u:%02x is %d now\n", room_name(here, a, sizeof a), g, bit, was);
            }
        }
        if (G->ended && G->ended(&s)) {                          /* the game's ending: the end */
            ended = here;
            fprintf(log, "  %s: the scenario's ending starts here\n", room_name(here, a, sizeof a));
            break;
        }
        if (ckpt && *ckpt && !s_room[here].checkpointed) {       /* PE_TEST_RE_CHECKPOINTS: this room's first visit */
            static uint8_t bytes[PE_RE_SAVE_SIZE];
            char path[600];
            s_room[here].checkpointed = 1;
            snprintf(path, sizeof path, "%s/%s.resave", ckpt, room_name(here, a, sizeof a));
            pe_re_save_encode(&s, 1, bytes);
            FILE *f = fopen(path, "wb");
            if (f) fwrite(bytes, 1, sizeof bytes, f), fclose(f);
        }
        const char *reload = getenv("PE_TEST_RE_RELOAD");   /* "1": every room; else rooms by name ("3-0A 4-00") */
        if (reload && *reload && !s_room[here].reloaded &&
            (!strcmp(reload, "1") || strstr(reload, room_name(here, a, sizeof a)))) {
            /* PE_TEST_RE_RELOAD: on each room's first visit, play on from the checkpoint made on the way
             * in (as after the title's Last room), so the run's ending shows every one holds */
            static uint8_t bytes[PE_RE_SAVE_SIZE];
            PeReSaved saved;
            char why[200] = "";
            s_room[here].reloaded = 1;
            pe_re_save_encode_entry(&s, 1, bytes);         /* as the game's checkpoint on the way in */
            pe_re_session_end(&s);
            CHECK(!pe_re_save_decode(bytes, &saved) && !pe_re_session_resume(&s, s_store, &saved, why, sizeof why));
            if (s_fail) { fprintf(log, "  %s: reloading its save failed: %s\n", room_name(here, a, sizeof a), why); break; }
            CHECK(key_of(&s) == here);
            s_reloads++;
            settle(&s, SETTLE);
            if (key_of(&s) != here) continue;
        }
        const int before = s_progress;
        search(&s, log);
        if (key_of(&s) != here) continue;                       /* a zone took her elsewhere: start over there */
        s_room[here].foes = foes_here(&s, 0);
        if (s_room[here].fight) fight_here(&s, log);             /* stuck elsewhere: the fight here may be the way on */
        if (s_progress != before) {                             /* something changed here: an item may have appeared */
            s_room[here].searched_at = 0;
            if (++researched[here & 0xFF] < 8) continue;
        }
        if (events_running(&s) && walk_where_waited(&s, log)) {  /* a scene here waits for her to walk somewhere */
            s_progress++;
            continue;
        }
        if (s_room[here].typewriter && first_typewriter < 0) first_typewriter = here;
        for (int i = door_count(&s); i < DOORS; i++) s_room[here].door_state[i] = DOOR_OPENS, s_room[here].door_to[i] = here;
        int door, goal;
        if (s_box_return == here) s_box_return = -1;
        const int target = s_box_item >= 0 ? PLAN_ITEM_BOX : s_box_return;
        const int storage_route = target != PLAN_EXPLORATION && plan(&s, here, target, &door, &goal);
        if (storage_route && goal == here) {
            if (!visit_box(&s)) s_room[here].item_box = 0;
            continue;
        }
        if (!storage_route && !plan(&s, here, PLAN_EXPLORATION, &door, &goal)) {
            /* Stuck: every way out of here looked shut. Try this room's doors again, once per bit of progress. */
            static int stuck_at = -1, stuck_in[ROOMS];          /* progress+1 when stuck in each room */
            if (stuck_at == s_progress && stuck_in[here] == s_progress + 1) {   /* nothing new since, and here before: done */
                fprintf(log, "  stuck in %s again: the run ends here\n", room_name(here, a, sizeof a));
                /* where things stand, for a scene waiting on the player, the partner or an enemy */
                if (G->status) G->status(&s, log);
                fprintf(log, "    partner: on %d at %d %d y %d floor %d; F/U_atari %d %d\n", s.run.works[1][0],
                        s.run.works[1][PE_RE_MEMBER_POS_X], s.run.works[1][PE_RE_MEMBER_POS_Z], s.run.works[1][PE_RE_MEMBER_POS_Y], s.run.works[1][PE_RE_MEMBER_NFLOOR],
                        s.progress.flags.work[0], s.progress.flags.work[1]);
                fprintf(log, "    player: at %.0f %.0f floor %d camera %d%s; dest moving %d mode %02x to %d %d; stopped %d\n", s.x, s.z,
                        s.floor, s.camera, s.run.camera_lock ? " (locked)" : "", s.run.player_dest.moving,
                        s.run.player_dest.mode, s.run.player_dest.x, s.run.player_dest.z, s.run.actor_stopped[0]);
                for (int k = 0; k < 4; k++) {                    /* the first enemies' state, for a scene waiting on one */
                    const int16_t *w = s.run.works[2 + k];
                    if (w[0])
                        fprintf(log, "    enemy %d: id %02x type %04x routine %d/%d free0 %d; motion active %d direct %d move %d elapsed %d; stopped %d\n",
                                k, (unsigned)w[PE_RE_MEMBER_ID], (unsigned)(uint16_t)w[PE_RE_MEMBER_TYPE], w[PE_RE_MEMBER_ROUTINE0],
                                w[PE_RE_MEMBER_ROUTINE1], w[PE_RE_MEMBER_SCE_FREE0], s.run.scene[k].active, s.run.scene[k].direct,
                                s.run.scene[k].move, s.run.scene[k].elapsed, s.run.actor_stopped[2 + k]);
                }
                for (int k = 0; k < PE_RE_TASKS; k++)
                    if (s.run.task[k].status) fprintf(log, "    task %d: proc %d at %u (work %d)\n", k, s.run.task[k].proc,
                                                      (unsigned)s.run.task[k].pc, s.run.task[k].work);
                break;
            }
            const int again = stuck_at == s_progress;           /* stuck elsewhere with nothing new: this room's doors, no more */
            stuck_at = s_progress, stuck_in[here] = s_progress + 1;
            if (again) {
                for (int i = 0; i < DOORS; i++)
                    if (s_room[here].door_state[i] != DOOR_OPENS) s_room[here].door_tried_at[i] = 0;
                fprintf(log, "  stuck in %s too: its doors again\n", room_name(here, a, sizeof a));
                continue;
            }
            {   /* a fight the way on waits for (a boss): here, else where enemies still stand */
                const int was = s_progress;
                fight_here(&s, log);
                if (s_progress == was)
                    for (int k = 0; k < ROOMS; k++) if (s_room[k].seen && s_room[k].foes && k != here) s_room[k].fight = 1;
            }
            if (walk_where_waited(&s, log) || tour_cameras(&s, log)) { s_progress++; continue; }
            for (int k = 0; k < ROOMS; k++)                       /* rooms seen before: search them again */
                if (s_room[k].seen && k != here) s_room[k].unfinished = 1, s_room[k].searched_at = 0;
            for (int i = 0; i < DOORS; i++)
                if (s_room[here].door_state[i] != DOOR_OPENS) s_room[here].door_tried_at[i] = 0;
            for (int k = 0; k < ROOMS; k++)                       /* elevators: where they go may have changed */
                for (int i = 0; i < DOORS; i++)
                    if (s_room[k].door_variable[i]) s_room[k].door_state[i] = DOOR_UNTRIED, s_room[k].door_variable[i] = 0;
            fprintf(log, "  stuck in %s: its doors again (came from %04x)\n", room_name(here, a, sizeof a),
                    (unsigned)(uint16_t)s.progress.flags.work[PE_RE_WORK_ROOM_OLD]);
            for (const char *f = getenv("PE_TEST_RE_FLAGS"); f && *f;) {   /* PE_TEST_RE_FLAGS="4:88 4:89": those now */
                unsigned g = 0, bit = 0;
                int used = 0;
                if (sscanf(f, "%u:%x%n", &g, &bit, &used) != 2) break;
                printf("    flag %u:%02x = %d\n", g, bit, pe_re_flag(&s.progress.flags, g, bit));
                f += used;
                while (*f == ' ') f++;
            }
            if (getenv("PE_TEST_RE_VERBOSE"))                    /* the map as the planner sees it */
                for (int k = 0; k < ROOMS; k++) {
                    if (!s_room[k].seen) continue;
                    printf("    map %s (searched %d%s):", room_name(k, a, sizeof a), s_room[k].searched_at,
                           s_room[k].unfinished ? ", unfinished" : "");
                    for (int i = 0; i < 8; i++)
                        printf(" %d:%c>%s", i, "uolN"[s_room[k].door_state[i]], room_name(s_room[k].door_to[i], b, sizeof b));
                    for (int e = 0; e < s_room[k].nevent; e++)
                        printf(" z%d>%s", s_room[k].event_zone[e], room_name(s_room[k].event_to[e], b, sizeof b));
                    printf("\n");
                }
            for (int k = 0; k < PE_RE_TASKS; k++)                 /* what its scripts are waiting on */
                if (s.run.task[k].status) fprintf(log, "    task %d: proc %d at %u\n", k, s.run.task[k].proc, (unsigned)s.run.task[k].pc);
            uint32_t nt = 0;
            pe_imp_logic_section(s.logic, PE_IMP_LOGIC_TRIG, &nt, NULL);
            for (uint32_t k = 0; k < nt; k++) {                   /* and its zones */
                PeImpTrigger t;
                if (pe_imp_logic_trigger(s.logic, k, &t)) continue;
                fprintf(log, "    zone %u: kind %d, sce %u, sat %02x, floor %u, live %d, at %u, data %02x %02x %02x %02x\n",
                        (unsigned)t.zone.id, pe_re_zone_kind(&s.run, t.zone.id, t.zone.sce, t.data), (unsigned)t.zone.sce,
                        (unsigned)t.zone.sat, (unsigned)t.zone.floor, pe_re_scd_live(&s.run, t.at), (unsigned)t.at,
                        t.data[0], t.data[1], t.data[2], t.data[3]);
            }
            continue;
        }
        if (reload && *reload && s_room[here].typewriter && !s_room[here].typed_reload &&
            (!strcmp(reload, "1") || strstr(reload, room_name(here, a, sizeof a)))) {
            /* PE_TEST_RE_RELOAD, in a room with a typewriter: about to leave, she saves there (as she is,
             * a typewriter's save) and play goes on from it */
            static uint8_t bytes[PE_RE_SAVE_SIZE];
            PeReSaved saved;
            char why[200] = "";
            s_room[here].typed_reload = 1;
            pe_re_save_encode(&s, 1, bytes);
            pe_re_session_end(&s);
            CHECK(!pe_re_save_decode(bytes, &saved) && !pe_re_session_resume(&s, s_store, &saved, why, sizeof why));
            if (s_fail) { fprintf(log, "  %s: reloading its typewriter save failed: %s\n", room_name(here, a, sizeof a), why); break; }
            CHECK(key_of(&s) == here);
            s_typed_reloads++;
            settle(&s, SETTLE);
            continue;
        }
        if (goal == here) {                                     /* try the next untried or retriable door here */
            int i = 0;
            while (i < DOORS && !key_door(&s, &s_room[here], i)) i++;
            if (i >= DOORS) i = 0;
            else goto chosen;
            while (i < DOORS && !(s_room[here].door_state[i] == DOOR_UNTRIED ||
                                  (s_room[here].door_state[i] != DOOR_OPENS && s_room[here].door_tried_at[i] < s_progress)))
                i++;
            if (i >= DOORS) break;
        chosen:
            moves++;
            if (take(&s, i, log)) continue;
        } else {
            moves++;
            if (door >= DOORS) {                                  /* a zone that took her before */
                if (!take_event(&s, s_room[here].event_zone[door - DOORS])) s_room[here].nevent = door - DOORS;   /* not now */
            } else if (!take(&s, door, log)) {
                s_room[here].door_state[door] = DOOR_LOCKED;      /* it opened before: now it won't */
            }
        }
    }

    /* PE_TEST_RE_FIND_ITEM=5f: every room where that item can be picked up (where a missing key lies) */
    if (getenv("PE_TEST_RE_FIND_ITEM")) {
        const unsigned want = (unsigned)strtoul(getenv("PE_TEST_RE_FIND_ITEM"), NULL, 16);
        for (unsigned st = 0; st < G->stages; st++)
            for (unsigned rm = 0; rm < G->rooms; rm++) {
                char id[PE_IMP_ID_MAX];
                PeImpRoomLogic *rl = NULL;
                uint32_t np = 0;
                pe_re_logic_id(G->game, st, rm, scenario, id, sizeof id);
                if (pe_imp_catalog_roomlogic(s_store, id, &rl, NULL, 0)) continue;
                pe_imp_logic_section(rl, PE_IMP_LOGIC_PICK, &np, NULL);
                for (uint32_t k = 0; k < np; k++) {
                    PeImpPickup pk;
                    if (!pe_imp_logic_pickup(rl, k, &pk) && pk.item == want)
                        printf("  item %02x: room %u-%02X, pickup %u (flag %u, set by the script at %u)\n", want, st + 1, rm,
                               (unsigned)k, (unsigned)pk.flag, (unsigned)pk.at);
                }
                free(rl);
            }
    }
    /* PE_TEST_RE_DOORS="606": that room's doors as imported (id, target, the script offset that sets each) */
    for (const char *t = getenv("PE_TEST_RE_DOORS"); t && *t;) {
        unsigned code = 0;
        int used = 0;
        if (sscanf(t, "%x%n", &code, &used) != 1) break;
        t += used;
        while (*t == ' ') t++;
        char id[PE_IMP_ID_MAX];
        PeImpRoomLogic *rl = NULL;
        uint32_t nd = 0;
        pe_re_logic_id(G->game, (code >> 8) - 1, code & 0xFF, scenario, id, sizeof id);
        if (pe_imp_catalog_roomlogic(s_store, id, &rl, NULL, 0)) continue;
        pe_imp_logic_section(rl, PE_IMP_LOGIC_DOOR, &nd, NULL);
        for (uint32_t k = 0; k < nd; k++) {
            PeImpDoor dd;
            if (!pe_imp_logic_door(rl, k, &dd))
                printf("  %x door %u: zone %u to stage %u room %02X, lock %u/%u, at %u\n", code, (unsigned)k, (unsigned)dd.zone.id,
                       (unsigned)dd.stage, (unsigned)dd.room, (unsigned)dd.lock_id, (unsigned)dd.lock_type, (unsigned)dd.at);
        }
        free(rl);
    }
    /* PE_TEST_RE_CAMS="21b": that room's camera switch zones (from, to, the four points) */
    for (const char *t = getenv("PE_TEST_RE_CAMS"); t && *t;) {
        unsigned code = 0;
        int used = 0;
        if (sscanf(t, "%x%n", &code, &used) != 1) break;
        t += used;
        while (*t == ' ') t++;
        char id[PE_IMP_ID_MAX];
        PeImpRoomLogic *rl = NULL;
        uint32_t nc = 0;
        pe_re_logic_id(G->game, (code >> 8) - 1, code & 0xFF, scenario, id, sizeof id);
        if (pe_imp_catalog_roomlogic(s_store, id, &rl, NULL, 0)) continue;
        pe_imp_logic_section(rl, PE_IMP_LOGIC_CAMZ, &nc, NULL);
        for (uint32_t k = 0; k < nc; k++) {
            PeImpCameraZone cz;
            if (!pe_imp_logic_camera_zone(rl, k, &cz))
                printf("  %x camera zone %u: %u -> %u, flag %u: %d %d, %d %d, %d %d, %d %d\n", code, (unsigned)k, (unsigned)cz.from,
                       (unsigned)cz.to, (unsigned)cz.flag, cz.x[0], cz.z[0], cz.x[1], cz.z[1], cz.x[2], cz.z[2], cz.x[3], cz.z[3]);
        }
        free(rl);
    }
    /* PE_TEST_RE_TEXT="200 10b": those rooms' own messages, to tell rooms apart while debugging a route */
    const char *text_rooms = getenv("PE_TEST_RE_TEXT");
    for (const char *t = text_rooms; t && *t;) {
        unsigned code = 0;
        int used = 0;
        if (sscanf(t, "%x%n", &code, &used) != 1) break;
        t += used;
        while (*t == ' ') t++;
        char id[PE_IMP_ID_MAX], line[200];
        PeImpRoomLogic *rl = NULL;
        pe_re_logic_id(G->game, (code >> 8) - 1, code & 0xFF, scenario, id, sizeof id);
        if (pe_imp_catalog_roomlogic(s_store, id, &rl, NULL, 0)) continue;
        for (uint32_t m = 0; m < 40 && !pe_re_message(rl, m, line, sizeof line); m++) printf("  %x text %u: %s\n", code, m, line);
        free(rl);
    }

    /* what it found */
    int rooms = 0, locked = 0, not_set = 0;
    for (int k = 0; k < ROOMS; k++) {
        if (!s_room[k].seen) continue;
        rooms++;
        for (int i = 0; i < DOORS; i++) {
            if (s_room[k].door_state[i] == DOOR_LOCKED) {
                locked++;
                printf("  locked: %s door %d: %s\n", room_name(k, a, sizeof a), i, s_room[k].door_said[i]);
            }
            if (s_room[k].door_state[i] == DOOR_NOT_SET) {
                not_set++;
                printf("  not set up: %s door %d (to %s, zone %d)\n", room_name(k, a, sizeof a), i,
                       room_name(s_room[k].door_to[i], b, sizeof b), s_room[k].door_zone[i]);
            }
        }
    }
    char pocket[700] = "";
    for (int i = 0; i < s.progress.held; i++) {
        char name[48];
        pe_re_item_name(s.items, s.progress.pocket[i].item, name, sizeof name);
        snprintf(pocket + strlen(pocket), sizeof pocket - strlen(pocket), "%s%s (0x%02X)", i ? ", " : "", name,
                 (unsigned)s.progress.pocket[i].item);
    }
    if (getenv("PE_TEST_RE_RELOAD")) printf("reloads: played on from a save in %d rooms, and from a typewriter save in %d\n", s_reloads, s_typed_reloads);
    if (ended >= 0) printf("ending: reached in %s\n", room_name(ended, a, sizeof a));
    else printf("ending: not reached\n");
    printf("route: %d rooms reached in %d moves, %d doors still locked, %d not set up by their scripts; pocket: %s; "
           "%d item-box visits, %d typewriter saves verified%s\n", rooms, moves, locked, not_set,
           pocket[0] ? pocket : "empty", s_box_visits, s_saves, s_saved_box ? " (including boxed items)" : "");
    if (first_typewriter >= 0) {
        int path[64], n = 0;
        for (int k = first_typewriter; k >= 0 && n < 64; k = s_room[k].parent) path[n++] = k;
        printf("first typewriter: %s, %d doors from the street:", room_name(first_typewriter, a, sizeof a), n - 1);
        const char *out = getenv("PE_TEST_RE_ROUTE");
        FILE *f = out && *out ? fopen(out, "w") : NULL;
        for (int i = n - 1; i > 0; i--) {
            printf(" %s>%s", room_name(path[i], a, sizeof a), room_name(path[i - 1], b, sizeof b));
            if (f) fprintf(f, "%d %d %d\n", path[i] >> 8, path[i] & 0xFF, s_room[path[i - 1]].parent_door);
        }
        printf("\n");
        if (f) fclose(f);
    } else {
        printf("first typewriter: not reached\n");
    }
    {   /* the effect audit: each effect a room's scripts started, where its art came from, and the ones
         * that drew nothing (no art in the room or common bank, or nothing to attach to); PE_TEST_RE_EFFECTS
         * writes the table (room, id, palette, source, matrix) */
        static const char *const how[] = {"room", "common", "NO ART", "NO PLACE"};
        unsigned per[4] = {0}, ids = 0;
        const char *out = getenv("PE_TEST_RE_EFFECTS");
        FILE *f = out && *out ? fopen(out, "w") : NULL;
        if (f) fprintf(f, "room\tid\tpalette\tsource\tmatrix\n");
        for (unsigned i = 0; i < s_effects.count; i++) {
            const PeReEffectSeen *e = &s_effects.seen[i];
            per[e->source < 4 ? e->source : 2]++;
            int first = 1;
            for (unsigned k = 0; k < i && first; k++)
                first = !(s_effects.seen[k].id == e->id && s_effects.seen[k].type == e->type);
            ids += first;
            if (f) fprintf(f, "%X-%02X\t%02X\t%u\t%s\t%02X:%02X\n", e->stage + 1u, e->room, e->id, e->type >> 3,
                           how[e->source < 4 ? e->source : 2], e->mat_kind, e->mat_no);
            if (e->source >= PE_RE_EFFECT_NO_ART)
                printf("effect: %X-%02X id %02X type %02X: %s (matrix %02X:%02X)\n", e->stage + 1u, e->room, e->id,
                       e->type, how[e->source < 4 ? e->source : 2], e->mat_kind, e->mat_no);
        }
        if (f) fclose(f);
        printf("effects: %u kinds started (%u id/palette pairs) from the room bank %u, the common bank %u; %u with no art, %u "
               "with nothing to attach to%s\n", s_effects.count, ids, per[0], per[1], per[2], per[3],
               s_effects.lost ? " (table full)" : "");
        pe_re_scd_effect_audit(NULL);
        CHECK(!pe_re_route_trace_end());
        CHECK(per[PE_RE_EFFECT_NO_ART] == 0 && per[PE_RE_EFFECT_NO_PLACE] == 0);   /* every effect drew */
    }
    CHECK(start && *start ? rooms >= 1 : rooms >= 5 && (no_saves(&s) || first_typewriter >= 0));
    if ((!start || !*start) && !getenv("PE_TEST_RE_SET")) {
        CHECK(ended >= 0);
        if (no_saves(&s)) CHECK(!s_box_visits && !s_saves);
        else CHECK(s_saves > 0 && s_saved_box);
    }
    {   /* what the room scripts still skip, most met first (what events the runtime doesn't play yet) */
        int order[256];
        for (int i = 0; i < 256; i++) order[i] = i;
        for (int i = 0; i < 256; i++)
            for (int j = i + 1; j < 256; j++)
                if (pe_re_scd_skips[order[j]] > pe_re_scd_skips[order[i]]) { const int t = order[i]; order[i] = order[j], order[j] = t; }
        printf("skipped instructions:");
        for (int i = 0; i < 24 && pe_re_scd_skips[order[i]]; i++) printf(" %02X:%u", order[i], (unsigned)pe_re_scd_skips[order[i]]);
        printf("\n");
    }
    printf("frame cost: %d room(s) wrote the log every frame%s%s\n", s_cost_rooms, s_cost_rooms ? ":" : "", s_cost_churn);
    CHECK(s_cost_rooms == 0);                             /* T0-5: no room logs every frame */
    printf("scripts: %d room(s) had a task that never yielded or ran near the guard%s%s\n", s_stuck_rooms,
           s_stuck_rooms ? ":" : "", s_stuck_list);
    CHECK(s_stuck_rooms == 0);                            /* T0-6: every task yields, as in RE2 */
    printf("zones: %d room(s) had a zone of a kind nothing handles%s%s\n", s_zone_kind_rooms,
           s_zone_kind_rooms ? ":" : "", s_zone_kind_list);
    CHECK(s_zone_kind_rooms == 0);                        /* T0-17: every zone kind is handled */
    {   /* T0-18: every skipped command by why, with what the player misses, from the game's list */
        const PeReSkipRules *rules = pe_re_skip_rules(G->game);
        CHECK(rules != NULL);
        for (unsigned f = 0; f < PE_RE_SKIP_FORMS; f++) {
            const PeReSkipRule *r = pe_re_skip_rule(rules, f);
            CHECK(r != NULL);                             /* the game names every reason */
            if (!s_skip_rooms[f]) continue;
            printf("skipped (%s): %u time(s) in %d room(s), %s:%s\n", pe_re_skip_form_name(f),
                   (unsigned)pe_re_scd_skip_forms[f], s_skip_rooms[f], r ? r->lost : "not in the game's list",
                   s_skip_list[f]);
            CHECK(r && r->kind != PE_RE_SKIP_NEVER);      /* one the game says its scripts never reach */
        }
    }
    pe_re_cover_report(stdout, getenv("PE_TEST_RE_COVERAGE"), room_name);
    if (getenv("PE_TEST_RE_STORY")) {
        printf("story pack: %d messages told in its words, %d in the game's own\n", s_retold, s_own_words);
        CHECK(s_retold > 0);
    }
    pe_re_session_end(&s);
    pe_imp_catalog_release();
    /* Memory kept room by room is reported, not failed: a disc run is the place to look into it */
    pe_re_heap_report(stdout, pe_re_heap_in_use(), room_name);
    return s_fail;
}

int main(void) {
    pe_imp_world_types_register();   /* the room types a scan stores (pe_imp_world.h) */
    if (pe_re_cover_self_check()) { printf("coverage picker: FAILED\n"); return 1; }
    if (pe_re_heap_self_check()) { printf("memory growth finder: FAILED\n"); return 1; }
    const char *only = getenv("PE_TEST_RE_GAME");
    for (int i = 0; pe_re_route_games[i]; i++) {
        G = pe_re_route_games[i];
        const char *disc = getenv(G->disc_env);
        if (only && *only && strcmp(only, G->game)) continue;
        if (!disc || !*disc) { printf("%s not set: the %s run skipped\n", G->disc_env, G->title); continue; }
        const int failed = run_game(disc) || s_fail;
        printf(failed ? "re route %s FAILED\n" : "re route %s passed\n", G->game);
        return failed;
    }
    if (only && *only) printf("no game %s with its disc set\n", only);
    return 77;
}
