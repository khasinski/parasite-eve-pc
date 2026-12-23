/* Links every shared and guest layer (docs/CROSS_GAME_HOSTING.md) with no host: none of a host
 * engine's headers, defines or libraries. It links the mod framework's core (pe_mod_core.c,
 * pe_mod_menu.c) and, for the rest a host supplies, tests/pe_re_headless_host.c, tests/pe_null_host.c
 * and the backend below. A symbol only an engine defines fails the link. Then the core starts the
 * guest mods, and the test checks Manage mods, services and events. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pe_mod_api.h"
#include "pe_mod_core.h"
#include "pe_mod_menu.h"
#include "pe_mod_panel_core.h"
#include "pe_save_core.h"
#include "re_play_api.h"
#include "pe_imp.h"
#include "pe_imp_enemy.h"
#include "pe_imp_guess.h"
#include "pe_imp_rig.h"
#include "import_host.h"
#include "pe_re_play_runtime.h"

extern const PeMod pe_mod_pe_src_re1, pe_mod_pe_src_re2, pe_mod_pe_src_re3, pe_mod_pe_src_dc1,
    pe_mod_pe_src_ff7, pe_mod_pe_src_ff8, pe_mod_pe_import;

static const PeMod *const s_mods[] = { &pe_mod_pe_src_re1, &pe_mod_pe_src_re2, &pe_mod_pe_src_re3,
                                        &pe_mod_pe_src_dc1, &pe_mod_pe_src_ff7, &pe_mod_pe_src_ff8,
                                        &pe_mod_pe_import, NULL };

/* A host with no hooks of its own; FF7's reader starts off, as a host's default would have it. */
static int default_on(const PeMod *mod) { return strcmp(mod->id, "pe_src_ff7") != 0; }
const PeModBackend *pe_mod_backend(void) {
    static const PeModBackend backend = { sizeof(PeModBackend), 0, NULL, NULL, NULL, -1, 1,
                                          default_on, NULL, "STUB HOST" };
    return &backend;
}

/* A host skeleton that isn't PE1's: every joint a bone of its own, numbered apart. */
static const PeImpSkeleton k_other = {
    "test/other", {100, 101, 102, 103, 104, 105, 106, 107, 108, 109, 110, 111, 112, 113, 114, 115}};

static int failures, heard;
static int hear(void *ctx, void *user) { (void)user; heard += *(int *)ctx; return 1; }
static int hear_stop(void *ctx, void *user) { (void)user; heard += 10 * *(int *)ctx; return PE_HANDLED_STOP; }
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); failures++; } } while (0)

/* A second host's own battle balance: uses only neutral PeImpEnemyMoves, never PE1's formulas. */
static void other_host_balance(const PeImpEnemyMoves *picked, int scale, PeImpEnemyBody body,
                               PeImpEnemyProfile *p, void *user) {
    (void)body; (void)user;
    p->height = (int)lround(picked->height * scale / 1000.0);
    p->hp = 250;
    p->exp = 0;
    p->defense = 0;
    p->speed = picked->walk >= 0 ? 15 : 0;
    p->radius = p->height / 3;
    for (int k = 0; k < PE_IMP_ENEMY_ATTACKS && p->attack[k].anim; k++) p->attack[k].power = 35;
}

static void check_second_host_enemy_and_guest(void) {
    /* 1. Existing guests scale to another host's person height (1000 units, not PE1's 551). */
    const int other_person = 1000;
    int yaw = -1, scale = -1;
    CHECK(pe_imp_enemy_defaults("re2", other_person, &yaw, &scale) == 0);
    CHECK(yaw == PE_RE_ENEMY_YAW && scale == (int)lround(1000.0 * other_person / PE_RE_PERSON));

    /* 2. A new guest registers a naming table, joint rig and enemy frame with zero host changes. */
    static const PeImpRig k_guest_rig = {
        .name = "stub-guest/human", .parts = 2,
        .part = {
            {.bone = PE_JOINT_CHEST, .dst = {{PE_JOINT_CHEST, 1}, {PE_JOINT_CHEST, 0}}},
            {.bone = PE_JOINT_HIPS,  .dst = {{PE_JOINT_HIPS,  1}, {PE_JOINT_HIPS,  0}}},
        }
    };
    CHECK(pe_imp_add_game("stubg", "Stub Guest", "Stub Guest") == 0);
    CHECK(pe_imp_set_naming("stubg", "{\"player/hero\":\"Hero\"}") == 0);
    CHECK(pe_imp_add_rig("stubg", "player/", &k_guest_rig) == 0);
    CHECK(pe_imp_set_enemy_frame("stubg", 1024, 2000) == 0);
    PeImpRig resolved;
    CHECK(pe_imp_rig_resolve(pe_imp_rig_for_game("stubg"), &k_other, &resolved) == 0);
    CHECK(resolved.parts == 2 && resolved.part[0].bone == 100 + PE_JOINT_CHEST &&
          resolved.part[1].bone == 100 + PE_JOINT_HIPS);
    CHECK(pe_imp_enemy_defaults("stubg", other_person, &yaw, &scale) == 0 && yaw == 1024 && scale == 500);

    /* 3. Neutral measuring + move picking feed another host's own enemy balance. */
    PeImpModel m = {0};
    PeImpAnimation a = {0};
    int16_t parent[2] = {-1, 0};
    int32_t rel[2][3] = {{0, -100, 0}, {0, 0, 0}};
    int32_t pos[2][3] = {{0, -100, 0}, {0, -100, 0}};
    PeImpPart parts[2] = {0};
    PeImpFace faces[2] = {0};
    static const int body_v[4][3] = {{-10, 100, 0}, {10, 100, 0}, {-10, 0, 0}, {10, 0, 0}};
    static const int arm_v[4][3] = {{-5, 0, 0}, {5, 0, 0}, {-5, -100, 0}, {5, -100, 0}};
    for (int p = 0; p < 2; p++) {
        const int (*verts)[3] = p ? arm_v : body_v;
        for (int j = 0; j < 4; j++)
            for (int c = 0; c < 3; c++) faces[p].v[j][c] = (int16_t)verts[j][c];
        parts[p].quad = &faces[p];
        parts[p].quads = 1;
    }
    m.bones = 2; m.parent = parent; m.rel = rel; m.pos = pos;
    m.parts = 2; m.part = parts;

    PeImpMove mv[3] = {0};
    int16_t data_idle[20 * 9] = {0}, data_walk[24 * 9] = {0}, data_atk[20 * 9] = {0};
    uint16_t ev_idle[20] = {0}, ev_walk[24] = {0}, ev_atk[20] = {0};
    const double pi = acos(-1.0);
    for (int f = 0; f < 20; f++) data_idle[f * 9 + 1] = -100;
    for (int f = 0; f < 24; f++) {
        data_walk[f * 9 + 1] = -100;
        data_walk[f * 9 + 8] = (int16_t)lround(150.0 * sin(2.0 * pi * f / 23.0));
    }
    for (int f = 0; f < 20; f++) {
        data_atk[f * 9 + 1] = -100;
        data_atk[f * 9 + 6] = (int16_t)lround(500.0 * sin(pi * f / 19.0));
    }
    ev_atk[10] = PE_IMP_EVENT_HIT;
    mv[0] = (PeImpMove){.frames = 20, .data = data_idle, .event = ev_idle};
    mv[1] = (PeImpMove){.frames = 24, .data = data_walk, .event = ev_walk};
    mv[2] = (PeImpMove){.frames = 20, .data = data_atk, .event = ev_atk};
    a.bones = 2; a.fps = 30; a.moves = 3; a.move = mv;

    PeImpEnemyMoves picked;
    PeImpEnemyGuess guess;
    char why[128] = "";
    const PeImpEnemyMoveHints no_hints = {-1, -1, -1, -1, 0, 0, 0};
    CHECK(pe_imp_enemy_pick_moves(&m, &a, PE_IMP_ENEMY_UPRIGHT, no_hints, &picked, why, sizeof why) == 0);
    CHECK(picked.idle == 0 && picked.walk == 1 && picked.attack == 2);
    CHECK(pe_imp_enemy_guess_with(&m, &a, "Guest Monster", "enemy/m/moves", yaw, scale, PE_IMP_ENEMY_UPRIGHT,
                                  no_hints, other_host_balance, NULL, &guess, why, sizeof why) == 0);
    CHECK(guess.p.height == 100 && guess.p.hp == 250 && guess.p.speed == 15 &&
          guess.p.attack[0].anim && guess.p.attack[0].power == 35);
}

static char s_panel_info_text[32] = "ready";
static void panel_info_fn(char *out, unsigned size) { snprintf(out, size, "%s", s_panel_info_text); }

static int s_panel_sub_shown = 1;
static int panel_sub_shown(void) { return s_panel_sub_shown; }
static void check_panel_core(void) {
    static int toggle_v = 0, seed_v = 1234;
    PePanelModel panel;
    char help[320], hints[128];

    CHECK(strcmp(pe_panel_host_title(), "STUB HOST") == 0);
    pe_menu_top_page("Panel Test", "Host-neutral panel test page.", 1);
    pe_menu_begin("Panel Test");
    CHECK(pe_menu_register_toggle(NULL, "Flag", "A flag row.", &toggle_v, NULL) == 0);
    CHECK(pe_menu_register_digits("Sub", "Seed", "Four-digit seed.", &seed_v, 4) == 0);
    CHECK(pe_menu_register_info("Sub", "Status", "Live status row.", panel_info_fn) == 0);
    pe_menu_page("Sub", "Sub-page description.", 10);
    pe_menu_begin(0);

    pe_panel_model_init(&panel);
    panel.open = 1;
    pe_panel_open_page(&panel);
    CHECK(pe_panel_at_top(&panel));
    int top_link = pe_panel_link_index(&panel, "Panel Test");
    CHECK(top_link >= 0);
    panel.cursor = top_link;
    pe_panel_clamp_cursor(&panel);
    CHECK(strstr(pe_panel_key_hints(&panel, NULL, hints, sizeof hints), "Enter open") != NULL);

    /* Open "Panel Test", toggle its flag, enter "Panel Test/Sub", edit digits, watch info changes. */
    pe_panel_accept(&panel);
    CHECK(strcmp(panel.path, "Panel Test") == 0 && panel.count == 2);
    CHECK(panel.entries[0].row >= 0 && toggle_v == 0);
    pe_panel_accept(&panel);
    CHECK(toggle_v == 1);
    pe_panel_move(&panel, 1);
    CHECK(panel.entries[panel.cursor].row < 0);
    pe_panel_accept(&panel);
    CHECK(strcmp(panel.path, "Panel Test/Sub") == 0 && panel.count == 2);

    /* Digit editing on the Seed row. */
    pe_panel_accept(&panel);
    CHECK(panel.edit.row >= 0);
    CHECK(strstr(pe_panel_key_hints(&panel, NULL, hints, sizeof hints), "0-9 type") != NULL);
    pe_panel_edit_type(&panel, 5);
    pe_panel_edit_type(&panel, 6);
    pe_panel_edit_bump(&panel, 1);
    pe_panel_edit_done(&panel, 1);
    CHECK(panel.edit.row == -1 && seed_v == 5644);

    /* Info-row watcher detects changes in visible info text. */
    pe_panel_watch_info(&panel);
    panel.dirty = 0;
    CHECK(pe_panel_watch_info(&panel) == 0 && panel.dirty == 0);
    snprintf(s_panel_info_text, sizeof s_panel_info_text, "done");
    CHECK(pe_panel_watch_info(&panel) == 1 && panel.dirty == 1);

    /* Going back remembers position and lands on the link we came from; back at top closes panel. */
    CHECK(pe_panel_help_text(&panel, NULL, help, sizeof help) != NULL);
    pe_panel_back(&panel);
    CHECK(strcmp(panel.path, "Panel Test") == 0 && panel.cursor == 1);
    pe_panel_back(&panel);
    CHECK(pe_panel_at_top(&panel) && panel.cursor == top_link);
    pe_panel_back(&panel);
    CHECK(panel.open == 0);

    /* A page shown only while its predicate says so (pe_menu_page_shown_if): hidden, its link, its rows
     * and the pages below it leave the panel; a panel left on it opens at the top; shown, all come back. */
    pe_menu_begin("Panel Test");
    CHECK(pe_menu_page_shown_if("Sub", panel_sub_shown) == 0);
    pe_menu_begin(0);
    s_panel_sub_shown = 0;
    CHECK(!pe_menu_page_shown("Panel Test/Sub") && !pe_menu_page_shown("Panel Test/Sub/Deeper"));
    CHECK(pe_menu_page_shown("Panel Test") && pe_menu_page_shown("Panel Test/Subway"));
    panel.open = 1;
    pe_panel_go(&panel, "Panel Test", 0);
    CHECK(panel.count == 1 && pe_panel_link_index(&panel, "Panel Test/Sub") < 0);
    pe_panel_go(&panel, "Panel Test/Sub", 0);
    CHECK(panel.count == 0);
    pe_panel_open_page(&panel);
    CHECK(pe_panel_at_top(&panel));
    s_panel_sub_shown = 1;
    pe_panel_go(&panel, "Panel Test", 0);
    CHECK(panel.count == 2 && pe_panel_link_index(&panel, "Panel Test/Sub") >= 0);
    CHECK(pe_menu_page_info("Panel Test/Sub")->order == 10);   /* its order and words are kept */
    panel.open = 0;
}

static int s_target_builds;
static int other_host_skin_target(const PeImpBuild *ctx, const char *asset_id, const char *folder,
                                  char *log, size_t logn, char *why, size_t n) {
    (void)ctx; (void)asset_id; (void)folder; (void)why; (void)n;
    if (log && logn) snprintf(log, logn, "other-host skin built");
    s_target_builds++;
    return 0;
}

static int s_imp_inits, s_imp_opens, s_imp_closes, s_imp_binds;
static void imp_stub_init(void) { s_imp_inits++; }
static const void *imp_stub_open(char *why, size_t n) { (void)why; (void)n; s_imp_opens++; return &s_imp_opens; }
static void imp_stub_close(const void *t) { if (t == &s_imp_opens) s_imp_closes++; }
static void imp_stub_bind(const char *id, int (*fn)(void *, void *)) { if (id && fn) s_imp_binds++; }
static int imp_dummy_frame(void *ev, void *u) { (void)ev; (void)u; return 0; }

static void check_second_host_import_and_target(void) {
    /* Verify ImportHost optional contract both on the null host (import_host()) and a populated
     * second-host adapter, plus registering a non-PE1 build target (layer 5). */
    char why[128] = "";
    CHECK(import_host_open_targets(import_host(), why, sizeof why) == NULL && why[0] != 0);

    static const ImportHost full_imp = {
        sizeof(ImportHost), imp_stub_init, imp_stub_open, imp_stub_close, imp_stub_bind, NULL, NULL
    };
    import_host_init(&full_imp);
    const void *tok = import_host_open_targets(&full_imp, why, sizeof why);
    CHECK(tok == &s_imp_opens);
    import_host_close_targets(&full_imp, tok);
    import_host_bind_frame(&full_imp, "pe_import", imp_dummy_frame);
    CHECK(s_imp_inits == 1 && s_imp_opens == 1 && s_imp_closes == 1 && s_imp_binds == 1);

    static const PeImpTarget k_other_target = {
        {PE_IMP_API_VERSION, sizeof(PeImpTarget)}, "other-skins", 1, PE_IMP_MODEL,
        "Build for second host", 1, other_host_skin_target
    };
    int before = pe_imp_targets();
    CHECK(pe_imp_add_target(&k_other_target) == 0);
    CHECK(pe_imp_targets() == before + 1);
    const PeImpTarget *found = NULL;
    for (int i = 0; i < pe_imp_targets(); i++)
        if (strcmp(pe_imp_target(i)->module, "other-skins") == 0) found = pe_imp_target(i);
    CHECK(found == &k_other_target);
    char log[64] = "";
    CHECK(found && found->build(NULL, "re2:player/leon", ".", log, sizeof log, why, sizeof why) == 0);
    CHECK(s_target_builds == 1 && strcmp(log, "other-host skin built") == 0);
}

static void check_save_core(void) {
    static uint32_t active_val = 0, off_val = 0;
    static const PeSaveCoreRecord rec_active = {"pe_src_re3.state", 1, &active_val, sizeof active_val, NULL, NULL, NULL, NULL};
    static const PeSaveCoreRecord rec_off = {"pe_src_ff7.state", 1, &off_val, sizeof off_val, NULL, NULL, NULL, NULL};
    PeSaveCore saver, loader;
    uint8_t blob[256];
    unsigned written = 0, ver = 0;
    uint32_t peeked = 0;

    CHECK(pe_save_core_init(&saver, sizeof blob) == 0);
    CHECK(pe_save_core_register(&saver, &rec_active, "pe_src_re3") == 0);
    CHECK(pe_save_core_register(&saver, &rec_off, "pe_src_ff7") == 0);
    active_val = 0x12345678u;
    off_val = 0xCAFEBABEu;
    /* pe_src_re3 is active, pe_src_ff7 is off: only active mod's record is serialized. */
    CHECK(pe_save_core_write(&saver, blob, sizeof blob, &written) == 0 && written > PE_SAVE_CORE_HEADER_SIZE);
    CHECK(pe_save_core_peek(blob, sizeof blob, "pe_src_re3.state", &ver, &peeked, sizeof peeked, NULL) == 1 &&
          ver == 1u && peeked == 0x12345678u);
    CHECK(pe_save_core_peek(blob, sizeof blob, "pe_src_ff7.state", &ver, &peeked, sizeof peeked, NULL) == 0);

    active_val = 0;
    CHECK(pe_save_core_init(&loader, sizeof blob) == 0);
    CHECK(pe_save_core_register(&loader, &rec_active, "pe_src_re3") == 0);
    pe_save_core_read(&loader, blob, sizeof blob);
    CHECK(active_val == 0x12345678u && pe_save_core_record_load(&loader, "pe_src_re3.state") == PE_SAVE_CORE_RECORD_LOADED);
    pe_save_core_new_game(&loader);
    CHECK(active_val == 0u);
}

int main(void) {
    pe_imp_mkdirs(PE_HOST_FREE_DIR);                         /* the "preferences" folder: the build's */
    pe_mod_core_open(PE_HOST_FREE_DIR "/prefs.ini", 0);
    pe_mod_core_start_mods(s_mods);                          /* every init, in dependency order */
    CHECK(pe_mod_core_count() == 7);
    CHECK(pe_mod_core_running_count() == 6);                 /* all but FF7's reader */
    /* The import menu needs only the guest readers: it runs on a host with none of PE1's mods. */
    CHECK(pe_mod_is_running("pe_src_re2") && pe_mod_is_running("pe_src_ff8") && pe_mod_is_running("pe_import") && !pe_mod_is_running("pe_src_ff7"));
    CHECK(pe_mod_requested("pe_src_re1") && !pe_mod_requested("pe_src_ff7"));
    CHECK(pe_menu_row_count() >= 20);                          /* Manage mods: All mods and a row each */
    CHECK(pe_imp_readers() > 0);
    {   /* every guest's person rig fits a host skeleton that isn't Aya's */
        const char *games[] = {"re1", "re2", "re3", "dc1", "ff8"};
        for (unsigned i = 0; i < sizeof games / sizeof games[0]; i++) {
            const struct PeImpRig *rig = pe_imp_rig_for_game(games[i]);
            PeImpRig out;
            CHECK(rig && pe_imp_rig_resolve(rig, &k_other, &out) == 0);
            for (int p = 0; rig && p < out.parts; p++)
                CHECK(out.part[p].bone >= 100 && out.part[p].dst[0].a >= 100 && out.part[p].dst[1].a >= 100);
        }
        PeImpSkeleton no_hands = k_other;
        no_hands.bone[PE_JOINT_HAND_R] = -1;                   /* a host without one: refused, not guessed */
        PeImpRig out;
        CHECK(pe_imp_rig_resolve(pe_imp_rig_for_game("re2"), &no_hands, &out) == -1);
    }
    check_second_host_enemy_and_guest();
    check_second_host_import_and_target();
    check_panel_core();
    CHECK(pe_mod_pe_import.init != NULL);
    CHECK(pe_re_play_init(".") == 0);                       /* the runtime starts on the headless host */
    CHECK(pe_service_get(RE_PLAY_SERVICE, RE_PLAY_SERVICE_VERSION) != NULL);   /* published to the core */
    int room = pe_event_id("test.link"), two = 2;
    CHECK(room >= PE_EVENT_FIRST && pe_event_id("test.link") == room);
    const int once = pe_event_id("test.once");
    CHECK(pe_hook_add(once, hear, NULL, PE_PRIORITY_NORMAL, "test") == 0);
    CHECK(pe_hook_add(once, hear_stop, NULL, PE_PRIORITY_EARLY, "test") == 0);
    CHECK(pe_hook_add(room, hear, NULL, PE_PRIORITY_NORMAL, "test") == 0);
    CHECK(pe_hook_add(0, hear, NULL, PE_PRIORITY_NORMAL, "test") == -1);      /* this host has no hooks */
    CHECK(pe_event_emit(room, &two) == 0 && heard == 0);                       /* not started yet */
    pe_mod_core_start();
    CHECK(pe_event_emit(room, &two) == 1 && heard == 2);
    heard = 0;
    CHECK(pe_event_emit(once, &two) == 1 && heard == 20);                      /* the later handler never ran */
    CHECK(pe_mod_active("pe_src_re3") && !pe_mod_active("pe_src_ff7") && pe_mod_active(NULL));
    check_save_core();
    if (failures) return 1;
    printf("host-free link passed: %d readers\n", pe_imp_readers());
    return 0;
}
