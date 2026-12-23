/* Proves the ReHost boundary (docs/RE_HOST_ADAPTERS.md) with a standalone second host adapter
 * (mods/pe_re_play/hosts/stub/re_host_stub.c) and no PE1 headers, globals or libraries. */
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#if defined(_WIN32)
#include <windows.h>
#else
#include <signal.h>
#include <unistd.h>
#endif

#include "pe_imp.h"
#include "pe_imp_logic.h"
#include "pe_mod_api.h"
#include "pe_mod_core.h"
#include "pe_re_play_runtime.h"
#include "re_host_stub.h"
#include "re_play_api.h"
#include "pe_trip_result.h"
#include "pe_re_menu.h"

/* Minimal mod-framework backend for the stub host (no engine hooks). */
const PeModBackend *pe_mod_backend(void) {
    static const PeModBackend backend = {sizeof(PeModBackend), 0, NULL, NULL, NULL, -1, 1, NULL, NULL};
    return &backend;
}
void pe_toast(const char *text) { (void)text; }

static int failures;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); failures++; } } while (0)

/* Build a tiny synthetic RE2 store with room 1-00 whose room script triggers fade, shake,
 * rumble, heal, poison check/cure, and weapon change — no disc required. */
static int build_synthetic_store(const char *store) {
    char sha[65], folder[512], cat_path[512];
    memset(sha, 'b', 64);
    sha[64] = 0;
    snprintf(folder, sizeof folder, "%s/re2/%s/0", store, sha);
    if (pe_imp_mkdirs(folder)) return -1;

    /* RDT0 init script (section 16, offset 100): starts main script proc 0 via Evt_exec.
     * RDT0 main script (section 17, offset 120): runs on room ticks and triggers fade, shake,
     * rumble, heal, poison cure, and weapon change across the ReHost boundary. */
    uint8_t rdt[320];
    memset(rdt, 0, sizeof rdt);
    rdt[8 + 9 * 4] = 280 & 0xFF; rdt[8 + 9 * 4 + 1] = 280 >> 8;  /* pLit (1 camera x 40 bytes at offset 280) */
    rdt[8 + 16 * 4] = 100; /* pScdx (init) */
    rdt[8 + 17 * 4] = 120; /* pScd  (main) */
    /* Base LIT entry for camera 0 at offset 280: ambient (50, 60, 70) */
    rdt[280 + 13] = 50; rdt[280 + 14] = 60; rdt[280 + 15] = 70;
    /* init proc 0 at offset 102 */
    rdt[100] = 2; rdt[101] = 0;
    uint8_t *p = rdt + 102;
    /* Evt_exec (4 bytes): op=0x04, level=0, 0x18, proc=0 */
    *p++ = 0x04; *p++ = 0; *p++ = 0x18; *p++ = 0;
    /* Evt_end (2 bytes) */
    *p++ = 0x01; *p++ = 0;

    /* main proc 0 at offset 122: yield one tick so live-frame host callbacks are bound,
     * then fire fade, rumble, heal, poison cure, weapon change, and shake. */
    rdt[120] = 2; rdt[121] = 0;
    p = rdt + 122;
    /* Evt_next (1 byte): yield across room load */
    *p++ = 0x02;
    /* Sce_fade_set (6 bytes): op, no, blend, mask, add_lo, add_hi */
    *p++ = 0x53; *p++ = 0; *p++ = 1; *p++ = 7; *p++ = 0x00; *p++ = 0x04;
    /* Vib_set0 (6 bytes): op, pad, time_lo, time_hi, delay_lo, delay_hi */
    *p++ = 0x8A; *p++ = 0; *p++ = 0x0A; *p++ = 0x00; *p++ = 0x00; *p++ = 0x00;
    /* Plc_heal (1 byte) */
    *p++ = 0x83;
    /* Poison_clr (1 byte) */
    *p++ = 0x87;
    /* Weapon_chg (2 bytes): op, id */
    *p++ = 0x5A; *p++ = 0;
    /* Sce_shake_on (3 bytes): op, slide, copy */
    *p++ = 0x5C; *p++ = 3; *p++ = 2;
    /* Kage_set (14 bytes): op=0x60, work_type=1 (player), id=0, rgb=(0x40,0x30,0x20),
     * half_x=300, half_z=250, off_x=10, off_z=-20 */
    *p++ = 0x60; *p++ = 1; *p++ = 0;
    *p++ = 0x40; *p++ = 0x30; *p++ = 0x20;
    *p++ = (uint8_t)(300 & 0xFF); *p++ = (uint8_t)(300 >> 8);
    *p++ = (uint8_t)(250 & 0xFF); *p++ = (uint8_t)(250 >> 8);
    *p++ = (uint8_t)(10 & 0xFF);  *p++ = (uint8_t)(10 >> 8);
    *p++ = (uint8_t)((uint16_t)(int16_t)-20 & 0xFF); *p++ = (uint8_t)((uint16_t)(int16_t)-20 >> 8);
    /* Light_color_set (6 bytes): op=0x7C, index=0, rgb=(200, 100, 50), pad */
    *p++ = 0x7C; *p++ = 0; *p++ = 200; *p++ = 100; *p++ = 50; *p++ = 0;
    /* Light_kido_set (4 bytes): op=0x6B, index=0, kido=4000 */
    *p++ = 0x6B; *p++ = 0; *p++ = (uint8_t)(4000 & 0xFF); *p++ = (uint8_t)(4000 >> 8);
    /* Light_pos_set (6 bytes): op=0x6A, pad, index=0, axis=11 (X), value=500 */
    *p++ = 0x6A; *p++ = 0; *p++ = 0; *p++ = 11; *p++ = (uint8_t)(500 & 0xFF); *p++ = (uint8_t)(500 >> 8);
    /* Door_model_set (22 bytes): op=0x4D, door 2, id, type, be, model 5, attr2, attr, pos (100, 0, -200),
     * dir (0, 0x400, 0) */
    {
        static const uint8_t door[] = {0x4D, 2, 1, 0, 0, 5, 0, 0, 0, 0, 100, 0, 0, 0, 0x38, 0xff, 0, 0, 0, 0x04, 0, 0};
        memcpy(p, door, sizeof door);
        p += sizeof door;
    }
    /* Evt_end (2 bytes) */
    *p++ = 0x01; *p++ = 0;
    if (p > rdt + 280) return -1;          /* the script must end before the LIT section */

    PeImpLogicBuilder *b = pe_imp_logic_begin(PE_IMP_RE2, 0, 0, 0);
    if (!b) return -1;
    if (pe_imp_logic_add(b, PE_IMP_LOGIC_RDT0, 1, rdt, sizeof rdt)) return -1;
    PeImpRoomLogic *logic = pe_imp_logic_finish(b);
    if (!logic) return -1;
    const int saved = pe_imp_logic_save(logic, folder, NULL, 0);
    free(logic);
    if (saved) return -1;

    /* Leon's own moves (three short ones): his death clip, move 2, is what a battle shows for her death
     * (pe_re_reaction.c), so a battle can put a clip on the host */
    char anim_sha[65], anim_folder[512];
    memset(anim_sha, 'c', 64);
    anim_sha[64] = 0;
    snprintf(anim_folder, sizeof anim_folder, "%s/re2/%s/0", store, anim_sha);
    if (pe_imp_mkdirs(anim_folder)) return -1;
    int16_t pose[4][6] = {{0}};
    uint16_t events[4] = {0};
    PeImpMove moves[3];
    for (int m = 0; m < 3; m++) moves[m] = (PeImpMove){4, &pose[0][0], events, NULL};
    const PeImpAnimation anim = {1, 30, 3, moves};
    if (pe_imp_animation_save(&anim, anim_folder, NULL, 0)) return -1;

    snprintf(cat_path, sizeof cat_path, "%s/re2/catalog.json", store);
    FILE *cat = fopen(cat_path, "wb");
    if (!cat) return -1;
    fprintf(cat,
            "{\"re2:logic/100-0\":{\"type\":\"RoomLogic\",\"sources\":[{\"sha256\":\"%s\",\"item\":\"0\"}]},"
            "\"re2:player/pl00/moves\":{\"type\":\"Animation\",\"sources\":[{\"sha256\":\"%s\",\"item\":\"0\"}]},"
            "\"re2:room/100\":{\"type\":\"ImageSet\"}}\n",
            sha, anim_sha);
    return fclose(cat) ? -1 : 0;
}

static void pump_frames(ReHostStubState *st, int n, uint16_t buttons) {
    st->buttons = buttons;
    for (int i = 0; i < n; i++) st->frame(NULL, NULL);
}

static void test_invalid_host_rejected(const char *store) {
    re_host_stub_reset(RE_STUB_MODE_INVALID);
    CHECK(pe_re_play_init(store) != 0);
}

static void test_minimal_host(const char *store) {
    re_host_stub_reset(RE_STUB_MODE_MINIMAL);
    ReHostStubState *st = re_host_stub_state();
    CHECK(pe_re_play_init(store) == 0);
    CHECK(st->init_calls == 1 && st->frame != NULL);
    CHECK(!st->progress_registered && !st->title_cb);

    const PeRePlayControls *ctl = pe_re_play_controls();
    ctl->start();
    pump_frames(st, 4, 0);
    CHECK(st->active && !strcmp(st->room, "re2:room/100"));
    /* Pause menu on a host without ReHostGame falls back to "Back to the host game". */
    pump_frames(st, 1, RE_HOST_SELECT);
    CHECK(st->dialogue_busy && !strcmp(st->title, "Paused"));
    int found_host_back = 0, found_title = 0;
    for (int i = 0; i < st->choice_count; i++) {
        if (!strcmp(st->choices[i], "Back to the host game")) found_host_back = 1;
        if (!strcmp(st->choices[i], "Title menu")) found_title = 1;
    }
    CHECK(found_host_back && found_title);
    pe_re_play_shutdown();
    CHECK(st->shutdown_calls == 1 && !st->active);
}

static void test_full_stub_host(const char *store) {
    re_host_stub_reset(RE_STUB_MODE_FULL);
    ReHostStubState *st = re_host_stub_state();
    st->is_poisoned = 1;
    CHECK(pe_re_play_init(store) == 0);
    CHECK(st->init_calls == 1 && st->frame && st->title_cb && st->progress_registered);
    CHECK(pe_service_get(RE_PLAY_SERVICE, RE_PLAY_SERVICE_VERSION) != NULL);

    /* Title switcher uses the stub host's own ReHostGame and invokes open_load_screen(). */
    ReHostTitleEvent ev = {.stage = 0};
    st->title_cb(&ev, st->title_user);
    ev = (ReHostTitleEvent){.stage = 1, .menu_ready = 1, .buttons = RE_TITLE_RIGHT, .dt_ms = 33};
    st->title_cb(&ev, st->title_user);
    CHECK(ev.suppress_native == 1);
    ev = (ReHostTitleEvent){.stage = 1, .menu_ready = 1, .buttons = RE_TITLE_CROSS, .dt_ms = 33};
    st->title_cb(&ev, st->title_user);
    for (int i = 0; i < 12; i++) {
        ev = (ReHostTitleEvent){.stage = 1, .menu_ready = 1, .buttons = 0, .dt_ms = 80};
        st->title_cb(&ev, st->title_user);
    }
    /* RE2's own menu opens on Load Game (row 0); confirm -> open_load_screen. */
    ev = (ReHostTitleEvent){.stage = 1, .menu_ready = 1, .buttons = RE_TITLE_CROSS, .dt_ms = 33};
    st->title_cb(&ev, st->title_user);
    CHECK(st->load_screen_calls == 1);

    /* Start the synthetic RE2 room and verify VM -> session -> ReHost data flow. */
    const PeRePlayControls *ctl = pe_re_play_controls();
    ctl->start();
    pump_frames(st, 3, 0);
    CHECK(st->active && !strcmp(st->room, "re2:room/100"));
    CHECK(st->saw_fade && st->fades[0].blend == 1);
    CHECK(st->saw_shake && st->last_shake_dx == -3 && st->last_shake_dy == -2);
    CHECK(st->saw_rumble);
    CHECK(st->heal_calls >= 1);
    CHECK(st->cure_poison_calls >= 1);
    CHECK(st->equip_calls >= 1 && st->equipped_item == 0);
    CHECK(st->saw_shadows && st->shadow_count == 1 && st->last_shadow_work == 0 &&
          st->last_shadow_rgb[0] == 0x40 && st->last_shadow_rgb[1] == 0x30 && st->last_shadow_rgb[2] == 0x20 &&
          st->last_shadow_half_x == 300 && st->last_shadow_half_z == 250);
    /* The room's script ran a Door_model_set: a door file's command, drawn only in a door's scene
     * (pe_re_door), so the room sends none. */
    CHECK(!st->saw_doors && st->door_count == 0 && !st->saw_door_scene);
    CHECK(st->saw_room_light && st->room_light_active &&
          st->last_light_ambient[0] == 50 && st->last_light_ambient[1] == 60 && st->last_light_ambient[2] == 70 &&
          st->last_light0_rgb[0] == 200 && st->last_light0_rgb[1] == 100 && st->last_light0_rgb[2] == 50 &&
          st->last_light0_kido == 4000 && st->last_light0_pos[0] == 500);
    /* Tank controls: off at first, the playing game's numbers once switched on, off again after. */
    CHECK(st->tank_calls > 0 && !st->tank_on);
    *ctl->tank = 1;
    pump_frames(st, 1, 0);
    CHECK(st->tank_on);
    *ctl->tank = 0;
    pump_frames(st, 1, 0);
    CHECK(!st->tank_on);

    /* Pause menu uses ReHostGame.name ("Back to Stub Host") and neutral "Title menu". */
    pump_frames(st, 1, RE_HOST_SELECT);
    CHECK(st->dialogue_busy && !strcmp(st->title, "Paused"));
    int found_stub_back = 0, found_title = 0;
    for (int i = 0; i < st->choice_count; i++) {
        if (!strcmp(st->choices[i], "Back to Stub Host")) found_stub_back = 1;
        if (!strcmp(st->choices[i], "Title menu")) found_title = 1;
    }
    CHECK(found_stub_back && found_title);

    /* Stopping clears active per-frame outputs across the ReHost boundary. */
    ctl->stop();
    CHECK(!st->active);
    CHECK(st->fades[0].blend == -1);
    CHECK(st->shake_dx == 0 && st->shake_dy == 0);
    CHECK(st->rumble_small == 0 && st->rumble_large == 0);
    CHECK(st->shadow_count == 0);
    CHECK(st->door_count == 0);
    CHECK(!st->room_light_active);

    pe_re_play_shutdown();
    CHECK(st->shutdown_calls == 1);
}

/* T0-3: a battle, Stop in the middle of its trip, Continue, and a battle again, as the encounter side
 * (pe_enemy_import) drives it through the service. A battle belongs to the session it began in: once
 * stopped, nothing of it stays on the host, its late calls change nothing, Continue waits for its trip
 * to end, and its result isn't applied to the session that came after. */
static int died(const PeRePlayApi *api, unsigned frames) {
    PeRePlayerState st = {sizeof st, PE_RE_PLAYER_DIED, -1, 0, frames, -1, 0, 0, 0};
    return api->battle_player_state(&st);
}

static void test_battle_stop_continue(const char *store) {
    re_host_stub_reset(RE_STUB_MODE_FULL);
    ReHostStubState *st = re_host_stub_state();
    CHECK(pe_re_play_init(store) == 0);
    const PeRePlayApi *api = pe_service_get(RE_PLAY_SERVICE, RE_PLAY_SERVICE_VERSION);
    CHECK(api && api->struct_size >= offsetof(PeRePlayApi, session_id) + sizeof api->session_id && api->session_id);
    if (!api || !api->session_id) return;
    const PeRePlayControls *ctl = pe_re_play_controls();
    PeReRoomEvent room;
    CHECK(api->session_id() == 0);
    ctl->start();
    pump_frames(st, 3, 0);
    const unsigned first = api->session_id();
    CHECK(st->active && first != 0 && api->room(&room) == 0);

    unsigned last = first;
    for (int round = 0; round < 3; round++) {
        /* the fight: the room held behind it, Aya in a clip of the game's own, the pad shaking */
        const int armed = st->arm_calls, released = st->release_calls;
        CHECK(api->pause_for_battle() == 1);
        CHECK(st->arm_calls == armed + 1 && st->backdrop_armed && api->room(&room) != 0);
        CHECK(died(api, 3) == 1 && st->clip_active && !strcmp(st->clip_asset, "re2:player/pl00/moves") &&
              st->clip_move == 2);
        PeTripResult trip = {.armed = 1, .count = 1, .defeated = 1, .stage = room.stage, .room = room.room,
                             .session = pe_trip_session(api), .slot = {0}};
        snprintf(trip.game, sizeof trip.game, "re2");
        CHECK(trip.session == last);

        /* Stop before the trip has put her back: nothing of the battle stays on the host */
        ctl->stop();
        CHECK(!st->active && api->session_id() == 0);
        CHECK(!st->clip_active && !st->backdrop_armed && st->release_calls > released);
        CHECK(st->rumble_small == 0 && st->rumble_large == 0);

        /* Continue waits while that trip is still out; the battle's late calls change nothing */
        ctl->resume();
        pump_frames(st, 5, 0);
        CHECK(!st->active && api->session_id() == 0);
        CHECK(died(api, 9) == 0 && !st->clip_active);
        PeReEnemyPlacement joins[4];
        uint8_t order[4];
        CHECK(api->battle_step(0, 0, 1, joins, 4) == 0 && api->battle_target_order(order, 4) == 0);
        api->battle_foe_moved(0, 1, 1);
        const int paid = st->points_calls, dropped = st->drop_calls;
        st->carried = 1;
        api->battle_foe_died(0);
        CHECK(st->points_calls == paid);   /* a stopped session's late kill pays no BP */
        CHECK(st->drop_calls == dropped);  /* and drops nothing */
        st->carried = 0;
        api->battle_end(0);
        CHECK(pe_trip_report(&trip, api) == 0 && trip.armed);   /* no session to report to yet */

        /* the trip ends (the encounter side puts her back): Continue goes on, as a new session */
        const int armed_before = st->backdrop_armed;
        api->resume_after_battle();
        CHECK(!armed_before && !st->backdrop_armed && !st->active);
        pump_frames(st, 3, 0);
        const unsigned now = api->session_id();
        CHECK(st->active && now != 0 && now != last && api->room(&room) == 0);
        /* the old fight's result belongs to the stopped session: dropped, not applied here */
        CHECK(pe_trip_report(&trip, api) == -1 && !trip.armed);
        CHECK(died(api, 1) == 0 && !st->clip_active);   /* no battle of this session's yet */
        last = now;

        /* and a fight in the new session works as the first did */
        CHECK(api->pause_for_battle() == 1 && st->backdrop_armed);
        CHECK(died(api, 2) == 1 && st->clip_active && st->clip_frame == 2);
        api->battle_end(0);
        api->resume_after_battle();
        CHECK(!st->clip_active && !st->backdrop_armed && st->bystanders == 0 && api->room(&room) == 0);
        pump_frames(st, 2, 0);
        CHECK(st->active && api->session_id() == now);
    }

    /* a Stop with no battle out: Continue at once, a new session */
    ctl->stop();
    ctl->resume();
    CHECK(st->active && api->session_id() != 0 && api->session_id() != last);
    pe_re_play_shutdown();
    CHECK(st->shutdown_calls == 1);
}

/* ---- T2-8: every optional tail member, present and cut off ----
 * An older host is a shorter ReHost: its struct_size stops early and whatever follows it in memory is not
 * a ReHost. The cut host (RE_STUB_MODE_CUT) puts the bytes after struct_size on a page nothing may read,
 * so any tail read that skips RE_HOST_HAS stops the program on that page, and the handler below names the
 * byte. The sweep cuts the full stub host at every pointer step, so a member added later is covered
 * without a new test. */
static size_t s_sweep_cut;   /* the cut being run, for the report */

/* Names for the members appended after the first Phase C member, so a report names the hook; any other
 * byte is reported by its offset. */
#define TAIL_MEMBER(m) {offsetof(ReHost, m), sizeof ((ReHost *)0)->m, #m}
static const struct { size_t at, size; const char *name; } k_tail[] = {
    TAIL_MEMBER(ui_present), TAIL_MEMBER(ui_poll), TAIL_MEMBER(ui_hide), TAIL_MEMBER(prompt_show),
    TAIL_MEMBER(weapon_store), TAIL_MEMBER(weapon_withdraw), TAIL_MEMBER(player_recover),
    TAIL_MEMBER(open_native_menu), TAIL_MEMBER(player_zone_hurt), TAIL_MEMBER(set_tank_walk),
    TAIL_MEMBER(set_player_height), TAIL_MEMBER(caption_show), TAIL_MEMBER(add_points),
    TAIL_MEMBER(player_level), TAIL_MEMBER(ammo_carried), TAIL_MEMBER(give_drop),
    TAIL_MEMBER(weapon_upgrade),
};

static void put_text(const char *t) {
#if defined(_WIN32)
    fputs(t, stderr);
    fflush(stderr);
#else
    (void)!write(2, t, strlen(t));
#endif
}
static void put_number(unsigned long v) {   /* signal-safe */
    char b[24];
    int n = (int)sizeof b;
    b[--n] = 0;
    do { b[--n] = (char)('0' + v % 10); v /= 10; } while (v && n);
    put_text(b + n);
}
static void report_guard_read(const void *addr) {
    const long at = re_host_stub_guard_offset(addr);
    if (at < 0) return;                     /* not ours: let the crash be a crash */
    put_text("FAIL host stub sweep: ReHost byte ");
    put_number((unsigned long)at);
    for (size_t i = 0; i < sizeof k_tail / sizeof k_tail[0]; i++)
        if ((size_t)at >= k_tail[i].at && (size_t)at < k_tail[i].at + k_tail[i].size) {
            put_text(" (");
            put_text(k_tail[i].name);
            put_text(")");
        }
    put_text(" was read past a host cut at ");
    put_number((unsigned long)s_sweep_cut);
    put_text(" bytes without RE_HOST_HAS\n");
#if defined(_WIN32)
    ExitProcess(1);
#else
    _exit(1);
#endif
}
#if defined(_WIN32)
static LONG CALLBACK on_access_fault(EXCEPTION_POINTERS *e) {
    if (e->ExceptionRecord->ExceptionCode == EXCEPTION_ACCESS_VIOLATION && e->ExceptionRecord->NumberParameters >= 2)
        report_guard_read((const void *)e->ExceptionRecord->ExceptionInformation[1]);
    return EXCEPTION_CONTINUE_SEARCH;
}
static void watch_guard(void) { AddVectoredExceptionHandler(1, on_access_fault); }
#else
static void on_access_fault(int sig, siginfo_t *info, void *ctx) {
    (void)ctx;
    report_guard_read(info->si_addr);
    signal(sig, SIG_DFL);
    raise(sig);
}
static void watch_guard(void) {
    struct sigaction sa;
    memset(&sa, 0, sizeof sa);
    sa.sa_sigaction = on_access_fault;
    sa.sa_flags = SA_SIGINFO;
    sigemptyset(&sa.sa_mask);
    sigaction(SIGSEGV, &sa, NULL);
    sigaction(SIGBUS, &sa, NULL);
}
#endif

static int has_member(size_t cut, size_t at, size_t size) { return cut >= at + size; }
#define CUT_HAS(cut, m) has_member(cut, offsetof(ReHost, m), sizeof ((ReHost *)0)->m)

/* One short run on a host cut at `cut` bytes: start the room, walk the field, open the pause menu, close it,
 * stop. A cut below the required members must be refused; above them every optional member is called only
 * when it lies inside the cut. */
static void sweep_one(const char *store, size_t cut) {
    s_sweep_cut = cut;
    re_host_stub_cut(cut);
    re_host_stub_reset(RE_STUB_MODE_CUT);
    ReHostStubState *st = re_host_stub_state();
    st->rich_ui = 1;
    const int required = CUT_HAS(cut, bind_lifecycle);
    const int ok = pe_re_play_init(store) == 0;
    if (!required) {
        if (ok) {
            fprintf(stderr, "FAIL host stub sweep: a host cut at %zu bytes (before bind_lifecycle) was taken\n", cut);
            failures++;
            pe_re_play_shutdown();
        }
        return;
    }
    if (!ok) {
        fprintf(stderr, "FAIL host stub sweep: a host cut at %zu bytes was refused\n", cut);
        failures++;
        return;
    }
    const PeRePlayControls *ctl = pe_re_play_controls();
    ctl->start();
    pump_frames(st, 4, 0);
    const int active = st->active;
    pump_frames(st, 1, RE_HOST_SELECT);
    const int rich = CUT_HAS(cut, ui_present) && CUT_HAS(cut, ui_poll);
    const int presented = st->ui_present_calls, shown = st->ui_shown, plain_pause = st->dialogue_busy;
    st->ui_inputs[0].input = PE_RE_UI_IN_CANCEL, st->ui_input_count = 1;
    pump_frames(st, 2, 0);
    const int hidden = !st->ui_shown;
    ctl->stop();
    pe_re_play_shutdown();

    int bad = !active;
    bad |= rich ? !(presented >= 1 && shown && !plain_pause) : !(presented == 0 && plain_pause);
    bad |= CUT_HAS(cut, ui_hide) && rich && !hidden;
    bad |= !CUT_HAS(cut, ui_present) && st->ui_present_calls;
    bad |= !CUT_HAS(cut, ui_poll) && st->ui_poll_calls;
    bad |= !CUT_HAS(cut, ui_hide) && st->ui_hide_calls;
    bad |= CUT_HAS(cut, prompt_show) ? st->prompt_calls == 0 : st->prompt_calls != 0;
    bad |= !CUT_HAS(cut, weapon_store) && st->weapon_store_calls;
    bad |= !CUT_HAS(cut, weapon_withdraw) && st->weapon_withdraw_calls;
    bad |= !CUT_HAS(cut, player_recover) && st->recover_calls;
    bad |= !CUT_HAS(cut, open_native_menu) && st->native_menu_calls;
    bad |= !CUT_HAS(cut, player_zone_hurt) && st->zone_hurt_calls;
    bad |= CUT_HAS(cut, set_tank_walk) ? st->tank_calls == 0 : st->tank_calls != 0;
    bad |= !CUT_HAS(cut, set_player_height) && st->height_calls;
    if (bad) {
        fprintf(stderr, "FAIL host stub sweep: cut at %zu bytes: active %d, menu shown %d/%d hidden %d, text pause %d, "
                "prompt %d, poll %d, hide %d\n", cut, active, presented, shown, hidden, plain_pause,
                st->prompt_calls, st->ui_poll_calls, st->ui_hide_calls);
        failures++;
    }
}

static void test_tail_sweep(const char *store) {
    /* The full stub must fill every member from the first Phase C one to the end, so the present side of a
     * member appended later is tested too: a new hook needs a stub answer before this passes. */
    re_host_stub_reset(RE_STUB_MODE_FULL);
    const unsigned char *full = (const unsigned char *)re_host();
    for (size_t at = offsetof(ReHost, ui_present); at + sizeof(void *) <= sizeof(ReHost); at += sizeof(void *)) {
        int set = 0;
        for (size_t b = 0; b < sizeof(void *); b++) set |= full[at + b];
        if (!set) {
            fprintf(stderr, "FAIL host stub sweep: the stub host leaves ReHost byte %zu empty; give the new tail "
                    "member a stub answer\n", at);
            failures++;
        }
    }
    watch_guard();
    if (!re_host_stub_guard_ready())
        fprintf(stderr, "host stub sweep: no guard page here; cut hosts still checked, stray reads not caught\n");
    int runs = 0;
    for (size_t cut = sizeof(void *); cut <= sizeof(ReHost); cut += sizeof(void *), runs++) sweep_one(store, cut);
    if (sizeof(ReHost) % sizeof(void *)) sweep_one(store, sizeof(ReHost)), runs++;
    printf("host stub sweep: %d cuts of a %zu-byte host\n", runs, sizeof(ReHost));
}

/* The Phase C to F members with something to answer: the rich pause menu's native gear row, the field
 * prompt as Aya walks, and the menu closing on Cancel. */
static void test_rich_menu_native(const char *store) {
    re_host_stub_reset(RE_STUB_MODE_FULL);
    ReHostStubState *st = re_host_stub_state();
    st->rich_ui = 1;
    CHECK(pe_re_play_init(store) == 0);
    const PeRePlayControls *ctl = pe_re_play_controls();
    ctl->start();
    pump_frames(st, 4, 0);
    CHECK(st->prompt_calls > 0);
    pump_frames(st, 1, RE_HOST_START);          /* status screen */
    pump_frames(st, 1, 0);
    int gear = -1;
    for (int tries = 0; tries < 4 && gear < 0; tries++) {
        for (int i = 0; i < st->ui.row_count; i++)
            if (st->ui.actions[i] == PE_RE_MENU_ACT_OPEN_NATIVE_MENU) { gear = i; break; }
        if (gear >= 0 || !st->ui_shown) break;
        st->ui_inputs[0].input = PE_RE_UI_IN_PANE, st->ui_inputs[0].pane = 1, st->ui_input_count = 1;
        pump_frames(st, 1, 0);
    }
    CHECK(st->ui_shown && gear >= 0);
    if (gear >= 0) {
        int n = 0;
        if (gear != st->ui.cursor)
            st->ui_inputs[n].input = PE_RE_UI_IN_MOVE, st->ui_inputs[n].delta = gear - st->ui.cursor, n++;
        st->ui_inputs[n++].input = PE_RE_UI_IN_CONFIRM;
        st->ui_input_count = n;
        pump_frames(st, 3, 0);
        CHECK(st->native_menu_calls == 1 && st->last_native_menu == 0);
        CHECK(!st->ui_shown && st->ui_hide_calls >= 1);
    }
    ctl->stop();
    pe_re_play_shutdown();
}

int main(void) {
    const char *store = PE_RE_STUB_DIR "/store";
    pe_imp_mkdirs(PE_RE_STUB_DIR);
    pe_mod_core_open(PE_RE_STUB_DIR "/prefs.ini", 0);
    pe_mod_core_start();
    CHECK(build_synthetic_store(store) == 0);
    test_invalid_host_rejected(store);
    test_minimal_host(store);
    test_full_stub_host(store);
    test_battle_stop_continue(store);
    test_rich_menu_native(store);
    test_tail_sweep(store);
    if (failures) return 1;
    printf("re-host stub boundary passed\n");
    return 0;
}
