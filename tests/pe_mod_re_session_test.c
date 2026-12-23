/* The play session (mods/pe_re_play/pe_re_session.c), without the game: zones, camera switches and
 * doors on a made-up room; then, with PE_TEST_RE2_DISC, RE2 imported and walked door by door from
 * the street: every door must lead to an imported room that has the camera it names, and should
 * put the player on free floor. No disc data is kept. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pe_imp.h"
#include "pe_imp_enemy.h"
#include "pe_imp_world.h"
#include "pe_imp_internal.h"
#include "pe_imp_logic.h"
#include "pe_imp_room.h"
#include "pe_re_battle.h"
#include "pe_re_door.h"
#include "pe_re_movie.h"
#include "pe_re_music.h"
#include "pe_re_objects.h"
#include "pe_re_reach.h"
#include "pe_re_walk_axes.h"
#include "pe_re_tank.h"
#include "pe_re_reaction.h"
#include "pe_re_feedback.h"
#include "pe_re_game_pack.h"
#include "pe_re_computer.h"
#include "pe_re_question.h"
#include "pe_re_item_rules.h"
#include "pe_re_tuning.h"
#include "pe_re_save.h"
#include "pe_re_session.h"
#include "pe_re_skip.h"
#include "pe_re_tex_slots.h"
#include "pe_re_title.h"
#include "pe_src_re2.h"
#include "pe_trip_result.h"
#include "re_encounter_rooms.h"
#include "pe_re_game_re2.h"

int re_headless_smoke(const char *store, unsigned scenario);

static int s_fail;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); s_fail = 1; } } while (0)

static void rect(int16_t x[4], int16_t z[4], int x0, int z0, int x1, int z1) {
    x[0] = (int16_t)x0, z[0] = (int16_t)z0, x[1] = (int16_t)x1, z[1] = (int16_t)z0;
    x[2] = (int16_t)x1, z[2] = (int16_t)z1, x[3] = (int16_t)x0, z[3] = (int16_t)z1;
}

#define ROOMS_MAX 512
static const char *s_store = "pe-re-session-test/store";

static int always_in_view(const PeReEnemyPlacement *p) { (void)p; return 1; }

static int has_catalog_asset(const PeImpAsset *assets, int count, const char *id) {
    for (int i = 0; i < count; i++)
        if (!strcmp(assets[i].id, id)) return 1;
    return 0;
}

static int clear_approach(double x, double z, double target_x, double target_z) {
    (void)x; (void)z; (void)target_x; (void)target_z;
    return 1;
}

/* A frame of the room's scripts without a session: the player's scripted walk (plc_dest) is done at
 * once, as the session's walk would finish it, so a scene waiting on her arrival flag goes on. */
static void scene_tick(const PeImpRoomLogic *logic, PeReFlags *flags, const PeReScdHost *host, PeReScdRun *run) {
    pe_re_scd_tick(logic, flags, host, run);
    if (run->player_dest.moving && !run->actor_stopped[0]) {
        run->player_dest.moving = 0;
        run->arrived[0] = run->player_dest.arrival;
    }
}

static void test_mr_x(const PeReGame *game, unsigned player) {
    char id[PE_IMP_ID_MAX];
    PeReSession scene = {.game = game, .stage = 4, .room = 7};
    PeReFlags *flags = &scene.progress.flags;
    PeReEnemyPlacement enemies[PE_RE_ENEMIES_MAX] = {0};
    pe_re_logic_id("re2", scene.stage, scene.room, player, id, sizeof id);
    CHECK(!pe_imp_catalog_roomlogic(s_store, id, &scene.logic, NULL, 0));
    if (!scene.logic) return;
    flags->work[PE_RE_WORK_STAGE] = scene.stage;
    flags->work[PE_RE_WORK_ROOM] = scene.room;
    flags->work[PE_RE_WORK_CUT] = 8;
    pe_re_flag_set(flags, PE_RE_FG_ITEM2, 9, 1);  /* proc 2 checks the sewer lift's item flag */
    pe_re_scd_run(scene.logic, flags, NULL, &scene.run);
    CHECK(pe_re_session_enemies(&scene, enemies, PE_RE_ENEMIES_MAX) == 1);
    CHECK(enemies[0].kind == 0x2a && !pe_re2_mr_x_fightable(&enemies[0]));
    pe_re_scd_exec(scene.logic, &scene.run, 2, 2);
    for (int tick = 0; tick < 20; tick++) pe_re_scd_tick(scene.logic, flags, NULL, &scene.run);
    CHECK(pe_re_session_enemies(&scene, enemies, PE_RE_ENEMIES_MAX) == 1);
    CHECK(pe_re2_mr_x_fightable(&enemies[0]) && enemies[0].killed_flag == 0x8e);
    CHECK(enemies[0].x != -32000 && enemies[0].z != -32000);
    PeReRoomEvent room = {sizeof room, "re2", scene.stage, scene.room, 0, 1, enemies};
    PeReEnemyPlacement nearby[PE_TRIP_FOES_MAX];
    CHECK(!pe_trip_approach(&room, enemies[0].x, enemies[0].z, enemies[0].floor + 1, clear_approach, nearby));
    CHECK(pe_trip_approach(&room, enemies[0].x, enemies[0].z, enemies[0].floor, clear_approach, nearby) == 1);
    CHECK(!pe_re_session_beaten(&scene, enemies[0].slot, enemies[0].killed_flag));
    CHECK(pe_re_flag(flags, PE_RE_FG_ENEMY + 1, 0x8e));
    CHECK(!pe_re_flag(flags, PE_RE_FG_ENEMY, 0xc4));
    CHECK(pe_re_session_enemies(&scene, enemies, PE_RE_ENEMIES_MAX) == 0);
    pe_re_session_end(&scene);
}

static void test_licker(const PeReGame *game, unsigned player) {
    char id[PE_IMP_ID_MAX];
    PeReSession scene = {.game = game, .stage = 1, .room = 4};
    PeReFlags *flags = &scene.progress.flags;
    PeReEnemyPlacement enemies[PE_RE_ENEMIES_MAX] = {0}, nearby[PE_TRIP_FOES_MAX];
    pe_re_logic_id("re2", scene.stage, scene.room, player, id, sizeof id);
    CHECK(!pe_imp_catalog_roomlogic(s_store, id, &scene.logic, NULL, 0));
    if (!scene.logic) return;
    flags->work[PE_RE_WORK_STAGE] = scene.stage;
    flags->work[PE_RE_WORK_ROOM] = scene.room;
    pe_re_scd_run(scene.logic, flags, NULL, &scene.run);
    pe_re_scd_exec(scene.logic, &scene.run, 2, 2);
    scene_tick(scene.logic, flags, NULL, &scene.run);
    const int16_t *licker = scene.run.works[3];
    CHECK(licker[0] && licker[PE_RE_MEMBER_ID] == 0x22 && licker[PE_RE_MEMBER_TYPE] == 0x4510);
    PeReRoomEvent room = {sizeof room, "re2", scene.stage, scene.room, 0, 0, enemies};
    room.count = pe_re_session_enemies(&scene, enemies, PE_RE_ENEMIES_MAX);
    CHECK(!pe_trip_approach(&room, 32000, 32000, 0, clear_approach, nearby));

    pe_re_scd_exec(scene.logic, &scene.run, 2, 9);
    int saw_entrance = 0;
    for (int tick = 0; tick < 600; tick++) {
        scene_tick(scene.logic, flags, NULL, &scene.run);
        if (pe_re_scd_running(&scene.run, 9) && licker[PE_RE_MEMBER_SCE_FREE0] == 1) {
            saw_entrance = 1;
            CHECK(licker[PE_RE_MEMBER_TYPE] == 0x4510);
        }
    }
    CHECK(saw_entrance && licker[PE_RE_MEMBER_TYPE] == 0x0510);
    room.count = pe_re_session_enemies(&scene, enemies, PE_RE_ENEMIES_MAX);
    CHECK(pe_trip_approach(&room, -14869, -3479, 0, clear_approach, nearby) > 0);
    CHECK(nearby[0].kind == 0x22 && nearby[0].slot == 1 && nearby[0].killed_flag == 0x3d && nearby[0].y == 0);
    CHECK(!pe_re_session_beaten(&scene, 1, 0x3d));
    CHECK(pe_re_flag(flags, PE_RE_FG_ENEMY, 0x3d));
    pe_re_scd_run(scene.logic, flags, NULL, &scene.run);
    pe_re_scd_exec(scene.logic, &scene.run, 2, 2);
    scene_tick(scene.logic, flags, NULL, &scene.run);
    room.count = pe_re_session_enemies(&scene, enemies, PE_RE_ENEMIES_MAX);
    CHECK(!pe_trip_approach(&room, -14869, -3479, 0, clear_approach, nearby));
    pe_re_session_end(&scene);
}

static void test_adult_g(const PeReGame *game, unsigned player) {
    char id[PE_IMP_ID_MAX];
    PeReSession scene = {.game = game, .stage = 2, .room = player ? 9 : 3};
    const unsigned setup = player ? 5 : 11;
    PeReFlags *flags = &scene.progress.flags;
    PeReEnemyPlacement enemies[PE_RE_ENEMIES_MAX], nearby[PE_TRIP_FOES_MAX] = {0};
    pe_re_logic_id("re2", scene.stage, scene.room, player, id, sizeof id);
    CHECK(!pe_imp_catalog_roomlogic(s_store, id, &scene.logic, NULL, 0));
    if (!scene.logic) return;
    flags->work[PE_RE_WORK_STAGE] = scene.stage;
    flags->work[PE_RE_WORK_ROOM] = scene.room;
    pe_re_scd_run(scene.logic, flags, NULL, &scene.run);
    pe_re_scd_exec(scene.logic, &scene.run, 2, setup);
    pe_re_scd_tick(scene.logic, flags, NULL, &scene.run);
    PeReRoomEvent room = {sizeof room, "re2", scene.stage, scene.room, 0, 0, enemies};
    room.count = pe_re_session_enemies(&scene, enemies, PE_RE_ENEMIES_MAX);
    PeTripResult trip;
    CHECK(!pe_trip_arm(&trip, &room, NULL, NULL));
    pe_re_scd_exec(scene.logic, &scene.run, 2, player ? 10 : 16);
    for (int tick = 0; tick < 1200; tick++) pe_re_scd_tick(scene.logic, flags, NULL, &scene.run);
    CHECK(scene.run.works[2][PE_RE_MEMBER_SCE_FREE0] & 1);
    room.count = pe_re_session_enemies(&scene, enemies, PE_RE_ENEMIES_MAX);
    int found = 0;
    for (int i = 0; i < room.count; i++) {
        const PeReEnemyPlacement *adult = &enemies[i];
        if (adult->kind != 0x28 || adult->slot != 0) continue;
        found = 1;
        CHECK(pe_trip_approach(&room, adult->x, adult->z, adult->floor, clear_approach, nearby) == 2);
        CHECK(nearby[0].killed_flag == 0x62 && nearby[1].kind == 0x27 && nearby[1].killed_flag == 0xff);
    }
    CHECK(found);
    CHECK(pe_trip_arm(&trip, &room, NULL, NULL) == 2 && trip.slot[0] == 0 && trip.slot[1] == 1);
    CHECK(!pe_re_session_beaten(&scene, 0, 0x62));
    CHECK(pe_re_flag(flags, PE_RE_FG_ENEMY, 0x62));
    room.count = pe_re_session_enemies(&scene, enemies, PE_RE_ENEMIES_MAX);
    for (int i = 0; i < room.count; i++) CHECK(enemies[i].kind != 0x28 && enemies[i].kind != 0x27);
    pe_re_session_end(&scene);
}

static void test_licker_variants(const PeReGame *game, unsigned player) {
    const struct {
        unsigned stage, room, cut, setup, entrance;
        uint16_t initial, released;
    } placements[] = {
        {0, 0x0b, 0, 4, 13, 0x4011, 0x0011},
        {1, 0x0e, 3, 0, 2, 0x4013, 0x0013},
        {1, 0x01, 0, 2, 4, 0x4402, 0x4402},
    };
    for (int i = 0; i < 3; i++) {
        char id[PE_IMP_ID_MAX];
        PeReSession scene = {.game = game, .stage = placements[i].stage, .room = placements[i].room};
        PeReFlags *flags = &scene.progress.flags;
        pe_re_logic_id("re2", scene.stage, scene.room, player, id, sizeof id);
        CHECK(!pe_imp_catalog_roomlogic(s_store, id, &scene.logic, NULL, 0));
        if (!scene.logic) continue;
        flags->work[PE_RE_WORK_STAGE] = scene.stage;
        flags->work[PE_RE_WORK_ROOM] = scene.room;
        flags->work[PE_RE_WORK_CUT] = (int16_t)placements[i].cut;
        pe_re_flag_set(flags, PE_RE_FG_STATUS, 1, !scene.stage);
        pe_re_scd_run(scene.logic, flags, NULL, &scene.run);
        if (placements[i].setup) pe_re_scd_exec(scene.logic, &scene.run, 2, placements[i].setup);
        pe_re_scd_tick(scene.logic, flags, NULL, &scene.run);
        const int16_t *licker = scene.run.works[2];
        CHECK(licker[0] && licker[PE_RE_MEMBER_ID] == 0x22 && licker[PE_RE_MEMBER_TYPE] == placements[i].initial);
        if (!pe_re_scd_running(&scene.run, placements[i].entrance))
            pe_re_scd_exec(scene.logic, &scene.run, 2, placements[i].entrance);
        for (int tick = 0; tick < 1200; tick++) pe_re_scd_tick(scene.logic, flags, NULL, &scene.run);
        CHECK(licker[PE_RE_MEMBER_SCE_FREE0] == 1 && licker[PE_RE_MEMBER_TYPE] == placements[i].released);
        pe_re_session_end(&scene);
    }
}

/* 2-02's Marvin scene (proc 3): the player's plc_motion 02 02 04 is her sub bank's idle, looping; Marvin's
 * 02 00 14 a sub-bank clip that loops at half speed (SPL_SCE.C modes, EM_SUB.H SCE_FLG_*). */
static void test_scripted_clips(const PeReGame *game, unsigned player) {
    char id[PE_IMP_ID_MAX];
    PeReSession scene = {.game = game, .stage = 1, .room = 2};
    PeReFlags *flags = &scene.progress.flags;
    if (player) return;                                       /* Leon's room file */
    pe_re_logic_id("re2", scene.stage, scene.room, player, id, sizeof id);
    CHECK(!pe_imp_catalog_roomlogic(s_store, id, &scene.logic, NULL, 0));
    if (!scene.logic) return;
    flags->work[PE_RE_WORK_STAGE] = scene.stage;
    flags->work[PE_RE_WORK_ROOM] = scene.room;
    pe_re_scd_run(scene.logic, flags, NULL, &scene.run);
    CHECK(scene.run.works[2][0] && scene.run.works[2][PE_RE_MEMBER_ID] == 0x4a);
    pe_re_scd_exec(scene.logic, &scene.run, 2, 3);
    int player_seen = 0, marvin_seen = 0;
    for (int tick = 0; tick < 400 && !(player_seen && marvin_seen); tick++) {
        scene_tick(scene.logic, flags, NULL, &scene.run);
        const PeReSceneMotion *pl = &scene.run.pl_motion[0], *m = &scene.run.scene[0];
        if (pl->active && pl->mode == 2) {
            CHECK(pl->bank == PE_RE_CLIP_SUB0 && pl->move == 2 && pl->loop && pl->speed == 1);
            player_seen = 1;
        }
        if (m->active && m->direct && m->mode == 2) {
            const uint16_t before = m->elapsed;
            scene_tick(scene.logic, flags, NULL, &scene.run);
            scene_tick(scene.logic, flags, NULL, &scene.run);
            CHECK(m->bank == PE_RE_CLIP_SUB0 && m->move == 0 && m->loop && m->speed == 0);
            CHECK(m->elapsed == before + 1);                    /* half speed: one clip frame in two */
            PeReSceneActor actors[16];
            const int n = pe_re_scd_scene_actors(&scene.run, actors, 16);
            CHECK(n >= 1 && actors[0].slot == 0 && actors[0].direct && actors[0].loop && !actors[0].room_clip);
            marvin_seen = 1;
        }
    }
    CHECK(player_seen && marvin_seen);
    {   /* Unstick scene (the testers' way out): the scene's tasks end, she's free, the report names the place */
        char report[600];
        CHECK(pe_re_scd_running(&scene.run, 3));
        const int ended = pe_re_session_unstick(&scene, report, sizeof report);
        CHECK(ended >= 1 && !pe_re_scd_running(&scene.run, 3) && !pe_re_session_controls_locked(&scene));
        CHECK(strstr(report, "2-02") && strstr(report, "proc 3"));
    }
    pe_re_session_end(&scene);
}

/* 1-07's entry script swaps cameras 0/6 and 1/7 in its switch zones once Common 0x03 is set (cut_replace),
 * and every room entry rolls the scripts' random value (Sce_random). */
static void test_cut_replace(const PeReGame *game, unsigned player) {
    char id[PE_IMP_ID_MAX];
    PeReSession scene = {.game = game, .stage = 0, .room = 7};
    PeReFlags *flags = &scene.progress.flags;
    if (player) return;                                       /* Leon's room file */
    pe_re_logic_id("re2", scene.stage, scene.room, player, id, sizeof id);
    CHECK(!pe_imp_catalog_roomlogic(s_store, id, &scene.logic, NULL, 0));
    if (!scene.logic) return;
    flags->work[PE_RE_WORK_STAGE] = scene.stage;
    flags->work[PE_RE_WORK_ROOM] = scene.room;
    pe_re_scd_run(scene.logic, flags, NULL, &scene.run);
    CHECK(!scene.run.cut_swapped);
    const int16_t first = flags->work[PE_RE_WORK_RANDOM];
    pe_re_flag_set(flags, 4, 0x03, 1);
    pe_re_scd_run(scene.logic, flags, NULL, &scene.run);
    CHECK(flags->work[PE_RE_WORK_RANDOM] != first);
    CHECK(scene.run.cut_swapped && scene.run.cut_to[0] == 6 && scene.run.cut_to[6] == 0 &&
          scene.run.cut_to[1] == 7 && scene.run.cut_to[7] == 1 && scene.run.cut_to[2] == 2);
    CHECK(scene.run.cut_from[6] == 0 && scene.run.cut_from[7] == 1);
    pe_re_session_end(&scene);
}

static void test_alligator(const PeReGame *game, unsigned player) {
    char id[PE_IMP_ID_MAX];
    PeReSession boss = {.game = game, .stage = 3, .room = 0x0a};
    PeReFlags *flags = &boss.progress.flags;
    pe_re_logic_id("re2", boss.stage, boss.room, player, id, sizeof id);
    CHECK(!pe_imp_catalog_roomlogic(s_store, id, &boss.logic, NULL, 0));
    if (!boss.logic) return;
    flags->work[PE_RE_WORK_STAGE] = boss.stage;
    flags->work[PE_RE_WORK_ROOM] = boss.room;
    pe_re_flag_set(flags, PE_RE_FG_STATUS, 0, player != 0);
    pe_re_scd_run(boss.logic, flags, NULL, &boss.run);
    CHECK(boss.run.works[2][0] && boss.run.works[2][PE_RE_MEMBER_ID] == 0x23);
    CHECK(pe_re_session_ready_boss(&boss) == -1);

    pe_re_scd_exec(boss.logic, &boss.run, 2, 2);
    for (int ticks = 0; ticks < 800 && pe_re_session_ready_boss(&boss) < 0; ticks++) {
        /* Claire A's partner scene waits for the approach to cross these two camera zones. */
        if (player) flags->work[PE_RE_WORK_CUT] = ticks < 300 ? 12 : 10;
        scene_tick(boss.logic, flags, NULL, &boss.run);
    }
    CHECK(pe_re_session_ready_boss(&boss) == 0);
    const PeReFlags entrance_flags = *flags;
    const PeReScdRun entrance_run = boss.run;
    CHECK(!pe_re_session_beaten(&boss, 0, 0));
    scene_tick(boss.logic, flags, NULL, &boss.run);
    CHECK(boss.run.camera == 8 && !boss.run.camera_lock);
    CHECK(pe_re_session_ready_boss(&boss) == -1 && pe_re_flag(flags, PE_RE_FG_ENEMY + 1, 0));
    pe_re_scd_run(boss.logic, flags, NULL, &boss.run);
    CHECK(!boss.run.works[2][0]);

    *flags = entrance_flags;
    boss.run = entrance_run;
    CHECK(!pe_re_session_canister_ready(&boss));
    CHECK(pe_re_session_canister_win(&boss, 0, 0) < 0);
    pe_re_session_release_canister(&boss);
    for (int ticks = 0; ticks < 150 && pe_re_scd_running(&boss.run, 10); ticks++)
        scene_tick(boss.logic, flags, NULL, &boss.run);
    CHECK(pe_re_session_canister_ready(&boss));
    CHECK(pe_re_session_canister_win(&boss, 1, 0) < 0);
    CHECK(!pe_re_session_canister_win(&boss, 0, 0));
    CHECK(pe_re_flag(flags, 5, 0x1d) && pe_re_flag(flags, 5, 0x1e));
    CHECK(pe_re_flag(flags, PE_RE_FG_ENEMY + 1, 0) && pe_re_session_ready_boss(&boss) == -1);
    pe_re_session_end(&boss);
}

static void test_final_tyrant(const PeReGame *game, unsigned player) {
    char id[PE_IMP_ID_MAX];
    PeReSession boss = {.game = game, .stage = 6, .room = 2};
    PeReFlags *flags = &boss.progress.flags;
    pe_re_logic_id("re2", boss.stage, boss.room, player, id, sizeof id);
    CHECK(!pe_imp_catalog_roomlogic(s_store, id, &boss.logic, NULL, 0));
    if (!boss.logic) return;
    flags->work[PE_RE_WORK_STAGE] = boss.stage;
    flags->work[PE_RE_WORK_ROOM] = boss.room;
    pe_re_flag_set(flags, PE_RE_FG_STATUS, 0, player != 0);
    pe_re_flag_set(flags, PE_RE_FG_STATUS, 1, 1);
    pe_re_scd_run(boss.logic, flags, NULL, &boss.run);
    CHECK(boss.run.works[2][0] && boss.run.works[2][PE_RE_MEMBER_ID] == 0x2b);
    CHECK(pe_re_session_final_tyrant(&boss, 0) && !pe_re_session_final_tyrant(&boss, 1));
    CHECK(pe_re_session_ready_boss(&boss) == -1);

    pe_re_scd_exec(boss.logic, &boss.run, 2, 7);
    for (int ticks = 0; ticks < 1000 && pe_re_session_ready_boss(&boss) < 0; ticks++)
        pe_re_scd_tick(boss.logic, flags, NULL, &boss.run);
    CHECK(pe_re_session_ready_boss(&boss) == 0);
    CHECK(!pe_re_session_beaten(&boss, 0, 0x28));
    for (int ticks = 0; ticks < 500 && !pe_re_flag(flags, 4, 0x97); ticks++)
        pe_re_scd_tick(boss.logic, flags, NULL, &boss.run);
    CHECK(pe_re_flag(flags, 4, 0x97) && pe_re_session_ready_boss(&boss) == -1);
    CHECK(!pe_re_session_final_tyrant(&boss, 0));
    pe_re_session_end(&boss);
}

static void test_lift_boss(const PeReGame *game, unsigned player) {
    char id[PE_IMP_ID_MAX];
    PeImpRoomLogic *logic = NULL;
    PeReSession boss = {.game = game, .stage = 5, .room = 0x17};
    PeReFlags *flags = &boss.progress.flags;
    pe_re_logic_id("re2", boss.stage, boss.room, player, id, sizeof id);
    CHECK(!pe_imp_catalog_roomlogic(s_store, id, &logic, NULL, 0));
    if (!logic) return;
    flags->work[PE_RE_WORK_STAGE] = boss.stage;
    flags->work[PE_RE_WORK_ROOM] = boss.room;
    pe_re_scd_run(logic, flags, NULL, &boss.run);
    CHECK(pe_re_session_ready_boss(&boss) == -1);
    pe_re_scd_exec(logic, &boss.run, 2, 7);
    for (int ticks = 0; ticks < 800; ticks++) scene_tick(logic, flags, NULL, &boss.run);
    CHECK(pe_re_session_ready_boss(&boss) == 0);
    CHECK(!pe_re_session_beaten(&boss, 0, 0xff));
    scene_tick(logic, flags, NULL, &boss.run);
    CHECK(pe_re_session_ready_boss(&boss) == -1 && boss.run.em_dead[0] == 2);
    free(logic);
}

/* Run the retail room procedures that order the three scene actors. */
static void test_scene_actors(unsigned player) {
    static const struct {
        unsigned room, kind, procedure;
    } cases[] = {{0x03, 0x2c, 27}, {0x08, 0x3f, 5}, {0x0d, 0x3e, 6}};
    for (unsigned i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        char id[PE_IMP_ID_MAX];
        PeImpRoomLogic *logic = NULL;
        pe_re_logic_id("re2", 5, cases[i].room, player, id, sizeof id);
        CHECK(!pe_imp_catalog_roomlogic(s_store, id, &logic, NULL, 0));
        if (!logic) continue;
        PeReFlags flags = {0};
        PeReScdRun run;
        PeReSceneActor actor;
        pe_re_scd_run(logic, &flags, NULL, &run);
        if (cases[i].kind == 0x2c) {
            /* Room 603's story checks before it creates the actor and starts its child procedure. */
            pe_re_flag_set(&flags, 1, 1, 1);
            pe_re_flag_set(&flags, 4, 0x73, 0);
            pe_re_flag_set(&flags, 4, 0x5c, 1);
            pe_re_scd_exec(logic, &run, 2, cases[i].procedure);
            pe_re_scd_tick(logic, &flags, NULL, &run);
        }
        const int placed = pe_re_scd_scene_actors(&run, &actor, 1);
        CHECK(placed == 1 && actor.kind == cases[i].kind);
        if (placed != 1) { free(logic); continue; }
        const int original_x = actor.x, original_z = actor.z;
        if (cases[i].kind != 0x2c) pe_re_scd_exec(logic, &run, 2, cases[i].procedure);
        unsigned moves = 0;
        int advanced = 0, moved = 0, reversed = 0, part_moved = 0, last_frame = -1;
        unsigned last_move = 255;
        for (int ticks = 0; ticks < 1300; ticks++) {
            pe_re_scd_tick(logic, &flags, NULL, &run);
            if (!pe_re_scd_scene_actors(&run, &actor, 1)) continue;
            moves |= 1u << actor.move;
            advanced |= actor.frame > 0;
            moved |= actor.x != original_x || actor.z != original_z;
            reversed |= last_move == actor.move && last_frame > actor.frame;
            part_moved |= actor.part_y[0] > 0;
            last_frame = actor.frame;
            last_move = actor.move;
        }
        CHECK(advanced);
        if (cases[i].kind == 0x2c) CHECK(moved && actor.frame == 65);
        if (cases[i].kind == 0x3e) {
            CHECK(moved && reversed && (moves & 0x17) == 0x17);
            CHECK(!pe_re_scd_running(&run, cases[i].procedure));
        }
        if (cases[i].kind == 0x3f) {
            CHECK(part_moved && actor.frame == 59);
            pe_re_flag_set(&flags, 4, 0x6a, 1);
            pe_re_scd_exec(logic, &run, 2, 6);
            for (int ticks = 0; ticks < 8; ticks++) pe_re_scd_tick(logic, &flags, NULL, &run);
            CHECK(pe_re_scd_scene_actors(&run, &actor, 1) == 1 && actor.absolute_parts && actor.part_y[1] == -103);
        }
        printf("RE2 room 6-%02x: scene actor %02x, moves 0x%x, last frame %u\n",
               cases[i].room, cases[i].kind, moves, (unsigned)actor.frame);
        free(logic);
    }
}

static void test_room_effects(const char *store) {
    static PeReScdRun run;
    PeReFlags flags = {0};
    PeImpRoomLogic *room = NULL;
    PeReEffect effects[PE_RE_EFFECT_MAX];
    CHECK(!pe_imp_catalog_roomlogic(store, "re2:logic/100-0", &room, NULL, 0));
    if (!room) return;
    uint32_t coll_size = 0;
    const uint8_t *raw = pe_imp_logic_section(room, PE_IMP_LOGIC_COLL, NULL, &coll_size);
    PeRe2RoomCollision collision;
    if (!pe_imp_re2_collision_all(raw, coll_size, &collision)) {
        PeReSession street = {.game = pe_re_game_named("re2")};
        PeReEnemyPlacement zombie = {.slot = 0, .kind = 0x1f, .behaviour = 0x10c6,
                                    .killed_flag = 0x23, .x = 22813, .z = 210};
        street.run.works[2][0] = 1;
        street.run.works[2][PE_RE_MEMBER_ID] = zombie.kind;
        CHECK(pe_imp_re2_blocked_on(&collision, 0, zombie.x, zombie.z, 240));
        CHECK(pe_re_session_chase(&street, &collision, &zombie, 1, 20888, 7, 0) == 1);
        CHECK(!pe_imp_re2_blocked_on(&collision, 0, zombie.x, zombie.z, 240));
    }
    pe_re_scd_run(room, &flags, NULL, &run);
    pe_re_scd_exec(room, &run, 2, 6);
    pe_re_scd_tick(room, &flags, NULL, &run);
    CHECK(pe_re_scd_effects(&run, effects) >= 10);
    pe_re_scd_exec(room, &run, 2, 7);
    pe_re_scd_tick(room, &flags, NULL, &run);
    CHECK(pe_re_scd_effects(&run, effects) == 3);
    free(room);

    room = NULL;
    memset(&flags, 0, sizeof flags);
    flags.work[PE_RE_WORK_ROOM] = 1;
    CHECK(!pe_imp_catalog_roomlogic(store, "re2:logic/101-0", &room, NULL, 0));
    if (!room) return;
    pe_re_scd_run(room, &flags, NULL, &run);
    pe_re_scd_exec(room, &run, 2, 13);
    pe_re_scd_tick(room, &flags, NULL, &run);
    const int count = pe_re_scd_effects(&run, effects);
    CHECK(count > 1 && effects[0].id == 0x13);
    if (count) {
        /* Exercise the actor transform with one of the real glass instances: the first drawn, from
         * slot 95 down, moved onto the player (whose effects follow the player) */
        const int x = effects[0].x;
        int first = PE_RE_ESP_SLOTS - 1;
        while (first > 0 && !pe_re_esp_shown(&run.esp, (unsigned)first)) first--;
        run.esp.slot[first].pMat = pe_re_esp_mat(1, 0);
        run.works[0][PE_RE_MEMBER_CDIR_Y] = 0;
        run.works[0][PE_RE_MEMBER_POS_X] = 500;
        CHECK(pe_re_scd_effects(&run, effects) == count && effects[0].x == x + 500);
        run.works[0][PE_RE_MEMBER_POS_X] = 700;
        CHECK(pe_re_scd_effects(&run, effects) == count && effects[0].x == x + 700);
    }
    /* The full room can issue more bursts. Check expiry of this spawn in isolation. */
    memset(run.task, 0, sizeof run.task);
    run.len[1] = 0;
    for (int i = 0; i < 120; i++) pe_re_scd_tick(room, &flags, NULL, &run);
    CHECK(pe_re_scd_effects(&run, effects) == 0);
    free(room);
}

static void test_re2_script_mask_groups(const char *store) {
    static PeReScdRun run;
    PeReFlags flags = {0};
    PeImpRoomLogic *room = NULL;
    CHECK(!pe_imp_catalog_roomlogic(store, "re2:logic/105-0", &room, NULL, 0));
    if (!room) return;
    pe_re_scd_run(room, &flags, NULL, &run);
    /* Room 1-05's entry script disables group 1 on camera 6. */
    CHECK(!pe_re_flag(&flags, PE_RE_FG_PRI + 6, 1));
    CHECK(pe_re_flag(&flags, PE_RE_FG_PRI + 6, 2));
    CHECK(pe_re_flag(&flags, PE_RE_FG_PRI + 5, 1));
    free(room);
}

static void test_kendo_zombies(const char *store) {
    static PeReScdRun run;
    PeReFlags flags = {0};
    PeImpRoomLogic *room = NULL;
    flags.work[PE_RE_WORK_ROOM] = 1;
    CHECK(!pe_imp_catalog_roomlogic(store, "re2:logic/101-0", &room, NULL, 0));
    if (!room) return;
    pe_re_scd_run(room, &flags, NULL, &run);
    /* The opening setup parks all four window actors outside the shot. */
    for (int slot = 1; slot <= 4; slot++) {
        const int16_t *work = run.works[2 + slot];
        CHECK(work[0] && work[PE_RE_MEMBER_ID] == 0x1f);
        CHECK(work[PE_RE_MEMBER_POS_X] == -32000);
    }
    pe_re_scd_exec(room, &run, 2, 10);  /* the shop's window event */
    int entered = 0, grabbed = 0, taken = 0, fed = 0, released = 0;
    for (int tick = 0; tick < 450; tick++) {
        pe_re_scd_tick(room, &flags, NULL, &run);
        const int16_t *work = run.works[6];  /* first zombie that attacks Kendo */
        const PeReSceneMotion *z = &run.scene[4];
        if (run.camera == 9 && work[PE_RE_MEMBER_POS_X] > -30000) entered = 1;
        /* EM10_S0.C's grab on the zombie's sub bank 0: move 10 toward him, then 24 */
        if (work[PE_RE_MEMBER_ROUTINE0] == 8 && z->direct && z->bank == PE_RE_CLIP_SUB0 && z->move == 24) grabbed = 1;
        /* Kendo (works[2]) is handed the zombie's sub bank 1 and plays its move 13 (Spl_sce20) */
        if (run.works[2][PE_RE_MEMBER_ROUTINE0] == 4 && run.works[2][PE_RE_MEMBER_ROUTINE1] == 0x20 &&
            run.scene[0].direct && run.scene[0].bank == PE_RE_CLIP_SUB1 && run.scene[0].move == 13 &&
            pe_re_scd_clip_model(&run, 0, PE_RE_CLIP_SUB1) == pe_re_scd_clip_model(&run, 4, PE_RE_CLIP_SUB1)) taken = 1;
        if (grabbed && z->direct && z->bank == PE_RE_CLIP_SUB0 && z->move >= 18 && z->move <= 21) fed = 1;
        if (fed && work[PE_RE_MEMBER_ROUTINE0] == 1 && !(work[PE_RE_MEMBER_TYPE] & 0x4000)) released = 1;
    }
    printf("kendo scene: entered %d, grabbed %d, Kendo taken %d, fed %d, released %d\n",
           entered, grabbed, taken, fed, released);
    CHECK(entered && grabbed && taken && fed && released);
    free(room);
}

/* Stop_flg is the room's: neither a door taken with a message up nor a save made then leaves the next
 * room's enemies and partner stopped (3-0A's lift, whose partner has to walk to it). */
static void test_room_starts_unstopped(const PeReGame *game, unsigned player) {
    static PeReSession s;
    static uint8_t bytes[PE_RE_SAVE_SIZE];
    PeReSaved saved;
    char why[100];
    CHECK(!pe_re_session_start(&s, s_store, game, player, why, sizeof why));
    if (!s.game) return;
    memset(s.progress.flags.bits[PE_RE_FG_STOP], 0xFF, 4);
    memset(s.run.stop_keep, 0xFF, 4), s.run.stop_held = 1;             /* a message over a door's own stops */
    CHECK(!pe_re_session_enter(&s, s_store, 0, 1, 0, -16000, -14000, 0, why, sizeof why));
    CHECK(!pe_re_flag(&s.progress.flags, PE_RE_FG_STOP, 31 - 29) && !pe_re_flag(&s.entry.flags, PE_RE_FG_STOP, 31 - 29));
    memset(s.progress.flags.bits[PE_RE_FG_STOP], 0xFF, 4);
    pe_re_save_encode(&s, 1, bytes);
    pe_re_session_end(&s);
    CHECK(!pe_re_save_decode(bytes, &saved) && !pe_re_session_resume(&s, s_store, &saved, why, sizeof why));
    CHECK(!pe_re_flag(&s.progress.flags, PE_RE_FG_STOP, 31 - 29));
    pe_re_session_end(&s);
    printf("ok: a room starts with nothing stopped, by a door or from a save\n");
}

/* 6-05 opens on a lift: Pos_set puts her at -2400 and Add_speed lowers her to the floor below. */
static void test_lift_carries_player(const PeReGame *game, unsigned player) {
    static PeReSession s;
    char why[100];
    CHECK(!pe_re_session_start(&s, s_store, game, player, why, sizeof why));
    if (!s.game) return;
    if (pe_re_session_enter(&s, s_store, 5, 5, 0, -24500, -24000, 0, why, sizeof why)) {
        CHECK(0);
        pe_re_session_end(&s);
        return;
    }
    s.floor = 0;
    int top = 0, last = 0, steps = 0, down = 0;
    for (int tick = 0; tick < 900 && !down; tick++) {
        pe_re_session_tick(&s);
        s.moved = 0;
        const int y = pe_re_session_height(&s);
        if (y < top) top = y;
        else if (y > last) steps++;
        last = y;
        down = top <= -2300 && s.floor == 0 && y > -100;
    }
    CHECK(top <= -2300 && down && steps > 10);
    pe_re_session_tick(&s);                       /* walks off: on the ground */
    s.moved = 0, s.put = 0, s.x += 200;
    pe_re_session_tick(&s);
    CHECK(s.floor == 0 && pe_re_session_height(&s) > -100);
    pe_re_session_end(&s);
    printf("ok: 6-05's lift carries her from %d down to the floor in %d steps\n", top, steps);
}

static void test_kendo_common_effects(const PeReGame *game, unsigned player) {
    if (player) return;                         /* this common muzzle cue is in Leon's procedure 31 */
    PeReSession s;
    char why[100];
    CHECK(!pe_re_session_start(&s, s_store, game, player, why, sizeof why));
    if (!s.game) return;
    if (pe_re_session_enter(&s, s_store, 0, 1, 0, -16000, -14000, 0, why, sizeof why)) {
        CHECK(0);
        pe_re_session_end(&s);
        return;
    }
    pe_re_scd_exec(s.logic, &s.run, 2, 31);
    int seen = 0;
    for (int tick = 0; tick < 8 && !seen; tick++) {
        pe_re_session_tick(&s);
        PeReEffect effects[PE_RE_EFFECT_MAX];
        const int count = pe_re_scd_effects(&s.run, effects);
        /* Esp_move retires the 01 emitter before drawing. Check both the
         * authored attachment and the visible common 03 sprite at its muzzle. */
        int emitter = 0;
        for (int j = 0; j < PE_RE_ESP_SLOTS; ++j) {
            const PeReEspWork *e = &s.run.esp.slot[j];
            if (e->Id == 1 && e->pMat.kind == 0xcb && !e->pMat.no && e->tag) emitter = 1;
        }
        for (int i = 0; i < count; i++) {
            if (!emitter || effects[i].id != 3 || effects[i].attachment != 0xcb) continue;
            CHECK(effects[i].target == 0 && effects[i].common.page && effects[i].common.palette);
            CHECK(effects[i].x == 150 && (effects[i].y == 1300 || effects[i].y == 1800));
            seen = 1;
        }
    }
    CHECK(seen);
    pe_re_session_end(&s);
}

static void test_cutscene_turn(void) {
    PeReActorDestination turn = {.mode = PE_RE_DEST_TURN, .x = 440, .z = 64};
    double x = -16233, z = -12483;
    int facing = 4032;
    CHECK(!pe_re_actor_destination_step(&turn, &x, &z, &facing));
    CHECK(facing == 4096 && x == -16233 && z == -12483);
    for (int i = 0; i < 5; i++)
        CHECK(!pe_re_actor_destination_step(&turn, &x, &z, &facing));
    CHECK(pe_re_actor_destination_step(&turn, &x, &z, &facing));
    CHECK(facing == 4416 && x == -16233 && z == -12483);

    /* Kendo's walk (mode 4, SPL_TBL.H row 8: 0x3C a tick, turn 0x30): turn in place until within 0x15E of
     * the point, then step 60 a tick while steering, stopping within 100 of it. */
    PeReActorDestination walk = {.moving = 1, .mode = 4, .x = 0, .z = 0, .retail = 1, .speed = 0x3C, .turn = 0x30};
    x = -3000, z = 0, facing = 2048 + 1024;                   /* 90 degrees off the point */
    int ticks = 0, turned = 0;
    while (!pe_re_actor_destination_step(&walk, &x, &z, &facing) && ++ticks < 200) {
        if (!walk.phase) CHECK(x == -3000 && z == 0);
        else if (!turned) turned = ticks;
    }
    CHECK(turned > 1 && ticks < 200 && hypot(x, z) < 100 && hypot(x, z) > 0);
    CHECK(ticks - turned >= (3000 - 100) / 0x3C - 1);
    /* mode 9 (Subpl_dir) turns toward the point and arrives without moving */
    PeReActorDestination look = {.moving = 1, .mode = 9, .x = 0, .z = 3000, .retail = 1, .turn = 0x58};
    x = 0, z = 0, facing = 0;
    for (ticks = 0; ticks < 100 && !pe_re_actor_destination_step(&look, &x, &z, &facing); ticks++) {}
    CHECK(ticks < 100 && x == 0 && z == 0 && ((facing - 3072) & 4095) <= 0x15E);
}

/* Plc_dest's clips for a person (Kendo, Id 0x48), as Spl_sce04-09 play them (SPL_SCE.C): the walk is
 * move 0 of sub bank 0, the back steps (modes 7 and 8) moves 0 and 1 of the actor's own bank (the bank
 * Spl_Scenario is handed, SPL.C), played forward, and the idle after arriving move 2 of sub bank 0.
 * Playing sub bank 0's walk (reversed or not) for a back step, or naming the wrong bank, had people walk
 * one way while their legs walked the other. */
static PeImpRoomLogic *script_room(const uint8_t *code, size_t n);
static void person_walk_run(uint8_t mode, uint8_t model_type, PeReScdRun *run, PeImpRoomLogic **out) {
    const uint8_t code[] = {
        0x44, 0, 0, 0x48, 0, 0, 0, 0, model_type, 0xff, 0, 0, 0, 0, 0, 0, 0, 0x08, 0, 0, 0, 0,   /* Kendo, slot 0, back to x+ */
        0x2e, 3, 0,                                                    /* work: enemy 0 */
        0x40, 0, mode, 0x10, 0xe8, 0x03, 0, 0                          /* plc_dest: to x 1000 */
    };
    *out = script_room(code, sizeof code);
    CHECK(*out);
    if (!*out) return;
    PeReFlags flags = {0};
    memset(run, 0, sizeof *run);
    pe_re_scd_run(*out, &flags, NULL, run);
}

static const PeReSceneActor *find_actor(PeReSceneActor *actors, int n, unsigned slot) {
    for (int i = 0; i < n; i++)
        if (actors[i].slot == slot) return &actors[i];
    return NULL;
}

static void test_person_walk_clips(void) {
    static const struct { uint8_t mode, bank, move; } k[] = {
        {4, PE_RE_CLIP_SUB0, 0}, {5, PE_RE_CLIP_SUB0, 0}, {7, PE_RE_CLIP_OWN, 0}, {8, PE_RE_CLIP_OWN, 1},
    };
    for (size_t i = 0; i < sizeof k / sizeof k[0]; i++) {
        static PeReScdRun run;
        PeImpRoomLogic *room = NULL;
        person_walk_run(k[i].mode, i == 2 ? 0x40 : 0, &run, &room);
        if (!room) continue;
        CHECK(run.enemy_dest[0].moving && run.enemy_dest[0].retail && run.enemy_dest[0].mode == k[i].mode);
        PeReSceneActor actors[16];
        int n = pe_re_scd_scene_actors(&run, actors, 16);
        const PeReSceneActor *a = find_actor(actors, n, 0);
        CHECK(a && a->direct && a->clip_bank == k[i].bank && a->move == k[i].move && !a->reverse && a->loop);
        CHECK(a && a->own_from_player == (i == 2));
        /* walk to the point: back steps face away from it the whole way (Spl_sce_mv02's negated turn) */
        PeReFlags flags = {0};
        int ticks = 0, wrong_way = 0, ran = 0;
        for (; ticks < 400 && run.enemy_dest[0].moving; ticks++) {
            pe_re_scd_tick(room, &flags, NULL, &run);
            const int facing = run.works[2][PE_RE_MEMBER_CDIR_Y] & 4095;
            if (k[i].mode >= 7 && run.enemy_dest[0].moving && ((facing - 2048) & 4095) > 0x200 &&
                ((2048 - facing) & 4095) > 0x200) wrong_way = 1;
            if (k[i].mode == 5 && run.enemy_dest[0].phase) {     /* Spl_sce05 runs (sub bank 0, move 1) once facing it */
                CHECK(run.scene[0].bank == PE_RE_CLIP_SUB0 && run.scene[0].move == 1);
                ran = 1;
                break;
            }
        }
        if (k[i].mode == 5) {
            CHECK(ran);
            free(room);
            continue;
        }
        CHECK(ticks < 400 && !wrong_way && abs(run.works[2][PE_RE_MEMBER_POS_X] - 1000) < 100);
        n = pe_re_scd_scene_actors(&run, actors, 16);
        a = find_actor(actors, n, 0);
        CHECK(a && a->clip_bank == PE_RE_CLIP_SUB0 && a->move == 2 && !a->reverse);   /* Spl_sce06's idle */
        free(room);
    }
}

/* A scripted zombie grab (EM10_S0.C Em10_sce02, SPL_SCE.C Spl_sce20), with clips 30 frames long whose
 * travel is 10 a frame along x (model frame): the zombie plays its sub bank 0's move 10 toward Kendo,
 * cut at frame 17, then move 24; Kendo is handed the zombie's sub bank 1 and plays its move 13 from the
 * base the two share, turned half a turn, holding the last frame; the zombie then feeds (18-20). */
static int grab_clip_frames(void *ctx, unsigned slot, unsigned bank, unsigned move) {
    (void)ctx, (void)slot, (void)bank, (void)move;
    return 30;
}
static int grab_clip_speed(void *ctx, unsigned slot, unsigned bank, unsigned move, unsigned frame, int16_t out[3]) {
    (void)ctx, (void)slot, (void)bank, (void)move;
    out[0] = (int16_t)(10 * (int)frame), out[1] = 0, out[2] = 0;
    return 1;
}
static void test_zombie_grab(void) {
    const uint8_t code[] = {
        0x44, 0, 0, 0x48, 0, 0, 0, 0, 0, 0xff, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,            /* Kendo, slot 0, at 0 */
        0x44, 0, 1, 0x1f, 0, 0, 0, 0, 0, 0xff, 0xdc, 0x05, 0, 0, 0, 0, 0, 0x08, 0, 0, 0, 0,   /* zombie, x 1500, facing x- */
        0x2e, 3, 1,                                                    /* work: enemy 1 */
        0x34, 26, 2, 0,                                                /* Sce_free3: Kendo's work */
        0x34, 3, 2, 0,                                                 /* Routine_1 2: grab */
        0x34, 2, 8, 0                                                  /* Routine_0 8: the scenario routine */
    };
    PeImpRoomLogic *room = script_room(code, sizeof code);
    CHECK(room);
    if (!room) return;
    static PeReScdRun run;
    memset(&run, 0, sizeof run);
    PeReFlags flags = {0};
    const PeReScdHost host = {.clip_frames = grab_clip_frames, .clip_speed = grab_clip_speed};
    pe_re_scd_run(room, &flags, &host, &run);
    CHECK(run.works[3][PE_RE_MEMBER_ROUTINE0] == 8 && run.works[3][PE_RE_MEMBER_ROUTINE1] == 2);
    int saw10 = 0, saw24 = 0, fed = 0, taken = 0, held = 0, closer = 0, kendo_moved = 0;
    int16_t kendo_x = 0;
    for (int tick = 0; tick < 150; tick++) {
        pe_re_scd_tick(room, &flags, &host, &run);
        const PeReSceneMotion *z = &run.scene[1];
        if (z->active && z->direct && z->bank == PE_RE_CLIP_SUB0 && z->move == 10) {
            saw10 = 1;
            CHECK(!saw24 && run.works[2][PE_RE_MEMBER_ROUTINE0] != 4);
            if (run.works[3][PE_RE_MEMBER_POS_X] < 1500) closer = 1;
        }
        if (z->active && z->direct && z->bank == PE_RE_CLIP_SUB0 && z->move == 24) {
            CHECK(saw10);
            saw24 = 1;
        }
        if (run.works[3][PE_RE_MEMBER_ROUTINE1] == 3 && z->active && z->move >= 18 && z->move <= 21) fed = 1;
        if (run.works[2][PE_RE_MEMBER_ROUTINE0] == 4 && run.works[2][PE_RE_MEMBER_ROUTINE1] == 0x20) {
            if (!run.scene[0].routine) continue;                  /* its routine starts on its next frame */
            if (!taken) kendo_x = run.works[2][PE_RE_MEMBER_POS_X];
            else if (run.works[2][PE_RE_MEMBER_POS_X] != kendo_x) kendo_moved = 1;
            taken = 1;
            PeReSceneActor actors[16];
            const int n = pe_re_scd_scene_actors(&run, actors, 16);
            const PeReSceneActor *a = find_actor(actors, n, 0);
            CHECK(a && a->direct && a->clip_bank == PE_RE_CLIP_SUB1 && a->move == 13 && a->clip_kind == 0x1f && !a->loop);
            CHECK(pe_re_scd_clip_model(&run, 0, PE_RE_CLIP_SUB1) == 0x1f && pe_re_scd_clip_model(&run, 0, PE_RE_CLIP_SUB0) == 0x48);
            if (run.works[2][PE_RE2_MEMBER_ROUTINE2] == 2) held = 1;
        }
    }
    CHECK(saw10 && closer && saw24 && taken && kendo_moved && held && fed);
    free(room);
}

/* The wall arms (RE2's 0x2D, EM2D's behaviour): hidden in the wall as placed, the other side's arm
 * parts hidden; within 3000 and nearly in front it breaks out, pushing 50 a frame for 11 frames; nearer
 * it comes out at its place (the out sound from its second time out) and reaches; the hand (taken as 800
 * in front, no host part places) near her swings, then holds her: pinned to the hand, controls locked,
 * 150 frames less 3 for each frame a key is pressed; then it pulls back and is gone. */
static void test_wall_arm(void) {
    const uint8_t code[] = {
        0x44, 0, 0, 0x2d, 0x10, 0, 0, 0, 0, 0xff, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,   /* arm, at 0 facing x+ */
    };
    PeImpRoomLogic *room = script_room(code, sizeof code);
    CHECK(room);
    if (!room) return;
    static PeReScdRun run;
    memset(&run, 0, sizeof run);
    PeReFlags flags = {0};
    PeReScdHost host = {0};
    pe_re_scd_run(room, &flags, &host, &run);
    const PeReWallArmRule *a = pe_re_wall_arm(pe_re_reach_rules("re2"), 0x2d);
    CHECK(a && !pe_re_wall_arm(pe_re_reach_rules(NULL), 0x2d) && !pe_re_wall_arm(pe_re_reach_rules("re2"), 0x2c));
    if (!a) { free(room); return; }
    int16_t *w = run.works[2], *me = run.works[0];
    me[PE_RE_MEMBER_POS_X] = 5000;
    for (int t = 0; t < 30; t++) pe_re_scd_tick(room, &flags, &host, &run);
    CHECK((run.em_hidden & 1) && run.em_routine[0].routine == 1 && run.em_routine[0].step == 2);
    CHECK(w[PE_RE_MEMBER_POS_X] == -a->inset);                    /* pushed back into the wall */
    PeReSceneActor actors[16];
    int n = pe_re_scd_scene_actors(&run, actors, 16);
    const PeReSceneActor *arm = find_actor(actors, n, 0);
    CHECK(arm && arm->part_hidden == 0x7F00u);                    /* side 0: parts 8 to 14 hidden */
    /* 2700 from it (2300 from its place): it breaks through, 50 a frame; once within 2500 it comes out at
     * its place, with the out sound this second time */
    me[PE_RE_MEMBER_POS_X] = 2300;
    int pushed = 0, out_sounds = 0, burst = 0, swung = 0;
    int16_t last = w[PE_RE_MEMBER_POS_X];
    for (int t = 0; t < 40 && run.em_routine[0].routine == 1; t++) {
        pe_re_scd_tick(room, &flags, &host, &run);
        if (run.em_routine[0].routine == 1 && run.em_routine[0].step == 3) {
            burst = 1;
            CHECK(!(run.em_hidden & 1) && !out_sounds);       /* its first time out is silent */
        }
        if (w[PE_RE_MEMBER_POS_X] - last == a->burst_step) pushed++;
        last = w[PE_RE_MEMBER_POS_X];
        for (int k = 0; k < run.em_se_count; k++)
            if (run.em_se[k].se == a->se_out && run.em_se[k].bank == a->sound_bank) out_sounds++;
        run.em_se_count = 0;
    }
    CHECK(burst && pushed >= 4 && pushed < a->burst_steps && out_sounds == 1);
    CHECK(run.em_routine[0].routine == 2 && w[PE_RE_MEMBER_POS_X] == 0 && !(run.em_hidden & 1));
    /* nearer: out at its place, reaching, then swinging and holding her */
    me[PE_RE_MEMBER_POS_X] = 1300;
    int t = 0;
    for (; t < 200 && !run.held_by; t++) {
        pe_re_scd_tick(room, &flags, &host, &run);
        if (run.em_routine[0].routine == 3) swung = 1;
        run.em_se_count = 0;
        if (!run.held_by) me[PE_RE_MEMBER_POS_X] = 1300, me[PE_RE_MEMBER_POS_Z] = 0;
    }
    CHECK(swung && run.held_by == 1 && w[PE_RE_MEMBER_POS_X] == 0);
    pe_re_scd_tick(room, &flags, &host, &run);                    /* the hold's first frame takes her */
    CHECK(run.player_set && me[PE_RE_MEMBER_POS_X] == a->hand_ahead && me[PE_RE_MEMBER_POS_Z] == 0);
    CHECK(run.hold_left == a->hold_time - 1 || run.hold_left == a->hold_time);
    static PeReSession s;
    memset(&s, 0, sizeof s);
    s.run.held_by = run.held_by;
    CHECK(pe_re_session_controls_locked(&s));
    /* pressing every frame frees her in about a third of the time */
    host.key_trg = 0x40;
    int held = 0, hold_sound = 0;
    for (t = 0; t < 200 && run.held_by; t++, held++) {
        pe_re_scd_tick(room, &flags, &host, &run);
        for (int k = 0; k < run.em_se_count; k++)
            if (run.em_se[k].se == a->se_hold[0] || run.em_se[k].se == a->se_hold[1]) hold_sound = 1;
        run.em_se_count = 0;
    }
    CHECK(!run.held_by && hold_sound && held >= a->hold_time / 3 - 2 && held <= a->hold_time / 3 + 2);
    host.key_trg = 0;
    int pull_sound = 0, pulled = 0;
    for (t = 0; t < 200 && run.em_routine[0].routine != 7; t++) {
        pe_re_scd_tick(room, &flags, &host, &run);
        if (run.em_routine[0].routine == 5) pulled = 1;
        for (int k = 0; k < run.em_se_count; k++) if (run.em_se[k].se == a->se_pull) pull_sound = 1;
        run.em_se_count = 0;
    }
    CHECK(pulled && pull_sound && run.em_routine[0].routine == 7 && (run.em_hidden & 1));
    CHECK(run.hold_cooldown > 0 && run.hold_cooldown < a->cooldown);   /* counting down, on the 0x10 arm */
    CHECK(w[PE_RE_MEMBER_POS_X] < 0);                              /* back into the wall */
    for (t = 0; t < 60; t++) pe_re_scd_tick(room, &flags, &host, &run);
    CHECK(run.em_routine[0].routine == 7 && (run.em_hidden & 1) && !run.held_by);   /* gone for good */
    free(room);
}

/* Another arm has her: a second arm's swing near her waits on its hold move, then reaches again. */
static void test_wall_arm_waits(void) {
    const uint8_t code[] = {
        0x44, 0, 0, 0x2d, 0x10, 0, 0, 0, 0, 0xff, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
        0x44, 0, 1, 0x2d, 0x01, 0, 0, 0, 0, 0xff, 0, 0, 0xc8, 0, 0, 0, 0, 0, 0, 0, 0, 0,   /* side 1, z 200 */
    };
    PeImpRoomLogic *room = script_room(code, sizeof code);
    CHECK(room);
    if (!room) return;
    static PeReScdRun run;
    memset(&run, 0, sizeof run);
    PeReFlags flags = {0};
    const PeReScdHost host = {0};
    pe_re_scd_run(room, &flags, &host, &run);
    run.works[0][PE_RE_MEMBER_POS_X] = 1300;
    int waited = 0, reached_after = 0;
    for (int t = 0; t < 400; t++) {
        if (!run.held_by) run.works[0][PE_RE_MEMBER_POS_X] = 1300, run.works[0][PE_RE_MEMBER_POS_Z] = 100;
        pe_re_scd_tick(room, &flags, &host, &run);
        run.em_se_count = 0;
        const int other = run.held_by == 1 ? 1 : run.held_by == 2 ? 0 : -1;
        if (other >= 0 && run.em_routine[other].routine == 6) waited = 1;
        if (waited && !run.held_by && (run.em_routine[0].routine == 2 || run.em_routine[1].routine == 2))
            reached_after = 1;
    }
    PeReSceneActor actors[16];
    const int n = pe_re_scd_scene_actors(&run, actors, 16);
    const PeReSceneActor *side1 = find_actor(actors, n, 1);
    CHECK(waited && reached_after);
    CHECK(!side1 || side1->part_hidden == 0x7Fu << 1);           /* side 1: parts 1 to 7 hidden */
    free(room);
}

/* A zombie climbing in (type 0x0A): held on the room's move 0 at its first frame until Sce_free0 bit 0,
 * then the move with its travel; at its end its type is 6 (0x4000 cleared) and it chases. */
static void test_zombie_break_in(void) {
    const uint8_t code[] = {
        0x44, 0, 0, 0x10, 0x0a, 0x40, 0, 0, 0, 0xff, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    };
    PeImpRoomLogic *room = script_room(code, sizeof code);
    CHECK(room);
    if (!room) return;
    static PeReScdRun run;
    memset(&run, 0, sizeof run);
    PeReFlags flags = {0};
    const PeReScdHost host = {.clip_frames = grab_clip_frames, .clip_speed = grab_clip_speed};
    pe_re_scd_run(room, &flags, &host, &run);
    int16_t *w = run.works[2];
    run.works[0][PE_RE_MEMBER_POS_X] = 5000;
    for (int t = 0; t < 20; t++) {
        pe_re_scd_tick(room, &flags, &host, &run);
        CHECK(run.scene[0].active && run.scene[0].bank == PE_RE_CLIP_ROOM && run.scene[0].move == 0 &&
              run.scene[0].elapsed == 0);
    }
    CHECK(w[PE_RE_MEMBER_POS_X] == 0 && run.em_routine[0].routine == 1);
    w[PE_RE_MEMBER_SCE_FREE0] |= 1;
    int t = 0;
    for (; t < 100 && run.em_routine[0].routine != 0xFF; t++) pe_re_scd_tick(room, &flags, &host, &run);
    CHECK(t >= 29 && t <= 32 && w[PE_RE_MEMBER_POS_X] > 200);
    CHECK((uint16_t)w[PE_RE_MEMBER_TYPE] == 6);
    free(room);
}

/* Crows the room's script sends in (pe_re_reach.c, RE2's EM21 scene forms): perched until Sce_free0 bit
 * 0, then awake; rushing on bit 1: its own move 4, its wing sound, 300 forward and 20 up a frame for
 * 4 + 61 frames, then free; crashing in: out of sight until bit 2, then 300 forward less 10 a frame
 * for 7 frames (1890 in all), then free. */
static void crow_scene(uint8_t form, uint16_t release, PeReScdRun *run, PeImpRoomLogic **out) {
    const uint8_t code[] = {
        0x44, 0, 0, 0x21, form, 0x40, 0, 0, 0, 0xff, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    };
    PeImpRoomLogic *room = script_room(code, sizeof code);
    *out = room;
    CHECK(room);
    if (!room) return;
    memset(run, 0, sizeof *run);
    PeReFlags flags = {0};
    pe_re_scd_run(room, &flags, NULL, run);
    run->works[0][PE_RE_MEMBER_POS_X] = 1000;          /* near enough to wake an ordinary crow */
    for (int t = 0; t < 20; t++) pe_re_scd_tick(room, &flags, NULL, run);
    CHECK(run->em_routine[0].routine == 1 + form && !run->em_alerted[0]);
    CHECK(run->works[2][PE_RE_MEMBER_POS_X] == 0 && run->works[2][PE_RE_MEMBER_POS_Z] == 0);
    run->works[2][PE_RE_MEMBER_SCE_FREE0] = (int16_t)release;
}
static void test_crow_fly_in(void) {
    static PeReScdRun run;
    PeReFlags flags = {0};
    PeImpRoomLogic *room = NULL;
    int16_t *w = run.works[2];

    crow_scene(0, 1, &run, &room);
    if (room) {
        CHECK(run.scene[0].active && run.scene[0].bank == PE_RE_CLIP_OWN && run.scene[0].move == 0);
        pe_re_scd_tick(room, &flags, NULL, &run);
        CHECK(run.em_routine[0].routine == 0xFF && run.em_alerted[0] && !w[PE_RE_MEMBER_SCE_FREE0] &&
              (uint16_t)w[PE_RE_MEMBER_TYPE] == 0);
        free(room);
    }

    crow_scene(1, 2, &run, &room);
    if (room) {
        pe_re_scd_tick(room, &flags, NULL, &run);
        CHECK(run.scene[0].bank == PE_RE_CLIP_OWN && run.scene[0].move == 4 && !w[PE_RE_MEMBER_SCE_FREE0]);
        CHECK(run.em_se_count >= 1 && run.em_se[0].bank == 7 && run.em_se[0].se == 1);
        int t = 1;
        for (; t < 100 && run.em_routine[0].routine != 0xFF; t++) pe_re_scd_tick(room, &flags, NULL, &run);
        CHECK(t == 65 && run.em_alerted[0] && (uint16_t)w[PE_RE_MEMBER_TYPE] == 1);
        CHECK(w[PE_RE_MEMBER_POS_Y] <= -20 * 65 && w[PE_RE_MEMBER_POS_Z] < -10000);   /* toward its two points */
        free(room);
    }

    crow_scene(2, 4, &run, &room);
    if (room) {
        CHECK(run.em_hidden & 1);
        pe_re_scd_tick(room, &flags, NULL, &run);
        CHECK(!(run.em_hidden & 1) && run.scene[0].move == 4);
        int t = 1;
        for (; t < 100 && run.em_routine[0].routine != 0xFF; t++) pe_re_scd_tick(room, &flags, NULL, &run);
        const double gone = hypot(w[PE_RE_MEMBER_POS_X], w[PE_RE_MEMBER_POS_Z]);
        CHECK(t == 7 && gone > 1880 && gone < 1900 && w[PE_RE_MEMBER_POS_Y] > -100 && run.em_alerted[0]);
        free(room);
    }
    const PeReFlyInRule *a = pe_re_fly_in(pe_re_reach_rules("re2"), 0x21);
    CHECK(a && a->wake_range == 1800 && !pe_re_fly_in(pe_re_reach_rules("re2"), 0x22) &&
          !pe_re_fly_in(pe_re_reach_rules(NULL), 0x21));
}

/* A zombie reaching through a window (Sce_free0 0xC000, facing 0x400): Sce_free1 0x4000 while it
 * reaches, turned toward 0x400 at 0x20 a frame, then the room's moves 2 to 5 for 60 to 187 frames,
 * then it chases. */
static void test_zombie_window_reach(void) {
    const uint8_t code[] = {
        0x44, 0, 0, 0x10, 0, 0, 0, 0, 0, 0xff, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    };
    PeImpRoomLogic *room = script_room(code, sizeof code);
    CHECK(room);
    if (!room) return;
    static PeReScdRun run;
    memset(&run, 0, sizeof run);
    PeReFlags flags = {0};
    const PeReScdHost host = {.clip_frames = grab_clip_frames};
    pe_re_scd_run(room, &flags, &host, &run);
    int16_t *w = run.works[2];
    run.works[0][PE_RE_MEMBER_POS_X] = 5000;
    w[PE_RE_MEMBER_SCE_FREE0] = (int16_t)0xC400;
    run.em_reach[0] = 1;
    int t = 0, turned = 0, room_moves = 0, other = 0;
    for (; t < 400 && run.em_reach[0]; t++) {
        pe_re_scd_tick(room, &flags, &host, &run);
        if (!run.em_reach[0]) break;
        CHECK((uint16_t)w[PE_RE_MEMBER_SCE_FREE1] & 0x4000);
        if (!turned && run.em_routine[0].step >= 2) turned = t;
        if (run.scene[0].bank == PE_RE_CLIP_ROOM) {
            if (run.scene[0].move >= 2 && run.scene[0].move <= 5) room_moves++;
            else other = 1;
        }
    }
    CHECK(!run.em_reach[0] && run.em_routine[0].routine == 0xFF);
    CHECK(turned >= 0x400 / 0x20 - 2 && turned <= 0x400 / 0x20 + 1);
    CHECK(((w[PE_RE_MEMBER_CDIR_Y] - 0x400) & 0xFFF) <= 0x40 || ((0x400 - w[PE_RE_MEMBER_CDIR_Y]) & 0xFFF) <= 0x40);
    CHECK(room_moves >= 59 && room_moves <= 188 && !other);
    free(room);
}

/* Tank controls (pe_re_tank.c): RE2's turns by move and life class, its stick steps, up before down, and
 * nothing in it reads a camera, so a held pad takes her the same way through any cut. */
static PeReTankStep tank(const PeReTankRule *r, int up, int down, int left, int right, int sx, int sy,
                         int running, int life, int life_max, int poisoned) {
    const PeReTankInput in = {up, down, left, right, sx, sy, running, life, life_max, poisoned};
    return pe_re_tank_step(r, &in);
}

static void test_tank_rule(void) {
    const PeReTankRule *r = pe_re_tank_rule("re2");
    CHECK(r != NULL);
    CHECK(pe_re_tank_rule("nope") == NULL && pe_re_tank_rule(NULL) == NULL);
    if (!r) return;
    PeReTankStep t = tank(r, 0, 0, 0, 1, 0, 0, 0, 200, 200, 0);         /* standing, right, fine */
    CHECK(t.move == PE_RE_TANK_STAND && t.turn == 80 && t.life_class == PE_RE_TANK_FINE);
    t = tank(r, 0, 0, 1, 0, 0, 0, 0, 100, 200, 0);                      /* caution below 101 of 200 */
    CHECK(t.turn == -48 && t.life_class == PE_RE_TANK_CAUTION);
    t = tank(r, 0, 0, 0, 1, 0, 0, 0, 20, 200, 0);                       /* danger below 21 */
    CHECK(t.turn == 32 && t.life_class == PE_RE_TANK_DANGER);
    t = tank(r, 0, 0, 0, 1, 0, 0, 0, 200, 200, 1);                      /* poison is caution */
    CHECK(t.turn == 48);
    t = tank(r, 0, 0, 0, 1, 0, 0, 0, 50, 100, 0);                       /* another scale: the same share */
    CHECK(t.life_class == PE_RE_TANK_CAUTION);
    t = tank(r, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0);                          /* life unknown: fine */
    CHECK(t.life_class == PE_RE_TANK_FINE);
    t = tank(r, 1, 0, 1, 0, 0, 0, 0, 200, 200, 0);                      /* walking, left */
    CHECK(t.move == PE_RE_TANK_WALK && t.turn == -40);
    t = tank(r, 1, 0, 1, 0, 0, 0, 1, 200, 200, 0);                      /* running, left */
    CHECK(t.move == PE_RE_TANK_RUN && t.turn == -56);
    t = tank(r, 0, 1, 0, 1, 0, 0, 1, 200, 200, 0);                      /* back never runs */
    CHECK(t.move == PE_RE_TANK_BACK && t.turn == 40);
    t = tank(r, 1, 1, 0, 0, 0, 0, 0, 200, 200, 0);                      /* up before down */
    CHECK(t.move == PE_RE_TANK_WALK && t.turn == 0);
    t = tank(r, 0, 0, 0, 0, 0, -81, 0, 200, 200, 0);                    /* stick past 80 walks */
    CHECK(t.move == PE_RE_TANK_WALK);
    t = tank(r, 0, 0, 0, 0, 0, -80, 0, 200, 200, 0);
    CHECK(t.move == PE_RE_TANK_STAND);
    t = tank(r, 0, 0, 0, 0, 48, 0, 0, 200, 200, 0);                     /* stick at 48: no turn */
    CHECK(t.turn == 0);
    t = tank(r, 0, 0, 0, 0, -60, 0, 0, 200, 200, 0);                    /* step 1: 80 x 16 / 100 */
    CHECK(t.turn == -12);
    t = tank(r, 0, 0, 0, 0, 127, 0, 0, 200, 200, 0);                    /* all the way: 80 x 105 / 100 */
    CHECK(t.turn == 84);
    t = tank(r, 0, 0, 0, 1, -127, 0, 0, 200, 200, 0);                   /* a button first */
    CHECK(t.turn == 80);
    int frames = 0, yaw = 0;                                            /* a full turn standing */
    while (yaw < 4096 && frames < 1000) yaw += tank(r, 0, 0, 0, 1, 0, 0, 0, 200, 200, 0).turn, frames++;
    CHECK(frames == 52);
    CHECK(pe_re_tank_step(NULL, NULL).move == PE_RE_TANK_STAND);
    for (int i = 0; i < PE_RE_TANK_MOVES; i++)                          /* every row filled */
        for (int j = 0; j < PE_RE_TANK_CLASSES; j++) CHECK(r->turn[i][j] > 0);
    CHECK(r->back_share > 0 && r->back_share <= 1);
}

/* The stick through a camera cut (pe_re_walk_axes.h): a held stick keeps the old camera's axes, also
 * when steered a little or rolled to a diagonal, and through a short pass over the middle; steered well
 * away it turns to the new camera's a little a frame, never in one jump; let go, the camera on screen
 * applies. Walking back through the cut finds the axes it held. */
static double axes_angle(const PeReWalkAxes *a, double rx, double rz) {
    return fabs(atan2(a->right_x * rz - a->right_z * rx, a->right_x * rx + a->right_z * rz));
}
static void test_walk_axes_through_cut(void) {
    const PeReWalkAxesRule *r = pe_re_walk_axes_rule();
    CHECK(r && r->release_frames > 1 && r->steer_cos > 0 && r->steer_cos < 0.9 && r->turn > 0 && r->turn < 0.3);
    PeReWalkAxes a = {0};
    const double ax = 1, az = 0, bx = 0, bz = 1;           /* camera A, then camera B a quarter turn round */
    pe_re_walk_axes_step(&a, r, 0, -1, ax, az);            /* up, under A */
    CHECK(a.held && axes_angle(&a, ax, az) < 1e-9);
    for (int t = 0; t < 30; t++) pe_re_walk_axes_step(&a, r, 0, -1, bx, bz);   /* the cut: still A */
    CHECK(a.cut && axes_angle(&a, ax, az) < 1e-9);
    pe_re_walk_axes_step(&a, r, 1, -1, bx, bz);            /* rolled to up and right: still A */
    pe_re_walk_axes_step(&a, r, sin(0.7), -cos(0.7), bx, bz);   /* steered 40 degrees: still A */
    CHECK(axes_angle(&a, ax, az) < 1e-9);
    for (int t = 0; t < r->release_frames - 1; t++) pe_re_walk_axes_step(&a, r, 0, 0, bx, bz);
    CHECK(a.held && axes_angle(&a, ax, az) < 1e-9);        /* a pass over the middle isn't a let go */
    pe_re_walk_axes_step(&a, r, 0, -1, bx, bz);
    CHECK(axes_angle(&a, ax, az) < 1e-9);
    /* steered a quarter turn: the axes turn to B, at most `turn` a frame */
    double last = 0;
    int t = 0, jump = 0;
    for (; t < 100 && axes_angle(&a, bx, bz) > 1e-9; t++) {
        pe_re_walk_axes_step(&a, r, 1, 0, bx, bz);
        const double moved = axes_angle(&a, ax, az);
        if (moved - last > r->turn + 1e-9) jump = 1;
        last = moved;
    }
    CHECK(!jump && t > 3 && t < 100 && !a.cut);
    CHECK(fabs(hypot(a.right_x, a.right_z) - 1) < 1e-6);
    /* a new cut, then back through it before steering: the held axes are the camera's again */
    pe_re_walk_axes_step(&a, r, 1, 0, ax, az);
    CHECK(a.cut && axes_angle(&a, bx, bz) < 1e-9);
    pe_re_walk_axes_step(&a, r, 1, 0, bx, bz);
    CHECK(!a.cut && axes_angle(&a, bx, bz) < 1e-9);
    /* let go under A: A applies */
    pe_re_walk_axes_step(&a, r, 1, 0, ax, az);
    for (int k = 0; k < r->release_frames; k++) pe_re_walk_axes_step(&a, r, 0, 0, ax, az);
    CHECK(!a.held && !a.cut && axes_angle(&a, ax, az) < 1e-9);
    /* forgotten (a scene took her): the next walk takes the camera on screen at once */
    pe_re_walk_axes_step(&a, r, 0, -1, ax, az);
    pe_re_walk_axes_reset(&a);
    pe_re_walk_axes_step(&a, r, 0, -1, bx, bz);
    CHECK(a.held && !a.cut && axes_angle(&a, bx, bz) < 1e-9);
    /* no rule given: the shared one */
    PeReWalkAxes b = {0};
    pe_re_walk_axes_step(&b, NULL, 0, -1, ax, az);
    CHECK(b.held && axes_angle(&b, ax, az) < 1e-9);
}

/* Every game's rows name parts that fit a model and moves the field can play. */
static void test_reach_rules(void) {
    static const char *games[] = {"re2"};
    for (size_t g = 0; g < sizeof games / sizeof *games; g++) {
        const PeReReachRules *r = pe_re_reach_rules(games[g]);
        CHECK(r && r->arms);
        if (!r) continue;
        for (int i = 0; i < r->arms; i++) {
            const PeReWallArmRule *a = &r->arm[i];
            CHECK(a->arm_parts > 0 && a->hand < a->arm_parts && a->side_bit);
            CHECK(a->arm_part[0] + a->arm_parts <= 32 && a->arm_part[1] + a->arm_parts <= 32);
            CHECK(a->grab_range < a->swing_range && a->out_range < a->burst_range && a->hold_time > 0);
            CHECK(pe_re_wall_arm(r, a->kind) == a);
        }
        for (int i = 0; i < r->break_ins; i++) {
            const PeReBreakInRule *b = &r->break_in[i];
            CHECK(b->kind_lo <= b->kind_hi && b->release && (b->type & ~b->type_mask) == 0);
            CHECK(pe_re_break_in(r, b->kind_lo, b->type) == b && !pe_re_break_in(r, b->kind_lo, b->type ^ 1));
        }
        for (int i = 0; i < r->windows; i++) {
            const PeReWindowReachRule *q = &r->window[i];
            CHECK(q->kind_lo <= q->kind_hi && q->when && q->turn > 0 && q->min > 0);
            CHECK(pe_re_window_reach(r, q->kind_hi) == q);
        }
    }
    CHECK(!pe_re_reach_rules("pe1") || !pe_re_reach_rules("pe1")->arms);
}

/* SCE2.C Sce_em_set: a new model with Model_type 0x80 of the kind loaded before it plays that one's sub
 * banks; the same model again shares them; another kind clears the bit (Em_kind_search: Id 0x10 kind
 * 0x10, the rest 0x80). */
static void test_borrowed_moves(void) {
    const uint8_t code[] = {
        0x44, 0, 0, 0x10, 0, 0, 0, 0, 0x00, 0xff, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
        0x44, 0, 1, 0x11, 0, 0, 0, 0, 0x80, 0xff, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,   /* kind differs: own */
        0x44, 0, 2, 0x12, 0, 0, 0, 0, 0x80, 0xff, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,   /* borrows 0x11's */
        0x44, 0, 3, 0x12, 0, 0, 0, 0, 0x00, 0xff, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,   /* same model: shares */
        0x44, 0, 4, 0x13, 0, 0, 0, 0, 0x80, 0xff, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,   /* chains on: 0x11's */
        0x44, 0, 5, 0x14, 0, 0, 0, 0, 0x00, 0xff, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,   /* own */
    };
    PeImpRoomLogic *room = script_room(code, sizeof code);
    CHECK(room);
    if (!room) return;
    static PeReScdRun run;
    memset(&run, 0, sizeof run);
    PeReFlags flags = {0};
    pe_re_scd_run(room, &flags, NULL, &run);
    static const uint8_t want[6] = {0x10, 0x11, 0x11, 0x11, 0x11, 0x14};
    for (unsigned slot = 0; slot < 6; slot++) {
        CHECK(pe_re_scd_clip_model(&run, slot, PE_RE_CLIP_SUB0) == want[slot]);
        CHECK(pe_re_scd_clip_model(&run, slot, PE_RE_CLIP_SUB1) == want[slot]);
        CHECK(pe_re_scd_clip_model(&run, slot, PE_RE_CLIP_OWN) == run.works[2 + slot][PE_RE_MEMBER_ID]);
    }
    CHECK(!(run.em_model_type[1] & 0x80) && (run.em_model_type[2] & 0x80));
    free(room);
}

/* The partner (work 1, Em_no 0xFF) walks on Plc_dest as a person does (SCE2.C Plc_dest, Spl_sce04-06),
 * drawn as its placement's slot 0xFF; Plc_motion's clip then replaces the walk. */
static void test_partner_walk(void) {
    const uint8_t code[] = {
        0x44, 0, 0xff, 0x48, 0, 0, 0, 0, 0, 0xff, 0, 0, 0, 0, 0, 0, 0, 0x08, 0, 0, 0, 0,   /* partner Kendo, back to x+ */
        0x2e, 2, 0,                                                    /* work: the partner */
        0x40, 0, 4, 0x10, 0xe8, 0x03, 0, 0                             /* plc_dest: walk to x 1000 */
    };
    PeImpRoomLogic *room = script_room(code, sizeof code);
    CHECK(room);
    if (!room) return;
    PeReFlags flags = {0};
    static PeReScdRun run;
    memset(&run, 0, sizeof run);
    pe_re_scd_run(room, &flags, NULL, &run);
    CHECK(run.partner_dest.moving && run.partner_dest.retail && run.partner_dest.mode == 4);
    PeReSceneActor actors[17];
    int n = pe_re_scd_scene_actors(&run, actors, 17);
    const PeReSceneActor *a = find_actor(actors, n, 0xFF);
    CHECK(a && a->kind == 0x48 && a->direct && a->clip_bank == PE_RE_CLIP_SUB0 && a->move == 0 && a->loop);
    int ticks = 0;
    for (; ticks < 400 && run.partner_dest.moving; ticks++) pe_re_scd_tick(room, &flags, NULL, &run);
    CHECK(ticks < 400 && abs(run.works[1][PE_RE_MEMBER_POS_X] - 1000) < 100 && pe_re_flag(&flags, 5, 0x10));
    pe_re_flag_set(&flags, 5, 0x10, 0);                       /* a script clears it: it stays off (Spl_sce04 sets it once) */
    pe_re_scd_tick(room, &flags, NULL, &run);
    CHECK(!pe_re_flag(&flags, 5, 0x10));
    n = pe_re_scd_scene_actors(&run, actors, 17);
    a = find_actor(actors, n, 0xFF);
    CHECK(a && a->clip_bank == PE_RE_CLIP_SUB0 && a->move == 2);   /* Spl_sce06's idle */
    CHECK(!find_actor(actors, n, 0));                             /* no enemy 0 here */
    free(room);

    /* A later visit to Claire 2-1B can run the partner's walk with no
     * visible actor. The next script waits for free flag 0x21. */
    const uint8_t hidden[] = {
        0x2e, 2, 0, 0x40, 0, 5, 0x21, 0xe8, 0x03, 0, 0,
        0x0f, 4, 8, 0, 0x21, 5, 0x21, 0, 0x02, 0, 0x10, 0,         /* wait for it */
        0x22, 4, 0x34, 1
    };
    room = script_room(hidden, sizeof hidden);
    CHECK(room);
    if (!room) return;
    memset(&run, 0, sizeof run);
    pe_re_scd_run(room, &flags, NULL, &run);
    CHECK(run.partner_dest.moving && !run.works[1][0]);
    for (ticks = 0; ticks < 400 && run.partner_dest.moving; ticks++) pe_re_scd_tick(room, &flags, NULL, &run);
    CHECK(ticks < 400 && pe_re_flag(&flags, 4, 0x34) && !run.works[1][0]);
    free(room);
    printf("ok: the partner walks on plc_dest\n");
}

/* SCE1.C Cut_chg: bit 7 clears Bg_chg_flg after Cut_chg_main, so Cut_no moves on (the zones and the
 * scripts go by it) while Swap_Cbuff draws no new background and sets no new view. */
/* SCE2.C Plc_rot ignores a kind other than 0 and 1, and Plc_stop toggles the partner too. */
static void test_plc_rot_stop(void) {
    static const uint8_t code[] = {
        0x58, 2, 0x34, 0x12,                                        /* Plc_rot kind 2: nothing */
        0x58, 1, 0x34, 0x12,                                        /* Sce_free1 = 0x1234 */
        0x2E, 2, 0,                                                 /* Work_set: the partner */
        0x66,                                                       /* Plc_stop */
        0x22, 4, 0x30, 1,                                           /* then on */
    };
    PeImpRoomLogic *room = script_room(code, sizeof code);
    CHECK(room);
    if (!room) return;
    PeReFlags flags = {0};
    static PeReScdRun run;
    pe_re_scd_run(room, &flags, NULL, &run);
    CHECK(run.works[0][PE_RE_MEMBER_SCE_FREE0 + 1] == 0x1234);
    CHECK(run.actor_stopped[1] && pe_re_flag(&flags, 4, 0x30));
    free(room);
    printf("ok: Plc_rot and Plc_stop as SCE2.C\n");
}

/* What tools/re2_trace_diff.py found: SCE1.C Cut_chg_main stores Cut_no at once, so a test of it in the same
 * frame sees the new camera, and SCE0.C Sce_work_clr_set puts Def_em_set and Def_aot_set at -1. */
static void test_cut_no_at_once(void) {
    static const uint8_t code[] = {
        0x29, 5,                                                    /* Cut_chg 5 */
        0x06, 0, 12, 0,                                             /* if */
        0x23, 0, PE_RE_WORK_CUT, 0, 5, 0,                           /* Cut_no is 5 */
        0x22, 4, 0x31, 1,                                           /* then on */
        0x08, 0,
        0x2A,                                                       /* Cut_old */
        0x06, 0, 12, 0, 0x23, 0, PE_RE_WORK_CUT, 0, 2, 0, 0x22, 4, 0x32, 1, 0x08, 0,   /* back on 2 */
    };
    PeImpRoomLogic *room = script_room(code, sizeof code);
    CHECK(room);
    if (!room) return;
    PeReFlags flags = {0};
    flags.work[PE_RE_WORK_CUT] = 2;
    static PeReScdRun run;
    pe_re_scd_run(room, &flags, NULL, &run);
    CHECK(pe_re_flag(&flags, 4, 0x31) && pe_re_flag(&flags, 4, 0x32) && run.camera == 2);
    CHECK(flags.work[PE_RE_WORK_DEF_EM_SET] == -1 && flags.work[PE_RE_WORK_DEF_AOT_SET] == -1);
    free(room);
    printf("ok: a script sees its own camera change at once\n");
}

/* The scene's Sherry takes STAT_SUB_PLAYER off in her own first move, after the scripts (SPL.C Spl_Init), so
 * Claire's 4-0A still finds a partner to place when it asks in the same frame. */
static void test_partner_flag_after_scripts(void) {
    static const uint8_t code[] = {
        0x22, 1, 3, 1,                                              /* she has a partner */
        0x44, 0, 0xff, 0x45, 0, 0, 0, 0, 0, 0xff, 0, 0, 0, 0, 0, 0, 0, 0x0c, 0, 0, 0, 0,   /* the scene's Sherry */
        0x06, 0, 28, 0, 0x21, 1, 3, 1,                              /* if she has one still */
        0x44, 0, 0xff, 0x45, 0, 4, 1, 0, 0, 0xff, 0xe8, 3, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,   /* the Sherry who follows */
        0x08, 0,
    };
    for (int follower = 0; follower < 2; follower++) {
        PeImpRoomLogic *room = script_room(code, follower ? sizeof code : 26);
        CHECK(room);
        if (!room) return;
        PeReFlags flags = {0};
        static PeReScdRun run;
        pe_re_scd_run(room, &flags, NULL, &run);
        CHECK(pe_re_flag(&flags, PE_RE_FG_STATUS, 3) == follower);
        CHECK(run.works[1][PE_RE_MEMBER_ROUTINE0] == (follower ? 1 : 4) && run.works[1][PE_RE_MEMBER_POS_X] == (follower ? 1000 : 0));
        free(room);
    }
    printf("ok: a placed partner's flag changes after the scripts\n");
}

/* Work_set's enemy number is signed and counts from G.pEnemy[2], so enemy -1 is the partner: how 5-01 moves
 * whoever it has just placed. */
static void test_partner_as_enemy(void) {
    static const uint8_t code[] = {
        0x44, 0, 0xff, 0x41, 0, 4, 0, 0, 0, 0xff, 0xe8, 3, 0, 0, 0xd0, 7, 0, 0, 0, 0, 0, 0,   /* placed at 1000, 2000 */
        0x2e, 3, 0xff,                                              /* Work_set enemy -1 */
        0x32, 0, 0x54, 0x33, 0, 0, 0xaa, 0xb0,                      /* Pos_set 13140, 0, -20310 */
    };
    PeImpRoomLogic *room = script_room(code, sizeof code);
    CHECK(room);
    if (!room) return;
    PeReFlags flags = {0};
    static PeReScdRun run;
    pe_re_scd_run(room, &flags, NULL, &run);
    CHECK(run.works[1][PE_RE_MEMBER_POS_X] == 13140 && run.works[1][PE_RE_MEMBER_POS_Z] == -20310);
    free(room);
    printf("ok: enemy -1 is the partner\n");
}

/* MOVIE.C: which presses skip a movie, the chained skip, and the picture after it. */
static void test_movie_rules(void) {
    PeReMovieState m = {0};
    CHECK(!pe_re_movie_begin(&m, 0x41, 0x09F0));               /* the opening's first clip */
    for (unsigned f = 1; f < PE_RE_MOVIE_SKIP_FRAMES; f++) CHECK(!pe_re_movie_frame(&m, 1));
    CHECK(pe_re_movie_frame(&m, 1) && m.eom == 2);             /* frame 61: the press counts */
    CHECK(!pe_re_movie_frame(&m, 1));
    CHECK(pe_re_movie_leaves_black(&m));
    CHECK(pe_re_movie_begin(&m, 0x43, 0x09F0) && m.eom == 1);  /* the second clip goes with it */
    CHECK(pe_re_movie_leaves_black(&m));
    CHECK(!pe_re_movie_begin(&m, 0x43, 0x09F0));               /* after one that ended, it plays */
    CHECK(pe_re_movie_frame(&m, 1));                           /* a chain clip skips at once */
    CHECK(!pe_re_movie_begin(&m, 0x41, 0));                    /* Cancel 0: an ending */
    for (unsigned f = 0; f < 200; f++) CHECK(!pe_re_movie_frame(&m, 1));
    pe_re_movie_ended(&m);
    CHECK(m.eom == 1 && pe_re_movie_leaves_black(&m));         /* 0x41 ends black even when played out */
    CHECK(!pe_re_movie_begin(&m, 0x08, 0x09F0));
    for (unsigned f = 1; f < PE_RE_MOVIE_SKIP_FRAMES; f++) CHECK(!pe_re_movie_frame(&m, 0));
    CHECK(pe_re_movie_frame(&m, 1));
    CHECK(!pe_re_movie_leaves_black(&m) && pe_re_movie_restores_picture(&m));   /* 0x08 puts it back */
    CHECK(!pe_re_movie_begin(&m, 0x80, 0x09F0) && (pe_re_movie_frame(&m, 0), 1));
    for (unsigned f = 1; f < PE_RE_MOVIE_SKIP_FRAMES; f++) pe_re_movie_frame(&m, 0);
    CHECK(pe_re_movie_frame(&m, 1) && !(m.attr & 0x80) && pe_re_movie_leaves_black(&m));  /* a skip drops white */
    printf("ok: movie skip and end rules\n");
}

static void test_cut_chg_keeps_picture(void) {
    static const uint8_t kept[] = {
        0x09, 0x0A, 1, 0, 0x29, 0x83,                               /* a frame on: Cut_chg 3 | 0x80 */
        0x09, 0x0A, 1, 0, 0x29, 0x03,                               /* a frame on: a plain Cut_chg 3 */
    };
    PeImpRoomLogic *room = script_room(kept, sizeof kept);
    CHECK(room);
    if (!room) return;
    static PeReSession s;
    memset(&s, 0, sizeof s);
    s.game = pe_re_game_named("re2");
    s.logic = room;
    pe_re_scd_run(room, &s.progress.flags, NULL, &s.run);
    CHECK(s.camera == 0 && s.run.camera == 0);
    CHECK(pe_re_session_tick(&s) != PE_RE_CAMERA);                 /* Cut_chg 0x83: no new picture */
    CHECK(s.run.camera == 3 && s.run.camera_lock && s.run.picture_kept);
    CHECK(pe_re_flag(&s.progress.flags, PE_RE_FG_STATUS, PE_RE_STAT_BG_JUST_DRAWN));   /* still set */
    CHECK(s.camera == 3 && pe_re_session_picture_camera(&s) == 0);   /* the number moved, camera 0's picture */
    /* the next plain cut puts its picture up, even to the number already there */
    CHECK(pe_re_session_tick(&s) == PE_RE_CAMERA && s.camera == 3 && pe_re_session_picture_camera(&s) == 3);
    free(room);

    static const uint8_t plain[] = {0x29, 0x83, 0x29, 0x02};        /* kept, then a plain Cut_chg 2 */
    room = script_room(plain, sizeof plain);
    CHECK(room);
    if (!room) return;
    PeReFlags flags = {0};
    static PeReScdRun run;
    memset(&run, 0, sizeof run);
    pe_re_scd_run(room, &flags, NULL, &run);
    CHECK(run.camera == 2 && run.camera_old == 3 && !run.picture_kept);
    free(room);

    static const uint8_t back[] = {0x29, 0x83, 0x2A};              /* kept, then Cut_old */
    room = script_room(back, sizeof back);
    CHECK(room);
    if (!room) return;
    memset(&flags, 0, sizeof flags);
    memset(&run, 0, sizeof run);
    pe_re_scd_run(room, &flags, NULL, &run);
    CHECK(run.camera == 0 && !run.picture_kept && !run.camera_lock);
    free(room);
    printf("ok: Cut_chg with 0x80 keeps the picture\n");
}

/* A script room whose RDT also has a scroll picture (section 15, pScrl): row r filled with r + 1. */
static PeImpRoomLogic *scroll_room(const uint8_t *code, size_t n) {
    enum { SCRIPT_AT = 100, PICTURE_AT = 1024 };
    const size_t size = PICTURE_AT + PE_RE_SCROLL_PICTURE_BYTES;
    uint8_t *rdt = calloc(1, size);
    if (!rdt) return NULL;
    rdt[8 + 17 * 4] = SCRIPT_AT;
    rdt[8 + 15 * 4] = PICTURE_AT & 0xFF, rdt[8 + 15 * 4 + 1] = PICTURE_AT >> 8;
    const size_t end = 4 + n + 2;
    const uint8_t head[] = { 4, 0, (uint8_t)end, 0 };
    memcpy(rdt + SCRIPT_AT, head, 4);
    memcpy(rdt + SCRIPT_AT + 4, code, n);
    rdt[SCRIPT_AT + 4 + n] = 0x01;
    rdt[SCRIPT_AT + end] = 0x01;
    for (unsigned r = 0; r < 240; r++)
        for (unsigned x = 0; x < 320; x++) rdt[PICTURE_AT + 2 * (r * 320 + x)] = (uint8_t)(r + 1);
    PeImpLogicBuilder *builder = pe_imp_logic_begin(PE_IMP_RE2, 0, 0, 0);
    PeImpRoomLogic *logic = NULL;
    if (builder && !pe_imp_logic_add(builder, PE_IMP_LOGIC_RDT0, 1, rdt, (uint32_t)size)) logic = pe_imp_logic_finish(builder);
    free(rdt);
    return logic;
}

/* SCE2.C Sce_scr_move as MAIN.C Swap_Cbuff draws it: the picture down Scrl_y lines, the scroll picture's
 * bottom rows above it; not the picture wrapped round on itself. */
static void test_background_scroll(void) {
    static const struct { int16_t y; int rows; } k[] = {{80, 80}, {0, 0}, {-5, 0}, {300, 240}};
    for (size_t i = 0; i < sizeof k / sizeof *k; i++) {
        const uint8_t code[] = {0x6D, 0, (uint8_t)(k[i].y & 0xFF), (uint8_t)((uint16_t)k[i].y >> 8)};
        PeImpRoomLogic *room = script_room(code, sizeof code);
        CHECK(room);
        if (!room) continue;
        PeReFlags flags = {0};
        static PeReScdRun run;
        memset(&run, 0, sizeof run);
        pe_re_scd_run(room, &flags, NULL, &run);
        const uint8_t *above = (const uint8_t *)1;
        CHECK(pe_re_scd_scroll(room, &run, &above) == k[i].rows && !above);   /* this room has no pScrl */
        for (unsigned line = 0; line < PE_RE_LINES; line++) CHECK(!pe_re_scd_screen_line(&run, line, NULL, NULL));
        free(room);
    }
    static const uint8_t code[] = {0x6D, 0, 0x50, 0};               /* Scrl_y 80 */
    PeImpRoomLogic *room = scroll_room(code, sizeof code);
    CHECK(room);
    if (!room) return;
    PeReFlags flags = {0};
    static PeReScdRun run;
    memset(&run, 0, sizeof run);
    pe_re_scd_run(room, &flags, NULL, &run);
    const uint8_t *above = NULL;
    CHECK(pe_re_scd_scroll(room, &run, &above) == 80 && above);
    if (above) CHECK(above[0] == 1 && above[2 * 320 * 239] == 240);   /* rows 0 and 239 of the picture */
    CHECK(pe_re_scd_scroll(room, NULL, &above) == 0 && !above);
    free(room);
    printf("ok: the background scroll as Swap_Cbuff draws it\n");
}

static void test_kendo_player_control(const char *store) {
    static PeReSession s;
    char why[128] = "";
    CHECK(!pe_re_session_start(&s, store, pe_re_game_named("re2"), 0, why, sizeof why));
    if (!s.game) return;
    if (pe_re_session_enter(&s, store, 0, 1, 0, -16000, -14000, 0, why, sizeof why)) {
        CHECK(0);
        pe_re_session_end(&s);
        return;
    }
    int locked = 0, approached = 0, arrived = 0, returned = 0, cut = 0, kendo_animated = 0;
    for (int tick = 0; tick < 2400; tick++) {
        const int moving = s.run.player_dest.moving;
        s.key_trg = tick % 30 == 15 ? 0xFFFFFFFFu : 0; /* advance cutscene dialogue */
        pe_re_session_step(&s, store, s.x, s.z, 0, why, sizeof why);
        if (pe_re_session_tick(&s) == PE_RE_CAMERA) cut = 1;
        if (pe_re_session_controls_locked(&s)) locked = 1;
        kendo_animated |= s.run.scene[0].active && s.run.scene[0].elapsed > 1;
        if (s.run.player_dest.moving) {
            CHECK(!s.run.arrived[0]);
            if (s.moved && hypot(s.x - s.run.player_dest.x, s.z - s.run.player_dest.z) > 500) approached = 1;
        } else if (moving && s.run.arrived[0]) {
            /* RE2 walks stop within 100 of the point (Spl_sce_mv02); mode 9 only turns toward it */
            CHECK(s.run.player_dest.mode == 9 || hypot(s.x - s.run.player_dest.x, s.z - s.run.player_dest.z) < 100);
            arrived = 1;
        }
        s.moved = 0;
        if (locked && !pe_re_session_controls_locked(&s)) {
            returned = 1;
            break;
        }
    }
    CHECK(locked && approached && arrived && cut && returned && kendo_animated);

    /* Exercise Kendo's authored turn in procedure 30 independently of the room trigger. */
    pe_re_scd_exec(s.logic, &s.run, 2, 30);
    int turning = 0;
    for (int tick = 0; tick < 120 && !turning; tick++) {
        const int16_t *kendo = s.run.works[2];
        const int x = kendo[PE_RE_MEMBER_POS_X], z = kendo[PE_RE_MEMBER_POS_Z];
        pe_re_session_tick(&s);
        const PeReActorDestination *dest = &s.run.enemy_dest[0];
        if (dest->moving && dest->mode == PE_RE_DEST_TURN) {
            CHECK(kendo[PE_RE_MEMBER_POS_X] == x && kendo[PE_RE_MEMBER_POS_Z] == z);
            CHECK(dest->x == 440 && dest->z == 64);
            turning = 1;
        }
    }
    CHECK(turning);
    char bank[PE_IMP_ID_MAX];
    PeImpAnimation clips = {0};
    CHECK(!pe_re_session_enemy_room_move(&s, 0, bank, sizeof bank));
    CHECK(!strcmp(bank, "re2:roomanim/101-0-p0"));
    CHECK(!pe_imp_catalog_animation(store, bank, &clips, why, sizeof why));
    if (clips.moves > 12) {
        CHECK(clips.move[11].frames == 15);
        CHECK(clips.move[12].frames == 34);
    } else CHECK(0);
    pe_imp_animation_free(&clips);

    unsigned death_moves = 0;
    for (int tick = 0; tick < 120 && death_moves != 3; tick++) {
        pe_re_session_tick(&s);
        const PeReSceneMotion *motion = &s.run.scene[0];
        if (!motion->active || !motion->direct || (motion->move != 11 && motion->move != 12)) continue;
        CHECK(motion->bank == PE_RE_CLIP_ROOM);
        death_moves |= 1u << (motion->move - 11);
    }
    CHECK(death_moves == 3);
    pe_re_session_end(&s);
}

static void test_climb_camera_floors(const char *store) {
    for (int player = 0; player < 2; player++) {
        char id[PE_IMP_ID_MAX];
        pe_re_logic_id("re2", 0, 0x18, player, id, sizeof id);
        PeImpRoomLogic *room = NULL;
        CHECK(!pe_imp_catalog_roomlogic(store, id, &room, NULL, 0));
        if (!room) continue;
        /* The dumpster camera's two switch polygons both contain this point. */
        CHECK(pe_re_camera_at(room, 7, 0, -21000, -7000) == 7);
        CHECK(pe_re_camera_at(room, 8, 0, -21000, -7000) == 7);
        CHECK(pe_re_camera_at(room, 7, 1, -21000, -7000) == 8);
        CHECK(pe_re_camera_at(room, 8, 1, -21000, -7000) == 8);
        free(room);
    }
}

static void test_reciprocal_camera_overlap(const char *store) {
    static const struct {
        unsigned stage, room;
        int a, b, x, overlap_z, forward_z, reverse_z;
    } cases[] = {
        {0, 0x0a, 13, 14, -17400, 310, 1000, 0},
        {5, 0x03, 8, 10, -16410, -16490, -18530, -13210},
    };
    for (unsigned i = 0; i < sizeof cases / sizeof *cases; i++) {
        for (int player = 0; player < 2; player++) {
            char id[PE_IMP_ID_MAX];
            pe_re_logic_id("re2", cases[i].stage, cases[i].room, player, id, sizeof id);
            PeImpRoomLogic *room = NULL;
            CHECK(!pe_imp_catalog_roomlogic(store, id, &room, NULL, 0));
            if (!room) continue;
            const int a = cases[i].a, b = cases[i].b, x = cases[i].x, seam = cases[i].overlap_z;
            CHECK(pe_re_camera_at(room, a, 0, x, seam) == a);
            CHECK(pe_re_camera_at(room, a, 0, x, cases[i].forward_z) == b);
            CHECK(pe_re_camera_at(room, b, 0, x, seam) == b);
            CHECK(pe_re_camera_at(room, b, 0, x, cases[i].reverse_z) == a);
            free(room);
        }
    }
}

static void test_enemy_room_bindings(const char *store) {
    static PeReSession s;
    s.game = pe_re_game_named("re2");
    char asset[PE_IMP_ID_MAX];
    /* Kendo's room has player and enemy-slot-zero bindings in the same record. */
    s.room = 1;
    CHECK(!pe_imp_catalog_roomlogic(store, "re2:logic/101-0", &s.logic, NULL, 0));
    if (s.logic) {
        CHECK(!pe_re_session_player_room_move(&s, asset, sizeof asset));
        CHECK(!pe_re_session_enemy_room_move(&s, 0, asset, sizeof asset));
        CHECK(!strcmp(asset, "re2:roomanim/101-0-p0"));
        CHECK(pe_re_session_enemy_room_move(&s, 1, asset, sizeof asset) == -1);
        free(s.logic);
        s.logic = NULL;
    }
    /* The final Tyrant room binds player and partner. No enemy owns this bank. */
    s.stage = 6, s.room = 2;
    CHECK(!pe_imp_catalog_roomlogic(store, "re2:logic/702-0", &s.logic, NULL, 0));
    if (s.logic) {
        CHECK(pe_re_session_enemy_room_move(&s, 0, asset, sizeof asset) == -1);
        free(s.logic);
        s.logic = NULL;
    }
}

static void test_ground_enemy_assets(const char *store) {
    static const unsigned kinds[] = {0x24, 0x2e, 0x39, 0x25};
    for (unsigned i = 0; i < sizeof kinds / sizeof *kinds; i++) {
        char id[PE_IMP_ID_MAX], why[128];
        PeImpModel model = {0};
        PeImpAnimation animation = {0};
        snprintf(id, sizeof id, "re2:enemy/em%02x", kinds[i]);
        CHECK(!pe_imp_catalog_model(store, id, &model, why, sizeof why));
        snprintf(id, sizeof id, "re2:enemy/em%02x/moves", kinds[i]);
        CHECK(!pe_imp_catalog_animation(store, id, &animation, why, sizeof why));
        const unsigned walk = kinds[i] == 0x25 ? 2 : 1;
        CHECK(model.bones == animation.bones && animation.moves > walk && animation.move[walk].frames);
        for (unsigned b = 0; b < model.bones; b++)
            CHECK(model.parent[b] < (int)b && (!b || model.parent[b] >= 0));
        for (unsigned b = 0; b < model.parts && b < model.bones; b++)
            CHECK(!model.part[b].tri_skin && !model.part[b].quad_skin);
        pe_imp_model_free(&model);
        pe_imp_animation_free(&animation);
    }
}

static int g_boss_slot(void) { return 0; }

/* T0-8: RE2's G arms ride on G's last form (EM37.C, by the importer's mount hints): the scripted fight's
 * trip takes the four seated arms with G though the room keeps them out of fights on their own, and
 * neither a fifth arm nor a rooted one (Type 1) nor arms with no G. */
static void test_g_arm_trip(void) {
    pe_re2_enemies_register();
    char asset[96];
    CHECK(!pe_imp_enemy_kind_asset("re2", 0x37, asset, sizeof asset));
    const PeImpEnemyMount m = pe_imp_enemy_move_hints(asset).mount;
    CHECK(m.parent == 0x36 && m.part == 2 && m.seats == 4 && m.unhurt && m.type_mask == 0xFFF && m.type == 0);
    CHECK(m.seat[0][0] == 965 && m.seat[0][1] == -2243 && m.seat[0][2] == -1933);
    CHECK(m.seat[3][0] == 957 && m.seat[3][1] == -2426 && m.seat[3][2] == 1958);
    PeReEnemyPlacement enemies[7] = {{.slot = 0, .kind = 0x36, .killed_flag = 0x20}};
    for (int i = 1; i < 7; i++)
        enemies[i] = (PeReEnemyPlacement){.slot = (uint8_t)i, .kind = 0x37, .killed_flag = 0xff,
                                          .behaviour = (uint16_t)(i == 6), .x = -32000, .floor = 3};
    PeReRoomEvent room = {sizeof room, "re2", 6, 4, 0, 7, enemies};
    for (int i = 1; i < 7; i++) CHECK(pe_re2_scene_only_enemy(&enemies[i]));
    PeTripResult trip;
    CHECK(pe_trip_arm(&trip, &room, NULL, NULL) == 5);
    for (int i = 0; i < 5; i++) CHECK(trip.slot[i] == i);
    PeReRoomEvent arms = room;
    arms.enemies = enemies + 1, arms.count = 6;
    CHECK(!pe_trip_arm(&trip, &arms, NULL, NULL));
    PeRePlayApi api = {.struct_size = sizeof api, .encounter_boss = g_boss_slot};
    PeReEnemyPlacement out[PE_TRIP_FOES_MAX];
    CHECK(pe_trip_select_boss(&api, &room, out) == 5 && out[0].kind == 0x36);
    for (int i = 1; i < 5; i++) CHECK(out[i].kind == 0x37 && out[i].slot == i);
}

static void test_ground_enemy_variants(void) {
    static PeReSession s;
    s.game = pe_re_game_named("re2");
    s.room = 1;
    const PeRe2RoomCollision room = {0};
    int16_t *work = s.run.works[2];
    work[0] = 1;
    static const unsigned kinds[] = {0x24, 0x2e, 0x39, 0x25};
    for (unsigned i = 0; i < sizeof kinds / sizeof *kinds; i++) {
        const unsigned kind = kinds[i];
        PeReEnemyPlacement enemy = {.kind = kind};
        work[PE_RE_MEMBER_ID] = kind;
        s.run.em_alerted[0] = 0;
        CHECK(!pe_re_session_chase(&s, &room, &enemy, 1, -2400, 0, 0));
        CHECK(!pe_re_session_chase(&s, &room, &enemy, 1, 2400, 0, 1));
        enemy.behaviour = 0x4000;
        CHECK(!pe_re_session_chase(&s, &room, &enemy, 1, 2400, 0, 0));
        enemy.behaviour = 0;
        work[PE_RE_MEMBER_ROUTINE0] = 8;
        CHECK(!pe_re_session_chase(&s, &room, &enemy, 1, 2400, 0, 0));
        work[PE_RE_MEMBER_ROUTINE0] = 1;
        for (int tick = 0; tick < 6; tick++)
            CHECK(pe_re_session_chase(&s, &room, &enemy, 1, 2400, 0, 0) == 1);
        CHECK(enemy.x > 0 && enemy.z == 0 && enemy.dir == 0);
        if (kind == 0x24 || kind == 0x25) {
            enemy.behaviour = kind == 0x25 ? 3 : 2;   /* mounted variants need their own routines */
            CHECK(!pe_re_session_chase(&s, &room, &enemy, 1, 2400, 0, 0));
        }
    }
}

static void test_movie_script(void) {
    /* Main proc 1 requests two movies, then sets a flag. As SCE2.C Movie_on (Init_movie_work), the
     * script goes on in the same frame; the movie plays once the frame is drawn, and a second request
     * in that frame takes the first one's place. */
    const uint8_t rdt[] = {
        [8 + 17 * 4] = 100,
        [100] = 4, 0, 6, 0,
        0x01, 0,
        0x6f, 8,
        0x6f, 11,
        0x22, 4, 0x30, 1,
        0x01, 0
    };
    PeImpLogicBuilder *builder = pe_imp_logic_begin(PE_IMP_RE2, 0, 0, 0);
    CHECK(builder);
    if (!builder) return;
    CHECK(!pe_imp_logic_add(builder, PE_IMP_LOGIC_RDT0, 1, rdt, sizeof rdt));
    PeImpRoomLogic *logic = pe_imp_logic_finish(builder);
    CHECK(logic);
    if (!logic) return;
    PeReScdRun run;
    PeReFlags flags = {0};
    pe_re_scd_run(logic, &flags, NULL, &run);
    pe_re_scd_tick(logic, &flags, NULL, &run);
    CHECK(run.movie_request == 12 && pe_re_flag(&flags, 4, 0x30));
    pe_re_flag_set(&flags, 4, 0x30, 0);
    pe_re_scd_tick(logic, &flags, NULL, &run);             /* the next frame: the handler again */
    CHECK(run.movie_request == 12 && pe_re_flag(&flags, 4, 0x30));
    free(logic);
}

/* System and status bits the US game owns (bio2-ds def/FLAG.H; script bit n is 1 << (31 - n)).
 * Main proc 0 (task 1, runs on across frames): if SYS_ALT_DATA_SET (system bit 25, set at boot) ->
 * Common bit 0x31; then wsleep / wsleeping -> 0x32, which waits for the voice as well as the message
 * (SCE1.C Wsleeping; it ends the frame's run either way, so 0x32 comes a frame after the wait).
 * Main proc 1 (every frame): if STAT_XA_VOICE (status 26) -> 0x33; if STAT_EASY_MODE (status 5) -> 0x34. */
static void test_system_and_voice_bits(void) {
    const uint8_t rdt[] = {
        [8 + 17 * 4] = 100,
        [100] = 4, 0, 30, 0,
        0x22, 1, 26, 1,                                    /* STAT_XA_VOICE on (entering the room cleared it) */
        0x06, 0, 10, 0, 0x21, 0, 25, 1, 0x22, 4, 0x31, 1, 0x08, 0,
        0x0b, 0x0c,
        0x22, 4, 0x32, 1,
        0x01, 0,
        0x06, 0, 10, 0, 0x21, 1, 26, 1, 0x22, 4, 0x33, 1, 0x08, 0,
        0x06, 0, 10, 0, 0x21, 1, 5, 1, 0x22, 4, 0x34, 1, 0x08, 0,
        0x01, 0
    };
    PeImpLogicBuilder *builder = pe_imp_logic_begin(PE_IMP_RE2, 0, 0, 0);
    CHECK(builder);
    if (!builder) return;
    CHECK(!pe_imp_logic_add(builder, PE_IMP_LOGIC_RDT0, 1, rdt, sizeof rdt));
    PeImpRoomLogic *logic = pe_imp_logic_finish(builder);
    CHECK(logic);
    if (!logic) return;
    PeReScdRun run;
    PeReFlags flags = {0};
    pe_re_flag_set(&flags, PE_RE_FG_STATUS, PE_RE_STAT_XA_VOICE, 1);   /* no audio host: the flag itself */
    pe_re_scd_run(logic, &flags, NULL, &run);
    CHECK(pe_re_flag(&flags, PE_RE_FG_SYSTEM, PE_RE_SYS_ALT_DATA_SET) && pe_re_flag(&flags, 4, 0x31));
    CHECK(!pe_re_flag(&flags, 4, 0x32));                   /* wsleeping waits on STAT_XA_VOICE */

    pe_re_scd_tick(logic, &flags, NULL, &run);
    CHECK(pe_re_flag(&flags, 4, 0x33) && !pe_re_flag(&flags, 4, 0x34) && !pe_re_flag(&flags, 4, 0x32));

    pe_re_flag_set(&flags, PE_RE_FG_STATUS, PE_RE_STAT_XA_VOICE, 0);
    pe_re_flag_set(&flags, 4, 0x33, 0);
    run.voice_managed = 1, run.voice_busy = 1;            /* the host's audio: a voice line playing */
    pe_re_scd_tick(logic, &flags, NULL, &run);
    CHECK(pe_re_flag(&flags, 4, 0x33));                    /* STAT_XA_VOICE reads the voice */
    CHECK(!pe_re_flag(&flags, 4, 0x34));                   /* STAT_EASY_MODE doesn't */
    CHECK(!pe_re_flag(&flags, 4, 0x32));                   /* still waiting */

    pe_re_flag_set(&flags, 4, 0x33, 0);
    run.voice_busy = 0;                                    /* the line ends */
    pe_re_scd_tick(logic, &flags, NULL, &run);
    CHECK(!pe_re_flag(&flags, 4, 0x33) && !pe_re_flag(&flags, 4, 0x32));
    pe_re_scd_tick(logic, &flags, NULL, &run);
    CHECK(pe_re_flag(&flags, 4, 0x32));
    free(logic);
}

/* The condition checks the audit found missing: cmp AND, Dir_ck, Sce_Item_cmp, Sce_em_pos_ck, Poison_ck. */
typedef struct { int count; const PeRe2RoomCollision *walls; } CheckHost;
static int check_count(void *ctx) { return ((const CheckHost *)ctx)->count; }
static const PeRe2RoomCollision *check_walls(void *ctx) { return ((const CheckHost *)ctx)->walls; }

static void put_if(uint8_t *rdt, int *at, const uint8_t *cond, int n, uint8_t bit) {
    const uint8_t head[] = { 0x06, 0, (uint8_t)(n + 6), 0 }, tail[] = { 0x22, 4, bit, 1, 0x08, 0 };
    memcpy(rdt + *at, head, 4), *at += 4;
    memcpy(rdt + *at, cond, (size_t)n), *at += n;
    memcpy(rdt + *at, tail, 6), *at += 6;
}

static PeImpRoomLogic *condition_room(void) {
    static uint8_t rdt[400];
    memset(rdt, 0, sizeof rdt);
    rdt[8 + 17 * 4] = 100;
    int at = 104;
    const uint8_t setup[] = {
        0x2e, 1, 0, 0x32, 0, 0, 0, 0, 0, 0, 0, 0x33, 0, 0, 0, 0, 0, 0, 0,   /* the player at 0, 0 facing 0 */
        0x2e, 3, 0, 0x32, 0, 0xd0, 0x07, 0x7c, 0xfc, 0, 0,                   /* enemy 0 at x 2000, y -900 */
        0x2e, 1, 0, 0x24, 8, 6, 0                                            /* work 8 = 6 */
    };
    memcpy(rdt + at, setup, sizeof setup), at += (int)sizeof setup;
    const uint8_t east[] = { 0x39, 0, 0xe8, 0x03, 0, 0, 0, 0x01 };           /* x 1000, z 0: angle 0 */
    const uint8_t south[] = { 0x39, 0, 0, 0, 0xe8, 0x03, 0, 0x01 };          /* x 0, z 1000: angle 0xC00 */
    const uint8_t diag_in[] = { 0x39, 0, 0xe8, 0x03, 0x18, 0xfc, 0x01, 0x02 }; /* (1000, -1000): 0x200, within 0x201 */
    const uint8_t diag_out[] = { 0x39, 0, 0xe8, 0x03, 0x18, 0xfc, 0xff, 0x01 }; /* not within 0x1FF */
    const uint8_t and_hit[] = { 0x23, 0, 8, 6, 2, 0 }, and_miss[] = { 0x23, 0, 8, 6, 1, 0 };
    const uint8_t armed[] = { 0x81, 1, 0 }, five[] = { 0x81, 0, 5 };
    const uint8_t sight[] = { 0x85, 0, 2, 0, 0, 0x84 }, poison[] = { 0x86 };
    const uint8_t sight_high[] = { 0x85, 0, 2, 1, 0, 0x84 };                 /* Flg: the walls' height too */
    put_if(rdt, &at, east, 8, 0x40);
    put_if(rdt, &at, south, 8, 0x41);
    put_if(rdt, &at, diag_in, 8, 0x42);
    put_if(rdt, &at, diag_out, 8, 0x43);
    put_if(rdt, &at, and_hit, 6, 0x44);
    put_if(rdt, &at, and_miss, 6, 0x45);
    put_if(rdt, &at, armed, 3, 0x46);
    put_if(rdt, &at, five, 3, 0x47);
    put_if(rdt, &at, sight, 6, 0x48);
    put_if(rdt, &at, poison, 1, 0x49);
    put_if(rdt, &at, sight_high, 6, 0x4A);
    rdt[at++] = 0x01, rdt[at++] = 0;
    rdt[100] = 4, rdt[102] = (uint8_t)(at - 100);                            /* proc 1: just evt_end */
    rdt[at++] = 0x01, rdt[at++] = 0;
    PeImpLogicBuilder *builder = pe_imp_logic_begin(PE_IMP_RE2, 0, 0, 0);
    if (!builder) return NULL;
    if (pe_imp_logic_add(builder, PE_IMP_LOGIC_RDT0, 1, rdt, (uint32_t)at)) return NULL;
    return pe_imp_logic_finish(builder);
}

static unsigned condition_bits(const PeImpRoomLogic *logic, const PeReScdHost *host) {
    static PeReScdRun run;
    PeReFlags flags = {0};
    pe_re_scd_run(logic, &flags, host, &run);
    unsigned bits = 0;
    for (unsigned i = 0; i < 11; i++) bits |= (unsigned)pe_re_flag(&flags, 4, 0x40 + i) << i;
    return bits;
}

static void test_condition_checks(void) {
    PeImpRoomLogic *logic = condition_room();
    CHECK(logic);
    if (!logic) return;
    static PeRe2RoomCollision wall;
    wall.count = 1;
    wall.entries[0] = (PeRe2Collider){ 900, -100, 1100, 100, 0, 0, 1, 0x8000, 1 };   /* between them */

    /* no host: the count isn't known (counts as 1), nothing walls the line */
    unsigned b = condition_bits(logic, NULL);
    CHECK(b == (1u << 0 | 1u << 2 | 1u << 4 | 1u << 6 | 1u << 8 | 1u << 10));

    CheckHost five = { 5, &wall };
    const PeReScdHost h5 = { .ctx = &five, .equipped_count = check_count, .collision = check_walls };
    b = condition_bits(logic, &h5);
    CHECK(b == (1u << 0 | 1u << 2 | 1u << 4 | 1u << 6 | 1u << 7 | 1u << 10));   /* 5 loaded; the wall blocks,
                                                                                 * but has no height for Flg */
    wall.entries[0].type = 1 << 6;                                           /* one level: 0 up to -1800 */
    b = condition_bits(logic, &h5);
    CHECK(b == (1u << 0 | 1u << 2 | 1u << 4 | 1u << 6 | 1u << 7));          /* now it blocks at y -450 too */

    CheckHost empty = { 0, &wall };
    wall.entries[0].id = 0x0200;                                             /* another attribute: not tested */
    const PeReScdHost h0 = { .ctx = &empty, .equipped_count = check_count, .collision = check_walls };
    b = condition_bits(logic, &h0);
    CHECK(b == (1u << 0 | 1u << 2 | 1u << 4 | 1u << 8 | 1u << 10));          /* 0 loaded: neither item check */
    free(logic);
}

/* Weapon_chg asks the host for the weapon by item, then for none (0); it isn't skipped. */
typedef struct { uint16_t item[4]; int count; } EquipLog;
static void log_equip(void *ctx, uint16_t item) {
    EquipLog *l = ctx;
    if (l->count < 4) l->item[l->count++] = item;
}

static void test_weapon_change(void) {
    static uint8_t rdt[200];
    memset(rdt, 0, sizeof rdt);
    rdt[8 + 17 * 4] = 100;
    const uint8_t script[] = {
        4, 0, 12, 0,
        0x5a, 0x0f, 0x5a, 0x00, 0x5a, 0x09,                /* the SMG, nothing, the shotgun */
        0x01, 0,
        0x01, 0                                            /* proc 1 */
    };
    memcpy(rdt + 100, script, sizeof script);
    PeImpLogicBuilder *builder = pe_imp_logic_begin(PE_IMP_RE2, 0, 0, 0);
    CHECK(builder);
    if (!builder) return;
    CHECK(!pe_imp_logic_add(builder, PE_IMP_LOGIC_RDT0, 1, rdt, sizeof rdt));
    PeImpRoomLogic *logic = pe_imp_logic_finish(builder);
    CHECK(logic);
    if (!logic) return;
    static PeReScdRun run;
    PeReFlags flags = {0};
    EquipLog log = {0};
    const PeReScdHost host = {.ctx = &log, .equip = log_equip};
    pe_re_scd_run(logic, &flags, &host, &run);
    CHECK(log.count == 3 && log.item[0] == 0x0f && log.item[1] == 0 && log.item[2] == 9);
    CHECK(run.works[0][PE_RE_MEMBER_TYPE] == 9);           /* G.Player.Type's low bits: the weapon */
    CHECK(run.skipped == 0);
    pe_re_scd_run(logic, &flags, NULL, &run);                /* no host: nothing to ask, still not skipped */
    CHECK(run.skipped == 0);
    free(logic);
}

/* Sleeping counts down as 16 bits and stops only at 0 (SCE1.C): a count of 0x9000 isn't over at
 * once, and a count of 0 waits the whole 65,536 frames. */
static void test_sleep_counts(void) {
    static const uint16_t counts[] = { 3, 0x9000, 0 };
    for (unsigned c = 0; c < sizeof counts / sizeof counts[0]; c++) {
        static uint8_t rdt[200];
        memset(rdt, 0, sizeof rdt);
        rdt[8 + 17 * 4] = 100;                             /* the init script */
        const uint8_t script[] = {
            4, 0, 11, 0,
            0x09, 0x0a, (uint8_t)counts[c], (uint8_t)(counts[c] >> 8),   /* sleep, its sleeping inside */
            0x22, 0, 5, 1,                                 /* set flag 0:5 */
            0x01, 0,
        };
        uint8_t body[sizeof script];
        memcpy(body, script, sizeof script);
        body[2] = 14;
        memcpy(rdt + 100, body, sizeof body);
        rdt[114] = 0x01, rdt[118] = 0;
        PeImpLogicBuilder *builder = pe_imp_logic_begin(PE_IMP_RE2, 0, 0, 0);
        CHECK(builder);
        if (!builder) return;
        CHECK(!pe_imp_logic_add(builder, PE_IMP_LOGIC_RDT0, 1, rdt, sizeof rdt));
        PeImpRoomLogic *logic = pe_imp_logic_finish(builder);
        CHECK(logic);
        if (!logic) return;
        static PeReScdRun run;
        PeReFlags flags = {0};
        const unsigned frames = counts[c] ? counts[c] : 65536u;
        pe_re_scd_run(logic, &flags, NULL, &run);          /* the first frame counts one */
        for (unsigned i = 1; i < frames; i++) pe_re_scd_tick(logic, &flags, NULL, &run);
        CHECK(!pe_re_flag(&flags, 0, 5));                  /* the last frame of the count still sleeps */
        pe_re_scd_tick(logic, &flags, NULL, &run);
        CHECK(pe_re_flag(&flags, 0, 5));
        free(logic);
    }
}

/* Plc_flg (SCE2.C): or, equal and xor into the work's Sce_flg; an operation past xor does nothing
 * and isn't a skip. */
static void test_plc_flg(void) {
    static uint8_t rdt[200];
    memset(rdt, 0, sizeof rdt);
    rdt[8 + 17 * 4] = 100;
    const uint8_t script[] = {
        4, 0, 11, 0,
        0x43, 1, 0x10, 0x00,                               /* equal 0x10 */
        0x43, 0, 0x05, 0x00,                               /* or 5: 0x15 */
        0x43, 2, 0x11, 0x00,                               /* xor 0x11: 4 */
        0x43, 3, 0xff, 0x7f,                               /* nothing */
        0x01, 0,
    };
    uint8_t body[sizeof script];
    memcpy(body, script, sizeof script);
    body[2] = 22;
    memcpy(rdt + 100, body, sizeof body);
    rdt[122] = 0x01;
    PeImpLogicBuilder *builder = pe_imp_logic_begin(PE_IMP_RE2, 0, 0, 0);
    CHECK(builder);
    if (!builder) return;
    CHECK(!pe_imp_logic_add(builder, PE_IMP_LOGIC_RDT0, 1, rdt, sizeof rdt));
    PeImpRoomLogic *logic = pe_imp_logic_finish(builder);
    CHECK(logic);
    if (!logic) return;
    static PeReScdRun run;
    PeReFlags flags = {0};
    pe_re_scd_run(logic, &flags, NULL, &run);
    CHECK(run.works[0][PE_RE_MEMBER_SCE_FLAGS] == 4);
    CHECK(run.skipped == 0);
    free(logic);
}

/* Se_vol toggles: the first scales the room's effects to its percent, the next puts them back. */
static void test_effect_volume(void) {
    static uint8_t rdt[200];
    memset(rdt, 0, sizeof rdt);
    rdt[8 + 17 * 4] = 100;
    const uint8_t script[] = {
        4, 0, 11, 0,
        0x80, 50,                                          /* down to half */
        0x09, 0, 2, 0,                                     /* sleep 2 frames */
        0x0a, 0, 0,                                        /* (its sleeping) */
        0x80, 30,                                          /* back to full: the percent is ignored */
        0x01, 0,
    };
    uint8_t body[sizeof script];
    memcpy(body, script, sizeof script);
    body[2] = 17;                                          /* proc 1 after the evt_end */
    memcpy(rdt + 100, body, sizeof body);
    rdt[117] = 0x01, rdt[118] = 0;
    PeImpLogicBuilder *builder = pe_imp_logic_begin(PE_IMP_RE2, 0, 0, 0);
    CHECK(builder);
    if (!builder) return;
    CHECK(!pe_imp_logic_add(builder, PE_IMP_LOGIC_RDT0, 1, rdt, sizeof rdt));
    PeImpRoomLogic *logic = pe_imp_logic_finish(builder);
    CHECK(logic);
    if (!logic) return;
    static PeReScdRun run;
    PeReFlags flags = {0};
    CHECK(pe_re_scd_effect_gain(NULL) == 1.0f);
    pe_re_scd_run(logic, &flags, NULL, &run);
    CHECK(run.skipped == 0 && pe_re_scd_effect_gain(&run) == 0.5f);
    for (int i = 0; i < 4; i++) pe_re_scd_tick(logic, &flags, NULL, &run);
    CHECK(run.skipped == 0 && pe_re_scd_effect_gain(&run) == 1.0f);
    free(logic);
}

/* Screen fades, as MAIN.C System_trans steps them: fade 0 rises from 0 in red only (subtract), fade 1
 * falls from the top in white (add) and goes off once it passes 0; fade_adjust sets a brightness. */
static void test_screen_fades(void) {
    static uint8_t rdt[200];
    memset(rdt, 0, sizeof rdt);
    rdt[8 + 17 * 4] = 100;
    const uint8_t script[] = {
        4, 0, 22, 0,
        0x53, 0, 2, 4, 0x00, 0x10,                         /* fade 0: subtract, red, +0x1000 a frame */
        0x53, 1, 1, 7, 0x00, 0xd0,                         /* fade 1: add, white, -0x3000 a frame */
        0x74, 2, 0x80, 0x3f,                               /* fade 2: brightness 0x3F80 (level 127) */
        0x01, 0,
        0x01, 0                                            /* proc 1 */
    };
    memcpy(rdt + 100, script, sizeof script);
    PeImpLogicBuilder *builder = pe_imp_logic_begin(PE_IMP_RE2, 0, 0, 0);
    CHECK(builder);
    if (!builder) return;
    CHECK(!pe_imp_logic_add(builder, PE_IMP_LOGIC_RDT0, 1, rdt, sizeof rdt));
    PeImpRoomLogic *logic = pe_imp_logic_finish(builder);
    CHECK(logic);
    if (!logic) return;
    static PeReScdRun run;
    PeReFlags flags = {0};
    pe_re_scd_run(logic, &flags, NULL, &run);
    CHECK(run.skipped == 0);
    int blend = -1;
    uint8_t rgb[3];
    CHECK(!pe_re_scd_fade(&run, 0, &blend, rgb));            /* nothing drawn before the first frame */
    pe_re_scd_tick(logic, &flags, NULL, &run);
    CHECK(pe_re_scd_fade(&run, 0, &blend, rgb) && blend == 2 && rgb[0] == 0 && rgb[1] == 0);
    CHECK(pe_re_scd_fade(&run, 1, &blend, rgb) && blend == 1 && rgb[0] == 0xa0 && rgb[2] == 0xa0);   /* from 0x5000 */
    CHECK(pe_re_scd_fade(&run, 2, &blend, rgb) && rgb[0] == 0 && rgb[1] == 0);   /* no mask: black */
    CHECK(!pe_re_scd_fade(&run, 3, NULL, NULL));
    pe_re_scd_tick(logic, &flags, NULL, &run);
    CHECK(pe_re_scd_fade(&run, 0, NULL, rgb) && rgb[0] == 0x20 && rgb[2] == 0);
    CHECK(pe_re_scd_fade(&run, 1, NULL, rgb) && rgb[1] == 0x40);
    pe_re_scd_tick(logic, &flags, NULL, &run);
    CHECK(!pe_re_scd_fade(&run, 1, NULL, NULL));             /* 0x2000 - 0x3000: below 0, off */
    CHECK(pe_re_scd_fade(&run, 0, NULL, rgb) && rgb[0] == 0x40);
    free(logic);
}

/* Sce_shake_on lasts the frame it's asked for: 3 left and 2 up, then nothing; a slide the other way
 * (negative) does nothing, as line_trans skips it. */
static void test_screen_shake(void) {
    static uint8_t rdt[200];
    memset(rdt, 0, sizeof rdt);
    rdt[8 + 17 * 4] = 100;
    const uint8_t script[] = {
        4, 0, 15, 0,
        0x5c, 3, 2,                                        /* this frame: 3 left, 2 up */
        0x09, 0, 1, 0, 0x0a, 0, 0,                         /* the next frame: nothing */
        0x5c, 0xfd, 0,                                     /* then a slide of -3: skipped */
        0x01, 0,
    };
    uint8_t body[sizeof script];
    memcpy(body, script, sizeof script);
    body[2] = (uint8_t)sizeof script;                      /* proc 1 after the evt_end */
    memcpy(rdt + 100, body, sizeof body);
    rdt[100 + sizeof script] = 0x01;
    PeImpLogicBuilder *builder = pe_imp_logic_begin(PE_IMP_RE2, 0, 0, 0);
    CHECK(builder);
    if (!builder) return;
    CHECK(!pe_imp_logic_add(builder, PE_IMP_LOGIC_RDT0, 1, rdt, sizeof rdt));
    PeImpRoomLogic *logic = pe_imp_logic_finish(builder);
    CHECK(logic);
    if (!logic) return;
    static PeReScdRun run;
    PeReFlags flags = {0};
    int dx = 0, dy = 0;
    pe_re_scd_run(logic, &flags, NULL, &run);
    CHECK(run.skipped == 0 && pe_re_scd_shake(&run, &dx, &dy) && dx == -3 && dy == -2);
    pe_re_scd_tick(logic, &flags, NULL, &run);
    CHECK(!pe_re_scd_shake(&run, &dx, &dy));
    for (int i = 0; i < 3; i++) pe_re_scd_tick(logic, &flags, NULL, &run);
    CHECK(run.skipped == 0 && !pe_re_scd_shake(&run, NULL, NULL));
    free(logic);
}

/* A room whose main script's procedure 0 is `code` then evt_end; procedure 1 only ends. */
static PeImpRoomLogic *script_room_text(const uint8_t *code, size_t n, const char *text, uint32_t texts, size_t tn);
static PeImpRoomLogic *script_room(const uint8_t *code, size_t n) { return script_room_text(code, n, NULL, 0, 0); }
static PeImpRoomLogic *script_room_text(const uint8_t *code, size_t n, const char *text, uint32_t texts, size_t tn) {
    static uint8_t rdt[700];
    memset(rdt, 0, sizeof rdt);
    rdt[8 + 17 * 4] = 100;
    const size_t end = 4 + n + 2;
    if (100 + end + 1 > sizeof rdt) return NULL;
    const uint8_t head[] = { 4, 0, (uint8_t)end, 0 };
    memcpy(rdt + 100, head, 4);
    memcpy(rdt + 104, code, n);
    rdt[104 + n] = 0x01;
    rdt[100 + end] = 0x01;
    PeImpLogicBuilder *builder = pe_imp_logic_begin(PE_IMP_RE2, 0, 0, 0);
    if (!builder) return NULL;
    if (pe_imp_logic_add(builder, PE_IMP_LOGIC_RDT0, 1, rdt, sizeof rdt)) return NULL;
    if (text && pe_imp_logic_add(builder, PE_IMP_LOGIC_TEXT, texts, text, (uint32_t)tn)) return NULL;
    return pe_imp_logic_finish(builder);
}

/* MOJIDISP.C Branch_disp: a room message with a choice code asks; the scripts wait (Wsleeping) until
 * the player answers, and read the answer from Mess_flg's low nibble (flag group 11, its bit 31 the
 * nibble's bit 0). A game with no answer lists shows the question as a message, as before. */
/* Computers by the zone's window number (data[0] & 3, as RE2's Sce_Windows): the door lock service takes
 * the Blue Card; the lab's staff registry takes GUEST, then finishes the next time; other numbers and
 * games with no computers say they don't respond. */
static void test_room_computers(void) {
    static PeReSession s;
    memset(&s, 0, sizeof s);
    s.game = pe_re_game_named("re2");
    s.zone.sce = PE_RE_ZONE_WINDOWS;
    s.zone.data[0] = 0x10;                                         /* computer 0 on camera 1 */
    CHECK(pe_re_session_computer(&s, 0) == PE_RE_COMPUTER_SAID && strstr(s.said, "locked"));
    CHECK(pe_re_give(&s.progress, 0x35, 1) == 0 || pe_re_has(&s.progress, 0x35));
    CHECK(pe_re_session_computer(&s, 0) == PE_RE_COMPUTER_ASK && strstr(s.said, "Blue Card"));
    CHECK(!pe_re_flag(&s.progress.flags, 4, 0x46));                /* asking changes nothing */
    CHECK(pe_re_session_computer(&s, 1) == PE_RE_COMPUTER_DONE && pe_re_flag(&s.progress.flags, 4, 0x46));
    CHECK(!pe_re_has(&s.progress, 0x35));
    CHECK(pe_re_session_computer(&s, 0) == PE_RE_COMPUTER_SAID && strstr(s.said, "released"));

    s.zone.data[0] = 0x21, s.zone.data[2] = 6;                     /* computer 1, the lab's registry */
    CHECK(pe_re_session_computer(&s, 0) == PE_RE_COMPUTER_TYPE && s.type_max == 8 && strstr(s.said, "user name"));
    CHECK(pe_re_session_computer_typed(&s, "LEON") == PE_RE_COMPUTER_TYPE && strstr(s.said, "database"));
    CHECK(pe_re_session_computer_typed(&s, "guest") == PE_RE_COMPUTER_TYPE);   /* as typed: the game's keys are capitals */
    CHECK(pe_re_session_computer_typed(&s, NULL) == PE_RE_COMPUTER_TYPE);
    CHECK(!pe_re_flag(&s.progress.flags, 4, 0x5B) && !pe_re_flag(&s.progress.flags, 1, 22));
    CHECK(pe_re_session_computer_typed(&s, "GUEST") == PE_RE_COMPUTER_DONE && strstr(s.said, "fingerprint"));
    CHECK(pe_re_flag(&s.progress.flags, 4, 0x5B) && pe_re_flag(&s.progress.flags, 1, 22));   /* STAT_GUEST_REG */
    CHECK(pe_re_session_computer(&s, 0) == PE_RE_COMPUTER_SAID && strstr(s.said, "24 hours"));
    CHECK(!pe_re_flag(&s.progress.flags, 1, 22) && pe_re_flag(&s.progress.flags, 4, 0x5B));
    CHECK(pe_re_session_computer(&s, 0) == PE_RE_COMPUTER_TYPE);  /* registered: it asks for a name again */

    s.zone.data[0] = 0x02;                                         /* no computer 2 in RE2 */
    CHECK(pe_re_session_computer(&s, 0) == PE_RE_COMPUTER_SAID && strstr(s.said, "doesn't respond"));
    static PeReGame other;
    other = *pe_re_game_named("re2"), other.game = "no-computers";
    s.game = &other, s.zone.data[0] = 0;
    CHECK(pe_re_session_computer(&s, 1) == PE_RE_COMPUTER_SAID && strstr(s.said, "doesn't respond"));
    s.game = pe_re_game_named("re2"), s.zone.sce = PE_RE_ZONE_ITEMBOX;     /* not a computer zone */
    CHECK(pe_re_session_computer(&s, 0) == PE_RE_COMPUTER_SAID && strstr(s.said, "doesn't respond"));
}

/* Move and damage zones (RE2 Sce_Move, Sce_Damage): a move zone carries her by its data each frame; a
 * damage zone hurts her once, pushes her away from its middle, and not again until her hit is over
 * and one more frame has passed. Every kind the game has is handled. */
static int s_hurt_amount, s_hurt_kind, s_hurt_heading, s_hurt_calls, s_zone_lost;
static int fake_zone_hurt(int amount, int kind, int heading) {
    s_hurt_amount = amount, s_hurt_kind = kind, s_hurt_heading = heading, s_hurt_calls++;
    return 3;
}
static void fake_lose_life(void) { s_zone_lost++; }
static void test_zone_move_damage(void) {
    for (unsigned k = 0; k < 15; k++) CHECK(pe_re_zone_kind_name(k) && pe_re_zone_kind_handled(k));
    CHECK(!pe_re_zone_kind_name(15) && !pe_re_zone_kind_handled(15) && !strcmp(pe_re_zone_kind_name(11), "damage"));
    PeImpTrigger t[2];
    memset(t, 0, sizeof t);
    t[0].zone.id = 2, t[0].zone.sce = PE_RE_ZONE_MOVE, t[0].zone.sat = 0x41;
    rect(t[0].zone.x, t[0].zone.z, 0, 0, 1000, 1000);
    t[0].data[0] = 10, t[0].data[2] = 7, t[0].data[4] = (uint8_t)(-20 & 0xFF), t[0].data[5] = 0xFF;   /* +10, y 7, -20 */
    t[1].zone.id = 3, t[1].zone.sce = PE_RE_ZONE_DAMAGE, t[1].zone.sat = 0x41;
    rect(t[1].zone.x, t[1].zone.z, 2000, 0, 3000, 1000);
    t[1].data[0] = 1, t[1].data[2] = 5;                           /* hit routine 1, 5 life */
    PeImpLogicBuilder *b = pe_imp_logic_begin(PE_IMP_RE2, 0, 0, 0);
    CHECK(b && !pe_imp_logic_add_trigger(b, t, 2));
    PeImpRoomLogic *room = pe_imp_logic_finish(b);
    CHECK(room != NULL);
    if (!room) return;
    static PeReSession s;
    memset(&s, 0, sizeof s);
    s.game = pe_re_game_named("re2"), s.logic = room;
    char why[64];
    CHECK(pe_re_session_step(&s, NULL, 500, 500, 0, why, sizeof why) == PE_RE_STAY);
    CHECK(s.x == 510 && s.z == 480 && s.moved && s.zone_moves == 1);
    s.moved = 0;
    CHECK(pe_re_session_step(&s, NULL, 1500, 500, 0, why, sizeof why) == PE_RE_STAY && s.x == 1500 && !s.moved);

    s.zone_hurt = fake_zone_hurt;
    pe_re_session_step(&s, NULL, 2500, 100, 0, why, sizeof why);     /* below its middle: pushed toward -z */
    CHECK(s_hurt_calls == 1 && s_hurt_amount == 5 && s_hurt_kind == 1 && s_hurt_heading == 0 && s.zone_hurts == 1);
    CHECK(s.run.looks.vib[0][0].on && s.run.looks.vib[1][0].on && s.run.looks.vib[1][0].pow == 0x96 &&
          s.run.looks.vib[1][0].time == 10);                    /* the pad shakes as in RE2 */
    for (int f = 0; f < 3; f++) pe_re_session_step(&s, NULL, 2500, 100, 0, why, sizeof why);
    CHECK(s_hurt_calls == 1);                                     /* hurt for 3 frames, then one frame passes */
    pe_re_session_step(&s, NULL, 2900, 500, 0, why, sizeof why);  /* right of its middle: pushed toward +x */
    CHECK(s_hurt_calls == 2 && s_hurt_heading == 3072);

    s.zone_hurt = NULL, s.lose_life = fake_lose_life, s.hurt_left = 0, s.hurt_skip = 0, s_zone_lost = 0;
    pe_re_session_step(&s, NULL, 2500, 900, 0, why, sizeof why);  /* no host hit: the life, the usual hurt */
    CHECK(s_zone_lost == 5 && s.hurt_left == 30 && s.zone_hurts == 3 && s_hurt_calls == 2);
    free(room);
}

static int shown_none(void *ctx) { (void)ctx; return 0; }

/* A caller that steps a room's scripts with no host (tests, tools) has nobody to show a message: it is read in
 * the frame it's put up, so a script waiting on it (Wsleeping) goes on, as before rooms asked questions. The
 * story route stopped in 2-0B and the 6-0D boss test held while every message waited for a reader. */
static void test_message_without_reader(void) {
    static const uint8_t code[] = {
        0x2b, 0, 1, 0, 0, 0,                                       /* message 1 */
        0x0b, 0x0c,                                                /* wait while it's up */
        0x22, 4, 0x51, 1,                                          /* then: flag 0x51 */
    };
    static const char text[] = "Plain words.\0Use the\nkey?@00\0";
    for (int run_first = 0; run_first < 2; run_first++) {
        PeImpRoomLogic *room = script_room_text(code, sizeof code, text, 2, sizeof text);
        CHECK(room);
        if (!room) return;
        static PeReFlags flags;
        static PeReScdRun run;
        memset(&flags, 0, sizeof flags), memset(&run, 0, sizeof run);
        if (run_first) pe_re_scd_run(room, &flags, NULL, &run);
        else {
            pe_re_scd_run(room, &flags, &(PeReScdHost){.talking = shown_none}, &run);   /* put up, waiting */
            CHECK(!pe_re_flag(&flags, 4, 0x51) && pe_re_scd_mess_flg(&flags) == 0x80);
        }
        for (int f = 0; f < 3; f++) pe_re_scd_tick(room, &flags, NULL, &run);
        CHECK(pe_re_flag(&flags, 4, 0x51) && pe_re_scd_mess_flg(&flags) == 0);
        free(room);
    }
    printf("ok: with nobody to show a message, a room's script reads it and goes on\n");
}

static void test_room_question(void) {
    static const uint8_t code[] = {
        0x2b, 0, 1, 0, 0, 0,                                       /* message 1, no stop bits */
        0x0b, 0x0c,                                                /* wait while it's up */
        0x06, 0, 12, 0, 0x21, 11, 31, 1, 0x22, 4, 0x50, 1,         /* if answer bit 0 (the second): flag 0x50 */
        0x07, 0, 8, 0, 0x22, 4, 0x51, 1,                           /* else: flag 0x51 */
    };
    static const char text[] = "Plain words.\0Use the\nkey?@00\0";
    PeReQuestion q;
    CHECK(pe_re_question_for("re2", 0x00, &q) && q.count == 2 && !strcmp(q.answer[0], "Yes") && !strcmp(q.answer[1], "No"));
    CHECK(pe_re_question_for("re2", 0x86, &q) && q.count == 2 && !strcmp(q.answer[0], "Machine Gun"));
    CHECK(pe_re_question_for("re2", 0x02, &q) && q.count == 6 && !strcmp(q.answer[5], "6"));
    CHECK(!pe_re_question_for("re2", 0x07, &q) && !q.asks && !pe_re_question_for("re3", 0x00, &q));
    CHECK(!pe_re_question_for("re2", -1, &q) && !pe_re_question_for(NULL, 0, &q));
    for (int answer = 0; answer < 3; answer++) {                   /* 2: a game with no lists */
        PeImpRoomLogic *room = script_room_text(code, sizeof code, text, 2, sizeof text);
        CHECK(room);
        if (!room) return;
        char said[64];
        CHECK(!pe_re_message(room, 1, said, sizeof said) && !strcmp(said, "Use the key?"));
        CHECK(pe_re_message_choice(room, 1) == 0 && pe_re_message_choice(room, 0) == -1);
        static PeReSession s;
        memset(&s, 0, sizeof s);
        static PeReGame no_lists;                                  /* RE2's rooms, a game with no answer lists */
        no_lists = *pe_re_game_named("re2"), no_lists.game = "no-lists";
        s.game = answer < 2 ? pe_re_game_named("re2") : &no_lists;
        s.logic = room;
        const PeReScdHost shows = {.talking = shown_none};     /* as the session runs a room: someone shows it */
        pe_re_scd_run(room, &s.progress.flags, &shows, &s.run);
        CHECK(pe_re_scd_mess_flg(&s.progress.flags) == 0x80);   /* Mess_set: up, answer 0 */
        CHECK(pe_re_session_tick(&s) == PE_RE_SAID && !strcmp(s.said, "Use the key?"));
        if (answer == 2) {
            CHECK(!s.question.asks && !s.run.asking && pe_re_session_answer(&s, 0) < 0);
            for (int f = 0; f < 3; f++) pe_re_session_tick(&s);
            CHECK(pe_re_scd_mess_flg(&s.progress.flags) == 0 && pe_re_flag(&s.progress.flags, 4, 0x51));
            free(room);
            continue;
        }
        CHECK(s.question.asks && s.question.count == 2 && s.run.asking);
        for (int f = 0; f < 5; f++) pe_re_session_tick(&s);
        CHECK(!pe_re_flag(&s.progress.flags, 4, 0x50) && !pe_re_flag(&s.progress.flags, 4, 0x51));   /* it waits */
        CHECK(pe_re_session_answer(&s, 2) < 0 && s.run.asking);   /* not one of its answers */
        CHECK(!pe_re_session_answer(&s, answer) && !s.run.asking && !s.question.asks);
        CHECK(pe_re_scd_mess_flg(&s.progress.flags) == (unsigned)answer);   /* down, the answer kept */
        CHECK(pe_re_session_answer(&s, answer) < 0);
        for (int f = 0; f < 3; f++) pe_re_session_tick(&s);       /* Wsleeping lets it go on the next frame */
        CHECK(pe_re_flag(&s.progress.flags, 4, 0x50) == (answer == 1) && pe_re_flag(&s.progress.flags, 4, 0x51) == (answer == 0));
        free(room);
    }
    printf("ok: a room's question waits for the player's answer, which its script reads\n");
}

static int s_host_poison, s_lost;
static int note_poisoned(void *ctx) { (void)ctx; return s_host_poison; }
static void note_lose_life(void *ctx) { (void)ctx; s_lost++; }

/* PLAYER.C Player_move's poison: a hit (the host's poison) sets RE2's timer, which nothing counts down;
 * once the host lets go a point of life goes every 31 frames, none while the game is stopped, and
 * Plc_heal ends it. */
static void test_poison(void) {
    static const uint8_t code[] = {0x86};                          /* Poison_ck alone: no task waits */
    PeImpRoomLogic *room = script_room(code, sizeof code);
    CHECK(room);
    if (!room) return;
    static PeReScdRun run;
    memset(&run, 0, sizeof run);
    PeReFlags flags = {0};
    PeReScdHost host = {0};
    host.poisoned = note_poisoned, host.lose_life = note_lose_life;
    s_host_poison = 1, s_lost = 0;
    pe_re_scd_run(room, &flags, &host, &run);
    pe_re_scd_tick(room, &flags, &host, &run);
    CHECK(flags.work[PE_RE_WORK_POISON] == PE_RE_POISON_HIT && s_lost == 0);
    for (int i = 0; i < 40; i++) pe_re_scd_tick(room, &flags, &host, &run);
    CHECK(s_lost == 0);                                            /* the host's poison drains for itself */
    s_host_poison = 0;                                             /* the fight's over: PE lets go */
    const int down = (uint8_t)flags.work[PE_RE_WORK_POISON_DOWN];
    for (int i = 0; i < down; i++) pe_re_scd_tick(room, &flags, &host, &run);
    CHECK(s_lost == 0);
    pe_re_scd_tick(room, &flags, &host, &run);
    CHECK(s_lost == 1);
    for (int i = 0; i < 31; i++) pe_re_scd_tick(room, &flags, &host, &run);
    CHECK(s_lost == 2 && flags.work[PE_RE_WORK_POISON] == PE_RE_POISON_HIT);
    pe_re_flag_set(&flags, PE_RE_FG_STOP, 0, 1);                   /* Stop_flg's top bit: Player_move waits */
    for (int i = 0; i < 100; i++) pe_re_scd_tick(room, &flags, &host, &run);
    CHECK(s_lost == 2);
    pe_re_flag_set(&flags, PE_RE_FG_STOP, 0, 0);
    free(room);
    static const uint8_t heal[] = {0x83};
    room = script_room(heal, sizeof heal);
    CHECK(room);
    if (!room) return;
    memset(&run, 0, sizeof run);
    pe_re_scd_run(room, &flags, &host, &run);
    CHECK(!flags.work[PE_RE_WORK_POISON] && !flags.work[PE_RE_WORK_POISON_DOWN]);
    for (int i = 0; i < 100; i++) pe_re_scd_tick(room, &flags, &host, &run);
    CHECK(s_lost == 2);
    free(room);
    printf("ok: RE2's poison stays after the host's and drains a point every 31 frames\n");
}

/* SCE1.C Rbj_reset as ROOM.C Replace_rdt does it: each room move now loaded is tested against Rbj_set_flg
 * from its top bit (flag 30:0 the first move), a set bit drops it, and the word moves up one for every
 * move looked at. A second Rbj_reset works on the moves the first one kept. */
static void test_room_moves_reset(void) {
    static uint8_t rdt[700];
    memset(rdt, 0, sizeof rdt);
    rdt[8 + 17 * 4] = 100;
    rdt[8 + 22 * 4] = 600 & 0xFF, rdt[8 + 22 * 4 + 1] = 600 >> 8;
    rdt[600] = 8, rdt[604] = 5;                                    /* table at 8, five moves */
    static const uint8_t code[] = {
        0x22, 30, 1, 1, 0x22, 30, 3, 1, 0x6C,                      /* drop moves 1 and 3 */
        0x22, 30, 0, 1, 0x6C,                                      /* then the first move left (0) */
    };
    const size_t n = sizeof code, end = 4 + n + 2;
    const uint8_t head[] = { 4, 0, (uint8_t)end, 0 };
    memcpy(rdt + 100, head, 4);
    memcpy(rdt + 104, code, n);
    rdt[104 + n] = 0x01;
    rdt[100 + end] = 0x01;
    PeImpLogicBuilder *builder = pe_imp_logic_begin(PE_IMP_RE2, 0, 0, 0);
    CHECK(builder);
    if (!builder || pe_imp_logic_add(builder, PE_IMP_LOGIC_RDT0, 1, rdt, sizeof rdt)) return;
    PeImpRoomLogic *room = pe_imp_logic_finish(builder);
    CHECK(room);
    if (!room) return;
    PeReFlags flags = {0};
    flags.bits[PE_RE_FG_RBJ][0] = 0xFF;                            /* a room change clears Rbj_set_flg */
    static PeReScdRun run;
    memset(&run, 0, sizeof run);
    CHECK(pe_re_scd_room_move_kept(&run, 3));                      /* before any Rbj_reset: all kept */
    pe_re_scd_run(room, &flags, NULL, &run);
    CHECK(run.looks.rbj_resets == 2 && run.looks.rbj_count == 2);
    CHECK(!pe_re_scd_room_move_kept(&run, 0) && !pe_re_scd_room_move_kept(&run, 1));
    CHECK(pe_re_scd_room_move_kept(&run, 2) && !pe_re_scd_room_move_kept(&run, 3) && pe_re_scd_room_move_kept(&run, 4));
    for (unsigned b = 0; b < 32; b++) CHECK(!pe_re_flag(&flags, PE_RE_FG_RBJ, b));   /* shifted out */
    free(room);
    printf("ok: Rbj_reset drops the room moves Rbj_set_flg names\n");
}

/* SCE2.C's actor opcodes: Flr_set, Super_set / reset / on (parenting by yaw), Parts_set, Plc_neck,
 * Kage_set, Col_chg_set, Plc_gun, Plc_gun_eff, Rbj_reset. */
static void test_actor_looks(void) {
    const uint8_t code[] = {
        0x38, 2, 1, 0x38, 3, 0,                                          /* floor records 2 and 3: none here */
        0x2e, 1, 0, 0x32, 0, 0xe8, 0x03, 0, 0, 0, 0,                     /* the player at x 1000 */
        0x33, 0, 0, 0, 0x00, 0x04, 0, 0,                                 /* facing 0x400 */
        0x2e, 3, 0,                                                      /* enemy 0 rides on the player: */
        0x48, 0, 0x40, 0, 100, 0, 0, 0, 0, 0, 0, 0, 0, 0x04, 0, 0,       /* 100 along its x, turned 0x400 */
        0x6e, 0, 3, 5, 0x11, 0x11, 0x6e, 0, 3, 5, 0x34, 0x12,            /* part 3 field 5: the latest kept */
        0x41, 5, 2, 0, 0, 0, 0, 0, 0x22, 0x11,                           /* neck: trace the partner */
        0x60, 3, 0, 10, 20, 30, 0, 1, 0x80, 0, 4, 0, 0xfc, 0xff,         /* enemy 0's shadow */
        0x45, 1, 2, 3, 4,                                                /* no colour change on an enemy */
        0x4a, 7, 0x63, 0x6c,                                             /* aiming, step 7; gun_eff; rbj */
    };
    PeImpRoomLogic *logic = script_room(code, sizeof code);
    CHECK(logic);
    if (!logic) return;
    static PeReScdRun run;
    PeReFlags flags = {0};
    pe_re_scd_run(logic, &flags, NULL, &run);
    const PeReLooks *lk = &run.looks;
    CHECK(run.skipped == 0);
    CHECK(lk->floor_set[2] == 0 && lk->floor_set[3] == 0);              /* past the room's records: nothing */
    int x, y, z, dir;
    CHECK(lk->super[2] == 0x140);
    CHECK(pe_re_scd_world(&run, 2, &x, &y, &z, &dir) && x == 1000 && y == 0 && z == -100 && dir == 0x800);
    CHECK(lk->nparts == 1 && lk->part_edit[0].work == 2 && lk->part_edit[0].part == 3 &&
          lk->part_edit[0].field == 5 && lk->part_edit[0].value == 0x1234);
    CHECK(lk->neck[2].set && lk->neck[2].flags == (0x80 | 4) && lk->neck[2].point[0] == 1 && lk->neck[2].point[1] == -0x8000 &&
          lk->neck[2].attr == 0x1122);
    CHECK(lk->shadow[2].set && lk->shadow[2].rgb[2] == 30 && lk->shadow[2].half_x == 0x100 &&
          lk->shadow[2].half_z == 0x80 && lk->shadow[2].off_x == 4 && lk->shadow[2].off_z == -4);
    {   /* pe_re_scd_shadows resolves work 2 (on parent at 1000,0,-100 facing 0x800 = 180 deg,
         * so rotated off=(4,-4) flips to (-4,+4)) and drops dead/zero-rgb/zero-size shadows. */
        run.works[2][0] = 1;
        PeReActorShadow sh[4];
        int n = pe_re_scd_shadows(&run, sh, 4);
        CHECK(n == 1 && sh[0].work == 2 && sh[0].r == 10 && sh[0].g == 20 && sh[0].b == 30);
        CHECK(sh[0].half_x == 0x100 && sh[0].half_z == 0x80);
        CHECK(fabs(sh[0].x - 996.0) < 0.01 && fabs(sh[0].y - 0.0) < 0.01 && fabs(sh[0].z - (-96.0)) < 0.01);
        run.em_dead[0] = 1;
        CHECK(pe_re_scd_shadows(&run, sh, 4) == 0);
        run.em_dead[0] = 0;
        run.looks.shadow[2].rgb[0] = run.looks.shadow[2].rgb[1] = run.looks.shadow[2].rgb[2] = 0;
        CHECK(pe_re_scd_shadows(&run, sh, 4) == 0);
    }
    CHECK(!lk->color_cycle[2].set);
    CHECK(run.works[2][PE_RE_MEMBER_ROUTINE0] == 4 && run.works[2][PE_RE_MEMBER_ROUTINE1] == 7);
    CHECK(lk->rbj_resets == 1);
    {   /* Plc_neck resolved for drawing: the head's turn from the body, clamped as a neck can. */
        int16_t yaw, pitch;
        PeReScdRun *r = &run;
        memset(r->looks.super, 0, sizeof r->looks.super);
        memset(&r->looks.neck[2], 0, sizeof r->looks.neck[2]);
        r->looks.neck[2].set = 1, r->looks.neck[2].flags = 0x80 | 4;   /* Plc_neck COORD */
        r->looks.neck[2].point[0] = 1000, r->looks.neck[2].point[1] = -2600, r->looks.neck[2].point[2] = -1000;
        CHECK(pe_re_scd_neck(r, 2, 0, 0, 0, 0, &yaw, &pitch) && yaw == 512 && pitch == 0);   /* 45 deg left */
        CHECK(pe_re_scd_neck(r, 2, 0, 0, 0, 512, &yaw, &pitch) == 0 && yaw == 0);           /* already facing */
        r->looks.neck[2].point[0] = -1000, r->looks.neck[2].point[2] = 0;                    /* behind: clamped */
        CHECK(pe_re_scd_neck(r, 2, 0, 0, 0, 0, &yaw, &pitch) && (yaw == PE_RE_NECK_YAW_MAX || yaw == -PE_RE_NECK_YAW_MAX));
        r->looks.neck[2].point[0] = 1000, r->looks.neck[2].point[1] = 0;                     /* at the feet: down */
        CHECK(pe_re_scd_neck(r, 2, 0, 0, 0, 0, &yaw, &pitch) && yaw == 0 && pitch == PE_RE_NECK_PITCH_MAX);
        r->looks.neck[2].flags = 0x80 | 0x10 | 2;                                             /* front */
        CHECK(pe_re_scd_neck(r, 2, 0, 0, 0, 0, &yaw, &pitch) == 0 && yaw == 0 && pitch == 0);
        r->looks.neck[2].flags = 0x80 | 4;                                                    /* trace */
        r->looks.neck[2].point[0] = 0, r->looks.neck[2].point[1] = -0x8000, r->looks.neck[2].point[2] = 0;
        r->works[0][PE_RE_MEMBER_POS_X] = 0, r->works[0][PE_RE_MEMBER_POS_Y] = 0, r->works[0][PE_RE_MEMBER_POS_Z] = 2000;
        CHECK(pe_re_scd_neck(r, 2, 0, 0, 0, 0, &yaw, &pitch) && yaw == -PE_RE_NECK_YAW_MAX && pitch == 0);
        r->looks.neck[2].point[0] = 5;                                                        /* an absent enemy */
        r->works[5][0] = 0;
        CHECK(pe_re_scd_neck(r, 2, 0, 0, 0, 0, &yaw, &pitch) < 0);                         /* nothing to aim at */
        CHECK(pe_re_scd_neck(r, 40, 0, 0, 0, 0, &yaw, &pitch) == 0);                        /* not a look actor */
    }
    {   /* Rot_neck: the head turns toward the aim a step a frame at Plc_neck's speed, within the limits;
         * a nod (mode 3) dips and comes back the record's count of times, then the head rests ahead. */
        int16_t yaw, pitch;
        PeReScdRun *r = &run;
        int x, y, z, dir;
        CHECK(pe_re_scd_world(r, 2, &x, &y, &z, &dir));
        memset(&r->looks.neck[2], 0, sizeof r->looks.neck[2]);
        r->looks.neck[2].set = 1, r->looks.neck[2].flags = 0x80 | 8;   /* an angle */
        r->looks.neck[2].point[1] = 0x180, r->looks.neck[2].attr = 0x2040;                       /* 0x40 a frame */
        pe_re_scd_neck_step(r, 2);
        CHECK(pe_re_scd_neck_turn(r, 2, &yaw, &pitch) && yaw == 0x40 && pitch == 0);
        for (int f = 0; f < 10; f++) pe_re_scd_neck_step(r, 2);
        CHECK(pe_re_scd_neck_turn(r, 2, &yaw, &pitch) && yaw == 0x180 && pitch == 0);
        r->looks.neck[2].point[1] = 0x700;                                                       /* past the limit */
        for (int f = 0; f < 10; f++) pe_re_scd_neck_step(r, 2);
        CHECK(pe_re_scd_neck_turn(r, 2, &yaw, &pitch) && yaw == PE_RE_NECK_YAW_MAX);
        r->looks.neck[2].flags = 0x80 | 2 | 0x10;                                                /* front */
        for (int f = 0; f < 20; f++) pe_re_scd_neck_step(r, 2);
        CHECK(!pe_re_scd_neck_turn(r, 2, &yaw, &pitch) && yaw == 0 && pitch == 0);
        r->looks.neck[2].flags = 0x80 | 2 | 8 | 0x20;                                            /* nod twice */
        r->looks.neck[2].point[0] = 2, r->looks.neck[2].point[1] = r->looks.neck[2].point[2] = 0;
        int lowest = 0, dips = 0, was_down = 0;
        for (int f = 0; f < 200 && r->looks.neck[2].flags != (2 | 0x10); f++) {
            pe_re_scd_neck_step(r, 2);
            pe_re_scd_neck_turn(r, 2, &yaw, &pitch);
            if (pitch > lowest) lowest = pitch;
            if (pitch == PE_RE_NECK_PITCH_MAX && !was_down) dips++;
            was_down = pitch == PE_RE_NECK_PITCH_MAX;
        }
        CHECK(r->looks.neck[2].flags == (2 | 0x10) && dips == 2 && lowest == PE_RE_NECK_PITCH_MAX && yaw == 0);
        memset(&r->looks.neck[2], 0, sizeof r->looks.neck[2]);
    }
    {   /* Parts_set's own fields (SCENARIO.H PARTS_*): 2 Be_flg low half (PARTS_BE_PRESENT draws the
         * part), 4-6 Cdir (angles); 0-1 colour and 3 Be_flg high half are kept, not drawn. */
        PeReScdRun *r = &run;
        r->looks.nparts = 0;
        const PeRePartEdit e[] = {{2, 3, PE_RE2_PARTS_BE_FLAG0, 0}, {2, 4, PE_RE2_PARTS_CDIR_Y, 0x100},
                                  {2, 4, PE_RE2_PARTS_POLY_RGB0, 50}, {2, 5, PE_RE2_PARTS_POLY_RGB1, 9},
                                  {3, 4, PE_RE2_PARTS_CDIR_Y, 70}, {2, 6, PE_RE2_PARTS_BE_FLAG0, 0},
                                  {2, 6, PE_RE2_PARTS_BE_FLAG0, PE_RE2_PARTS_BE_PRESENT | PE_RE2_PARTS_BE_CUT_CK},
                                  {2, 7, PE_RE2_PARTS_BE_FLAG1, 0}, {2, 8, 12, 50}};
        memcpy(r->looks.part_edit, e, sizeof e);
        r->looks.nparts = (int)(sizeof e / sizeof e[0]);
        PeReSceneActor a = {0};
        pe_re_scd_part_edits(r, 2, &a);
        CHECK(a.part_hidden == 1u << 3);                    /* colour 0 on part 4 hides nothing */
        CHECK(a.nedits == 1 && a.edit[0].part == 4 && a.edit[0].pos_set == 0 &&
              a.edit[0].rot_set == 2 && a.edit[0].rot[1] == 0x100);
        pe_re_scd_part_edits(r, 3, &a);
        CHECK(a.part_hidden == 0 && a.nedits == 1 && a.edit[0].rot[1] == 70);
        r->looks.nparts = 0;
    }
    free(logic);

    const uint8_t off[] = {                                              /* off the parent, then onto it */
        0x2e, 1, 0, 0x32, 0, 0xe8, 0x03, 0, 0, 0, 0, 0x33, 0, 0, 0, 0x00, 0x04, 0, 0,
        0x2e, 3, 0, 0x48, 0, 0x40, 0, 100, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
        0x49, 0, 1, 0, 2, 0, 3, 0,                                       /* reset: stays at (1000, -100) */
        0x2e, 3, 1, 0x72, 0, 0x40, 0, 0, 0, 0, 0, 200, 0, 0, 0, 0, 0x01, 0, 0,   /* enemy 1 200 ahead */
    };
    logic = script_room(off, sizeof off);
    CHECK(logic);
    if (!logic) return;
    pe_re_scd_run(logic, &flags, NULL, &run);
    CHECK(run.skipped == 0 && run.looks.super[2] == 0);
    CHECK(run.works[2][PE_RE_MEMBER_POS_X] == 1000 && run.works[2][PE_RE_MEMBER_POS_Z] == -100);
    CHECK(run.works[2][14] == 1 && run.works[2][PE_RE_MEMBER_CDIR_Y] == 2 && run.works[2][16] == 3);
    CHECK(run.works[3][PE_RE_MEMBER_POS_X] == 1200 && run.works[3][PE_RE_MEMBER_POS_Z] == 0 &&
          run.works[3][PE_RE_MEMBER_CDIR_Y] == 0x500 && run.works[3][14] == 0 && run.works[3][16] == 0x1000);
    free(logic);

    /* Super_on's pitch (Bow_3D: a +X tipped up by Rz(0x200) reads as pitch 0x200, kept as 0x200 + 0x1000
     * less 0x400 plus 0x400), and SUPER_WORK_TYPE_ENEMY's n is G.pEnemy[n]: 0x81 is the partner. */
    const uint8_t on_partner[] = {
        0x2e, 2, 0, 0x32, 0, 0xe8, 0x03, 0, 0, 0, 0, 0x33, 0, 0, 0, 0, 0, 0, 0,   /* partner at x 1000 */
        0x2e, 3, 0, 0x72, 0, 0x81, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x02,  /* enemy 0 on it, tipped */
        0x2e, 3, 1, 0x48, 0, 0x82, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,     /* enemy 1 rides enemy 0 */
    };
    logic = script_room(on_partner, sizeof on_partner);
    CHECK(logic);
    if (!logic) return;
    pe_re_scd_run(logic, &flags, NULL, &run);
    CHECK(run.skipped == 0 && run.works[2][PE_RE_MEMBER_POS_X] == 1000);
    CHECK(run.works[2][14] == 0 && run.works[2][PE_RE_MEMBER_CDIR_Y] == 0 && (run.works[2][16] & 0xFFF) == 0x200);
    CHECK(run.looks.super[3] == 0x182);
    run.looks.super[3] = 0;
    free(logic);

    /* Super_on + Super_set rotation (parent pitched 90 deg around X = 0x400:
     * local +Y=(0, 100, 0) maps to (0, 0, +100))
     * and Col_chg_set colour-cycle stepping + PeReSceneActor propagation. */
    const uint8_t rot3d[] = {
        0x2e, 1, 0, 0x32, 0, 0, 0, 0, 0, 0, 0,                           /* player at origin */
        0x33, 0, 0x00, 0x04, 0, 0, 0, 0,                                 /* player pitched rx=0x400 (+90 deg) */
        0x2e, 3, 0,                                                      /* enemy 0: Super_on local (0,100,0), rx=0x200 */
        0x72, 0, 0x40, 0, 0, 0, 100, 0, 0, 0, 0x00, 0x02, 0, 0, 0, 0,
        0x2e, 3, 1,                                                      /* enemy 1: Super_set on player, local (0,100,0), rx=0x100 */
        0x48, 0, 0x40, 0, 0, 0, 100, 0, 0, 0, 0x00, 0x01, 0, 0, 0, 0,
        0x45, 0x07, 0, 0, 3,                                             /* enemy 1 has no colour change: nothing */
        0x2D, 0, 0, 0x81, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,   /* object 0 with one (ctr 0x81) */
        0x2e, 4, 0,
        0x45, 0x07, 0, 0, 3,                                             /* ping-pong colour cycle (red boosted, 3 steps, wait=0) */
    };
    logic = script_room(rot3d, sizeof rot3d);
    CHECK(logic);
    if (!logic) return;
    pe_re_scd_run(logic, &flags, NULL, &run);
    CHECK(run.skipped == 0);
    /* Rx(+90): (0, 100, 0) -> (0, 0, +100). Super_on turns it by PL_WEP2.C Bow_3D of the world +X,
     * which both turns about X leave alone: no yaw, and a level pitch (Cdir_z 0xC00 + 0x400). */
    CHECK(run.works[2][PE_RE_MEMBER_POS_X] == 0 && run.works[2][PE_RE_MEMBER_POS_Y] == 0 &&
          run.works[2][PE_RE_MEMBER_POS_Z] == 100);
    CHECK(run.works[2][14] == 0 && run.works[2][PE_RE_MEMBER_CDIR_Y] == 0 && run.works[2][16] == 0x1000);
    int wx = 0, wy = 0, wz = 0, wrx = 0, wry = 0, wrz = 0;
    CHECK(pe_re_scd_world_rot(&run, 3, &wx, &wy, &wz, &wrx, &wry, &wrz));
    CHECK(wx == 0 && wy == 0 && wz == 100 && wrx == 0x500 && wry == 0 && wrz == 0);
    /* SCE2.C Col_chg_set only reaches a Cc_parts slot, which SCE1.C Obj_model_set makes for an object */
    unsigned frame = 9;
    CHECK(pe_re_scd_color_frame(&run, 3, &frame) == PE_RE_CC_NONE && frame == 0);
    CHECK(run.looks.color_cycle[18].set && run.looks.color_cycle[18].ctr == 0x87 && run.looks.color_cycle[18].num == 3);
    CHECK(pe_re_scd_color_frame(&run, 18, &frame) == PE_RE_CC_COLOUR && frame == 0);
    pe_re_scd_tick(logic, &flags, NULL, &run);                     /* step 7: OM.C Col_chg has none */
    CHECK(pe_re_scd_color_frame(&run, 18, &frame) == PE_RE_CC_COLOUR && frame == 0 && run.looks.color_cycle[18].cnt == 0);
    /* OM.C Tex_ctr: a colour change counting round (2), wait 2 of 3 blocks */
    PeReColorCycle *cc = &run.looks.color_cycle[18];
    *cc = (PeReColorCycle){.set = 1, .inited = 1, .ctr = 0x82, .wait = 2, .num = 3};
    static const uint8_t round[] = {0, 0, 1, 1, 2, 2, 0, 0};
    for (int i = 0; i < 8; i++) {
        pe_re_scd_tick(logic, &flags, NULL, &run);
        CHECK(pe_re_scd_color_frame(&run, 18, &frame) == PE_RE_CC_COLOUR && frame == round[i]);
    }
    /* up and down (3 then 4), wait 1 */
    *cc = (PeReColorCycle){.set = 1, .inited = 1, .ctr = 0x83, .wait = 1, .num = 3};
    static const uint8_t bounce[] = {0, 1, 2, 1, 0, 1, 2, 1, 0};
    for (int i = 0; i < 9; i++) {
        pe_re_scd_tick(logic, &flags, NULL, &run);
        CHECK(pe_re_scd_color_frame(&run, 18, &frame) == PE_RE_CC_COLOUR && frame == bounce[i]);
    }
    /* once (1): up to the last block and stays */
    *cc = (PeReColorCycle){.set = 1, .inited = 1, .ctr = 0x81, .wait = 1, .num = 3};
    for (int i = 0; i < 6; i++) pe_re_scd_tick(logic, &flags, NULL, &run);
    CHECK(pe_re_scd_color_frame(&run, 18, &frame) == PE_RE_CC_COLOUR && frame == 2 && cc->cnt == 2);
    /* a texture change counting round wraps to wait: its block 0 is the page's own, drawn over */
    *cc = (PeReColorCycle){.set = 1, .inited = 1, .ctr = 0x42, .wait = 1, .num = 4, .cnt = 1};
    static const uint8_t pages[] = {1, 2, 3, 1, 2};
    for (int i = 0; i < 5; i++) {
        pe_re_scd_tick(logic, &flags, NULL, &run);
        CHECK(pe_re_scd_color_frame(&run, 18, &frame) == PE_RE_CC_TEXTURE && frame == pages[i]);
    }
    *cc = (PeReColorCycle){.set = 1, .inited = 1, .ctr = 0x40, .num = 5};   /* step 0: block num, from VRAM's corner */
    pe_re_scd_tick(logic, &flags, NULL, &run);
    CHECK(pe_re_scd_color_frame(&run, 18, &frame) == PE_RE_CC_TEXTURE_VRAM && frame == 5);
    *cc = (PeReColorCycle){.set = 1, .inited = 1, .ctr = 0x82, .wait = 1, .num = 3};
    pe_re_flag_set(&flags, PE_RE_FG_STOP, 31 - 27, 1);             /* Om_move waits */
    for (int i = 0; i < 3; i++) pe_re_scd_tick(logic, &flags, NULL, &run);
    CHECK(cc->cnt == 0);
    pe_re_flag_set(&flags, PE_RE_FG_STOP, 31 - 27, 0);
    /* PeReSceneActor exposes the 3D pitch and roll. */
    run.works[3][0] = 1;
    run.works[3][PE_RE_MEMBER_ID] = 0x3f;
    PeReSceneActor actors[4];
    int nact = pe_re_scd_scene_actors(&run, actors, 4);
    CHECK(nact == 1 && actors[0].slot == 1 && actors[0].dir_x == 0x500 && actors[0].z == 100);
    memset(run.looks.color_cycle, 0, sizeof run.looks.color_cycle);
    free(logic);
}

static unsigned s_map_hint = 0xFFFF;
static void note_map_hint(void *ctx, unsigned map) { (void)ctx; s_map_hint = map; }

/* SCE2.C's room opcodes: the lights (this cut's and a named cut's), Mirror_set, Mizu_div_set,
 * Sce_scr_move, the line moves (for the frame), Door_model_set, Sce_espr_control / espr3d / espr_task,
 * St_map_hint. */
/* A door file's sounds: Se_on(0, n) through the file's head (EDT0, read as DOOR_SND_HEAD cut down) and
 * its VAB, as SND.C Snd_se_stad; wave n + 1 where there's no table or it names no wave. */
static void test_door_sounds(void) {
    static uint8_t vab[0x820 + 512];
    memset(vab, 0, sizeof vab);
    memcpy(vab, "pBAV", 4);
    vab[18] = 1, vab[22] = 3;                                            /* 1 program, 3 waves */
    vab[0x820 + 1 * 32 + 22] = 3, vab[0x820 + 2 * 32 + 22] = 1, vab[0x820 + 3 * 32 + 22] = 2;   /* tones 1-3 */
    static const uint8_t head[16] = {
        0, 0, 0x10, 0x20,                                                /* SE 0: program 0, tone 1 and one more */
        1, 0, 0x30, 0,                                                   /* SE 1: tone 3 */
        16, 0, 0, 0, 0, 0, 0, 0};                                        /* Vh_offset 16, Pad */
    PeImpLogicBuilder *b = pe_imp_logic_begin(PE_IMP_RE2, 0, 0, 0);
    pe_imp_logic_add(b, PE_IMP_DOOR_EDT0, 0, head, sizeof head);
    pe_imp_logic_add(b, PE_IMP_DOOR_VAB0, 0, vab, sizeof vab);
    PeImpRoomLogic *l = pe_imp_logic_finish(b);
    uint8_t w[8];
    CHECK(l && pe_re_door_se_waves(l, 0, w) == 2 && w[0] == 3 && w[1] == 1);
    CHECK(pe_re_door_se_waves(l, 1, w) == 1 && w[0] == 2);             /* the closing sound */
    CHECK(pe_re_door_se_waves(l, 2, w) == 1 && w[0] == 3);             /* past the table: n + 1 */
    free(l);
    b = pe_imp_logic_begin(PE_IMP_RE2, 0, 0, 0);                         /* imported before EDT0 was kept */
    pe_imp_logic_add(b, PE_IMP_DOOR_VAB0, 0, vab, sizeof vab);
    l = pe_imp_logic_finish(b);
    CHECK(l && pe_re_door_se_waves(l, 0, w) == 1 && w[0] == 1);
    CHECK(pe_re_door_se_waves(NULL, 4, w) == 1 && w[0] == 5);
    free(l);
}

/* A door file's scene (DOOR.C): its script on tasks 10-13, its models, sounds and layer change. */
static void test_door_scene(void) {
    static const uint8_t script[] = {
        4, 0, 48, 0,                                                     /* procedures 0 and 1 */
        /* procedure 0 (task 10): door 0 = the file's model 2, brightness ramp (0x100), closing sound (0x800),
         * layer change at frame 3 (0x400, type 3) from 0xC0 */
        0x4d, 0, 0, 3, 1, 2, 0xc0, 0x0d, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x04, 0, 0,
        0x36, 0, 3, 0, 0, 0, 0, 0, 0, 0, 0, 0,                           /* Se_on: the door bank's sound 3 */
        0x04, 14, 0, 1,                                                  /* Evt_exec 14: the first free door task */
        0x09, 0x0a, 10, 0,                                               /* Sleep 10 */
        0x01, 0,                                                         /* Evt_end: the door is done */
        /* procedure 1 (task 11) */
        0x36, 0, 5, 0, 0, 0, 0, 0, 0, 0, 0, 0,
        0x09, 0x0a, 3, 0,
        0x01, 0,
    };
    uint8_t scene[8 + sizeof script + 4] = {0};
    const uint32_t end = 8 + sizeof script;                              /* the model and texture after the script */
    scene[0] = (uint8_t)end, scene[4] = (uint8_t)end;
    memcpy(scene + 8, script, sizeof script);
    CHECK(sizeof script == 4 + 44 + 18 && sizeof script < 256);
    static PeReScdRun run;
    PeReFlags flags = {0};
    flags.work[12] = 1, flags.work[13] = 1, flags.work[15] = 7;          /* DSce_work as Door_init sets it */
    CHECK(!pe_re_scd_door_start(scene, 6, &flags, NULL, &run));          /* no script */
    CHECK(pe_re_scd_door_start(scene, sizeof scene, &flags, NULL, &run) && run.task[0].status && !run.task[1].status);
    PeReDoorModelDraw doors[PE_RE_DOOR_MODELS];
    CHECK(pe_re_scd_door_models(&run, doors, PE_RE_DOOR_MODELS) == 0);
    CHECK(pe_re_scd_door_tick(scene, sizeof scene, &flags, NULL, &run) == 1);
    CHECK(pe_re_scd_door_models(&run, doors, PE_RE_DOOR_MODELS) == 1 && doors[0].index == 0 && doors[0].model == 2 &&
          doors[0].rgb == 8 && (doors[0].attr2 & 0xC0) == 0xC0);       /* the ramp's first step */
    CHECK(run.door_se_count == 2 && run.door_se[0] == 3 && run.door_se[1] == 5);   /* task 11 ran too */
    CHECK(run.door_close_sound && run.task[1].status && run.task[1].proc == 1 && !run.task[2].status);
    run.door_se_count = 0;
    pe_re_scd_door_tick(scene, sizeof scene, &flags, NULL, &run);
    pe_re_scd_door_tick(scene, sizeof scene, &flags, NULL, &run);
    CHECK((run.looks.door[0].attr2 & 0xC0) == 0xC0);
    pe_re_scd_door_tick(scene, sizeof scene, &flags, NULL, &run);        /* frame 3: DoorSort's layer change */
    CHECK((run.looks.door[0].attr2 & 0xC0) == 0x40 && run.door_frames == 4);
    CHECK(!run.task[1].status && run.door_se_count == 0);                /* task 11's Sleep 3 is over */
    int frames = 4;
    while (pe_re_scd_door_tick(scene, sizeof scene, &flags, NULL, &run) && frames < 40) frames++;
    CHECK(frames == 10 && !run.task[0].status);                          /* task 10's Sleep 10, then Evt_end */
    CHECK(!pe_re_scd_door_tick(scene, sizeof scene, &flags, NULL, &run));
    CHECK(run.skipped == 0);
}

static void test_room_looks(void) {
    const uint8_t code[] = {
        0x6a, 0, 1, 12, 0xf4, 0x01,                                      /* this cut's light 1 y = 500 */
        0x6b, 2, 0x80, 0,                                                /* its light 2's brightness */
        0x7c, 0, 9, 8, 7, 0,                                             /* its light 0's colour */
        0x7d, 5, 1, 12, 0x58, 0x02,                                      /* cut 5's light 1 y = 600 */
        0x7e, 0, 5, 2, 0x40, 0,
        0x7f, 5, 0, 1, 2, 3,
        0x6a, 0, 1, 12, 0xbc, 0x02,                                      /* this cut's light 1 y again: 700 */
        0x73, 1, 100, 0, 0xfb, 0xff, 50, 0,                              /* the mirror */
        0x5d, 4, 0x6d, 0, 0xf0, 0xff,                                    /* water strips; scroll -16 */
        0x77, 0, 7, 0, 0x78, 10, 0xfe, 0xff, 1, 0, 0x78, 11, 2, 0, 0, 0, 0x79,   /* line 10; 11 skipped */
        0x4d, 1, 3, 4, 1, 9, 0x10, 0x08, 0, 0, 10, 0, 20, 0, 30, 0, 0, 0, 0, 0x04, 0, 0,   /* door model 1 */
        0x52, 1, 2, 3, 4, 5,
        0x54, 0, 0x02, 0x01, 3, 0, 0x10, 0, 1, 0, 2, 0, 3, 0, 4, 0, 5, 0, 6, 0, 0xff, 0xff,
        0x75, 0, 0x02, 0x01, 1, 0, 0x10, 0, 1, 0, 2, 0, 3, 0, 4, 0, 5, 0, 6, 0, 0, 0,
        0x82, 3, 0,                                                      /* enemy 0's sprites gone */
        0x84, 7,
    };
    PeImpRoomLogic *logic = script_room(code, sizeof code);
    CHECK(logic);
    if (!logic) return;
    static PeReScdRun run;
    PeReFlags flags = {0};
    flags.work[PE_RE_WORK_CUT] = 3;
    PeReScdHost host = {0};
    host.map_hint = note_map_hint;
    pe_re_scd_run(logic, &flags, &host, &run);
    const PeReLooks *lk = &run.looks;
    CHECK(run.skipped == 0);
    CHECK(lk->nlight == 6);
    CHECK(lk->light[0].cut == 3 && lk->light[0].kind == PE_RE_LIGHT_POS && lk->light[0].index == 1 &&
          lk->light[0].axis == 1 && lk->light[0].value == 700);
    CHECK(lk->light[1].cut == 3 && lk->light[1].kind == PE_RE_LIGHT_KIDO && lk->light[1].index == 2 &&
          lk->light[1].value == 0x80);
    CHECK(lk->light[2].kind == PE_RE_LIGHT_COLOR && lk->light[2].rgb[0] == 9 && lk->light[2].rgb[2] == 7);
    CHECK(lk->light[3].cut == 5 && lk->light[3].value == 600);
    CHECK(lk->light[4].cut == 5 && lk->light[4].index == 2 && lk->light[4].value == 0x40);
    CHECK(lk->light[5].cut == 5 && lk->light[5].index == 0 && lk->light[5].rgb[1] == 2);
    CHECK(lk->mirror.on && lk->mirror.flg == 1 && lk->mirror.pos == 100 && lk->mirror.min == -5 && lk->mirror.max == 50);
    CHECK(pe_re_flag(&flags, PE_RE_FG_STATUS, 31 - 16));     /* STAT_MIRROR_MATRIX */
    {   /* Set_room's mask on the next room: the mirror and the status screen go, bits 14 and 20 up stay */
        PeReFlags next = flags;
        pe_re_flag_set(&next, PE_RE_FG_STATUS, 31 - 15, 1);
        pe_re_flag_set(&next, PE_RE_FG_STATUS, 31 - 14, 1);
        pe_re_flag_set(&next, PE_RE_FG_STATUS, 31 - 20, 1);
        static PeReScdRun again;
        pe_re_scd_run(logic, &next, NULL, &again);
        CHECK(!pe_re_flag(&next, PE_RE_FG_STATUS, 31 - 15));
        CHECK(pe_re_flag(&next, PE_RE_FG_STATUS, 31 - 14) && pe_re_flag(&next, PE_RE_FG_STATUS, 31 - 20));
        CHECK(pe_re_flag(&next, PE_RE_FG_STATUS, 31 - 16));   /* the room's script sets the mirror again */
    }
    CHECK(lk->mizu_div == 4 && lk->scroll_set && lk->scroll_y == -16);
    int dx, dy;
    CHECK(lk->line_on && lk->line_prio == 7 && lk->nlines == 1);
    CHECK(pe_re_scd_line(&run, 10, &dx, &dy) && dx == -2 && dy == 1 && !pe_re_scd_line(&run, 11, NULL, NULL));
    CHECK(lk->door[1].set && lk->door[1].id == 3 && lk->door[1].model == 9 && lk->door[1].attr2 == 0x810 &&
          lk->door[1].pos[2] == 30 && lk->door[1].dir[1] == 0x400);
    CHECK(run.works[51][0] == 1 && run.works[51][PE_RE_MEMBER_POS_Y] == 20);
    {   /* the doors to draw: door 1's model at its work; its attr2 0x10 puts it on door 0 once that is there */
        PeReDoorModelDraw doors[PE_RE_DOOR_MODELS];
        CHECK(pe_re_scd_door_models(&run, doors, PE_RE_DOOR_MODELS) == 1 && doors[0].index == 1 && doors[0].model == 9 &&
              doors[0].x == 10 && doors[0].y == 20 && doors[0].z == 30 && doors[0].dir_y == 0x400 && !doors[0].asset[0]);
        run.works[50][0] = 1, run.works[50][PE_RE_MEMBER_POS_X] = 1000;     /* door 0's work, not a model */
        CHECK(pe_re_scd_door_models(&run, doors, PE_RE_DOOR_MODELS) == 1 && doors[0].x == 1010 &&
              doors[0].y == 20 && doors[0].z == 30 && doors[0].dir_y == 0x400);
        run.works[50][0] = 0, run.works[50][PE_RE_MEMBER_POS_X] = 0;
        run.works[51][0] = 0;                                               /* a door gone from the room */
        CHECK(pe_re_scd_door_models(&run, doors, PE_RE_DOOR_MODELS) == 0);
        run.works[51][0] = 1;
        CHECK(pe_re_scd_door_models(&run, doors, 0) == 0);
    }
    CHECK(lk->espr_ctrls == 1 && lk->espr_ctrl[4] == 5);
    CHECK(lk->nespr3d == 1 && lk->espr3d[0].on2 && lk->espr3d[0].kind == 1 && lk->espr3d[0].d0 == 0x102 &&
          lk->espr3d[0].pos2[2] == 6);
    CHECK(lk->map_hint == 8 && lk->map_phase == 1 && s_map_hint == 0xFFFF);   /* the map waits for the fade out */
    uint8_t stop0[4];
    memcpy(stop0, flags.bits[PE_RE_FG_STOP], 4);
    pe_re_scd_tick(logic, &flags, &host, &run);
    CHECK(!pe_re_scd_line(&run, 10, NULL, NULL) && run.looks.nlines == 0 && run.skipped == 0);
    {   /* GAME.C's door demo: the stops from bit 24 on, six frames to black, the map, then back in */
        CHECK(lk->map_phase == 2 && pe_re_flag(&flags, PE_RE_FG_STOP, 0) && pe_re_flag(&flags, PE_RE_FG_STOP, 7));
        CHECK(run.fade[0].shown && run.fade[0].blend == 2 && run.fade[0].kido == 0x1800);
        int t = 1;
        while (lk->map_phase == 2 && t < 30) pe_re_scd_tick(logic, &flags, &host, &run), t++;
        CHECK(t == 7 && s_map_hint == 7 && lk->map_phase == 3 && run.fade[0].kido == 0x7FFF);
        static const uint8_t none[4];
        CHECK(!memcmp(flags.bits[PE_RE_FG_STOP], none, 4));
        const uint32_t ticks = run.ticks;
        pe_re_scd_tick(logic, &flags, &host, &run);         /* the map's frame: the room waits */
        CHECK(lk->map_phase == 3 && run.ticks == ticks);
        pe_re_scd_tick(logic, &flags, &host, &run);         /* closed: the fade in, the stops but bit 28 */
        CHECK(lk->map_phase == 4 && pe_re_flag(&flags, PE_RE_FG_STOP, 0) && !pe_re_flag(&flags, PE_RE_FG_STOP, 3));
        t = 0;
        while (lk->map_phase == 4 && t < 30) pe_re_scd_tick(logic, &flags, &host, &run), t++;
        CHECK(t == 5 && !memcmp(flags.bits[PE_RE_FG_STOP], stop0, 4));
    }
    free(logic);
}

/* Sce_espr3d_on / on2 start the same sprites as Sce_espr_on: here from the common bank (the room has no
 * effects of its own), at Mag = the record's Bit, on the world or a work, run by ESP.C and ESP_R.C:
 * the first move step (Esp_01) sets Be_flg from its Free3 (0xB203: drawn, half, flat, moving, animating)
 * and goes on to the second, whose Transx/Transy stay; the frames show 4 and 5 game frames and then
 * the effect ends. Sce_espr_task and Esp_kill* end them sooner. */
static const uint8_t s_fake_block[] = {
    2, 0, 1, 0, 0x40, 0, 0x1e, 0,                                 /* frames, sprites, Clut, Tpage */
    0, 1, 3, 0, 0, 0, 0, 0,  0, 1, 4, 0, 0, 0, 0, 0,              /* two frames of one sprite */
};
static const uint8_t s_fake_sprites[] = {0, 0, 0, 0};
static const uint8_t s_fake_moves[16 + 8 + 48] = {
    4, 0, 4, 0, 4, 0, 4, 0, 4, 0, 4, 0, 4, 0, 4, 0,            /* every type's table at word 4 */
    1, 0, 0, 0,  2, 0, 0, 0,                                   /* one group of two steps */
    1, 0, 0, 0, 0x00, 0x08, 0x00, 0x10, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0x03, 0xb2, 0, 0, 0, 0,   /* Esp_01 */
    0, 0, 0, 0, 0x00, 0x08, 0x00, 0x10, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,         /* Esp_00 */
};
static int s_core_asks;
static int fake_core_effect(void *ctx, unsigned id, unsigned palette, PeImpRe2CoreEffect *out) {
    (void)ctx;
    s_core_asks++;
    if (id != 0x20 || palette != 1) return -1;
    *out = (PeImpRe2CoreEffect){.sequence = {.frames = s_fake_block + 8, .sprites = s_fake_sprites,
                                             .frame_count = 2, .sprite_count = 1,
                                             .moves = s_fake_moves, .move_size = sizeof s_fake_moves}};
    return 0;
}

static void test_espr3d_effects(void) {
    const uint8_t code[] = {
        0x54, 4, 0x20, 0x08, 0, 0, 0, 0x30, 100, 0, 0xce, 0xff, 200, 0, 0, 4, 0, 0, 0, 0, 0, 0,   /* world, lying flat */
        0x75, 5, 0x20, 0x08, 1, 0, 0, 0, 10, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,             /* on the player */
        0x54, 6, 0x21, 0x08, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,             /* not in the bank */
    };
    PeImpRoomLogic *logic = script_room(code, sizeof code);
    CHECK(logic);
    if (!logic) return;
    static PeReScdRun run;
    PeReFlags flags = {0};
    PeReScdHost host = {0};
    host.core_effect = fake_core_effect;
    s_core_asks = 0;
    pe_re_scd_run(logic, &flags, &host, &run);                      /* the scripts, then one Esp_move */
    CHECK(run.skipped == 0 && run.looks.nespr3d == 3 && s_core_asks == 2);   /* 0x20 asked once, then kept */
    PeReEffect effects[PE_RE_EFFECT_MAX];
    run.works[0][PE_RE_MEMBER_POS_X] = 1000, run.works[0][PE_RE_MEMBER_CDIR_Y] = 0;
    CHECK(pe_re_scd_effects(&run, effects) == 2);
    CHECK(effects[0].id == 0x20 && effects[0].type == 0x08 && effects[0].scale == 0x30 && effects[0].handle == 0 &&
          !effects[0].tagged && effects[0].x == 100 && effects[0].y == -50 && effects[0].z == 200 &&
          effects[0].frame == 0);
    /* a quarter turn about x lays the picture on the floor: its x along the room's x, its y along z */
    CHECK(effects[0].ax[0] == 4096 && !effects[0].ax[1] && !effects[0].ax[2]);
    CHECK(!effects[0].ay[0] && !effects[0].ay[1] && effects[0].ay[2] == 4096);
    CHECK(effects[0].mag == 0x3000 && effects[0].transx == 0x800 && effects[0].transy == 0x1000 && effects[0].flat &&
          effects[0].half && effects[0].routine == 0);
    CHECK(effects[1].mag == 0 && effects[1].scale == 0 && effects[1].tagged && effects[1].handle == 5 &&
          effects[1].attachment == 1 && effects[1].x == 1010);
    CHECK(effects[1].ax[0] == 4096 && effects[1].ay[1] == 4096);
    run.works[0][PE_RE_MEMBER_CDIR_Y] = 0x400;                      /* one on the player turns with the body */
    CHECK(pe_re_scd_effects(&run, effects) == 2 && effects[1].x == 1000 && effects[1].z == -10);
    CHECK(!effects[1].ax[0] && effects[1].ax[2] == -4096 && effects[1].ay[1] == 4096);
    run.works[0][PE_RE_MEMBER_CDIR_Y] = 0;
    int frame1 = 0;
    for (int i = 0; i < 6; i++) {
        pe_re_scd_tick(logic, &flags, &host, &run);
        CHECK(pe_re_scd_effects(&run, effects) == 2);
        frame1 |= effects[0].frame == 1;
    }
    CHECK(frame1);
    pe_re_scd_tick(logic, &flags, &host, &run);                     /* 8 game frames: both done */
    CHECK(pe_re_scd_effects(&run, effects) == 0);
    free(logic);

    const uint8_t kill[] = {
        0x54, 4, 0x20, 0x08, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
        0x75, 5, 0x20, 0x08, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
        0x82, 1, 0,                                                      /* the player's sprites gone */
    };
    logic = script_room(kill, sizeof kill);
    CHECK(logic);
    if (!logic) return;
    pe_re_scd_run(logic, &flags, &host, &run);
    CHECK(run.skipped == 0 && pe_re_scd_effects(&run, effects) == 1 && effects[0].attachment == 0);
    CHECK(run.looks.nespr3d == 1 && run.looks.espr3d[0].kind == 0);
    free(logic);

    /* ESP.C Esp_kill on a position (kind 0): Get_matrix gives GsIDMATRIX for every work no, so the
     * kill takes the position sprites of that id and type whatever their no. */
    const uint8_t kill_pos[] = {
        0x54, 4, 0x20, 0x08, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
        0x54, 5, 0x20, 0x08, 0, 3, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
        0x54, 6, 0x20, 0x08, 1, 3, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
        0x4C, 0x20, 0x08, 0, 7,                                          /* both position sprites */
    };
    logic = script_room(kill_pos, sizeof kill_pos);
    CHECK(logic);
    if (!logic) return;
    pe_re_scd_run(logic, &flags, &host, &run);
    CHECK(run.skipped == 0 && pe_re_scd_effects(&run, effects) == 1 && effects[0].attachment == 1);
    free(logic);

    /* ESP.C Esp_kill2: Id2 is ins[1] only for the *2 calls and 0 for the rest, so 0 takes those. */
    const uint8_t kill_id2[] = {
        0x54, 4, 0x20, 0x08, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
        0x75, 5, 0x20, 0x08, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
        0x65, 0,                                                         /* the untagged one */
    };
    logic = script_room(kill_id2, sizeof kill_id2);
    CHECK(logic);
    if (!logic) return;
    pe_re_scd_run(logic, &flags, &host, &run);
    CHECK(run.skipped == 0 && pe_re_scd_effects(&run, effects) == 1 && effects[0].tagged && effects[0].handle == 5);
    free(logic);

    /* On the player's body (0x80 | part) and the partner's (0xA0 | part), as SCE2.C Get_matrix reads
     * the work kind: the RE2 part's joint on the person's own side (part 11 holds the weapon: the right
     * hand), the offset turned with the body, placed at the body's origin until a host moves it. */
    const uint8_t body[] = {
        0x3a, 1, 0x20, 0x08, 0x8b, 0, 0, 8, 100, 0, 0xec, 0xff, 0, 0, 0, 0,     /* the player's right hand */
        0x64, 2, 0x20, 0x08, 0xa8, 0, 0, 8, 0, 0, 0, 0, 0, 0, 0, 0,             /* the partner's head */
        0x3a, 3, 0x20, 0x08, 0x8f, 0, 0, 8, 0, 0, 0, 0, 0, 0, 0, 0,             /* part 15: no such part */
        0x3a, 4, 0x20, 0x08, 0x4b, 0, 0, 8, 0, 0, 0, 0, 0, 0, 0, 0,             /* 0x40: no part in RE2 */
    };
    logic = script_room(body, sizeof body);
    CHECK(logic);
    if (!logic) return;
    pe_re_scd_run(logic, &flags, &host, &run);
    run.works[0][PE_RE_MEMBER_POS_X] = 1000, run.works[0][PE_RE_MEMBER_POS_Z] = 500;
    run.works[0][PE_RE_MEMBER_CDIR_Y] = 0x400;
    run.works[1][PE_RE_MEMBER_POS_X] = -300, run.works[1][PE_RE_MEMBER_CDIR_Y] = 0;
    CHECK(run.skipped == 2 && pe_re_scd_effects(&run, effects) == 2);
    CHECK(effects[0].body_joint == PE_JOINT_HAND_R + 1 && effects[0].body_off[0] == 0 && effects[0].body_off[1] == -20 &&
          effects[0].body_off[2] == -100 && effects[0].x == 1000 && effects[0].y == -20 && effects[0].z == 400);
    CHECK(effects[1].body_joint == PE_JOINT_HEAD + 1 && effects[1].x == -300 && effects[1].tagged);
    free(logic);
}

/* RDT LIT section (section 9) + Light_*_set(*2) overrides + pe_re_light_sample attenuation. */
static void test_room_light_sampling(void) {
    uint8_t rdt[240];
    memset(rdt, 0, sizeof rdt);
    rdt[1] = 2; /* 2 cameras */
    rdt[8 + 9 * 4] = 100;  /* pLit: 2 x 40 bytes at 100..179 */
    rdt[8 + 16 * 4] = 180; /* pScdx at 180 */

    /* Camera 0 base LIT at 100: ambient (40, 40, 40), light 0 rgb (100, 50, 0) at (1000, 0, 0) kido 2000 */
    uint8_t *c0 = rdt + 100;
    c0[4] = 100; c0[5] = 50; c0[6] = 0;
    c0[13] = 40; c0[14] = 40; c0[15] = 40;
    c0[16] = (uint8_t)(1000 & 0xFF); c0[17] = (uint8_t)(1000 >> 8);
    c0[34] = (uint8_t)(2000 & 0xFF); c0[35] = (uint8_t)(2000 >> 8);

    /* Camera 1 base LIT at 140: ambient (20, 30, 80), light 1 rgb (0, 200, 0) at (0, 0, 0) kido 1000 */
    uint8_t *c1 = rdt + 140;
    c1[7] = 0; c1[8] = 200; c1[9] = 0;
    c1[13] = 20; c1[14] = 30; c1[15] = 80;
    c1[36] = (uint8_t)(1000 & 0xFF); c1[37] = (uint8_t)(1000 >> 8);

    /* Script at 180: override camera 0 light 0 colour to (200, 100, 0), and camera 1 light 1 kido to 0 (off) */
    rdt[180] = 2; rdt[181] = 0;
    uint8_t *p = rdt + 182;
    *p++ = 0x7C; *p++ = 0; *p++ = 200; *p++ = 100; *p++ = 0; *p++ = 0;       /* Light_color_set(0, 200,100,0) */
    *p++ = 0x7E; *p++ = 0; *p++ = 1; *p++ = 1; *p++ = 0; *p++ = 0;           /* Light_kido_set2(cut=1, idx=1, 0) */
    *p++ = 0x01; *p++ = 0;

    PeImpLogicBuilder *b = pe_imp_logic_begin(PE_IMP_RE2, 0, 0, 0);
    CHECK(b && !pe_imp_logic_add(b, PE_IMP_LOGIC_RDT0, 1, rdt, sizeof rdt));
    PeImpRoomLogic *logic = pe_imp_logic_finish(b);
    CHECK(logic);
    if (!logic) return;

    static PeReScdRun run;
    PeReFlags flags = {0};
    pe_re_scd_run(logic, &flags, NULL, &run);
    CHECK(run.skipped == 0);

    PeReRoomLight l0, l1, none;
    uint8_t rgb[3];
    /* Camera 0: base LIT + script colour override (200, 100, 0) at (1000, 0, 0) radius 2000 */
    CHECK(pe_re_scd_room_light(logic, &run, 0, &l0) && l0.active);
    CHECK(l0.ambient[0] == 40 && l0.light[0].rgb[0] == 200 && l0.light[0].rgb[1] == 100 &&
          l0.light[0].pos[0] == 1000 && l0.light[0].kido == 2000);
    pe_re_light_sample(&l0, 1000.0, 0.0, 0.0, rgb);            /* at light: full ambient + colour */
    CHECK(rgb[0] == 240 && rgb[1] == 140 && rgb[2] == 40);
    pe_re_light_sample(&l0, 0.0, 0.0, 0.0, rgb);              /* half radius: ambient + 50% colour */
    CHECK(rgb[0] == 140 && rgb[1] == 90 && rgb[2] == 40);
    pe_re_light_sample(&l0, -2000.0, 0.0, 0.0, rgb);          /* past radius: ambient only */
    CHECK(rgb[0] == 40 && rgb[1] == 40 && rgb[2] == 40);

    /* Camera 1: script turned light 1 kido to 0 -> ambient only */
    CHECK(pe_re_scd_room_light(logic, &run, 1, &l1) && l1.active && l1.light[1].kido == 0);
    pe_re_light_sample(&l1, 0.0, 0.0, 0.0, rgb);
    CHECK(rgb[0] == 20 && rgb[1] == 30 && rgb[2] == 80);

    /* Inactive / missing camera falls back to neutral (255, 255, 255) */
    CHECK(!pe_re_scd_room_light(logic, &run, 9, &none) && !none.active);
    pe_re_light_sample(&none, 0.0, 0.0, 0.0, rgb);
    CHECK(rgb[0] == 255 && rgb[1] == 255 && rgb[2] == 255);
    free(logic);
}

/* RDT FLR section (section 11) + Flr_set overrides + the sound number Snd_se_walk makes of them. */
static void test_floor_surface_footsteps(void) {
    uint8_t rdt[220];
    memset(rdt, 0, sizeof rdt);
    rdt[1] = 1;
    rdt[8 + 11 * 4] = 100; /* pFlr: u16 count + 3 x 12 bytes = 38 bytes at 100..137 */
    rdt[8 + 16 * 4] = 140; /* pScdx at 140 */

    /* 3 floor zones:
     * 0: x=0..1000, z=0..1000, se_no=2 (metal), floor=0
     * 1: x=1001..2000, z=0..1000, type 1, floor 0x80 (off initially)
     * 2: x=0..1000, z=0..1000, se_no=3 (wood), floor=1 */
    uint8_t *flr = rdt + 100;
    flr[0] = 3;
    uint8_t *r0 = flr + 2;
    r0[4] = (uint8_t)(1000 & 0xFF); r0[5] = (uint8_t)(1000 >> 8);
    r0[6] = (uint8_t)(1000 & 0xFF); r0[7] = (uint8_t)(1000 >> 8);
    r0[8] = 2; r0[10] = 0;
    uint8_t *r1 = flr + 14;
    r1[0] = (uint8_t)(1001 & 0xFF); r1[1] = (uint8_t)(1001 >> 8);
    r1[4] = (uint8_t)(999 & 0xFF); r1[5] = (uint8_t)(999 >> 8);
    r1[6] = (uint8_t)(1000 & 0xFF); r1[7] = (uint8_t)(1000 >> 8);
    r1[8] = 1; r1[10] = 0x80;
    uint8_t *r2 = flr + 26;
    r2[4] = (uint8_t)(1000 & 0xFF); r2[5] = (uint8_t)(1000 >> 8);
    r2[6] = (uint8_t)(1000 & 0xFF); r2[7] = (uint8_t)(1000 >> 8);
    r2[8] = 3; r2[10] = 1;

    /* Init script: Flr_set(0, 0) mutes zone 0; Flr_set(1, 1) enables zone 1; Flr_set(3, 1) is past the
     * room's 3 records and does nothing. */
    uint8_t *sc = rdt + 140;
    sc[0] = 2; sc[1] = 0;
    const uint8_t init_code[] = {0x38, 0, 0, 0x38, 1, 1, 0x38, 3, 1, 0x01};
    memcpy(sc + 2, init_code, sizeof init_code);

    char why[160] = "";
    PeImpRoomLogic *logic = pe_imp_rdt_logic(PE_IMP_RE2, 0, 0, 0, rdt, sizeof rdt, why, sizeof why);
    CHECK(logic != NULL);
    if (!logic) return;

    /* Before script overrides: zone 0 = 2, zone 1 muted = -1, zone 2 on floor 1 = 3, outside = -1. */
    CHECK(pe_re_scd_floor_surface(logic, NULL, 500.0, 500.0, 0) == 2);
    CHECK(pe_re_scd_floor_surface(logic, NULL, 1500.0, 500.0, 0) == -1);
    CHECK(pe_re_scd_floor_surface(logic, NULL, 500.0, 500.0, 1) == 3);
    CHECK(pe_re_scd_floor_surface(logic, NULL, 3000.0, 500.0, 0) == -1);
    CHECK(pe_re_scd_floor_surface(logic, NULL, 1000.0, 1000.0, 0) == 2);   /* the far edges count (Hit_ck_box) */

    /* After script Flr_set overrides: zone 0 muted (-1), zone 1 unmuted (1), zone 2 unchanged (3). */
    static PeReScdRun run;
    PeReFlags flags = {0};
    pe_re_scd_run(logic, &flags, NULL, &run);
    CHECK(run.skipped == 0);
    CHECK(pe_re_scd_floor_surface(logic, &run, 500.0, 500.0, 0) == -1);
    CHECK(pe_re_scd_floor_surface(logic, &run, 1500.0, 500.0, 0) == 1);
    CHECK(pe_re_scd_floor_surface(logic, &run, 500.0, 500.0, 1) == 3);
    CHECK(run.looks.floor_set[3] == 0);

    /* Snd_se_walk's number: the floor's type, one more for a run, 0x1D off every record, 0x1A in water */
    CHECK(pe_re_scd_walk_se(logic, NULL, 500.0, 500.0, 0, 0, 0) == 2);
    CHECK(pe_re_scd_walk_se(logic, NULL, 500.0, 500.0, 0, 0, 1) == 3);
    CHECK(pe_re_scd_walk_se(logic, &run, 500.0, 500.0, 0, 0, 0) == 0x1D);
    CHECK(pe_re_scd_walk_se(logic, NULL, 3000.0, 500.0, 0, 0, 1) == 0x1E);
    CHECK(pe_re_scd_walk_se(logic, NULL, 500.0, 500.0, 0, -300, 0) == 0x1A);
    CHECK(pe_re_scd_walk_se(logic, NULL, 500.0, 500.0, 0, -300, 1) == 0x1B);
    free(logic);
}

/* A step plays the room's own sound for that floor (SND.C Snd_se_walk): the wave its bank's table names,
 * one tone only, and nothing where the table has no entry. */
static void test_walk_sound(void) {
    static uint8_t rdt[3200];
    memset(rdt, 0, sizeof rdt);
    rdt[8 + 17 * 4] = 100;                                 /* main script */
    rdt[8 + 0 * 4] = 200;                                  /* EDT, 48 entries */
    rdt[8 + 1 * 4] = 392 & 0xFF, rdt[8 + 1 * 4 + 1] = 392 >> 8;     /* VAB header */
    rdt[8 + 11 * 4] = 120;                                 /* pFlr: one record of type 5 */
    const uint8_t script[] = {2, 0, 0x01, 0};
    memcpy(rdt + 100, script, sizeof script);
    uint8_t *flr = rdt + 120;
    flr[0] = 1;
    flr[2 + 4] = (uint8_t)(1000 & 0xFF), flr[2 + 5] = (uint8_t)(1000 >> 8);
    flr[2 + 6] = (uint8_t)(1000 & 0xFF), flr[2 + 7] = (uint8_t)(1000 >> 8);
    flr[2 + 8] = 5;
    memset(rdt + 200, 0xFF, 192);
    const uint8_t walk[4] = {0, 1, 0x20, 0x20}, run_se[4] = {0, 0, 0x00, 0};   /* walk: an extra tone, not played */
    memcpy(rdt + 200 + 5 * 4, walk, 4);
    memcpy(rdt + 200 + 6 * 4, run_se, 4);
    uint8_t *vh = rdt + 392;
    memcpy(vh, "pBAV", 4);
    vh[22] = 9;
    vh[0x820 + 512 + 2 * 32 + 22] = 7;
    vh[0x820 + 512 + 3 * 32 + 22] = 8;
    vh[0x820 + 22] = 3;
    PeImpLogicBuilder *builder = pe_imp_logic_begin(PE_IMP_RE2, 0, 0, 0);
    CHECK(builder);
    if (!builder) return;
    CHECK(!pe_imp_logic_add(builder, PE_IMP_LOGIC_RDT0, 1, rdt, sizeof rdt));
    PeImpRoomLogic *logic = pe_imp_logic_finish(builder);
    CHECK(logic);
    if (!logic) return;
    static PeReScdRun run;
    PeReFlags flags = {0};
    pe_re_scd_run(logic, &flags, NULL, &run);
    const int32_t on[3] = {500, 0, 500}, off[3] = {5000, 0, 500};
    CHECK(pe_re_scd_walk_sound(logic, &flags, NULL, &run, on, 0, 0, 0) == 1);
    CHECK(run.sound_count == 1 && run.sound_cues[0] == 7 && run.sound_bank[0] == PE_RE_SOUND_ROOM);
    CHECK(pe_re_scd_walk_sound(logic, &flags, NULL, &run, on, 0, 1, 0) == 1);
    CHECK(run.sound_count == 2 && run.sound_cues[1] == 3 && run.sound_bank[1] == PE_RE_SOUND_ROOM);
    CHECK(!pe_re_scd_walk_sound(logic, &flags, NULL, &run, off, 0, 0, 0) && run.sound_count == 2);   /* 0x1D: no entry */
    free(logic);
    printf("ok: footsteps play the room's own sound for the floor\n");
}

/* The field's texture table cleared under its users (a fight, a new room): each reference reads as gone,
 * also once its slot is someone else's, and letting go of a stale one leaves the new owner alone. */
static void test_texture_slots(void) {
    static PeReTexSlots t;
    const PeReTexRef none = {0, 0};
    CHECK(pe_re_tex_slot(&t, none) == -1);
    const PeReTexRef prop = pe_re_tex_take(&t, 2), foe = pe_re_tex_take(&t, 2);
    CHECK(pe_re_tex_slot(&t, prop) == 0 && pe_re_tex_slot(&t, foe) == 1);
    CHECK(!pe_re_tex_take(&t, 2).serial);                  /* full */
    const uint32_t failure = pe_re_tex_failure(&t);
    CHECK(pe_re_tex_failed(&t, failure) && !pe_re_tex_failed(&t, 0));
    pe_re_tex_clear(&t);                                   /* the crash in 1-1A: prop drawn after this */
    CHECK(pe_re_tex_slot(&t, prop) == -1 && pe_re_tex_slot(&t, foe) == -1);
    CHECK(!pe_re_tex_failed(&t, failure) && !pe_re_tex_failed(&t, 0));   /* there's room: asks again */
    const PeReTexRef next = pe_re_tex_take(&t, 2);
    CHECK(pe_re_tex_slot(&t, next) == 0 && pe_re_tex_slot(&t, prop) == -1);
    pe_re_tex_drop(&t, prop);
    CHECK(pe_re_tex_slot(&t, next) == 0);
    pe_re_tex_drop(&t, next);
    CHECK(pe_re_tex_slot(&t, next) == -1);
    printf("ok: texture references go stale, never dangle\n");
}

static void test_asset_ids(void) {
    CHECK(pe_imp_asset_id_ok(PE_IMP_EXE_TABLES_ID));
    CHECK(!pe_imp_asset_id_ok("exetables") && !pe_imp_asset_id_ok("Sound/core00") && !pe_imp_asset_id_ok("a/"));
    printf("ok: the executable tables' ID is one the importer takes\n");
}

static void test_map_screen(void) {
    PeReSession s;
    memset(&s, 0, sizeof s);
    s.game = pe_re_game_named("re2");                     /* its area names */
    s.stage = 0;
    s.room = 0x03;

    /* Mark rooms 1-00, 1-03 (current), 1-0A, and 2-01 visited in Map_flg. */
    pe_re_flag_set(&s.progress.flags, PE_RE_FG_MAP, (unsigned)pe_re_map_bit(0, 0x00), 1);
    pe_re_flag_set(&s.progress.flags, PE_RE_FG_MAP, (unsigned)pe_re_map_bit(0, 0x03), 1);
    pe_re_flag_set(&s.progress.flags, PE_RE_FG_MAP, (unsigned)pe_re_map_bit(0, 0x0A), 1);
    pe_re_flag_set(&s.progress.flags, PE_RE_FG_MAP, (unsigned)pe_re_map_bit(1, 0x01), 1);

    CHECK(pe_re_session_stage_visited_count(&s, 0) == 3);
    CHECK(pe_re_session_stage_visited_count(&s, 1) == 1);
    CHECK(pe_re_session_stage_visited_count(&s, 2) == 0);

    uint8_t rooms[8] = {0};
    CHECK(pe_re_session_stage_rooms(&s, 0, rooms, 8) == 3);
    CHECK(rooms[0] == 0x00 && rooms[1] == 0x03 && rooms[2] == 0x0A);

    /* Attach a room logic with two live doors: 1-00 (visited) and 1-05 (new). */
    PeImpLogicBuilder *b = pe_imp_logic_begin(PE_IMP_RE2, 0, 0, 0x03);
    PeImpDoor doors[2] = {
        {.stage = 0, .room = 0x00, .zone = {.id = 1, .sce = 1}},
        {.stage = 0, .room = 0x05, .zone = {.id = 2, .sce = 1}},
    };
    pe_imp_logic_add_door(b, doors, 2);
    s.logic = pe_imp_logic_finish(b);
    CHECK(s.logic != NULL);

    char text[256] = "";
    CHECK(pe_re_session_format_map(&s, 0, text, sizeof text) > 0);
    CHECK(strstr(text, "Stage 1 (Streets & R.P.D. 1F):") != NULL);
    CHECK(strstr(text, "1-00, 1-03*, 1-0A") != NULL);
    CHECK(strstr(text, "1-00(visited)") != NULL);
    CHECK(strstr(text, "1-05(new)") != NULL);

    char empty[128] = "";
    CHECK(pe_re_session_format_map(&s, 2, empty, sizeof empty) > 0);
    CHECK(strstr(empty, "no rooms visited yet.") != NULL);

    free(s.logic);
}

/* PAD.C's vibration queues: Vib_set0 (the small motor, after its delay), Vib_set1 (the large one at a
 * power), Vib_fade_set (the large one ramping); each tick the strongest request runs its motor. */
static void test_vibration(void) {
    const uint8_t code[] = {
        0x8a, 0, 2, 0, 1, 0,                                             /* small: 2 frames after 1 */
        0x8b, 200, 3, 0, 0, 0,                                           /* large 200 for 3 frames */
        0x8c, 0, 0, 128, 4, 0, 0, 0,                                     /* large 0 to 128 over 4 */
        0x8a, 0, 0, 0, 0, 0,                                             /* no time: nothing */
    };
    PeImpRoomLogic *logic = script_room(code, sizeof code);
    CHECK(logic);
    if (!logic) return;
    static PeReScdRun run;
    PeReFlags flags = {0};
    pe_re_scd_run(logic, &flags, NULL, &run);
    CHECK(run.skipped == 0);
    const int want[5][2] = { {0, 200}, {1, 200}, {1, 200}, {0, 128}, {0, 0} };
    for (int i = 0; i < 5; i++) {
        int small = -1, large = -1;
        pe_re_scd_tick(logic, &flags, NULL, &run);
        const int on = pe_re_scd_rumble(&run, &small, &large);
        if (want[i][0] || want[i][1]) CHECK(on && small == want[i][0] && large == want[i][1]);
        else CHECK(!on);
    }
    free(logic);
}

static int s_first_visit;
static int first_visit(void *ctx) { (void)ctx; return s_first_visit; }

/* Item_aot_set2 / Sce_em_set2 (Extreme Battle): set as their plain forms, but on a first visit each
 * rolls: at rate 100 ExData's bit (it stays), at rate 0 the main group's (gone: no spawn). */
static void test_extreme_placements(void) {
    uint8_t code[4 * 24];
    memset(code, 0, sizeof code);
    for (int i = 0; i < 2; i++) {                          /* items: zone 5 + i, flag 40 + i, rate 100 / 0 */
        uint8_t *p = code + 24 * i;
        p[0] = 0x8d, p[1] = (uint8_t)(5 + i), p[0x12] = (uint8_t)(40 + i), p[0x14] = 0xff, p[0x16] = i ? 0 : 100;
    }
    for (int i = 0; i < 2; i++) {                          /* enemies 0 and 1, flags 20 + i, rate 100 / 0 */
        uint8_t *p = code + 48 + 24 * i;
        p[0] = 0x8e, p[2] = (uint8_t)i, p[3] = 0x10, p[9] = (uint8_t)(20 + i), p[22] = i ? 0 : 100;
    }
    PeImpRoomLogic *logic = script_room(code, sizeof code);
    CHECK(logic);
    if (!logic) return;
    static PeReScdRun run;
    PeReFlags flags = {0};
    PeReScdHost host = {0};
    host.first_visit = first_visit;
    s_first_visit = 1;
    pe_re_scd_run(logic, &flags, &host, &run);
    CHECK(run.skipped == 0 && run.slot[5] && run.slot[6]);
    CHECK(pe_re_flag(&flags, PE_RE_FG_EX0, 40) && !pe_re_flag(&flags, PE_RE_FG_ITEM, 40));
    CHECK(pe_re_flag(&flags, PE_RE_FG_ITEM, 41) && !pe_re_flag(&flags, PE_RE_FG_EX0, 41));
    CHECK(pe_re_flag(&flags, PE_RE_FG_EX0 + 2, 20) && run.works[2][0] == 1);
    CHECK(pe_re_flag(&flags, PE_RE_FG_ENEMY, 21) && run.works[3][0] == 0);
    PeReFlags later = {0};                                  /* not a first visit: no roll, all there */
    s_first_visit = 0;
    pe_re_scd_run(logic, &later, &host, &run);
    CHECK(!pe_re_flag(&later, PE_RE_FG_ITEM, 41) && run.works[2][0] == 1 && run.works[3][0] == 1);
    free(logic);
}

/* Session Map_flg tracking (PE_RE_FG_MAP, bit (stage << 5) | room) and Extreme Battle first_visit. */
static void test_map_flg_and_first_visit(void) {
    CHECK(pe_re_map_bit(0, 0) == 0);
    CHECK(pe_re_map_bit(1, 3) == 0x23);
    CHECK(pe_re_map_bit(7, 31) == 255);
    CHECK(pe_re_map_bit(8, 0) == -1 && pe_re_map_bit(0, 32) == -1);

    /* Room 1-00: checks Map_flg bit 0 (0 -> sets Common bit 0x70; 1 -> sets Common bit 0x71),
     * plus Extreme Battle Item_aot_set2 (flag 50, rate 0 -> rolled away on first visit) and
     * Sce_em_set2 (slot 0, flag 30, rate 100 -> kept on first visit in ExData2). */
    uint8_t code100[2 * 14 + 2 * 24];
    memset(code100, 0, sizeof code100);
    uint8_t *p = code100;
    /* if (!Ck(FG_MAP, 0, 1)) Set(Common, 0x70, 1) */
    *p++ = 0x06; *p++ = 0; *p++ = 10; *p++ = 0;  /* IF block len 10 */
    *p++ = 0x21; *p++ = PE_RE_FG_MAP; *p++ = 0; *p++ = 0;  /* Ck(FG_MAP, 0) == 0 */
    *p++ = 0x22; *p++ = 4; *p++ = 0x70; *p++ = 1;          /* Set(Common, 0x70, 1) */
    *p++ = 0x08; *p++ = 0;                                 /* ENDIF */
    /* if (Ck(FG_MAP, 0, 1)) Set(Common, 0x71, 1) */
    *p++ = 0x06; *p++ = 0; *p++ = 10; *p++ = 0;
    *p++ = 0x21; *p++ = PE_RE_FG_MAP; *p++ = 0; *p++ = 1;  /* Ck(FG_MAP, 0) == 1 */
    *p++ = 0x22; *p++ = 4; *p++ = 0x71; *p++ = 1;          /* Set(Common, 0x71, 1) */
    *p++ = 0x08; *p++ = 0;
    /* Item_aot_set2 (24 bytes): zone 7, flag 50, rate 0 */
    p[0] = 0x8d; p[1] = 7; p[0x12] = 50; p[0x14] = 0xff; p[0x16] = 0;
    p += 24;
    /* Sce_em_set2 (24 bytes): slot 0, id 0x10, flag 30, rate 100 */
    p[0] = 0x8e; p[2] = 0; p[3] = 0x10; p[9] = 30; p[22] = 100;
    p += 24;
    const size_t len100 = (size_t)(p - code100);

    /* Room 2-03: Item_aot_set2 (zone 8, flag 51, rate 0) */
    uint8_t code203[24];
    memset(code203, 0, sizeof code203);
    code203[0] = 0x8d; code203[1] = 8; code203[0x12] = 51; code203[0x14] = 0xff; code203[0x16] = 0;

    const char *store = "pe-re-map-flg-test";
    char sha[65], f0[180], f1[180], cat_path[180];
    memset(sha, 'c', 64);
    sha[64] = 0;
    snprintf(f0, sizeof f0, "%s/re2/%s/0", store, sha);
    snprintf(f1, sizeof f1, "%s/re2/%s/1", store, sha);
    CHECK(!pe_imp_mkdirs(f0) && !pe_imp_mkdirs(f1));
    PeImpRoomLogic *l0 = script_room(code100, len100);
    PeImpRoomLogic *l1 = script_room(code203, sizeof code203);
    CHECK(l0 && l1);
    if (!l0 || !l1) { free(l0); free(l1); return; }
    CHECK(!pe_imp_logic_save(l0, f0, NULL, 0) && !pe_imp_logic_save(l1, f1, NULL, 0));
    free(l0); free(l1);
    snprintf(cat_path, sizeof cat_path, "%s/re2/catalog.json", store);
    FILE *cat = fopen(cat_path, "wb");
    CHECK(cat);
    if (!cat) return;
    fprintf(cat,
            "{\"re2:logic/100-0\":{\"type\":\"RoomLogic\",\"sources\":[{\"sha256\":\"%s\",\"item\":\"0\"}]},"
            "\"re2:logic/203-0\":{\"type\":\"RoomLogic\",\"sources\":[{\"sha256\":\"%s\",\"item\":\"1\"}]},"
            "\"re2:room/100\":{\"type\":\"ImageSet\"}}\n",
            sha, sha);
    CHECK(!fclose(cat));

    static PeReSession s, resumed;
    char why[128] = "";
    const PeReGame *g = pe_re_game_named("re2");
    CHECK(!pe_re_session_start(&s, store, g, 0, why, sizeof why));
    /* First visit to 1-00: init script saw Map_flg clear, rolled Extreme Battle placements, then Map_flg was set. */
    CHECK(pe_re_flag(&s.progress.flags, 4, 0x70) && !pe_re_flag(&s.progress.flags, 4, 0x71));
    CHECK(pe_re_flag(&s.progress.flags, PE_RE_FG_ITEM, 50) && pe_re_flag(&s.progress.flags, PE_RE_FG_EX0 + 2, 30));
    CHECK(pe_re_session_room_visited(&s, 0, 0) && !pe_re_session_room_visited(&s, 1, 3) &&
          !pe_re_session_room_visited(&s, 0, 5) && !pe_re_session_room_visited(&s, 8, 0));
    CHECK(!s.first_visit);

    /* Visit 2-03: Map_flg bit 0x23 set, item 51 rolled away on first visit. */
    CHECK(!pe_re_session_enter(&s, store, 1, 3, 0, 0, 0, 0, why, sizeof why));
    CHECK(pe_re_session_room_visited(&s, 0, 0) && pe_re_session_room_visited(&s, 1, 3));
    CHECK(pe_re_flag(&s.progress.flags, PE_RE_FG_ITEM, 51));

    /* Return to 1-00: Map_flg already set -> revisited branch runs, and clearing item 50 stays clear (no re-roll). */
    pe_re_flag_set(&s.progress.flags, PE_RE_FG_ITEM, 50, 0);
    CHECK(!pe_re_session_enter(&s, store, 0, 0, 0, 0, 0, 0, why, sizeof why));
    CHECK(pe_re_flag(&s.progress.flags, 4, 0x71));
    CHECK(!pe_re_flag(&s.progress.flags, PE_RE_FG_ITEM, 50));

    /* Save and resume round-trip preserves Map_flg and avoids re-rolling on resume. */
    uint8_t bytes[PE_RE_SAVE_SIZE];
    PeReSaved saved;
    pe_re_flag_set(&s.progress.flags, PE_RE_FG_ITEM, 51, 0);
    CHECK(!pe_re_session_enter(&s, store, 1, 3, 0, 0, 0, 0, why, sizeof why));
    CHECK(!pe_re_flag(&s.progress.flags, PE_RE_FG_ITEM, 51));
    pe_re_save_encode(&s, 1, bytes);
    CHECK(!pe_re_save_decode(bytes, &saved));
    CHECK(!pe_re_session_resume(&resumed, store, &saved, why, sizeof why));
    CHECK(pe_re_session_room_visited(&resumed, 0, 0) && pe_re_session_room_visited(&resumed, 1, 3));
    CHECK(!pe_re_flag(&resumed.progress.flags, PE_RE_FG_ITEM, 51));

    pe_re_session_end(&resumed);
    pe_re_session_end(&s);
}

static int s_poison, s_heals;
static int test_poisoned(void *ctx) { (void)ctx; return s_poison; }
static void test_cure(void *ctx) { (void)ctx; s_poison = 0; }
static void test_heal(void *ctx) { (void)ctx; s_heals++, s_poison = 0; }

/* Poison_ck asks the host; Poison_clr and Plc_heal tell it. */
static void test_player_condition(void) {
    const uint8_t code[] = {
        0x06, 0, 7, 0, 0x86, 0x22, 4, 0x60, 1, 0x08, 0,        /* poisoned: bit 0x60 */
        0x87,                                                  /* cured */
        0x06, 0, 7, 0, 0x86, 0x22, 4, 0x61, 1, 0x08, 0,        /* poisoned still: bit 0x61 */
        0x83,                                                  /* healed */
    };
    PeImpRoomLogic *logic = script_room(code, sizeof code);
    CHECK(logic);
    if (!logic) return;
    static PeReScdRun run;
    PeReFlags flags = {0};
    PeReScdHost host = {0};
    host.poisoned = test_poisoned, host.cure_poison = test_cure, host.heal = test_heal;
    s_poison = 1, s_heals = 0;
    pe_re_scd_run(logic, &flags, &host, &run);
    CHECK(run.skipped == 0 && pe_re_flag(&flags, 4, 0x60) && !pe_re_flag(&flags, 4, 0x61));
    CHECK(s_heals == 1 && run.heals == 1 && !s_poison);
    pe_re_scd_run(logic, &flags, NULL, &run);              /* no host: never poisoned, heal counted */
    CHECK(run.skipped == 0 && run.heals == 1);
    free(logic);
}

/* calc's shifts by 16-31, as the R3000 shifts (the count's low 5 bits): a value shifted out, or down
 * to its sign. */
static void test_calc_shifts(void) {
    static uint8_t rdt[300];
    memset(rdt, 0, sizeof rdt);
    rdt[8 + 17 * 4] = 100;
    int at = 104;
    const uint8_t setup[] = {
        0x24, 8, 0x34, 0x12,   0x26, 0, 9, 8, 16, 0,       /* work 8 = 0x1234 << 16 */
        0x24, 9, 0xfe, 0xff,   0x26, 0, 11, 9, 20, 0,      /* work 9 = -2 >> 20 (arithmetic) */
        0x24, 10, 0xfe, 0xff,  0x26, 0, 10, 10, 17, 0,     /* work 10 = 0xFFFE >> 17 (logical) */
        0x24, 11, 0xf0, 0x00,  0x26, 0, 9, 11, 36, 0       /* work 11 = 0xF0 << 36: by 4 */
    };
    memcpy(rdt + at, setup, sizeof setup), at += (int)sizeof setup;
    const uint8_t zero8[] = { 0x23, 0, 8, 0, 0, 0 }, minus9[] = { 0x23, 0, 9, 0, 0xff, 0xff };
    const uint8_t zero10[] = { 0x23, 0, 10, 0, 0, 0 }, by4[] = { 0x23, 0, 11, 0, 0x00, 0x0f };
    put_if(rdt, &at, zero8, 6, 0x60);
    put_if(rdt, &at, minus9, 6, 0x61);
    put_if(rdt, &at, zero10, 6, 0x62);
    put_if(rdt, &at, by4, 6, 0x63);
    rdt[at++] = 0x01, rdt[at++] = 0;
    rdt[100] = 4, rdt[102] = (uint8_t)(at - 100);
    rdt[at++] = 0x01, rdt[at++] = 0;
    PeImpLogicBuilder *builder = pe_imp_logic_begin(PE_IMP_RE2, 0, 0, 0);
    CHECK(builder);
    if (!builder) return;
    CHECK(!pe_imp_logic_add(builder, PE_IMP_LOGIC_RDT0, 1, rdt, (uint32_t)at));
    PeImpRoomLogic *logic = pe_imp_logic_finish(builder);
    CHECK(logic);
    if (!logic) return;
    static PeReScdRun run;
    PeReFlags flags = {0};
    pe_re_scd_run(logic, &flags, NULL, &run);
    CHECK(pe_re_flag(&flags, 4, 0x60));
    CHECK(pe_re_flag(&flags, 4, 0x61));
    CHECK(pe_re_flag(&flags, 4, 0x62));
    CHECK(pe_re_flag(&flags, 4, 0x63));
    free(logic);
}

/* SCE1.C Member_set, Member_copy, Member_cmp and Member_calc on the fields as ENEMY_WORK sizes them:
 * a byte field keeps the low byte, Member_calc on Routine_0 carries into Routine_1, an unsigned
 * field's 0x8000 isn't equal to the s16 -32768, MEMBER_SPD_X_BYTE is Spd_x's low byte, and an
 * operator past CMP_AND is false. Damage_cnt carries into Sce_free0, the next byte, and a Work_set
 * kind with no case keeps the work. */
static void test_member_fields(void) {
    static uint8_t rdt[340];
    memset(rdt, 0, sizeof rdt);
    rdt[8 + 17 * 4] = 100;
    int at = 104;
    const uint8_t setup[] = {
        0x2e, 2, 0,                                     /* the partner */
        0x34, 2, 0xff, 0x01,                            /* Routine_0 = 0x1FF: 0xFF */
        0x34, 3, 0x01, 0x00,                            /* Routine_1 = 1 */
        0x34, 7, 0x00, 0x80,                            /* Type = 0x8000 */
        0x34, 27, 0x34, 0x12,                           /* Spd_x's low byte = 0x34 */
        0x55, 0, 0x00, 0x02, 0x01, 0x00,                /* Routine_0 += 1: 0x01FF + 1, so 0 and Routine_1 2 */
        0x34, 43, 0xff, 0x00,                           /* Damage_cnt = 0xFF */
        0x34, 23, 0x10, 0x00,                           /* Sce_free0 = 0x10 */
        0x55, 0, 0x00, 43, 0x01, 0x00,                  /* Damage_cnt += 1: carries into Sce_free0's low byte */
        0x2e, 0, 0,                                     /* Work_set kind 0 has no case: the partner stays */
        0x34, 24, 0x05, 0x00,                           /* Sce_free1 = 5 */
        0x3d, 8, 7, 0x3d, 9, 3, 0x3d, 10, 27,           /* work 8, 9, 10 = Type, Routine_1, Spd_x's low byte */
    };
    memcpy(rdt + at, setup, sizeof setup), at += (int)sizeof setup;
    const uint8_t type_eq[] = { 0x3e, 0, 7, 0, 0x00, 0x80 }, type_and[] = { 0x3e, 0, 7, 6, 0x00, 0x80 };
    const uint8_t op7[] = { 0x3e, 0, 2, 7, 0, 0 }, ge[] = { 0x3e, 0, 2, 2, 0, 0 };
    put_if(rdt, &at, type_eq, 6, 0x60);
    put_if(rdt, &at, type_and, 6, 0x61);
    put_if(rdt, &at, op7, 6, 0x62);
    put_if(rdt, &at, ge, 6, 0x63);
    rdt[at++] = 0x01, rdt[at++] = 0;
    rdt[100] = 4, rdt[102] = (uint8_t)(at - 100);
    rdt[at++] = 0x01, rdt[at++] = 0;
    PeImpLogicBuilder *builder = pe_imp_logic_begin(PE_IMP_RE2, 0, 0, 0);
    CHECK(builder);
    if (!builder) return;
    CHECK(!pe_imp_logic_add(builder, PE_IMP_LOGIC_RDT0, 1, rdt, (uint32_t)at));
    PeImpRoomLogic *logic = pe_imp_logic_finish(builder);
    CHECK(logic);
    if (!logic) return;
    static PeReScdRun run;
    PeReFlags flags = {0};
    pe_re_scd_run(logic, &flags, NULL, &run);
    CHECK(run.works[1][PE_RE_MEMBER_ROUTINE0] == 0 && run.works[1][PE_RE_MEMBER_ROUTINE1] == 2);
    CHECK(run.works[1][PE_RE2_MEMBER_SPD_X] == 0x34);
    CHECK(run.works[1][PE_RE2_MEMBER_DAMAGE_CNT] == 0 && run.works[1][PE_RE2_MEMBER_SCE_FREE0] == 0x11);
    CHECK(run.works[1][PE_RE2_MEMBER_SCE_FREE1] == 5);
    CHECK(flags.work[8] == -32768 && flags.work[9] == 2 && flags.work[10] == 0x34);
    CHECK(!pe_re_flag(&flags, 4, 0x60));
    CHECK(pe_re_flag(&flags, 4, 0x61));
    CHECK(!pe_re_flag(&flags, 4, 0x62));
    CHECK(pe_re_flag(&flags, 4, 0x63));
    free(logic);
    printf("ok: member fields sized as ENEMY_WORK\n");
}

/* SCE1.C Aot_set, Aot_set_4p, Door_aot_set: G.Sce_aot[id] points at the record that ran last, and
 * running the same record again leaves an Aot_reset of it in place (RE2 rewrote the record itself). */
static void test_aot_sets(void) {
    static uint8_t rdt[320];
    memset(rdt, 0, sizeof rdt);
    rdt[8 + 17 * 4] = 100;
    int at = 106;                                          /* after a table of three procedures */
    rdt[at++] = 0x18, rdt[at++] = 1;                       /* Gosub 1: Aot_set zone 5 */
    const uint8_t aot_reset[] = { 0x46, 5, 2, 1, 0x11, 0x00, 0x22, 0x00, 0x33, 0x00 };
    memcpy(rdt + at, aot_reset, sizeof aot_reset), at += (int)sizeof aot_reset;
    rdt[at++] = 0x18, rdt[at++] = 1;                       /* the same Aot_set again */
    rdt[at++] = 0x18, rdt[at++] = 2;                       /* Gosub 2: Aot_set_4p zone 6, Door_aot_set zone 7 */
    rdt[at++] = 0x01, rdt[at++] = 0;
    const int proc1 = at;
    rdt[at] = 0x2c, rdt[at + 1] = 5, rdt[at + 2] = 1, at += 0x14;
    rdt[at++] = 0x01, rdt[at++] = 0;
    const int proc2 = at;
    rdt[at] = 0x67, rdt[at + 1] = 6, rdt[at + 2] = 1, at += 0x1C;
    const int door = at;
    rdt[at] = 0x3b, rdt[at + 1] = 7, rdt[at + 2] = 1, at += 0x20;
    rdt[at++] = 0x01, rdt[at++] = 0;
    rdt[100] = 6, rdt[102] = (uint8_t)(proc1 - 100), rdt[104] = (uint8_t)(proc2 - 100);
    PeImpLogicBuilder *builder = pe_imp_logic_begin(PE_IMP_RE2, 0, 0, 0);
    CHECK(builder);
    if (!builder) return;
    CHECK(!pe_imp_logic_add(builder, PE_IMP_LOGIC_RDT0, 1, rdt, (uint32_t)at));
    PeImpRoomLogic *logic = pe_imp_logic_finish(builder);
    CHECK(logic);
    if (!logic) return;
    static PeReScdRun run;
    PeReFlags flags = {0};
    pe_re_scd_run(logic, &flags, NULL, &run);
    CHECK(run.slot[5] == (uint32_t)proc1 && run.slot[6] == (uint32_t)proc2 && run.slot[7] == (uint32_t)door);
    CHECK(pe_re_scd_live(&run, (uint32_t)proc2) && pe_re_scd_live(&run, (uint32_t)door));
    uint8_t data[6] = {0};
    CHECK(pe_re_zone_kind(&run, 5, 9, data) == 2 && data[0] == 0x11 && data[2] == 0x22);
    free(logic);
    printf("ok: Aot_set, Aot_set_4p and Door_aot_set\n");
}

/* SCE1.C Aot_on calls the zone's handler inside the command (SCE_AT.C): a flag zone's flag is there for
 * the next command, an event zone's task starts at once (and runs in the same frame, being later in the
 * order); a message zone is left for the session after the frame's scripts. */
static void test_aot_on_now(void) {
    static uint8_t rdt[320];
    memset(rdt, 0, sizeof rdt);
    rdt[8 + 17 * 4] = 100;
    int at = 106;                                          /* after a table of three procedures */
    for (int z = 2; z <= 4; z++) {                         /* Aot_set: 2 a flag zone, 3 an event, 4 a message */
        uint8_t *r = rdt + at;
        r[0] = 0x2c, r[1] = (uint8_t)z, r[2] = z == 2 ? 6 : z == 3 ? 5 : 4, r[3] = 1;
        if (z == 2) r[14] = 4, r[16] = 0x40, r[18] = 1;     /* Common 0x40 on */
        if (z == 3) r[14] = 0xff, r[17] = 2;                /* the first free task, procedure 2 */
        at += 0x14;
    }
    const uint8_t code[] = {
        0x47, 2, 0x21, 4, 0x40, 1, 0x22, 4, 0x41, 1,       /* Aot_on 2; Ck Common 0x40 (waits); Set 0x41 */
        0x47, 3, 0x47, 4, 0x01, 0
    };
    memcpy(rdt + at, code, sizeof code), at += (int)sizeof code;
    const int proc1 = at;
    rdt[at++] = 0x01, rdt[at++] = 0;
    const int proc2 = at;
    rdt[at++] = 0x22, rdt[at++] = 4, rdt[at++] = 0x42, rdt[at++] = 1;
    rdt[at++] = 0x01, rdt[at++] = 0;
    rdt[100] = 6, rdt[102] = (uint8_t)(proc1 - 100), rdt[104] = (uint8_t)(proc2 - 100);
    PeImpLogicBuilder *builder = pe_imp_logic_begin(PE_IMP_RE2, 0, 0, 0);
    CHECK(builder);
    if (!builder) return;
    CHECK(!pe_imp_logic_add(builder, PE_IMP_LOGIC_RDT0, 1, rdt, (uint32_t)at));
    PeImpTrigger zones[3];                                 /* as the importer reads the three Aot_sets */
    memset(zones, 0, sizeof zones);
    for (int z = 0; z < 3; z++) {
        const uint8_t *r = rdt + 106 + 0x14 * z;
        zones[z].zone.id = r[1], zones[z].zone.sce = r[2], zones[z].zone.sat = r[3];
        memcpy(zones[z].data, r + 14, 6);
        zones[z].at = (uint32_t)(106 + 0x14 * z);
    }
    CHECK(!pe_imp_logic_add_trigger(builder, zones, 3));
    PeImpRoomLogic *logic = pe_imp_logic_finish(builder);
    CHECK(logic);
    if (!logic) return;
    static PeReScdRun run;
    PeReFlags flags = {0};
    pe_re_scd_run(logic, &flags, NULL, &run);
    CHECK(pe_re_flag(&flags, 4, 0x40) && pe_re_flag(&flags, 4, 0x41));   /* in the same frame */
    CHECK(pe_re_flag(&flags, 4, 0x42));                                   /* the event ran too */
    CHECK(run.naot_on == 1 && run.aot_on[0] == 4);                        /* the message: for the session */
    free(logic);
    printf("ok: Aot_on acts inside the command\n");
}

/* Aot_on on a door: SCE_AT.C Sce_Door raises Stop_flg's top byte in the command when the door opens
 * (unlocked, or its lock's Key_flg set), not when it's locked; the later commands see the game stopped.
 * The session takes the door after the frame, and the stops come back as they were. */
static void test_aot_on_door_stops(void) {
    for (int keyed = 0; keyed < 2; keyed++) {
        static uint8_t rdt[200];
        memset(rdt, 0, sizeof rdt);
        rdt[8 + 17 * 4] = 100;
        int at = 104;
        const uint8_t on8[] = {0x47, 8}, on7[] = {0x47, 7}, stopped[] = {0x21, 2, 0, 1};
        memcpy(rdt + at, on8, 2), at += 2;
        put_if(rdt, &at, stopped, 4, 0x50);
        memcpy(rdt + at, on7, 2), at += 2;
        put_if(rdt, &at, stopped, 4, 0x51);
        rdt[at++] = 0x01, rdt[at++] = 0;
        rdt[100] = 4, rdt[102] = (uint8_t)(at - 100);
        rdt[at++] = 0x01, rdt[at++] = 0;
        PeImpLogicBuilder *builder = pe_imp_logic_begin(PE_IMP_RE2, 0, 0, 0);
        CHECK(builder);
        if (!builder) return;
        CHECK(!pe_imp_logic_add(builder, PE_IMP_LOGIC_RDT0, 1, rdt, (uint32_t)at));
        PeImpDoor doors[2];
        memset(doors, 0, sizeof doors);
        doors[0].zone.id = 7, doors[0].zone.sce = 1, doors[0].zone.sat = 1;                   /* open */
        doors[1].zone.id = 8, doors[1].zone.sce = 1, doors[1].zone.sat = 1, doors[1].lock_id = 0x81;   /* lock 1 */
        doors[1].lock_type = 0x3B;
        CHECK(!pe_imp_logic_add_door(builder, doors, 2));
        PeImpRoomLogic *logic = pe_imp_logic_finish(builder);
        CHECK(logic);
        if (!logic) return;
        static PeReScdRun run;
        memset(&run, 0, sizeof run);
        PeReFlags flags = {0};
        pe_re_flag_set(&flags, PE_RE_FG_STOP, 3, 1);                   /* a stop already on stays */
        if (keyed) pe_re_flag_set(&flags, PE_RE_FG_KEY, 1, 1);
        pe_re_scd_run(logic, &flags, NULL, &run);
        CHECK(pe_re_flag(&flags, 4, 0x50) == keyed);                   /* the locked door: only with its key */
        CHECK(pe_re_flag(&flags, 4, 0x51));
        CHECK(run.naot_on == 2);                                       /* both doors: for the session */
        CHECK(pe_re_flag(&flags, PE_RE_FG_STOP, 0) && pe_re_flag(&flags, PE_RE_FG_STOP, 7));
        pe_re_scd_aot_stops_release(&flags, &run);
        CHECK(!pe_re_flag(&flags, PE_RE_FG_STOP, 0) && !pe_re_flag(&flags, PE_RE_FG_STOP, 7));
        CHECK(pe_re_flag(&flags, PE_RE_FG_STOP, 3));
        free(logic);
    }
    printf("ok: Aot_on on a door that opens stops the game in the command\n");
}

/* A door set off by a script and a message in the same frame (3-0A's way to 3-09, examined again as its question is answered): the door's stops
 * end with the frame and the message's own go on; its closing leaves only what was on before both. */
static void test_aot_on_door_then_message(void) {
    static uint8_t rdt[200];
    memset(rdt, 0, sizeof rdt);
    rdt[8 + 17 * 4] = 100;
    int at = 104;
    const uint8_t code[] = {0x47, 7, 0x2b, 0, 1, 0, 0x00, 0x20};    /* Aot_on 7; Message_on 1, stop bit 29 */
    memcpy(rdt + at, code, sizeof code), at += sizeof code;
    rdt[at++] = 0x01, rdt[at++] = 0;
    rdt[100] = 4, rdt[102] = (uint8_t)(at - 100);
    rdt[at++] = 0x01, rdt[at++] = 0;
    PeImpLogicBuilder *builder = pe_imp_logic_begin(PE_IMP_RE2, 0, 0, 0);
    CHECK(builder);
    if (!builder) return;
    CHECK(!pe_imp_logic_add(builder, PE_IMP_LOGIC_RDT0, 1, rdt, (uint32_t)at));
    PeImpDoor door;
    memset(&door, 0, sizeof door);
    door.zone.id = 7, door.zone.sce = 1, door.zone.sat = 1;
    CHECK(!pe_imp_logic_add_door(builder, &door, 1));
    PeImpRoomLogic *logic = pe_imp_logic_finish(builder);
    CHECK(logic);
    if (!logic) return;
    static PeReScdRun run;
    memset(&run, 0, sizeof run);
    PeReFlags flags = {0};
    pe_re_flag_set(&flags, PE_RE_FG_STOP, 3, 1);                       /* a stop already on stays */
    pe_re_scd_run(logic, &flags, NULL, &run);
    CHECK(run.looks.aot_stopped && run.stop_held && flags.bits[PE_RE_FG_STOP][0] == 0xFF);
    pe_re_scd_aot_stops_release(&flags, &run);
    CHECK(flags.bits[PE_RE_FG_STOP][0] == (1 << 3 | 1 << (31 - 29)));  /* the message is still up */
    pe_re_scd_message_closed(&flags, &run);
    CHECK(flags.bits[PE_RE_FG_STOP][0] == 1 << 3);
    free(logic);
    printf("ok: a message in the frame a script opens a door keeps none of the door's stops\n");
}

/* A room's script opens a door itself (5-03's way to 5-08): the tick says the room changed, as a door she opens does,
 * and what the next room's scripts set off waits for the next frame. The mod dropped it: the old picture stayed up
 * over the new room, and a battle there looked its camera up in the freed one. */
static void test_script_door_changes_room(void) {
    const char *store = "pe-re-script-door-test";
    static const uint8_t opens[] = {0x09, 0x0A, 1, 0, 0x47, 7, 0x47, 8};      /* a frame on: Aot_on 7, Aot_on 8 */
    static const uint8_t next[] = {0x47, 9};                                /* as it starts: Aot_on 9 */
    char sha[65], path[180];
    memset(sha, 'd', 64), sha[64] = 0;
    for (int r = 0; r < 2; r++) {
        static uint8_t rdt[200];
        const uint8_t *code = r ? next : opens;
        const size_t len = r ? sizeof next : sizeof opens;
        memset(rdt, 0, sizeof rdt);
        rdt[8 + 17 * 4] = 100;
        rdt[100] = 4, rdt[102] = (uint8_t)(4 + len + 2);
        memcpy(rdt + 104, code, len);
        rdt[104 + len] = 0x01, rdt[106 + len] = 0x01;
        PeImpLogicBuilder *builder = pe_imp_logic_begin(PE_IMP_RE2, 0, 0, 0);
        CHECK(builder);
        if (!builder) return;
        CHECK(!pe_imp_logic_add(builder, PE_IMP_LOGIC_RDT0, 1, rdt, (uint32_t)(108 + len)));
        PeImpDoor doors[2];
        memset(doors, 0, sizeof doors);
        for (int i = 0; i < 2; i++) {
            doors[i].zone.id = (uint8_t)(r ? 9 + i : 7 + i), doors[i].zone.sce = 1, doors[i].zone.sat = 1;
            doors[i].stage = r ? 0 : 1, doors[i].room = r ? 0 : 3, doors[i].camera = 2, doors[i].next_x = (int16_t)(500 + i);
        }
        CHECK(!pe_imp_logic_add_door(builder, doors, 2));
        PeImpRoomLogic *logic = pe_imp_logic_finish(builder);
        CHECK(logic);
        if (!logic) return;
        snprintf(path, sizeof path, "%s/re2/%s/%d", store, sha, r);
        CHECK(!pe_imp_mkdirs(path) && !pe_imp_logic_save(logic, path, NULL, 0));
        free(logic);
    }
    snprintf(path, sizeof path, "%s/re2/catalog.json", store);
    FILE *cat = fopen(path, "wb");
    CHECK(cat);
    if (!cat) return;
    fprintf(cat, "{\"re2:logic/100-0\":{\"type\":\"RoomLogic\",\"sources\":[{\"sha256\":\"%s\",\"item\":\"0\"}]},"
                 "\"re2:logic/203-0\":{\"type\":\"RoomLogic\",\"sources\":[{\"sha256\":\"%s\",\"item\":\"1\"}]},"
                 "\"re2:room/100\":{\"type\":\"ImageSet\"}}\n", sha, sha);
    CHECK(!fclose(cat));
    static PeReSession s;
    char why[128] = "";
    CHECK(!pe_re_session_start(&s, store, pe_re_game_named("re2"), 0, why, sizeof why));
    if (!s.game) return;
    PeReChange c = PE_RE_STAY;
    for (int f = 0; f < 4 && c == PE_RE_STAY; f++) c = pe_re_session_tick(&s);
    CHECK(c == PE_RE_ROOM && s.stage == 1 && s.room == 3);
    CHECK(s.doors_taken == 1 && s.door.camera == 2 && s.x == 500.0);           /* the first door, and it alone */
    CHECK(s.run.naot_on == 1 && s.run.aot_on[0] == 9);                         /* the next room's own: still to come */
    CHECK(pe_re_session_tick(&s) == PE_RE_ROOM && s.stage == 0 && s.room == 0 && s.doors_taken == 2);
    pe_re_session_end(&s);
    printf("ok: a door a script opens changes the room as one she opens\n");
}

/* SCE1.C Cut_replace swaps two cameras' numbers in the switch zones, then looks the camera's zones up
 * again (Cut_change) only if the ones it read are now named for the first camera. Swapping away the
 * camera it's on leaves it reading zones named for another, so none switch until the camera changes;
 * swapping back then names them for the first camera, and it changes to the second. */
static void test_cut_replace_timing(void) {
    const uint8_t code[] = { 0x02, 0x4b, 0, 6, 0x02, 0x4b, 0, 6 };
    PeImpRoomLogic *room = script_room(code, sizeof code);
    CHECK(room);
    if (!room) return;
    static PeReScdRun run;
    PeReFlags flags = {0};
    pe_re_scd_run(room, &flags, NULL, &run);               /* on camera 0 */
    CHECK(run.camera == 0 && !pe_re_scd_cut_stale(&run, 0));
    pe_re_scd_tick(room, &flags, NULL, &run);
    CHECK(run.camera == 0 && pe_re_scd_cut_stale(&run, 0) && run.cut_to[0] == 6);
    pe_re_scd_tick(room, &flags, NULL, &run);
    CHECK(run.camera == 6 && !pe_re_scd_cut_stale(&run, 6) && run.cut_to[0] == 0);
    flags = (PeReFlags){0};
    flags.work[PE_RE_WORK_CUT] = 6;                        /* on camera 6: its zones follow the swap */
    pe_re_scd_run(room, &flags, NULL, &run);
    pe_re_scd_tick(room, &flags, NULL, &run);
    CHECK(run.camera == 6 && !pe_re_scd_cut_stale(&run, 6) && run.cut_from[6] == 0);
    free(room);
    printf("ok: Cut_replace as RE2 times it\n");
}

/* An item zone's object model: a taken item's model is put away (Be_flg's top bit, kept as 0x8000)
 * with its action byte cleared; an untaken one takes the action byte, and bit 2 puts it away too. */
static void test_item_models(void) {
    uint8_t code[3 * 0x16 + 0x1E];
    memset(code, 0, sizeof code);
    for (int i = 0; i < 3; i++) {
        uint8_t *r = code + i * 0x16;
        r[0] = 0x4e, r[1] = (uint8_t)(i + 1), r[0x12] = (uint8_t)(0x20 + i), r[0x14] = (uint8_t)(3 + i);
        r[0x15] = i == 0 ? 5 : i == 1 ? 2 : 1;
    }
    uint8_t *q = code + 3 * 0x16;                          /* Item_aot_set_4p: object 6, taken */
    q[0] = 0x69, q[1] = 4, q[0x1A] = 0x30, q[0x1C] = 6, q[0x1D] = 1;
    PeImpRoomLogic *room = script_room(code, sizeof code);
    CHECK(room);
    if (!room) return;
    PeReFlags flags = {0};
    pe_re_flag_set(&flags, PE_RE_FG_ITEM, 0x20, 1);
    pe_re_flag_set(&flags, PE_RE_FG_ITEM, 0x30, 1);
    static PeReScdRun run;
    pe_re_scd_run(room, &flags, NULL, &run);
    CHECK(run.works[21][0] == (int16_t)0x8000 && run.looks.item_action[3] == 0);   /* taken */
    CHECK(run.works[22][0] == (int16_t)0x8000 && run.looks.item_action[4] == 2);   /* action bit 2 */
    CHECK(run.works[23][0] == 0 && run.looks.item_action[5] == 1);                  /* shown */
    CHECK(run.works[24][0] == (int16_t)0x8000 && run.looks.item_action[6] == 0);   /* 4p, taken */
    /* the zone is Nothing as the command found it: a flag changed later doesn't move it either way */
    CHECK(pe_re_scd_zone_nothing(&run, 1) && !pe_re_scd_zone_nothing(&run, 2) && !pe_re_scd_zone_nothing(&run, 3));
    CHECK(pe_re_scd_zone_nothing(&run, 4));
    PeReProgress progress = {0};
    PeImpPickup pk = {.item = 1, .flag = 0x22};
    pk.zone.id = 3;
    pe_re_flag_set(&progress.flags, PE_RE_FG_ITEM, 0x22, 1);   /* set after its Item_aot_set ran */
    CHECK(!pe_re_pickup_gone(room, &run, &progress, &pk));
    pk.zone.id = 1, pk.flag = 0x20;                        /* cleared after: still Nothing */
    CHECK(pe_re_pickup_gone(room, &run, &progress, &pk));
    /* Picking up item zone 3 (model 5) immediately hides its room object model and retires the zone. */
    run.works[23][0] = 1;
    pe_re_scd_take_item(&run, 3, 5);
    CHECK(run.works[23][0] == (int16_t)0x8000 && run.looks.item_action[5] == 0);
    CHECK(pe_re_scd_zone_nothing(&run, 3));
    free(room);
    printf("ok: item zones put their models away as the game does\n");
}

/* SCE1.C Obj_model_set: Sup_flg (byte 7) puts the object on a parent, as Super_set does a work; an
 * object whose entry in the room's object model table (RDT section 10) has no mesh stays off. An object
 * on an object rides that one's world matrix, so on whatever it rides too. */
static void test_obj_model_parent(void) {
    static uint8_t rdt[700];
    memset(rdt, 0, sizeof rdt);
    const uint8_t code[] = {
        0x2e, 1, 0, 0x32, 0, 0xe8, 0x03, 0, 0, 0, 0,                   /* the player at x 1000 */
        0x2d, 0, 5, 0, 0, 0, 0, 0x40, 0, 0, 0, 0, 0, 0, 100, 0, 0, 0, 0, 0, 0, 0, 0, 0,
        0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,                            /* object 0 on the player, 100 along x */
        0x2d, 1, 6, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
        0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,                            /* object 1: no mesh in the room */
        0x2d, 2, 7, 0, 0, 0, 0, 0xc0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 50, 0, 0, 0, 0, 0,
        0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0                             /* object 2 (past the table) on object 0 */
    };
    rdt[2] = 2;                                                        /* nOmodel */
    rdt[8 + 17 * 4] = 100;
    rdt[8 + 10 * 4] = 0x80, rdt[8 + 10 * 4 + 1] = 2;                   /* object models at 640 */
    rdt[640 + 4] = 0x34, rdt[640 + 5] = 0x12;                          /* entry 0: a TMD; entry 1: none */
    const size_t n = sizeof code, end = 4 + n + 2;
    const uint8_t head[] = { 4, 0, (uint8_t)end, 0 };
    memcpy(rdt + 100, head, 4);
    memcpy(rdt + 104, code, n);
    rdt[104 + n] = 0x01;
    rdt[100 + end] = 0x01;
    CHECK(100 + end + 1 <= 640);
    PeImpLogicBuilder *builder = pe_imp_logic_begin(PE_IMP_RE2, 0, 0, 0);
    CHECK(builder && !pe_imp_logic_add(builder, PE_IMP_LOGIC_RDT0, 1, rdt, sizeof rdt));
    PeImpRoomLogic *room = builder ? pe_imp_logic_finish(builder) : NULL;
    CHECK(room);
    if (!room) return;
    PeReFlags flags = {0};
    static PeReScdRun run;
    memset(&run, 0, sizeof run);
    pe_re_scd_run(room, &flags, NULL, &run);
    int x, y, z, dir;
    CHECK(run.works[18][0] == 1 && run.looks.super[18] == 0x140);
    CHECK(pe_re_scd_world(&run, 18, &x, &y, &z, &dir) && x == 1100 && z == 0);
    CHECK(run.works[19][0] == 0 && run.looks.super[19] == 0);          /* no mesh: off */
    CHECK(run.works[20][0] == 1 && run.looks.super[20] == 0x1c0);
    CHECK(pe_re_scd_world(&run, 20, &x, &y, &z, &dir) && x == 1100 && z == 50);   /* object 0's Workm: on the player */
    free(room);
    printf("ok: object models ride their parents and need a mesh\n");
}

/* A stand-in renderer: part 3 of the player's body is turned +90 degrees about X, at (1000, 500, 0). */
static int calls_part_matrix;
static int stub_part_matrix(void *ctx, unsigned work, unsigned part, int16_t m[3][3], int32_t t[3]) {
    (void)ctx;
    calls_part_matrix++;
    if (work != 0 || part != 3) return 0;
    static const int16_t rx90[3][3] = {{4096, 0, 0}, {0, 0, -4096}, {0, 4096, 0}};
    memcpy(m, rx90, sizeof rx90);
    t[0] = 1000, t[1] = 500, t[2] = 0;
    return 1;
}

/* A host that knows only where the player's part 3 is (2): the body's own turn stands in. */
static int stub_part_place(void *ctx, unsigned work, unsigned part, int16_t m[3][3], int32_t t[3]) {
    (void)ctx, (void)m;
    if (work != 0 || part != 3) return 0;
    t[0] = 1000, t[1] = 500, t[2] = 0;
    return 2;
}

/* Super_set and Super_on with a body part (Sup_no bit 7): the part's place and turn from the host, and
 * the whole body when the host can't say. */
static void test_super_parts(void) {
    const uint8_t code[] = {
        0x2e, 1, 0, 0x32, 0, 0xe8, 0x03, 0, 0, 0, 0,                   /* the player at x 1000 */
        0x2e, 3, 0,                                                    /* enemy 0 on the player's part 3, 100 up */
        0x48, 0, 0x40, 0x83, 0, 0, 100, 0, 0, 0, 0, 0, 0, 0, 0, 0,
        0x2e, 3, 1,                                                    /* enemy 1 put 100 along x of part 3 */
        0x72, 0, 0x40, 0x83, 100, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
        0x2e, 3, 2,                                                    /* enemy 2 on part 5, which the host can't place */
        0x48, 0, 0x40, 0x85, 0, 0, 100, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    };
    PeImpRoomLogic *room = script_room(code, sizeof code);
    CHECK(room);
    if (!room) return;
    PeReFlags flags = {0};
    static PeReScdRun run;
    memset(&run, 0, sizeof run);
    const PeReScdHost host = {.part_matrix = stub_part_matrix};
    pe_re_scd_run(room, &flags, &host, &run);
    int x, y, z, rx, ry, rz;
    CHECK(run.looks.super[2] == 0x140 && run.looks.super_part[2] == 0x83 && run.part_frame[2].known);
    CHECK(pe_re_scd_world_rot(&run, 2, &x, &y, &z, &rx, &ry, &rz) && x == 1000 && y == 500 && z == 100 && rx == 0x400);
    CHECK(run.works[3][PE_RE_MEMBER_POS_X] == 1100 && run.works[3][PE_RE_MEMBER_POS_Y] == 500 &&
          run.works[3][PE_RE_MEMBER_POS_Z] == 0);
    CHECK(run.looks.super_part[4] == 0x85 && !run.part_frame[4].known);
    CHECK(pe_re_scd_world(&run, 4, &x, &y, &z, NULL) && x == 1000 && y == 100 && z == 0);   /* the whole body */
    calls_part_matrix = 0;
    pe_re_scd_tick(room, &flags, &host, &run);                         /* asked again each frame */
    CHECK(calls_part_matrix >= 2);
    static PeReScdRun bare;                                            /* no host: the whole body */
    memset(&bare, 0, sizeof bare);
    pe_re_scd_run(room, &flags, NULL, &bare);
    CHECK(pe_re_scd_world(&bare, 2, &x, &y, &z, NULL) && x == 1000 && y == 100 && z == 0);
    CHECK(bare.works[3][PE_RE_MEMBER_POS_X] == 1100 && bare.works[3][PE_RE_MEMBER_POS_Y] == 0);
    static PeReScdRun placed;                                          /* the place alone */
    memset(&placed, 0, sizeof placed);
    const PeReScdHost place_only = {.part_matrix = stub_part_place};
    pe_re_scd_run(room, &flags, &place_only, &placed);
    CHECK(pe_re_scd_world_rot(&placed, 2, &x, &y, &z, &rx, &ry, &rz) && x == 1000 && y == 600 && z == 0 && rx == 0);
    free(room);
    printf("ok: works ride body parts where the host can place them\n");
}

/* SCE1.C Obj_model_set: a second call takes a placed object off, OM_DISABLED_2 in the attribute
 * leaves OM_ENABLED clear, and the record's id, floor, type, offset and box go to the fields. */
static void test_obj_model_set(void) {
    uint8_t code[3 * 0x26];
    memset(code, 0, sizeof code);
    for (int i = 0; i < 3; i++) {
        uint8_t *r = code + i * 0x26;
        r[0] = 0x2d, r[1] = i == 2 ? 1 : 0, r[2] = 7, r[6] = 1, r[8] = 0x34, r[9] = 0x12, r[10] = 0x10;
        r[14] = 100, r[32] = 50, r[36] = 60;
        if (i == 2) r[12] = 0x20;                           /* object 1: OM_DISABLED_2 */
    }
    PeImpRoomLogic *room = script_room(code, sizeof code);
    CHECK(room);
    if (!room) return;
    PeReFlags flags = {0};
    static PeReScdRun run;
    pe_re_scd_run(room, &flags, NULL, &run);
    const int16_t *a = run.works[18], *b = run.works[19];
    CHECK(a[0] == 0 && a[PE_RE_MEMBER_POS_X] == 100);       /* set twice: off */
    CHECK(b[0] == 0x10 && b[PE_RE_MEMBER_ID] == 7 && b[PE_RE_MEMBER_NFLOOR] == 1 && b[PE_RE_MEMBER_TYPE] == 0x1234);
    CHECK(b[PE_RE2_MEMBER_ATTRIBUTE] == 0x20 && b[PE_RE2_MEMBER_AT_W] == 50 && b[PE_RE2_MEMBER_AT_D] == 60);
    free(room);
    printf("ok: Obj_model_set as SCE1.C\n");
}

/* Scene objects (pe_re_objects.c): RE2's rules pick the placed models, raise Id 2 by 900, take the look
 * from the attribute, name the model, skip an object taken away, and draw a water surface's quads cell
 * by cell; a game with no rules sends nothing. */
static void test_scene_objects(void) {
    int32_t m[3][3];
    pe_re_objects_rotation(0, 1024, 0, m);                  /* a quarter turn about y */
    CHECK(m[0][0] == 0 && m[0][2] == 4096 && m[1][1] == 4096 && m[2][0] == -4096 && m[2][2] == 0);
    pe_re_objects_rotation(0, 0, 0, m);
    CHECK(m[0][0] == 4096 && m[1][1] == 4096 && m[2][2] == 4096 && m[0][1] == 0);

    /* a 2 x 1 surface of quads on 1800 cells, and a triangle that isn't one */
    static PeImpFace quads[2], tris[1];
    memset(quads, 0, sizeof quads), memset(tris, 0, sizeof tris);
    for (int q = 0; q < 2; q++)
        for (int k = 0; k < 4; k++) {
            quads[q].v[k][0] = (int16_t)(q * 1800 + (k & 1) * 1800);
            quads[q].v[k][2] = (int16_t)((k >> 1) * 1800);
        }
    PeImpPart part;
    memset(&part, 0, sizeof part);
    part.quad = quads, part.quads = 2, part.tri = tris, part.tris = 1;
    PeImpModel model;
    memset(&model, 0, sizeof model);
    model.part = &part, model.parts = 1;
    static PeReSurfaceCells cells;
    memset(&cells, 0, sizeof cells);
    CHECK(pe_re_surface_cells(&model, 1800, &cells) == 0);
    CHECK(cells.faces == 3 && cells.cols == 2 && cells.rows == 1);
    CHECK(cells.col[0] == -1 && !cells.quad[0]);           /* the triangle comes first */
    CHECK(pe_re_surface_face(&cells, 0, 0) == 1 && pe_re_surface_face(&cells, 1, 0) == 2);
    CHECK(pe_re_surface_face(&cells, 0, 1) == -1);

    /* objects 0 (Id 2, see-through and unlit), 1 (water), 2 (plain), then 2 taken away */
    uint8_t code[3 * 0x26];
    memset(code, 0, sizeof code);
    for (int i = 0; i < 3; i++) {
        uint8_t *r = code + i * 0x26;
        r[0] = 0x2d, r[1] = (uint8_t)i, r[2] = (uint8_t)(i == 0 ? 2 : i == 1 ? 1 : 7), r[6] = 1;
        r[14] = 100, r[32] = 50, r[36] = 60;
        if (i == 0) r[12] = 0x12;
    }
    PeImpRoomLogic *room = script_room(code, sizeof code);
    CHECK(room);
    if (!room) return;
    static PeReSession s;
    memset(&s, 0, sizeof s);
    s.game = pe_re_game_named("re2");
    s.store = "";
    s.stage = 0, s.room = 0x0b;
    PeReFlags flags = {0};
    pe_re_scd_run(room, &flags, NULL, &s.run);
    CHECK(s.run.works[18][0] & 1);
    s.run.works[20][0] = 0;                                 /* object 2 taken away */
    pe_re_objects_reset();
    snprintf(cells.asset, sizeof cells.asset, "re2:object/10b-1");
    pe_re_objects_surface_keep(&cells);
    static PeReObjectFrame f;
    CHECK(s.game && pe_re_objects_build(&s, &f) == 1);
    CHECK(f.count == 2 && f.pieces == 0);
    const PeReSceneObject *a = &f.object[0], *w = &f.object[1];
    CHECK(a->key == 0 && !strcmp(a->asset, "re2:object/10b-0"));
    CHECK(a->pos[0] == 100 && a->pos[1] == -900 && a->light_at[1] == -900);
    CHECK(a->flags == (PE_RE_SOBJ_BLEND | PE_RE_SOBJ_UNLIT) && a->rgb[0] == 128);
    CHECK(w->key == 1 && w->flags == (PE_RE_SOBJ_SURFACE | PE_RE_SOBJ_UNLIT));
    CHECK(pe_re_scene_face_hidden(w, 0) && !pe_re_scene_face_hidden(w, 1) && !pe_re_scene_face_hidden(w, 2));

    /* a colour change: block 3 of 4, from the first quad's row; a texture change: block 5, one on and
     * one down; one from VRAM's corner isn't passed on */
    PeReModelRows rows = {.asset = "re2:object/10b-0", .first_tri = 0, .first_quad = 1};
    pe_re_objects_model_rows_keep(&rows);
    s.run.looks.color_cycle[18] = (PeReColorCycle){.set = 1, .ctr = 0x80, .num = 3, .wait = 1, .frame = 3};
    CHECK(pe_re_objects_build(&s, &f) == 1 && f.count == 2);
    CHECK((a->flags & PE_RE_SOBJ_SWAP_COLOURS) && a->swap_row == 1 && a->swap_block == 3 && a->swap_blocks == 4);
    CHECK(!(a->flags & PE_RE_SOBJ_SWAP_TEXELS));
    s.run.looks.color_cycle[18] = (PeReColorCycle){.set = 1, .ctr = 0x41, .num = 8, .wait = 2, .frame = 5};
    CHECK(pe_re_objects_build(&s, &f) == 1);
    CHECK((a->flags & PE_RE_SOBJ_SWAP_TEXELS) && !(a->flags & PE_RE_SOBJ_SWAP_COLOURS));
    CHECK(a->tex_w == 64 && a->tex_h == 64 && a->tex_du == 64 && a->tex_dv == 64);
    s.run.looks.color_cycle[18] = (PeReColorCycle){.set = 1, .ctr = 0x40, .num = 2, .wait = 1, .frame = 2};
    CHECK(pe_re_objects_build(&s, &f) == 1 && !(a->flags & (PE_RE_SOBJ_SWAP_TEXELS | PE_RE_SOBJ_SWAP_COLOURS)));

    /* the palette starts 2 blocks along its row: block 3 is the row's 2nd, the cycle's 4 blocks its first
     * 2; block 1 is left of the palette, so that frame keeps the model's own colours */
    rows.first_quad_x = 2;
    pe_re_objects_model_rows_keep(&rows);
    s.run.looks.color_cycle[18] = (PeReColorCycle){.set = 1, .ctr = 0x80, .num = 3, .wait = 1, .frame = 3};
    CHECK(pe_re_objects_build(&s, &f) == 1);
    CHECK((a->flags & PE_RE_SOBJ_SWAP_COLOURS) && a->swap_row == 1 && a->swap_block == 1 && a->swap_blocks == 2);
    s.run.looks.color_cycle[18].frame = 1;
    CHECK(pe_re_objects_build(&s, &f) == 1 && !(a->flags & PE_RE_SOBJ_SWAP_COLOURS));

    /* a texture change shows on every model in its run of one picture: object 1's on object 0; then
     * object 2's (taken away, so not drawn) on object 1 once 1 and 2 share the picture instead */
    memset(&s.run.looks.color_cycle[18], 0, sizeof s.run.looks.color_cycle[18]);
    pe_re_objects_picture_keep("re2:object/10b-0", 5);
    pe_re_objects_picture_keep("re2:object/10b-1", 5);
    pe_re_objects_picture_keep("re2:object/10b-2", 6);
    s.run.looks.color_cycle[19] = (PeReColorCycle){.set = 1, .ctr = 0x41, .num = 8, .wait = 2, .frame = 6};
    CHECK(pe_re_objects_build(&s, &f) == 1 && f.count == 2);
    CHECK((a->flags & PE_RE_SOBJ_SWAP_TEXELS) && a->tex_du == 64 && a->tex_dv == 128);
    CHECK((w->flags & PE_RE_SOBJ_SWAP_TEXELS) && w->tex_du == 64 && w->tex_dv == 128);
    memset(&s.run.looks.color_cycle[19], 0, sizeof s.run.looks.color_cycle[19]);
    pe_re_objects_picture_keep("re2:object/10b-1", 6);
    s.run.looks.color_cycle[20] = (PeReColorCycle){.set = 1, .ctr = 0x41, .num = 8, .wait = 2, .frame = 1};
    CHECK(pe_re_objects_build(&s, &f) == 1 && f.count == 2);
    CHECK(!(a->flags & PE_RE_SOBJ_SWAP_TEXELS));
    CHECK((w->flags & PE_RE_SOBJ_SWAP_TEXELS) && w->tex_du == 0 && w->tex_dv == 64);
    memset(&s.run.looks.color_cycle[20], 0, sizeof s.run.looks.color_cycle[20]);

    s.game = pe_re_game_named("re1");
    CHECK(!pe_re_object_rules("re1") && pe_re_object_rules("re2") == &pe_re_objects_re2_rules);
    CHECK(pe_re_objects_build(&s, &f) == 0 && f.count == 0);
    pe_re_objects_reset();
    free(room);
    printf("ok: scene objects by RE2's rules\n");
}

/* RE2's own scheduler and command functions (pe_re_sce.c): a for loop, a gosub, if/else both ways, a
 * while left by break, a switch, Work_copy writing into the next command, and Sleep across a frame. */
static void test_re2_own_functions(void) {
    static const uint8_t proc0[] = {
        0x24, 0x40, 0, 0,                                          /* v40 = 0 */
        0x0D, 0, 8, 0, 3, 0, 0x26, 0, 0, 0x40, 1, 0, 0x0E, 0,      /* for 3: v40 += 1 */
        0x18, 2,                                                   /* gosub 2: v41 += 5 */
        0x06, 0, 14, 0, 0x23, 0, 0x40, 0, 3, 0, 0x22, 4, 0x50, 1,  /* if v40 == 3: flag 0x50 */
        0x07, 0, 8, 0, 0x22, 4, 0x51, 1,                           /* else: flag 0x51 */
        0x06, 0, 14, 0, 0x23, 0, 0x40, 0, 9, 0, 0x22, 4, 0x52, 1,  /* if v40 == 9: flag 0x52 */
        0x07, 0, 8, 0, 0x22, 4, 0x53, 1,                           /* else: flag 0x53 */
        0x0F, 6, 28, 0, 0x23, 0, 0x42, 3, 4, 0,                    /* while v42 < 4: */
        0x26, 0, 0, 0x42, 1, 0,                                    /*   v42 += 1 */
        0x06, 0, 10, 0, 0x23, 0, 0x42, 0, 2, 0, 0x1A, 0, 0x08, 0,  /*   if v42 == 2: break */
        0x10, 0,
        0x24, 0x43, 2, 0,                                          /* v43 = 2 */
        0x13, 0x43, 32, 0,                                         /* switch v43: */
        0x14, 0, 6, 0, 1, 0, 0x22, 4, 0x54, 1, 0x1A, 0,            /*   case 1: flag 0x54 */
        0x14, 0, 6, 0, 2, 0, 0x22, 4, 0x55, 1, 0x1A, 0,            /*   case 2: flag 0x55 */
        0x15, 0, 0x22, 4, 0x56, 1, 0x16, 0,                        /*   default: flag 0x56 */
        0x24, 0x44, 7, 0, 0x1D, 0x44, 2, 1, 0x24, 0x45, 0, 0,      /* v44 = 7, copied into "v45 = 0" */
        0x09, 0x0A, 2, 0, 0x22, 4, 0x57, 1,                        /* sleep 2, then flag 0x57 */
        0x01, 0
    };
    static const uint8_t proc2[] = { 0x26, 0, 0, 0x41, 5, 0, 0x19, 0 };
    static uint8_t rdt[400];
    memset(rdt, 0, sizeof rdt);
    rdt[8 + 17 * 4] = 100;
    uint8_t *scd = rdt + 100;
    const unsigned at0 = 6, at1 = at0 + sizeof proc0, at2 = at1 + 2;
    scd[0] = (uint8_t)at0, scd[2] = (uint8_t)at1, scd[4] = (uint8_t)at2;
    memcpy(scd + at0, proc0, sizeof proc0);
    scd[at1] = 0x01;
    memcpy(scd + at2, proc2, sizeof proc2);
    CHECK(100 + at2 + sizeof proc2 <= sizeof rdt && at2 < 256);
    PeImpLogicBuilder *builder = pe_imp_logic_begin(PE_IMP_RE2, 0, 0, 0);
    CHECK(builder);
    if (!builder) return;
    CHECK(!pe_imp_logic_add(builder, PE_IMP_LOGIC_RDT0, 1, rdt, sizeof rdt));
    PeImpRoomLogic *logic = pe_imp_logic_finish(builder);
    CHECK(logic);
    if (!logic) return;
    static PeReScdRun run;
    static PeReFlags flags;
    memset(&flags, 0, sizeof flags);
    pe_re_scd_run(logic, &flags, NULL, &run);
    CHECK(run.skipped == 0);
    CHECK(flags.work[0x40] == 3 && flags.work[0x41] == 5 && flags.work[0x42] == 2);
    CHECK(pe_re_flag(&flags, 4, 0x50) && !pe_re_flag(&flags, 4, 0x51));
    CHECK(!pe_re_flag(&flags, 4, 0x52) && pe_re_flag(&flags, 4, 0x53));
    CHECK(!pe_re_flag(&flags, 4, 0x54) && pe_re_flag(&flags, 4, 0x55) && !pe_re_flag(&flags, 4, 0x56));
    CHECK(flags.work[0x45] == 7 && run.npatch == 1);
    CHECK(!pe_re_flag(&flags, 4, 0x57) && run.task[1].status);
    CHECK(run.task[1].ifel[0] == -1 && run.task[1].loop[0] == 0 && run.task[1].sub == 0);   /* in the sleep */
    pe_re_scd_tick(logic, &flags, NULL, &run);                 /* Sleeping counts to 0 and yields */
    CHECK(!pe_re_flag(&flags, 4, 0x57) && run.task[1].status);
    pe_re_scd_tick(logic, &flags, NULL, &run);
    CHECK(pe_re_flag(&flags, 4, 0x57) && !run.task[1].status && run.skipped == 0);
    free(logic);
    printf("ok: RE2's own scheduler and command functions\n");
}

/* Scripts run until they yield, as RE2's scheduler runs them (pe_re_run_guard.h): a 128 x 255 loop
 * finishes inside one frame, and a task that never yields is ended once, counted, with where it stood,
 * and the task after it still gets its whole turn that frame. */
static void test_run_to_yield(void) {
    static const uint8_t init0[] = {
        0x24, 0x42, 0, 0,                                          /* v42 = 0 */
        0x0F, 6, 8, 0, 0x23, 0, 0x42, 3, 4, 0, 0x10, 0,            /* while v42 < 4: nothing (never ends) */
        0x22, 4, 0x61, 1, 0x01, 0                                  /* never reached: flag 0x61 */
    };
    static const uint8_t main0[] = {
        0x24, 0x40, 0, 0,                                          /* v40 = 0 */
        0x0D, 0, 16, 0, 128, 0,                                    /* for 128: */
        0x0D, 0, 8, 0, 255, 0, 0x26, 0, 0, 0x40, 1, 0, 0x0E, 0,    /*   for 255: v40 += 1 */
        0x0E, 0,
        0x22, 4, 0x60, 1,                                          /* flag 0x60 */
        0x09, 0x0A, 1, 0, 0x01, 0                                  /* sleep 1, end */
    };
    static uint8_t rdt[400];
    memset(rdt, 0, sizeof rdt);
    rdt[8 + 16 * 4] = 200, rdt[8 + 17 * 4] = 100;
    rdt[200] = 2, memcpy(rdt + 202, init0, sizeof init0);
    rdt[100] = 2, memcpy(rdt + 102, main0, sizeof main0);
    PeImpLogicBuilder *builder = pe_imp_logic_begin(PE_IMP_RE2, 0, 0, 0);
    CHECK(builder);
    if (!builder) return;
    CHECK(!pe_imp_logic_add(builder, PE_IMP_LOGIC_RDT0, 1, rdt, sizeof rdt));
    PeImpRoomLogic *logic = pe_imp_logic_finish(builder);
    CHECK(logic);
    if (!logic) return;
    static PeReScdRun run;
    static PeReFlags flags;
    memset(&flags, 0, sizeof flags);
    pe_re_scd_run(logic, &flags, NULL, &run);
    CHECK(run.skipped == 0);
    CHECK(flags.work[0x40] == 128 * 255 && pe_re_flag(&flags, 4, 0x60));          /* the whole loop, one frame */
    CHECK(!pe_re_flag(&flags, 4, 0x61) && run.stopped == 1 && !run.task[0].status); /* the stuck task ended */
    CHECK(run.hung_at >= 202 + 4 && run.hung_at < 202 + 16 && run.hung_level == 0);  /* in its while */
    CHECK(run.guard.longest == PE_RE_RUN_LIMIT && run.task[1].status);              /* main sleeps */
    const int executed = run.executed;
    for (int f = 0; f < 3; f++) pe_re_scd_tick(logic, &flags, NULL, &run);
    CHECK(run.stopped == 1 && run.executed - executed < 10 && !run.task[1].status);  /* ended once, not every frame */
    CHECK(!pe_re_run_margin_ok(PE_RE_RUN_LIMIT / 4 + 1, 0) && pe_re_run_margin_ok(5000, 0));
    free(logic);
    printf("ok: scripts run until they yield; a task that never yields is ended once\n");
}

/* SCE1.C Message_on: the record's Stop_hi << 16 is on until the message closes (MOJIDISP.C puts
 * back Stop_flg as it was); STOP_ROOM_TRANS stops the scheduler meanwhile. */
static void test_message_stop(void) {
    static uint8_t rdt[200];
    memset(rdt, 0, sizeof rdt);
    rdt[8 + 17 * 4] = 100;
    const uint8_t script[] = {
        4, 0, 12, 0,
        0x2b, 0, 3, 0, 0x00, 0x22,                         /* proc 0: message 3, stop bits 25 and 29 */
        0x01, 0,
        0x22, 4, 0x41, 1, 0x01, 0                          /* proc 1, every frame: a flag */
    };
    memcpy(rdt + 100, script, sizeof script);
    PeImpLogicBuilder *builder = pe_imp_logic_begin(PE_IMP_RE2, 0, 0, 0);
    CHECK(builder);
    if (!builder) return;
    CHECK(!pe_imp_logic_add(builder, PE_IMP_LOGIC_RDT0, 1, rdt, sizeof rdt));
    PeImpRoomLogic *logic = pe_imp_logic_finish(builder);
    CHECK(logic);
    if (!logic) return;
    static PeReScdRun run;
    PeReFlags flags = {0};
    pe_re_flag_set(&flags, PE_RE_FG_STOP, 31 - 27, 1);    /* on before: stays after */
    pe_re_scd_run(logic, &flags, NULL, &run);
    CHECK(run.message == 3 && run.stop_held);
    CHECK(pe_re_flag(&flags, PE_RE_FG_STOP, PE_RE_STOP_EVENTS) && pe_re_flag(&flags, PE_RE_FG_STOP, 31 - 29));
    pe_re_flag_set(&flags, 4, 0x41, 0);
    pe_re_scd_tick(logic, &flags, NULL, &run);
    CHECK(!pe_re_flag(&flags, 4, 0x41));                   /* the scheduler waits */
    pe_re_scd_message_closed(&flags, &run);
    CHECK(!run.stop_held && !pe_re_flag(&flags, PE_RE_FG_STOP, PE_RE_STOP_EVENTS));
    CHECK(!pe_re_flag(&flags, PE_RE_FG_STOP, 31 - 29) && pe_re_flag(&flags, PE_RE_FG_STOP, 31 - 27));
    pe_re_scd_tick(logic, &flags, NULL, &run);
    CHECK(pe_re_flag(&flags, 4, 0x41));
    free(logic);
    printf("ok: Message_on's stop bits until the message closes\n");
}

/* Se_on in the room's bank finds its waves as SND.C Snd_se_stad does: the EDT entry (RDT section 0)
 * names a program, a tone and how many tones follow, and each tone's VagAtr in the VAB header
 * (section 1) its wave; an entry of 0xFF bytes and one past the table play nothing */
static unsigned test_script_bank(void *ctx, unsigned bank, unsigned se, uint8_t waves[8], uint8_t *code) {
    (void)ctx;
    *code = bank == 4 ? PE_RE_SOUND_CORE : PE_RE_SOUND_ARMS;
    waves[0] = (uint8_t)se;
    return 1;
}

static void test_room_se_waves(void) {
    static uint8_t rdt[3000];
    memset(rdt, 0, sizeof rdt);
    rdt[8 + 17 * 4] = 100;
    rdt[8 + 0 * 4] = 200;                                  /* EDT, three entries */
    rdt[8 + 1 * 4] = 212;                                  /* VAB header */
    const uint8_t edt[] = {0, 1, 0x20, 0x20, 0xFF, 0xFF, 0xFF, 0xFF, 0, 0, 0, 0};
    memcpy(rdt + 200, edt, sizeof edt);
    uint8_t *vh = rdt + 212;
    memcpy(vh, "pBAV", 4);
    vh[22] = 9;                                            /* waves */
    vh[0x820 + 512 + 2 * 32 + 22] = 7;                     /* program 1, tone 2 */
    vh[0x820 + 512 + 3 * 32 + 22] = 8;                     /* its extra tone */
    vh[0x820 + 0 * 32 + 22] = 3;                           /* program 0, tone 0 */
    const uint8_t script[] = {
        2, 0,
        0x36, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,              /* SE 0: two tones */
        0x36, 2, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0,              /* SE 1: none */
        0x36, 2, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0,              /* SE 2: one tone */
        0x36, 2, 9, 0, 0, 0, 0, 0, 0, 0, 0, 0,              /* past the table */
        0x36, 1, 5, 0, 1, 0, 0, 0, 0, 0, 0, 0,
        0x36, 4, 6, 0, 0, 0, 0, 0, 0, 0, 0, 0,
        0x36, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0,              /* bank 0 outside a door: silent no-op, not skipped */
        0x01, 0
    };
    memcpy(rdt + 100, script, sizeof script);
    PeImpLogicBuilder *builder = pe_imp_logic_begin(PE_IMP_RE2, 0, 0, 0);
    CHECK(builder);
    if (!builder) return;
    CHECK(!pe_imp_logic_add(builder, PE_IMP_LOGIC_RDT0, 1, rdt, sizeof rdt));
    PeImpRoomLogic *logic = pe_imp_logic_finish(builder);
    CHECK(logic);
    if (!logic) return;
    static PeReScdRun run;
    PeReFlags flags = {0};
    const PeReScdHost host = {.bank_waves = test_script_bank};
    pe_re_scd_run(logic, &flags, &host, &run);
    CHECK(!run.skipped && run.sound_bank[3] == PE_RE_SOUND_ARMS && run.sound_cues[3] == 5);
    CHECK(run.sound_bank[4] == PE_RE_SOUND_CORE && run.sound_cues[4] == 6);
    CHECK(run.sound_count == 5 && run.sound_cues[0] == 7 && run.sound_cues[1] == 8 && run.sound_cues[2] == 3);
    free(logic);
    printf("ok: Se_on plays the waves its EDT entry names\n");
}

/* Sce_bgm_control packs the bytes before splitting channel and command, as Snd_bgm_ctr's code word does,
 * and a master volume byte (stored plus one) for the channel's VAB; a program's volume changes nothing */
static void test_bgm_control_bytes(void) {
    static uint8_t rdt[200];
    memset(rdt, 0, sizeof rdt);
    rdt[8 + 17 * 4] = 100;
    const uint8_t script[] = {
        2, 0,
        0x51, 0x10, 0x21, 0, 0x41, 0,                      /* channel 2: play, the sub VAB at 0x40 */
        0x51, 0, 6, 2, 0x20, 5,                            /* no command; program 2's volume and pan */
        0x51, 0, 0, 0, 0x50, 0,                            /* channel 0: the main VAB at 0x4F */
        0x01, 0
    };
    memcpy(rdt + 100, script, sizeof script);
    PeImpLogicBuilder *builder = pe_imp_logic_begin(PE_IMP_RE2, 0, 0, 0);
    CHECK(builder);
    if (!builder) return;
    CHECK(!pe_imp_logic_add(builder, PE_IMP_LOGIC_RDT0, 1, rdt, sizeof rdt));
    PeImpRoomLogic *logic = pe_imp_logic_finish(builder);
    CHECK(logic);
    if (!logic) return;
    static PeReScdRun run;
    PeReFlags flags = {0};
    pe_re_scd_run(logic, &flags, NULL, &run);
    CHECK(run.bgm_command[2] == 1 && run.bgm_revision[2] == 1);
    CHECK(run.bgm_revision[0] == 0 && run.bgm_command[0] == 0);
    CHECK(run.bgm_volume[1] == 0x41 && run.bgm_volume[0] == 0x50);
    CHECK(run.skipped == 0);
    free(logic);
    printf("ok: Sce_bgm_control's channel, command and master volume bytes\n");
}

/* Splc_sce and Splc_ret set the work's routine and Type bits as SCE2.C does, with STAT_SUB_PLAYER */
static void test_partner_held(void) {
    static uint8_t rdt[200];
    memset(rdt, 0, sizeof rdt);
    rdt[8 + 17 * 4] = 100;
    const uint8_t script[] = {
        2, 0,
        0x2e, 2, 0,                                        /* the partner */
        0x71,                                              /* held by the scene */
        0x01, 0
    };
    memcpy(rdt + 100, script, sizeof script);
    PeImpLogicBuilder *builder = pe_imp_logic_begin(PE_IMP_RE2, 0, 0, 0);
    CHECK(builder);
    if (!builder) return;
    CHECK(!pe_imp_logic_add(builder, PE_IMP_LOGIC_RDT0, 1, rdt, sizeof rdt));
    PeImpRoomLogic *logic = pe_imp_logic_finish(builder);
    CHECK(logic);
    if (!logic) return;
    static PeReScdRun run;
    PeReFlags flags = {0};
    pe_re_flag_set(&flags, PE_RE_FG_STATUS, 3, 1);
    pe_re_scd_run(logic, &flags, NULL, &run);
    const int16_t *w = run.works[1];
    CHECK(w[PE_RE_MEMBER_ROUTINE0] == 4 && w[PE_RE_MEMBER_ROUTINE1] == 6 && !w[PE_RE_MEMBER_ROUTINE1 + 1]);
    CHECK((uint16_t)w[PE_RE_MEMBER_TYPE] == 0x5000 && !pe_re_flag(&flags, PE_RE_FG_STATUS, 3));
    free(logic);
    rdt[105] = 0x70;                                       /* back to following */
    builder = pe_imp_logic_begin(PE_IMP_RE2, 0, 0, 0);
    CHECK(builder);
    if (!builder) return;
    CHECK(!pe_imp_logic_add(builder, PE_IMP_LOGIC_RDT0, 1, rdt, sizeof rdt));
    logic = pe_imp_logic_finish(builder);
    CHECK(logic);
    if (!logic) return;
    pe_re_scd_run(logic, &flags, NULL, &run);
    w = run.works[1];
    CHECK(w[PE_RE_MEMBER_ROUTINE0] == 1 && !w[PE_RE_MEMBER_ROUTINE1]);
    CHECK((uint16_t)w[PE_RE_MEMBER_TYPE] == 0x400 && pe_re_flag(&flags, PE_RE_FG_STATUS, 3));
    free(logic);
    printf("ok: Splc_sce and Splc_ret set the partner's routine and Type\n");
}

/* The following partner steers along the room's walking areas (RDT section 12; ROOT_CK.C read for
 * behaviour): an L of three boxes, her in the first, the player in the third. The route is looked at on
 * the seventh frame; the line from her to the second doorway passes inside the first doorway less 800 at
 * each end, so she heads straight for the second. In the goal's own area she heads for the goal. */
static void partner_route_room(uint8_t *rdt, size_t size) {
    memset(rdt, 0, size);
    rdt[8 + 17 * 4] = 100;
    rdt[100] = 2, rdt[102] = 0x01;                        /* proc 0: evt_end */
    rdt[8 + 12 * 4] = 120;                                /* pBlock */
    static const int16_t box[3][6] = {{0, 0, 4000, 4000, 0, 2}, {4000, 0, 8000, 4000, 0, 5},
                                      {4000, 4000, 8000, 8000, 0, 2}};
    rdt[120] = 3;
    for (int i = 0; i < 3; i++)
        for (int k = 0; k < 6; k++) {
            rdt[124 + 12 * i + 2 * k] = (uint8_t)(box[i][k] & 0xFF);
            rdt[124 + 12 * i + 2 * k + 1] = (uint8_t)((uint16_t)box[i][k] >> 8);
        }
}

static void test_partner_route(void) {
    static uint8_t rdt[200];
    partner_route_room(rdt, sizeof rdt);
    PeImpLogicBuilder *builder = pe_imp_logic_begin(PE_IMP_RE2, 0, 0, 0);
    CHECK(builder);
    if (!builder) return;
    CHECK(!pe_imp_logic_add(builder, PE_IMP_LOGIC_RDT0, 1, rdt, sizeof rdt));
    PeImpRoomLogic *logic = pe_imp_logic_finish(builder);
    CHECK(logic);
    if (!logic) return;
    static PeReScdRun run;
    memset(&run, 0, sizeof run);
    PeReFlags flags = {0};
    pe_re_flag_set(&flags, PE_RE_FG_STATUS, 3, 1);
    int16_t *w = run.works[1], *pl = run.works[0];
    w[0] = 1, w[PE_RE_MEMBER_ROUTINE0] = 1, w[PE_RE_MEMBER_ID] = 0x41;
    w[PE_RE_MEMBER_POS_X] = 2000, w[PE_RE_MEMBER_POS_Z] = 2000;
    pl[0] = 1, pl[PE_RE_MEMBER_POS_X] = 6000, pl[PE_RE_MEMBER_POS_Z] = 7000;
    double dx, dz;
    for (int i = 0; i < 6; i++) CHECK(pe_re_scd_partner_follow(logic, &run, &flags, 0, &dx, &dz));
    CHECK(!run.partner_way_set);
    CHECK(pe_re_scd_partner_follow(logic, &run, &flags, 0, &dx, &dz));
    CHECK(run.partner_way_set && run.partner_way[0] == 6000 && run.partner_way[1] == 4000);
    /* in the player's own area: the goal itself (Spl_r_pos row 0, the nearer of the two points) */
    w[PE_RE_MEMBER_POS_X] = 7000, w[PE_RE_MEMBER_POS_Z] = 5000;
    CHECK(pe_re_scd_partner_follow(logic, &run, &flags, 0, &dx, &dz));
    CHECK(run.partner_way_set && run.partner_way[0] > 4000 && run.partner_way[1] > 4000);
    free(logic);
    printf("ok: the partner follows the room's walking areas\n");
}

/* Plc_heal, Poison_clr, Evt_next2 and Break_point run (none is skipped); Poison_clr ends the player's
 * scripted walk as plc_ret does. `last` is the opcode after the heal: Poison_clr, or a Break_point. */
static void heal_run(uint8_t last, PeReScdRun *run) {
    static uint8_t rdt[200];
    memset(rdt, 0, sizeof rdt);
    rdt[8 + 17 * 4] = 100;
    const uint8_t script[] = {
        4, 0, 25, 0,
        0x2e, 1, 0,                                        /* the player */
        0x40, 0, 4, 0x10, 0xe8, 0x03, 0, 0,                /* plc_dest: walk to x 1000 */
        0x83, 0x1c, 0x89, last,                            /* Plc_heal, Break_point, Evt_next2, then `last` */
        0x22, 4, 0x50, 1, 0x01, 0,                         /* a flag: the task got here */
        0x01, 0                                            /* proc 1 */
    };
    memcpy(rdt + 100, script, sizeof script);
    PeImpLogicBuilder *builder = pe_imp_logic_begin(PE_IMP_RE2, 0, 0, 0);
    CHECK(builder);
    if (!builder) return;
    CHECK(!pe_imp_logic_add(builder, PE_IMP_LOGIC_RDT0, 1, rdt, sizeof rdt));
    PeImpRoomLogic *logic = pe_imp_logic_finish(builder);
    CHECK(logic);
    if (!logic) return;
    PeReFlags flags = {0};
    pe_re_scd_run(logic, &flags, NULL, run);
    CHECK(pe_re_flag(&flags, 4, 0x50));
    CHECK(run->skipped == 0);
    CHECK(run->heals == 1);
    free(logic);
}

static void test_heal_and_poison_clear(void) {
    static PeReScdRun run;
    heal_run(0x1c, &run);
    CHECK(run.player_dest.moving);                         /* nothing ended the walk */
    heal_run(0x87, &run);
    CHECK(!run.player_dest.moving && !run.pl_motion[0].active);
}

/* Cut_be_set: a script switches camera 0's switch zone to camera 1 off, then back on. */
static void test_cut_be_set(void) {
    PeImpCameraZone cz[4];
    memset(cz, 0, sizeof cz);
    for (int i = 0; i < 4; i++) cz[i].flag = 0xff01;
    cz[0].from = 0, cz[0].to = 0, rect(cz[0].x, cz[0].z, 0, 0, 2100, 1000);
    cz[1].from = 0, cz[1].to = 1, rect(cz[1].x, cz[1].z, 2000, 0, 4000, 1000);
    cz[2].from = 1, cz[2].to = 0, rect(cz[2].x, cz[2].z, 0, 0, 4000, 1000);
    cz[3].from = 1, cz[3].to = 0, rect(cz[3].x, cz[3].z, 0, 0, 1800, 1000);
    static uint8_t rdt[400];
    memset(rdt, 0, sizeof rdt);
    rdt[8 + 8 * 4] = 200, rdt[8 + 17 * 4] = 100;            /* RVD at 200, the main script at 100 */
    const uint8_t script[] = {
        4, 0, 14, 0,
        0x61, 0, 1, 0, 0x22, 4, 0x50, 1, 0x01, 0,              /* camera 0's first zone + 1 off; a flag */
        0x01, 0                                                /* proc 1 */
    };
    memcpy(rdt + 100, script, sizeof script);
    for (int k = 0; k < 4; k++) {
        uint8_t *r = rdt + 200 + 20 * k;
        r[0] = 0x01, r[1] = 0xff, r[2] = cz[k].from, r[3] = cz[k].to;
        for (int c = 0; c < 4; c++) {
            r[4 + 4 * c] = (uint8_t)cz[k].x[c], r[5 + 4 * c] = (uint8_t)(cz[k].x[c] >> 8);
            r[6 + 4 * c] = (uint8_t)cz[k].z[c], r[7 + 4 * c] = (uint8_t)(cz[k].z[c] >> 8);
        }
    }
    rdt[280] = rdt[281] = 0xff;
    PeImpLogicBuilder *b = pe_imp_logic_begin(PE_IMP_RE2, 0, 0, 0);
    CHECK(b && !pe_imp_logic_add(b, PE_IMP_LOGIC_RDT0, 1, rdt, 300) && !pe_imp_logic_add_camera_zone(b, cz, 4));
    PeImpRoomLogic *l = b ? pe_imp_logic_finish(b) : NULL;
    CHECK(l);
    if (!l) return;
    static PeReScdRun run;
    PeReFlags flags = {0};
    pe_re_scd_run(l, &flags, NULL, &run);
    CHECK(pe_re_flag(&flags, 4, 0x50) && run.cut_be[1] == 0x100);
    CHECK(pe_re_camera_at(l, 0, 0, 2500, 500) == 1);                 /* as built */
    CHECK(pe_re_camera_at_run(l, &run, 0, 0, 2500, 500) == 0);      /* switched off: the camera holds */
    CHECK(pe_re_camera_at_run(l, &run, 1, 0, 1000, 500) == 0);      /* camera 1's own switch still works */
    run.cut_be[1] = 0x101;                                           /* on again (Be_flg 1) */
    CHECK(pe_re_camera_at_run(l, &run, 0, 0, 2500, 500) == 1);
    free(l);
}

/* Flag groups 36-39 (ExData0-3): set and checked like the others (Dual Shock room B-16 checks 38, 172). */
static void test_ex_data_groups(void) {
    const uint8_t rdt[] = {
        [8 + 17 * 4] = 100,
        [100] = 4, 0, 26, 0,
        0x22, 38, 172, 1, 0x22, 39, 255, 1,
        0x06, 0, 10, 0, 0x21, 38, 172, 1, 0x22, 4, 0x52, 1, 0x08, 0,
        0x01, 0
    };
    PeImpLogicBuilder *b = pe_imp_logic_begin(PE_IMP_RE2, 0, 0, 0);
    CHECK(b && !pe_imp_logic_add(b, PE_IMP_LOGIC_RDT0, 1, rdt, sizeof rdt));
    PeImpRoomLogic *l = b ? pe_imp_logic_finish(b) : NULL;
    CHECK(l);
    if (!l) return;
    static PeReScdRun run;
    PeReFlags flags = {0};
    pe_re_scd_run(l, &flags, NULL, &run);
    CHECK(pe_re_flag(&flags, 38, 172) && pe_re_flag(&flags, 39, 255) && pe_re_flag(&flags, 4, 0x52));
    CHECK(!pe_re_flag(&flags, 40, 0));                                       /* past Flg_addr: none */
    free(l);
}

typedef struct {
    unsigned count, stage, room;
    uint16_t cue;
} MusicTableWrite;

static int capture_music_table(void *ctx, unsigned stage, unsigned room, uint16_t cue)
{
    if (pe_re2_bgm_room_index(stage, room) < 0) return -1;
    MusicTableWrite *write = ctx;
    *write = (MusicTableWrite){write->count + 1, stage, room, cue};
    return 0;
}

static void test_part_commands(void) {
    const uint8_t rdt[] = {
        [8 + 17 * 4] = 100,
        [100] = 8, 0, 10, 0, 12, 0, 49, 0,
        1, 0, 1, 0,
        0x2e, 3, 4,
        0x7a, 0, 12, 64, 16, 16, 0x53, 3, 100, 0, 10, 0, 0, 0, 20, 0,
        0x7b, 13, 0x53, 3, 200, 0, 0, 0, 20, 0, 0, 0, 0, 0, 0, 0,
        1, 0,
        0x44, 0, 4, 0x1f, 0, 0, 0, 0, 0, 0xff, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
        1, 0
    };
    PeImpLogicBuilder *builder = pe_imp_logic_begin(PE_IMP_RE2, 0, 0, 1);
    if (!builder) { CHECK(0); return; }
    CHECK(!pe_imp_logic_add(builder, PE_IMP_LOGIC_RDT0, 1, rdt, sizeof rdt));
    PeImpRoomLogic *logic = pe_imp_logic_finish(builder);
    if (!logic) { CHECK(0); return; }
    static PeReScdRun run;
    PeReFlags flags = {0};
    pe_re_scd_run(logic, &flags, NULL, &run);
    pe_re_scd_exec(logic, &run, 2, 3);
    pe_re_scd_tick(logic, &flags, NULL, &run);
    CHECK(run.works[6][PE_RE_MEMBER_ID] == 0x1f);
    pe_re_scd_exec(logic, &run, 2, 2);
    pe_re_scd_tick(logic, &flags, NULL, &run);
    const PeRePartCommand *burst = &run.parts[2 + 4][12], *fall = &run.parts[2 + 4][13];
    CHECK(burst->action == PE_RE_PART_BURST && burst->heading == 0x353 && burst->speed == 100);
    CHECK(burst->rgb[0] == 64 && burst->rgb[1] == 16 && burst->rgb[2] == 16);
    CHECK(burst->drag == 10 && burst->vertical_speed == 0 && burst->gravity == 20);
    CHECK(fall->action == PE_RE_PART_FALL && fall->heading == 0x353 && fall->speed == 200);
    CHECK(fall->gravity == 20 && fall->spin[0] == 0 && fall->spin[1] == 0 && fall->spin[2] == 0);
    CHECK(run.parts[2][12].action == PE_RE_PART_ATTACHED);
    {
        PeRePartFx fx[PE_RE_PART_FX_MAX];
        CHECK(pe_re_scd_part_fx(&run, fx, PE_RE_PART_FX_MAX) == 2);
        CHECK(fx[0].slot == 4 && fx[0].kind == 0x1f && fx[0].part == 12 && fx[0].action == PE_RE_PART_BURST && fx[0].seq > 0);
        CHECK(fx[1].slot == 4 && fx[1].kind == 0x1f && fx[1].part == 13 && fx[1].action == PE_RE_PART_FALL && fx[1].seq > fx[0].seq);
        PeReSceneActor actors[16];
        const int nactors = pe_re_scd_scene_actors(&run, actors, 16);
        int found = 0;
        for (int i = 0; i < nactors; i++)
            if (actors[i].slot == 4) { found = 1; CHECK(actors[i].part_hidden == ((1u << 12) | (1u << 13))); }
        CHECK(found);
    }
    pe_re_scd_exec(logic, &run, 2, 3);
    pe_re_scd_tick(logic, &flags, NULL, &run);
    CHECK(burst->action == PE_RE_PART_ATTACHED && fall->action == PE_RE_PART_ATTACHED);
    {
        PeRePartFx fx[PE_RE_PART_FX_MAX];
        CHECK(pe_re_scd_part_fx(&run, fx, PE_RE_PART_FX_MAX) == 0);
    }
    free(logic);
}

/* T0-18: a script's burst or drop reaches any work with parts (the player here), a scene object's burst
 * breaks it apart and takes it away after 30 frames (a wall broken through), its drop shows nothing, a
 * burst on a door is skipped with its reason, and every skip reason is named in the game's list. */
static void test_parts_any_work(void) {
    const uint8_t rdt[] = {
        [8 + 17 * 4] = 100,
        [100] = 10, 0, 12, 0, 14, 0, 51, 0, 72, 0,
        1, 0, 1, 0,
        0x2e, 4, 2,                                                   /* proc 2: object 2 (work 20) */
        0x7a, 0, 0, 96, 80, 64, 0, 0, 50, 0, 0, 0, 0, 0, 10, 0,       /* bursts */
        0x7b, 0, 0, 0, 0, 0, 0, 0, 10, 0, 0, 0, 0, 0, 0, 0,           /* and drops: nothing to see */
        1, 0,
        0x2e, 1, 0,                                                   /* proc 3: the player */
        0x7a, 0, 5, 64, 16, 16, 0, 1, 80, 0, 0, 0, 0, 0, 20, 0,       /* part 5 bursts */
        1, 0,
        0x2e, 5, 0,                                                   /* proc 4: door 0 (work 50) */
        0x7a, 0, 0, 64, 64, 64, 0, 0, 10, 0, 0, 0, 0, 0, 10, 0,       /* no parts there: skipped */
        1, 0
    };
    PeImpLogicBuilder *builder = pe_imp_logic_begin(PE_IMP_RE2, 0, 0, 1);
    if (!builder) { CHECK(0); return; }
    CHECK(!pe_imp_logic_add(builder, PE_IMP_LOGIC_RDT0, 1, rdt, sizeof rdt));
    PeImpRoomLogic *logic = pe_imp_logic_finish(builder);
    if (!logic) { CHECK(0); return; }
    static PeReScdRun run;
    PeReFlags flags = {0};
    pe_re_scd_run(logic, &flags, NULL, &run);
    run.works[0][0] = 1, run.works[20][0] = 1, run.works[50][0] = 1;
    pe_re_scd_exec(logic, &run, 2, 2);
    pe_re_scd_tick(logic, &flags, NULL, &run);
    int frame = -1;
    const PeRePartCommand *burst = pe_re_scd_object_bursting(&run, 2, &frame);
    CHECK(burst && frame == 0);
    CHECK(burst && burst->rgb[0] == 96 && burst->rgb[1] == 80 && burst->rgb[2] == 64 && burst->speed == 50);
    CHECK(run.skipped_by_form[PE_RE_SKIP_PARTS] == 0);                /* the drop isn't a skip */
    {
        PeRePartFx fx[PE_RE_PART_FX_MAX];
        CHECK(pe_re_scd_part_fx(&run, fx, PE_RE_PART_FX_MAX) == 0);    /* drawn with the object instead */
    }
    for (int i = 0; i < PE_RE_OBJECT_BURST_FRAMES - 1; i++) pe_re_scd_tick(logic, &flags, NULL, &run);
    CHECK(run.works[20][0] != 0 && pe_re_scd_object_bursting(&run, 2, &frame) && frame == PE_RE_OBJECT_BURST_FRAMES - 1);
    pe_re_scd_tick(logic, &flags, NULL, &run);
    CHECK(run.works[20][0] == 0 && !pe_re_scd_object_bursting(&run, 2, NULL));   /* gone: Be_flg 0 */
    CHECK(run.object_bursts_done == 1);

    pe_re_scd_exec(logic, &run, 2, 3);
    pe_re_scd_tick(logic, &flags, NULL, &run);
    CHECK(run.parts[0][5].action == PE_RE_PART_BURST && run.parts[0][5].heading == 0x100);
    {
        PeRePartFx fx[PE_RE_PART_FX_MAX];
        CHECK(pe_re_scd_part_fx(&run, fx, PE_RE_PART_FX_MAX) == 1);
        CHECK(fx[0].work == 0 && fx[0].slot == PE_RE_PART_NO_SLOT && fx[0].part == 5 && fx[0].action == PE_RE_PART_BURST);
    }

    pe_re_scd_exec(logic, &run, 2, 4);
    pe_re_scd_tick(logic, &flags, NULL, &run);
    CHECK(run.skipped_by_form[PE_RE_SKIP_PARTS] == 1 && run.skipped_by_op[0x7a] == 1);
    free(logic);

    /* every reason a command can be skipped is in each game's list, once, with what it loses */
    const PeReSkipRules *rules = pe_re_skip_rules("re2");
    CHECK(rules != NULL);
    for (unsigned form = 0; rules && form < PE_RE_SKIP_FORMS; form++) {
        int named = 0;
        for (int i = 0; i < rules->count; i++) named += rules->rule[i].form == form;
        if (named != 1) printf("  re2 skip list: form %u (%s) named %d times\n", form, pe_re_skip_form_name(form), named);
        CHECK(named == 1);
        const PeReSkipRule *r = pe_re_skip_rule(rules, form);
        CHECK(r && r->lost && r->lost[0] && strcmp(pe_re_skip_form_name(form), "?"));
    }
    CHECK(rules && rules->count == PE_RE_SKIP_FORMS);
    CHECK(pe_re_skip_rules("nothing") == NULL);
}

static void test_enemy_routines(void)
{
    const uint8_t rdt[] = {
        [8 + 17 * 4] = 100,
        [100] = 12, 0, 14, 0, 22, 0, 30, 0, 38, 0, 46, 0,
        0x01, 0,
        0x52, 7, 1, 0x16, 3, 0, 0x01, 0,   /* proc 1: id 7 type 1 on enemy 0 to routine 0x16 */
        0x52, 7, 1, 5, 3, 2, 0x01, 0,      /* proc 2: on enemy 2 to routine 5 */
        0x52, 7, 1, 9, 0, 9, 0x01, 0,      /* proc 3: at a position (any no) to routine 9 */
        0x52, 7, 1, 0x23, 3, 2, 0x01, 0,   /* proc 4: on enemy 2 to Esp_23, which ends it */
        0x01, 0
    };
    PeImpLogicBuilder *builder = pe_imp_logic_begin(PE_IMP_RE2, 0, 0, 0);
    if (!builder) { CHECK(0); return; }
    CHECK(!pe_imp_logic_add(builder, PE_IMP_LOGIC_RDT0, 1, rdt, sizeof rdt));
    PeImpRoomLogic *logic = pe_imp_logic_finish(builder);
    if (!logic) { CHECK(0); return; }
    static PeReScdRun run;
    PeReFlags flags = {0};
    pe_re_scd_run(logic, &flags, NULL, &run);

    /* 1. Crow (0x21): stays put 3000 away, wakes within RE2's 1800 (Em21_br_wait_i) and flies toward
     * Aya with routine clip 0. */
    run.works[0][PE_RE_MEMBER_POS_X] = 0;
    run.works[0][PE_RE_MEMBER_POS_Y] = 0;
    run.works[0][PE_RE_MEMBER_POS_Z] = 0;
    run.works[2][0] = 1;
    run.works[2][PE_RE_MEMBER_ID] = 0x21;
    run.works[2][PE_RE_MEMBER_POS_X] = 3000;
    run.works[2][PE_RE_MEMBER_POS_Y] = -2400;
    run.works[2][PE_RE_MEMBER_POS_Z] = 0;
    for (int i = 0; i < 20; i++) pe_re_scd_tick(logic, &flags, NULL, &run);
    CHECK(!run.em_alerted[0] && run.works[2][PE_RE_MEMBER_POS_X] == 3000);
    run.works[2][PE_RE_MEMBER_POS_X] = 1700;
    for (int i = 0; i < 20; i++) pe_re_scd_tick(logic, &flags, NULL, &run);
    CHECK(run.em_alerted[0] && run.scene[0].active && run.scene[0].routine && run.scene[0].move == 0);
    CHECK(run.works[2][PE_RE_MEMBER_POS_X] < 1700);
    {
        PeReSceneActor actors[16];
        CHECK(pe_re_scd_scene_actors(&run, actors, 16) == 1 && actors[0].kind == 0x21);
    }

    /* 2. Wall-mounted spider (0x25, type low nibble != 0): drops to floor and clears mount bit. */
    memset(&run.works[2], 0, sizeof run.works[2]);
    run.scene[0] = (PeReSceneMotion){0};
    run.em_alerted[0] = 0;
    run.works[2][0] = 1;
    run.works[2][PE_RE_MEMBER_ID] = 0x25;
    run.works[2][PE_RE_MEMBER_TYPE] = 2;
    run.works[2][PE_RE_MEMBER_POS_X] = 1000;
    run.works[2][PE_RE_MEMBER_POS_Y] = -1800;
    run.works[2][PE_RE_MEMBER_POS_Z] = 0;
    pe_re_scd_tick(logic, &flags, NULL, &run);
    CHECK(run.scene[0].active && run.scene[0].routine && run.scene[0].move == 2);
    CHECK(run.works[2][PE_RE_MEMBER_POS_Y] > -1800);
    for (int i = 0; i < 25; i++) pe_re_scd_tick(logic, &flags, NULL, &run);
    CHECK(run.works[2][PE_RE_MEMBER_POS_Y] == 0 && (run.works[2][PE_RE_MEMBER_TYPE] & 0xf) == 0);

    /* 3. G2 (0x31) pod exit: plays routine clip 0 then clears bit 0x10. */
    memset(&run.works[2], 0, sizeof run.works[2]);
    run.scene[0] = (PeReSceneMotion){0};
    run.em_busy[0] = 0;
    run.works[2][0] = 1;
    run.works[2][PE_RE_MEMBER_ID] = 0x31;
    run.works[2][PE_RE_MEMBER_SCE_FREE0] = 0x11;
    pe_re_scd_tick(logic, &flags, NULL, &run);
    CHECK(run.scene[0].active && run.scene[0].routine && run.scene[0].move == 0);
    for (int i = 0; i < 65; i++) pe_re_scd_tick(logic, &flags, NULL, &run);
    CHECK(!(run.works[2][PE_RE_MEMBER_SCE_FREE0] & 0x10));

    /* 4. Neither Mizu_div_set (its count only limits the water cells parted: pe_re_objects.c) nor
     * Sce_scr_move (Swap_Cbuff draws it from a second picture: pe_re_scd_scroll) moves a screen line. */
    run.looks.scroll_set = 1;
    run.looks.scroll_y = 20;
    int ldx = 0, ldy = 0;
    CHECK(!pe_re_scd_screen_line(&run, 10, &ldx, &ldy) && pe_re_scd_scroll(logic, &run, NULL) == 20);
    run.looks.scroll_set = 0;
    run.looks.scroll_y = 0;
    run.looks.mizu_div = 16;
    int mizu_hit = 0;
    for (unsigned y = 0; y < 240; y++)
        if (pe_re_scd_screen_line(&run, y, &ldx, &ldy)) { mizu_hit = 1; break; }
    CHECK(!mizu_hit);

    /* 5. OP_ESPR_CONTROL (ESP.C Esp_ctrl): sets the routine of the sprites of that id and type on that
     * matrix and kills none. A position's matrix is the same for every work no. */
    /* drawn but not running (no 0x8000), so Esp_move runs none of these routines: only Esp_ctrl moves them */
    const PeReEspMat ctrl_mat[4] = {pe_re_esp_mat(3, 0), pe_re_esp_mat(3, 2), pe_re_esp_mat(0, 4), pe_re_esp_mat(0, 4)};
    memset(run.esp.slot, 0, sizeof run.esp.slot);
    for (int i = 0; i < 4; i++)
        run.esp.slot[i] = (PeReEspWork){.Be_flg = 0x2000, .Id = 7, .Type = (uint8_t)(i == 3 ? 2 : 1), .pMat = ctrl_mat[i]};
    pe_re_scd_exec(logic, &run, 2, 1);
    pe_re_scd_tick(logic, &flags, NULL, &run);
    CHECK(run.esp.slot[0].Routine0 == 0x16 && !run.esp.slot[1].Routine0);
    pe_re_scd_exec(logic, &run, 2, 2);
    pe_re_scd_tick(logic, &flags, NULL, &run);
    CHECK(run.esp.slot[0].Routine0 == 0x16 && run.esp.slot[1].Routine0 == 5 && !run.esp.slot[2].Routine0);
    pe_re_scd_exec(logic, &run, 2, 3);
    pe_re_scd_tick(logic, &flags, NULL, &run);
    CHECK(run.esp.slot[2].Routine0 == 9 && !run.esp.slot[3].Routine0);
    pe_re_scd_exec(logic, &run, 2, 4);
    pe_re_scd_tick(logic, &flags, NULL, &run);
    CHECK(run.esp.slot[1].Routine0 == 0x23 && run.esp.slot[1].Be_flg == 0x2000 && run.esp.slot[0].Routine0 == 0x16);
    run.esp.slot[1].Be_flg = 0xA000;                                 /* running: ESP_R.C Esp_23 ends it */
    pe_re_scd_tick(logic, &flags, NULL, &run);
    CHECK(!run.esp.slot[1].Be_flg && run.esp.slot[0].Be_flg == 0x2000);

    free(logic);
}

static int entrance_clip_frames(void *ctx, unsigned slot, unsigned bank, unsigned move) {
    (void)ctx, (void)slot;
    if (bank == PE_RE_CLIP_SUB0 && move == 14) return 70;      /* Mr. X's entrance move */
    if (bank == PE_RE_CLIP_OWN && move == 6) return 90;        /* the alligator's: up, then the approach */
    if (bank == PE_RE_CLIP_OWN && move == 3) return 40;
    return 0;
}

/* Mr. X's (EM2A.C) and the alligator's (EM23.C) entrance routines, frame by frame. */
static void test_entrance_routines(void)
{
    const uint8_t rdt[] = {[8 + 17 * 4] = 100, [100] = 2, 0, 0x01, 0};
    PeImpLogicBuilder *builder = pe_imp_logic_begin(PE_IMP_RE2, 0, 0, 0);
    if (!builder) { CHECK(0); return; }
    CHECK(!pe_imp_logic_add(builder, PE_IMP_LOGIC_RDT0, 1, rdt, sizeof rdt));
    PeImpRoomLogic *logic = pe_imp_logic_finish(builder);
    if (!logic) { CHECK(0); return; }
    const PeReScdHost host = {.clip_frames = entrance_clip_frames};
    static PeReScdRun run;
    PeReFlags flags = {0};
    flags.work[PE_RE_WORK_STAGE] = 0, flags.work[PE_RE_WORK_ROOM] = 0x17;
    pe_re_scd_run(logic, &flags, &host, &run);

    /* Em2a_117 (Type 0): nothing until Sce_free0, then sub 0's move 14 from the ceiling */
    int16_t *w = run.works[2];
    w[0] = 1, w[PE_RE_MEMBER_ID] = 0x2a, w[PE_RE_MEMBER_TYPE] = 0x4100;
    pe_re_scd_tick(logic, &flags, &host, &run);
    CHECK(!run.scene[0].active && run.em_routine[0].routine == 1);
    w[PE_RE_MEMBER_SCE_FREE0] = 1;
    pe_re_scd_tick(logic, &flags, &host, &run);
    CHECK(w[PE_RE_MEMBER_POS_X] == -0x5D3B && w[PE_RE_MEMBER_POS_Y] == -0x2C88 && w[PE_RE_MEMBER_CDIR_Y] == 0x800);
    CHECK(run.camera_lock && !run.scene[0].active);
    for (int i = 0; i < 0x33; i++) pe_re_scd_tick(logic, &flags, &host, &run);   /* frames 0 to 0x32 */
    CHECK(run.scene[0].active && run.scene[0].direct && run.scene[0].routine && run.scene[0].bank == PE_RE_CLIP_SUB0);
    CHECK(run.scene[0].move == 14 && run.scene[0].elapsed == 0x32 && w[PE_RE_MEMBER_POS_Y] == -0x2C88 - 1000);
    for (int i = 0; i < 9; i++) pe_re_scd_tick(logic, &flags, &host, &run);    /* frame 0x32 held, rising */
    CHECK(run.scene[0].elapsed == 0x32 && w[PE_RE_MEMBER_POS_Y] == -0x2C88 - 10000 && w[PE_RE_MEMBER_SCE_FREE1] == 1);
    CHECK(w[PE_RE_MEMBER_TYPE] & 0x4000);
    pe_re_scd_tick(logic, &flags, &host, &run);                                 /* then down where he lands */
    CHECK(w[PE_RE_MEMBER_POS_X] == -0x6432 && w[PE_RE_MEMBER_POS_Z] == -0x1068 && w[PE_RE_MEMBER_CDIR_Y] == 0xC20);
    CHECK(!(w[PE_RE_MEMBER_TYPE] & 0x4000) && run.scene[0].active);
    int ticks = 0;
    while (run.scene[0].active && ticks++ < 100) pe_re_scd_tick(logic, &flags, &host, &run);
    CHECK(ticks == 70 - 0x33 && run.em_routine[0].routine == 0xFF);           /* the move's last frames, then fights */

    /* Em2a_602 (Type 2): fightable at once, dropping 1000 a frame on frame 0x33, then waits for Sce_free1 */
    memset(&run.works[2], 0, sizeof run.works[2]);
    run.scene[0] = (PeReSceneMotion){0}, run.em_routine[0] = (PeReEnemyRoutine){0};
    w[0] = 1, w[PE_RE_MEMBER_ID] = 0x2a, w[PE_RE_MEMBER_TYPE] = 0x4202;
    pe_re_scd_tick(logic, &flags, &host, &run);
    w[PE_RE_MEMBER_SCE_FREE0] = 1;
    pe_re_scd_tick(logic, &flags, &host, &run);
    CHECK(!(w[PE_RE_MEMBER_TYPE] & 0x4000) && w[PE_RE_MEMBER_POS_Y] == -3000 && run.scene[0].elapsed == 0x33);
    for (int i = 0; i < 3 + (70 - 0x34) + 5; i++) pe_re_scd_tick(logic, &flags, &host, &run);
    CHECK(!w[PE_RE_MEMBER_POS_Y] && run.em_routine[0].step == 4 && run.scene[0].active);
    w[PE_RE_MEMBER_SCE_FREE1] = 1;
    pe_re_scd_tick(logic, &flags, &host, &run);
    CHECK(!run.scene[0].active && run.em_routine[0].routine == 0xFF);

    /* placed to fight (no Type 0x4000): no routine */
    memset(&run.works[2], 0, sizeof run.works[2]);
    run.scene[0] = (PeReSceneMotion){0}, run.em_routine[0] = (PeReEnemyRoutine){0};
    w[0] = 1, w[PE_RE_MEMBER_ID] = 0x2a, w[PE_RE_MEMBER_SCE_FREE0] = 1;
    pe_re_scd_tick(logic, &flags, &host, &run);
    CHECK(!run.scene[0].active && run.em_routine[0].routine == 0xFF && !w[PE_RE_MEMBER_POS_X]);

    /* Em23_ent in 4-0A: move 6 cuts to camera 0 at frame 0x46 and camera 1 at its end, then move 3 */
    free(logic);
    const uint8_t rdt4[] = {[8 + 17 * 4] = 100, [100] = 2, 0, 0x01, 0};
    builder = pe_imp_logic_begin(PE_IMP_RE2, 0, 3, 0x0a);
    if (!builder) { CHECK(0); return; }
    CHECK(!pe_imp_logic_add(builder, PE_IMP_LOGIC_RDT0, 1, rdt4, sizeof rdt4));
    logic = pe_imp_logic_finish(builder);
    if (!logic) { CHECK(0); return; }
    memset(&flags, 0, sizeof flags);
    flags.work[PE_RE_WORK_STAGE] = 3, flags.work[PE_RE_WORK_ROOM] = 0x0a;
    pe_re_scd_run(logic, &flags, &host, &run);
    run.camera = 4;
    w[0] = 1, w[PE_RE_MEMBER_ID] = 0x23, w[PE_RE_MEMBER_CDIR_Y] = 0x100;
    pe_re_scd_tick(logic, &flags, &host, &run);
    CHECK(!run.scene[0].active && run.camera == 4);
    w[PE_RE_MEMBER_SCE_FREE0] = 1;
    pe_re_scd_tick(logic, &flags, &host, &run);
    CHECK(!run.scene[0].active && !run.camera_lock && run.em_routine[0].step == 1);
    for (int i = 0; i < 0x46; i++) pe_re_scd_tick(logic, &flags, &host, &run);
    CHECK(run.camera == 4 && run.camera_lock && pe_re_flag(&flags, PE_RE_FG_STATUS, PE_RE_STAT_CINESCO));
    CHECK(run.scene[0].move == 6 && run.scene[0].bank == PE_RE_CLIP_OWN && run.scene[0].elapsed == 0x45);
    pe_re_scd_tick(logic, &flags, &host, &run);
    CHECK(run.camera == 0 && run.scene[0].elapsed == 0x46);
    for (int i = 0; i < 90 - 0x47; i++) pe_re_scd_tick(logic, &flags, &host, &run);
    CHECK(run.camera == 1 && w[PE_RE_MEMBER_POS_Z] == -0x52DC);
    for (int i = 0; i < 39; i++) pe_re_scd_tick(logic, &flags, &host, &run);
    CHECK(run.scene[0].move == 3 && run.scene[0].elapsed == 38 && run.camera_lock);
    pe_re_scd_tick(logic, &flags, &host, &run);
    CHECK(!run.scene[0].active && !run.camera_lock && w[PE_RE_MEMBER_CDIR_Y] == 0x500);
    CHECK(!pe_re_flag(&flags, PE_RE_FG_STATUS, PE_RE_STAT_CINESCO));

    /* without the clip lengths it still plays through, on assumed ones */
    memset(&flags, 0, sizeof flags);
    flags.work[PE_RE_WORK_STAGE] = 3, flags.work[PE_RE_WORK_ROOM] = 0x0a;
    pe_re_scd_run(logic, &flags, NULL, &run);
    w[0] = 1, w[PE_RE_MEMBER_ID] = 0x23, w[PE_RE_MEMBER_SCE_FREE0] = 1;
    for (ticks = 0; ticks < 400 && run.em_routine[0].routine != 0xFF; ticks++) pe_re_scd_tick(logic, &flags, NULL, &run);
    CHECK(run.em_routine[0].routine == 0xFF && run.camera == 1 && !run.camera_lock);
    free(logic);
}

/* Travel: room moves 1 to 4 last 8 frames (move 0, 16) and carry the body 100 a frame forward (z, model frame);
 * the alligator's own move 6 carries it 50 a frame; Mr. X's own moves don't move him. */
static int travel_clip_frames(void *ctx, unsigned slot, unsigned bank, unsigned move) {
    (void)ctx, (void)slot;
    if (bank == PE_RE_CLIP_ROOM && move <= 4) return move ? 8 : 16;
    if (bank == PE_RE_CLIP_SUB0) return move == 0xE ? 70 : 10;
    return entrance_clip_frames(ctx, slot, bank, move);
}
static int travel_clip_speed(void *ctx, unsigned slot, unsigned bank, unsigned move, unsigned frame, int16_t out[3]) {
    (void)ctx, (void)slot;
    const int step = bank == PE_RE_CLIP_ROOM && move <= 4 ? 100 : bank == PE_RE_CLIP_OWN && move == 6 ? 50 : 0;
    if (!step) return 0;
    out[0] = 0, out[1] = 0, out[2] = (int16_t)(step * (int)frame);
    return 1;
}

/* EM_SUB2.C Mot_play_sp and EM2A.C's 604 routines move the body by its moves' travel (Spd_get,
 * Add_speedXZ: the step turned by Cdir_y, none on the frame a Mot_play_sp move ends). */
static void test_travel_routines(void)
{
    const uint8_t rdt[] = {[8 + 17 * 4] = 100, [100] = 2, 0, 0x01, 0};
    PeImpLogicBuilder *builder = pe_imp_logic_begin(PE_IMP_RE2, 0, 5, 4);
    if (!builder) { CHECK(0); return; }
    CHECK(!pe_imp_logic_add(builder, PE_IMP_LOGIC_RDT0, 1, rdt, sizeof rdt));
    PeImpRoomLogic *logic = pe_imp_logic_finish(builder);
    if (!logic) { CHECK(0); return; }
    const PeReScdHost host = {.clip_frames = travel_clip_frames, .clip_speed = travel_clip_speed};
    static PeReScdRun run;
    PeReFlags flags = {0};
    flags.work[PE_RE_WORK_STAGE] = 5, flags.work[PE_RE_WORK_ROOM] = 4;
    pe_re_scd_run(logic, &flags, &host, &run);
    int16_t *w = run.works[2];

    /* Em2a_604c (Type 5): his own moves in place, then the room's move 1 walks him on */
    w[0] = 1, w[PE_RE_MEMBER_ID] = 0x2a, w[PE_RE_MEMBER_TYPE] = 0x4005;
    pe_re_scd_tick(logic, &flags, &host, &run);
    w[PE_RE_MEMBER_SCE_FREE0] = 1;
    pe_re_scd_tick(logic, &flags, &host, &run);
    CHECK(run.scene[0].move == 1 && run.scene[0].bank == PE_RE_CLIP_SUB0 && run.em_routine[0].step == 2);
    w[PE_RE_MEMBER_SCE_FREE0] = 2;
    for (int i = 0; i < 20; i++) pe_re_scd_tick(logic, &flags, &host, &run);
    CHECK(run.em_routine[0].step == 4 && !w[PE_RE_MEMBER_POS_X] && !w[PE_RE_MEMBER_POS_Z]);
    w[PE_RE_MEMBER_SCE_FREE0] = 6;
    pe_re_scd_tick(logic, &flags, &host, &run);
    w[PE_RE_MEMBER_SCE_FREE0] = 3;
    pe_re_scd_tick(logic, &flags, &host, &run);
    CHECK(run.em_routine[0].step == 6 && !w[PE_RE_MEMBER_POS_Z]);
    for (int i = 0; i < 3; i++) pe_re_scd_tick(logic, &flags, &host, &run);   /* frames 0, 1, 2 */
    CHECK(run.scene[0].bank == PE_RE_CLIP_ROOM && run.scene[0].move == 1 && run.scene[0].elapsed == 2);
    CHECK(w[PE_RE_MEMBER_POS_Z] == 200 && !w[PE_RE_MEMBER_POS_X]);
    for (int i = 0; i < 5; i++) pe_re_scd_tick(logic, &flags, &host, &run);   /* to its end, the last frame moving too */
    CHECK(w[PE_RE_MEMBER_POS_Z] == 700 && run.em_routine[0].step == 7);
    w[PE_RE_MEMBER_SCE_FREE0] = 4;                                             /* turns about */
    pe_re_scd_tick(logic, &flags, &host, &run);
    CHECK(w[PE_RE_MEMBER_CDIR_Y] == 0x800 && w[PE_RE_MEMBER_POS_Z] == 700 && run.em_routine[0].step == 8);
    w[PE_RE_MEMBER_SCE_FREE0] = 5;                                             /* room move 4, back the way he came */
    for (int i = 0; i < 8; i++) pe_re_scd_tick(logic, &flags, &host, &run);
    CHECK(run.em_routine[0].step == 10 && w[PE_RE_MEMBER_POS_Z] == 700 - 600 && !w[PE_RE_MEMBER_POS_X]);
    pe_re_scd_tick(logic, &flags, &host, &run);                               /* a quarter turn; move 0 from frame 10 */
    CHECK(w[PE_RE_MEMBER_CDIR_Y] == 0xC00 && run.em_routine[0].step == 11 && run.scene[0].elapsed == 10);
    CHECK(w[PE_RE_MEMBER_POS_Z] == 100 && !w[PE_RE_MEMBER_POS_X]);              /* its travel read from frame 10 */
    pe_re_scd_tick(logic, &flags, &host, &run);
    CHECK(w[PE_RE_MEMBER_POS_X] == -100 && w[PE_RE_MEMBER_POS_Z] == 100);

    /* Em2a_604l (Type 4): drops 1000 a frame on frame 0x33 of move 14 until y -0x4650 */
    memset(&run.works[2], 0, sizeof run.works[2]);
    run.scene[0] = (PeReSceneMotion){0}, run.em_routine[0] = (PeReEnemyRoutine){0};
    w[0] = 1, w[PE_RE_MEMBER_ID] = 0x2a, w[PE_RE_MEMBER_TYPE] = 0x4004;
    pe_re_scd_tick(logic, &flags, &host, &run);
    CHECK(w[PE_RE_MEMBER_POS_Y] == -0x61A8 && run.em_routine[0].step == 1);
    w[PE_RE_MEMBER_SCE_FREE0] = 1;
    for (int i = 0; i < 6; i++) pe_re_scd_tick(logic, &flags, &host, &run);
    CHECK(w[PE_RE_MEMBER_POS_Y] == -0x4650 && run.em_routine[0].step == 3 && run.scene[0].elapsed == 0x33);
    free(logic);

    /* Em23_ent: move 6 carries the alligator along its facing until the move's last frame */
    const uint8_t rdt4[] = {[8 + 17 * 4] = 100, [100] = 2, 0, 0x01, 0};
    builder = pe_imp_logic_begin(PE_IMP_RE2, 0, 3, 0x0a);
    if (!builder) { CHECK(0); return; }
    CHECK(!pe_imp_logic_add(builder, PE_IMP_LOGIC_RDT0, 1, rdt4, sizeof rdt4));
    logic = pe_imp_logic_finish(builder);
    if (!logic) { CHECK(0); return; }
    memset(&flags, 0, sizeof flags);
    flags.work[PE_RE_WORK_STAGE] = 3, flags.work[PE_RE_WORK_ROOM] = 0x0a;
    pe_re_scd_run(logic, &flags, &host, &run);
    w[0] = 1, w[PE_RE_MEMBER_ID] = 0x23, w[PE_RE_MEMBER_CDIR_Y] = 0x100, w[PE_RE_MEMBER_SCE_FREE0] = 1;
    pe_re_scd_tick(logic, &flags, &host, &run);   /* latch the entrance command */
    for (int i = 0; i < 0x46; i++) pe_re_scd_tick(logic, &flags, &host, &run);   /* frames 0 to 0x45 */
    CHECK(w[PE_RE_MEMBER_POS_X] == 19 * 0x45 && w[PE_RE_MEMBER_POS_Z] == 46 * 0x45);   /* 50 turned by 0x100 */
    for (int i = 0; i < 90 - 0x46; i++) pe_re_scd_tick(logic, &flags, &host, &run);
    CHECK(w[PE_RE_MEMBER_POS_X] == 19 * 88 && w[PE_RE_MEMBER_POS_Z] == -0x52DC && run.em_routine[0].step == 2);
    free(logic);
}

/* Sce_em_set (SCE2.C) on a work's neck and route: the new work keeps no neck turn from the one it
 * replaces; a scene enemy (Type 0x4000) and the partner (Spl_Init) hold their heads with the body's yaw
 * locked, the partner at 0x60 a frame; the partner's Root_ck_cnt starts at her work number, 1. */
static void test_em_set_neck(void) {
    const uint8_t code[] = {
        0x41, 5, 2, 0, 0, 0, 0, 0, 0x22, 0x11,                                                      /* enemy 0's neck traces the partner */
        0x44, 0, 0, 0x10, 0, 0, 0, 0, 0, 0xff, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,                  /* enemy 0 set again */
        0x44, 0, 0, 0x10, 0, 0, 0, 0, 0, 0xff, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,                  /* enemy 0 set again */
        0x44, 0, 1, 0x10, 0, 0x40, 0, 0, 0, 0xff, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,               /* enemy 1, Type 0x4000 */
        0x44, 0, 0xff, 0x50, 0, 0, 0, 0, 0, 0xff, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0                /* the partner */
    };
    PeImpRoomLogic *room = script_room(code, sizeof code);
    CHECK(room);
    if (!room) return;
    PeReFlags flags = {0};
    static PeReScdRun run;
    memset(&run, 0, sizeof run);
    pe_re_scd_run(room, &flags, NULL, &run);
    CHECK(run.em_generation[0] == 2 && run.em_generation[1] == 1 && !run.em_generation[2]);
    const PeReLooks *lk = &run.looks;
    CHECK(!lk->neck[2].set && lk->neck[2].flags == 0);
    CHECK(lk->neck[3].set && lk->neck[3].flags == (2 | 0x10 | 0x80) && lk->neck[3].attr == 0);
    CHECK(lk->neck[1].set && lk->neck[1].flags == (2 | 0x10 | 0x80) && lk->neck[1].attr == 0x6060);
    CHECK(run.partner_route_cnt == 1 && !run.partner_way_set);
    free(room);
    printf("ok: a new work's neck and the partner's route count\n");
}

/* Sce_em_set (SCE2.C): Em_no + 2 is the work, so Em_no 0xFF is the partner's (work 1), with the
 * fields the game gives a new work; a zone on G.pEnemy[n] (Super 0xC0 | n) goes with work n itself. */
static void test_partner_em_set(void) {
    const uint8_t code[] = {
        0x44, 0, 0xff, 0x50, 0, 0, 1, 0, 0, 0xff, 0xd2, 0x04, 0, 0, 0x2e, 0xfb, 0, 0x04, 0, 0, 0, 0,   /* partner: x 1234, z -1234, floor 1 */
        0x44, 0, 0, 0x10, 0, 0, 0, 0, 0, 0xff, 0x10, 0, 0, 0, 0x20, 0, 0, 0, 0, 0, 0, 0                /* enemy 0: x 16, z 32 */
    };
    PeImpRoomLogic *room = script_room(code, sizeof code);
    CHECK(room);
    if (!room) return;
    PeReFlags flags = {0};
    static PeReScdRun run;
    memset(&run, 0, sizeof run);
    pe_re_scd_run(room, &flags, NULL, &run);
    const int16_t *p = run.works[1], *e = run.works[2];
    CHECK(p[0] == 1 && p[PE_RE_MEMBER_ID] == 0x50 && p[PE_RE_MEMBER_POS_X] == 1234 && p[PE_RE_MEMBER_POS_Z] == -1234);
    CHECK(p[PE_RE_MEMBER_NFLOOR] == 1 && p[PE_RE2_MEMBER_GROUND] == -1800 && p[PE_RE_MEMBER_CDIR_Y] == 0x400);
    CHECK(p[PE_RE2_MEMBER_AT_H] == 0x5FA && p[PE_RE2_MEMBER_SCA_OLD_X] == 1234 && p[PE_RE2_MEMBER_PARTS0_POS_Y] == 0x1000);
    CHECK(e[0] == 1 && e[PE_RE_MEMBER_ID] == 0x10 && e[PE_RE_MEMBER_POS_X] == 16 && e[PE_RE_MEMBER_POS_Z] == 32);
    PeImpZone z = {0}, placed;
    z.super = 0xC1;                                         /* on G.pEnemy[1]: the partner */
    for (int c = 0; c < 4; c++) z.x[c] = (int16_t)(c * 10), z.z[c] = 5;
    CHECK(!pe_re_zone_placed(&run, &z, &placed) && placed.x[2] == 1254 && placed.z[0] == -1229);
    z.super = 0xC2;                                         /* G.pEnemy[2]: enemy 0 */
    CHECK(!pe_re_zone_placed(&run, &z, &placed) && placed.x[1] == 26 && placed.z[3] == 37);
    z.super = 0xC3;                                         /* G.pEnemy[3]: no enemy 1 here */
    CHECK(pe_re_zone_placed(&run, &z, &placed));
    free(room);
    printf("ok: partner em_set and enemy-borne zones\n");
}

static void test_music_table_script(void)
{
    const uint8_t rdt[] = {
        [8 + 17 * 4] = 100,
        [100] = 4, 0, 6, 0,
        0x01, 0,
        0x57, 0, 0x09, 0x01, 0x1e, 0x07, 0x40, 0x80,
        0x57, 0, 0xff, 0x01, 0xff, 0x00, 0, 0,
        0x01, 0
    };
    PeImpLogicBuilder *builder = pe_imp_logic_begin(PE_IMP_RE2, 0, 0, 0);
    CHECK(builder);
    if (!builder) return;
    CHECK(!pe_imp_logic_add(builder, PE_IMP_LOGIC_RDT0, 1, rdt, sizeof rdt));
    PeImpRoomLogic *logic = pe_imp_logic_finish(builder);
    CHECK(logic);
    if (!logic) return;
    PeReFlags flags = {0};
    PeReScdRun run;
    MusicTableWrite write = {0};
    const PeReScdHost host = {.ctx = &write, .set_room_bgm = capture_music_table};
    pe_re_scd_run(logic, &flags, &host, &run);
    pe_re_scd_tick(logic, &flags, &host, &run);
    CHECK(write.count == 1 && write.stage == 0 && write.room == 9 && write.cue == 0x875e);
    CHECK(run.skipped_by_op[0x57] == 1);
    CHECK(pe_re2_bgm_room_index(6, 7) == 141 && pe_re2_bgm_room_index(6, 8) == -1);
    free(logic);
}

static unsigned routed_rounds;
static unsigned weapon_grants;
static int weapon_bag_full;

static int route_test_weapon(const char *game, uint16_t item, unsigned count) {
    if (strcmp(game, "re2") || item != 0x07) return 0;
    if (count != 5 || weapon_bag_full) return -1;
    weapon_grants++;
    return 1;
}

static int route_test_pickup(const char *game, uint16_t item, unsigned count) {
    if (strcmp(game, "re2") || item != 0x14) return 0;
    if (count > 999 - routed_rounds) return -1;
    routed_rounds += count;
    return 1;
}

/* A host's ammo route as the PE1 host's: the preset's carry cap (pe_re_ammo_fits) before PE's 999. */
static int capped_rounds;
static int route_test_capped(const char *game, uint16_t item, unsigned count) {
    if (item != 0x14) return 0;
    if (!pe_re_ammo_fits(game, item, capped_rounds, count)) return PE_RE_ROUTE_CAPPED;
    capped_rounds += (int)count;
    return 1;
}

/* Pocket ammo moves into the reserve whole, when it fits; other items stay. */
/* Sce_Item_get as STATUS.C Set_item: its own slot every time, the count as given, a two-slot weapon
 * first; Keep_Item_ck finds a slot whatever its count, or an RE gun the host carries */
static void test_item_get(void) {
    PeReProgress p;
    memset(&p, 0, sizeof p);
    p.slot_width = pe_re_item_rules_re2.slot_width;          /* RE2's two-slot weapons and files */
    CHECK(!pe_re_get(&p, 0x14, 15) && !pe_re_get(&p, 0x14, 15) && p.held == 2);   /* never joins */
    CHECK(p.pocket[1].count == 15 && pe_re_slots_used(&p) == 2);
    CHECK(!pe_re_get(&p, 0x30, 0) && p.held == 3 && !pe_re_has(&p, 0x30) && pe_re_carries(&p, 0x30));
    CHECK(!pe_re_get(&p, 0x0F, 300) && p.pocket[0].item == 0x0F && p.pocket[0].count == 44);   /* a byte */
    CHECK(p.pocket[1].item == 0x14 && pe_re_slots_used(&p) == 5);
    CHECK(!pe_re_get(&p, 0x31, 1) && !pe_re_get(&p, 0x32, 1) && pe_re_slots_used(&p) == 7);
    CHECK(pe_re_get(&p, 0x10, 1) < 0 && !pe_re_get(&p, 0x33, 1) && pe_re_get(&p, 0x34, 1) < 0);   /* full */
    CHECK(pe_re_give(&p, 0x0E, 1) < 0);                     /* a room's pickup counts two for it too */
    CHECK(!pe_re_carries(&p, 0x09));
    p.weapons[3].item = 0x09;
    CHECK(pe_re_carries(&p, 0x09) && !pe_re_carries(&p, 0));
}

/* STATUS.C: the case holds 8 until Item_flg 0x3F (the Side Pack) and 10 after. Every way an item comes in (a
 * room's pickup, a script's grant) asks the session's game for its case size, and the flag rides in the save. */
static int twelve_slots(const PeReProgress *p, unsigned player) { (void)p, (void)player; return 12; }

static void test_side_pack(void) {
    static PeReProgress p;
    memset(&p, 0, sizeof p);
    p.slot_width = pe_re_item_rules_re2.slot_width;
    p.pocket_slots = pe_re_item_rules_re2.pocket_slots;
    CHECK(pe_re_pocket_capacity(&p) == PE_RE2_POCKET_SLOTS);
    for (uint16_t it = 0x30; it < 0x30 + PE_RE2_POCKET_SLOTS; it++) CHECK(!pe_re_give(&p, it, 1));
    CHECK(pe_re_give(&p, 0x40, 1) < 0 && pe_re_get(&p, 0x41, 1) < 0 && p.held == PE_RE2_POCKET_SLOTS);
    pe_re_flag_set(&p.flags, PE_RE_FG_ITEM, PE_RE2_SIDE_PACK_FLAG, 1);   /* the Side Pack chosen */
    CHECK(pe_re_pocket_capacity(&p) == PE_RE2_POCKET_SIDE_PACK);
    CHECK(!pe_re_give(&p, 0x40, 1) && !pe_re_get(&p, 0x41, 1) && p.held == PE_RE2_POCKET_SIDE_PACK);
    CHECK(pe_re_give(&p, 0x42, 1) < 0 && pe_re_get(&p, 0x43, 1) < 0);       /* 10 is full */
    {   /* another game's bigger case goes through the same path */
        static PeReProgress big;
        memset(&big, 0, sizeof big);
        big.pocket_slots = twelve_slots;
        for (uint16_t it = 1; it <= 12; it++) CHECK(!pe_re_get(&big, it, 1));
        CHECK(pe_re_give(&big, 13, 1) < 0 && big.held == 12);
        big.pocket_slots = NULL;                                                 /* no game hook: RE-Play's 8 */
        CHECK(pe_re_pocket_capacity(&big) == PE_RE_POCKET_SLOTS);
    }
    {   /* saved and loaded: the flag and all ten come back */
        static PeReSession s;
        static uint8_t bytes[PE_RE_SAVE_SIZE];
        PeReSaved saved;
        memset(&s, 0, sizeof s);
        s.game = pe_re_game_named("re2");
        s.progress = p;
        pe_re_save_encode(&s, 1, bytes);
        CHECK(!pe_re_save_decode(bytes, &saved) && saved.progress.held == PE_RE2_POCKET_SIDE_PACK);
        CHECK(pe_re_flag(&saved.progress.flags, PE_RE_FG_ITEM, PE_RE2_SIDE_PACK_FLAG));
        saved.progress.pocket_slots = pe_re_item_rules_re2.pocket_slots;     /* what a resume puts back */
        CHECK(pe_re_pocket_capacity(&saved.progress) == PE_RE2_POCKET_SIDE_PACK);
    }
    printf("ok: the Side Pack makes the case 10, any game's case size goes through give and get, and it saves\n");
}

/* SCE1.C Weapon_chg and SCE2.C Sce_Item_cmp: a weapon not carried, or Id 0, leaves Equip_item_no with no
 * pocket slot (0xFF, 0x80), so the count the check reads is 0 until the player picks a weapon. */
static PeImpRoomLogic *weapon_room(void) {
    static uint8_t rdt[300];
    memset(rdt, 0, sizeof rdt);
    rdt[8 + 17 * 4] = 100;
    int at = 104;
    const uint8_t seven[] = { 0x81, 0, 7 }, none[] = { 0x81, 0, 0 };
    const uint8_t chg_held[] = { 0x5A, 0x07 }, chg_gone[] = { 0x5A, 0x09 }, chg_off[] = { 0x5A, 0 };
    const uint8_t frame[] = { 0x09, 0x0A, 1, 0 };                  /* a frame on: the session's host */
    memcpy(rdt + at, frame, 4), at += 4;
    memcpy(rdt + at, chg_held, 2), at += 2;
    put_if(rdt, &at, seven, 3, 0x50);
    memcpy(rdt + at, chg_gone, 2), at += 2;
    put_if(rdt, &at, none, 3, 0x51);
    memcpy(rdt + at, chg_held, 2), at += 2;
    put_if(rdt, &at, seven, 3, 0x52);
    memcpy(rdt + at, chg_off, 2), at += 2;
    put_if(rdt, &at, none, 3, 0x53);
    rdt[at++] = 0x01, rdt[at++] = 0;
    rdt[100] = 4, rdt[102] = (uint8_t)(at - 100);
    rdt[at++] = 0x01, rdt[at++] = 0;
    PeImpLogicBuilder *builder = pe_imp_logic_begin(PE_IMP_RE2, 0, 0, 0);
    if (!builder) return NULL;
    if (pe_imp_logic_add(builder, PE_IMP_LOGIC_RDT0, 1, rdt, (uint32_t)at)) return NULL;
    return pe_imp_logic_finish(builder);
}

static void test_weapon_chg_slot(void) {
    PeImpRoomLogic *room = weapon_room();
    CHECK(room);
    if (!room) return;
    static PeReSession s;
    memset(&s, 0, sizeof s);
    s.game = pe_re_game_named("re2");
    s.logic = room;
    s.progress.weapons[0].item = 0x07, s.progress.weapons[0].loaded = 7;
    pe_re_scd_run(room, &s.progress.flags, NULL, &s.run);
    for (int i = 0; i < 4; i++) pe_re_session_tick(&s);
    for (unsigned f = 0x50; f <= 0x53; f++) CHECK(pe_re_flag(&s.progress.flags, 4, f));
    CHECK(!s.progress.equipped_weapon && s.unheld_over == 1);
    free(room);
    printf("ok: Weapon_chg to a weapon not carried leaves Sce_Item_cmp counting 0\n");
}

/* DOOR.C DoorSort's attr2 0x2000: each triangle squeezes its corners' z by Sce_work[0] / 256 in place,
 * so a shared corner is squeezed once for every triangle it is in, and again the next frame. */
/* SND.C Snd_se_stad keys each tone at its lowest note with its own fine tune, at its VAB volume */
static void test_se_tones(void) {
    static uint8_t vh[0x820 + 2 * 512];
    memset(vh, 0, sizeof vh);
    memcpy(vh, "pBAV", 4);
    vh[22] = 9;                                            /* 9 waves */
    uint8_t *t = vh + 0x820 + 1 * 512 + 2 * 32;            /* program 1, tone 2 */
    t[2] = 100, t[4] = 60, t[5] = 7, t[6] = 55, t[22] = 4;
    t += 32;                                               /* tone 3: the extra tone */
    t[2] = 0x7F, t[4] = 60, t[5] = 0, t[6] = 72, t[22] = 5;
    const uint8_t edt[8] = {0xFF, 0xFF, 0xFF, 0xFF, 0x00, 0x01, 0x20, 0x20};   /* se 1: program 1, tone 2, one extra */
    PeReSeTone tones[8];
    CHECK(pe_re_se_tones(edt, sizeof edt, 0, vh, sizeof vh, tones) == 0);
    CHECK(pe_re_se_tones(edt, sizeof edt, 1, vh, sizeof vh, tones) == 2);
    CHECK(tones[0].wave == 4 && tones[0].vol == 100 && tones[0].semis == -5);
    CHECK(tones[1].wave == 5 && tones[1].vol == 127 && tones[1].semis == 12);
    uint8_t waves[8];
    CHECK(pe_re_se_waves(edt, sizeof edt, 1, vh, sizeof vh, waves) == 2 && waves[0] == 4 && waves[1] == 5);
    printf("ok: SE tones keep their volume and note\n");
}

static void test_sound_3d(void) {
    /* Tables found in the game's program by length, sum and hash, never copied in */
    static uint8_t exe[1000];
    for (unsigned i = 0; i < sizeof exe; i++) exe[i] = (uint8_t)(i * 37 + 11);
    uint8_t want[32];
    for (unsigned i = 0; i < sizeof want; i++) want[i] = (uint8_t)(200 - i * 3);
    memcpy(exe + 333, want, sizeof want);
    uint32_t sum = 0;
    for (unsigned i = 0; i < sizeof want; i++) sum += want[i];
    memcpy(exe + 100, want, sizeof want);                 /* a decoy: same sum, other bytes */
    exe[100] += 1, exe[101] -= 1;
    CHECK(pe_re2_find_table(exe, sizeof exe, sizeof want, sum, pe_re2_fnv64(want, sizeof want)) == 333);
    CHECK(pe_re2_find_table(exe, sizeof exe, sizeof want, sum + 1, pe_re2_fnv64(want, sizeof want)) < 0);

    /* Direction_ck: straight along an axis, a corner, and the slope cut towards zero */
    CHECK(pe_re_scd_direction(0, 0, 0, 5) == 0xC00 && pe_re_scd_direction(0, 0, 0, -5) == 0x400);
    CHECK(pe_re_scd_direction(0, 0, 10, 0) == 0 && pe_re_scd_direction(0, 0, -10, 0) == 0x800);
    CHECK(pe_re_scd_direction(0, 0, 10, 10) == 0xE00);
    CHECK(pe_re_scd_direction(0, 0, 3, 1) == 0x1000 - 210 && pe_re_scd_direction(0, 0, -3, -1) == 0x800 - 210);

    /* Snd_se_3D on made-up tables: one side drops by the angle, both by the distance */
    PeReExeTables t;
    memset(&t, 0, sizeof t);
    for (unsigned i = 0; i < sizeof t.lrvt; i++) t.lrvt[i] = (uint8_t)(i / 2);
    t.panvt[4] = 5;
    t.have_sound = 1;
    const int32_t eye[3] = {0, 0, 0}, ahead[3] = {0, 0, 1000};
    const int32_t side_a[3] = {1000, 0, 0}, side_b[3] = {-1000, 0, 0};
    uint8_t l, r;
    pe_re_scd_sound_3d(&t, NULL, eye, ahead, ahead, 1, &l, &r);
    CHECK(l == 122 && r == 122);
    pe_re_scd_sound_3d(&t, NULL, eye, ahead, side_a, 1, &l, &r);
    CHECK(l == 59 && r == 122);
    pe_re_scd_sound_3d(&t, NULL, eye, ahead, side_b, 1, &l, &r);
    CHECK(l == 122 && r == 59);
    pe_re_scd_sound_3d(NULL, NULL, eye, ahead, side_a, 1, &l, &r);
    CHECK(l == 127 && r == 127);

    /* a sound wall (0x8400) between the camera and above the sound: both sides at 65% unless flag 2 */
    static PeRe2RoomCollision room;
    memset(&room, 0, sizeof room);
    room.count = 1;
    room.entries[0] = (PeRe2Collider){.x0 = -500, .z0 = -100, .x1 = 500, .z1 = 100, .shape = 0,
                                      .type = 1 << 6, .floors = 1, .id = 0x8400};
    const int32_t high_eye[3] = {0, -1000, -1000};
    pe_re_scd_sound_3d(&t, &room, high_eye, ahead, ahead, 1, &l, &r);
    CHECK(l == 82 && r == 82);
    pe_re_scd_sound_3d(&t, &room, high_eye, ahead, ahead, 2, &l, &r);
    CHECK(l == 127 && r == 127);
    printf("ok: placed sounds follow the camera, distance and walls\n");
}

/* With the disc: Capcom's sound and water tables found in its program by their fingerprints */
static void test_disc_exe_tables(void) {
    PeImpRoomLogic *l = NULL;
    char why[120] = "";
    const int missing = pe_imp_catalog_roomlogic(s_store, "re2:" PE_IMP_EXE_TABLES_ID, &l, why, sizeof why) || !l;
    CHECK(!missing);
    if (missing) {
        printf("FAIL: none of RE2's tables were found in this disc's program (%s)\n", why);
        return;
    }
    static const struct { uint32_t tag, len; const char *name; } want[] = {
        {PE_IMP_EXE_LRVT, 129, "LRVT (placed sounds, side volume)"},
        {PE_IMP_EXE_PANV, 128, "PANVT (placed sounds, distance)"},
        {PE_IMP_EXE_DIVP, 104, "Div_prim_coord (water strips)"},
    };
    for (unsigned i = 0; i < 3; i++) {
        uint32_t n = 0;
        const int found = pe_imp_logic_section(l, want[i].tag, NULL, &n) && n >= want[i].len;
        CHECK(found);
        printf("%s %s\n", found ? "ok: found" : "FAIL: not found:", want[i].name);
    }
    free(l);
}

/* Every sound a room can ask its own bank for: each entry of its table, and each floor's steps, on either character's disc */
/* Can the field audio play this catalogued sound? It must load, and fit pe_assets.c's play_voice:
 * 8000..48000 Hz, ten seconds at most. */
static int sound_playable(const char *id, char *what, size_t n) {
    PeImpSound *snd = NULL;
    char why[160] = "";
    if (pe_imp_catalog_sound(s_store, id, &snd, why, sizeof why) || !snd) { snprintf(what, n, "can't be read: %s", why); return 0; }
    const int ok = snd->frames && snd->rate >= 8000 && snd->rate <= 48000 && snd->frames <= snd->rate * 10;
    snprintf(what, n, "%u Hz, %u frames", (unsigned)snd->rate, (unsigned)snd->frames);
    free(snd);
    return ok;
}

static void test_disc_room_sounds(void) {
    PeImpAsset *assets = NULL;
    static PeReProgress fresh;
    const int nassets = pe_imp_catalog_assets(s_store, "re2", &assets);
    CHECK(nassets > 0 && assets != NULL);
    int bank_rooms = 0, entries = 0, entries_lost = 0, unplayable = 0, floors = 0, steps = 0, steps_silent = 0, steps_lost = 0;
    for (uint32_t pl = 0; pl < 2; pl++)
        for (uint32_t st = 0; st < 7; st++)
            for (uint32_t rm = 0; rm < 64; rm++) {
                char lid[PE_IMP_ID_MAX], sid[64];
                PeImpRoomLogic *rl = NULL;
                pe_re_logic_id("re2", st, rm, pl, lid, sizeof lid);
                if (pe_imp_catalog_roomlogic(s_store, lid, &rl, NULL, 0)) continue;
                uint32_t size = 0, eo, el, vo, vl, fo, fl;
                const uint8_t *rdt = pe_imp_logic_section(rl, PE_IMP_LOGIC_RDT0, NULL, &size);
                if (!rdt || pe_imp_rdt_section(rdt, size, 0, &eo, &el) || pe_imp_rdt_section(rdt, size, 1, &vo, &vl)) {
                    free(rl);
                    continue;
                }
                bank_rooms++;
                PeReSeTone t[8];
                for (unsigned se = 0; se < 48; se++) {
                    const unsigned nt = pe_re_se_tones(rdt + eo, el, se, rdt + vo, vl, t);
                    for (unsigned k = 0; k < nt; k++) {
                        snprintf(sid, sizeof sid, "re2:sound/room%x%02x%u/wave%02u", st + 1, rm, pl, t[k].wave);
                        entries++;
                        char what[200];
                        if (!has_catalog_asset(assets, nassets, sid)) {
                            if (entries_lost++ < 10) printf("  missing: %s (room SE %u)\n", sid, se);
                        } else if (!sound_playable(sid, what, sizeof what)) {
                            if (unplayable++ < 10) printf("  can't play: %s (room SE %u): %s\n", sid, se, what);
                        }
                    }
                }
                static PeReScdRun run;
                memset(&fresh, 0, sizeof fresh);
                pe_re_scd_run(rl, &fresh.flags, NULL, &run);
                const unsigned nf = !pe_imp_rdt_section(rdt, size, 11, &fo, &fl) && fl >= 2 ? rdt[fo] | rdt[fo + 1] << 8 : 0;
                for (unsigned i = 0; i < nf && 2 + (i + 1) * 12 <= fl; i++) {
                    const uint8_t *rec = rdt + fo + 2 + i * 12;
                    const int32_t at[3] = {(int16_t)(rec[0] | rec[1] << 8) + (rec[4] | rec[5] << 8) / 2, 0,
                                           (int16_t)(rec[2] | rec[3] << 8) + (rec[6] | rec[7] << 8) / 2};
                    floors++;
                    for (int running = 0; running < 2; running++) {
                        run.sound_count = 0;
                        steps++;
                        if (!pe_re_scd_walk_sound(rl, &fresh.flags, NULL, &run, at, rec[10] & 0x7F, running, 0)) {
                            steps_silent++;
                            continue;
                        }
                        snprintf(sid, sizeof sid, "re2:sound/room%x%02x%u/wave%02u", st + 1, rm, pl, run.sound_cues[0]);
                        if (!has_catalog_asset(assets, nassets, sid)) {
                            if (steps_lost++ < 10) printf("  missing: %s (a step)\n", sid);
                        }
                    }
                }
                free(rl);
            }
    printf("RE2 room banks: %d rooms, %d sounds (%d missing, %d unplayable); %d floors, %d steps (%d with no sound in the room's "
           "bank, %d missing)\n", bank_rooms, entries, entries_lost, unplayable, floors, steps, steps_silent, steps_lost);
    CHECK(bank_rooms >= 100 && entries > 0 && floors > 0 && steps > steps_silent * 2);
    CHECK(entries_lost == 0 && steps_lost == 0 && unplayable == 0);
    free(assets);
}

static void test_weapon_look_id(void) {
    char id[48];
    CHECK(!pe_re_weapon_look_id("re2", 0, 0x07, 0, id, sizeof id) && !strcmp(id, "re2:weapon/pl00w07"));
    CHECK(!pe_re_weapon_look_id("re2", 1, 0x0E, 0, id, sizeof id) && !strcmp(id, "re2:weapon/pl01w0e"));
    CHECK(!pe_re_weapon_look_id("re2", 12, 0x02, 0, id, sizeof id) && !strcmp(id, "re2:weapon/pl0cw02"));
    CHECK(!pe_re_weapon_look_id("re2", 0, 0x09, 0x19, id, sizeof id) && !strcmp(id, "re2:weapon/pl00w0a"));
    CHECK(!pe_re_weapon_look_id("re2", 1, 0x09, 0x1A, id, sizeof id) && !strcmp(id, "re2:weapon/pl01w0b"));
    CHECK(!pe_re_weapon_look_id("re2", 0, 0x09, 0x18, id, sizeof id) && !strcmp(id, "re2:weapon/pl00w09"));
    CHECK(pe_re_weapon_look_id("re2", 0, 0, 0, id, sizeof id) && !id[0]);
    CHECK(pe_re_weapon_look_id("re3", 0, 0x07, 0, id, sizeof id) && !id[0]);
    CHECK(pe_re_weapon_melee("re2", 0x01) && !pe_re_weapon_melee("re2", 0x02) && !pe_re_weapon_melee("re3", 0x01));
    printf("ok: RE2's own weapon model for the weapon in hand\n");
}

static void test_door_squeeze(void) {
    PeImpFace tri[2];
    memset(tri, 0, sizeof tri);
    const int16_t a[3] = {0, 0, 100}, b[3] = {10, 0, 100}, c[3] = {0, 10, -3}, d[3] = {10, 10, 100};
    memcpy(tri[0].v[0], a, 6), memcpy(tri[0].v[1], b, 6), memcpy(tri[0].v[2], c, 6);
    memcpy(tri[1].v[0], b, 6), memcpy(tri[1].v[1], d, 6), memcpy(tri[1].v[2], c, 6);
    PeImpPart part = {.tri = tri, .tris = 2};
    pe_re_door_squeeze(&part, 256);
    CHECK(tri[0].v[0][2] == 100 && tri[0].v[2][2] == -3);         /* 256: as it was */
    pe_re_door_squeeze(&part, 128);
    CHECK(tri[0].v[0][2] == 50 && tri[1].v[1][2] == 50);           /* in one triangle: once */
    CHECK(tri[0].v[1][2] == 25 && tri[1].v[0][2] == 25);           /* shared: twice */
    CHECK(tri[0].v[2][2] == -1 && tri[1].v[2][2] == -1);           /* -3 -> -2 -> -1, rounded down */
    pe_re_door_squeeze(&part, 128);
    CHECK(tri[0].v[0][2] == 25 && tri[0].v[1][2] == 6 && tri[1].v[2][2] == -1);   /* it builds up */
    CHECK(tri[0].v[0][0] == 0 && tri[1].v[1][1] == 10);            /* x and y kept */
    printf("ok: a door model's attr2 0x2000 squeezes its depth each frame as DoorSort does\n");
}

static void test_move_pocket_ammo(void) {
    PeReProgress p = {0};
    CHECK(!pe_re_give(&p, 0x14, 15) && !pe_re_give(&p, 0x1D, 36) && !pe_re_give(&p, 0x5A, 1));
    routed_rounds = 990;
    CHECK(pe_re_move_ammo(&p, "re2", route_test_pickup) == 0 && pe_re_has(&p, 0x14));   /* no room yet */
    routed_rounds = 0;
    CHECK(pe_re_move_ammo(&p, "re2", route_test_pickup) == 1 && routed_rounds == 15);
    CHECK(!pe_re_has(&p, 0x14) && pe_re_has(&p, 0x1D) && pe_re_has(&p, 0x5A) && p.held == 2);
    CHECK(pe_re_move_ammo(&p, "re2", NULL) == 0);
}

static int s_mock_movie_on, s_mock_draw_calls;
static int mock_title_movie_start(const char *asset) { (void)asset; s_mock_movie_on = 1; return 1; }
static int mock_title_movie_tick(uint8_t *rgb, unsigned dt) { (void)rgb; (void)dt; return s_mock_movie_on; }
static void mock_title_movie_stop(void) { s_mock_movie_on = 0; }
static void mock_title_draw(const uint8_t *rgb, int y, int h) { (void)rgb; (void)y; (void)h; s_mock_draw_calls++; }
static int mock_title_snap(uint8_t *rgb) { memset(rgb, 0x22, RE_TITLE_W * RE_TITLE_H * 3); return 1; }

/* The title's Easy and arrange game (STATUS.C Status_init, the EMxx life tables) */
static unsigned s_routed_item, s_routed_count;
static int route_gatling(const char *game, uint16_t item, unsigned count) {
    (void)game;
    if (item != 0x12 && item != 0x11) return 0;
    s_routed_item = item, s_routed_count = count;
    return 1;
}

static void test_new_game_modes(void) {
    static PeReSession s;
    memset(&s, 0, sizeof s);
    s.game = pe_re_game_named("re2");
    s.progress.slot_width = pe_re_item_rules_re2.slot_width;
    CHECK(pe_re_session_life_percent(&s, 0x10) == 100);
    pe_re_session_new_game_mode(&s, 0);                    /* Normal: no flags, the handgun in the box only */
    CHECK(!pe_re_flag(&s.progress.flags, PE_RE_FG_SYSTEM, PE_RE_SYS_EASY_MODE) && !s.progress.held &&
          s.progress.boxed == 1 && s.progress.box[0].item == 0x02 && s.progress.box[0].count == 18 &&
          !s.progress.equipped_weapon);
    memset(&s, 0, sizeof s);
    s.game = pe_re_game_named("re2");
    s.player = 1;
    pe_re_session_new_game_mode(&s, 0);                    /* Claire's, with her 13 */
    CHECK(s.progress.boxed == 1 && s.progress.box[0].item == 0x03 && s.progress.box[0].count == 13);
    memset(&s, 0, sizeof s);
    s.game = pe_re_game_named("re2");
    s.progress.slot_width = pe_re_item_rules_re2.slot_width;
    pe_re_session_new_game_mode(&s, PE_RE_MODE_EASY);
    CHECK(pe_re_flag(&s.progress.flags, PE_RE_FG_SYSTEM, PE_RE_SYS_EASY_MODE) &&
          pe_re_flag(&s.progress.flags, PE_RE_FG_STATUS, PE_RE_STAT_EASY_MODE) &&
          !pe_re_flag(&s.progress.flags, PE_RE_FG_SYSTEM, PE_RE_SYS_ARRANGE));
    CHECK(s.progress.held == 2 && s.progress.pocket[0].item == 0x14 && s.progress.pocket[0].count == 120);
    CHECK(s.progress.pocket[1].item == PE_RE2_HINTS_LEON && pe_re_slots_used(&s.progress) == 1);   /* a file takes no slot */
    CHECK(s.progress.boxed == 4 && s.progress.box[2].item == 0x23);
    CHECK(s.progress.box[3].item == 0x02 && s.progress.box[3].count == 18);   /* Leon's handgun waits, loaded 18 */
    CHECK(!s.progress.weapons[0].item && !s.progress.equipped_weapon);         /* Aya's own stays in hand */
    CHECK(pe_re_session_life_percent(&s, 0x10) == 72 && pe_re_session_life_percent(&s, 0x36) == 67 &&
          pe_re_session_life_percent(&s, 0x21) == 100);

    memset(&s, 0, sizeof s);
    s.game = pe_re_game_named("re2");
    s.player = 1;
    s.progress.slot_width = pe_re_item_rules_re2.slot_width;
    pe_re_session_new_game_mode(&s, PE_RE_MODE_ARRANGE);
    CHECK(pe_re_flag(&s.progress.flags, PE_RE_FG_SYSTEM, PE_RE_SYS_EASY_MODE) &&
          pe_re_flag(&s.progress.flags, PE_RE_FG_SYSTEM, PE_RE_SYS_ARRANGE));
    CHECK(s.progress.held == 1 && s.progress.pocket[0].item == PE_RE2_HINTS_CLAIRE && pe_re_slots_used(&s.progress) == 0);
    CHECK(s.progress.weapons[0].item == 0x0F && s.progress.weapons[0].loaded == 0xFF &&
          s.progress.equipped_weapon == 0x0F);
    CHECK(s.progress.box[0].count == 0xFF && s.progress.box[4].count == 0xFF);           /* endless */
    CHECK(s.progress.boxed == 8 && s.progress.box[0].item == 0x12 && s.progress.box[4].item == 0x11 &&
          s.progress.box[5].item == 0x01 && s.progress.box[6].item == 0x03 && s.progress.box[6].count == 13 &&
          s.progress.box[7].item == 0x14);
    { int handguns = 0; for (unsigned i = 0; i < s.progress.boxed; i++) handguns += s.progress.box[i].item == 0x03;
      CHECK(handguns == 1); }                                              /* Arrange's own, not given twice */
    /* taking the Gatling Gun out goes to the host's guns, the knife to the pocket */
    CHECK(!pe_re_box_take_routed(&s.progress, 0, "re2", route_gatling) && s_routed_item == 0x12 &&
          s_routed_count == 0xFF && s.progress.boxed == 7 && s.progress.held == 1);
    CHECK(!pe_re_box_take_routed(&s.progress, 4, "re2", route_gatling) && s.progress.held == 2 &&
          s.progress.pocket[1].item == 0x01);
}

static void test_title_switcher(void) {
    PeReTitle t;
    ReHost host = {
        .struct_size = sizeof host,
        .title_draw_rgb24 = mock_title_draw,
        .title_snapshot_native = mock_title_snap,
        .title_movie_start = mock_title_movie_start,
        .title_movie_tick = mock_title_movie_tick,
        .title_movie_stop = mock_title_movie_stop,
    };
    s_mock_movie_on = 0;
    s_mock_draw_calls = 0;
    pe_re_title_init(&t);
    pe_re_title_clear_games(&t);
    CHECK(pe_re_title_add_known(&t, "re2", 1) == 1);
    CHECK(pe_re_title_add_known(&t, "re3", 0) == 1);
    CHECK(t.game_count == 3); /* the host game, RE2, RE3 */
    CHECK(!strcmp(t.games[0].id, "host") && !strcmp(t.games[0].label, "HOST GAME"));   /* no ReHostGame */
    {
        PeReTitle named;
        const ReHostGame game = {.id = "pe2", .label = "SECOND HOST", .name = "Second Host", .accent = {1, 2, 3}};
        pe_re_title_init(&named);
        pe_re_title_set_host_game(&named, &game);
        pe_re_title_clear_games(&named);
        CHECK(named.game_count == 1 && !strcmp(named.games[0].id, "pe2") && !strcmp(named.games[0].label, "SECOND HOST"));
        CHECK(named.games[0].accent[2] == 3 && !strcmp(named.host_game.crossover, "CROSSOVER"));
        pe_re_title_shutdown(&named);
    }

    /* 1. Browse without committing; cancel with Circle must suppress native until Circle is released. */
    ReHostTitleEvent ev = {.stage = 1, .menu_ready = 1, .buttons = RE_TITLE_RIGHT, .dt_ms = 33};
    pe_re_title_event(&t, &host, &ev);
    CHECK(t.state == RE_TITLE_STATE_BROWSE_SWITCHER && t.browse_game == 1 && ev.suppress_native == 1);

    ev = (ReHostTitleEvent){.stage = 1, .menu_ready = 1, .buttons = RE_TITLE_CIRCLE, .dt_ms = 33};
    pe_re_title_event(&t, &host, &ev);
    CHECK(t.state == RE_TITLE_STATE_NATIVE && t.active_game == 0 && ev.suppress_native == 1);
    /* While Circle is still held on the next frame, PE native input remains suppressed! */
    ev = (ReHostTitleEvent){.stage = 1, .menu_ready = 1, .buttons = RE_TITLE_CIRCLE, .dt_ms = 33};
    pe_re_title_event(&t, &host, &ev);
    CHECK(ev.suppress_native == 1);
    /* Once released, PE native regains control cleanly. */
    ev = (ReHostTitleEvent){.stage = 1, .menu_ready = 1, .buttons = 0, .dt_ms = 33};
    pe_re_title_event(&t, &host, &ev);
    CHECK(ev.suppress_native == 0);

    /* 2. First switch to RE2 kicks in the skippable intro movie; holding Cross from commit does NOT skip it. */
    ev = (ReHostTitleEvent){.stage = 1, .menu_ready = 1, .buttons = RE_TITLE_RIGHT, .dt_ms = 33};
    pe_re_title_event(&t, &host, &ev);
    ev = (ReHostTitleEvent){.stage = 1, .menu_ready = 1, .buttons = RE_TITLE_CROSS, .dt_ms = 33};
    pe_re_title_event(&t, &host, &ev);
    CHECK(t.state == RE_TITLE_STATE_TRANSITION && t.target_game == 1);
    for (int i = 0; i < 4; ++i) {
        ev = (ReHostTitleEvent){.stage = 1, .menu_ready = 1, .buttons = RE_TITLE_CROSS, .dt_ms = 80};
        pe_re_title_event(&t, &host, &ev);
        CHECK(ev.suppress_native == 1 && ev.reset_timer == 1);
    }
    CHECK(t.state == RE_TITLE_STATE_RE_ATTRACT && t.active_game == 1 && s_mock_movie_on == 1);
    /* Release Cross, then tap Cross to skip intro -> lands on RE2 menu without bleeding into submenu! */
    ev = (ReHostTitleEvent){.stage = 1, .menu_ready = 1, .buttons = 0, .dt_ms = 33};
    pe_re_title_event(&t, &host, &ev);
    ev = (ReHostTitleEvent){.stage = 1, .menu_ready = 1, .buttons = RE_TITLE_CROSS, .dt_ms = 33};
    pe_re_title_event(&t, &host, &ev);
    CHECK(t.state == RE_TITLE_STATE_RE_MENU && s_mock_movie_on == 0);
    /* Still holding Cross after skip: no bleed into submenu! */
    ev = (ReHostTitleEvent){.stage = 1, .menu_ready = 1, .buttons = RE_TITLE_CROSS, .dt_ms = 33};
    pe_re_title_event(&t, &host, &ev);
    CHECK(t.state == RE_TITLE_STATE_RE_MENU);

    /* 2b. Switch back to PE, then back to RE2 a second time: already saw intro -> goes straight to RE2 menu! */
    ev = (ReHostTitleEvent){.stage = 1, .menu_ready = 1, .buttons = 0, .dt_ms = 33};
    pe_re_title_event(&t, &host, &ev);
    ev = (ReHostTitleEvent){.stage = 1, .menu_ready = 1, .buttons = RE_TITLE_LEFT, .dt_ms = 33};
    pe_re_title_event(&t, &host, &ev);
    ev = (ReHostTitleEvent){.stage = 1, .menu_ready = 1, .buttons = RE_TITLE_CROSS, .dt_ms = 33};
    pe_re_title_event(&t, &host, &ev);
    for (int i = 0; i < 12; ++i) {
        ev = (ReHostTitleEvent){.stage = 1, .menu_ready = 1, .buttons = 0, .dt_ms = 80};
        pe_re_title_event(&t, &host, &ev);
    }
    CHECK(t.state == RE_TITLE_STATE_NATIVE && t.active_game == 0 && t.native_bar_dirty == 2);
    /* Both double-buffered VRAM pages must restore before PE native regains input. */
    for (int p = 0; p < 2; ++p) {
        ev = (ReHostTitleEvent){.stage = 2, .menu_ready = 1};
        pe_re_title_event(&t, &host, &ev);
    }
    CHECK(t.native_bar_dirty == 0);
    ev = (ReHostTitleEvent){.stage = 1, .menu_ready = 1, .buttons = RE_TITLE_RIGHT, .dt_ms = 33};
    pe_re_title_event(&t, &host, &ev);
    ev = (ReHostTitleEvent){.stage = 1, .menu_ready = 1, .buttons = RE_TITLE_CROSS, .dt_ms = 33};
    pe_re_title_event(&t, &host, &ev);
    for (int i = 0; i < 12; ++i) {
        ev = (ReHostTitleEvent){.stage = 1, .menu_ready = 1, .buttons = RE_TITLE_CROSS, .dt_ms = 80};
        pe_re_title_event(&t, &host, &ev);
    }
    CHECK(t.state == RE_TITLE_STATE_RE_MENU && t.active_game == 1 && s_mock_movie_on == 0);

    /* RE2's own menu (TITLE.C): Load Game, New Game, Arrange, Option; the cursor stops at the ends.
     * New Game opens the difficulty choice, which slides in before it takes presses; then the scenario. */
#define TITLE_PRESS(b, ms) do { ev = (ReHostTitleEvent){.stage = 1, .menu_ready = 1, .buttons = 0, .dt_ms = 33}; \
        pe_re_title_event(&t, &host, &ev); \
        ev = (ReHostTitleEvent){.stage = 1, .menu_ready = 1, .buttons = (b), .dt_ms = (ms)}; \
        pe_re_title_event(&t, &host, &ev); } while (0)
    /* about 48 frames with nothing held: long enough for the option screen's fades (CONFIG.C) */
#define TITLE_SETTLE() do { for (int w_ = 0; w_ < 6; w_++) TITLE_PRESS(0, 100); } while (0)
    CHECK(t.menu_cursor == RE_TITLE_ROW_LOAD);
    TITLE_PRESS(RE_TITLE_UP, 33);
    CHECK(t.menu_cursor == RE_TITLE_ROW_LOAD && t.state == RE_TITLE_STATE_RE_MENU);   /* no wrap */
    TITLE_PRESS(RE_TITLE_DOWN, 33);
    CHECK(t.menu_cursor == RE_TITLE_ROW_NEW);
    TITLE_PRESS(RE_TITLE_CROSS, 33);
    CHECK(t.state == RE_TITLE_STATE_RE_SUBMENU && t.sub_kind == RE_TITLE_SUB_LEVEL && t.slide_dir == 1);
    TITLE_PRESS(RE_TITLE_RIGHT, 33);                                     /* still sliding: ignored */
    CHECK(t.easy == 0);
    TITLE_PRESS(0, 200);
    TITLE_PRESS(RE_TITLE_RIGHT, 33);                                     /* Easy */
    CHECK(t.easy == 1 && t.state == RE_TITLE_STATE_RE_SUBMENU);
    TITLE_PRESS(RE_TITLE_DOWN, 33);                                      /* Exit, then back out */
    TITLE_PRESS(RE_TITLE_CROSS, 33);
    CHECK(t.slide_dir == -1 && t.easy == 0);
    TITLE_PRESS(0, 200);
    CHECK(t.state == RE_TITLE_STATE_RE_MENU && t.menu_cursor == RE_TITLE_ROW_NEW);
    TITLE_PRESS(RE_TITLE_CROSS, 33);
    TITLE_PRESS(0, 200);
    TITLE_PRESS(RE_TITLE_CROSS, 33);                                     /* Normal: on to the scenario */
    CHECK(t.state == RE_TITLE_STATE_RE_SUBMENU && t.sub_kind == RE_TITLE_SUB_SCENARIO);
    TITLE_PRESS(RE_TITLE_DOWN, 33);
    TITLE_PRESS(RE_TITLE_CROSS, 33);
    {
        const char *game_id = NULL;
        int scenario = -1;
        CHECK(pe_re_title_take_action(&t, &game_id, &scenario) == RE_TITLE_ACT_NEW_GAME);
        CHECK(game_id && !strcmp(game_id, "re2") && scenario == 1 && pe_re_title_mode(&t) == 0);
    }
    CHECK(t.return_to_re == 1);
    /* Arrange: its own submenu, then the scenario, chosen as Easy and Arrange */
    t.state = RE_TITLE_STATE_RE_MENU;
    t.menu_cursor = RE_TITLE_ROW_ARRANGE;
    TITLE_PRESS(RE_TITLE_CROSS, 33);
    CHECK(t.sub_kind == RE_TITLE_SUB_ARRANGE);
    TITLE_PRESS(0, 200);
    TITLE_PRESS(RE_TITLE_CROSS, 33);
    TITLE_PRESS(RE_TITLE_CROSS, 33);
    CHECK(pe_re_title_take_action(&t, NULL, NULL) == RE_TITLE_ACT_NEW_GAME &&
          pe_re_title_mode(&t) == (RE_TITLE_MODE_EASY | RE_TITLE_MODE_ARRANGE));
    /* Option: RE2's option screen (CONFIG.C, pe_re_config.c), on the kept settings */
    {
        PeReConfigSettings kept;
        pe_re_config_defaults(&kept);
        pe_re_title_set_settings(&t, &kept);
        t.state = RE_TITLE_STATE_RE_MENU;
        t.menu_cursor = RE_TITLE_ROW_OPTION;
        TITLE_PRESS(RE_TITLE_CROSS, 33);
        TITLE_SETTLE();                                             /* it fades in (CONFIG.C) */
        CHECK(t.state == RE_TITLE_STATE_RE_SUBMENU && t.sub_kind == RE_TITLE_SUB_OPTION && t.cfg &&
              t.cfg->page == PE_RE_CFG_MAIN && t.cfg->cur[PE_RE_CFG_MAIN] == 0);
        TITLE_PRESS(RE_TITLE_DOWN, 33);
        TITLE_PRESS(RE_TITLE_DOWN, 33);
        TITLE_PRESS(RE_TITLE_CROSS, 33);                                 /* SOUND */
        TITLE_SETTLE();                                             /* the page fades out and in */
        CHECK(t.cfg && t.cfg->page == PE_RE_CFG_SOUND);
        TITLE_PRESS(RE_TITLE_DOWN, 33);
        TITLE_PRESS(RE_TITLE_LEFT, 33);                                  /* BGM 100 -> 99, at once */
        int bgm = 0, se = 0;
        pe_re_music_volumes(&bgm, &se);
        CHECK(bgm == 99 && se == 100);
        for (int i = 0; i < 40; ++i) {                                  /* held: repeats, then steps of 10 */
            ev = (ReHostTitleEvent){.stage = 1, .menu_ready = 1, .buttons = RE_TITLE_LEFT, .dt_ms = 33};
            pe_re_title_event(&t, &host, &ev);
        }
        pe_re_music_volumes(&bgm, &se);
        CHECK(bgm < 80 && bgm >= 0 && se == 100);
        TITLE_PRESS(RE_TITLE_CIRCLE, 33);                                /* back to the list */
        TITLE_SETTLE();
        CHECK(t.cfg && t.cfg->page == PE_RE_CFG_MAIN);
        TITLE_PRESS(RE_TITLE_CIRCLE, 33);                                /* and out, keeping it */
        TITLE_SETTLE();                                             /* once it has faded */
        CHECK(t.state == RE_TITLE_STATE_RE_MENU && !t.cfg && t.settings_changed && kept.bgm == bgm);
        TITLE_PRESS(0, 200);
        CHECK(pe_re_title_take_action(&t, NULL, NULL) == RE_TITLE_ACT_NONE);
        pe_re_title_set_settings(&t, NULL);
        t.settings_changed = 0;
    }
    pe_re_music_set_volumes(100, 100);
    /* Continue: RE-Play's own fifth row, there only while a room checkpoint can be resumed */
    t.state = RE_TITLE_STATE_RE_MENU;
    t.menu_cursor = RE_TITLE_ROW_OPTION;
    t.resume.has_continue = 0;
    TITLE_PRESS(RE_TITLE_DOWN, 33);
    CHECK(t.menu_cursor == RE_TITLE_ROW_OPTION);                         /* no row without a checkpoint */
    t.resume.has_continue = 1;
    TITLE_PRESS(RE_TITLE_DOWN, 33);
    CHECK(t.menu_cursor == RE_TITLE_ROW_CONTINUE);
    TITLE_PRESS(RE_TITLE_DOWN, 33);
    CHECK(t.menu_cursor == RE_TITLE_ROW_CONTINUE);                       /* the last row */
    TITLE_PRESS(RE_TITLE_CROSS, 33);
    {
        const char *game_id = NULL;
        int scenario = -1;
        CHECK(pe_re_title_take_action(&t, &game_id, &scenario) == RE_TITLE_ACT_CONTINUE);
        CHECK(game_id && !strcmp(game_id, "re2"));
    }
    t.resume.has_continue = 0;
    t.state = RE_TITLE_STATE_RE_MENU;
    t.menu_cursor = RE_TITLE_ROW_CONTINUE;                               /* the checkpoint went away */
    TITLE_PRESS(RE_TITLE_CROSS, 33);
    CHECK(t.state == RE_TITLE_STATE_RE_SUBMENU && t.sub_kind == RE_TITLE_SUB_OPTION);
    TITLE_SETTLE();
    TITLE_PRESS(RE_TITLE_CIRCLE, 33);
    TITLE_SETTLE();
    CHECK(t.state == RE_TITLE_STATE_RE_MENU && !t.cfg && t.menu_cursor == RE_TITLE_ROW_OPTION);
    t.settings_changed = 0;
#undef TITLE_PRESS
#undef TITLE_SETTLE

    /* 3. Stage 0 skips PE's intro FMV when returning to RE2. */
    ev = (ReHostTitleEvent){.stage = 0, .menu_ready = 0};
    pe_re_title_event(&t, &host, &ev);
    CHECK(ev.skip_intro_video == 1);

    /* 4. 30-second idle triggers attract movie; pressing Cross skips without opening submenu. */
    t.state = RE_TITLE_STATE_RE_MENU;
    t.idle_ms = 0;
    t.wait_release_mask = 0;
    t.prev_buttons = 0;
    for (int i = 0; i < 310; ++i) {
        ev = (ReHostTitleEvent){.stage = 1, .menu_ready = 1, .buttons = 0, .dt_ms = 100};
        pe_re_title_event(&t, &host, &ev);
    }
    CHECK(t.state == RE_TITLE_STATE_RE_ATTRACT && s_mock_movie_on == 1);
    ev = (ReHostTitleEvent){.stage = 1, .menu_ready = 1, .buttons = RE_TITLE_CROSS, .dt_ms = 33};
    pe_re_title_event(&t, &host, &ev);
    CHECK(t.state == RE_TITLE_STATE_RE_MENU && s_mock_movie_on == 0);
    ev = (ReHostTitleEvent){.stage = 1, .menu_ready = 1, .buttons = RE_TITLE_CROSS, .dt_ms = 33};
    pe_re_title_event(&t, &host, &ev);
    CHECK(t.state == RE_TITLE_STATE_RE_MENU); /* Cross from skip did not bleed! */

    /* 5. Render stage produces RGB24 output cleanly. */
    ev = (ReHostTitleEvent){.stage = 2, .menu_ready = 1};
    pe_re_title_event(&t, &host, &ev);
    CHECK(s_mock_draw_calls > 0);

    /* The card picker (Load Game) is available even without a session or a room checkpoint. */
    t.menu_cursor = RE_TITLE_ROW_LOAD;
    ev = (ReHostTitleEvent){.stage = 1, .menu_ready = 1, .dt_ms = 33};
    pe_re_title_event(&t, &host, &ev);
    ev.buttons = RE_TITLE_CROSS;
    pe_re_title_event(&t, &host, &ev);
    CHECK(ev.suppress_native);
    {
        const char *game_id = NULL;
        int scenario = -1;
        CHECK(pe_re_title_take_action(&t, &game_id, &scenario) == RE_TITLE_ACT_LOAD_CARD);
        CHECK(game_id && !strcmp(game_id, "re2") && scenario == 0);
        CHECK(pe_re_title_take_action(&t, NULL, NULL) == RE_TITLE_ACT_NONE);
    }

    /* A game with no scenario list launches New Game directly without a submenu. */
    {
        const ReTitleGameDesc single = {.id = "custom", .label = "CUSTOM GAME", .playable = 1};
        CHECK(pe_re_title_add_game(&t, &single) == 1);
        t.active_game = t.game_count - 1;
        t.state = RE_TITLE_STATE_RE_MENU;
        t.menu_cursor = 0;
        t.wait_release_mask = 0;
        t.prev_buttons = 0;
        ev = (ReHostTitleEvent){.stage = 1, .menu_ready = 1, .buttons = RE_TITLE_CROSS, .dt_ms = 33};
        pe_re_title_event(&t, &host, &ev);
        const char *game_id = NULL;
        int scenario = -1;
        CHECK(t.state == RE_TITLE_STATE_RE_MENU);
        CHECK(pe_re_title_take_action(&t, &game_id, &scenario) == RE_TITLE_ACT_NEW_GAME);
        CHECK(game_id && !strcmp(game_id, "custom") && scenario == 0);
    }

    pe_re_title_shutdown(&t);
}

static void test_re2_rig_mapping(void) {
    /* Guard against swapping chest/pelvis or arms/legs in RE2 human retargeting. The rig names
     * joints; the host maps them to its bones (PE1: pe1_skin_packer.c, g_pe1_skeleton). */
    const PeImpRig *r = &g_re2_human_rig;
    CHECK(r->parts == 15);
    CHECK(r->part[0].bone == PE_JOINT_CHEST);   /* RE2 bone 0 = chest */
    CHECK(r->part[1].bone == PE_JOINT_HIPS);    /* RE2 bone 1 = pelvis/hips */
    CHECK(r->part[2].bone == PE_JOINT_THIGH_L && r->part[3].bone == PE_JOINT_SHIN_L &&
          r->part[4].bone == PE_JOINT_FOOT_L);  /* RE2 bones 2..4 = one leg */
    CHECK(r->part[5].bone == PE_JOINT_THIGH_R && r->part[6].bone == PE_JOINT_SHIN_R &&
          r->part[7].bone == PE_JOINT_FOOT_R);  /* RE2 bones 5..7 = the other */
    CHECK(r->part[8].bone == PE_JOINT_HEAD);    /* RE2 bone 8 = head */
    CHECK(r->part[9].bone == PE_JOINT_UPPER_ARM_L && r->part[10].bone == PE_JOINT_FOREARM_L &&
          r->part[11].bone == PE_JOINT_HAND_L); /* RE2 bones 9..11 = one arm */
    CHECK(r->part[12].bone == PE_JOINT_UPPER_ARM_R && r->part[13].bone == PE_JOINT_FOREARM_R &&
          r->part[14].bone == PE_JOINT_HAND_R); /* RE2 bones 12..14 = the other */
}

/* Aya's own clips in a battle (pe_re_reaction.c, RE2's rules): a zombie's hold from the front plays its
 * second sub set's move 0 once then 1 over and over, from behind 3 then 4; let go 2 or 5, then nothing;
 * a lying zombie's (type bit 1) 6, 7, 8 and 10, 11, 12; killed while held 13 then 14 (15, 16 behind);
 * killed otherwise her own move 2, lying still at its end. A borrowed set is the lender's. Roaches: 0
 * then 1; plants: 0 then 1, let go 4, killed 2 held. A dog's hold has no RE2 clip; a game with no rules
 * shows nothing. */
static int fake_length(void *ctx, const char *asset, unsigned move) {
    (void)ctx;
    if (strstr(asset, "/moves")) return move == 2 ? 40 : 0;
    if (strcmp(asset, "re2:enemy/em10/sub1") && strcmp(asset, "re2:enemy/em29/sub1") &&
        strcmp(asset, "re2:enemy/em2e/sub1"))
        return 0;
    return move < 17 ? 10 + (int)move : 0;
}
static void test_player_reaction(void) {
    PeRePlayerState st = {sizeof st, PE_RE_PLAYER_HELD, 3, 0, 0};
    PeReReactFoe zombie = {0x10, 0, 0}, lying = {0x10, 1, 0}, lent = {0x15, 0, 0x10};
    PeRePlayerClip c;
    CHECK(pe_re_player_reaction("re2", &st, &zombie, 0, fake_length, NULL, &c));
    CHECK(!strcmp(c.asset, "re2:enemy/em10/sub1") && c.move == 0 && c.frame == 0 && !c.loop);
    st.frames = 9;
    CHECK(pe_re_player_reaction("re2", &st, &zombie, 0, fake_length, NULL, &c) && c.move == 0 && c.frame == 9);
    st.frames = 10 + 11 + 3;      /* move 0 is 10 frames, move 1 is 11: the second round of the struggle */
    CHECK(pe_re_player_reaction("re2", &st, &zombie, 0, fake_length, NULL, &c) && c.move == 1 && c.loop && c.frame == 3);
    CHECK(pe_re_player_reaction("re2", &st, &lent, 0, fake_length, NULL, &c) && !strcmp(c.asset, "re2:enemy/em10/sub1"));
    st.frames = 16 + 2;           /* lying: 6 is 16 frames, then 7 */
    CHECK(pe_re_player_reaction("re2", &st, &lying, 0, fake_length, NULL, &c) && c.move == 7 && c.frame == 2 && c.loop);
    st.behind = 1, st.frames = 14;
    CHECK(pe_re_player_reaction("re2", &st, &zombie, 0, fake_length, NULL, &c) && c.move == 4 && c.frame == 1);
    CHECK(pe_re_player_reaction("re2", &st, &lying, 0, fake_length, NULL, &c) && c.move == 10 && c.frame == 14);
    st.state = PE_RE_PLAYER_LET_GO, st.frames = 2;
    CHECK(pe_re_player_reaction("re2", &st, &zombie, 0, fake_length, NULL, &c) && c.move == 5 && c.frame == 2);
    CHECK(pe_re_player_reaction("re2", &st, &lying, 0, fake_length, NULL, &c) && c.move == 12);
    st.frames = 15;               /* move 5 is over: back to her own pose */
    CHECK(!pe_re_player_reaction("re2", &st, &zombie, 0, fake_length, NULL, &c));
    st.state = PE_RE_PLAYER_DIED_HELD, st.behind = 0, st.frames = 23 + 30;
    CHECK(pe_re_player_reaction("re2", &st, &zombie, 0, fake_length, NULL, &c) && c.move == 14 && c.loop && c.frame == 30 % 24);
    CHECK(pe_re_player_reaction("re2", &st, &lying, 0, fake_length, NULL, &c) && c.move == 14);
    const PeReReactFoe licker = {0x22, 0, 0}, dog = {0x20, 0, 0}, roach = {0x29, 0, 0}, plant = {0x2E, 0, 0};
    st.state = PE_RE_PLAYER_DIED, st.frames = 100;
    CHECK(pe_re_player_reaction("re2", &st, &licker, 1, fake_length, NULL, &c));
    CHECK(!strcmp(c.asset, "re2:player/pl01/moves") && c.move == 2 && c.frame == 39 && !c.loop);
    CHECK(pe_re_player_reaction("re2", &st, NULL, 0, fake_length, NULL, &c) && !strcmp(c.asset, "re2:player/pl00/moves"));
    st.state = PE_RE_PLAYER_DIED_HELD;   /* held by an enemy RE2's rules have no kill clips for: her own death */
    CHECK(pe_re_player_reaction("re2", &st, &roach, 12, fake_length, NULL, &c) && !strcmp(c.asset, "re2:player/pl0c/moves"));
    CHECK(pe_re_player_reaction("re2", &st, &plant, 0, fake_length, NULL, &c) && c.move == 2 && c.frame == 11 && !c.loop);
    st.state = PE_RE_PLAYER_HELD, st.frames = 10 + 11 * 5 + 4, st.behind = 1;
    CHECK(pe_re_player_reaction("re2", &st, &roach, 0, fake_length, NULL, &c) && c.move == 1 && c.frame == 4 && c.loop);
    CHECK(pe_re_player_reaction("re2", &st, &plant, 0, fake_length, NULL, &c) && !strcmp(c.asset, "re2:enemy/em2e/sub1") &&
          c.move == 1);
    st.state = PE_RE_PLAYER_LET_GO, st.frames = 3;
    CHECK(pe_re_player_reaction("re2", &st, &plant, 0, fake_length, NULL, &c) && c.move == 4 && c.frame == 3);
    CHECK(!pe_re_player_reaction("re2", &st, &roach, 0, fake_length, NULL, &c));
    st.state = PE_RE_PLAYER_HELD, st.frames = 0;
    CHECK(!pe_re_player_reaction("re2", &st, &dog, 0, fake_length, NULL, &c));
    const PeReReactFoe other = {0x11, 0, 0};
    CHECK(!pe_re_player_reaction("re2", &st, &other, 0, fake_length, NULL, &c));   /* em11's set not imported */
    CHECK(!pe_re_player_reaction("re3", &st, &zombie, 0, fake_length, NULL, &c));
    st.state = PE_RE_PLAYER_FREE;
    CHECK(!pe_re_player_reaction("re2", &st, &zombie, 0, fake_length, NULL, &c));
}

/* Struck by blows she lives through (pe_re_reaction.c, RE2): a stagger is her own 5, a push to the side
 * her own 3 from the front and 4 from behind; Mr. X's punches his 2 for 4 frames then 3 at twice the speed (from
 * behind 4, 1 twice as fast, her own 6); the Super Tyrant's push its 3 then 4 fast; G's first form knocks
 * her down: 2, 3, lying in 4 for her down time (30 frames at full life, 160 at a tenth) less 5 a press
 * (3 knocked forward), then 1 and her own 6. A licker's claw shows no clip; a blow the rules don't name
 * shows none. Own moves here last 20 + move frames, the enemies' second sets 10 + move. */
static int struck_length(void *ctx, const char *asset, unsigned move) {
    (void)ctx;
    if (strstr(asset, "/moves")) return 20 + (int)move;
    if (strcmp(asset, "re2:enemy/em2a/sub1") && strcmp(asset, "re2:enemy/em2b/sub1") &&
        strcmp(asset, "re2:enemy/em30/sub1") && strcmp(asset, "re2:enemy/em20/sub1"))
        return 0;
    return 10 + (int)move;
}
static void test_player_struck(void) {
    PeRePlayerState st = {sizeof st, PE_RE_PLAYER_STRUCK, 2, 0, 3, -1, 1, 1000, 0};
    const PeReReactFoe spider = {0x26, 0, 0}, dog = {0x20, 0, 0}, licker = {0x24, 0, 0}, mr_x = {0x2A, 0, 0},
                       tyrant = {0x2B, 0, 0}, g1 = {0x30, 0, 0};
    PeRePlayerClip c;
    CHECK(pe_re_player_reaction("re2", &st, &spider, 0, struck_length, NULL, &c) &&
          !strcmp(c.asset, "re2:player/pl00/moves") && c.move == 5 && c.frame == 3 && !c.loop);
    st.frames = 25;                                         /* the stagger is over */
    CHECK(!pe_re_player_reaction("re2", &st, &spider, 0, struck_length, NULL, &c));
    st.frames = 0;
    CHECK(pe_re_player_reaction("re2", &st, &dog, 0, struck_length, NULL, &c) && c.move == 3);
    st.behind = 1;
    CHECK(pe_re_player_reaction("re2", &st, &dog, 0, struck_length, NULL, &c) && c.move == 4);
    st.behind = 0, st.blow = 7;
    CHECK(pe_re_player_reaction("re2", &st, &licker, 0, struck_length, NULL, &c) && c.move == 5);
    st.blow = 32;
    CHECK(pe_re_player_reaction("re2", &st, &licker, 0, struck_length, NULL, &c) && c.move == 3);
    st.blow = 15;                                           /* its claw: no clip of hers */
    CHECK(!pe_re_player_reaction("re2", &st, &licker, 0, struck_length, NULL, &c));
    st.blow = 6, st.frames = 3;                             /* 2 only while she blends in: 4 frames */
    CHECK(pe_re_player_reaction("re2", &st, &mr_x, 0, struck_length, NULL, &c) && !strcmp(c.asset, "re2:enemy/em2a/sub1") &&
          c.move == 2 && c.frame == 3);
    st.frames = 4 + 3;                                      /* 3 is 13 frames, played in 7 */
    CHECK(pe_re_player_reaction("re2", &st, &mr_x, 0, struck_length, NULL, &c) && c.move == 3 && c.frame == 6);
    st.frames = 4 + 7;
    CHECK(!pe_re_player_reaction("re2", &st, &mr_x, 0, struck_length, NULL, &c));
    st.behind = 1, st.frames = 14 + 6 + 2;                  /* 4, then 1 (11 in 6), then her own 6 */
    CHECK(pe_re_player_reaction("re2", &st, &mr_x, 0, struck_length, NULL, &c) &&
          !strcmp(c.asset, "re2:player/pl00/moves") && c.move == 6 && c.frame == 2);
    st.behind = 0, st.blow = 12, st.frames = 0;
    CHECK(pe_re_player_reaction("re2", &st, &mr_x, 0, struck_length, NULL, &c) && c.move == 5 &&
          !strcmp(c.asset, "re2:player/pl00/moves"));
    st.blow = 99;
    CHECK(!pe_re_player_reaction("re2", &st, &mr_x, 0, struck_length, NULL, &c));
    st.blow = 8, st.frames = 13 + 1;
    CHECK(pe_re_player_reaction("re2", &st, &tyrant, 0, struck_length, NULL, &c) && c.move == 4 && c.frame == 2);
    st.blow = 9, st.frames = 0;
    CHECK(pe_re_player_reaction("re2", &st, &tyrant, 0, struck_length, NULL, &c) && c.move == 5);

    /* G's knock-down: 2 (12) and 3 (13), then lying in 4 from frame 25 */
    PeReReactMemo memo = {-1, 0, 0};
    st.blow = 3, st.frames = 25 + 30;
    CHECK(pe_re_player_reaction_ex("re2", &st, &g1, 0, struck_length, NULL, &memo, &c) && c.move == 4 && c.loop);
    st.frames = 25 + 31;                                    /* her 30 frames are up: getting up */
    CHECK(pe_re_player_reaction_ex("re2", &st, &g1, 0, struck_length, NULL, &memo, &c) && c.move == 1 && c.frame == 0);
    st.frames = 25 + 31 + 11 + 4;
    CHECK(pe_re_player_reaction_ex("re2", &st, &g1, 0, struck_length, NULL, &memo, &c) &&
          !strcmp(c.asset, "re2:player/pl00/moves") && c.move == 6 && c.frame == 4);
    memset(&memo, 0, sizeof memo), memo.lie_step = -1;
    st.frames = 25, st.presses = 2;                         /* presses before she lay down don't count */
    CHECK(pe_re_player_reaction_ex("re2", &st, &g1, 0, struck_length, NULL, &memo, &c) && c.move == 4);
    st.frames = 25 + 10, st.presses = 6;                    /* 4 presses lying: 30 - 20 */
    CHECK(pe_re_player_reaction_ex("re2", &st, &g1, 0, struck_length, NULL, &memo, &c) && c.move == 4);
    st.frames = 25 + 11;
    CHECK(pe_re_player_reaction_ex("re2", &st, &g1, 0, struck_length, NULL, &memo, &c) && c.move == 1 && c.frame == 0);
    st.frames = 25 + 11 + 5, st.presses = 40;               /* up: more presses change nothing */
    CHECK(pe_re_player_reaction_ex("re2", &st, &g1, 0, struck_length, NULL, &memo, &c) && c.move == 1 && c.frame == 5);
    st.presses = 0, st.life = 100, st.frames = 25 + 160;    /* a tenth of her life: 160 frames down */
    CHECK(pe_re_player_reaction("re2", &st, &g1, 0, struck_length, NULL, &c) && c.move == 4);
    st.frames = 25 + 161;
    CHECK(pe_re_player_reaction("re2", &st, &g1, 0, struck_length, NULL, &c) && c.move == 1);
    st.behind = 1, st.life = 1000, st.frames = 15 + 2;      /* knocked forward: 5, then lying in 4 */
    CHECK(pe_re_player_reaction("re2", &st, &g1, 0, struck_length, NULL, &c) && c.move == 4 && c.loop);

    /* killed by a dog's bite from the front: the dog's 0, held at its end; from behind her own death */
    st.state = PE_RE_PLAYER_DIED, st.behind = 0, st.frames = 50;
    CHECK(pe_re_player_reaction("re2", &st, &dog, 0, struck_length, NULL, &c) && !strcmp(c.asset, "re2:enemy/em20/sub1") &&
          c.move == 0 && c.frame == 9 && !c.loop);
    st.behind = 1;
    CHECK(pe_re_player_reaction("re2", &st, &dog, 0, struck_length, NULL, &c) && !strcmp(c.asset, "re2:player/pl00/moves") &&
          c.move == 2);

    /* a battle built before the later fields: no blow (any rule still fits), full life */
    const PeRePlayerState old = {offsetof(PeRePlayerState, blow), PE_RE_PLAYER_STRUCK, 2, 0, 1, 0, 0, 0, 0};
    CHECK(pe_re_player_reaction("re2", &old, &spider, 0, struck_length, NULL, &c) && c.move == 5);
    CHECK(!pe_re_player_reaction("re2", &old, &licker, 0, struck_length, NULL, &c));
}

/* The kills and blows of RE2's bosses and later forms (pe_re_reaction.c). Her own moves here last 20 +
 * move frames, the enemies' second sets 40 + move (the Tyrant's 150 + move), the room's 30 + move. */
static int kill_length(void *ctx, const char *asset, unsigned move) {
    (void)ctx;
    if (strstr(asset, "/moves")) return 20 + (int)move;
    if (!strcmp(asset, "test:room")) return 30 + (int)move;
    if (!strcmp(asset, "re2:enemy/em2b/sub1")) return 150 + (int)move;
    if (strstr(asset, "re2:enemy/em") && strstr(asset, "/sub1")) return 40 + (int)move;
    return 0;
}
static int kill_clip(int state, int kind, int blow, int behind, unsigned frames, const char *room, PeRePlayerClip *c) {
    const PeRePlayerState st = {sizeof st, state, 2, behind, frames, blow, 0, 0, 0};
    const PeReReactFoe foe = {kind, 0, 0, room};
    return pe_re_player_reaction("re2", &st, &foe, 0, kill_length, NULL, c);
}
#define KILLS(kind, blow, f, mv, fr) (kill_clip(PE_RE_PLAYER_DIED, kind, blow, 0, f, NULL, &c) && c.move == (mv) && \
                                      c.frame == (fr) && !c.loop)
static void test_boss_kills(void) {
    PeRePlayerClip c;
    /* the alligator: her own 2 held 14 frames, then its 1 held; touching it, its 0 from frame 3 */
    CHECK(KILLS(0x23, 4, 5, 2, 0) && !strcmp(c.asset, "re2:player/pl00/moves"));
    CHECK(KILLS(0x23, 4, 14 + 3, 1, 3) && !strcmp(c.asset, "re2:enemy/em23/sub1"));
    CHECK(KILLS(0x23, 4, 500, 1, 40));
    CHECK(KILLS(0x23, 0, 0, 0, 3) && KILLS(0x23, 0, 500, 0, 39));
    /* Mr. X's grab: 3 to frame 26 (at half speed from 6), 0 from 16 held 36, 5 to frame 12 held */
    CHECK(KILLS(0x2A, 2, 2, 3, 2) && KILLS(0x2A, 2, 6 + 4, 3, 8));
    CHECK(KILLS(0x2A, 2, 48 + 5, 0, 21) && KILLS(0x2A, 2, 48 + 24 + 10, 0, 39));
    CHECK(KILLS(0x2A, 2, 48 + 60 + 2, 5, 2) && KILLS(0x2A, 2, 1000, 5, 12));
    /* the Tyrant's: its 0 to frame 108, held */
    CHECK(KILLS(0x2B, 9, 50, 0, 50) && KILLS(0x2B, 9, 1000, 0, 108) && KILLS(0x2B, 4, 1000, 0, 108));
    /* G's later forms */
    CHECK(KILLS(0x30, 6, 3, 7, 3) && KILLS(0x31, 5, 3, 0, 3) && KILLS(0x33, 7, 3, 6, 3));
    CHECK(KILLS(0x34, 27, 41 + 2, 2, 2) && KILLS(0x34, 3, 1000, 0, 39) && KILLS(0x34, 4, 3, 0, 3));
    CHECK(KILLS(0x36, 0, 1000, 0, 39));
    /* other blows of theirs: her own death */
    CHECK(kill_clip(PE_RE_PLAYER_DIED, 0x2A, 12, 0, 3, NULL, &c) && !strcmp(c.asset, "re2:player/pl00/moves"));
    CHECK(kill_clip(PE_RE_PLAYER_DIED, 0x30, 2, 0, 3, NULL, &c) && !strcmp(c.asset, "re2:player/pl00/moves"));

    /* the alligator's bites she lives through, on the room's own moves: none without them */
    CHECK(!kill_clip(PE_RE_PLAYER_STRUCK, 0x23, 4, 0, 2, NULL, &c));
    CHECK(kill_clip(PE_RE_PLAYER_STRUCK, 0x23, 4, 0, 2, "test:room", &c) && !strcmp(c.asset, "test:room") &&
          c.move == 0x12 && c.frame == 2);
    CHECK(kill_clip(PE_RE_PLAYER_STRUCK, 0x23, 4, 0, 4 + 3, "test:room", &c) && c.move == 0x13 && c.frame == 6);
    CHECK(!kill_clip(PE_RE_PLAYER_STRUCK, 0x23, 4, 0, 4 + 25, "test:room", &c));
    CHECK(kill_clip(PE_RE_PLAYER_STRUCK, 0x23, 4, 1, 50 + 24 + 3, "test:room", &c) &&
          !strcmp(c.asset, "re2:player/pl00/moves") && c.move == 6 && c.frame == 3);
    /* the adult G's strike: its 0; G4's bite: its 1, 2, then her own 6 */
    CHECK(kill_clip(PE_RE_PLAYER_STRUCK, 0x28, 1, 0, 3, NULL, &c) && !strcmp(c.asset, "re2:enemy/em28/sub1") && c.move == 0);
    CHECK(kill_clip(PE_RE_PLAYER_STRUCK, 0x34, 27, 0, 41 + 42 + 1, NULL, &c) && c.move == 6 &&
          !strcmp(c.asset, "re2:player/pl00/moves"));
    /* crows clinging: their 0 then 1 over and over; let go, 2 */
    CHECK(kill_clip(PE_RE_PLAYER_HELD, 0x21, -1, 0, 40 + 5, NULL, &c) && !strcmp(c.asset, "re2:enemy/em21/sub1") &&
          c.move == 1 && c.loop && c.frame == 5);
    CHECK(kill_clip(PE_RE_PLAYER_LET_GO, 0x21, -1, 0, 3, NULL, &c) && c.move == 2 && c.frame == 3);
}
#undef KILLS

/* Those kills' own shakes, in place of her death's (pe_re_feedback.c): a STOP after each kill's cues. */
static int kill_shakes(int kind, int blow, int *generic) {
    PeRePlayerState st = {sizeof st, PE_RE_PLAYER_DIED, 2, 0, 0, blow, 0, 0, 0};
    PeReCueMemo memo = {0};
    const PeReCue *due[32];
    const int n = pe_re_cues_due("re2", &st, kind, &memo, due, 32);
    *generic = 0;
    for (int i = 0; i < n; i++) {
        if (due[i]->what != PE_RE_CUE_SHAKE) return -1;
        if (due[i]->b == 90 && due[i]->c == 200) *generic = 1;
    }
    return n;
}
static void test_kill_shakes(void) {
    static const struct { int kind, blow, shakes, generic; } k[] = {
        {0x23, 4, 10, 0}, {0x23, 0, 1, 0}, {0x2A, 2, 3, 0}, {0x2B, 9, 7, 0}, {0x30, 6, 11, 0},
        {0x31, 5, 13, 0}, {0x33, 9, 16, 0}, {0x34, 27, 1, 0}, {0x34, 3, 8, 0}, {0x34, 4, 8, 0},
        {0x36, 0, 0, 0}, {0x2A, 12, 3, 1}, {0x2B, 4, 3, 1}, {0x10, -1, 3, 1},
    };
    for (size_t i = 0; i < sizeof k / sizeof *k; i++) {
        int generic;
        const int n = kill_shakes(k[i].kind, k[i].blow, &generic);
        CHECK(n == k[i].shakes && generic == k[i].generic);
        if (n != k[i].shakes) fprintf(stderr, "  kill shakes: kind 0x%X blow %d gave %d\n", k[i].kind, k[i].blow, n);
    }
    /* RE2's longest kill fits the motors' requests */
    CHECK(PE_RE_RUMBLE_REQS >= 16);
}

/* The sounds, shakes and blood with what a battle does to her (pe_re_feedback.c, RE2): a zombie taking
 * hold its sound 10 and the large motor rising; each bite its sound 3, two shakes on each motor; letting
 * go one shake; killed as it feeds its blood; a licker's leap its sound 10 from its own set (9 for EM24)
 * and three shakes; Mr. X's swing his sound 2; her death three shakes. Each once. Then the motors: the
 * strongest request on each, the large one stepping from one power to another after its delay. */
static void test_battle_feedback(void) {
    PeRePlayerState st = {sizeof st, PE_RE_PLAYER_HELD, 2, 0, 0, -1, 0, 1000, 0};
    PeReCueMemo memo = {0};
    const PeReCue *due[16];
    int n = pe_re_cues_due("re2", &st, 0x10, &memo, due, 16);
    CHECK(n == 2 && due[0]->what == PE_RE_CUE_SOUND && due[0]->a == 10 && due[0]->bank == 0);
    CHECK(due[1]->what == PE_RE_CUE_SHAKE && due[1]->a == PE_RE_MOTOR_LARGE && due[1]->b == 20 && due[1]->d == 250);
    st.frames = 1;
    CHECK(pe_re_cues_due("re2", &st, 0x10, &memo, due, 16) == 0);
    st.frames = 2, st.hits = 1;                             /* a bite */
    n = pe_re_cues_due("re2", &st, 0x10, &memo, due, 16);
    CHECK(n == 5 && due[0]->what == PE_RE_CUE_SOUND && due[0]->a == 3);
    st.frames = 3;
    CHECK(pe_re_cues_due("re2", &st, 0x10, &memo, due, 16) == 0);
    st.state = PE_RE_PLAYER_LET_GO, st.frames = 0;
    n = pe_re_cues_due("re2", &st, 0x10, &memo, due, 16);
    CHECK(n == 1 && due[0]->e == 10);
    st.state = PE_RE_PLAYER_DIED_HELD;
    n = pe_re_cues_due("re2", &st, 0x10, &memo, due, 16);
    CHECK(n == 1 && due[0]->what == PE_RE_CUE_BLOOD && due[0]->a == 0x1000);
    st.state = PE_RE_PLAYER_STRUCK, st.blow = 32;
    n = pe_re_cues_due("re2", &st, 0x24, &memo, due, 16);
    CHECK(n == 4 && due[0]->what == PE_RE_CUE_SOUND && due[0]->bank == 9 && due[0]->a == 10);
    st.blow = 15, st.hits = 2;                              /* a claw on EM24: blood and shakes */
    n = pe_re_cues_due("re2", &st, 0x24, &memo, due, 16);
    CHECK(n == 3 && due[0]->what == PE_RE_CUE_BLOOD && due[0]->a == 0x2400);
    st.blow = 12;
    n = pe_re_cues_due("re2", &st, 0x2A, &memo, due, 16);
    CHECK(n == 1 && due[0]->bank == 12 && due[0]->a == 2);
    st.blow = 8, st.hits = 3;                               /* G's arm's second swing: its sound 3, two shakes */
    n = pe_re_cues_due("re2", &st, 0x37, &memo, due, 16);
    CHECK(n == 3 && due[0]->what == PE_RE_CUE_SOUND && due[0]->bank == 25 && due[0]->a == 3);
    CHECK(due[2]->what == PE_RE_CUE_SHAKE && due[2]->a == PE_RE_MOTOR_LARGE && due[2]->b == 10 && due[2]->c == 250);
    st.blow = 5, st.hits = 4;                               /* a crow's peck */
    n = pe_re_cues_due("re2", &st, 0x21, &memo, due, 16);
    CHECK(n == 3 && due[0]->bank == 7 && due[0]->a == 2 && due[2]->e == 1);
    st.blow = 9, st.hits = 5;                               /* G's third form's combo: shakes, no sound */
    n = pe_re_cues_due("re2", &st, 0x33, &memo, due, 16);
    CHECK(n == 2 && due[0]->what == PE_RE_CUE_SHAKE && due[1]->e == 4);
    st.state = PE_RE_PLAYER_DIED, st.frames = 0;
    CHECK(pe_re_cues_due("re2", &st, 0x2A, &memo, due, 16) == 3);
    st.frames = 1;
    CHECK(pe_re_cues_due("re2", &st, 0x2A, &memo, due, 16) == 0);
    st.state = PE_RE_PLAYER_FREE, st.frames = 0;
    CHECK(pe_re_cues_due("re2", &st, 0x10, &memo, due, 16) == 0);
    st.state = PE_RE_PLAYER_HELD;
    CHECK(pe_re_cues_due("re3", &st, 0x10, &memo, due, 16) == 0);

    PeReRumble r;
    int small = -1, large = -1;
    pe_re_rumble_clear(&r);
    CHECK(!pe_re_rumble_step(&r, &small, &large) && !small && !large);
    pe_re_rumble_start(&r, PE_RE_MOTOR_LARGE, 4, 0, 255, 2);
    pe_re_rumble_start(&r, PE_RE_MOTOR_SMALL, 3, 255, 255, 0);
    const int want_large[] = {0, 0, 0, 63, 127, 191}, want_small[] = {1, 1, 1, 0, 0, 0};
    for (int i = 0; i < 6; i++) {
        CHECK(pe_re_rumble_step(&r, &small, &large));
        CHECK(large == want_large[i] && small == want_small[i]);
    }
    CHECK(!pe_re_rumble_step(&r, &small, &large) && !large);
    pe_re_rumble_start(&r, PE_RE_MOTOR_LARGE, 2, 100, 100, 0);
    pe_re_rumble_start(&r, PE_RE_MOTOR_LARGE, 2, 200, 200, 0);
    CHECK(pe_re_rumble_step(&r, &small, &large) && large == 200);
    pe_re_rumble_clear(&r);
    CHECK(!pe_re_rumble_step(&r, &small, &large));
}

static const PeRe2RoomCollision *s_test_om_walls;
static const PeRe2RoomCollision *test_om_walls_cb(void) { return s_test_om_walls; }

/* T0-11: Pushable & solid room objects (OM.C Om_move), PE_RE_SAT_OBJECT pressure plates, and locked drawers. */
static void test_pushable_objects_and_puzzles(void) {
    /* Build a minimal RE2 room with:
     *   - Trigger id 3: SAT_UNDER | SAT_OBJECT (0x44), PE_RE_ZONE_FLAG (6) setting Common (4) bit 0x22 = 1
     *     covering x=[2000..3000], z=[-500..500] on floor 0.
     *   - Trigger id 4: SAT_PLAYER | SAT_MANUAL | SAT_FRONT (0x31), PE_RE_ZONE_DRAWER (13),
     *     key_bit=5, item_aot=5, cut=0, at x=[-1000..-500], z=[-500..500].
     *   - Pickup id 5: item 0x20 (Handgun Bullets), count 15, model 0. */
    PeImpLogicBuilder *b = pe_imp_logic_begin(PE_IMP_RE2, 0, 0x0C, 0);
    CHECK(b != NULL);
    if (!b) return;
    const PeImpTrigger plate = {
        .zone = {.id = 3, .sce = PE_RE_ZONE_FLAG, .sat = PE_RE_SAT_UNDER | PE_RE_SAT_OBJECT, .floor = 0,
                 .x = {2000, 3000, 3000, 2000}, .z = {-500, -500, 500, 500}},
        .data = {4, 0, 0x22, 0, 1, 0}
    };
    const PeImpTrigger drawer = {
        .zone = {.id = 4, .sce = PE_RE_ZONE_DRAWER, .sat = PE_RE_SAT_PLAYER | PE_RE_SAT_MANUAL | PE_RE_SAT_FRONT, .floor = 0,
                 .x = {-1000, -500, -500, -1000}, .z = {-500, -500, 500, 500}},
        .data = {5, 0, 5, 0, 0, 0}
    };
    const PeImpPickup drawer_item = {
        .zone = {.id = 5, .sce = PE_RE_ZONE_ITEM, .sat = PE_RE_SAT_PLAYER | PE_RE_SAT_MANUAL | PE_RE_SAT_FRONT, .floor = 0,
                 .x = {-1000, -500, -500, -1000}, .z = {-500, -500, 500, 500}},
        .item = 0x20, .count = 15, .flag = 12, .model = 0
    };
    const PeImpTrigger trigs[2] = {plate, drawer};
    CHECK(!pe_imp_logic_add_trigger(b, trigs, 2));
    CHECK(!pe_imp_logic_add_pickup(b, &drawer_item, 1));
    PeImpRoomLogic *logic = pe_imp_logic_finish(b);
    CHECK(logic != NULL);
    if (!logic) return;

    static PeReSession s;
    memset(&s, 0, sizeof s);
    s.game = pe_re_game_named("re2");
    s.logic = logic;
    s.auto_message = -1;
    s.at_zone = 255;

    /* 1. Solid non-pushable object at (1000, 0) with half-extents (400, 400, 900) blocks player walking +X. */
    int16_t *om0 = s.run.works[18];
    om0[0] = 0x0001;                                        /* OM_ENABLED, NOT pushable */
    om0[PE_RE_MEMBER_POS_X] = 1000;
    om0[PE_RE_MEMBER_POS_Y] = 0;
    om0[PE_RE_MEMBER_POS_Z] = 0;
    om0[PE_RE_MEMBER_NFLOOR] = 0;
    om0[PE_RE2_MEMBER_OFS_Y] = -900;
    om0[PE_RE2_MEMBER_AT_W] = 400;
    om0[PE_RE2_MEMBER_AT_D] = 400;
    om0[PE_RE2_MEMBER_AT_H] = 900;

    s.x = 100.0; s.z = 0.0; s.moved = 0;
    char why[64] = "";
    pe_re_session_step(&s, NULL, 400.0, 0.0, 0, why, sizeof why);
    CHECK(s.moved == 1);                                    /* pushed cleanly out of AABB */
    CHECK(s.x < 260.0);                                     /* 1000 - (400 + 352 + 1) = 247 */
    CHECK(om0[PE_RE_MEMBER_POS_X] == 1000);                 /* non-pushable object did not move */

    /* 2. Make om0 pushable (OM_PLAYER_PUSH = 0x80) and push it +X onto plate id 3 (x=[2000..3000]). */
    om0[0] = 0x0081;
    s.x = 200.0; s.z = 0.0; s.moved = 0;
    for (int f = 0; f < 5; f++) {
        pe_re_session_step(&s, NULL, s.x + 120.0, 0.0, 0, why, sizeof why);
        CHECK(om0[PE_RE_MEMBER_POS_X] == 1000);             /* windup frames 1..5 */
    }
    /* Frame 6: sets STAT_OM_MOVE, restores pos (RE2 1-frame windup). */
    pe_re_session_step(&s, NULL, s.x + 120.0, 0.0, 0, why, sizeof why);
    CHECK(pe_re_flag(&s.progress.flags, PE_RE_FG_STATUS, PE_RE_STAT_OM_MOVE) == 1);
    CHECK(om0[PE_RE_MEMBER_POS_X] == 1000);
    /* Frames 7+: object moves smoothly +X until it reaches the pressure plate at x >= 2000. */
    for (int f = 0; f < 25 && om0[PE_RE_MEMBER_POS_X] < 2200; f++) {
        pe_re_session_step(&s, NULL, s.x + 120.0, 0.0, 0, why, sizeof why);
    }
    CHECK(om0[PE_RE_MEMBER_POS_X] >= 2000);
    CHECK(!pe_re_flag(&s.progress.flags, 4, 0x22));
    pe_re_session_tick(&s);
    CHECK(om0[PE_RE_MEMBER_AT_SCE_NO] == 3);
    CHECK(pe_re_flag(&s.progress.flags, 4, 0x22) == 1);     /* PE_RE_SAT_OBJECT fired FLAG zone! */

    /* 3. Wall with SCA_OM (0x4000) at x=[2700..3200] blocks pushing om0 further +X. */
    PeRe2RoomCollision walls = {0};
    walls.count = 1;
    walls.entries[0] = (PeRe2Collider){.x0 = 2700, .z0 = -1000, .x1 = 3200, .z1 = 1000,
                                       .shape = 0, .floors = 1u, .id = 0xC000u};
    s_test_om_walls = &walls;
    s.collision = test_om_walls_cb;
    om0[PE_RE_MEMBER_POS_X] = 2290;                         /* edge at 2690, just 10 units from wall */
    s.run.om_push_cnt[0] = 6;
    s.x = 2290.0 - 760.0; s.z = 0.0; s.moved = 0;
    pe_re_session_step(&s, NULL, s.x + 100.0, 0.0, 0, why, sizeof why);
    CHECK(om0[PE_RE_MEMBER_POS_X] == 2290);                 /* blocked by SCA_OM wall */
    CHECK(s.run.om_push_cnt[0] == 0);
    s.collision = NULL;
    s_test_om_walls = NULL;

    /* 4. Second solid WORK_OM blocks pushing om0 into it. */
    int16_t *om1 = s.run.works[19];
    om1[0] = 0x0001;
    om1[PE_RE_MEMBER_POS_X] = 3100;
    om1[PE_RE_MEMBER_POS_Y] = 0;
    om1[PE_RE_MEMBER_POS_Z] = 0;
    om1[PE_RE_MEMBER_NFLOOR] = 0;
    om1[PE_RE2_MEMBER_OFS_Y] = -900;
    om1[PE_RE2_MEMBER_AT_W] = 400;
    om1[PE_RE2_MEMBER_AT_D] = 400;
    om1[PE_RE2_MEMBER_AT_H] = 900;
    om0[PE_RE_MEMBER_POS_X] = 2290;
    s.run.om_push_cnt[0] = 6;
    s.x = 2290.0 - 760.0; s.z = 0.0;
    pe_re_session_step(&s, NULL, s.x + 100.0, 0.0, 0, why, sizeof why);
    CHECK(om0[PE_RE_MEMBER_POS_X] == 2290);                 /* blocked by om1 */
    CHECK(s.run.om_push_cnt[0] == 0);

    /* 5. Locked desk drawer (PE_RE_ZONE_DRAWER): locked without key, opens with Small Key (0x1F). */
    s.x = -200.0; s.z = 0.0; s.facing = 1024;               /* facing -X toward drawer at x=[-1000..-500] */
    PeReFieldPrompt prompt;
    CHECK(pe_re_session_peek_prompt(&s, -200.0, 0.0, &prompt) == 1);
    CHECK(!strcmp(prompt.label, "Locked Drawer"));
    CHECK(pe_re_session_step(&s, NULL, -200.0, 0.0, 1, why, sizeof why) == PE_RE_SAID);
    CHECK(!strcmp(s.said, "The drawer is locked."));
    CHECK(!pe_re_flag(&s.progress.flags, PE_RE_FG_KEY, 5));

    /* Give Leon 1 Small Key (0x1F) and examine again: unlocks drawer, consumes key, takes item. */
    pe_re_give(&s.progress, 0x1F, 1);
    CHECK(pe_re_session_step(&s, NULL, -200.0, 0.0, 1, why, sizeof why) == PE_RE_SAID);
    CHECK(pe_re_flag(&s.progress.flags, PE_RE_FG_KEY, 5) == 1);
    CHECK(!pe_re_has(&s.progress, 0x1F));                   /* Small Key consumed */
    CHECK(pe_re_has(&s.progress, 0x20));                    /* Got item inside drawer */
    CHECK(pe_re_session_step(&s, NULL, -200.0, 0.0, 1, why, sizeof why) == PE_RE_SAID);
    CHECK(!strcmp(s.said, "There is nothing more inside."));

    free(logic);
}

/* T2-4: with confirm_pickups an examined pickup is offered, and only a yes to one that is still there takes it. */
static void test_confirm_pickups(void) {
    PeImpLogicBuilder *b = pe_imp_logic_begin(PE_IMP_RE2, 0, 0x0C, 0);
    CHECK(b != NULL);
    if (!b) return;
    const uint8_t manual = PE_RE_SAT_PLAYER | PE_RE_SAT_MANUAL | PE_RE_SAT_FRONT;
    const PeImpTrigger drawer = {
        .zone = {.id = 4, .sce = PE_RE_ZONE_DRAWER, .sat = manual, .floor = 0,
                 .x = {-1000, -500, -500, -1000}, .z = {-500, -500, 500, 500}},
        .data = {5, 0, 5, 0, 0, 0}
    };
    const PeImpPickup items[2] = {
        {.zone = {.id = 5, .sce = PE_RE_ZONE_ITEM, .sat = manual, .floor = 0,
                  .x = {-1000, -500, -500, -1000}, .z = {-500, -500, 500, 500}}, .item = 0x20, .count = 15, .flag = 12},
        {.zone = {.id = 6, .sce = PE_RE_ZONE_ITEM, .sat = manual, .floor = 0,
                  .x = {500, 1000, 1000, 500}, .z = {-500, -500, 500, 500}}, .item = 0x20, .count = 10, .flag = 13},
    };
    CHECK(!pe_imp_logic_add_trigger(b, &drawer, 1));
    CHECK(!pe_imp_logic_add_pickup(b, items, 2));
    PeImpRoomLogic *logic = pe_imp_logic_finish(b);
    CHECK(logic != NULL);
    if (!logic) return;

    static PeReSession s;
    char why[64] = "";
    memset(&s, 0, sizeof s);
    s.game = pe_re_game_named("re2");
    s.logic = logic;
    s.auto_message = -1;
    s.at_zone = 255;
    s.confirm_pickups = 1;
    s.x = 200.0; s.facing = 3072;                           /* facing +X, toward pickup 6 */

    CHECK(pe_re_session_take_offered(&s) == PE_RE_STAY);    /* a yes to nothing */

    /* asked, and nothing is taken before the answer or after a no */
    CHECK(pe_re_session_step(&s, NULL, 200.0, 0.0, 1, why, sizeof why) == PE_RE_OFFER);
    CHECK(!strncmp(s.said, "Take the ", 9) && strstr(s.said, "(10)?"));
    CHECK(!pe_re_has(&s.progress, 0x20));
    CHECK(!s.asking);
    s.offered = 0;
    CHECK(pe_re_session_take_offered(&s) == PE_RE_STAY);
    CHECK(!pe_re_has(&s.progress, 0x20));

    /* stale: the room was left and entered again while the question was up */
    CHECK(pe_re_session_step(&s, NULL, 200.0, 0.0, 1, why, sizeof why) == PE_RE_OFFER);
    s.room_loads++;
    CHECK(pe_re_session_take_offered(&s) == PE_RE_STAY);
    CHECK(!pe_re_has(&s.progress, 0x20));

    /* stale: another item is in its place */
    CHECK(pe_re_session_step(&s, NULL, 200.0, 0.0, 1, why, sizeof why) == PE_RE_OFFER);
    s.offer.item = 0x21;
    CHECK(pe_re_session_take_offered(&s) == PE_RE_STAY);
    CHECK(!pe_re_has(&s.progress, 0x20) && !pe_re_has(&s.progress, 0x21));

    /* yes takes it once; a second yes takes nothing */
    CHECK(pe_re_session_step(&s, NULL, 200.0, 0.0, 1, why, sizeof why) == PE_RE_OFFER);
    CHECK(pe_re_session_take_offered(&s) == PE_RE_SAID);
    CHECK(pe_re_has(&s.progress, 0x20));
    const PeReProgress after = s.progress;
    CHECK(pe_re_session_take_offered(&s) == PE_RE_STAY);
    CHECK(!memcmp(&after, &s.progress, sizeof after));

    /* stale: taken by something else meanwhile */
    s.x = -200.0; s.facing = 1024;                          /* the drawer */
    pe_re_give(&s.progress, 0x1F, 1);
    CHECK(pe_re_session_step(&s, NULL, -200.0, 0.0, 1, why, sizeof why) == PE_RE_OFFER);
    CHECK(pe_re_flag(&s.progress.flags, PE_RE_FG_KEY, 5));  /* unlocked, its item still inside */
    s.confirm_pickups = 0;
    CHECK(pe_re_session_step(&s, NULL, -200.0, 0.0, 1, why, sizeof why) == PE_RE_SAID);
    const PeReProgress taken = s.progress;
    s.offered = 1;
    CHECK(pe_re_session_take_offered(&s) == PE_RE_STAY);
    CHECK(!memcmp(&taken, &s.progress, sizeof taken));
    free(logic);
}

/* T0-22: one place to add a game. RE2's pack lists every rule family the lookups return; a made-up game
 * registers its own pack and gets its own rules, and none of RE2's behaviour. */
static PeReItemCategory fixture_category(uint16_t item) { return item == 0x09 ? PE_RE_CAT_KEY : PE_RE_CAT_MISC; }
static const PeReCombineRecipe k_fixture_recipe = {0x05, 0x06, 0x09, 1, 1, 1, 0};
static const PeReCombineRecipe *fixture_recipe(uint16_t a, uint16_t b) {
    return (a == 0x05 && b == 0x06) || (a == 0x06 && b == 0x05) ? &k_fixture_recipe : NULL;
}
static const PeReItemRules k_fixture_items = {.game = "fixture", .box_slots = 8, .category = fixture_category,
                                              .combine_recipe = fixture_recipe};
static int fixture_life(unsigned kind) { return kind == 0x10 ? 50 : 100; }

static void test_game_packs(void) {
    const PeReGamePack *re2 = pe_re_game_pack("re2");
    CHECK(re2 && re2 == &pe_re_game_pack_re2 && pe_re_game_pack_first() == re2);
    CHECK(!pe_re_game_pack("nope") && !pe_re_game_pack(NULL) && !pe_re_game_pack(""));
    /* every family lookup is the pack's table */
    CHECK(pe_re_item_rules("re2") == re2->items && pe_re_battle_rules("re2") == re2->battle);
    CHECK(pe_re_computer_rules("re2") == re2->computers && pe_re_object_rules("re2") == re2->objects);
    CHECK(pe_re_question_rules("re2") == re2->questions && pe_re_reach_rules("re2") == re2->reaches);
    CHECK(pe_re_react_rules("re2") == re2->reactions && pe_re_skip_rules("re2") == re2->skips);
    CHECK(pe_re_tank_rule("re2") == re2->tank && pe_re_tuning_for("re2", 0) == &re2->tuning[0]);
    for (int i = 0; i < PE_RE_GAMES; i++) {   /* every game the store knows maps back from the importer's number */
        const PeReGame *g = pe_re_game(i);
        CHECK(pe_re_game_imported_as(g->imp_game) == g);
    }

    static PeReGamePack fixture;
    memset(&fixture, 0, sizeof fixture);
    fixture.game = "fixture";
    fixture.items = &k_fixture_items;
    fixture.easy_life_percent = fixture_life;
    fixture.melee_item = 0x07;
    CHECK(pe_re_game_pack_register(NULL) == -1 && pe_re_game_pack_register(&pe_re_game_pack_re2) == -1);
    CHECK(pe_re_game_pack_register(&fixture) == 0 && pe_re_game_pack_register(&fixture) == -1);
    CHECK(pe_re_game_pack("fixture") == &fixture && pe_re_item_rules("fixture") == &k_fixture_items);
    /* what it leaves out, it doesn't have: no RE2 tables stand in */
    CHECK(!pe_re_battle_rules("fixture") && !pe_re_tank_rule("fixture") && !pe_re_reach_rules("fixture"));
    CHECK(!pe_re_skip_rules("fixture") && !pe_re_react_rules("fixture") && !pe_re_computer_rules("fixture"));
    CHECK(pe_re_tuning_for("fixture", 0) != &re2->tuning[0]);

    static const PeReGame game = {"fixture", "Fixture", 0, 0, 1, .players = 0};
    static PeReSession s;
    memset(&s, 0, sizeof s);
    s.game = &game;
    CHECK(pe_re_session_pack(&s) == &fixture);
    pe_re_session_new_game_mode(&s, PE_RE_MODE_EASY);         /* the flags, but none of RE2's kit */
    CHECK(pe_re_flag(&s.progress.flags, PE_RE_FG_SYSTEM, PE_RE_SYS_EASY_MODE) && !s.progress.held && !s.progress.boxed);
    CHECK(pe_re_session_life_percent(&s, 0x10) == 50 && pe_re_session_life_percent(&s, 0x36) == 100);
    CHECK(pe_re_combined(&s, 0x06, 0x05) == 0x09 && !pe_re_combined(&s, 0x38, 0x39));
    CHECK(!pe_re_session_alligator(&s, 0) && !pe_re_session_final_tyrant(&s, 0) && pe_re_session_ready_boss(&s) == -1);
    CHECK(pe_re_weapon_melee("fixture", 0x07) && !pe_re_weapon_melee("fixture", 0x01) && pe_re_weapon_melee("re2", 0x01));
    char look[48];
    CHECK(pe_re_weapon_look_id("fixture", 0, 0x02, 0, look, sizeof look) == -1 && !look[0]);
    PeReEnemyPlacement e = {0};
    e.kind = 0x10;
    CHECK(pe_re_session_walk_speed(&s, &e) == 0 && !pe_re_session_walk_sound(&s, 0, 0, 0));
    /* none of RE2's music, movies, title entry, names, enemy rules or chase */
    CHECK(pe_re_session_music_room(&s, 0, 0) == -1 && !fixture.music && !fixture.movies && !fixture.title);
    CHECK(!strcmp(pe_re_player_name(&fixture, 0), "Player 1") && !strcmp(pe_re_player_name(&fixture, 1), "Player 2"));
    CHECK(!fixture.pursuer && !fixture.list_enemy && pe_re_session_chase_field(&s, NULL, NULL, 0, 0, 0, 0, NULL, 0, 0, 0) == 0);
    /* RE2's pack carries each of them */
    CHECK(re2->music && re2->movies && re2->title && re2->pursuer && re2->list_enemy && re2->music_room);
    CHECK(!strcmp(pe_re_player_name(re2, 1), "Claire") && re2->player_assets[0] && re2->extra_player_asset);
    CHECK(pe_re_item_rules("re2")->save_token_name && !k_fixture_items.save_token_name);
    char why[96] = "";
    static PeReSession hunk;
    CHECK(pe_re_session_start_hunk(&hunk, NULL, &game, why, sizeof why) == -1 && why[0]);
    /* the RE2 session still gets RE2's */
    memset(&s, 0, sizeof s);
    s.game = pe_re_game_named("re2");
    CHECK(pe_re_combined(&s, 0x39, 0x38) == 0x37 && pe_re_combined(&s, 0x41, 0x40) == 0x42);
    CHECK(!pe_re_combined(&s, 0x21, 0x21));                   /* herbs mix in the menu, not in the story */
    pe_re_game_pack_unregister("fixture");
    CHECK(!pe_re_game_pack("fixture") && !pe_re_item_rules("fixture"));
}

int main(int argc, char **argv) {
    pe_imp_world_types_register();   /* the room types a scan stores (pe_imp_world.h) */
    if (argc == 3 && !strcmp(argv[1], "--host-store")) return re_headless_smoke(argv[2], 0) != 0;
    test_game_packs();
    test_re2_rig_mapping();
    test_player_reaction();
    test_player_struck();
    test_boss_kills();
    test_kill_shakes();
    test_battle_feedback();
    test_title_switcher();
    test_re2_own_functions();
    test_run_to_yield();
    test_ground_enemy_variants();
    test_g_arm_trip();
    test_move_pocket_ammo();
    test_item_get();
    test_side_pack();
    test_weapon_chg_slot();
    test_door_squeeze();
    test_se_tones();
    test_sound_3d();
    test_weapon_look_id();
    test_room_moves_reset();
    test_poison();
    test_aot_on_door_stops();
    test_aot_on_door_then_message();
    test_script_door_changes_room();
    test_movie_script();
    test_pushable_objects_and_puzzles();
    test_confirm_pickups();
    test_system_and_voice_bits();
    test_condition_checks();
    test_cut_be_set();
    test_heal_and_poison_clear();
    test_calc_shifts();
    test_member_fields();
    test_aot_sets();
    test_aot_on_now();
    test_cut_replace_timing();
    test_obj_model_set();
    test_scene_objects();
    test_obj_model_parent();
    test_super_parts();
    test_item_models();
    test_message_stop();
    test_message_without_reader();
    test_room_question();
    test_room_computers();
    test_zone_move_damage();
    test_room_se_waves();
    test_bgm_control_bytes();
    test_partner_held();
    test_weapon_change();
    test_effect_volume();
    test_sleep_counts();
    test_plc_flg();
    test_screen_fades();
    test_screen_shake();
    test_actor_looks();
    test_room_looks();
    test_door_scene();
    test_door_sounds();
    test_new_game_modes();
    test_espr3d_effects();
    test_room_light_sampling();
    test_floor_surface_footsteps();
    test_walk_sound();
    test_texture_slots();
    test_asset_ids();
    test_map_screen();
    test_vibration();
    test_extreme_placements();
    test_map_flg_and_first_visit();
    test_player_condition();
    test_ex_data_groups();
    test_music_table_script();
    test_part_commands();
    test_parts_any_work();
    test_enemy_routines();
    test_entrance_routines();
    test_travel_routines();
    test_partner_em_set();
    test_em_set_neck();
    test_partner_walk();
    test_partner_route();
    test_cut_chg_keeps_picture();
    test_movie_rules();
    test_plc_rot_stop();
    test_cut_no_at_once();
    test_partner_flag_after_scripts();
    test_partner_as_enemy();
    test_background_scroll();
    test_cutscene_turn();
    test_person_walk_clips();
    test_zombie_grab();
    test_wall_arm();
    test_wall_arm_waits();
    test_zombie_break_in();
    test_crow_fly_in();
    test_zombie_window_reach();
    test_reach_rules();
    test_walk_axes_through_cut();
    test_tank_rule();
    test_borrowed_moves();
    const char *effect_store = getenv("PE_TEST_RE2_STORE");
    if (effect_store && *effect_store) {
        test_room_effects(effect_store);
        test_kendo_zombies(effect_store);
        test_re2_script_mask_groups(effect_store);
        test_kendo_player_control(effect_store);
        test_climb_camera_floors(effect_store);
        test_reciprocal_camera_overlap(effect_store);
        test_enemy_room_bindings(effect_store);
        test_ground_enemy_assets(effect_store);
    }
    char why[200] = "";

    {   /* Story triggers depend on the room's live work fields, including the train's parked flag. */
        PeReSession boss = {.game = pe_re_game_named("re2"), .stage = 4, .room = 9};
        int16_t *work = boss.run.works[2];
        work[0] = 1;
        work[PE_RE_MEMBER_ID] = 0x31;
        work[PE_RE_MEMBER_SCE_FREE0] = 1;
        CHECK(pe_re_session_ready_boss(&boss) == -1);
        work[PE_RE_MEMBER_SCE_FREE0] = 3;
        CHECK(pe_re_session_ready_boss(&boss) == -1);
        work[PE_RE_MEMBER_SCE_FREE0] = 4;
        CHECK(pe_re_session_ready_boss(&boss) == 0);
        work[PE_RE_MEMBER_ID] = 0x33;
        work[PE_RE_MEMBER_SCE_FREE0] = 3;
        CHECK(pe_re_session_ready_boss(&boss) == -1);
        work[PE_RE_MEMBER_SCE_FREE1] = 1;
        CHECK(pe_re_session_ready_boss(&boss) == 0);
        boss.stage = 5; boss.room = 0x17;
        work[PE_RE_MEMBER_ID] = 0x34;
        work[PE_RE_MEMBER_SCE_FREE0] = 0;
        CHECK(pe_re_session_ready_boss(&boss) == -1);
        boss.run.em_ready[0] = 1;
        CHECK(pe_re_session_ready_boss(&boss) == 0);
        CHECK(!pe_re_session_beaten(&boss, 0, 0xff) && pe_re_session_ready_boss(&boss) == -1);
        boss.stage = 6; boss.room = 4;
        boss.run.em_dead[0] = 0;
        work[PE_RE_MEMBER_ID] = 0x36;
        work[PE_RE_MEMBER_SCE_FREE0] = 1;
        work[PE_RE_MEMBER_TYPE] = (int16_t)0x8000;
        CHECK(pe_re_session_ready_boss(&boss) == -1);
        work[PE_RE_MEMBER_TYPE] = 0;
        CHECK(pe_re_session_ready_boss(&boss) == 0);
    }

    /* A script can replace or move a placement without changing the list length. */
    {
        const PeReEnemyPlacement original[] = {{.slot = 1, .kind = 3, .killed_flag = 8, .x = 20}};
        PeReEnemyPlacement updated[] = {original[0]};
        CHECK(pe_re_enemy_lists_equal(original, updated, 1));
        updated[0].x = 21;
        CHECK(!pe_re_enemy_lists_equal(original, updated, 1));
        updated[0] = original[0];
        updated[0].kind = 4;
        CHECK(!pe_re_enemy_lists_equal(original, updated, 1));
        CHECK(pe_re_enemy_lists_equal(original, updated, 0));
    }

    /* zones: a square and a slanted four-corner zone */
    int16_t x[4], z[4];
    rect(x, z, 0, 0, 1000, 1000);
    CHECK(pe_re_in_quad(x, z, 500, 500) && !pe_re_in_quad(x, z, 1500, 500) && !pe_re_in_quad(x, z, 500, -1));
    const int16_t sx[4] = {0, 1000, 1500, 500}, sz[4] = {0, 0, 1000, 1000};
    CHECK(pe_re_in_quad(sx, sz, 1200, 800) && !pe_re_in_quad(sx, sz, 100, 800));

    /* the game's zone check (pe_re_zone.h) on made-up zones */
    {
        double fx, fz;
        pe_re_front(0, 0, 0, &fx, &fz);
        CHECK(fx > -1 && fx < 1 && fz > -621 && fz < -619);    /* facing 0: -z */
        pe_re_front(0, 0, 1024, &fx, &fz);
        CHECK(fx > -621 && fx < -619 && fz > -1 && fz < 1);    /* 1024: -x */
        CHECK(pe_re_scd_keys(0x0040) == (1u << 6 | 1u << 7 | 1u << 12));   /* Cross */
        CHECK(pe_re_scd_keys(0x1000) == (1u << 0 | 1u << 4) && pe_re_scd_keys(0x0020) == 1u << 14);
        PeImpTrigger tz[4];
        memset(tz, 0, sizeof tz);
        tz[0].zone.id = 3, tz[0].zone.sce = PE_RE_ZONE_MESSAGE, tz[0].zone.sat = 0x31;      /* examine, in front */
        rect(tz[0].zone.x, tz[0].zone.z, 0, 0, 1000, 1000);
        tz[0].data[0] = 7;
        tz[1].zone.id = 1, tz[1].zone.sce = PE_RE_ZONE_NOTHING, tz[1].zone.sat = 0x31;      /* kind 0: only F_atari */
        rect(tz[1].zone.x, tz[1].zone.z, 0, 0, 1000, 1000);
        tz[2].zone.id = 4, tz[2].zone.sce = PE_RE_ZONE_EVENT, tz[2].zone.sat = 0x41;        /* walk-in, underfoot */
        rect(tz[2].zone.x, tz[2].zone.z, 0, 1000, 1000, 2000);
        tz[2].data[0] = 10, tz[2].data[3] = 2;
        tz[3].zone.id = 5, tz[3].zone.sce = PE_RE_ZONE_FLAG, tz[3].zone.sat = 0x41, tz[3].zone.floor = 1;   /* upstairs */
        rect(tz[3].zone.x, tz[3].zone.z, 0, 1000, 1000, 2000);
        PeImpLogicBuilder *zb = pe_imp_logic_begin(PE_IMP_RE2, 0, 0, 0);
        CHECK(zb && !pe_imp_logic_add_trigger(zb, tz, 4));
        PeImpRoomLogic *zl = pe_imp_logic_finish(zb);
        CHECK(zl != NULL);
        if (zl) {
            PeReProgress zp;
            PeReZoneHit hit[4];
            memset(&zp, 0, sizeof zp);
            int16_t *w = zp.flags.work;
            w[0] = w[1] = -1;
            /* standing in it facing away: the front point is outside; facing it from 620 off: a hit */
            CHECK(pe_re_zone_check(zl, NULL, &zp, 500, 500, 2048, 0, 1, w, hit, 1) == 0 && w[0] == -1);
            CHECK(pe_re_zone_check(zl, NULL, &zp, 500, 1100, 0, 0, 1, w, hit, 1) == 1 && hit[0].id == 3 &&
                  hit[0].data[0] == 7 && w[0] == 3);           /* zone 1 (kind 0) hit first, looked past */
            CHECK(pe_re_zone_check(zl, NULL, &zp, 500, 1100, 0, 0, 0, w, hit, 4) == 1 && hit[0].id == 4 && w[1] == 4);
            CHECK(pe_re_zone_check(zl, NULL, &zp, 500, 1500, 0, 1, 0, w, hit, 4) == 1 && hit[0].id == 5);   /* floor 1 */
            CHECK(pe_re_zone_check(zl, NULL, &zp, 500, 5000, 0, 0, 0, w, hit, 4) == 0);
            free(zl);
        }
    }
    {   /* Water_ck: a water zone's surface y wherever it lies, whatever its floor and check bits */
        PeImpTrigger wz[2];
        memset(wz, 0, sizeof wz);
        wz[0].zone.id = 2, wz[0].zone.sce = PE_RE_ZONE_WATER, wz[0].zone.sat = 0x41, wz[0].zone.floor = 3;
        rect(wz[0].zone.x, wz[0].zone.z, 0, 0, 1000, 1000);
        wz[0].data[0] = (uint8_t)(-600 & 0xFF), wz[0].data[1] = (uint8_t)((-600 >> 8) & 0xFF);   /* -600 */
        wz[1].zone.id = 6, wz[1].zone.sce = PE_RE_ZONE_MESSAGE, wz[1].zone.sat = 0x41;
        rect(wz[1].zone.x, wz[1].zone.z, 2000, 0, 3000, 1000);
        wz[1].data[0] = 9;
        PeImpLogicBuilder *wb = pe_imp_logic_begin(PE_IMP_RE2, 0, 0, 0);
        CHECK(wb && !pe_imp_logic_add_trigger(wb, wz, 2));
        PeImpRoomLogic *wl = pe_imp_logic_finish(wb);
        CHECK(wl != NULL);
        if (wl) {
            CHECK(pe_re_zone_water(wl, NULL, 500, 500) == -600);
            CHECK(pe_re_zone_water(wl, NULL, 2500, 500) == 0);     /* a message zone isn't water */
            CHECK(pe_re_zone_water(wl, NULL, 500, 1500) == 0);
            CHECK(pe_re_zone_water(NULL, NULL, 500, 500) == 0);
            free(wl);
        }
    }

    /* the pocket (eight slots), losing items, the item box, using an item */
    {
        static PeReProgress ip;
        memset(&ip, 0, sizeof ip);
        for (uint16_t it = 1; it <= PE_RE_POCKET_SLOTS; it++) CHECK(!pe_re_give(&ip, it, 1));
        CHECK(pe_re_give(&ip, 99, 1) < 0 && !pe_re_give(&ip, 3, 5) && ip.held == PE_RE_POCKET_SLOTS);   /* full; stacks */
        CHECK(!pe_re_lose(&ip, 3, 2) && pe_re_has(&ip, 3) && ip.pocket[2].count == 4);
        CHECK(!pe_re_lose(&ip, 3, 0) && !pe_re_has(&ip, 3) && ip.held == 7 && ip.pocket[2].item == 4);   /* moved up */
        CHECK(pe_re_lose(&ip, 3, 0) < 0);
        {   /* Sce_Item_lost2 on a UCHAR: taking 3 of 2 leaves 255, and the slot stays */
            PeReProgress w = {0};
            w.pocket[0] = (PeReHeld){.item = 7, .count = 2}, w.held = 1;
            CHECK(!pe_re_lose(&w, 7, 3) && w.held == 1 && w.pocket[0].count == 255);
            CHECK(!pe_re_lose(&w, 7, 255) && w.held == 0);
        }
        CHECK(!pe_re_box_put(&ip, 0) && ip.boxed == 1 && ip.box[0].item == 1 && !pe_re_has(&ip, 1) && ip.held == 6);
        CHECK(!pe_re_give(&ip, 1, 2) && !pe_re_box_put(&ip, ip.held - 1) && ip.boxed == 1 && ip.box[0].count == 3);
        CHECK(!pe_re_box_take(&ip, 0) && ip.boxed == 0 && pe_re_has(&ip, 1) && pe_re_box_take(&ip, 0) < 0);
        while (ip.held < PE_RE_POCKET_SLOTS) pe_re_give(&ip, (uint16_t)(50 + ip.held), 1);
        ip.box[0].item = 77, ip.box[0].count = 1, ip.boxed = 1;
        CHECK(pe_re_box_take(&ip, 0) < 0 && ip.boxed == 1);   /* pocket full: stays in the box */
        static PeReSession us;
        memset(&us, 0, sizeof us);
        us.game = pe_re_game_named("re2");
        pe_re_give(&us.progress, 0x40, 1);
        us.progress.flags.work[PE_RE_WORK_USE_ID] = -1;
        CHECK(pe_re_session_use(&us, 0x40) == PE_RE_SAID && strstr(us.said, "can't use") &&
              us.progress.flags.work[PE_RE_WORK_USE_ID] == -1);
        pe_re_flag_set(&us.progress.flags, PE_RE_FG_USE, 0x40, 1);
        CHECK(pe_re_session_use(&us, 0x40) == PE_RE_STAY && us.progress.flags.work[PE_RE_WORK_USE_ID] == 0x40);
        CHECK(pe_re_session_use(&us, 0x41) == PE_RE_STAY && us.uses == 1);   /* not held: nothing */
    }

    /* a made-up room: camera 0 -> 1 past x 2000, back past x 1800; a door at the far end */
    PeImpLogicBuilder *b = pe_imp_logic_begin(PE_IMP_RE2, 0, 0, 0);
    PeImpCameraZone cz[4];                  /* as RE2 stores them: each camera's own area first */
    memset(cz, 0, sizeof cz);
    for (int i = 0; i < 4; i++) cz[i].flag = 0xff01;  /* enabled on every floor */
    cz[0].from = 0, cz[0].to = 0, rect(cz[0].x, cz[0].z, 0, 0, 2100, 1000);
    cz[1].from = 0, cz[1].to = 1, rect(cz[1].x, cz[1].z, 2000, 0, 4000, 1000);
    cz[2].from = 1, cz[2].to = 0, rect(cz[2].x, cz[2].z, 0, 0, 4000, 1000);   /* camera 1's area, not a switch */
    cz[3].from = 1, cz[3].to = 0, rect(cz[3].x, cz[3].z, 0, 0, 1800, 1000);
    PeImpDoor door;
    memset(&door, 0, sizeof door);
    rect(door.zone.x, door.zone.z, 3800, 0, 4000, 1000);
    door.stage = 14, door.room = 0xEE, door.camera = 2, door.next_x = 100, door.next_z = 200, door.next_dir = 1024;
    CHECK(b && !pe_imp_logic_add_camera_zone(b, cz, 4) && !pe_imp_logic_add_door(b, &door, 1));
    PeImpRoomLogic *l = pe_imp_logic_finish(b);
    CHECK(l != NULL);
    if (l) {
        CHECK(pe_re_camera_at(l, 0, 0, 1000, 500) == 0 && pe_re_camera_at(l, 0, 0, 2500, 500) == 1);
        CHECK(pe_re_camera_at(l, 1, 0, 1900, 500) == 1 && pe_re_camera_at(l, 1, 0, 1000, 500) == 0);   /* no flicker at the seam */
        CHECK(pe_re_camera_at(l, 1, 0, 3000, 500) == 1);          /* in camera 1's own area: stays */
        /* Joint_trans2's Cccut: a character shows only in the shown camera's own area */
        CHECK(pe_re_in_camera_area(l, NULL, 0, 1000, 500) && !pe_re_in_camera_area(l, NULL, 0, 3000, 500));
        CHECK(pe_re_in_camera_area(l, NULL, 1, 3000, 500) && !pe_re_in_camera_area(l, NULL, 1, 3000, 5000));
        CHECK(pe_re_in_camera_area(l, NULL, 9, 3000, 5000));       /* a camera with no zone hides nobody */
        CHECK(pe_re_in_camera_area(NULL, NULL, 0, 3000, 5000));
        {
            PeReScdRun swapped;                                    /* cut_replace: camera 0 shows 1's view */
            memset(&swapped, 0, sizeof swapped);
            swapped.cut_swapped = 1, swapped.cut_from[0] = 1;
            CHECK(pe_re_in_camera_area(l, &swapped, 0, 3000, 500));
        }
        PeImpDoor d;
        CHECK(pe_re_door_at(l, NULL, 3900, 500, &d) == 0 && d.room == 0xEE && pe_re_door_at(l, NULL, 3000, 500, NULL) < 0);
        PeReSession s;                                          /* steps on a session holding it */
        memset(&s, 0, sizeof s);
        s.game = pe_re_game_named("re2"), s.logic = l;
        CHECK(pe_re_session_step(&s, s_store, 1000, 500, 0, why, sizeof why) == PE_RE_STAY && s.camera == 0);
        CHECK(pe_re_session_step(&s, s_store, 2500, 500, 0, why, sizeof why) == PE_RE_CAMERA && s.camera == 1);
        CHECK(pe_re_session_step(&s, s_store, 3900, 500, 0, why, sizeof why) == PE_RE_STAY);   /* no Cross */
        CHECK(pe_re_session_step(&s, s_store, 3900, 500, 1, why, sizeof why) == PE_RE_STAY && *why);   /* room F-EE: no such room */
        printf("made-up door: %s\n", why);
        pe_re_session_end(&s);                                  /* frees l */
    }

    /* rules on made-up records: a keyed door, a bolted pair, a pickup, a message */
    PeReProgress pr;
    memset(&pr, 0, sizeof pr);
    PeImpDoor kd;
    char say[200];
    memset(&kd, 0, sizeof kd);
    kd.lock_id = 138, kd.lock_type = 88;
    CHECK(pe_re_door_try(&pr, &kd, NULL, say, sizeof say) == PE_RE_DOOR_LOCKED && !strcmp(say, "It's locked. It needs the item 88."));
    CHECK(!pe_re_give(&pr, 88, 1) && pe_re_has(&pr, 88));
    CHECK(pe_re_door_try(&pr, &kd, NULL, say, sizeof say) == PE_RE_DOOR_UNLOCKED && strstr(say, "Used the"));
    CHECK(pe_re_door_try(&pr, &kd, NULL, say, sizeof say) == PE_RE_DOOR_OPEN && !*say);   /* stays open */
    PeImpDoor far = kd, near = kd;                              /* one lock, two sides */
    far.lock_id = near.lock_id = 131, far.lock_type = PE_RE_LOCK_OTHER_SIDE, near.lock_type = PE_RE_LOCK_BOLT;
    CHECK(pe_re_door_try(&pr, &far, NULL, say, sizeof say) == PE_RE_DOOR_LOCKED && strstr(say, "other side"));
    CHECK(pe_re_door_try(&pr, &near, NULL, say, sizeof say) == PE_RE_DOOR_UNLOCKED);
    CHECK(pe_re_door_try(&pr, &far, NULL, say, sizeof say) == PE_RE_DOOR_OPEN);
    b = pe_imp_logic_begin(PE_IMP_RE2, 0, 0, 5);
    PeImpPickup pk[2];
    PeImpTrigger tg;
    memset(pk, 0, sizeof pk), memset(&tg, 0, sizeof tg);
    rect(pk[0].zone.x, pk[0].zone.z, 0, 0, 500, 500), pk[0].item = 88, pk[0].count = 1, pk[0].flag = 4;
    pk[1] = pk[0];                                              /* the same pickup on another branch */
    rect(tg.zone.x, tg.zone.z, 1000, 0, 1500, 500), tg.zone.sce = PE_RE_SCE_MESSAGE, tg.zone.sat = 0x31, tg.data[0] = 1;
    static const char text[] = "\nFirst.\0A paper,#\nnothing useful.\0";
    CHECK(b && !pe_imp_logic_add_pickup(b, pk, 2) && !pe_imp_logic_add_trigger(b, &tg, 1) &&
          !pe_imp_logic_add(b, PE_IMP_LOGIC_TEXT, 2, text, sizeof text - 1));
    l = pe_imp_logic_finish(b);
    CHECK(l != NULL);
    if (l) {
        PeReProgress q;
        PeImpPickup got;
        memset(&q, 0, sizeof q);
        CHECK(pe_re_pickup_at(l, NULL, &q, 100, 100, &got) == 0 && got.item == 88);
        CHECK(!pe_re_take(&q, l, &got, NULL, say, sizeof say) && !strcmp(say, "Picked up the item 88.") && pe_re_has(&q, 88));
        CHECK(pe_re_pickup_at(l, NULL, &q, 100, 100, NULL) < 0);     /* both copies gone: same flag */
        memset(&q, 0, sizeof q);
        got.item = 0x14;
        got.count = 15;
        routed_rounds = 990;
        CHECK(pe_re_take_routed(&q, l, &got, NULL, say, sizeof say, "re2", route_test_pickup) < 0);
        CHECK(routed_rounds == 990 && q.ntaken == 0 && !q.held);
        CHECK(pe_re_pickup_at(l, NULL, &q, 100, 100, NULL) == 0);
        routed_rounds = 900;
        CHECK(!pe_re_take_routed(&q, l, &got, NULL, say, sizeof say, "re2", route_test_pickup));
        CHECK(routed_rounds == 915 && q.ntaken == 1 && !q.held);
        CHECK(pe_re_pickup_at(l, NULL, &q, 100, 100, NULL) < 0);
        {   /* over the carry cap (Classic: one RE2 slot, 250): stays whole and says why; under it, taken */
            const int was = pe_re_tuning_get_preset();
            pe_re_tuning_set_preset(PE_RE_TUNING_CLASSIC);
            memset(&q, 0, sizeof q);
            capped_rounds = 240;
            CHECK(pe_re_take_routed(&q, l, &got, NULL, say, sizeof say, "re2", route_test_capped) < 0);
            CHECK(capped_rounds == 240 && !q.ntaken && strstr(say, "carry any more") != NULL);
            CHECK(pe_re_pickup_at(l, NULL, &q, 100, 100, NULL) == 0);
            capped_rounds = 235;
            CHECK(!pe_re_take_routed(&q, l, &got, NULL, say, sizeof say, "re2", route_test_capped) && capped_rounds == 250);
            pe_re_tuning_set_preset(PE_RE_TUNING_PE_RPG);                       /* RPG: two slots' worth */
            memset(&q, 0, sizeof q);
            capped_rounds = 480;
            CHECK(!pe_re_take_routed(&q, l, &got, NULL, say, sizeof say, "re2", route_test_capped) && capped_rounds == 495);
            pe_re_tuning_set_preset(was);
        }
        memset(&q, 0, sizeof q);
        got.item = 0x07;
        got.count = 5;
        weapon_bag_full = 1;
        CHECK(pe_re_take_equipment_or_item(&q, l, &got, NULL, say, sizeof say, "re2",
                                           route_test_weapon, route_test_pickup) < 0);
        CHECK(!q.ntaken && !q.held && !weapon_grants);
        weapon_bag_full = 0;
        CHECK(!pe_re_take_equipment_or_item(&q, l, &got, NULL, say, sizeof say, "re2",
                                            route_test_weapon, route_test_pickup));
        CHECK(q.ntaken == 1 && !q.held && weapon_grants == 1);
        CHECK(pe_re_take_equipment_or_item(&q, l, &got, NULL, say, sizeof say, "re2",
                                           route_test_weapon, route_test_pickup) < 0 && weapon_grants == 1);
        memset(&q, 0, sizeof q);
        CHECK(!pe_re_take_equipment_or_item(&q, l, &got, NULL, say, sizeof say, "re3",
                                            route_test_weapon, route_test_pickup));
        CHECK(q.ntaken == 1 && pe_re_has(&q, 0x07) && weapon_grants == 1);
        CHECK(pe_re_message_at(l, NULL, 1200, 100) == 1 && pe_re_message_at(l, NULL, 600, 100) < 0);
        CHECK(!pe_re_message(l, 1, say, sizeof say) && !strcmp(say, "A paper, nothing useful."));
        CHECK(!pe_re_message(l, 0, say, sizeof say) && !strcmp(say, "First.") && pe_re_message(l, 2, say, sizeof say));
        free(l);
    }

    /* ramps: a slope rising toward +x to floor 1; stairs rising toward -z from floor 1 to floor 2 */
    static PeRe2RoomCollision ramps;
    memset(&ramps, 0, sizeof ramps);
    ramps.count = 3;
    ramps.entries[0] = (PeRe2Collider){0, 0, 1000, 500, 11, (uint16_t)(1u << 6 | 0u << 4), 1};
    ramps.entries[1] = (PeRe2Collider){2000, 0, 2500, 1000, 12, (uint16_t)(2u << 6 | 3u << 4), 2};
    ramps.entries[2] = (PeRe2Collider){-500, 0, -400, 500, 0, 0, 2, 0x8000, 3};   /* a wall on floor 1 only */
    double gy = 1;
    CHECK(pe_imp_re2_ground(&ramps, 0, 250, &gy) && gy == 0);
    CHECK(pe_imp_re2_ground(&ramps, 400, 250, &gy) && gy == -720 && pe_re_floor_of((int)gy) == 0);
    CHECK(pe_imp_re2_ground(&ramps, 500, 250, &gy) && gy == -900 && pe_re_floor_of((int)gy) == 1);   /* halfway: up, as the game rounds */
    CHECK(pe_imp_re2_ground(&ramps, 1000, 250, &gy) && gy == -1800 && pe_re_floor_of((int)gy) == 1);
    CHECK(pe_imp_re2_ground(&ramps, 2200, 1000, &gy) && gy == -1800);   /* stairs' bottom: their lowest floor */
    CHECK(pe_imp_re2_ground(&ramps, 2200, 0, &gy) && gy == -3600 && pe_re_floor_of((int)gy) == 2);
    CHECK(!pe_imp_re2_ground(&ramps, 1500, 250, &gy));
    CHECK(!pe_imp_re2_blocked_on(&ramps, 0, 500, 250, 50));           /* ramps never block */
    CHECK(pe_imp_re2_blocked_on(&ramps, 1, -450, 250, 50) && !pe_imp_re2_blocked_on(&ramps, 0, -450, 250, 50));
    {   /* shape 10 (SCA_JUMP_DOWN, e.g. 1-18 dumpster sides): blocks walking off floor 1 into midair, open on floor 0 */
        const PeRe2RoomCollision drop = {.count = 1, .entries = {{
            .x0 = -25131, .z0 = -7975, .x1 = -23362, .z1 = -5177, .shape = 10, .type = 0x904a, .floors = 2u, .id = 0xfc0a
        }}};
        CHECK(pe_imp_re2_blocked_on(&drop, 1, -24000, -6500, 50));
        CHECK(!pe_imp_re2_blocked_on(&drop, 0, -24000, -6500, 50));
    }

    /* RPD main hall 2-00: the upper landing's wall exists on floor 0
     * and reaches within Aya's collision radius of the stair midpoint. */
    static const PeRe2RoomCollision rpd_stair = {.count = 2, .entries = {
        {-15614, -22780, -11384, -21700, 12, 0x907c, 3, 0xde0c, 6},
        {-17014, -32000, -9814, -22110, 0, 0x900c, 1, 0xfe80, 24},
    }};
    double stair_x = -13500, stair_y = -1800, stair_z = -23000;
    int stair_floor = 1;
    for (int i = 0; i < 16; i++)
        pe_imp_re2_walk(&rpd_stair, &stair_floor, &stair_x, &stair_y, &stair_z, 0, 100, 280);
    CHECK(stair_z == -21400 && stair_floor == 0 && stair_y == 0);
    for (int i = 0; i < 16; i++)
        pe_imp_re2_walk(&rpd_stair, &stair_floor, &stair_x, &stair_y, &stair_z, 0, -100, 280);
    CHECK(stair_z == -23000 && stair_floor == 1 && stair_y == -1800);
    stair_z = -22220, stair_floor = 0;
    for (int i = 0; i < 8; i++)
        pe_imp_re2_walk(&rpd_stair, &stair_floor, &stair_x, &stair_y, &stair_z, 0, 100, 280);
    CHECK(stair_z == -21420 && stair_floor == 0 && stair_y == 0);
    stair_z = -23000, stair_floor = 1;
    pe_imp_re2_walk(&rpd_stair, &stair_floor, &stair_x, &stair_y, &stair_z, 0, 1600, 280);
    CHECK(fabs(stair_z + 21400) < 0.01 && stair_floor == 0 && stair_y == 0);

    /* Field chase uses the encounter snapshot and the same floor-filtered walls as walking. */
    PeReSession chase = {.game = pe_re_game_named("re2"), .stage = 1};
    PeReEnemyPlacement foes[] = {
        {.slot = 0, .kind = 0x1f, .killed_flag = 1},
        {.slot = 1, .kind = 0x20, .killed_flag = 2, .behaviour = 2, .z = 400},
        {.slot = 2, .kind = 0x1f, .killed_flag = 3, .floor = 1, .y = -1800},
        {.slot = 3, .kind = 0x1f, .killed_flag = 4, .behaviour = 2},
        {.slot = 4, .kind = 0x1f, .killed_flag = 5, .behaviour = 0x4000},
        {.slot = 5, .kind = 0x1f, .killed_flag = 6},
    };
    for (unsigned i = 0; i < sizeof foes / sizeof *foes; i++) {
        chase.run.works[2 + i][0] = 1;
        chase.run.works[2 + i][PE_RE_MEMBER_ID] = foes[i].kind;
    }
    chase.run.task[2].status = 1;
    chase.run.task[2].work = 7;
    static PeRe2RoomCollision chase_room = {
        .count = 1, .entries = {{600, -5000, 660, 5000, 0, 0, 1, 0x8000, 0}}
    };
    CHECK(pe_re_session_chase(&chase, &chase_room, foes, 6, 2300, 0, 0) == 2);
    CHECK(foes[0].x > 0 && foes[1].x > foes[0].x && foes[0].dir == 0);
    CHECK(foes[2].x == 0 && foes[3].x == 0 && foes[4].x == 0 && foes[5].x == 0);
    CHECK(chase.run.works[2][PE_RE_MEMBER_POS_X] == foes[0].x);
    for (int tick = 0; tick < 64; tick++) pe_re_session_chase(&chase, &chase_room, foes, 6, 2300, 0, 0);
    CHECK(foes[0].x < 360 && foes[1].x < 390);  /* each body stops short of the wall */
    pe_imp_re2_collision_set_id(&chase_room, 0, 0);  /* the room script opens it */
    for (int tick = 0; tick < 64; tick++) pe_re_session_chase(&chase, &chase_room, foes, 6, 2300, 0, 0);
    CHECK(foes[0].x > 660 && foes[1].x > 660);
    CHECK(pe_re_session_chase(&chase, &chase_room, foes, 6, 2300, 0, 1) == 1);
    CHECK(foes[2].x > 0 && foes[2].y == -1800);

    /* A dog can skirt a short counter. Its hearing target expires after
     * two field ticks, then it pursues the player again. */
    {
        static PeRe2RoomCollision desk = {
            .count = 1, .entries = {{900, -350, 1100, 350, 0, 0, 1, 0x8000, 0}}
        };
        PeReEnemyPlacement dog = foes[1];
        dog.x = dog.z = dog.dir = 0;
        unsigned listening[PE_RE_ENEMIES_MAX] = {0, 2};
        for (int tick = 0; tick < 2; ++tick)
            CHECK(pe_re_session_chase_field(&chase, &desk, &dog, 1, -3200, 0, 0, listening, 3200, 0, 2400));
        CHECK(!listening[1] && dog.x > 0);
        const int before = dog.x;
        pe_re_session_chase_field(&chase, &desk, &dog, 1, -3200, 0, 0, listening, 3200, 0, 2400);
        CHECK(dog.x < before);
        for (int tick = 0; tick < 200; ++tick) {
            pe_re_session_chase(&chase, &desk, &dog, 1, 3200, 0, 0);
            CHECK(!pe_imp_re2_blocked_on(&desk, 0, dog.x, dog.z, 210));
        }
        CHECK(dog.x > 1100);
        /* Offset walls require first moving up the aisle and then
         * crossing back. Neither constant lateral offset can clear both. */
        static PeRe2RoomCollision aisle = {.count = 2, .entries = {
            {600, -3000, 700, 200, 0, 0, 1, 0x8000, 0},
            {1900, -200, 2000, 3000, 0, 0, 1, 0x8000, 1}
        }};
        dog.x = dog.z = dog.dir = 0;
        for (int tick = 0; tick < 300; ++tick) {
            pe_re_session_chase(&chase, &aisle, &dog, 1, 3600, 0, 0);
            CHECK(!pe_imp_re2_blocked_on(&aisle, 0, dog.x, dog.z, 210));
        }
        CHECK(dog.x > 2000);
    }

    /* Use the behaviour words from the opening street's room script. */
    chase.stage = 0;
    foes[4].behaviour = 0x1040;
    foes[5].behaviour = 0x10c6;
    chase.run.task[2].status = 0;
    CHECK(pe_re_session_chase(&chase, &chase_room, foes + 4, 2, 2300, 0, 0) == 2);
    foes[5].behaviour = 0x50c2;  /* the prone zombie stays down */
    const int prone_x = foes[5].x;
    CHECK(pe_re_session_chase(&chase, &chase_room, foes + 4, 2, 2300, 0, 0) == 1);
    CHECK(foes[5].x == prone_x);
    CHECK(chase.enemy_state[4] == PE_RE_ENEMY_MOVING && chase.enemy_state[5] == PE_RE_ENEMY_PRONE);

    chase.room = 1;
    foes[4].behaviour = 0;
    chase.run.works[6][PE_RE_MEMBER_ROUTINE0] = 8;
    CHECK(!pe_re_session_chase(&chase, &chase_room, foes + 4, 1, 2300, 0, 0));
    CHECK(chase.enemy_state[4] == PE_RE_ENEMY_SCRIPTED);
    chase.run.works[6][PE_RE_MEMBER_ROUTINE0] = 1;
    CHECK(pe_re_session_chase(&chase, &chase_room, foes + 4, 1, 2300, 0, 0) == 1);
    const int before_cut = foes[4].x;
    chase.camera++;
    CHECK(pe_re_session_chase(&chase, &chase_room, foes + 4, 1, 2300, 0, 0) == 1);
    CHECK(foes[4].x > before_cut && chase.run.works[6][PE_RE_MEMBER_POS_X] == foes[4].x);
    const int before_idle = foes[4].x;
    const double stationary_aya = before_idle + 3800; /* outside acquisition, inside retention */
    for (int tick = 0; tick < 3; tick++)
        CHECK(pe_re_session_chase(&chase, &chase_room, foes + 4, 1, stationary_aya, 0, 0) == 1);
    CHECK(foes[4].x > before_idle && chase.run.em_alerted[foes[4].slot]);

    chase.stage = 1;
    foes[4].kind = 0x22;
    chase.run.works[6][PE_RE_MEMBER_ID] = 0x22;
    foes[4].behaviour = 0x4510;
    CHECK(!pe_re_session_chase(&chase, &chase_room, foes + 4, 1, 3100, 0, 0));
    foes[4].behaviour = 0x0510;
    CHECK(pe_re_session_chase(&chase, &chase_room, foes + 4, 1, 3100, 0, 0) == 1);

    /* An idle zombie does not acquire Aya from behind on distance alone.
     * After its idle check, the first turn is bounded and the step is forward. */
    foes[4].kind = 0x1f, foes[4].behaviour = 0, foes[4].dir = 0;
    chase.run.works[6][PE_RE_MEMBER_ID] = 0x1f;
    chase.run.em_alerted[4] = 0;
    chase.run.em_idle_ticks[4] = 0;
    const int zombie_x = foes[4].x;
    CHECK(!pe_re_session_chase(&chase, &chase_room, foes + 4, 1, zombie_x - 2500, 0, 0));
    CHECK(foes[4].x == zombie_x && foes[4].dir == 0);
    chase.run.em_idle_ticks[4] = 299;
    CHECK(pe_re_session_chase(&chase, &chase_room, foes + 4, 1, zombie_x - 2500, 0, 0) == 1);
    CHECK(foes[4].dir == 4096 - 24 && foes[4].x > zombie_x);

    /* A no-defeat-flag crawler animates and advances as field scenery. */
    foes[4].behaviour = 0x2003, foes[4].killed_flag = 0xff, foes[4].dir = 0;
    CHECK(!pe_re2_proximity_enemy(&foes[4], 0));
    CHECK(pe_re_session_chase(&chase, &chase_room, foes + 4, 1, foes[4].x + 2400, 0, 0) == 1);
    CHECK(chase.enemy_state[4] == PE_RE_ENEMY_MOVING);
    foes[4].behaviour = 5;
    CHECK(!pe_re_session_chase(&chase, &chase_room, foes + 4, 1, 2300, 0, 0));
    CHECK(chase.enemy_state[4] == PE_RE_ENEMY_CORPSE);
    foes[4].behaviour = 8;
    CHECK(!pe_re_session_chase(&chase, &chase_room, foes + 4, 1, 2300, 0, 0));
    CHECK(chase.enemy_state[4] == PE_RE_ENEMY_FEEDING);
    foes[4].behaviour = 0x0a;
    CHECK(!pe_re_session_chase(&chase, &chase_room, foes + 4, 1, 2300, 0, 0));
    CHECK(chase.enemy_state[4] == PE_RE_ENEMY_VARIANT);

    char id[PE_IMP_ID_MAX];
    pe_re_logic_id("re2", 0, 0x0a, 1, id, sizeof id);
    CHECK(!strcmp(id, "re2:logic/10a-1"));
    pe_re_logic_id("re3", 1, 0x10, 0, id, sizeof id);
    CHECK(!strcmp(id, "re3:logic/210"));
    pe_re_room_id("re1", 0, 6, id, sizeof id);
    CHECK(!strcmp(id, "re1:room/106"));
    CHECK(pe_re_game_named("re2")->playable && !pe_re_game_named("re1")->playable && !pe_re_game_named("dc1"));

    CHECK(!re_headless_smoke(NULL, 0));
    const char *re2 = getenv("PE_TEST_RE2_DISC");
    if (!re2 || !*re2) {
        printf("PE_TEST_RE2_DISC not set: the RE2 walk skipped\n");
        printf(s_fail ? "re session FAILED\n" : "re session passed\n");
        return s_fail;
    }
    PeImpScan sc;
    pe_imp_registry_reset();
    CHECK(!pe_imp_add_reader(&g_re2_logic_ps1) && !pe_imp_add_reader(&g_re2_rooms_ps1) && !pe_imp_add_reader(&g_re2_items_ps1) &&
          !pe_imp_add_reader(&g_re2_door_ps1) && !pe_imp_add_reader(&g_re2_sound_ps1) && !pe_imp_add_reader(&g_re2_voice_ps1) &&
          !pe_imp_add_reader(&g_re2_exe_tables_ps1) && !pe_imp_add_reader(&g_re2_core_effects_ps1) &&
          !pe_imp_add_reader(&g_re2_core_bank_ps1) && !pe_imp_add_reader(&g_re2_core_palette_ps1));
    CHECK(!pe_imp_set_naming("re2", g_re2_naming));
    CHECK(!pe_imp_scan(s_store, re2, NULL, &sc));
    const PeReGame *g = pe_re_game_named("re2");
    CHECK(pe_re_imported(s_store, g) && !pe_re_imported(s_store, pe_re_game_named("re3")));
    test_disc_exe_tables();
    test_disc_room_sounds();

    PeReSession probe;
    const unsigned scenario = pe_re_session_start(&probe, s_store, g, 0, why, sizeof why) != 0;
    pe_re_session_end(&probe);
    CHECK(!re_headless_smoke(s_store, scenario));
    test_scene_actors(scenario);
    test_kendo_common_effects(g, scenario);
    test_room_starts_unstopped(g, scenario);
    test_lift_carries_player(g, scenario);
    test_mr_x(g, scenario);
    test_licker(g, scenario);
    test_licker_variants(g, scenario);
    test_adult_g(g, scenario);
    test_scripted_clips(g, scenario);
    test_cut_replace(g, scenario);
    test_alligator(g, scenario);
    test_lift_boss(g, scenario);
    test_final_tyrant(g, scenario);

    /* every room reachable through doors from the street, breadth first */
    static uint32_t queue[ROOMS_MAX];
    static uint8_t seen[16][256];
    int head = 0, tail = 0, doors = 0, missing = 0, no_camera = 0, blocked = 0, stuck = 0, facing_known = 0, facing_re = 0, facing_stage = 0;
    PeReSession s;
    CHECK(!pe_re_session_start(&s, s_store, g, scenario, why, sizeof why));
    pe_re_session_end(&s);
    queue[tail++] = g->stage << 8 | g->room, seen[g->stage][g->room] = 1;
    while (head < tail) {
        const uint32_t stage = queue[head] >> 8, room = queue[head] & 0xFF;
        head++;
        char lid[PE_IMP_ID_MAX];
        PeImpRoomLogic *rl = NULL;
        pe_re_logic_id("re2", stage, room, scenario, lid, sizeof lid);
        if (pe_imp_catalog_roomlogic(s_store, lid, &rl, NULL, 0)) continue;
        uint32_t n = 0;
        pe_imp_logic_section(rl, PE_IMP_LOGIC_DOOR, &n, NULL);
        for (uint32_t i = 0; i < n; i++) {
            PeImpDoor d;
            if (pe_imp_logic_door(rl, i, &d)) continue;
            doors++;
            const uint32_t ts = d.stage == PE_RE_STAGE_HERE ? stage : d.stage;
            if (ts >= 16) { missing++; continue; }
            PeReSession t;                                  /* take the door as the runtime does */
            memset(&t, 0, sizeof t);
            t.game = g, t.player = scenario;
            if (pe_re_session_enter(&t, s_store, ts, d.room, d.camera, d.next_x, d.next_z, d.next_dir, NULL, 0)) {
                missing++;
                continue;
            }
            char rid[PE_IMP_ID_MAX];
            PeImpImageSet *set = NULL;
            pe_re_room_id("re2", ts, d.room, rid, sizeof rid);
            if (pe_imp_catalog_imageset(s_store, rid, &set, NULL, 0) || d.camera >= set->count) no_camera++;
            uint32_t coll = 0;
            const uint8_t *data = pe_imp_logic_section(t.logic, PE_IMP_LOGIC_COLL, NULL, &coll);
            PeRe2RoomCollision c;
            if (data && !pe_imp_re2_collision_all(data, coll, &c)) {
                const int fl = pe_re_floor_of(d.next_y);
                double fx = d.next_x, fz = d.next_z;
                if (pe_imp_re2_blocked_on(&c, (unsigned)fl, fx, fz, 280)) blocked++;
                if (!pe_re_free_spot(&c, fl, &fx, &fz, 280, 2000)) {      /* as the stage places Aya */
                    stuck++;
                    if (getenv("PE_TEST_RE_STUCK"))
                        printf("  stuck: %x%02x door %u -> %x%02x at %d,%d (y %d), %u colliders\n", stage + 1, room, i,
                               ts + 1, d.room, d.next_x, d.next_z, d.next_y, c.count);
                }
            }
            {   /* which way she faces on landing: away from the door back, into the room */
                uint32_t nb = 0;
                double best = 1e18, vx = 0, vz = 0;
                pe_imp_logic_section(t.logic, PE_IMP_LOGIC_DOOR, &nb, NULL);
                for (uint32_t k = 0; k < nb; k++) {
                    PeImpDoor b;
                    if (pe_imp_logic_door(t.logic, k, &b) || b.room != room) continue;
                    double bx = 0, bz = 0;
                    for (int c4 = 0; c4 < 4; c4++) bx += b.zone.x[c4] / 4.0, bz += b.zone.z[c4] / 4.0;
                    const double dd = (bx - d.next_x) * (bx - d.next_x) + (bz - d.next_z) * (bz - d.next_z);
                    if (dd < best) best = dd, vx = d.next_x - bx, vz = d.next_z - bz;
                }
                if (best < 1e18 && (vx || vz)) {
                    const double a = (d.next_dir & 4095) * (acos(-1.0) / 2048.0);
                    facing_known++;
                    facing_re += vx * cos(a) - vz * sin(a) > 0;          /* RE2's Rot_vector: 0 faces +x */
                    const double y = pe_re_facing_of(d.next_dir) * (acos(-1.0) / 2048.0);
                    facing_stage += -vx * sin(y) - vz * cos(y) > 0;      /* as the session turns her: 0 faces -z */
                }
            }
            free(set);
            pe_re_session_end(&t);
            if (!seen[ts][d.room] && tail < ROOMS_MAX) seen[ts][d.room] = 1, queue[tail++] = ts << 8 | d.room;
        }
        free(rl);
    }
    /* every door's sound bank is in the store (as the importer files them) */
    {
        PeImpAsset *assets = NULL;
        const int na = pe_imp_catalog_assets(s_store, "re2", &assets);
        int with = 0, without = 0, waves[4] = {0};
        for (uint32_t st = 0; st < 7; st++)
            for (uint32_t rm = 0; rm < 64; rm++) {
                char lid[PE_IMP_ID_MAX];
                PeImpRoomLogic *rl = NULL;
                pe_re_logic_id("re2", st, rm, scenario, lid, sizeof lid);
                if (pe_imp_catalog_roomlogic(s_store, lid, &rl, NULL, 0)) continue;
                uint32_t n = 0;
                pe_imp_logic_section(rl, PE_IMP_LOGIC_DOOR, &n, NULL);
                for (uint32_t i = 0; i < n; i++) {
                    PeImpDoor d;
                    char sid[PE_IMP_ID_MAX];
                    int found = 0;
                    if (pe_imp_logic_door(rl, i, &d)) continue;
                    for (unsigned w = 1; w <= 4; w++) {
                        pe_re_door_sound_id("re2", &d, w, sid, sizeof sid);
                        for (int a = 0; a < na; a++) if (!strcmp(assets[a].id, sid)) { found = 1, waves[w - 1]++; break; }
                    }
                    found ? with++ : without++;
                }
                free(rl);
            }
        free(assets);
        printf("door sounds: %d doors with their bank, %d without; waves 1-4 present %d %d %d %d\n", with, without,
               waves[0], waves[1], waves[2], waves[3]);
        CHECK(with > 0 && without * 10 <= with);
    }
    printf("door landings facing into the room: %d of %d by RE2's angle, %d by the stage's\n", facing_re, facing_known,
           facing_stage);
    printf("RE2 from the street: %d rooms reached, %d doors, %d to rooms not imported, %d without their camera, "
           "%d onto blocked floor, %d with no free floor near\n", tail, doors, missing, no_camera, blocked, stuck);
    CHECK(tail >= 40 && doors >= 100);
    CHECK(facing_known > 100 && facing_stage == facing_re && facing_stage * 10 >= facing_known * 9);

    /* The detailed key, script and placement expectations below describe Leon A. */
    if (scenario) {
        /* T0-6: every room's scripts on this disc, four seconds each: no task that never yields and no run
         * near the guard; the four rooms Gemini's walk flagged also skip nothing. */
        static const struct { uint32_t st, rm; } claire_clean[] = {{0, 0x03}, {2, 0x05}, {3, 0x04}, {5, 0x05}};
        int script_rooms = 0, named_rooms = 0;
        uint32_t longest = 0;
        for (uint32_t st = 0; st < 7; st++)
            for (uint32_t rm = 0; rm < 64; rm++) {
                char lid[PE_IMP_ID_MAX];
                PeImpRoomLogic *rl = NULL;
                pe_re_logic_id("re2", st, rm, scenario, lid, sizeof lid);
                if (pe_imp_catalog_roomlogic(s_store, lid, &rl, NULL, 0) || !rl) continue;
                int named = 0;
                for (size_t i = 0; i < sizeof claire_clean / sizeof claire_clean[0]; i++)
                    named |= claire_clean[i].st == st && claire_clean[i].rm == rm;
                static PeReScdRun run;
                PeReFlags flags = {0};
                pe_re_scd_run(rl, &flags, NULL, &run);
                for (int f = 0; f < 120; f++) pe_re_scd_tick(rl, &flags, NULL, &run);
                /* 7-05 is a leftover on Claire's disc: no scripts in its file, and no way there */
                uint32_t size = 0, off = 0, len = 0;
                const uint8_t *file = pe_imp_logic_section(rl, PE_IMP_LOGIC_RDT0, NULL, &size);
                const int scripts = file && ((!pe_imp_rdt_section(file, size, 16, &off, &len) && len) ||
                                             (!pe_imp_rdt_section(file, size, 17, &off, &len) && len));
                if (!scripts) {
                    printf("  %x%02x: no scripts in its file (%u bytes)\n", st + 1, rm, (unsigned)size);
                    CHECK(file && !run.ran && st == 6 && rm == 0x05);
                    free(rl);
                    continue;
                }
                if (!run.ran) printf("  %x%02x: its scripts didn't run\n", st + 1, rm);
                if (run.stopped || !pe_re_run_margin_ok(run.guard.longest, 0) || (named && run.skipped))
                    printf("  %x%02x: %d never yielded (at 0x%X), longest run %u, %d skipped\n", st + 1, rm,
                           run.stopped, (unsigned)run.hung_at, (unsigned)run.guard.longest, run.skipped);
                CHECK(run.ran && run.stopped == 0 && pe_re_run_margin_ok(run.guard.longest, 0));
                if (named) CHECK(run.skipped == 0);
                script_rooms++, named_rooms += named;
                if (run.guard.longest > longest) longest = run.guard.longest;
                free(rl);
            }
        printf("Claire's scripts: %d rooms, none stuck, longest run between yields %u\n", script_rooms,
               (unsigned)longest);
        CHECK(script_rooms >= 100 && named_rooms == 4);
        CHECK(missing * 20 <= doors && no_camera == 0 && stuck * 20 <= doors);
        printf(s_fail ? "Claire room walk FAILED\n" : "Claire room walk passed\n");
        return s_fail;
    }

    /* RE2's own rules: 1-05 holds the Cabin Key and the door to 1-06 that needs it */
    PeReSession r;
    CHECK(!pe_re_session_start(&r, s_store, g, 0, why, sizeof why) && r.items);
    if (r.logic && !pe_re_session_enter(&r, s_store, 0, 0x05, 0, 0, 0, 0, why, sizeof why)) {
        PeImpPickup key;
        PeImpDoor cabin;
        int ki = -1, di = -1;
        uint32_t n = 0;
        pe_imp_logic_section(r.logic, PE_IMP_LOGIC_PICK, &n, NULL);
        for (uint32_t i = 0; i < n && ki < 0; i++) if (!pe_imp_logic_pickup(r.logic, i, &key) && key.item == 88) ki = (int)i;
        pe_imp_logic_section(r.logic, PE_IMP_LOGIC_DOOR, &n, NULL);
        for (uint32_t i = 0; i < n && di < 0; i++) if (!pe_imp_logic_door(r.logic, i, &cabin) && cabin.lock_type == 88) di = (int)i;
        CHECK(ki >= 0 && di >= 0);
        if (ki >= 0 && di >= 0) {
            double dx = 0, dz = 0, kx = 0, kz = 0;
            for (int k = 0; k < 4; k++) dx += cabin.zone.x[k] / 4.0, dz += cabin.zone.z[k] / 4.0, kx += key.zone.x[k] / 4.0, kz += key.zone.z[k] / 4.0;
            CHECK(pe_re_session_step(&r, s_store, dx, dz, 1, why, sizeof why) == PE_RE_SAID);
            printf("1-05 door: %s\n", r.said);
            CHECK(!strcmp(r.said, "It's locked. It needs the Cabin Key."));
            CHECK(pe_re_session_step(&r, s_store, kx, kz, 1, why, sizeof why) == PE_RE_SAID);
            printf("1-05 pickup: %s\n", r.said);
            CHECK(!strcmp(r.said, "Picked up the Cabin Key.") && pe_re_has(&r.progress, 88));
            CHECK(pe_re_session_step(&r, s_store, kx, kz, 1, why, sizeof why) != PE_RE_SAID || strcmp(r.said, "Picked up the Cabin Key."));
            CHECK(pe_re_session_step(&r, s_store, dx, dz, 1, why, sizeof why) == PE_RE_ROOM && r.room == 0x06);
            printf("1-05 door again: %s -> room %x-%02X\n", r.said, (unsigned)r.stage + 1, (unsigned)r.room);
            CHECK(!strcmp(r.said, "Used the Cabin Key."));
        }
    }
    if (!pe_re_session_enter(&r, s_store, 0, 0x01, 0, 0, 0, 0, why, sizeof why)) {   /* 1-01's papers */
        char m[200];
        CHECK(!pe_re_message(r.logic, 13, m, sizeof m) && !strcmp(m, "Paper dated Sep. 18th. It looks irrelevant."));
        CHECK(!pe_re_message(r.logic, 19, m, sizeof m) && !strcmp(m, "Gun cases and related paraphernalia."));
        CHECK(r.run.ran && r.run.nlive > 0);
    }
    /* 1-05 again: the Cabin Key was taken, so its FG_ITEM flag is set: the script still runs its
     * item_aot_set (RE2 doesn't guard them), and the flag keeps it from being placed, as the engine does */
    if (!pe_re_session_enter(&r, s_store, 0, 0x05, 0, 0, 0, 0, why, sizeof why)) {
        uint32_t n = 0;
        int placed = 0, found = 0;
        pe_imp_logic_section(r.logic, PE_IMP_LOGIC_PICK, &n, NULL);
        for (uint32_t i = 0; i < n; i++) {
            PeImpPickup pk, again;
            if (pe_imp_logic_pickup(r.logic, i, &pk) || pk.item != 88) continue;
            placed += pe_re_scd_live(&r.run, pk.at);
            double kx = 0, kz = 0;
            for (int k = 0; k < 4; k++) kx += pk.zone.x[k] / 4.0, kz += pk.zone.z[k] / 4.0;
            found += pe_re_pickup_at(r.logic, &r.run, &r.progress, kx, kz, &again) >= 0 && again.item == 88;
        }
        printf("1-05 after the key: its item_aot_set ran %d times, pickable %d\n", placed, found);
        CHECK(r.run.ran && placed >= 1 && !found && pe_re_flag(&r.progress.flags, PE_RE_FG_ITEM, 4));
    }
    /* saved and loaded: the bytes round-trip, and a resumed session is where it was, with what it had */
    if (r.game) {
        static uint8_t bytes[PE_RE_SAVE_SIZE], again[PE_RE_SAVE_SIZE];
        PeReSaved saved;
        PeReSession back;
        r.x = 1234, r.z = -5678, r.facing = 1024, r.camera = 0;
        r.progress.box[0].item = 0x40, r.progress.box[0].count = 2, r.progress.boxed = 1;   /* v2: the box, work */
        r.progress.flags.work[20] = 1234;
        r.progress.weapons[0] = (PeReOwnedWeapon){0x07, 5, 0x15};
        r.progress.equipped_weapon = 0x07;
        r.progress.save_count = 12, r.progress.save_area = 3;              /* v4: Save_cnt, Save_area */
        r.bgm_override[0x05] = 0x2a, r.bgm_overridden[0x05] = 1;           /* v5: Sce_bgmtbl_set room BGM overrides */
        r.bgm_override[0x12] = 0x1704, r.bgm_overridden[0x12] = 1;
        pe_re_save_encode(&r, 1, bytes);
        {
            static uint8_t up[PE_RE_SAVE_SIZE];
            PeReSaved old;
            CHECK(!pe_re_save_upgrade(up, bytes, PE_RE_SAVE_SIZE_V1, 1) && !pe_re_save_decode(up, &old) &&
                  old.room == 0x05 && pe_re_has(&old.progress, 88) && !old.progress.boxed && !old.progress.flags.work[20]);
            CHECK(pe_re_save_upgrade(up, bytes, PE_RE_SAVE_SIZE_V1, 3) < 0);
            CHECK(!pe_re_save_upgrade(up, bytes, PE_RE_SAVE_SIZE_V2, 2) && !pe_re_save_decode(up, &old) &&
                  old.progress.flags.work[20] == 1234 && !old.progress.weapons[0].item);
            memcpy(up, bytes, sizeof up);
            CHECK(!pe_re_save_decode_checkpoint(up, PE_RE_SAVE_SIZE_V2, &old) &&
                  !old.progress.equipped_weapon);
            memcpy(up, bytes, sizeof up);
            up[PE_RE_SAVE_SIZE_V2] = 0xff;
            CHECK(pe_re_save_decode(up, &old) < 0); /* Equipped ID has no owned weapon. */
            CHECK(!pe_re_save_upgrade(up, bytes, PE_RE_SAVE_SIZE_V3, 3) && !pe_re_save_decode(up, &old) &&
                  old.progress.equipped_weapon == 0x07 && !old.progress.save_count && !old.progress.save_area);
            CHECK(!pe_re_save_upgrade(up, bytes, PE_RE_SAVE_SIZE_V4, 4) && !pe_re_save_decode(up, &old) &&
                  old.progress.save_count == 12 && old.progress.save_area == 3 && !old.bgm_overridden[0x05]);
        }
        CHECK(!pe_re_save_decode(bytes, &saved) && saved.game == g && saved.playing && saved.room == 0x05 &&
              saved.x == 1234 && saved.z == -5678 && saved.facing == 1024 && pe_re_has(&saved.progress, 88));
        CHECK(saved.bgm_overridden[0x05] == 1 && saved.bgm_override[0x05] == 0x2a &&
              saved.bgm_overridden[0x12] == 1 && saved.bgm_override[0x12] == 0x1704);
        CHECK(!pe_re_session_resume(&back, s_store, &saved, why, sizeof why) && back.room == 0x05 && back.x == 1234);
        CHECK(back.bgm_overridden[0x05] == 1 && back.bgm_override[0x05] == 0x2a &&
              back.bgm_overridden[0x12] == 1 && back.bgm_override[0x12] == 0x1704 &&
              back.entry_bgm_overridden == 1 && back.entry_bgm == 0x2a);
        CHECK(pe_re_has(&back.progress, 88) && pe_re_flag(&back.progress.flags, PE_RE_FG_ITEM, 4));
        CHECK(back.progress.save_count == 12 && back.progress.save_area == 3);
        CHECK(back.progress.equipped_weapon == 0x07 && back.progress.weapons[0].item == 0x07 &&
              back.progress.weapons[0].loaded == 5 && back.progress.weapons[0].ammo_item == 0x15);
        CHECK(!memcmp(back.progress.unlocked, r.progress.unlocked, sizeof r.progress.unlocked));
        CHECK(back.progress.boxed == 1 && back.progress.box[0].item == 0x40 && back.progress.box[0].count == 2 &&
              back.progress.flags.work[20] == 1234);
        back.progress.flags.work[PE_RE_WORK_RANDOM] = r.progress.flags.work[PE_RE_WORK_RANDOM];   /* re-rolled on entry */
        pe_re_save_encode(&back, 1, again);
        CHECK(!memcmp(bytes, again, sizeof bytes));               /* stable */
        PeImpDoor cabin;                                          /* the cabin door stays open */
        uint32_t n = 0;
        int di = -1;
        pe_imp_logic_section(back.logic, PE_IMP_LOGIC_DOOR, &n, NULL);
        for (uint32_t i = 0; i < n && di < 0; i++) if (!pe_imp_logic_door(back.logic, i, &cabin) && cabin.lock_type == 88) di = (int)i;
        if (di >= 0) {
            double dx = 0, dz = 0;
            for (int k = 0; k < 4; k++) dx += cabin.zone.x[k] / 4.0, dz += cabin.zone.z[k] / 4.0;
            CHECK(pe_re_session_step(&back, s_store, dx, dz, 1, why, sizeof why) == PE_RE_ROOM && back.room == 0x06 && !back.said[0]);
        }
        printf("saved %d bytes; resumed in %x-%02X with the Cabin Key, its door open\n", PE_RE_SAVE_SIZE,
               (unsigned)saved.stage + 1, (unsigned)saved.room);
        pe_re_session_end(&back);
        memset(bytes, 0, sizeof bytes);
        CHECK(!pe_re_save_decode(bytes, &saved) && !saved.game);  /* a save without a game */
        bytes[0] = 9;
        CHECK(pe_re_save_decode(bytes, &saved) < 0);
    }
    pe_re_session_end(&r);

    /* using an item where a room takes it, end to end: 1-08's valve spot. Standing facing it, the
     * every-frame zone check sets its Use_flg bit and F_atari; using the item sets Use_id; the next
     * frame's handler (main procedure 1) sees both and starts the room's event, which switches the
     * spot off (aot_reset). Away from it, the item can't be used. */
    {
        static PeReSession v;
        if (!pe_re_session_start(&v, s_store, pe_re_game_named("re2"), 0, why, sizeof why) &&
            !pe_re_session_enter(&v, s_store, 0, 0x08, 0, 0, 0, 0, why, sizeof why)) {
            uint32_t n = 0;
            PeImpTrigger spot;
            int have = 0;
            pe_imp_logic_section(v.logic, PE_IMP_LOGIC_TRIG, &n, NULL);
            for (uint32_t i = 0; i < n && !have; i++)
                if (!pe_imp_logic_trigger(v.logic, i, &spot) && pe_re_scd_live(&v.run, spot.at) &&
                    spot.zone.sce == PE_RE_ZONE_FLAG && (spot.data[0] | spot.data[1] << 8) == PE_RE_FG_USE)
                    have = 1;
            CHECK(have);
            if (have) {
                const uint16_t item = (uint16_t)(spot.data[2] | spot.data[3] << 8);
                double cx = 0, cz = 0;
                for (int c = 0; c < 4; c++) cx += spot.zone.x[c] / 4.0, cz += spot.zone.z[c] / 4.0;
                pe_re_give(&v.progress, item, 1);
                for (int f = 0; f < 30; f++) pe_re_session_tick(&v);     /* the room settles */
                v.facing = 0, v.floor = 0;
                pe_re_session_step(&v, s_store, cx, cz + 3000, 0, why, sizeof why);   /* far off */
                CHECK(pe_re_session_use(&v, item) == PE_RE_SAID);
                pe_re_session_tick(&v);
                pe_re_session_step(&v, s_store, cx, cz + PE_RE_FRONT_REACH, 0, why, sizeof why);   /* facing it */
                CHECK(v.progress.flags.work[PE_RE_WORK_F_ATARI] == spot.zone.id && pe_re_flag(&v.progress.flags, PE_RE_FG_USE, item));
                const int resets = v.run.nreset;
                CHECK(pe_re_session_use(&v, item) == PE_RE_STAY);
                int cuts = 0, held = 0;
                for (int f = 0; f < 5; f++) cuts += pe_re_session_tick(&v) == PE_RE_CAMERA;
                CHECK(v.run.nreset > resets && pe_re_zone_kind(&v.run, spot.zone.id, spot.zone.sce, NULL) == 0);
                CHECK(v.progress.flags.work[PE_RE_WORK_USE_ID] == -1);   /* cleared after the frame */
                for (int f = 0; f < 600; f++) {                  /* the event plays: its camera cuts */
                    cuts += pe_re_session_tick(&v) == PE_RE_CAMERA;
                    held += v.run.camera_lock;
                }
                CHECK(cuts >= 2 && held > 0);
                printf("1-08 item %u used at zone %u: %d zones switched by its event, %d camera cuts, last camera %d\n",
                       (unsigned)item, (unsigned)spot.zone.id, v.run.nreset - resets, cuts, v.camera);
            }
        } else {
            printf("1-08: %s\n", why);
            CHECK(0);
        }
        pe_re_session_end(&v);
    }

    /* enemies: the street's placements reported; one beaten stays gone when she comes back */
    {
        static PeReSession v;
        PeReEnemyPlacement e[PE_RE_ENEMIES_MAX];
        if (!pe_re_session_start(&v, s_store, pe_re_game_named("re2"), 0, why, sizeof why)) {
            for (int f = 0; f < 30; f++) pe_re_session_tick(&v);
            const int n = pe_re_session_enemies(&v, e, PE_RE_ENEMIES_MAX);
            int flagged = -1;
            for (int i = 0; i < n && flagged < 0; i++) if (e[i].killed_flag != 0xFF) flagged = i;
            printf("RE2 street: %d enemies placed (first kind 0x%02X at %d,%d)\n", n, n ? e[0].kind : 0, n ? e[0].x : 0,
                   n ? e[0].z : 0);
            CHECK(n > 0 && flagged >= 0);
            if (flagged >= 0) {
                const uint8_t flag = e[flagged].killed_flag;
                CHECK(!pe_re_session_defeated(&v, flag) && pe_re_session_enemies(&v, e, PE_RE_ENEMIES_MAX) == n - 1);
                CHECK(!pe_re_session_enter(&v, s_store, v.stage, v.room, 0, v.x, v.z, 0, why, sizeof why));
                for (int f = 0; f < 30; f++) pe_re_session_tick(&v);
                int back = 0;
                const int m = pe_re_session_enemies(&v, e, PE_RE_ENEMIES_MAX);
                for (int i = 0; i < m; i++) back |= e[i].killed_flag == flag;
                CHECK(m == n - 1 && !back);
                uint8_t saved[PE_RE_SAVE_SIZE];
                PeReSaved decoded;
                pe_re_save_encode(&v, 1, saved);
                const int decoded_ok = !pe_re_save_decode(saved, &decoded);
                CHECK(decoded_ok);
                pe_re_session_end(&v);
                const int resumed = decoded_ok ? pe_re_session_resume(&v, s_store, &decoded, why, sizeof why) : -1;
                CHECK(!resumed);
                if (!resumed) {
                    for (int f = 0; f < 30; f++) pe_re_session_tick(&v);
                    const int remaining = pe_re_session_enemies(&v, e, PE_RE_ENEMIES_MAX);
                    CHECK(remaining == n - 1);
                    for (int i = 0; i < remaining; i++) CHECK(e[i].killed_flag != flag);
                }
            }
            CHECK(pe_re_session_defeated(&v, 0xFF) < 0);
        }
        pe_re_session_end(&v);
    }

    /* a typewriter and an item box (2-08): examined from in front, they're handed to the mod */
    {
        static PeReSession v;
        if (!pe_re_session_start(&v, s_store, pe_re_game_named("re2"), 0, why, sizeof why) &&
            !pe_re_session_enter(&v, s_store, 1, 0x08, 0, 0, 0, 0, why, sizeof why)) {
            for (int f = 0; f < 30; f++) pe_re_session_tick(&v);
            const int want[2] = {PE_RE_ZONE_SAVE, PE_RE_ZONE_ITEMBOX};
            for (int w = 0; w < 2; w++) {
                uint32_t n = 0;
                PeImpTrigger tz;
                int have = 0;
                pe_imp_logic_section(v.logic, PE_IMP_LOGIC_TRIG, &n, NULL);
                for (uint32_t i = 0; i < n && !have; i++)
                    have = !pe_imp_logic_trigger(v.logic, i, &tz) && pe_re_scd_live(&v.run, tz.at) &&
                           pe_re_zone_kind(&v.run, tz.zone.id, tz.zone.sce, NULL) == want[w];
                CHECK(have);
                if (!have) continue;
                double cx = 0, cz = 0;
                for (int c = 0; c < 4; c++) cx += tz.zone.x[c] / 4.0, cz += tz.zone.z[c] / 4.0;
                v.facing = 0, v.floor = 0;
                pe_re_session_tick(&v);
                const PeReChange ch = pe_re_session_step(&v, s_store, cx, cz + PE_RE_FRONT_REACH, 1, why, sizeof why);
                printf("2-08 kind %d zone %u (sat %02x floor %02x super %02x): change %d, zone kind %u\n", want[w],
                       (unsigned)tz.zone.id, (unsigned)tz.zone.sat, (unsigned)tz.zone.floor, (unsigned)tz.zone.super,
                       (int)ch, (unsigned)v.zone.sce);
                CHECK(ch == PE_RE_ZONE && v.zone.sce == want[w]);
            }
        } else {
            printf("2-08: %s\n", why);
            CHECK(0);
        }
        pe_re_session_end(&v);
    }

    /* every room's scripts, as a new game (Leon A): what ran, what was skipped */
    PeReProgress fresh;
    int rooms = 0, ran = 0, live_doors = 0, all_doors = 0, live_items = 0, all_items = 0;
    long executed = 0, skipped = 0, stopped = 0;
    uint32_t longest = 0, longest_room = 0;                  /* the longest a task ran between two yields */
    int placed = 0, enem_records = 0;
    int kinds[16] = {0}, manual = 0, events = 0, events_found = 0, events_started = 0, use_zones = 0, use_found = 0;
    for (uint32_t st = 0; st < 7; st++)
        for (uint32_t rm = 0; rm < 64; rm++) {
            char lid[PE_IMP_ID_MAX];
            PeImpRoomLogic *rl = NULL;
            pe_re_logic_id("re2", st, rm, 0, lid, sizeof lid);
            if (pe_imp_catalog_roomlogic(s_store, lid, &rl, NULL, 0)) continue;
            static PeReScdRun run;
            memset(&fresh, 0, sizeof fresh);
            pe_re_scd_run(rl, &fresh.flags, NULL, &run);
            for (int f = 0; f < 120; f++) pe_re_scd_tick(rl, &fresh.flags, NULL, &run);   /* four seconds of play */
            rooms++, ran += run.ran, executed += run.executed, skipped += run.skipped, stopped += run.stopped;
            if (run.guard.longest > longest) longest = run.guard.longest, longest_room = (st + 1) << 8 | rm;
            if (run.stopped)
                printf("  %x%02x: a task never yielded (level %u, at 0x%X)\n", st + 1, rm, run.hung_level,
                       (unsigned)run.hung_at);
            placed += run.nenemy;
            { uint32_t ne = 0; pe_imp_logic_section(rl, PE_IMP_LOGIC_ENEM, &ne, NULL); enem_records += (int)ne; }
            if (run.messages && getenv("PE_TEST_RE_MESSAGES"))
                printf("  %x%02x: message_on %d times in 4 s, %d tasks running, %d over budget\n", st + 1, rm,
                       run.messages, run.waiting, run.stopped);
            uint32_t n = 0;
            pe_imp_logic_section(rl, PE_IMP_LOGIC_DOOR, &n, NULL);
            for (uint32_t i = 0; i < n; i++) {
                PeImpDoor d;
                if (!pe_imp_logic_door(rl, i, &d)) all_doors++, live_doors += pe_re_scd_live(&run, d.at);
            }
            pe_imp_logic_section(rl, PE_IMP_LOGIC_PICK, &n, NULL);
            for (uint32_t i = 0; i < n; i++) {
                PeImpPickup pk;
                if (!pe_imp_logic_pickup(rl, i, &pk)) all_items++, live_items += pe_re_scd_live(&run, pk.at);
            }
            /* the zones the scripts left: by kind; each event zone found where the game looks for it,
             * and its task starting */
            pe_imp_logic_section(rl, PE_IMP_LOGIC_TRIG, &n, NULL);
            for (uint32_t i = 0; i < n; i++) {
                PeImpTrigger tr;
                if (pe_imp_logic_trigger(rl, i, &tr) || !pe_re_scd_live(&run, tr.at)) continue;
                const int k = pe_re_zone_kind(&run, tr.zone.id, tr.zone.sce, tr.data);
                kinds[k & 15]++, manual += (tr.zone.sat & 0x10) != 0;
                if (k == PE_RE_ZONE_FLAG && (tr.data[0] | tr.data[1] << 8) == PE_RE_FG_USE && tr.data[4]) {
                    /* an item usable here: a flag-change zone that sets its Use_flg bit (SCE_AT.C Sce_Flg_chg
                     * writes through the same flag table as the scripts' set) while she stands in it */
                    double cx = 0, cz = 0;
                    PeReZoneHit hit[16];
                    for (int c = 0; c < 4; c++) cx += tr.zone.x[c] / 4.0, cz += tr.zone.z[c] / 4.0;
                    const int under = (tr.zone.sat & PE_RE_SAT_UNDER) != 0;
                    const int nh = pe_re_zone_check(rl, &run, &fresh, cx, under ? cz : cz + PE_RE_FRONT_REACH, 0,
                                                    tr.zone.floor & 0x80 ? 0 : tr.zone.floor, 0, NULL, hit, 16);
                    int found = 0;
                    for (int h = 0; h < nh; h++) found |= hit[h].id == tr.zone.id;
                    use_zones++, use_found += found;
                    if (getenv("PE_TEST_RE_EVENTS"))
                        printf("  %x%02x zone %u: item %u usable here, sat %02x%s\n", st + 1, rm, (unsigned)tr.zone.id,
                               (unsigned)(tr.data[2] | tr.data[3] << 8), (unsigned)tr.zone.sat, found ? "" : " NOT FOUND");
                }
                if (k != PE_RE_ZONE_EVENT || !(tr.zone.sat & 1) || (tr.zone.super & 0x80)) continue;
                events++;
                double cx = 0, cz = 0;
                for (int c = 0; c < 4; c++) cx += tr.zone.x[c] / 4.0, cz += tr.zone.z[c] / 4.0;
                const int under = (tr.zone.sat & PE_RE_SAT_UNDER) != 0;
                PeReZoneHit hit[16];
                int16_t work[4] = {-1, -1, -1, -1};
                const int floor = tr.zone.floor & 0x80 ? 0 : tr.zone.floor;
                const int nh = pe_re_zone_check(rl, &run, &fresh, cx, under ? cz : cz + PE_RE_FRONT_REACH, 0, floor,
                                                (tr.zone.sat & 0x10) != 0, work, hit, 16);
                int found = 0;
                for (int h = 0; h < nh; h++) found |= hit[h].id == tr.zone.id;
                found |= work[under ? 1 : 0] == tr.zone.id;   /* an examine stopped at an earlier zone */
                events_found += found;
                const unsigned level = (unsigned)tr.data[0] | (unsigned)tr.data[1] << 8, proc = tr.data[3];
                pe_re_scd_exec(rl, &run, level, proc);
                events_started += pe_re_scd_running(&run, proc);
                if (getenv("PE_TEST_RE_EVENTS"))
                    printf("  %x%02x zone %u: event level %u proc %u sat %02x floor %02x%s%s\n", st + 1, rm,
                           (unsigned)tr.zone.id, level, proc, (unsigned)tr.zone.sat, (unsigned)tr.zone.floor,
                           found ? "" : " NOT FOUND", pe_re_scd_running(&run, proc) ? "" : " not started");
            }
            free(rl);
        }
    printf("RE2 zones, new game: %d message, %d event, %d flag, %d save, %d item box, %d other; %d of them examined; "
           "event zones found %d of %d, started %d\n", kinds[PE_RE_ZONE_MESSAGE], kinds[PE_RE_ZONE_EVENT],
           kinds[PE_RE_ZONE_FLAG], kinds[PE_RE_ZONE_SAVE], kinds[PE_RE_ZONE_ITEMBOX],
           kinds[0] + kinds[3] + kinds[7] + kinds[8] + kinds[11] + kinds[12] + kinds[13] + kinds[14], manual,
           events_found, events, events_started);
    CHECK(events > 0 && events_found * 10 >= events * 9 && events_started * 10 >= events * 9);
    CHECK(kinds[PE_RE_ZONE_SAVE] > 0 && kinds[PE_RE_ZONE_ITEMBOX] > 0);
    printf("RE2 enemies, new game: %d placements run of %d in the rooms' scripts\n", placed, enem_records);
    CHECK(placed > 50 && placed <= enem_records);
    printf("RE2 item use, new game: %d zones make an item usable, %d found where she stands; %d pocket zones\n",
           use_zones, use_found, kinds[PE_RE_ZONE_STATUS]);
    CHECK(use_zones > 5 && use_found * 10 >= use_zones * 9);
    printf("RE2 scripts, new game: %d rooms, %d ran; %ld instructions run, %ld skipped, %ld tasks never yielded "
           "(4 s of play); longest run between yields %u (%x-%02x); doors set up %d of %d, pickups %d of %d\n", rooms, ran,
           executed, skipped, stopped, (unsigned)longest, (unsigned)(longest_room >> 8), (unsigned)(longest_room & 0xFF),
           live_doors, all_doors, live_items, all_items);
    CHECK(stopped == 0 && pe_re_run_margin_ok(longest, 0));   /* T0-6: no room near the guard */
    CHECK(rooms >= 100 && ran == rooms && live_doors * 10 >= all_doors * 7 && live_items > 0 && live_items < all_items);
    /* Landings are checked against their own floor's collision (1,800 units a floor). A few still
     * have no free floor near (stairs and slopes count as solid for now; the stage walks Aya freely
     * until she's clear): 7 of 263 on disc 1, was 40 before floors. Guard the count. */
    CHECK(missing * 20 <= doors && no_camera == 0 && stuck * 20 <= doors);

    /* Phase 4 floor check (1-03 / multi-floor rooms): only enemies on Aya's floor join a battle. */
    {
        static const struct { uint32_t st, rm; int b; const char *name; } rooms_try[] = {
            {0, 0x03, 1, "1-03B"}, {5, 0x0E, 0, "6-0E"}, {0, 0x00, 0, "1-00"}
        };
        const PeReBattleRules *rules = pe_re_battle_rules("re2");
        CHECK(rules != NULL);
        int verified = 0;
        for (size_t r = 0; rules && !verified && r < sizeof rooms_try / sizeof rooms_try[0]; r++) {
            static PeReSession v;
            const int started = rooms_try[r].b
                ? !pe_re_session_start_b(&v, s_store, pe_re_game_named("re2"), scenario, why, sizeof why)
                : !pe_re_session_start(&v, s_store, pe_re_game_named("re2"), scenario, why, sizeof why);
            if (!started || pe_re_session_enter(&v, s_store, rooms_try[r].st, rooms_try[r].rm, 0, 0, 0, 0, why, sizeof why))
                continue;
            for (int f = 0; f < 30; f++) pe_re_session_tick(&v);
            PeReEnemyPlacement e[PE_RE_ENEMIES_MAX];
            int ne = pe_re_session_enemies(&v, e, PE_RE_ENEMIES_MAX);
            int c0 = 0, c1 = 0, last_c0 = -1, last_c1 = -1;
            for (int i = 0; i < ne; i++) {
                if (!rules->combatant(&v, &e[i])) continue;
                if (e[i].floor == 0) c0++, last_c0 = i;
                else c1++, last_c1 = i;
            }
            if (c0 + c1 < 2) { pe_re_session_end(&v); continue; }
            if (c0 == 0 && last_c1 >= 0) {
                v.run.works[2 + e[last_c1].slot][PE_RE_MEMBER_NFLOOR] = 0;
                ne = pe_re_session_enemies(&v, e, PE_RE_ENEMIES_MAX);
            } else if (c1 == 0 && last_c0 >= 0) {
                v.run.works[2 + e[last_c0].slot][PE_RE_MEMBER_NFLOOR] = 1;
                ne = pe_re_session_enemies(&v, e, PE_RE_ENEMIES_MAX);
            }
            c0 = c1 = 0;
            int lead0 = -1, lead1 = -1;
            for (int i = 0; i < ne; i++) {
                if (!rules->combatant(&v, &e[i])) continue;
                if (e[i].floor == 0) { c0++; if (lead0 < 0) lead0 = i; }
                else { c1++; if (lead1 < 0) lead1 = i; }
            }
            CHECK(lead0 >= 0 && lead1 >= 0);
            if (lead0 >= 0) {
                PeReBattle b;
                pe_re_battle_init(&b);
                v.floor = 0;
                CHECK(pe_re_battle_begin(&b, &v, rules, &e[lead0], always_in_view) == 0);
                CHECK(b.initial_count > 0 && b.initial_count <= c0);
                for (int i = 0; i < b.initial_count; i++) {
                    int found = 0;
                    for (int j = 0; j < ne; j++)
                        if (e[j].slot == b.initial_slots[i]) { found = 1; CHECK(e[j].floor == 0); }
                    CHECK(found);
                }
            }
            if (lead1 >= 0) {
                PeReBattle b;
                pe_re_battle_init(&b);
                v.floor = e[lead1].floor;
                CHECK(pe_re_battle_begin(&b, &v, rules, &e[lead1], always_in_view) == 0);
                CHECK(b.initial_count > 0 && b.initial_count <= c1);
                for (int i = 0; i < b.initial_count; i++) {
                    int found = 0;
                    for (int j = 0; j < ne; j++)
                        if (e[j].slot == b.initial_slots[i]) { found = 1; CHECK(e[j].floor == v.floor); }
                    CHECK(found);
                }
            }
            printf("battle floor check (%s): %d enemies (%d floor-0 combatants, %d other-floor combatants), floor filter passed\n",
                   rooms_try[r].name, ne, c0, c1);
            pe_re_session_end(&v);
            verified = 1;
        }
        CHECK(verified);
    }

    /* Item 3/6 replay coverage: 1-01 Kendo, 1-09 crows, 2-04 Licker, 4-0A Alligator, 7-02 Tyrant. */
    {
        static const struct { uint32_t st, rm; const char *label; } scenes[] = {
            {0, 0x01, "1-01 Kendo"}, {0, 0x09, "1-09 Crows"}, {1, 0x04, "2-04 Licker"},
            {3, 0x0A, "4-0A Alligator"}, {6, 0x02, "7-02 Super Tyrant"}
        };
        int checked = 0;
        for (size_t i = 0; i < sizeof scenes / sizeof scenes[0]; i++) {
            static PeReSession v;
            if (!pe_re_session_start(&v, s_store, pe_re_game_named("re2"), scenario, why, sizeof why) &&
                !pe_re_session_enter(&v, s_store, scenes[i].st, scenes[i].rm, 0, 0, 0, 0, why, sizeof why)) {
                for (int f = 0; f < 60; f++) pe_re_session_tick(&v);
                CHECK(v.run.ran && v.run.skipped == 0);
                checked++;
                pe_re_session_end(&v);
            }
        }
        printf("RE2 replay coverage scenes: %d of 5 entered and ticked with 0 skipped opcodes\n", checked);
        CHECK(checked == 5);
    }

    /* Item 6 audio cue & common effect coverage sweep across every room and player variant on disc. */
    {
        PeImpAsset *assets = NULL;
        const int nassets = pe_imp_catalog_assets(s_store, "re2", &assets);
        CHECK(nassets > 0 && assets != NULL);
        int room_sounds = 0, core_sounds = 0, voice_assets = 0, core_effects = 0;
        for (int i = 0; i < nassets; i++) {
            if (!strncmp(assets[i].id, "re2:sound/room", 14)) room_sounds++;
            else if (!strncmp(assets[i].id, "re2:sound/core", 14)) core_sounds++;
            else if (!strncmp(assets[i].id, "re2:voice/", 10)) voice_assets++;
            else if (!strncmp(assets[i].id, "re2:effects/core", 16)) core_effects++;
        }
        int audio_rooms = 0, se_fired = 0, se_hit = 0, se_miss = 0, xa_fired = 0, xa_hit = 0, xa_miss = 0;
        for (uint32_t pl = 0; pl < 2; pl++)
            for (uint32_t st = 0; st < 7; st++)
                for (uint32_t rm = 0; rm < 64; rm++) {
                    char lid[PE_IMP_ID_MAX];
                    PeImpRoomLogic *rl = NULL;
                    pe_re_logic_id("re2", st, rm, pl, lid, sizeof lid);
                    if (pe_imp_catalog_roomlogic(s_store, lid, &rl, NULL, 0)) continue;
                    static PeReScdRun run;
                    memset(&fresh, 0, sizeof fresh);
                    pe_re_scd_run(rl, &fresh.flags, NULL, &run);
                    audio_rooms++;
                    for (int f = 0; f < 120; f++) {
                        pe_re_scd_tick(rl, &fresh.flags, NULL, &run);
                        for (unsigned c = 0; c < run.sound_count; c++) {
                            char sid[64];
                            snprintf(sid, sizeof sid, "re2:sound/room%x%02x%u/wave%02u", st + 1, rm, pl, run.sound_cues[c]);
                            se_fired++;
                            if (has_catalog_asset(assets, nassets, sid)) se_hit++;
                            else se_miss++;
                        }
                        run.sound_count = 0;
                        if (run.voice_pending) {
                            char vid[64];
                            snprintf(vid, sizeof vid, "re2:voice/%u/%u/%u", pl, run.voice_mode ? 0 : st + 1, run.voice_track);
                            run.voice_pending = 0;
                            if (pl == scenario) {
                                xa_fired++;
                                if (has_catalog_asset(assets, nassets, vid)) xa_hit++;
                                else xa_miss++;
                            }
                        }
                    }
                    free(rl);
                }
        printf("RE2 audio coverage: %d room variants, catalog has %d room sounds, %d core sounds, %d voices, %d core effects; "
               "fired SE %d (%d resolved, %d missing), disc-player XA %d (%d resolved, %d missing)\n",
               audio_rooms, room_sounds, core_sounds, voice_assets, core_effects,
               se_fired, se_hit, se_miss, xa_fired, xa_hit, xa_miss);
        CHECK(audio_rooms >= 100 && room_sounds > 0 && core_sounds > 0 && voice_assets > 0 && core_effects > 0);
        CHECK(se_miss == 0 && xa_miss == 0);
        free(assets);
    }

    printf(s_fail ? "re session FAILED\n" : "re session passed\n");
    return s_fail;
}
