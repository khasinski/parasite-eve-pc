/* Play imported games: the room runtime (design doc "RE rooms in Parasite Eve", phase 4, the
 * playable slice). Only games imported through F1 > Import are offered; with none, the mod does
 * nothing. It reads only the import store, never a disc.
 *
 *   pe_re_session.c  the session: room, camera, position; camera switch zones and doors (no PE code)
 *   pe_re_stage.c    the room on the field screen: picture, masks, camera, walking with collision
 *   pe_re_box.c      messages in the game's dialogue band
 *   pe_re_door.c     going through a door: fade, the door's sounds, the next room
 *   pe_re_save.c     the progress, kept with the Parasite Eve save
 *   pe_re_play.c     the mod: F1 > Play imported games, and each frame's step
 *
 * The room is played inside whatever PE room Aya stands in (a shell room): she walks the imported
 * room's floor, cameras switch where its zones say, and Cross in a door's zone takes her through
 * to the next room and camera (pe_re_rules.c: locked doors need their key, or say why; Cross picks
 * up items into the session's pocket and reads message zones, shown in the game's dialogue band (pe_re_box.c); RE keys
 * can't go into PE's key pocket, which holds PE items only). The room's own scripts run on entry
 * (pe_re_scd.c, RE2): only the doors, items and messages they set up are there, and they set the
 * game's flags. Not yet: waits and loops in scripts (events), door animations, enemies
 * (reported to the encounter host later), saving. RE2 only for now: RE1 and RE3 rooms need their
 * cameras and collision drawn. The PE room underneath is only a shell: it never hears Cross, and when
 * Parasite Eve loads a room of its own (an event, a warp) the imported room comes back over it once
 * the field is free. */
#include <ctype.h>
#include <stdio.h>
#include <stddef.h>
#include <math.h>
#include <string.h>

#include "pe_mod_api.h"
#include "pe_re_play_runtime.h"
#include "pe_re_door.h"
#include "pe_re_tank.h"
#include "pe_re_music.h"
#include "pe_re_movie.h"
#include "pe_re_save.h"
#include "pe_re_tuning.h"
#include "pe_re_shop.h"
#include "pe_re_drops.h"
#include "pe_re_inv.h"
#include "pe_re_menu.h"
#include "pe_re_objects.h"
#include "pe_re_reaction.h"
#include "pe_re_feedback.h"
#include "pe_re_battle.h"
#include "pe_re_session.h"
#include "pe_re_story.h"
#include "pe_re_title.h"
#include "pe_re_game_pack.h"
#include "re_host.h"
#include "re_encounter_rooms.h"

#define MOD_ID "pe_re_play"

static char s_store[1100];
static const PeReGame *s_offer[PE_RE_GAMES];
static int s_offers, s_game_pick, s_player, s_listed, s_masks = 1, s_size = 100, s_jump_stage = 1, s_jump_room;
static PeReSession s_session;
/* The progress, in the save's companion (pe_re_save.h). Enabled before the first change; kept
 * encoded while playing, and on Stop (so Continue picks it up). Loading a save that was in a game
 * resumes there once the field is free. */
static uint8_t s_saved[PE_RE_SAVE_SIZE];
/* Room checkpoints, for testers: the progress as it was when she came into the room, kept beside the
 * import store (one file, overwritten each room), for the title and pause menus' "last room". */
static void checkpoint_path(char *out, size_t n) { snprintf(out, n, "%s/../re_play_checkpoint.bin", s_store[0] ? s_store : "."); }
/* The option screen's settings (pe_re_config.c), kept beside the checkpoint between runs. RE2 kept its
 * volume, stereo and control type in each save (MEM_CARD.C); RE-Play keeps one set for every game. */
static PeReConfigSettings s_settings;
static void settings_path(char *out, size_t n) { snprintf(out, n, "%s/../re_play_config.bin", s_store[0] ? s_store : "."); }
static void load_settings(void) {
    char path[1200];
    uint8_t bytes[PE_RE_CONFIG_BYTES + 1];
    pe_re_config_defaults(&s_settings);
    settings_path(path, sizeof path);
    FILE *f = fopen(path, "rb");
    if (f) {
        const size_t got = fread(bytes, 1, sizeof bytes, f);
        fclose(f);
        if (got != PE_RE_CONFIG_BYTES || pe_re_config_decode(bytes, (unsigned)got, &s_settings)) {
            pe_mod_log("pe_re_play", "option settings: %s isn't one, using RE2's", path);
            pe_re_config_defaults(&s_settings);
        }
    }
    pe_re_music_set_volumes(s_settings.bgm, s_settings.se);
}
static void save_settings(void) {
    char path[1200];
    uint8_t bytes[PE_RE_CONFIG_BYTES];
    pe_re_config_encode(&s_settings, bytes);
    settings_path(path, sizeof path);
    FILE *f = fopen(path, "wb");
    if (!f) { pe_mod_log("pe_re_play", "option settings: can't write %s", path); return; }
    const int ok = fwrite(bytes, 1, sizeof bytes, f) == sizeof bytes;
    if (fclose(f) || !ok) pe_mod_log("pe_re_play", "option settings: write failed");
}
static const ReHostProgress s_progress = {"pe_re_play/progress", PE_RE_SAVE_VERSION, PE_RE_SAVE_VERSION,
                                          sizeof s_saved, s_saved, pe_re_save_upgrade};
static int s_registered, s_enabled, s_resume;
static int s_playing, s_cross_held, s_square_held, s_reshown, s_start_pending;
static int s_start_held, s_select_held;          /* Start: the status screen; Select: the pause menu */
static const unsigned *s_opening_movies;
static int s_climbing;
/* The buttons that closed a box (or were down while it was up): they reach the field only once let go,
 * so the Cross that picks something in a box doesn't also examine the spot she's on (a typewriter or
 * a socket would open its box again). */
static uint16_t s_box_buttons;
static int s_box_was_up;
enum { TITLE_CLOSED, TITLE_WAIT_FIELD, TITLE_CHOOSING, TITLE_STARTING };
static int s_title, s_title_choice, s_title_wait;
static PeReTitle s_title_ui;
static int s_title_ui_synced;
static void sync_title_ui_info(void);
static char s_status[200] = "Not playing.";

static void list_games(void) {
    if (s_listed) return;
    s_listed = 1, s_offers = 0;
    for (int i = 0; i < PE_RE_GAMES; i++)
        if (pe_re_imported(s_store, pe_re_game(i))) s_offer[s_offers++] = pe_re_game(i);
}

static unsigned game_count(void) { list_games(); return s_offers ? (unsigned)s_offers : 1; }
static const char *game_name(unsigned i) {
    static char name[80];
    if (i >= (unsigned)s_offers) return "Nothing imported: scan a disc in F1 > Import";
    snprintf(name, sizeof name, "%s%s", s_offer[i]->title, s_offer[i]->playable ? "" : " (not playable yet)");
    return name;
}

/* In the game's dialogue band; a toast if no box can be had (the font not loaded yet). */
static void say(const char *text) {
    if (!re_host()->say(text)) pe_toast(text);
}

/* ---- enemies: reported, not fought here ("re_play", re_play_api.h) ----
 * Each room's placements go out as "re_play.room" when she comes in and "re_play.enemies" when
 * the placement list changes; an encounter mod decides what to do with it. */
static PeReEnemyPlacement s_enemies[PE_RE_ENEMIES_MAX];
static int s_nenemies, s_room_reported;
static int s_enemy_debug_slot = -1;
static int s_battle_paused;
static int s_movie_playing, s_movie_cross;
static PeReMovieState s_movie_rules;          /* MOVIE.C: skip and end rules, kept across movies */
static unsigned s_black_room;                 /* the room (stage << 8 | room, + 1) a movie left black */
enum { ENDING_NONE, ENDING_MOVIE, ENDING_RESULTS };
static int s_ending;
static int s_placement_markers;
static int s_placement_meshes;
static int s_placement_idle = 1;
static int s_room_event = -1, s_enemies_event = -1;

static int api_room(PeReRoomEvent *out) {
    if (!out || !s_playing || !s_room_reported || s_battle_paused || !re_host()->room_active() || pe_re_door_busy()) return -1;
    memset(out, 0, sizeof *out);
    out->struct_size = sizeof *out;
    out->game = s_session.game->game, out->stage = s_session.stage, out->room = s_session.room;
    out->count = s_nenemies, out->enemies = s_enemies;
    return 0;
}
static int api_defeated(uint8_t killed_flag) {
    if (!s_playing || !s_room_reported || s_battle_paused || !re_host()->room_active() || pe_re_door_busy()) return -1;
    for (int i = 0; i < s_nenemies; i++) {
        if (s_enemies[i].killed_flag == killed_flag)
            return pe_re_session_defeated(&s_session, killed_flag);
    }
    return -1;
}
static int api_defeated_slot(uint8_t slot) {
    if (!s_playing || !s_room_reported || s_battle_paused || !re_host()->room_active() || pe_re_door_busy()) return -1;
    for (int i = 0; i < s_nenemies; i++)
        if (s_enemies[i].slot == slot) return pe_re_session_beaten(&s_session, slot, s_enemies[i].killed_flag);
    return -1;
}
static int pause_for_battle(void);
static void resume_after_battle(void);
static int encounter_position(double *x, double *z, int *floor);
static int encounter_reachable(double x, double z, double target_x, double target_z);
static void advance_enemies(double x, double z, int floor);

static int s_reaction_live;   /* a battle shows Aya in a clip of her own (api_battle_player_state) */
/* what a battle does to Aya besides her clip: where her state stands for its clip and its cues, the pad's
 * motors, and where she stands (the battle's host point) for her blood */
static PeReReactMemo s_react_memo;
static PeReCueMemo s_cue_memo;
static PeReRumble s_battle_rumble;
static int s_react_state = -1, s_battle_rumbling;
static unsigned s_react_frames;
static double s_aya_x, s_aya_z;

/* ---- one battle's life (T0-3) ----
 * A battle belongs to the session it began in. Each session that starts (a new game, Continue, the
 * last room) gets a new serial and a fresh director; the encounter side's calls about a battle are
 * answered only while that battle's serial is the session's own, so a battle still out when the
 * player stopped can't reach into the game that came after it. A trip that paused the room is "out"
 * until its resume_after_battle, whichever session it began in: no session starts while one is
 * (it would show a room while the encounter side is still putting the player back). Every way a
 * battle or a session ends takes the battle's feedback off the host the same way (battle_leave). */
static unsigned s_session_serial, s_battle_serial;
static int s_trip_out;
static unsigned s_trip_out_frames;
#define TRIP_OUT_FRAMES_MAX 3600u   /* an encounter side that never ends its trip doesn't hold a start forever */
static int battle_current(void) { return s_playing && s_battle_serial && s_battle_serial == s_session_serial; }
static void battle_owned(void) { s_battle_serial = s_session_serial; }

static int scene_locked(void) { return s_ending || s_movie_playing || s_session.run.movie_request || pe_re_session_controls_locked(&s_session); }

/* Aya's pose while a scene has her: a scripted walk's mode, else a scripted clip from her sub bank 0,
 * which holds the walk (move 0), run (1) and idle (2) as Spl_sce04-06 play them (SPL_SCE.C); other
 * clips (the room's, her own) can't be shown on Aya's model, so she stands. */
static int scene_move_mode(void) {
    const PeReScdRun *r = &s_session.run;
    if (r->actor_stopped[0]) return 0;
    if (r->player_dest.moving) return r->player_dest.mode == PE_RE_DEST_TURN ? 0 : r->player_dest.mode;
    const PeReSceneMotion *m = &r->pl_motion[0];
    if (m->active && m->bank == PE_RE_CLIP_SUB0) return m->move == 0 ? 4 : m->move == 1 ? 5 : 0;
    return 0;
}
static void sync_scene_controls(void) {
    const ReHost *host = re_host();
    if (host->struct_size >= offsetof(ReHost, scene_controls) + sizeof host->scene_controls && host->scene_controls)
        host->scene_controls(scene_locked(), scene_move_mode());
    if (RE_HOST_HAS(host, set_player_clip) && !s_reaction_live) {
        const PeReScdRun *r = &s_session.run;
        const PeReSceneMotion *m = &r->pl_motion[0];
        if (!r->actor_stopped[0] && !r->player_dest.moving && m->active && m->direct) {
            char asset[PE_IMP_ID_MAX] = "";
            const PeReGamePack *pack = pe_re_session_pack(&s_session);
            const unsigned player = s_session.player_id ? (unsigned)s_session.player_id : s_session.player;
            if (m->bank == PE_RE_CLIP_ROOM) {
                pe_re_session_player_room_move(&s_session, asset, sizeof asset);
            } else if (m->bank == PE_RE_CLIP_SUB0 && m->move > 2 && pack && pack->player_moves) {
                pack->player_moves(player, asset, sizeof asset);
            }
            if (asset[0]) {
                const int reverse = (r->works[0][PE_RE_MEMBER_SCE_FLAGS] & 0x80) != 0;
                host->set_player_clip(asset, m->move, player, m->start_frame + m->elapsed, m->loop, reverse);
                return;
            }
        }
        host->set_player_clip(NULL, 0, 0, 0, 0, 0);
    }
}
static int encounter_boss(void) { return s_playing ? pe_re_session_ready_boss(&s_session) : -1; }
static int prepare_boss(uint8_t slot);
static int api_canister_defeat(uint8_t slot) {
    if (!s_playing || !s_room_reported || s_battle_paused || !re_host()->room_active() || pe_re_door_busy()) return -1;
    for (int i = 0; i < s_nenemies; i++) {
        if (s_enemies[i].slot == slot)
            return pe_re_session_canister_win(&s_session, slot, s_enemies[i].killed_flag);
    }
    return -1;
}
static const char *api_enemy_archive(void) {
    const PeReGamePack *pack = s_playing ? pe_re_session_pack(&s_session) : NULL;
    /* the game's own archive by player (RE2: Leon and HUNK, or Claire); Sce_em_set's Model_type
     * controls animation handling */
    return pack && pack->enemy_archive ? pack->enemy_archive(s_session.player) : NULL;
}
static int api_enemy_room_move(unsigned slot, char *asset, size_t size) {
    return s_playing ? pe_re_session_enemy_room_move(&s_session, slot, asset, size) : -1;
}
static int api_battle_result(const PeReBattleResult *result)
{
    if (!result || !result->game || !result->defeated_slots) return -1;
    PeReRoomEvent room;
    if (api_room(&room)) return 0;
    if (strcmp(result->game, room.game) || result->stage != room.stage || result->room != room.room) return -1;
    int applied = 0;
    for (unsigned slot = 0; slot < PE_RE_ENEMIES_MAX; ++slot) {
        const unsigned bit = 1u << slot;
        if (!(result->defeated_slots & bit)) continue;
        if ((result->canister_slots & bit) && !api_canister_defeat((uint8_t)slot)) {
            ++applied;
            continue;
        }
        applied += !api_defeated_slot((uint8_t)slot);
    }
    return applied ? applied : -1;
}

static double api_units_per_pe_unit(void) {
    const ReHost *host = re_host();
    return s_playing && host->player_scale ? host->player_scale() : 0;
}

static int api_in_view(const PeReEnemyPlacement *e) {
    const ReHost *host = re_host();
    if (!s_playing || host->struct_size < offsetof(ReHost, in_view) + sizeof host->in_view || !host->in_view) return -1;
    return host->in_view(e->x, e->y, e->z);
}

static int api_room_extent(double *x0, double *z0, double *x1, double *z1) {
    const ReHost *host = re_host();
    const PeRe2RoomCollision *c = s_playing && RE_HOST_HAS(host, room_collision) ? host->room_collision() : NULL;
    if (!c || !c->count) return -1;
    *x0 = *z0 = 1e9, *x1 = *z1 = -1e9;
    for (unsigned i = 0; i < c->count; i++) {
        const PeRe2Collider *e = &c->entries[i];
        const double a = e->x0 < e->x1 ? e->x0 : e->x1, b = e->x0 < e->x1 ? e->x1 : e->x0;
        const double p = e->z0 < e->z1 ? e->z0 : e->z1, q = e->z0 < e->z1 ? e->z1 : e->z0;
        if (a < *x0) *x0 = a;
        if (b > *x1) *x1 = b;
        if (p < *z0) *z0 = p;
        if (q > *z1) *z1 = q;
    }
    return 0;
}

static int api_vram_reserved(int *out, int max) {
    const ReHost *host = re_host();
    if (!s_playing || host->struct_size < offsetof(ReHost, vram_reserved) + sizeof host->vram_reserved ||
        !host->vram_reserved) return 0;
    return host->vram_reserved(out, max);
}

/* The battle director (docs/RE_PLAY_BATTLES.md, layer 2): one battle at a time, with the room's
 * grace periods after it. The PE adapter drives it through the API below; RE play steps its grace
 * on field frames. */
static PeReBattle s_battle;
static int s_battle_ready;

static PeReBattle *battle(void) {
    if (!s_battle_ready) pe_re_battle_init(&s_battle), s_battle_ready = 1;
    return &s_battle;
}

/* A session begins: its own serial, no battle yet, and a director with nothing of the last one's
 * (rooms, grace, joined foes; the F1 settings stay). */
static void session_begins(void) {
    if (!++s_session_serial) ++s_session_serial;
    s_battle_serial = 0;
    s_nenemies = 0;
    pe_re_battle_reset(battle());
}

static int battle_in_view(const PeReEnemyPlacement *e) {
    const ReHost *host = re_host();
    if (host->struct_size < offsetof(ReHost, in_view) + sizeof host->in_view || !host->in_view) return -1;
    return host->in_view(e->x, e->y, e->z);
}

static void report_bystanders(const PeReBattle *b, const PeReEnemyPlacement *enemies, int n) {
    const ReHost *host = re_host();
    if (!RE_HOST_HAS(host, battle_bystanders)) return;
    uint32_t mask = 0, alerts = 0;
    for (int i = 0; i < n; ++i) {
        const PeReEnemyPlacement *e = &enemies[i];
        if (e->slot >= PE_RE_ENEMIES_MAX || e->slot >= 32) continue;
        const PeReBattleFoeState state = b->foe[e->slot].state;
        if (((b->pending_actors & (1u << e->slot)) || state == PE_RE_BATTLE_FOE_NONE ||
             state == PE_RE_BATTLE_FOE_QUEUED || state == PE_RE_BATTLE_FOE_LEFT) &&
            b->rules->combatant(&s_session, e)) {
            mask |= 1u << e->slot;
            if (state == PE_RE_BATTLE_FOE_QUEUED || b->alert[e->slot] || b->investigating[e->slot])
                alerts |= 1u << e->slot;
        }
    }
    if (mask) host->set_placements(enemies, n);
    host->battle_bystanders(mask, alerts);
}

static void battle_cues_off(void);
static int api_battle_begin(uint8_t lead_slot, uint8_t *slots, int max) {
    PeReEnemyPlacement enemies[PE_RE_ENEMIES_MAX];
    if (!s_playing || !s_session.game) return -1;
    const PeReBattleRules *rules = pe_re_battle_rules(s_session.game->game);
    const int n = pe_re_session_enemies(&s_session, enemies, PE_RE_ENEMIES_MAX);
    for (int i = 0; i < n; i++)
        if (enemies[i].slot == lead_slot) {
            PeReBattle *b = battle();
            b->reachable = encounter_reachable;
            if (pe_re_battle_begin(b, &s_session, rules, &enemies[i], battle_in_view)) return -1;
            battle_owned();
            battle_cues_off();
            report_bystanders(b, enemies, n);
            int count = 0;
            for (int k = 0; k < b->initial_count && count < max; k++) slots[count++] = b->initial_slots[k];
            return count;
        }
    return -1;
}

static void report_effects(void);

/* One frame of the pad's motors for what the battle does to Aya; off with the option screen's
 * VIBRATION OFF */
static void battle_rumble(void) {
    const ReHost *host = re_host();
    int small = 0, large = 0;
    const int running = pe_re_rumble_step(&s_battle_rumble, &small, &large);
    if (s_settings.vibration_off) small = large = 0;
    if (RE_HOST_HAS(host, rumble) && (running || s_battle_rumbling)) host->rumble(small, large);
    s_battle_rumbling = running;
}

static int api_battle_step(double aya_x, double aya_z, int time_runs, PeReEnemyPlacement *joins, int max) {
    PeReBattleEvent ev[PE_RE_ENEMIES_MAX];
    PeReEnemyPlacement enemies[PE_RE_ENEMIES_MAX];
    if (!battle_current()) return 0;
    s_aya_x = aya_x, s_aya_z = aya_z;
    battle_rumble();
    if (s_battle_paused && time_runs) {   /* the room's effects (an enemy's blood) run with the battle's clock */
        pe_re_session_effects_step(&s_session);
        report_effects();
    }
    const int n = pe_re_battle_step(battle(), &s_session, aya_x, aya_z, time_runs, battle_in_view, ev,
                                    max < PE_RE_ENEMIES_MAX ? max : PE_RE_ENEMIES_MAX);
    const int placed = pe_re_session_enemies(&s_session, enemies, PE_RE_ENEMIES_MAX);
    report_bystanders(battle(), enemies, placed);
    int count = 0;
    for (int i = 0; i < n; i++) {
        if (ev[i].kind != PE_RE_BATTLE_EV_JOIN || count >= max) continue;
        for (int k = 0; k < placed; k++)
            if (enemies[k].slot == ev[i].slot) { joins[count++] = enemies[k]; break; }
    }
    return count;
}

static int api_battle_point(int to_room, double x, double z, double *out_x, double *out_z);

/* The room's effects as they stand, to the host to draw. TRANS.C draws none whose place is outside the
 * area of the camera in use (Hit_ck_point4 on Cccut), as hide_outside_camera does the enemies; a battle
 * draws its enemies wherever they are, so their effects too. */
static void report_effects(void) {
    const ReHost *host = re_host();
    if (host->struct_size < offsetof(ReHost, set_effects) + sizeof host->set_effects || !host->set_effects) return;
    PeReEffect effects[PE_RE_EFFECT_MAX];
    const int count = pe_re_scd_effects(&s_session.run, effects);
    const int camera = pe_re_session_picture_camera(&s_session);
    for (int i = 0; i < count && !battle_current(); i++) {
        double x = effects[i].x, z = effects[i].z;
        if ((effects[i].attachment & 0xe0) == 0xc0) {       /* x, y, z are in the enemy part's space */
            const int16_t *work = s_session.run.works[2 + effects[i].target];
            x = work[PE_RE_MEMBER_POS_X], z = work[PE_RE_MEMBER_POS_Z];
        }
        effects[i].hidden = !pe_re_in_camera_area(s_session.logic, &s_session.run, camera, x, z);
    }
    host->set_effects(s_session.logic, effects, count);
}

/* PeRePlayApi.battle_effect: an enemy's effect (its blood) started in the held room's pool, at the
 * battle's host point taken to the room, `up` above the player's floor (y grows downward) */
static int api_battle_effect(double x, double z, double up, uint32_t bit, int dir) {
    double rx, rz;
    if (!battle_current() || !s_battle_paused || api_battle_point(1, x, z, &rx, &rz)) return -1;
    const double y = s_session.run.works[0][PE_RE_MEMBER_POS_Y] - up;
    const int16_t pos[3] = {(int16_t)fmax(-32768, fmin(32767, lround(rx))), (int16_t)fmax(-32768, fmin(32767, lround(y))),
                            (int16_t)fmax(-32768, fmin(32767, lround(rz)))};
    return pe_re_session_effect_start(&s_session, bit, (uint32_t)dir & 4095u, pos);
}

static void api_battle_foe_moved(uint8_t slot, double x, double z) {
    if (battle_current()) pe_re_battle_foe_moved(battle(), slot, x, z);
}
static int api_battle_foe_kind(uint8_t slot);
/* A foe's kill counts once: it pays the preset's BP for its kind (pe_re_shop.h) */
/* The rare drop's generator: seeded once, moved on by every kill and by each session's number, so a
 * reload doesn't replay the same luck */
static uint32_t s_drop_rng;
static int drop_carried(uint16_t item, void *user) {
    const ReHost *host = user;
    return RE_HOST_HAS(host, ammo_carried) && host->ammo_carried(item) > 0;
}
static void api_battle_foe_died(uint8_t slot) {
    if (!battle_current() || !pe_re_battle_foe_died(battle(), slot) || !s_session.game) return;
    const ReHost *host = re_host();
    const char *game = s_session.game->game;
    const int points = pe_re_kill_points(game, api_battle_foe_kind(slot));
    if (points > 0 && RE_HOST_HAS(host, add_points)) host->add_points((unsigned)points);
    PeReDrop drop;
    if (!RE_HOST_HAS(host, ammo_carried) || !RE_HOST_HAS(host, give_drop)) return;
    s_drop_rng ^= s_session_serial * 0x9E3779B9u;
    if (!pe_re_drop_roll_game(game, &s_drop_rng, drop_carried, (void *)host, &drop)) return;
    const int given = host->give_drop(drop.item, drop.rounds);
    pe_mod_log("pe_re_play", "drop: kill in slot %u dropped %u of item 0x%02X%s", (unsigned)slot,
               (unsigned)drop.rounds, (unsigned)drop.item, given > 0 ? "" : " (refused: full or no gun for it)");
}
/* The pad's motors off and the memo of Aya's state and its cues cleared: a battle's start and end */
static void battle_cues_off(void) {
    const ReHost *host = re_host();
    if (s_battle_rumbling && RE_HOST_HAS(host, rumble)) host->rumble(0, 0);
    pe_re_rumble_clear(&s_battle_rumble);
    s_battle_rumbling = 0, s_react_state = -1, s_react_frames = 0;
    memset(&s_cue_memo, 0, sizeof s_cue_memo);
    memset(&s_react_memo, 0, sizeof s_react_memo);
    s_react_memo.lie_step = -1;
}
static void api_battle_end(int escaped) {
    battle_cues_off();
    if (battle_current()) pe_re_battle_end(battle(), &s_session, escaped);
}
static int api_battle_target_order(uint8_t *slots, int max) {
    return battle_current() ? pe_re_battle_target_order(battle(), slots, max) : 0;
}
static int api_battle_encounter_allowed_for(uint8_t slot) {
    return s_playing ? pe_re_battle_encounter_allowed_for(battle(), &s_session, slot) : 1;
}
static void api_battle_settings(double seconds, double distance, int halve) {
    PeReBattle *b = battle();
    b->settings.seconds = seconds, b->settings.distance = distance, b->settings.halve_on_repeat = halve;
}
static int api_battle_point(int to_room, double x, double z, double *out_x, double *out_z) {
    const ReHost *host = re_host();
    if (host->struct_size < offsetof(ReHost, battle_point) + sizeof host->battle_point || !host->battle_point) return -1;
    return host->battle_point(to_room, x, z, out_x, out_z);
}

static void api_battle_mark(int id, int kind, double x, double z) {
    const ReHost *host = re_host();
    if (host->struct_size >= offsetof(ReHost, battle_mark) + sizeof host->battle_mark && host->battle_mark)
        host->battle_mark(id, kind, x, z);
}

static double api_enemy_walk_speed(uint8_t slot) {
    if (!s_playing) return 0;
    for (int i = 0; i < s_nenemies; i++)
        if (s_enemies[i].slot == slot) return pe_re_session_walk_speed(&s_session, &s_enemies[i]);
    return 0;
}

static unsigned s_games_started;
static unsigned api_games_started(void) { return s_games_started; }
static const char *api_playing_game(void) { return s_playing && s_session.game ? s_session.game->game : NULL; }
static int api_weapon_role(const void *weapon) {
    const ReHost *host = re_host();
    return s_playing && RE_HOST_HAS(host, weapon_role) ? host->weapon_role(weapon) : PE_RE_WEAPON_DEFAULT;
}
static int api_weapon_item(const void *weapon) {
    const ReHost *host = re_host();
    return s_playing && RE_HOST_HAS(host, weapon_item) ? host->weapon_item(weapon) : 0;
}
static void api_battle_bolt(double x0, double z0, double x1, double z1, int frames) {
    const ReHost *host = re_host();
    if (s_playing && RE_HOST_HAS(host, battle_bolt) && host->battle_bolt) host->battle_bolt(x0, z0, x1, z1, frames);
}
static int api_battle_foe_kind(uint8_t slot) {
    for (int i = 0; s_playing && i < s_nenemies; i++)
        if (s_enemies[i].slot == slot) return s_enemies[i].kind;
    return -1;
}

static int reaction_length(void *ctx, const char *asset, unsigned move) {
    (void)ctx;
    return pe_re_session_asset_frames(&s_session, asset, move);
}
static void end_reaction(void) {
    if (!s_reaction_live) return;
    s_reaction_live = 0;
    const ReHost *host = re_host();
    if (RE_HOST_HAS(host, set_player_clip)) host->set_player_clip(NULL, 0, 0, 0, 0, 0);
}
/* The sounds, shakes and blood the game starts for Aya's state now (pe_re_feedback.c) */
typedef struct { int sounds, silent, shakes, blood; } CueCount;
static CueCount battle_cues(const PeRePlayerState *st, int kind) {
    const PeReCue *due[32];                 /* RE2's longest kill starts 16 at once */
    CueCount count = {0};
    const int n = pe_re_cues_due(s_session.game->game, st, kind, &s_cue_memo, due, 32);
    for (int i = 0; i < n; i++) {
        const PeReCue *c = due[i];
        if (c->what == PE_RE_CUE_SOUND) {
            char ids[8][48];
            const unsigned waves = pe_re_session_enemy_sound(&s_session, (unsigned)c->bank, (unsigned)c->a, ids);
            for (unsigned k = 0; k < waves; k++) pe_re_music_sfx(ids[k]);
            ++*(waves ? &count.sounds : &count.silent);
        } else if (c->what == PE_RE_CUE_SHAKE) {
            pe_re_rumble_start(&s_battle_rumble, c->a, c->b, c->c, c->d, c->e);
            ++count.shakes;
        } else if (c->what == PE_RE_CUE_BLOOD) {
            api_battle_effect(s_aya_x, s_aya_z, c->b, (uint32_t)c->a, 0);
            ++count.blood;
        }
    }
    return count;
}

/* One line each time an enemy takes hold of Aya, strikes her or kills her: what she plays and what goes
 * with it, so a missing clip or sound shows in the log (tests/re2_aya_hits.py reads these). */
static void log_reaction(const PeRePlayerState *st, int kind, const PeRePlayerClip *clip, CueCount c) {
    static const char *const names[] = {"free", "held", "let go", "killed while held", "killed", "struck"};
    char shown[PE_IMP_ID_MAX + 16] = "no clip";
    if (clip) snprintf(shown, sizeof shown, "%s move %u", clip->asset, clip->move);
    pe_mod_log(MOD_ID, "player %s by 0x%02X (move %d, %s): %s; sounds %d, silent %d, shakes %d, blood %d",
               st->state >= 0 && st->state < (int)(sizeof names / sizeof *names) ? names[st->state] : "?",
               kind < 0 ? 0u : (unsigned)kind,
               st->struct_size >= offsetof(PeRePlayerState, blow) + sizeof st->blow ? st->blow : -1,
               st->behind ? "behind" : "front", shown, c.sounds, c.silent, c.shakes, c.blood);
}

/* The battle tells how Aya stands (held, let go, struck, killed); the game's own rules pick her clip
 * (pe_re_reaction.c), which the host plays on her, and the sounds, shakes and blood that go with it
 * (pe_re_feedback.c). 1 while a clip shows. */
static int api_battle_player_state(const PeRePlayerState *st) {
    const ReHost *host = re_host();
    if (!st || !battle_current() || !s_session.game ||
        st->struct_size < offsetof(PeRePlayerState, frames) + sizeof st->frames) {
        end_reaction();
        return 0;
    }
    PeReReactFoe foe = {-1, 0, 0, NULL};
    char room_moves[PE_IMP_ID_MAX];         /* the room's own moves for the player, where it has them */
    if (!pe_re_session_player_room_move(&s_session, room_moves, sizeof room_moves)) foe.room_moves = room_moves;
    for (int i = 0; st->foe_slot >= 0 && i < s_nenemies; i++)
        if (s_enemies[i].slot == st->foe_slot) {
            foe.kind = s_enemies[i].kind, foe.type = s_enemies[i].behaviour;
            if (s_enemies[i].slot < 16 && s_session.run.works[2 + s_enemies[i].slot][PE_RE_MEMBER_ID])
                foe.model = pe_re_scd_clip_model(&s_session.run, s_enemies[i].slot, PE_RE_CLIP_SUB1);
            break;
        }
    if (st->state != s_react_state || st->frames < s_react_frames) {   /* a state begins */
        memset(&s_react_memo, 0, sizeof s_react_memo);
        s_react_memo.lie_step = -1;
    }
    const int begins = st->state != PE_RE_PLAYER_FREE && st->frames == 0;
    s_react_state = st->state, s_react_frames = st->frames;
    const CueCount cues = battle_cues(st, foe.kind);
    if (!RE_HOST_HAS(host, set_player_clip)) return 0;
    const unsigned player = s_session.player_id ? (unsigned)s_session.player_id : s_session.player;
    PeRePlayerClip clip;
    if (!pe_re_player_reaction_ex(s_session.game->game, st, &foe, player, reaction_length, NULL, &s_react_memo,
                                  &clip)) {
        if (begins) log_reaction(st, foe.kind, NULL, cues);
        end_reaction();
        return 0;
    }
    if (begins) log_reaction(st, foe.kind, &clip, cues);
    host->set_player_clip(clip.asset, clip.move, player, clip.frame, clip.loop, 0);
    s_reaction_live = 1;
    return 1;
}

static int api_battle_foe_life_percent(uint8_t slot) {
    const int kind = api_battle_foe_kind(slot);
    return kind < 0 ? 100 : pe_re_session_life_percent(&s_session, (unsigned)kind);
}

static void refresh_battle_actors(void) {
    PeReEnemyPlacement enemies[PE_RE_ENEMIES_MAX];
    const int count = pe_re_session_enemies(&s_session, enemies, PE_RE_ENEMIES_MAX);
    report_bystanders(battle(), enemies, count);
}

static void api_battle_reject(uint8_t slot) {
    if (battle_current() && pe_re_battle_reject(battle(), slot)) refresh_battle_actors();
}

static void api_battle_handoff(uint8_t slot, int ready) {
    if (battle_current() && pe_re_battle_handoff(battle(), slot, ready)) refresh_battle_actors();
}

static void api_battle_noise(double x, double z) {
    if (battle_current() && s_battle_paused) pe_re_battle_noise(battle(), x, z);
}

static unsigned api_attack_gap(void) {
    const PeReBattle *b = battle();
    if (!b->rules || b->boss_fight) return 0;
    const PeReCombatTuning *t = pe_re_tuning_active(b->rules->game);
    return t && t->attack_gap_ticks ? t->attack_gap_ticks : b->rules->attack_gap;
}

static int foe_is_boss_kind(const char *game, int kind) {
    const PeReGamePack *pack = pe_re_game_pack(game);
    return kind >= 0 && pack && pack->boss_kind && pack->boss_kind(kind);
}

static int foe_is_decap_kind(const char *game, int kind) {
    const PeReGamePack *pack = pe_re_game_pack(game);
    return kind >= 0 && pack && pack->decap_kind && pack->decap_kind(kind);
}

static void api_battle_foe_tuning(uint8_t slot, int base_hp, int base_exp, int *out_hp, int *out_exp) {
    if (!s_playing || !s_session.game) {
        if (out_hp) *out_hp = base_hp;
        if (out_exp) *out_exp = base_exp;
        return;
    }
    const char *game = s_session.game->game;
    const int kind = api_battle_foe_kind(slot);
    const int boss = battle()->boss_fight || foe_is_boss_kind(game, kind);
    const PeReCombatTuning *t = pe_re_tuning_active(game);
    const ReHost *host = re_host();
    const int level = RE_HOST_HAS(host, player_level) ? host->player_level() : 0;
    pe_re_tuning_enemy_stats_at(t, s_session.stage, boss, level, base_hp, base_exp, out_hp, out_exp);
    const float band = pe_re_tuning_band_scale(t, s_session.stage, level);
    if (band < 1.0f)   /* the disc rows for the level band read this */
        pe_mod_log("pe_re_play", "band: level %d in stage %u, under the band: enemy HP x%.2f", level,
                   s_session.stage + 1, (double)band);
}

static uint32_t s_hs_rng = 0x5EED1234u;
static unsigned hs_next_100(void) {
    uint32_t x = s_hs_rng ? s_hs_rng : 0x5EED1234u;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    s_hs_rng = x;
    return x % 100u;
}

static int api_battle_headshot(uint8_t slot, int weapon_class, int cur_hp, int max_hp,
                               int base_damage, int *out_headshot, int *out_decap) {
    if (!s_playing || !s_session.game || base_damage <= 0) {
        if (out_headshot) *out_headshot = 0;
        if (out_decap) *out_decap = 0;
        return base_damage;
    }
    const char *game = s_session.game->game;
    const int kind = api_battle_foe_kind(slot);
    const int boss = battle()->boss_fight || foe_is_boss_kind(game, kind);
    const int decap_ok = foe_is_decap_kind(game, kind);
    const PeReCombatTuning *t = pe_re_tuning_active(game);
    return pe_re_tuning_eval_headshot(t, weapon_class, boss, decap_ok, cur_hp, max_hp,
                                      hs_next_100(), hs_next_100(), base_damage, out_headshot, out_decap);
}

static unsigned tuning_preset_count(void) { return (unsigned)pe_re_tuning_preset_count(); }
static const char *tuning_preset_name(unsigned i) { return pe_re_tuning_preset_name((int)i); }

static unsigned api_session_id(void) { return s_playing ? s_session_serial : 0; }

static uint32_t api_field_ready(void) {
    return s_playing && s_room_reported && !s_battle_paused ? battle()->field_ready : 0;
}

static const PeRePlayApi s_api = {
    sizeof s_api, api_room, api_defeated, pause_for_battle, resume_after_battle, api_defeated_slot, api_enemy_archive,
    api_enemy_room_move, encounter_position, encounter_reachable, encounter_boss, prepare_boss, api_canister_defeat,
    NULL, /* field movement is driven by the room, independently of encounter selection */
    api_battle_result, api_units_per_pe_unit, api_in_view, api_room_extent, api_vram_reserved,
    api_battle_begin, api_battle_step, api_battle_foe_moved, api_battle_foe_died, api_battle_end,
    api_battle_target_order, api_battle_encounter_allowed_for, api_battle_settings, api_battle_point,
    api_battle_mark, api_enemy_walk_speed, api_games_started, api_playing_game, api_weapon_role, api_battle_foe_kind,
    api_battle_bolt, api_battle_foe_life_percent, api_battle_effect, api_weapon_item, api_battle_player_state, api_battle_reject, api_battle_noise, api_field_ready, api_attack_gap, api_battle_handoff,
    api_battle_foe_tuning, api_battle_headshot, api_session_id
};

/* The asset that holds a scene actor's direct clip. A person's routine and bank clips (SPL_SCE.C) come
 * from one move set of its model, numbered as the game numbers it ("<enemy>/own", "/sub0", "/sub1",
 * pe_src_re2_emd.c), or for a Model_type 0x40 person's own bank the player's moves (EM_SET.C shares
 * the player's pKan_t_ptr). A sub bank may be another model's (clip_kind: Model_type 0x80, or a grab's
 * hand-over). Every other clip reads the room's moves (Rbj_set), as before. */
static void scene_clip_asset(PeReSceneActor *a) {
    static const char *const k_set[] = {"", "own", "sub0", "sub1"};
    a->bank[0] = 0;
    if (a->room_clip || a->clip_bank < PE_RE_CLIP_OWN || a->clip_bank > PE_RE_CLIP_SUB1) {
        pe_re_session_enemy_room_move(&s_session, a->slot, a->bank, sizeof a->bank);
    } else if (a->clip_bank == PE_RE_CLIP_OWN && a->own_from_player) {
        const unsigned player = s_session.player_id ? (unsigned)s_session.player_id : s_session.player;
        const PeReGamePack *pack = pe_re_session_pack(&s_session);
        if (pack && pack->player_moves) pack->player_moves(player, a->bank, sizeof a->bank);
    } else {
        snprintf(a->bank, sizeof a->bank, "%s:enemy/em%02x/%s", s_session.game ? s_session.game->game : "",
                 a->clip_kind ? a->clip_kind : a->kind, k_set[a->clip_bank]);
    }
}

/* RE2 draws a character only in the shown camera's own area (Joint_trans2): the rest wait out of view. */
static void hide_outside_camera(const ReHost *host, const PeReEnemyPlacement *placements, int n) {
    PeReSceneActor actors[16];
    const int count = pe_re_scd_scene_actors(&s_session.run, actors, 16);
    const int camera = pe_re_session_picture_camera(&s_session);
    uint32_t hidden = 0;
    for (int i = 0; i < n; i++) {
        double x = placements[i].x, z = placements[i].z;
        for (int a = 0; a < count; a++)                    /* a script moving it: where it stands now */
            if (actors[a].slot == placements[i].slot && actors[a].kind == placements[i].kind)
                x = actors[a].x, z = actors[a].z;
        if (placements[i].slot < 32 && !pe_re_in_camera_area(s_session.logic, &s_session.run, camera, x, z))
            hidden |= 1u << placements[i].slot;
        /* and those whose own code has them out of sight (an arm still in its wall) */
        if (placements[i].slot < 16 && (s_session.run.em_hidden & (1u << placements[i].slot)))
            hidden |= 1u << placements[i].slot;
    }
    host->set_hidden_actors(hidden);      /* host: set_hidden_actors checked by the caller */
}

static void report_enemies(void) {
    PeReEnemyPlacement placements[PE_RE_ENEMIES_MAX];
    const int fresh = !s_room_reported;
    if (fresh) {
        pe_re_battle_init(battle());
        if (RE_HOST_HAS(re_host(), battle_bystanders)) re_host()->battle_bystanders(0, 0);
    }
    const int n = pe_re_session_enemies(&s_session, placements, PE_RE_ENEMIES_MAX);
    const ReHost *host = re_host();
    if (host->struct_size >= offsetof(ReHost, set_mask_groups) + sizeof host->set_mask_groups &&
        host->set_mask_groups && (unsigned)pe_re_session_picture_camera(&s_session) < PE_RE_PRI_CAMERAS)
        host->set_mask_groups(s_session.progress.flags.bits[PE_RE_FG_PRI + pe_re_session_picture_camera(&s_session)]);
    if (host->struct_size >= offsetof(ReHost, set_scene_actors) + sizeof host->set_scene_actors &&
        host->set_scene_actors) {
        PeReSceneActor actors[16];
        const int count = pe_re_scd_scene_actors(&s_session.run, actors, 16);
        for (int i = 0; i < count; i++)
            if (actors[i].direct) scene_clip_asset(&actors[i]);
        host->set_scene_actors(actors, count);
    }
    if (RE_HOST_HAS(host, set_hidden_actors)) hide_outside_camera(host, placements, n);
    report_effects();
    if (!fresh && n == s_nenemies && pe_re_enemy_lists_equal(s_enemies, placements, n)) return;
    int roster_changed = fresh || n != s_nenemies;
    for (int i = 0; !roster_changed && i < n; i++)
        if (s_enemies[i].slot != placements[i].slot || s_enemies[i].kind != placements[i].kind) roster_changed = 1;
    memcpy(s_enemies, placements, (size_t)n * sizeof *placements);
    s_nenemies = n, s_room_reported = 1;
    host->set_placements(s_enemies, n);
    PeReRoomEvent e;
    if (api_room(&e)) return;
    e.fresh = fresh;
    pe_event_emit(fresh ? s_room_event : s_enemies_event, &e);
    if (n && roster_changed)
        pe_mod_log(MOD_ID, "%s %x-%02X: %d enemies placed (first: kind 0x%02X at %d,%d)", fresh ? "room" : "updated",
                   (unsigned)s_session.stage + 1, (unsigned)s_session.room, n, s_enemies[0].kind, s_enemies[0].x,
                   s_enemies[0].z);
}

static void text_enemies(char *out, unsigned size) {
    PeReRoomEvent room;
    if (api_room(&room)) { snprintf(out, size, "-"); return; }
    if (!s_nenemies) { snprintf(out, size, "None placed here."); return; }
    int at = snprintf(out, size, "%d placed (reported for fights):", s_nenemies);
    for (int i = 0; i < s_nenemies && at > 0 && (unsigned)at < size; i++)
        at += snprintf(out + at, size - (unsigned)at, " 0x%02X", s_enemies[i].kind);
}

static void text_enemy_movement(char *out, unsigned size) {
    PeReRoomEvent room;
    if (api_room(&room) || !room.count) { snprintf(out, size, "-"); return; }
    static const char *const states[] = {
        "waiting", "scripted", "family unsupported", "inactive", "different floor",
        "out of range", "within attack range", "blocked", "moving",
        "variant unsupported", "prone or rising", "corpse", "feeding"
    };
    int at = snprintf(out, size, "%d placed.", s_nenemies);
    for (int i = 0; i < s_nenemies && at > 0 && (unsigned)at < size; i++) {
        const PeReEnemyPlacement *enemy = &s_enemies[i];
        const unsigned slot = enemy->slot;
        if (s_enemy_debug_slot >= 0 && slot != (unsigned)s_enemy_debug_slot) continue;
        const unsigned state = slot < 16 ? s_session.enemy_state[slot] : PE_RE_ENEMY_UNCHECKED;
        const int routine = slot < 16 ? s_session.run.works[2 + slot][PE_RE_MEMBER_ROUTINE0] : -1;
        const int command = slot < 16 ? s_session.run.works[2 + slot][PE_RE_MEMBER_ROUTINE1] : -1;
        at += snprintf(out + at, size - (unsigned)at, " Slot %u EM%02X type %04X routine %d/%d at %d,%d: %s.",
                       slot, enemy->kind, enemy->behaviour, routine, command, enemy->x, enemy->z, states[state]);
        if (s_enemy_debug_slot >= 0 && slot < 16 && s_session.run.scene[slot].active &&
            at > 0 && (unsigned)at < size)
            at += snprintf(out + at, size - (unsigned)at, " Script clip %u, frame %u.",
                           s_session.run.scene[slot].move, s_session.run.scene[slot].elapsed);
        if (s_enemy_debug_slot >= 0 && slot < PE_RE_ENEMIES_MAX && at > 0 && (unsigned)at < size) {
            const PeReActorDestination *dest = &s_session.run.enemy_dest[slot];
            if (dest->moving) at += snprintf(out + at, size - (unsigned)at, " Script destination %d,%d.",
                                             dest->x, dest->z);
            if (s_session.run.actor_stopped[2 + slot] && at > 0 && (unsigned)at < size)
                snprintf(out + at, size - (unsigned)at, " Script paused.");
        }
    }
}

/* ---- the pocket and the item box ---- */
static const char *const k_yes_no[2] = {"Yes", "No"};
enum { PICK_NONE, PICK_MENU, PICK_SAVE, PICK_COMPUTER, PICK_ALLIGATOR, PICK_QUESTION, PICK_WORD, PICK_PICKUP };
/* A typewriter save: the ribbon is used when she says yes; PE's own save screen opens on the next
 * free frame (as its save phones' script opcode opens it); backing out without a save gives the
 * ribbon back once the room is up again. */
enum { TYPE_NONE, TYPE_OPEN, TYPE_SCREEN };
static int s_typing, s_typed;
static int s_pick;

/* What a room's scripts put up: said, or asked with the game's answers (the scripts wait on the answer).
 * With no box to ask in, the first answer is taken, as the game's cursor starts there. */
static void say_or_ask(void) {
    const PeReQuestion *q = &s_session.question;
    if (!q->asks || !s_session.run.asking) { say(s_session.said); return; }
    if (re_host()->choose(s_session.said, q->answer, q->count, 0)) { s_pick = PICK_QUESTION; return; }
    pe_toast(s_session.said);
    pe_re_session_answer(&s_session, 0);
}

/* A word a computer asks for (PE_RE_COMPUTER_TYPE), typed on a keyboard drawn with the host's chooser:
 * a letter or digit at a time, Delete takes one back, Enter gives it to the computer; backing out
 * leaves the computer as it was. */
enum { WORD_KEYS_TYPED = 36, WORD_KEY_DELETE = 36, WORD_KEY_ENTER = 37, WORD_KEYS = 38 };
static char s_word[24];
static int s_word_key;
static void ask_word(void) {
    static char keys[WORD_KEYS_TYPED][2];
    static const char *labels[WORD_KEYS];
    for (int i = 0; i < WORD_KEYS_TYPED; i++)
        keys[i][0] = (char)(i < 26 ? 'A' + i : '0' + i - 26), keys[i][1] = 0, labels[i] = keys[i];
    labels[WORD_KEY_DELETE] = "Delete", labels[WORD_KEY_ENTER] = "Enter";
    char title[sizeof s_session.said + sizeof s_word + 4];
    snprintf(title, sizeof title, "%s\n> %s", s_session.said, s_word);
    if (re_host()->choose(title, labels, WORD_KEYS, s_word_key)) { s_pick = PICK_WORD; return; }
    say(s_session.said);                                    /* no box to type in: it only says so */
}
/* What a computer did: said, asks to use an item, or asks for a word. */
static void computer_said(PeReComputer c) {
    if (c == PE_RE_COMPUTER_TYPE) { s_word[0] = 0, s_word_key = 0; ask_word(); }
    else if (c == PE_RE_COMPUTER_ASK) { if (re_host()->choose(s_session.said, k_yes_no, 2, 0)) s_pick = PICK_COMPUTER; }
    else say(s_session.said);
}

static int prepare_boss(uint8_t slot) {
    const PeReBattleRules *rules = pe_re_battle_rules(s_session.game ? s_session.game->game : NULL);
    PeReBossFight fight;
    if (!rules || !rules->boss || !rules->boss(&s_session, &fight) || fight.lead.slot != slot)
        return PE_RE_BOSS_STANDARD;
    if (!fight.needs_choice) return fight.effect;
    static const char *const choices[] = {"Fight directly", "Release the gas canister"};
    if (!re_host()->choose("The Alligator is coming.", choices, 2, 0)) return PE_RE_BOSS_STANDARD;
    s_pick = PICK_ALLIGATOR;
    pe_mod_log("pe_re_play", "Alligator: approach choice opened");
    return PE_RE_BOSS_WAIT;
}

static int encounter_position(double *x, double *z, int *floor) {
    const ReHost *host = re_host();
    if (!s_playing || s_battle_paused || !host->room_active() || !host->field_free() ||
        pe_re_door_busy() || host->dialogue_busy() || host->native_menu_active() ||
        s_typing != TYPE_NONE || s_climbing || scene_locked() || s_pick != PICK_NONE) return -1;
    int facing;
    host->player_pose(x, z, &facing);
    *floor = host->player_floor();
    return 0;
}

static int encounter_reachable(double x, double z, double target_x, double target_z) {
    const ReHost *host = re_host();
    const double dx = target_x - x, dz = target_z - z;
    const int steps = (int)(fmax(fabs(dx), fabs(dz)) / 220) + 2;
    for (int i = 1; i < steps; i++)
        if (host->position_blocked(x + dx * i / steps, z + dz * i / steps)) return 0;
    return 1;
}

static void advance_enemies(double x, double z, int floor) {
    const ReHost *host = re_host();
    if (!s_room_reported || host->struct_size < offsetof(ReHost, room_collision) + sizeof host->room_collision ||
        !host->room_collision) return;
    /* Update the live snapshot for the renderer and encounter selector without treating
     * locomotion as an authored placement event. */
    PeReBattle *b = battle();
    const PeReBattleRules *rules = pe_re_battle_rules(s_session.game->game);
    b->reachable = encounter_reachable;
    const uint32_t alerts = pe_re_battle_field(b, &s_session, rules, s_enemies, s_nenemies, x, z, floor);
    if (RE_HOST_HAS(host, battle_bystanders)) host->battle_bystanders(0, alerts);
    if (pe_re_session_chase_field(&s_session, host->room_collision(), s_enemies, s_nenemies,
                                  x, z, floor, b->investigating, b->sound_x, b->sound_z,
                                  rules ? rules->alert_radius : 0))
        host->set_placements(s_enemies, s_nenemies);
}

static void show_caption(int on);
static int pause_for_battle(void) {
    if (!s_playing) return 0;
    if (s_battle_paused || s_movie_playing || s_session.run.movie_request || !re_host()->room_active() || !re_host()->field_free() ||
        pe_re_door_busy() || re_host()->dialogue_busy() || s_typing != TYPE_NONE) return -1;
    re_host()->player_pose(&s_session.x, &s_session.z, &s_session.facing);
    s_session.floor = re_host()->player_floor();
    s_battle_paused = 1;
    show_caption(0);
    battle_owned();
    s_trip_out = 1, s_trip_out_frames = 0;
    pe_re_music_suspend();
    /* the battle plays in front of this room: with a backdrop the room stays up until the battle has
     * it (a battle started in place never leaves it); a PE room's load hides it anyway */
    if (!re_host()->arm_backdrop || !re_host()->release_backdrop || !re_host()->arm_backdrop()) re_host()->hide_room();
    snprintf(s_status, sizeof s_status, "Paused for battle.");
    return 1;
}

static PeReInvState s_inv = {.session_generation = 1, .revision = 1};
static PeReMenu s_menu;
static PeReMenuPage s_menu_page;
static PeReUiFrame s_ui_frame;
static int s_ui_rich;
static int s_native_menu_was_up;
static void hide_rich_ui(void);

/* Whatever a battle left on the host taken off: Aya's clip, the pad's motors, the battle recovery
 * menu, the held room (its bystanders and backdrop). One way for every end: the battle's own, a Stop,
 * a loaded save, a session's end. */
static void battle_leave(void) {
    end_reaction();
    battle_cues_off();
    if (s_ui_rich && pe_re_menu_screen(&s_menu) == PE_RE_SCREEN_BATTLE_RECOVERY) {
        pe_re_menu_close_all(&s_menu);
        hide_rich_ui();
        s_pick = PICK_NONE;
    }
    if (!s_battle_paused) return;
    s_battle_paused = 0;
    if (RE_HOST_HAS(re_host(), battle_bystanders)) re_host()->battle_bystanders(0, 0);
    if (re_host()->release_backdrop) re_host()->release_backdrop();
}

static void resume_after_battle(void) {
    s_trip_out = 0;                    /* the trip is over, whichever session it began in */
    if (!battle_current()) return;     /* one from before a Stop: nothing of this session's to resume */
    const int paused = s_battle_paused;
    battle_leave();
    if (!paused) return;
    snprintf(s_status, sizeof s_status, "Room %x-%02X, camera %d.", (unsigned)s_session.stage + 1,
             (unsigned)s_session.room, s_session.camera);
    s_cross_held = s_square_held = 1;
    s_session.key = s_session.key_trg = 0;
}
static int on_committed(void *ctx, void *user) {   /* a card save was written: a typewriter's counts */
    (void)ctx, (void)user;
    if (s_typing == TYPE_SCREEN) s_typed = 1;
    return 0;
}
static uint16_t s_use_here;                       /* testing: the item the last place to use one takes */
static int s_map_hint_pending;
static uint32_t s_map_hint_target;

static const PeReItemRules *active_item_rules(void) {
    return s_session.game ? pe_re_item_rules(s_session.game->game) : NULL;
}

/* what a typewriter save takes (RE2's Ink Ribbon), 0: saves take nothing, and its name */
static uint16_t save_token(void) {
    const PeReItemRules *rules = active_item_rules();
    return rules ? rules->save_token_item : 0;
}
static const char *save_token_name(void) {
    const PeReItemRules *rules = active_item_rules();
    return rules && rules->save_token_name ? rules->save_token_name : "save item";
}
static unsigned save_tokens_held(void) {
    unsigned n = 0;
    for (int i = 0; i < s_session.progress.held; ++i)
        if (s_session.progress.pocket[i].item == save_token()) n += s_session.progress.pocket[i].count;
    return n;
}

static void on_map_hint(unsigned map) {
    s_map_hint_pending = 1;
    s_map_hint_target = map < 7 ? map : s_session.stage;
}

static void open_title(void);
static void stop(void);
static void update_crash_note(int force);
static void bug_report(void);
static int s_report_pending;
static void request_bug_report(void) { if (s_playing) s_report_pending = 4; else bug_report(); }
static void unstick_scene(void) {
    char report[600];
    const int ended = pe_re_session_unstick(&s_session, report, sizeof report);
    pe_mod_log("pe_re_play", "unstick: %s", report);
    snprintf(s_status, sizeof s_status, ended ? "Scene ended (%d tasks); see pe_mods.log for where it stuck." :
             "No scene was running; controls released.", ended);
    pe_toast(s_status);
}
static void resume(void);
static int load_checkpoint(void);

static const char *host_game_name(void) {
    const ReHost *h = re_host();
    return RE_HOST_HAS(h, game) && h->game->name ? h->game->name : "the host game";
}

static int menu_rounds(PeReMenuRound *out, int max) {
    const ReHost *host = re_host();
    if (!s_session.game || !RE_HOST_HAS(host, round_entries) || !host->round_entries) return 0;
    ReRoundEntry raw[8];
    const int cap = max > 8 ? 8 : max;
    const int n = host->round_entries(s_session.game->game, raw, cap);
    const int k = n < 0 ? 0 : n > cap ? cap : n;
    for (int i = 0; i < k; i++)
        out[i] = (PeReMenuRound){raw[i].item, raw[i].count, (uint8_t)raw[i].loaded};
    return k;
}

static void hide_rich_ui(void) {
    if (s_ui_rich) {
        const ReHost *h = re_host();
        if (RE_HOST_HAS(h, ui_hide)) h->ui_hide();
        s_ui_rich = 0;
    }
}

/* The voice line's subtitle; a message box, a menu or a fight has the screen to itself. */
static void show_caption(int on) {
    const ReHost *h = re_host();
    if (!RE_HOST_HAS(h, caption_show)) return;
    const int up = on && s_playing && s_session.caption.text[0] && !s_battle_paused && !s_ui_rich && !h->dialogue_busy();
    h->caption_show(up ? s_session.caption.text : NULL);
}

static void hide_field_prompt(void) {
    const ReHost *h = re_host();
    if (RE_HOST_HAS(h, prompt_show)) h->prompt_show(NULL);
}

static int s_items_left;     /* the menu's "Items left": say when a room still has some */
static int s_confirm_pickups; /* the menu's "Ask before taking" */
static int s_prompts = 1;     /* the menu's "Button prompts" */
static int s_map_keys = 1;   /* the menu's "Keys on the map": name the key a tried door needs */
static int s_map_pictures;                        /* the maps are imported: looked up as a menu opens */

static PeReDocs s_docs;                           /* the readable files, looked up as a menu opens */

/* As a menu opens: the files, whether the maps are imported, and the tables that put their rooms in place, which
 * nothing else may have read yet. */
static void look_for_map(void) {
    if (RE_HOST_HAS(re_host(), ui_present)) pe_re_docs_read(&s_docs, s_session.store, s_session.game ? s_session.game->game : NULL);
    s_map_pictures = pe_re_map_art_there(s_session.store);
    pe_re_session_exe_tables(&s_session);
}

static int renamed_item(uint16_t item, char *out, size_t n) {
    return s_session.game ? pe_re_story_note_title(s_session.game->game, item, out, n) : -1;
}

static PeReMenuHostInfo make_menu_host_info(PeReMenuRound rounds[8]) {
    const ReHost *h = re_host();
    return (PeReMenuHostInfo){
        rounds, menu_rounds(rounds, 8), host_game_name(),
        (uint8_t)(RE_HOST_HAS(h, open_native_menu) != 0),
        (uint8_t)(RE_HOST_HAS(h, ui_present) && s_map_pictures),
        (uint8_t)(s_items_left != 0),
        s_docs.count ? &s_docs : NULL,
        (uint8_t)(s_map_keys != 0),
        pe_re_story_note
    };
}

static void present_menu(void) {
    PeReMenuRound rounds[8];
    const PeReMenuHostInfo hinfo = make_menu_host_info(rounds);
    pe_re_menu_build_frame(&s_menu, &s_inv, &s_session, active_item_rules(), &hinfo, &s_ui_frame);
    if (s_ui_frame.row_count <= 0) {
        const PeReScreenKind empty_kind = pe_re_menu_screen(&s_menu);
        pe_re_menu_close_all(&s_menu);
        hide_rich_ui();
        s_pick = PICK_NONE;
        if (empty_kind == PE_RE_SCREEN_BATTLE_RECOVERY) pe_toast("No recovery items carried.");
        else if (empty_kind == PE_RE_SCREEN_ITEM_BOX) say("The item box is empty, and so are your pockets.");
        else if (empty_kind == PE_RE_SCREEN_KEY_PICKER) say("You aren't carrying anything.");
        else say("Status: nothing carried.");
        return;
    }
    /* Prefer rich GPU overlay when the host supports it; fall back seamlessly to text dialogue. */
    const ReHost *h = re_host();
    if (RE_HOST_HAS(h, ui_present) && RE_HOST_HAS(h, ui_poll) && h->ui_present(&s_ui_frame)) {
        hide_field_prompt();
        s_ui_rich = 1;
        s_pick = PICK_MENU;
        return;
    }
    hide_rich_ui();
    if (!pe_re_menu_page_build(&s_menu, &s_ui_frame, RE_HOST_DIALOGUE_CHOICES, &s_menu_page)) {
        pe_re_menu_close_all(&s_menu);
        s_pick = PICK_NONE;
        return;
    }
    s_pick = re_host()->choose(s_ui_frame.title, s_menu_page.label_ptrs, s_menu_page.count, s_menu_page.initial_at)
             ? PICK_MENU : PICK_NONE;
    if (s_pick == PICK_NONE) pe_re_menu_close_all(&s_menu);
}

static void open_pocket(void) {
    pe_re_inv_touch(&s_inv);
    pe_re_menu_open_key_picker(&s_menu);
    present_menu();
}

static void open_status(int at) {
    (void)at;
    pe_re_inv_touch(&s_inv);
    look_for_map();
    pe_re_menu_open_status(&s_menu, 0);
    present_menu();
}

static void open_map(uint32_t stage, int from_status) {
    (void)from_status;
    pe_re_inv_touch(&s_inv);
    look_for_map();
    pe_re_menu_open_map(&s_menu, stage);
    present_menu();
}

static void open_pause(void) {
    pe_re_menu_open_pause(&s_menu);
    present_menu();
}

static void open_item_box(int at) {
    (void)at;
    pe_re_inv_touch(&s_inv);
    pe_re_menu_open_item_box(&s_menu);
    present_menu();
}

/* a zone the session hands over: the pocket, an item box, a typewriter */
static void zone_handed(void) {
    switch (s_session.zone.sce) {
    case PE_RE_ZONE_STATUS: open_pocket(); break;
    case PE_RE_ZONE_WINDOWS:                         /* a computer: says, asks to use a card or for a word */
        computer_said(pe_re_session_computer(&s_session, 0));
        break;
    case PE_RE_ZONE_ITEMBOX: open_item_box(0); break;
    case PE_RE_ZONE_SAVE: {
        if (!s_registered) say("Saving imported progress is unavailable in this host.");
        else if (save_token() && !pe_re_has(&s_session.progress, save_token())) {
            char line[96];
            snprintf(line, sizeof line, "There's a typewriter. With an %s you could record your progress.", save_token_name());
            say(line);
        } else {
            char prompt[80];
            if (save_token()) snprintf(prompt, sizeof prompt, "Use an %s to save? (%u left)", save_token_name(), save_tokens_held());
            else snprintf(prompt, sizeof prompt, "Save your progress?");
            if (re_host()->choose(prompt, k_yes_no, 2, 0))
                s_pick = PICK_SAVE;
        }
        break;
    }
    default: break;
    }
    pe_mod_log("pe_re_play", "zone %u kind %u", (unsigned)s_session.zone.id, (unsigned)s_session.zone.sce);
}

/* a choice made in the band */
static int keep_progress(void);

static void handle_menu_event(const PeReMenuEvent *ev) {
    switch (ev->kind) {
    case PE_RE_MENU_EV_SAY:
        if (ev->text[0]) say(ev->text);
        break;
    case PE_RE_MENU_EV_STATUS:
        if (ev->text[0]) snprintf(s_status, sizeof s_status, "%s", ev->text);
        break;
    case PE_RE_MENU_EV_LOAD_ROUND: {
        char text[160] = "", name[48];
        const ReHost *host = re_host();
        pe_re_item_name(s_session.items, (uint16_t)ev->param, name, sizeof name);
        if (RE_HOST_HAS(host, load_round) && host->load_round &&
            host->load_round(s_session.game->game, (uint16_t)ev->param, text, sizeof text))
            snprintf(text, sizeof text, "Loaded the %s.", name);
        say(text[0] ? text : "Those can't be loaded.");
        break;
    }
    case PE_RE_MENU_EV_PAUSE_UNSTICK:   unstick_scene(); break;
    case PE_RE_MENU_EV_PAUSE_REPORT:    request_bug_report(); break;
    case PE_RE_MENU_EV_PAUSE_LAST_ROOM:
        if (load_checkpoint()) say("There's no checkpoint for the last room yet.");
        else resume();
        break;
    case PE_RE_MENU_EV_PAUSE_TITLE:
        stop();
        s_resume = 0;
        s_title = TITLE_WAIT_FIELD;
        snprintf(s_status, sizeof s_status, "Opening the title menu...");
        break;
    case PE_RE_MENU_EV_PAUSE_QUIT:
        stop();
        snprintf(s_status, sizeof s_status, "Back in %s. Continue picks the RE game up again.", host_game_name());
        break;
    case PE_RE_MENU_EV_OPEN_NATIVE_MENU: {
        const ReHost *h = re_host();
        if (RE_HOST_HAS(h, open_native_menu) && h->open_native_menu((int)ev->param))
            s_native_menu_was_up = 1;
        break;
    }
    default: break;
    }
}

static void picked(void) {
    if (s_pick == PICK_MENU && s_ui_rich) {
        const ReHost *h = re_host();
        if (!RE_HOST_HAS(h, ui_poll)) { hide_rich_ui(); s_pick = PICK_NONE; pe_re_menu_close_all(&s_menu); return; }
        int delta = 0, pane = 0;
        const int input = h->ui_poll(&delta, &pane);
        if (input == PE_RE_UI_IN_NONE) return;
        PeReMenuRound rounds[8];
        const PeReMenuHostInfo hinfo = make_menu_host_info(rounds);
        PeReMenuEvent ev = {0};
        if (input == PE_RE_UI_IN_MOVE) {
            pe_re_menu_move_in_frame(&s_menu, &s_ui_frame, delta);
            present_menu();
            return;
        }
        if (input == PE_RE_UI_IN_PANE) {
            pe_re_menu_pane_in_frame(&s_menu, &s_ui_frame, pane);
            present_menu();
            return;
        }
        if (input == PE_RE_UI_IN_CONFIRM && pe_re_menu_confirm_in_frame(&s_menu, &s_ui_frame)) {
            present_menu();
            return;
        }
        if (input == PE_RE_UI_IN_CONFIRM) {
            pe_re_menu_select(&s_menu, &s_inv, &s_session, active_item_rules(), &hinfo, s_ui_frame.cursor, &ev);
        } else if (input == PE_RE_UI_IN_CANCEL) {
            pe_re_menu_cancel(&s_menu, &ev);
        }
        if (pe_re_menu_active(&s_menu)) {
            present_menu();
        } else {
            hide_rich_ui();
            s_pick = PICK_NONE;
            handle_menu_event(&ev);
        }
        return;
    }
    const int c = re_host()->dialogue_choice();
    if (c == -1 || s_pick == PICK_NONE) return;
    const int mode = s_pick;
    s_pick = PICK_NONE;
    if (mode != PICK_MENU) pe_re_menu_close_all(&s_menu);
    if (mode == PICK_ALLIGATOR) {
        s_session.run.alligator_chosen = 1;
        if (c == 1) pe_re_session_release_canister(&s_session);
        return;
    }
    if (mode == PICK_MENU) {
        PeReMenuRound rounds[8];
        const PeReMenuHostInfo hinfo = make_menu_host_info(rounds);
        PeReMenuEvent ev = {0};
        const int keep_open = pe_re_menu_page_pick(&s_menu, &s_menu_page, c, &s_inv, &s_session,
                                                   active_item_rules(), &hinfo, &ev);
        if (keep_open) {
            present_menu();
            return;
        }
        handle_menu_event(&ev);
        return;
    }
    if (mode == PICK_QUESTION) {                            /* the game takes no cancel: ask again */
        if (c >= 0 && !pe_re_session_answer(&s_session, c)) return;
        say_or_ask();
        return;
    }
    if (mode == PICK_WORD) {
        if (c < 0) return;                                  /* backed out: the computer is left */
        const size_t n = strlen(s_word);
        if (c == WORD_KEY_ENTER) { s_word_key = 0; computer_said(pe_re_session_computer_typed(&s_session, s_word)); return; }
        if (c == WORD_KEY_DELETE) { if (n) s_word[n - 1] = 0; }
        else if (c < WORD_KEYS_TYPED && n + 1 < sizeof s_word && (int)n < s_session.type_max)
            s_word[n] = (char)(c < 26 ? 'A' + c : '0' + c - 26), s_word[n + 1] = 0;
        s_word_key = c;
        ask_word();
        return;
    }
    if (c < 0) return;                                      /* backed out */
    if (mode == PICK_PICKUP) {
        if (c == 0 && pe_re_session_take_offered(&s_session) == PE_RE_SAID) {
            say_or_ask();
            snprintf(s_status, sizeof s_status, "%s", s_session.said);
        }
        s_session.offered = 0;
        return;
    }
    if (mode == PICK_COMPUTER) {
        if (c == 0 && pe_re_session_computer(&s_session, 1) == PE_RE_COMPUTER_DONE) say(s_session.said);
        return;
    }
    if (mode == PICK_SAVE) {
        if (c == 0) {
            if (!keep_progress()) say("Imported progress cannot be saved in this slot.");
            else if (!save_token() || !pe_re_lose(&s_session.progress, save_token(), 1)) s_typing = TYPE_OPEN, s_typed = 0;
        }
        return;
    }
}

/* The scripts' wall switches (sca_id_set) to the walker: after a tick, and again once a room's shown */
/* The weapon RE2 shows in the player's hand (STATUS.C St.Equip_item_id): what the player equips, or
 * what a script's Weapon_chg puts there even when it isn't carried, until the player picks another. */
static uint16_t s_hand_item, s_hand_seen = 0xFFFF;
static char s_hand_look[48];
static int s_door_skip;      /* the menu's door skip: doors cut straight to the next room */
static int s_tank;           /* the menu's tank controls: the source game's own walk (pe_re_tank.h) */
static int s_melee_look = 1;   /* the source game's melee weapon shown too (menu); off keeps the host's */
static int s_hand_hidden;   /* the host draws no weapon: a script's Weapon_chg 0 emptied the hand */

/* A script's Weapon_chg, for the playing game's weapons (re_host equip_weapon). */
static void equip_weapon(uint16_t item) {
    if (!s_session.game) return;
    re_host()->equip_weapon(s_session.game->game, item);   /* host: equip_weapon checked where it is handed on */
    s_hand_item = item, s_hand_seen = s_session.progress.equipped_weapon;
}

/* The source game's own model of the weapon in hand, drawn by the host (re_host hold_weapon_look). */
static void hand_look(void) {
    const ReHost *h = re_host();
    if (!RE_HOST_HAS(h, hold_weapon_look) || !s_session.game) return;
    const uint16_t equipped = s_session.progress.equipped_weapon;
    if (equipped != s_hand_seen) s_hand_item = equipped, s_hand_seen = equipped;
    uint16_t ammo = 0;
    for (unsigned k = 0; k < PE_RE_OWNED_WEAPONS; k++)
        if (s_hand_item && s_session.progress.weapons[k].item == s_hand_item) ammo = s_session.progress.weapons[k].ammo_item;
    char id[sizeof s_hand_look];
    const unsigned player = s_session.player_id > 0 ? (unsigned)s_session.player_id : s_session.player;
    pe_re_weapon_look_id(s_session.game->game, player, s_hand_item, ammo, id, sizeof id);
    if (!s_melee_look && pe_re_weapon_melee(s_session.game->game, s_hand_item)) id[0] = 0;   /* the host's own stays */
    if (!strcmp(id, s_hand_look)) return;
    snprintf(s_hand_look, sizeof s_hand_look, "%s", id);
    if (h->hold_weapon_look(id[0] ? id : NULL) && id[0])
        pe_mod_log("pe_re_play", "hand: %s isn't imported or no weapon looks are drawn; the host's own weapon stays", id);
}

/* RE2's empty hand (Weapon_chg 0) until the player picks a weapon: the host draws none in the field. */
static void hand_empty(void) {
    const ReHost *h = re_host();
    if (!RE_HOST_HAS(h, hand_empty) || !RE_HOST_HAS(h, hide_weapon)) return;
    const int empty = h->hand_empty() != 0;
    if (empty == s_hand_hidden) return;
    s_hand_hidden = empty;
    if (h->hide_weapon(empty) && empty)
        pe_mod_log("pe_re_play", "hand: emptied by the script, but the host can't hide its weapon");
}

static void hand_look_release(void) {
    const ReHost *h = re_host();
    if (s_hand_look[0] && RE_HOST_HAS(h, hold_weapon_look)) h->hold_weapon_look(NULL);
    if (s_hand_hidden && RE_HOST_HAS(h, hide_weapon)) h->hide_weapon(0);
    s_hand_look[0] = 0, s_hand_item = 0, s_hand_seen = 0xFFFF, s_hand_hidden = 0;
}

static int movie_black(void);
/* The scripts' screen fades and shake this frame, for the host to draw (or none). */
static void show_fades(int off) {
    const ReHost *h = re_host();
    for (unsigned i = 0; RE_HOST_HAS(h, screen_fade) && i < PE_RE_FADES; i++) {
        int blend;
        uint8_t rgb[3];
        if (!off && pe_re_scd_fade(&s_session.run, i, &blend, rgb)) h->screen_fade(i, blend, rgb[0], rgb[1], rgb[2]);
        else h->screen_fade(i, -1, 0, 0, 0);
    }
    if (RE_HOST_HAS(h, screen_shake)) {
        int dx = 0, dy = 0;
        if (off || !pe_re_scd_shake(&s_session.run, &dx, &dy)) dx = dy = 0;
        h->screen_shake(dx, dy);
    }
    if (RE_HOST_HAS(h, screen_scroll)) {                  /* Sce_scr_move: the picture down, pScrl above it */
        const uint8_t *above = NULL;
        int rows = off ? 0 : pe_re_scd_scroll(s_session.logic, &s_session.run, &above);
        if (!off && movie_black()) rows = 240, above = NULL;   /* Bg_mode 2: the whole picture black */
        h->screen_scroll(rows, rows ? above : NULL);
    }
    if (RE_HOST_HAS(h, screen_lines)) {
        static int16_t dx[PE_RE_LINES], dy[PE_RE_LINES];
        int any = 0;
        for (unsigned n = 0; !off && n < PE_RE_LINES; n++) {
            int x = 0, y = 0;
            if (pe_re_scd_screen_line(&s_session.run, n, &x, &y)) any = 1;
            dx[n] = (int16_t)x, dy[n] = (int16_t)y;
        }
        if (any) h->screen_lines(dx, dy);
        else h->screen_lines(NULL, NULL);
    }
    if (RE_HOST_HAS(h, rumble)) {
        int small = 0, large = 0;
        if (off || s_settings.vibration_off || !pe_re_scd_rumble(&s_session.run, &small, &large)) small = large = 0;
        h->rumble(small, large);
    }
    if (RE_HOST_HAS(h, set_shadows)) {
        if (off) {
            h->set_shadows(NULL, 0);
        } else {
            PeReActorShadow shadows[PE_RE_LOOK_ACTORS];
            int n = pe_re_scd_shadows(&s_session.run, shadows, PE_RE_LOOK_ACTORS);
            const int camera = pe_re_session_picture_camera(&s_session);
            int kept = 0;                                  /* a character out of the camera's area: */
            for (int i = 0; i < n; i++)                    /* no shadow either, as it isn't drawn */
                if (shadows[i].work == 0 ||
                    pe_re_in_camera_area(s_session.logic, &s_session.run, camera, shadows[i].x, shadows[i].z))
                    shadows[kept++] = shadows[i];
            n = kept;
            for (int i = 0; i < n; i++) {
                if (shadows[i].work == 0 && !s_session.run.looks.super[0]) {
                    const double yaw = s_session.cdir_y * (acos(-1.0) / 2048.0);
                    shadows[i].x = s_session.x + shadows[i].off_x * cos(yaw) + shadows[i].off_z * sin(yaw);
                    shadows[i].y = pe_re_session_height(&s_session);
                    shadows[i].z = s_session.z - shadows[i].off_x * sin(yaw) + shadows[i].off_z * cos(yaw);
                    shadows[i].dir = s_session.cdir_y;
                }
            }
            h->set_shadows(shadows, n);
        }
    }
    if (RE_HOST_HAS(h, set_room_light)) {
        PeReRoomLight light;
        if (!off && pe_re_scd_room_light(s_session.logic, &s_session.run, s_session.camera, &light))
            h->set_room_light(&light);
        else
            h->set_room_light(NULL);
    }
    if (RE_HOST_HAS(h, set_door_models)) {
        /* None in a room. In RE2 Door_model_set is a door file's command: its models are the door file's
         * own and are drawn only in the door's scene (DOOR.C Door_Trans), which pe_re_door plays. A room
         * script that ran one used to put a room object up as a stand-in, at the wrong place. */
        h->set_door_models(NULL, 0);
    }
    if (RE_HOST_HAS(h, set_part_fx)) {
        PeRePartFx fx[PE_RE_PART_FX_MAX];
        const int n = off ? 0 : pe_re_scd_part_fx(&s_session.run, fx, PE_RE_PART_FX_MAX);
        h->set_part_fx(n ? fx : NULL, n);
    }
    if (RE_HOST_HAS(h, set_mirror)) {
        const PeReMirror *m = (!off && s_session.run.looks.mirror.on) ? &s_session.run.looks.mirror : NULL;
        h->set_mirror(m);
    }
    if (RE_HOST_HAS(h, set_scene_objects)) {             /* the room's own models, by its game's rules */
        static PeReObjectFrame frame;
        if (off || !pe_re_objects_build(&s_session, &frame)) frame.count = frame.pieces = 0;
        h->set_scene_objects(frame.count ? frame.object : NULL, frame.count, frame.pieces ? frame.piece : NULL,
                             frame.pieces);
    }
}

static void apply_collision(int all) {
    if (!re_host()->set_collision_id || (!all && !s_session.run.sca_changed)) return;
    for (unsigned k = 0; k < 256; k++)
        if (s_session.run.sca_id[k]) re_host()->set_collision_id(k, s_session.run.sca_id[k] & 0xFF80u);
    s_session.run.sca_changed = 0;
}

static void room_shown(void);

static void show_room(int place) {
    char room[PE_IMP_ID_MAX], why[200] = "";
    pe_re_room_id(s_session.game->game, s_session.stage, s_session.room, room, sizeof room);
    if (re_host()->show_room(room, s_session.logic, pe_re_session_picture_camera(&s_session), s_session.floor, place,
                             s_session.x, s_session.z, s_session.facing, why, sizeof why)) {
        snprintf(s_status, sizeof s_status, "Stopped: %s.", why);
        pe_re_door_cancel();
        re_host()->hide_room();
        if (RE_HOST_HAS(re_host(), weapon_unload)) re_host()->weapon_unload(0);
        pe_re_session_end(&s_session);
        s_playing = 0, s_reaction_live = 0;
        pe_re_music_stop();
        return;
    }
    room_shown();
}

static void room_shown(void) {
    re_host()->player_pose(&s_session.x, &s_session.z, &s_session.facing);
    apply_collision(1);
    sync_scene_controls();
    pe_re_music_update(&s_session);
    snprintf(s_status, sizeof s_status, "Room %x-%02X, camera %d.", (unsigned)s_session.stage + 1,
             (unsigned)s_session.room, s_session.camera);
}

/* The session is in the next room: the door plays, and its transition puts that room up at black. */
static void through_door(void) {
    s_room_reported = 0;
    re_host()->set_placements(NULL, 0);
    pe_re_door_skip(s_door_skip);
    show_caption(0);
    pe_re_door_begin(s_session.game->game, s_store, &s_session.door, &s_session.progress.flags);
    snprintf(s_status, sizeof s_status, "Through the door to %x-%02X.%s%s", (unsigned)s_session.stage + 1,
             (unsigned)s_session.room, s_session.said[0] ? " " : "", s_session.said);
}

/* A script's cut to a camera: one the room's pictures don't have is let go (logged), not a stop. */
static void show_cut(void) {
    char room[PE_IMP_ID_MAX], why[200] = "";
    pe_re_room_id(s_session.game->game, s_session.stage, s_session.room, room, sizeof room);
    if (re_host()->show_room(room, s_session.logic, s_session.camera, s_session.floor, 1, s_session.x, s_session.z,
                         s_session.facing, why, sizeof why)) {
        pe_mod_log(MOD_ID, "cut to camera %d: %s", s_session.camera, why);
        s_session.camera = s_session.run.camera = s_session.run.camera_old;
        s_session.run.camera_lock = 0;
        show_room(1);
        return;
    }
    re_host()->player_pose(&s_session.x, &s_session.z, &s_session.facing);
    apply_collision(1);
}

static int keep_progress(void) {
    /* host: enable_progress checked, s_registered needs it */
    if (!s_enabled && s_registered) s_enabled = re_host()->enable_progress() == 0;
    return s_enabled;
}

static void stop_movie(void) {
    if (!s_movie_playing) return;
    const ReHost *host = re_host();
    host->movie_stop();   /* host: movie_stop checked, a movie plays only with all three */
    if (RE_HOST_HAS(host, set_native_music_muted)) host->set_native_music_muted(0);
    s_movie_playing = 0;
    sync_scene_controls();
}

static void movie_input(unsigned buttons) {
    re_host()->consume_native_interact();
    s_cross_held = s_movie_cross = (buttons & RE_HOST_CROSS) != 0;
    s_square_held = (buttons & RE_HOST_SQUARE) != 0;
    s_start_held = (buttons & RE_HOST_START) != 0;
    s_select_held = (buttons & RE_HOST_SELECT) != 0;
    s_session.key = pe_re_scd_keys(buttons);
    s_session.key_trg = 0;
    sync_scene_controls();
}

static unsigned room_key(void) { return ((unsigned)s_session.stage << 8 | (unsigned)s_session.room) + 1; }

/* Movie_end: a movie that leaves the background black keeps the room's picture off until the next
 * room load or a movie that puts the picture back (pe_re_movie.h). */
static void movie_done(void) {
    if (pe_re_movie_leaves_black(&s_movie_rules)) s_black_room = room_key();
    else if (pe_re_movie_restores_picture(&s_movie_rules)) s_black_room = 0;
}

/* 1 while a movie has left this room's picture black; a room change ends it. */
static int movie_black(void) {
    if (s_black_room && s_black_room != room_key()) s_black_room = 0;
    return s_black_room != 0;
}

/* the session's game's movies (pe_re_movie.h), or NULL */
static const PeReMovieList *game_movies(const PeReGame *game) {
    const PeReGamePack *pack = game ? pe_re_game_pack(game->game) : NULL;
    return pack ? pack->movies : NULL;
}

static int start_movie(unsigned id) {
    const ReHost *host = re_host();
    const PeReMovieList *list = game_movies(s_session.game);
    const PeReMovie *movie = list && id < list->count ? &list->movies[id] : NULL;
    const char *asset = movie ? movie->asset : NULL;
    unsigned last_frame = movie ? movie->last_frame : 0;
    if (movie && s_session.player == 1 && movie->second_asset) {
        asset = movie->second_asset;
        if (movie->second_last_frame) last_frame = movie->second_last_frame;
    }
    if (s_movie_playing) return 0;
    if (asset && pe_re_movie_begin(&s_movie_rules, movie->attr, movie->cancel)) {
        pe_mod_log(MOD_ID, "Movie %u skipped with the one before it", id);
        movie_done();
        return 0;
    }
    if (!asset || !RE_HOST_HAS(host, movie_start) || !RE_HOST_HAS(host, movie_tick) || !RE_HOST_HAS(host, movie_stop) ||
        !host->movie_start(asset, movie->start_sector, last_frame, movie->silent)) {
        pe_mod_log(MOD_ID, "Movie %u unavailable for player %u", id, (unsigned)s_session.player);
        if (asset) pe_re_movie_ended(&s_movie_rules);
        return 0;
    }
    pe_re_music_stop();
    if (RE_HOST_HAS(host, set_native_music_muted)) host->set_native_music_muted(1);
    pe_mod_log(MOD_ID, "Movie %u: playing %s", id, asset);
    host->forget_dialogue();
    s_movie_playing = 1;
    show_caption(0);
    movie_input(host->held_buttons());
    return 1;
}

/* Consume the whole frame, including the press that skips the movie. The
 * caller continues its own sequence on the following frame. */
static int tick_movie(void) {
    if (!s_movie_playing) return 0;
    const ReHost *host = re_host();
    const unsigned buttons = host->held_buttons();
    /* Movie_main: START skips (Cross too, as RE-Play always had it) where the movie allows */
    const int pressed = ((buttons & RE_HOST_CROSS) && !s_movie_cross) || ((buttons & RE_HOST_START) && !s_start_held);
    const int skip = pe_re_movie_frame(&s_movie_rules, pressed);
    movie_input(buttons);
    if (!skip && host->movie_tick()) return 1;   /* host: movie_tick checked when it started */
    if (!skip) pe_re_movie_ended(&s_movie_rules);
    stop_movie();
    movie_done();
    return 1;
}

static int movie_frame(void) {
    if (tick_movie()) return 1;
    const unsigned request = s_session.run.movie_request;
    s_session.run.movie_request = 0;
    return request && start_movie(request - 1);
}

static void stop(void) {
    show_caption(0);
    show_fades(1);
    s_ending = ENDING_NONE;
    stop_movie();
    s_black_room = 0;
    s_movie_rules = (PeReMovieState){0};
    pe_re_music_stop();
    s_start_pending = 0;
    s_opening_movies = NULL;
    s_title = TITLE_CLOSED;
    s_climbing = 0;
    pe_re_door_cancel();
    re_host()->forget_dialogue();
    s_pick = PICK_NONE;
    pe_re_menu_close_all(&s_menu);
    hide_rich_ui();
    hide_field_prompt();
    s_map_hint_pending = 0;
    s_typing = TYPE_NONE;
    hand_look_release();
    pe_re_objects_reset();
    pe_re_inv_reset(&s_inv);
    if (RE_HOST_HAS(re_host(), weapon_unload)) re_host()->weapon_unload(0);
    if (s_session.game && (!s_registered || keep_progress())) pe_re_save_encode(&s_session, 0, s_saved);   /* for Continue */
    battle_leave();                    /* a battle still out keeps nothing of this session's on the host */
    if (RE_HOST_HAS(re_host(), set_player_clip)) re_host()->set_player_clip(NULL, 0, 0, 0, 0, 0);
    if (s_playing) re_host()->hide_room();
    pe_re_session_end(&s_session);
    s_playing = 0, s_reaction_live = 0;
    s_battle_serial = 0;
    s_room_reported = 0, s_nenemies = 0;
    re_host()->set_placements(NULL, 0);
    if (re_host()->release_backdrop) re_host()->release_backdrop();
    snprintf(s_status, sizeof s_status, "Not playing.");
    pe_mod_crash_note("pe_re_play", "");
}

static int s_checkpoint_key = -1;              /* the room last written, so a room is written once a visit */
/* at_entry: made on the way into a room, with the progress she came in with (a typewriter's: as it is) */
static void write_checkpoint(int at_entry) {
    char path[1200];
    static uint8_t bytes[PE_RE_SAVE_SIZE];
    if (!s_playing || !s_session.game) return;
    if (at_entry) pe_re_save_encode_entry(&s_session, 1, bytes);
    else pe_re_save_encode(&s_session, 1, bytes);
    checkpoint_path(path, sizeof path);
    FILE *f = fopen(path, "wb");
    if (!f) { pe_mod_log("pe_re_play", "checkpoint: can't write %s", path); return; }
    const int ok = fwrite(bytes, 1, sizeof bytes, f) == sizeof bytes;
    if (fclose(f) || !ok) { pe_mod_log("pe_re_play", "checkpoint: write failed"); return; }
    s_checkpoint_key = s_session.stage << 8 | s_session.room;
    update_crash_note(1);                      /* a new room: the crash note says so at once */
}
/* The last room's checkpoint into s_saved, for resume(). 0, or -1 (none, or not a game in progress). */
static const char *scenario_name(void);
/* The game the title menu opens: the first game pack's (pe_re_game_pack.h). */
static const PeReGame *title_game(void) {
    const PeReGamePack *pack = pe_re_game_pack_first();
    return pack ? pe_re_game_named(pack->game) : NULL;
}

static int load_checkpoint(void) {
    char path[1200];
    static uint8_t bytes[PE_RE_SAVE_SIZE];
    PeReSaved saved;
    checkpoint_path(path, sizeof path);
    FILE *f = fopen(path, "rb");
    if (!f) return -1;
    const size_t got = fread(bytes, 1, sizeof bytes, f);
    const int complete = fgetc(f) == EOF && !ferror(f);
    fclose(f);
    if (!complete || pe_re_save_decode_checkpoint(bytes, got, &saved) || saved.game != title_game() || !saved.playing) return -1;
    memcpy(s_saved, bytes, sizeof s_saved);
    return 0;
}

static void start_room(void) {
    s_games_started++;
    s_start_pending = 0;
    s_opening_movies = NULL;
    s_black_room = 0;
    s_playing = 1, s_cross_held = 1;           /* the Cross that chose Start isn't a door press */
    session_begins();
    if (s_registered && !keep_progress()) pe_toast("Progress in this game won't be saved: the save's companion has no room.");
    re_host()->set_masks(s_masks);
    re_host()->set_player_size(s_size);
    show_room(0);
    write_checkpoint(1);
}

static void advance_start(void) {
    while (s_opening_movies && *s_opening_movies) {
        const unsigned id = *s_opening_movies++;
        if (start_movie(id)) {
            snprintf(s_status, sizeof s_status, "Playing the opening cinematic.");
            return;
        }
    }
    start_room();
}

static unsigned s_new_game_mode;                /* PE_RE_MODE_*: the title's choice, for the next start_game */

static void start_game(const PeReGame *game, unsigned player, int scenario_b, const unsigned *opening_movies)
{
    char why[200] = "";
    if (s_battle_paused) return;
    stop();
    const ReHost *host = re_host();
    const int error = scenario_b ?
        pe_re_session_start_b(&s_session, s_store, game, player, why, sizeof why) :
        pe_re_session_start(&s_session, s_store, game, player, why, sizeof why);
    const unsigned mode = s_new_game_mode;
    s_new_game_mode = 0;
    if (error) {
        snprintf(s_status, sizeof s_status, "Couldn't start: %s.", why);
        pe_toast(s_status);
        return;
    }
    pe_re_session_new_game_mode(&s_session, mode);         /* Normal too: the pack's kit for every new game */
    pe_mod_log(MOD_ID, "new game: %s", (mode & PE_RE_MODE_ARRANGE) ? "Arrange" : mode ? "Easy" : "Normal");
    s_start_pending = 1;
    s_opening_movies = opening_movies;
    if (s_session.game) {
        if (!s_title_ui_synced) sync_title_ui_info();
        pe_re_title_remember_game_id(&s_title_ui, s_session.game->game);
    }
    if (RE_HOST_HAS(host, start_from_title) && host->start_from_title()) {
        snprintf(s_status, sizeof s_status, "Starting %s...", s_session.game->title);
    } else if (!RE_HOST_HAS(host, start_ready) || host->start_ready()) {
        advance_start();
    } else {
        s_start_pending = 0;
        s_opening_movies = NULL;
        pe_re_session_end(&s_session);
        snprintf(s_status, sizeof s_status, "Start is available at the title or in the free field.");
    }
}

static void start(void)
{
    if (s_battle_paused) return;
    list_games();
    if (s_game_pick >= s_offers) { snprintf(s_status, sizeof s_status, "Import a game first (F1 > Import)."); return; }
    const PeReGame *game = s_offer[s_game_pick];
    if (!game->playable) {
        snprintf(s_status, sizeof s_status, "%s isn't playable yet: only RE2 rooms are.", game->title);
        return;
    }
    start_game(game, (unsigned)s_player, 0, NULL);
}

/* Where the save (or the last Stop) left off. */
static void resume(void) {
    PeReSaved saved;
    char why[200] = "";
    if (s_battle_paused) return;
    if (s_trip_out) {                  /* a battle from before the Stop is still putting her back */
        s_resume = 1;
        snprintf(s_status, sizeof s_status, "Continuing once the battle is over.");
        return;
    }
    s_resume = 0;
    if (pe_re_save_decode(s_saved, &saved) || !saved.game) {
        snprintf(s_status, sizeof s_status, "Nothing to continue in this save.");
        return;
    }
    if (!pe_re_imported(s_store, saved.game)) {
        snprintf(s_status, sizeof s_status, "This save is in %s, which isn't imported here.", saved.game->title);
        return;
    }
    stop();
    if (pe_re_session_resume(&s_session, s_store, &saved, why, sizeof why)) {
        snprintf(s_status, sizeof s_status, "Couldn't continue: %s.", why);
        return;
    }
    s_playing = 1, s_cross_held = 1;
    session_begins();
    if (s_session.game) {
        if (!s_title_ui_synced) sync_title_ui_info();
        pe_re_title_remember_game_id(&s_title_ui, s_session.game->game);
    }
    keep_progress();
    re_host()->set_masks(s_masks);
    re_host()->set_player_size(s_size);
    show_room(1);
    write_checkpoint(1);
}

enum { TITLE_NEW_0, TITLE_NEW_1, TITLE_NEW_2, TITLE_NEW_3, TITLE_CONTINUE, TITLE_LAST_ROOM, TITLE_LOAD_CARD, TITLE_BACK };

static void open_title(void)
{
    const ReHost *host = re_host();
    if (s_battle_paused || pe_re_door_busy() || host->dialogue_busy() || s_typing != TYPE_NONE) return;
    if (!pe_re_imported(s_store, title_game())) {
        char toast[96];
        snprintf(toast, sizeof toast, "Import %s first.", title_game() ? title_game()->title : "the game");
        pe_toast(toast);
        return;
    }
    stop();
    s_resume = 0;
    if ((!RE_HOST_HAS(host, start_from_title) || !host->start_from_title()) &&
        RE_HOST_HAS(host, start_ready) && !host->start_ready()) {
        pe_toast("Open the title menu from the title or the free field.");
        return;
    }
    s_title = TITLE_WAIT_FIELD;
    snprintf(s_status, sizeof s_status, "Opening the title menu...");
}

static void tick_title(void)
{
    const ReHost *host = re_host();
    if (s_title == TITLE_WAIT_FIELD) {
        if (host->native_menu_active() || (RE_HOST_HAS(host, start_ready) ? !host->start_ready() : !host->field_free())) return;
        const PeReGame *game = title_game();
        const PeReGamePack *pack = game ? pe_re_game_pack(game->game) : NULL;
        static char starts[4][48];                     /* New Game: each player, A then B */
        for (unsigned i = 0; i < 4; i++)
            snprintf(starts[i], sizeof starts[i], "New Game: %s %c", pe_re_player_name(pack, i % 2), i < 2 ? 'A' : 'B');
        const char *const options[] = {
            starts[0], starts[1], starts[2], starts[3],
            "Continue current save", "Continue from last room", "Load saved game", "Back"
        };
        const char *title = game ? game->title : "RE-Play";
        if (host->choose(title, options, sizeof options / sizeof *options, TITLE_NEW_0)) {
            s_title = TITLE_CHOOSING;
            snprintf(s_status, sizeof s_status, "%s title menu.", title);
        } else {
            s_title = TITLE_CLOSED;
            pe_toast("The title menu could not open.");
        }
        return;
    }

    if (s_title == TITLE_STARTING) {
        /* the choice box closes over the next frames: start once the field is free again (a few seconds at most) */
        const int ready = !host->dialogue_busy() && !host->native_menu_active() &&
                          (RE_HOST_HAS(host, start_ready) ? host->start_ready() : host->field_free());
        if (!ready && ++s_title_wait < 300) return;
        s_title = TITLE_CLOSED;
        if (s_title_choice == TITLE_CONTINUE) resume();
        else if (s_title_choice == TITLE_LOAD_CARD) {
            if (RE_HOST_HAS(host, open_load_screen)) host->open_load_screen();
        } else if (s_title_choice == TITLE_LAST_ROOM) {
            if (load_checkpoint()) pe_toast("There's no checkpoint for the last room yet.");
            else resume();
        } else {
            const int scenario_b = s_title_choice >= TITLE_NEW_2;
            const PeReMovieList *movies = game_movies(title_game());
            start_game(title_game(), (unsigned)s_title_choice % 2, scenario_b, movies ? movies->opening[scenario_b] : NULL);
        }
        return;
    }
    const int choice = host->dialogue_choice();
    if (choice == -1 && host->dialogue_busy()) return;
    if (choice >= TITLE_NEW_0 && choice <= TITLE_NEW_3) {
        s_title = TITLE_STARTING, s_title_choice = choice, s_title_wait = 0;
        return;
    }
    if (choice == TITLE_CONTINUE) {
        PeReSaved saved;
        if (!pe_re_save_decode(s_saved, &saved) && saved.game == title_game()) {
            s_title = TITLE_STARTING, s_title_choice = choice, s_title_wait = 0;
            return;
        }
        pe_toast("No imported progress in the current save. Choose Load saved game.");
        s_title = TITLE_WAIT_FIELD;
        return;
    }
    if (choice == TITLE_LAST_ROOM || choice == TITLE_LOAD_CARD) {
        s_title = TITLE_STARTING, s_title_choice = choice, s_title_wait = 0;
        return;
    }
    s_title = TITLE_CLOSED;
    snprintf(s_status, sizeof s_status, "Not playing.");
}

/* The title's Continue line: the saved player (in capitals), A or B, and the room's name. */
static void format_continue_hint(const PeReSaved *saved, char *out, size_t n) {
    const PeReGame *g = saved->game;
    const PeReGamePack *pack = g ? pe_re_game_pack(g->game) : NULL;
    char who[24];
    snprintf(who, sizeof who, "%s", pe_re_player_name(pack, saved->player ? 1 : 0));
    for (char *c = who; *c; c++) *c = (char)toupper((unsigned char)*c);
    const char scen = pe_re_flag(&saved->progress.flags, PE_RE_FG_STATUS, 1) ? 'B' : 'A';
    const PeReItemRules *rules = g ? pe_re_item_rules(g->game) : NULL;
    const char *room_name = rules && rules->room_name ? rules->room_name(saved->stage, saved->room) : NULL;
    if (room_name && room_name[0]) {
        snprintf(out, n, "%s %c - %s", who, scen, room_name);
    } else {
        snprintf(out, n, "%s %c - ROOM %u-%02X", who, scen, (unsigned)saved->stage + 1, (unsigned)saved->room);
    }
}

static void sync_title_ui_info(void) {
    if (!s_title_ui_synced) {
        s_title_ui_synced = 1;
        pe_re_title_set_host_game(&s_title_ui, RE_HOST_HAS(re_host(), game) ? re_host()->game : NULL);
        pe_re_title_set_store(&s_title_ui, s_store);
        pe_re_title_clear_games(&s_title_ui);
        /* Register only imported playable games (RE1/RE3 appear automatically once playable). */
        for (int i = 0; i < PE_RE_GAMES; ++i) {
            const PeReGame *g = pe_re_game(i);
            if (!g || !g->playable) continue;
            if (pe_re_imported(s_store, g)) {
                pe_re_title_add_known(&s_title_ui, g->game, g->playable);
            }
        }
    }
    ReTitleResumeInfo info;
    memset(&info, 0, sizeof info);
    PeReSaved saved;
    if (!pe_re_save_decode(s_saved, &saved) && saved.game == title_game()) {
        info.has_continue = 1;
        format_continue_hint(&saved, info.continue_hint, sizeof info.continue_hint);
    }
    pe_re_title_set_resume(&s_title_ui, &info);
}

static void on_title_ui_event(ReHostTitleEvent *ev, void *user) {
    (void)user;
    if (!ev) return;
    if (ev->stage == 0) s_title_ui_synced = 0;
    if (ev->stage == 1 && !s_title_ui_synced) sync_title_ui_info();
    pe_re_title_event(&s_title_ui, re_host(), ev);
    if (s_title_ui.settings_changed) {
        s_title_ui.settings_changed = 0;
        save_settings();
    }
    if (ev->stage != 1) return;

    const char *game_id = NULL;
    int scenario = 0;
    const ReTitleAction act = pe_re_title_take_action(&s_title_ui, &game_id, &scenario);
    if (act == RE_TITLE_ACT_NONE) return;

    const ReHost *host = re_host();
    if (act == RE_TITLE_ACT_NEW_GAME) {
        const PeReGame *game = game_id ? pe_re_game_named(game_id) : title_game();
        if (game && game->playable) {
            const unsigned idx = scenario >= 0 ? (unsigned)scenario : 0u;
            s_new_game_mode = 0;                              /* the title's Easy and Arrange */
            if (pe_re_title_mode(&s_title_ui) & RE_TITLE_MODE_EASY) s_new_game_mode |= PE_RE_MODE_EASY;
            if (pe_re_title_mode(&s_title_ui) & RE_TITLE_MODE_ARRANGE) s_new_game_mode |= PE_RE_MODE_ARRANGE;
            const int scenario_b = idx >= 2;
            const PeReMovieList *movies = game_movies(game);
            start_game(game, idx % 2, scenario_b, movies ? movies->opening[scenario_b] : NULL);
        }
    } else if (act == RE_TITLE_ACT_CONTINUE) {
        if (RE_HOST_HAS(host, start_from_title) && host->start_from_title()) {
            s_title = TITLE_STARTING, s_title_choice = TITLE_CONTINUE, s_title_wait = 0;
        }
    } else if (act == RE_TITLE_ACT_LOAD_CARD && RE_HOST_HAS(host, open_load_screen)) {
        host->open_load_screen();
    }
}

/* The host has put this save's bytes (or zeros) in s_saved. */
static int on_save_read(void *ctx, void *user) {
    PeReSaved saved;
    (void)ctx, (void)user;
    if (RE_HOST_HAS(re_host(), weapon_unload)) re_host()->weapon_unload(1);
    s_ending = ENDING_NONE;
    stop_movie();
    if (s_title != TITLE_CLOSED) re_host()->forget_dialogue();
    s_title = TITLE_CLOSED;
    pe_re_door_cancel();
    pe_re_music_stop();
    battle_leave();
    s_battle_serial = 0;
    if (re_host()->release_backdrop) re_host()->release_backdrop();
    s_typing = TYPE_NONE;
    re_host()->set_placements(NULL, 0);
    if (s_playing) {                            /* the loaded save replaces what was being played */
        re_host()->forget_dialogue();
        re_host()->hide_room();
        pe_re_session_end(&s_session);
        s_playing = 0, s_reaction_live = 0;
    }
    if (s_start_pending) {
        pe_re_session_end(&s_session);
        s_start_pending = 0;
        s_opening_movies = NULL;
    }
    s_resume = !pe_re_save_decode(s_saved, &saved) && saved.game && saved.playing;
    if (s_resume && saved.game) {
        if (!s_title_ui_synced) sync_title_ui_info();
        pe_re_title_remember_game_id(&s_title_ui, saved.game->game);
    }
    snprintf(s_status, sizeof s_status, s_resume ? "Back to %s when the field is free." : "Not playing.",
             saved.game ? saved.game->title : "");
    return 0;
}

static int on_new_game(void *ctx, void *user) {    /* the host has cleared the section */
    (void)ctx, (void)user;
    if (RE_HOST_HAS(re_host(), weapon_unload)) re_host()->weapon_unload(1);
    if (!s_start_pending && s_title != TITLE_WAIT_FIELD) stop();
    memset(s_saved, 0, sizeof s_saved);
    s_resume = 0;
    return 0;
}

/* ENDING.C selects the full B movie or the silent A excerpt. Both go to
 * the results after playback. Keep the field scripts parked from SYS_ENDING. */
static int tick_ending(void)
{
    if (!s_ending && !pe_re_flag(&s_session.progress.flags, 0, 0x0A)) return 0;
    const ReHost *host = re_host();
    if (!s_ending) {
        const int scenario_b = pe_re_flag(&s_session.progress.flags, PE_RE_FG_STATUS, 1);
        s_ending = ENDING_MOVIE;
        if (s_enabled) pe_re_save_encode(&s_session, 1, s_saved);
        const PeReMovieList *movies = game_movies(s_session.game);
        if (movies && movies->ending[scenario_b != 0] && start_movie(movies->ending[scenario_b != 0])) {
            snprintf(s_status, sizeof s_status, "Playing the ending.");
            pe_mod_log(MOD_ID, "ending movie started for player %u scenario %c",
                       (unsigned)s_session.player, scenario_b ? 'B' : 'A');
            return 1;
        }
    }
    if (s_ending == ENDING_MOVIE) {
        if (tick_movie()) return 1;
        s_ending = ENDING_RESULTS;
        pe_re_music_results(&s_session);
        host->forget_dialogue();
        sync_scene_controls();
        char title[48];
        snprintf(title, sizeof title, "%s complete", scenario_name());
        snprintf(s_status, sizeof s_status, "Results: %s.", title);
        pe_mod_log(MOD_ID, "%s", s_status);
        static const char *const choices[] = {"Return to title"};
        if (!host->choose(title, choices, 1, 0)) {
            stop();
            s_title = TITLE_WAIT_FIELD;
        }
        return 1;
    }
    if (host->dialogue_choice() != -1 || !host->dialogue_busy()) {
        stop();
        s_title = TITLE_WAIT_FIELD;
    } else {
        pe_re_music_results(&s_session);
    }
    return 1;
}

static int on_frame(void *ctx, void *user) {
    (void)ctx, (void)user;
    if (!s_playing && s_trip_out && ++s_trip_out_frames > TRIP_OUT_FRAMES_MAX) {
        pe_mod_log(MOD_ID, "a battle trip never ended; starting anyway");
        s_trip_out = 0;
    }
    if (RE_HOST_HAS(re_host(), set_host_blackout)) {   /* not over a battle that is still on */
        re_host()->set_host_blackout(s_playing || ((s_start_pending || s_resume) && !s_trip_out) ||
                                     s_title != TITLE_CLOSED);
    }
    if (s_title != TITLE_CLOSED) {
        tick_title();
        return 0;
    }
    if (s_start_pending) {
        if (tick_movie()) return 0;
        const ReHost *host = re_host();
        if (s_trip_out || host->native_menu_active() || (RE_HOST_HAS(host, start_ready) && !host->start_ready())) return 0;
        advance_start();
        if (s_movie_playing) return 0;
    }
    if (s_resume && !s_playing && !s_trip_out && re_host()->field_free()) resume();
    if (!s_playing) return 0;
    hand_look();
    hand_empty();
    const ReHost *music_host = re_host();
    if (s_battle_paused ||
        (music_host->struct_size >= offsetof(ReHost, native_battle_active) + sizeof music_host->native_battle_active &&
         music_host->native_battle_active && music_host->native_battle_active())) {
        pe_re_music_suspend();
        /* Phase E: non-owning battle recovery overlay on Select during live RE-Play battles. */
        s_session.recover = RE_HOST_HAS(music_host, player_recover) ? music_host->player_recover : NULL;
        if (s_pick == PICK_MENU && s_ui_rich && pe_re_menu_screen(&s_menu) == PE_RE_SCREEN_BATTLE_RECOVERY) {
            picked();
        } else if (!s_ui_rich && s_pick == PICK_NONE && RE_HOST_HAS(music_host, ui_present) &&
                   RE_HOST_HAS(music_host, player_recover)) {
            const uint16_t held = music_host->held_buttons();
            const int select = (held & RE_HOST_SELECT) != 0;
            if (select && !s_select_held) {
                pe_re_inv_touch(&s_inv);
                pe_re_menu_open_battle_recovery(&s_menu);
                present_menu();
            }
            s_select_held = select;
        }
        return 0;
    }
    if (s_native_menu_was_up && !music_host->native_menu_active()) {
        s_native_menu_was_up = 0;
        pe_re_inv_touch(&s_inv); /* invalidate any stale refs after returning from native menu */
    }
    if (RE_HOST_HAS(music_host, weapon_loadout) && music_host->field_free())
        music_host->weapon_loadout(s_session.game->game, &s_session.progress);
    if (s_typing == TYPE_OPEN && re_host()->room_active() && !re_host()->dialogue_busy() && re_host()->field_free()) {
        /* Sync Aya's exact position/facing at the typewriter before encoding the card save. */
        re_host()->player_pose(&s_session.x, &s_session.z, &s_session.facing);
        s_session.floor = re_host()->player_floor();
        s_session.progress.save_count++;                         /* MEM_CARD.C: Save_cnt++ before the write */
        if (s_enabled) pe_re_save_encode(&s_session, 1, s_saved);   /* the ribbon already used */
        pe_re_music_suspend();
        /* Cardaccess_init: Ident_sel 1 ("Arrange") with SYS_EX_BATTLE or SYS_ARRANGE */
        re_host()->open_save_screen(pe_re_flag(&s_session.progress.flags, PE_RE_FG_SYSTEM, PE_RE_SYS_ARRANGE) ||
                                    pe_re_flag(&s_session.progress.flags, PE_RE_FG_SYSTEM, PE_RE_SYS_EX_BATTLE));
        s_typing = TYPE_SCREEN;
        pe_mod_log("pe_re_play", "typewriter: save screen");
        return 0;
    }
    if (s_typing == TYPE_SCREEN && re_host()->room_active() && re_host()->field_free() && !re_host()->native_menu_active()) {
        if (!s_typed) {
            if (save_token()) pe_re_give(&s_session.progress, save_token(), 1);   /* backed out: not used */
            s_session.progress.save_count--;                     /* and not counted, as a failed write */
            if (s_enabled) pe_re_save_encode(&s_session, 1, s_saved);
            snprintf(s_status, sizeof s_status, "Not saved.");
        } else {
            if (s_enabled) pe_re_save_encode(&s_session, 1, s_saved);
            write_checkpoint(0);
            const unsigned ribbons = save_tokens_held();
            if (save_token())
                snprintf(s_status, sizeof s_status, "Saved at the typewriter. (%u %s%s left)", ribbons, save_token_name(),
                         ribbons == 1 ? "" : "s");
            else snprintf(s_status, sizeof s_status, "Saved at the typewriter.");
            pe_toast(s_status);
        }
        s_typing = TYPE_NONE;
    }
    if (re_host()->native_menu_active()) {            /* the host's own menu (the save screen) has the pad */
        pe_re_music_suspend();
        return 0;
    }
    if (!re_host()->room_active()) {                /* PE loaded a room of its own: it's only the shell */
        stop_movie();
        re_host()->forget_dialogue();
        if (!re_host()->field_free()) return 0;         /* once it has settled, the imported room again */
        s_reshown++;
        show_room(1);
        return 0;
    }
    /* The room underneath never hears Cross (no talk, no examine). While a message box is up it's the
     * box's: it takes the pad itself (pe_re_box.c) and turns its pages with that Cross. */
    if (!re_host()->dialogue_busy()) re_host()->consume_native_interact();
    re_host()->set_masks(s_masks);
    re_host()->set_player_size(s_size);
    re_host()->set_placement_markers(s_placement_markers);
    const PeReGamePack *pack = pe_re_session_pack(&s_session);
    const int encounters = pack && pack->field_encounters;
    re_host()->set_placement_meshes(s_placement_meshes ||
                                    (encounters && s_session.stage == 0 && s_session.room <= 1) ? PE_RE_MESH_ALL :
                                    encounters ? PE_RE_MESH_ENCOUNTERS : PE_RE_MESH_OFF);
    re_host()->set_placement_idle(s_placement_idle);
    if (pe_re_door_busy()) {                     /* a door: nothing else happens until it's through */
        const unsigned buttons = re_host()->held_buttons();
        s_cross_held = (buttons & RE_HOST_CROSS) != 0;
        s_square_held = (buttons & RE_HOST_SQUARE) != 0;
        s_start_held = (buttons & RE_HOST_START) != 0, s_select_held = (buttons & RE_HOST_SELECT) != 0;
        const PeReDoorStep door_step = pe_re_door_step();
        if (door_step == PE_RE_DOOR_SWAP) {
            show_room(1);
            if (s_playing && (s_session.stage << 8 | s_session.room) != s_checkpoint_key) write_checkpoint(1);
            if (s_playing && s_session.said[0]) say(s_session.said);
        }
        if (s_playing && door_step == PE_RE_DOOR_IDLE) report_enemies();
        if (s_playing && s_enabled) pe_re_save_encode(&s_session, 1, s_saved);
        return 0;
    }
    if (s_ending) {
        tick_ending();
        return 0;
    }
    if (movie_frame() || tick_ending()) return 0;
    s_session.talking = re_host()->dialogue_busy;
    s_session.retell = pe_re_story_text;
    pe_re_item_renamer(renamed_item);
    s_session.collision = RE_HOST_HAS(re_host(), room_collision) ? re_host()->room_collision : NULL;
    s_session.part_matrix = RE_HOST_HAS(re_host(), part_matrix) ? re_host()->part_matrix : NULL;
    s_session.equip_weapon = RE_HOST_HAS(re_host(), equip_weapon) ? equip_weapon : NULL;
    s_session.heal = RE_HOST_HAS(re_host(), player_heal) ? re_host()->player_heal : NULL;
    s_session.poisoned = RE_HOST_HAS(re_host(), player_poisoned) ? re_host()->player_poisoned : NULL;
    s_session.held_rounds = RE_HOST_HAS(re_host(), held_rounds) ? re_host()->held_rounds : NULL;
    s_session.cure_poison = RE_HOST_HAS(re_host(), player_cure_poison) ? re_host()->player_cure_poison : NULL;
    s_session.lose_life = RE_HOST_HAS(re_host(), player_lose_life) ? re_host()->player_lose_life : NULL;
    s_session.zone_hurt = RE_HOST_HAS(re_host(), player_zone_hurt) ? re_host()->player_zone_hurt : NULL;
    s_session.map_hint = on_map_hint;
    s_session.pickup_ammo = RE_HOST_HAS(re_host(), pickup_ammo) ? re_host()->pickup_ammo : NULL;
    s_session.pickup_weapon = RE_HOST_HAS(re_host(), pickup_weapon) ? re_host()->pickup_weapon : NULL;
    s_session.weapon_store = RE_HOST_HAS(re_host(), weapon_store) ? re_host()->weapon_store : NULL;
    s_session.weapon_withdraw = RE_HOST_HAS(re_host(), weapon_withdraw) ? re_host()->weapon_withdraw : NULL;
    s_session.weapon_upgrade = RE_HOST_HAS(re_host(), weapon_upgrade) ? re_host()->weapon_upgrade : NULL;
    s_session.recover = RE_HOST_HAS(re_host(), player_recover) ? re_host()->player_recover : NULL;
    /* ammo already in the pocket (picked up before typed reserves, or taken from the item box) joins
     * the combat reserves; what doesn't fit waits */
    if (s_playing && !s_battle_paused && s_session.game && re_host()->room_active())
        pe_re_move_ammo(&s_session.progress, s_session.game->game, s_session.pickup_ammo);
    {   /* the scripts' key checks: the pad in the game's key bits (none while a box or rich menu has it) */
        const int up = re_host()->dialogue_busy() || s_ui_rich;
        const uint16_t held = re_host()->held_buttons();
        if (up || s_box_was_up) s_box_buttons = held;
        else s_box_buttons &= held;
        s_box_was_up = up;
        const uint16_t pad = up ? 0 : held & (uint16_t)~s_box_buttons;
        const uint32_t key = pe_re_scd_keys(pad) & (scene_locked() ? 0x3C00u : 0xFFFFu);
        s_session.key_trg = key & ~s_session.key;
        s_session.key = key;
    }
    picked();
    if (!s_playing) return 0;                    /* the pause menu ended play (Back to Parasite Eve, the title menu) */
    const PeReChange script_change = pe_re_session_tick(&s_session);
    if (script_change == PE_RE_ROOM) {           /* a script opened a door: as one she opens herself */
        s_session.moved = 0;
        through_door();
        return 0;
    }
    show_fades(0);
    pe_re_music_update(&s_session);
    show_caption(1);
    switch (script_change) {
    case PE_RE_SAID: say_or_ask(); break;
    case PE_RE_ZONE: zone_handed(); break;
    case PE_RE_CAMERA: break;
    default: break;
    }
    if (s_map_hint_pending && s_playing && !re_host()->dialogue_busy() && s_pick == PICK_NONE) {
        s_map_hint_pending = 0;
        open_map(s_map_hint_target, 0);
    }
    if (!s_session.run.movie_request && tick_ending()) return 0;   /* a movie asked for this frame plays first */
    if (s_session.moved) {                       /* a cutscene walked her somewhere: she's there */
        if (s_session.floor != re_host()->player_floor()) show_room(1);   /* on another floor: the room again there */
        else {
            re_host()->place_player(s_session.x, s_session.z);
            re_host()->face_player(s_session.facing);
        }
        if (s_session.raised && RE_HOST_HAS(re_host(), set_player_height))
            re_host()->set_player_height(pe_re_session_height(&s_session));
        s_session.moved = 0;
    }
    if (s_playing && script_change == PE_RE_CAMERA) show_cut();
    if (!s_playing || movie_frame()) return 0;
    /* a room entered some other way (a test jump): its checkpoint once she's placed */
    if (re_host()->room_active() && (s_session.stage << 8 | s_session.room) != s_checkpoint_key) write_checkpoint(1);
    update_crash_note(0);
    if (s_report_pending && !re_host()->dialogue_busy() && !--s_report_pending) bug_report();
    sync_scene_controls();
    const int locked = scene_locked();
    apply_collision(0);
    {   /* a scene that holds her and never moves on (30 s): point the tester at Unstick, once */
        static uint32_t mark;
        static int still, hinted;
        if (locked && !s_movie_playing && !re_host()->dialogue_busy()) {
            const uint32_t now = pe_re_session_scene_mark(&s_session);
            if (now != mark) mark = now, still = 0, hinted = 0;
            else if (++still >= 30 * 60 && !hinted) {
                hinted = 1;
                pe_mod_log("pe_re_play", "a scene has held the player for 30 s without moving on (room %d-%02X)",
                           s_session.stage + 1, (unsigned)s_session.room);
                pe_toast("This scene seems stuck. Select > Unstick scene.");
            }
        } else {
            still = 0;
        }
    }
    {   /* Square: the pocket, to use something here; Start: the status screen; Select: the pause menu */
        const uint16_t held = re_host()->held_buttons();
        const int square = (held & RE_HOST_SQUARE) != 0, start = (held & RE_HOST_START) != 0,
                  select = (held & RE_HOST_SELECT) != 0;
        const int free = !locked && !s_climbing && !re_host()->dialogue_busy() && s_pick == PICK_NONE;
        /* Select works while a scene holds her too (Unstick scene), but not over a box or a movie */
        const int pausable = !s_climbing && !re_host()->dialogue_busy() && s_pick == PICK_NONE && !s_movie_playing &&
                             !s_session.run.movie_request;
        if (square && !s_square_held && free && !(s_box_buttons & RE_HOST_SQUARE)) open_pocket();
        else if (start && !s_start_held && free) open_status(0);
        else if (select && !s_select_held && pausable) open_pause();
        s_square_held = square, s_start_held = start, s_select_held = select;
    }
    const int cross = (re_host()->held_buttons() & RE_HOST_CROSS) != 0;
    int pressed = cross && !s_cross_held && !locked && !re_host()->dialogue_busy() &&
                        !(s_box_buttons & RE_HOST_CROSS);   /* a box's Cross is the box's */
    s_cross_held = cross;
    const ReHost *host = re_host();
    if (host->struct_size >= offsetof(ReHost, climb) + sizeof host->climb && host->climb) {
        char asset[PE_IMP_ID_MAX] = "";
        if (pressed && !s_climbing && host->field_free()) pe_re_session_player_room_move(&s_session, asset, sizeof asset);
        const int climb = host->climb(pressed, asset, s_session.player_id == 12 ? 12 : s_session.player);
        s_climbing = climb == 1;
        if (s_climbing) return 0;
        if (climb == 2) pressed = 0;                        /* consume Cross on finish frame, still refresh camera */
    }
    double x, z;
    int facing;
    char why[200] = "";
    re_host()->player_pose(&x, &z, &facing);
    s_session.facing = facing, s_session.floor = re_host()->player_floor();
    if (RE_HOST_HAS(host, prompt_show)) {
        const int show_prompt = !locked && !s_climbing && !s_ui_rich && s_pick == PICK_NONE &&
                                !host->dialogue_busy() && !s_movie_playing && !s_battle_paused &&
                                !host->native_menu_active();
        if (show_prompt) {
            PeReFieldPrompt prompt;
            if ((s_prompts && pe_re_session_peek_prompt(&s_session, x, z, &prompt)) ||
                (s_items_left && pe_re_session_items_prompt(&s_session, &prompt))) host->prompt_show(&prompt);
            else host->prompt_show(NULL);
        } else {
            host->prompt_show(NULL);
        }
    }
    s_session.confirm_pickups = s_confirm_pickups != 0;
    const PeReChange step = pe_re_session_step(&s_session, s_store, x, z, pressed, why, sizeof why);
    if (s_session.moved && step != PE_RE_ROOM) {
        re_host()->place_player(s_session.x, s_session.z);
        x = s_session.x, z = s_session.z;
        s_session.moved = 0;
    }
    if (RE_HOST_HAS(re_host(), set_player_water)) re_host()->set_player_water(s_session.run.player_water);
    if (RE_HOST_HAS(re_host(), set_tank_walk))
        re_host()->set_tank_walk(s_tank ? pe_re_tank_rule(s_session.game->game) : NULL);
    switch (step) {
    case PE_RE_CAMERA: show_room(1); break;
    case PE_RE_ROOM: through_door(); break;
    case PE_RE_SAID:
        say_or_ask();
        snprintf(s_status, sizeof s_status, "%s", s_session.said);
        break;
    case PE_RE_OFFER:
        /* a host that can't ask: taken at once, as without the option */
        if (re_host()->choose(s_session.said, k_yes_no, 2, 0)) s_pick = PICK_PICKUP;
        else if (pe_re_session_take_offered(&s_session) == PE_RE_SAID) say_or_ask();
        break;
    case PE_RE_ZONE: zone_handed(); break;          /* the pocket, an item box, a typewriter */
    case PE_RE_STAY:
        if (*why) snprintf(s_status, sizeof s_status, "That door: %s.", why);
        break;
    }
    if (s_playing && !pe_re_door_busy()) {
        report_enemies();
        if (!locked && re_host()->field_free() && !re_host()->dialogue_busy()) {
            advance_enemies(x, z, s_session.floor);
            static double foot_x, foot_z, foot_dist;
            static int foot_valid;
            static unsigned foot_room_loads;
            if (!foot_valid || foot_room_loads != s_session.room_loads) {
                foot_x = x; foot_z = z; foot_dist = 0.0;
                foot_valid = 1; foot_room_loads = s_session.room_loads;
            } else {
                const double moved = hypot(x - foot_x, z - foot_z);
                foot_x = x; foot_z = z;
                if (moved > 1.0 && moved < 2000.0) {
                    foot_dist += moved;
                    if (foot_dist >= 900.0) {
                        foot_dist -= 900.0;
                        if (foot_dist > 900.0) foot_dist = 0.0;
                        pe_re_session_walk_sound(&s_session, x, z, RE_HOST_HAS(re_host(), player_running) &&
                                                                   re_host()->player_running());
                    }
                }
            }
        }
    }
    /* the survivors' grace after an escape runs in the field (D18) */
    if (s_playing && s_battle_ready && s_battle.phase == PE_RE_BATTLE_GRACE)
        pe_re_battle_step(&s_battle, &s_session, x, z, 1, NULL, NULL, 0);
    if (s_playing && s_enabled) pe_re_save_encode(&s_session, 1, s_saved);
    return 0;
}

/* Testing: stand in the middle of the room's next doorway, pickup or message zone (those its scripts
 * set up), one after another each time (the camera stays as it is). */
static int s_door_pick, s_door_start = -1;            /* testing: Go to that door */
static void to_zone(uint32_t tag, int kind, const char *what) {
    static uint32_t s_next[10];
    static const PeImpRoomLogic *s_room;
    uint32_t n = 0, *next = &s_next[tag == PE_IMP_LOGIC_PICK ? 1 : tag != PE_IMP_LOGIC_TRIG ? 0 : 2 + (kind & 7)];
    int front = 0, zone_floor = -1;
    double bx = 0, bz = 0;
    int found = 0;
    if (s_battle_paused) return;
    if (!s_playing) {
        snprintf(s_status, sizeof s_status, "This room has no %ss.", what);
        return;
    }
    pe_imp_logic_section(s_session.logic, tag, &n, NULL);
    const uint32_t stored_zones = n;
    if (tag == PE_IMP_LOGIC_TRIG && kind == PE_RE_ZONE_EVENT) {
        uint32_t doors = 0;
        pe_imp_logic_section(s_session.logic, PE_IMP_LOGIC_DOOR, &doors, NULL);
        n += doors;
    }
    if (!n) {
        snprintf(s_status, sizeof s_status, "This room has no %ss.", what);
        return;
    }
    if (s_climbing || scene_locked()) {                                  /* a scene is moving her: it would undo the move */
        snprintf(s_status, sizeof s_status, "A scene is playing: wait for it to end.");
        s_door_start = -1;
        return;
    }
    if (s_room != s_session.logic) s_room = s_session.logic, memset(s_next, 0, sizeof s_next);
    const int picked = tag == PE_IMP_LOGIC_DOOR && s_door_start >= 0;  /* that door only, not the next one */
    if (picked) {
        if ((uint32_t)s_door_start >= n) {
            snprintf(s_status, sizeof s_status, "This room has %u doors (0 to %u).", (unsigned)n, (unsigned)n - 1);
            s_door_start = -1;
            return;
        }
        *next = (uint32_t)s_door_start, s_door_start = -1;
    }
    for (uint32_t k = 0; k < (picked ? 1u : n) && !found; k++) {
        const uint32_t i = (*next + k) % n;
        PeImpDoor d;
        PeImpPickup pk;
        PeImpTrigger t;
        const PeImpZone *zone = &d.zone;
        if (tag == PE_IMP_LOGIC_PICK) {
            if (pe_imp_logic_pickup(s_session.logic, i, &pk) || !pe_re_scd_live(&s_session.run, pk.at) ||
                pe_re_pickup_gone(s_session.logic, &s_session.run, &s_session.progress, &pk))
                continue;
            zone = &pk.zone;
        } else if (tag == PE_IMP_LOGIC_TRIG && i >= stored_zones) {
            PeReZoneHit hit;
            /* Aot_reset can turn a door into a temporary scripted event. */
            if (pe_imp_logic_door(s_session.logic, i - stored_zones, &d) ||
                !pe_re_scd_live(&s_session.run, d.at) ||
                pe_re_zone_by_id(s_session.logic, &s_session.run, &s_session.progress, d.zone.id, &hit) ||
                hit.sce != PE_RE_ZONE_EVENT)
                continue;
            front = (hit.sat & (PE_RE_SAT_UNDER | PE_RE_SAT_FRONT)) == PE_RE_SAT_FRONT;
        } else if (tag == PE_IMP_LOGIC_TRIG) {
            if (pe_imp_logic_trigger(s_session.logic, i, &t) || !pe_re_scd_live(&s_session.run, t.at) ||
                pe_re_zone_kind(&s_session.run, t.zone.id, t.zone.sce, t.data) != kind)
                continue;
            if (kind == PE_RE_ZONE_FLAG && ((t.data[0] | t.data[1] << 8) != PE_RE_FG_USE || !t.data[4])) continue;
            if (kind == PE_RE_ZONE_FLAG) s_use_here = (uint16_t)(t.data[2] | t.data[3] << 8);
            zone = &t.zone;
            front = (t.zone.sat & (PE_RE_SAT_UNDER | PE_RE_SAT_FRONT)) == PE_RE_SAT_FRONT;
        } else if (pe_imp_logic_door(s_session.logic, i, &d) || !pe_re_scd_live(&s_session.run, d.at) ||
                   pe_re_zone_kind(&s_session.run, d.zone.id, d.zone.sce, NULL) != d.zone.sce) {
            continue;
        } else {                                          /* a door checked in front of her: face it too */
            front = (d.zone.sat & (PE_RE_SAT_UNDER | PE_RE_SAT_FRONT)) == PE_RE_SAT_FRONT;
        }
        for (int c = 0; c < 4; c++) bx += zone->x[c] / 4.0, bz += zone->z[c] / 4.0;
        zone_floor = zone->floor & 0x80 ? -1 : zone->floor;
        found = 1, *next = i + 1;
    }
    if (!found && picked) {
        snprintf(s_status, sizeof s_status, "Door %u isn't set up by the room's scripts (yet).", (unsigned)*next);
        return;
    }
    if (!found) { snprintf(s_status, sizeof s_status, "This room has no %ss.", what); return; }
    int face = 0;
    if (front) {                                          /* checked in front of her: stand back, facing it */
        double sx, sz;
        for (int k = 0; k < 16; k++) {                    /* the first free spot round it */
            pe_re_front(bx, bz, k * 256 + 2048, &sx, &sz);
            if (!re_host()->position_blocked(sx, sz) || k == 15) { face = k * 256; break; }
        }
        pe_re_front(bx, bz, face + 2048, &bx, &bz);
    }
    if (zone_floor >= 0 && zone_floor != s_session.floor) {   /* the zone is on another floor: put her on it */
        s_session.x = bx, s_session.z = bz, s_session.floor = zone_floor;
        if (front) s_session.facing = face;
        show_room(1);
        if (!s_playing) return;
    } else {
        re_host()->place_player(bx, bz);
        if (front) re_host()->face_player(face), s_session.facing = face;
    }
    s_session.x = bx, s_session.z = bz;
    snprintf(s_status, sizeof s_status, "At a %s in room %x-%02X: press Cross.", what, (unsigned)s_session.stage + 1,
             (unsigned)s_session.room);
}
static void to_door(void) { to_zone(PE_IMP_LOGIC_DOOR, 0, "door"); }
static void to_that_door(void) { s_door_start = s_door_pick; to_zone(PE_IMP_LOGIC_DOOR, 0, "door"); }
/* Testing: the next kind of rounds after the loaded one that has any, through the host's load_round. */
static void next_round(void) {
    PeReMenuRound rounds[8];
    const int n = menu_rounds(rounds, 8);
    int at = 0;
    char text[160];
    const ReHost *host = re_host();
    if (!n || !RE_HOST_HAS(host, load_round) || !host->load_round) return;
    for (int k = 0; k < n; k++) if (rounds[k].loaded) at = k;
    for (int step = 1; step < n; step++) {
        const PeReMenuRound *e = &rounds[(at + step) % n];
        if (e->loaded || !e->count) continue;
        if (host->load_round(s_session.game->game, e->item, text, sizeof text)) return;
    }
}
static void to_pickup(void) { to_zone(PE_IMP_LOGIC_PICK, 0, "pickup"); }
static void to_message(void) { to_zone(PE_IMP_LOGIC_TRIG, PE_RE_SCE_MESSAGE, "message"); }
static void to_event(void) { to_zone(PE_IMP_LOGIC_TRIG, PE_RE_ZONE_EVENT, "event zone"); }
static void to_item_spot(void) { to_zone(PE_IMP_LOGIC_TRIG, PE_RE_ZONE_FLAG, "place to use an item"); }
static void to_item_box(void) { to_zone(PE_IMP_LOGIC_TRIG, PE_RE_ZONE_ITEMBOX, "item box"); }
static void to_typewriter(void) { to_zone(PE_IMP_LOGIC_TRIG, PE_RE_ZONE_SAVE, "typewriter"); }
static void give_ribbon(void) {
    if (!s_playing) return;
    if (!save_token()) snprintf(s_status, sizeof s_status, "This game's saves take nothing.");
    else if (pe_re_give(&s_session.progress, save_token(), 1)) snprintf(s_status, sizeof s_status, "No room for an %s.", save_token_name());
    else snprintf(s_status, sizeof s_status, "Given an %s.", save_token_name());
}
static void give_use_here(void) {           /* the item the last place to use one wants */
    char name[48];
    if (!s_playing || !s_use_here) { snprintf(s_status, sizeof s_status, "Go to a place to use an item first."); return; }
    pe_re_item_name(s_session.items, s_use_here, name, sizeof name);
    if (pe_re_give(&s_session.progress, s_use_here, 1)) snprintf(s_status, sizeof s_status, "No room for the %s.", name);
    else snprintf(s_status, sizeof s_status, "Given the %s: press Square to use it.", name);
}
static void to_ledge(void) {
    const ReHost *host = re_host();
    if (!s_playing || s_battle_paused || s_climbing || scene_locked() || host->struct_size < offsetof(ReHost, place_at_ledge) + sizeof host->place_at_ledge ||
        !host->place_at_ledge) return;
    char asset[PE_IMP_ID_MAX];
    int camera;
    if (pe_re_session_player_room_move(&s_session, asset, sizeof asset) || !host->place_at_ledge(&camera)) {
        snprintf(s_status, sizeof s_status, "No reachable one-level ledge on this floor.");
        return;
    }
    double x, z;
    int facing;
    host->player_pose(&x, &z, &facing);
    pe_re_session_place(&s_session, x, z, facing);
    if (s_session.camera != camera) {
        s_session.camera = camera;
        show_room(1);
        if (!s_playing) return;
    }
    snprintf(s_status, sizeof s_status, "Facing a climbable ledge: press Cross.");
}

static void to_ramp(void) {
    if (!s_playing || s_battle_paused) return;
    if (!re_host()->place_at_ramp || !re_host()->place_at_ramp()) { snprintf(s_status, sizeof s_status, "This room has no slopes or stairs."); return; }
    re_host()->player_pose(&s_session.x, &s_session.z, &s_session.facing);
    s_session.floor = re_host()->player_floor();
    snprintf(s_status, sizeof s_status, "At the foot of a slope or stairs: walk onto it.");
}
static void to_room(void) {
    char why[200] = "";
    if (s_battle_paused || s_movie_playing) return;
    if (!s_playing) { snprintf(s_status, sizeof s_status, "Start a game first."); return; }
    /* As the door from another room brings her in: its spot, floor and camera. A view alone doesn't say
     * which floor it shows (4-01's camera 0 films the upper one). */
    PeImpDoor in;
    const int entrance = !pe_re_session_entrance(&s_session, s_store, (uint32_t)(s_jump_stage - 1), (uint32_t)s_jump_room, &in);
    if (!entrance) memset(&in, 0, sizeof in);
    if (pe_re_session_enter(&s_session, s_store, (uint32_t)(s_jump_stage - 1), (uint32_t)s_jump_room, in.camera, in.next_x,
                            in.next_z, entrance ? pe_re_facing_of(in.next_dir) : 0, why, sizeof why)) {
        snprintf(s_status, sizeof s_status, "Can't go there: %s.", why);
        return;
    }
    s_session.floor = pe_re_floor_of(in.next_y);
    pe_re_door_cancel();
    s_room_reported = 0;
    re_host()->set_placements(NULL, 0);
    /* No door leads here: camera 0 first, the player where its view meets the floor. Some rooms' camera 0 shows no floor she can
     * stand on (5-06's looks down from high above): then she stands in a doorway the scripts have set
     * up, in the camera that covers it, as a door would bring her in. */
    char room[PE_IMP_ID_MAX], why2[200] = "";
    pe_re_room_id(s_session.game->game, s_session.stage, s_session.room, room, sizeof room);
    if (!re_host()->show_room(room, s_session.logic, pe_re_session_picture_camera(&s_session), s_session.floor, entrance,
                              s_session.x, s_session.z, s_session.facing, why2, sizeof why2)) {
        room_shown();
        return;
    }
    uint32_t doors = 0;
    pe_imp_logic_section(s_session.logic, PE_IMP_LOGIC_DOOR, &doors, NULL);
    for (uint32_t i = 0; i < doors; i++) {
        PeImpDoor d;
        if (pe_imp_logic_door(s_session.logic, i, &d) || !pe_re_scd_live(&s_session.run, d.at) ||
            pe_re_zone_kind(&s_session.run, d.zone.id, d.zone.sce, NULL) != d.zone.sce) continue;
        double x = 0, z = 0;
        for (int c = 0; c < 4; c++) x += d.zone.x[c] / 4.0, z += d.zone.z[c] / 4.0;
        if (!(d.zone.floor & 0x80)) s_session.floor = d.zone.floor;
        s_session.x = x, s_session.z = z;
        s_session.camera = pe_re_camera_at_run(s_session.logic, &s_session.run, s_session.camera, s_session.floor, x, z);
        pe_mod_log(MOD_ID, "go to room %x-%02X: %s; at door %u, camera %d", (unsigned)s_session.stage + 1,
                   (unsigned)s_session.room, why2, (unsigned)i, s_session.camera);
        show_room(1);
        return;
    }
    show_room(0);   /* no doorway either: says why it stopped */
}

static void refresh(void) { s_listed = 0; list_games(); }
static void text_scripts(char *out, unsigned size) {
    const PeReScdRun *r = &s_session.run;
    if (!s_playing || !r->ran) { snprintf(out, size, s_playing ? "Not run (every zone counts)." : "-"); return; }
    snprintf(out, size, "%d tasks running; %d instructions, %d skipped (first 0x%02X), %d never yielded (at 0x%X), longest run %u; %d zones, %d changed; %d events; F/U zone %d/%d.",
             r->waiting, r->executed, r->skipped, r->skipped ? r->first_skipped : 0, r->stopped, r->stopped ? r->hung_at : 0,
             r->guard.longest, r->nlive, r->nreset,
             s_session.events, s_session.progress.flags.work[PE_RE_WORK_F_ATARI], s_session.progress.flags.work[PE_RE_WORK_U_ATARI]);
}

static void text_pocket(char *out, unsigned size) {
    size_t w = 0;
    out[0] = 0;
    if (!s_playing || !s_session.progress.held) { snprintf(out, size, "Empty."); return; }
    for (int i = 0; i < s_session.progress.held && w + 1 < size; i++) {
        char name[48];
        const PeReHeld *h = &s_session.progress.pocket[i];
        pe_re_item_name(s_session.items, h->item, name, sizeof name);
        int k = h->count > 1 ? snprintf(out + w, size - w, "%s%s x%u", i ? ", " : "", name, (unsigned)h->count)
                             : snprintf(out + w, size - w, "%s%s", i ? ", " : "", name);
        if (k < 0) break;
        w += (size_t)k;
    }
}
static void text_scene(char *out, unsigned size) {
    snprintf(out, size, "%s", !s_playing ? "-" : s_session.run.player_dest.moving ? "Scripted movement" :
                              scene_locked() ? "Input locked" : "Player control");
}
static void text_status(char *out, unsigned size) {
    if (s_playing) snprintf(out, size, "%s x %.0f, z %.0f, floor %d, doors %d, scale %.1f.", s_status, s_session.x,
                            s_session.z, s_session.floor, s_session.doors_taken, re_host()->player_scale());
    else snprintf(out, size, "%s", s_status);
}

/* ---- for testers: the crash note and the bug report ---- */
static const char *scenario_name(void) {
    static char name[40];
    const PeReGamePack *pack = pe_re_session_pack(&s_session);
    if (pack && pack->extra_player_name && pack->extra_player && s_session.player_id == pack->extra_player)
        return pack->extra_player_name;
    const int b = pe_re_flag(&s_session.progress.flags, PE_RE_FG_STATUS, 1);
    snprintf(name, sizeof name, "%s %c", pe_re_player_name(pack, s_session.player), b ? 'B' : 'A');
    return name;
}
/* What crash reports print under RE play (pe_mod_crash_note), kept current twice a second while playing. */
static void update_crash_note(int force) {
    static unsigned ticks;
    char scene[400], note[512];
    if (!force && ++ticks % 30) return;
    if (!s_playing || !s_session.game) { pe_mod_crash_note("pe_re_play", s_status); return; }
    pe_re_session_describe_scene(&s_session, scene, sizeof scene);
    snprintf(note, sizeof note, "%s %s at %.0f,%.0f floor %d%s%s; %s", s_session.game->game, scenario_name(),
             s_session.x, s_session.z, s_session.floor, scene_locked() ? ", held by a scene" : "",
             s_movie_playing ? ", movie playing" : "", scene);
    pe_mod_crash_note("pe_re_play", note);
}

static void bug_report(void) {
    static char text[16384];
    static uint8_t progress[PE_RE_SAVE_SIZE];
    char where[1200] = "", line[1024];
    size_t n = 0;
    const ReHost *host = re_host();
#define REPORT(...) do { const int w_ = snprintf(text + n, sizeof text - n, __VA_ARGS__); \
                         if (w_ > 0) n = n + (size_t)w_ < sizeof text ? n + (size_t)w_ : sizeof text - 1; } while (0)
    if (!RE_HOST_HAS(host, write_report)) { pe_toast("This build can't write bug reports."); return; }
    REPORT("RE play bug report\n\nWhat happened (write it here before sending):\n\n\n");
    if (s_playing && s_session.game) {
        REPORT("Game: %s, %s (player %d, id %d)\n", s_session.game->title, scenario_name(), s_session.player,
               s_session.player_id);
        REPORT("Room: %d-%02X, camera %d%s, at x %.0f z %.0f floor %d facing %d\n", s_session.stage + 1,
               (unsigned)s_session.room, s_session.camera, s_session.run.camera_lock ? " (held by the scripts)" : "",
               s_session.x, s_session.z, s_session.floor, s_session.facing);
        pe_re_session_describe_scene(&s_session, line, sizeof line);
        REPORT("Scene: %s\n", line);
        text_scene(line, sizeof line);
        REPORT("Control: %s%s%s%s\n", line, s_movie_playing ? ", movie playing" : "",
               pe_re_door_busy() ? ", door busy" : "", host->dialogue_busy() ? ", a box is up" : "");
        text_status(line, sizeof line);
        REPORT("Status: %s\n", line);
        if (s_session.said[0]) REPORT("Last message: %s\n", s_session.said);
        text_pocket(line, sizeof line);
        REPORT("Pocket: %s\nItem box: %d items\n", line, s_session.progress.boxed);
        text_scripts(line, sizeof line);
        REPORT("Scripts: %s\n", line);
        text_enemies(line, sizeof line);
        REPORT("Enemies: %s\n", line);
        REPORT("Doors taken: %d\n", s_session.doors_taken);
        static const struct { unsigned group; const char *name; } groups[] = {
            {1, "Status"}, {3, "Scenario"}, {4, "Common"}, {5, "Room"}, {31, "Key"}};
        for (size_t g = 0; g < sizeof groups / sizeof *groups; g++) {
            REPORT("%s flags:", groups[g].name);
            for (int b = 0; b < 32; b++) REPORT(" %02X", s_session.progress.flags.bits[groups[g].group][b]);
            REPORT("\n");
        }
        pe_re_save_encode(&s_session, 1, progress);
    } else {
        REPORT("Not playing an imported game. Status: %s\n", s_status);
        memcpy(progress, s_saved, sizeof progress);
    }
#undef REPORT
    if (host->write_report(text, progress, sizeof progress, where, sizeof where)) {
        pe_toast("Couldn't write the bug report (see pe_mods.log).");
        return;
    }
    pe_mod_log("pe_re_play", "bug report written: %s", where);
    snprintf(s_status, sizeof s_status, "Bug report written: %s", where);
    say("Bug report saved. Add what happened to report.txt in its folder (F1 > Play imported games shows where).");
}

static int valid_host(const ReHost *host)
{
    return host && RE_HOST_HAS(host, bind_lifecycle) &&
        host->init && host->shutdown && host->show_room && host->hide_room &&
        host->room_active && host->room_fade && host->player_pose && host->player_floor &&
        host->place_player && host->face_player && host->position_blocked &&
        host->set_masks && host->set_player_size && host->player_scale &&
        host->set_placement_markers && host->set_placement_meshes && host->set_placement_idle &&
        host->set_placements && host->say && host->choose && host->dialogue_choice &&
        host->dialogue_busy && host->forget_dialogue && host->field_free && host->held_buttons &&
        host->consume_native_interact && host->native_menu_active;
}

int pe_re_play_init(const char *store) {
    const ReHost *host = re_host();
    if (!valid_host(host)) {
        pe_mod_log(MOD_ID, "missing required RE host callbacks");
        return 1;
    }
    if (!store || strlen(store) >= sizeof s_store) return 1;
    strcpy(s_store, store);
    re_host()->init(MOD_ID, s_store);
    re_host()->bind_lifecycle(MOD_ID, on_frame, on_save_read, on_new_game);
    pe_re_title_init(&s_title_ui);
    load_settings();
    pe_re_title_set_settings(&s_title_ui, &s_settings);
    s_title_ui_synced = 0;
    if (RE_HOST_HAS(host, bind_title)) host->bind_title(MOD_ID, on_title_ui_event, NULL);
    s_enabled = 0;
    s_registered = host->open_save_screen && RE_HOST_HAS(host, register_progress) &&
                   RE_HOST_HAS(host, enable_progress) && !host->register_progress(&s_progress, on_committed);
    s_room_event = pe_event_id(RE_PLAY_EVENT_ROOM), s_enemies_event = pe_event_id(RE_PLAY_EVENT_ENEMIES);
    pe_service_publish(RE_PLAY_SERVICE, RE_PLAY_SERVICE_VERSION, &s_api, MOD_ID);
    if (!s_registered) pe_mod_log(MOD_ID, "progress section not registered: imported games won't be saved");
    return 0;
}

void pe_re_play_shutdown(void) {
    pe_re_title_shutdown(&s_title_ui);
    stop();
    re_host()->shutdown();
}

const PeRePlayControls *pe_re_play_controls(void)
{
    static PeRePlayControls controls = {
        .pick = &s_game_pick,
        .game_count = game_count,
        .game_name = game_name,
        .player = &s_player,
        .masks = &s_masks,
        .size = &s_size,
        .start = start,
        .open_title = open_title,
        .resume = resume,
        .stop = stop,
        .placement_markers = &s_placement_markers,
        .placement_meshes = &s_placement_meshes,
        .placement_idle = &s_placement_idle,
        .to_door = to_door,
        .to_pickup = to_pickup,
        .to_ramp = to_ramp,
        .to_ledge = to_ledge,
        .to_message = to_message,
        .to_item_spot = to_item_spot,
        .give_use_here = give_use_here,
        .to_typewriter = to_typewriter,
        .give_ribbon = give_ribbon,
        .to_item_box = to_item_box,
        .to_event = to_event,
        .jump_stage = &s_jump_stage,
        .jump_room = &s_jump_room,
        .to_room = to_room,
        .door_pick = &s_door_pick,
        .to_that_door = to_that_door,
        .next_round = next_round,
        .refresh = refresh,
        .text_scene = text_scene,
        .text_status = text_status,
        .text_pocket = text_pocket,
        .text_scripts = text_scripts,
        .text_enemies = text_enemies,
        .enemy_debug_slot = &s_enemy_debug_slot,
        .text_enemy_movement = text_enemy_movement,
        .bug_report = request_bug_report,
        .melee_look = &s_melee_look,
        .door_skip = &s_door_skip,
        .tank = &s_tank,
        .items_left = &s_items_left,
        .map_keys = &s_map_keys,
        .confirm_pickups = &s_confirm_pickups,
        .prompts = &s_prompts,
        .tuning_preset = NULL, /* populated dynamically via pe_re_tuning_preset_ptr() */
        .tuning_preset_count = tuning_preset_count,
        .tuning_preset_name = tuning_preset_name,
    };
    controls.tuning_preset = pe_re_tuning_preset_ptr();
    controls.story = pe_re_story_switch();
    return &controls;
}
