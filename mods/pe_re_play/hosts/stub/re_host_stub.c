/* Standalone stub ReHost adapter: proves the ReHost boundary without any PE1 engine code. */
#include "re_host_stub.h"
#include "pe_re_scd.h"

#include <stdio.h>
#include <string.h>

static ReHostStubState s;
static int s_mode = RE_STUB_MODE_FULL;

static const ReHostGame k_stub_game = {
    .id = "stub",
    .label = "STUB HOST",
    .name = "Stub Host",
    .crossover = "STUB HOST CROSSOVER",
    .accent = {80, 180, 120}
};

void re_host_stub_reset(int mode) {
    memset(&s, 0, sizeof s);
    s.next_choice = -1;
    for (int i = 0; i < 4; i++) s.fades[i].blend = -1;
    s_mode = mode;
}

ReHostStubState *re_host_stub_state(void) { return &s; }

/* ---- Required callbacks ---- */
static void stub_init(const char *mod_id, const char *store) {
    s.init_calls++;
    snprintf(s.mod_id, sizeof s.mod_id, "%s", mod_id ? mod_id : "");
    snprintf(s.store, sizeof s.store, "%s", store ? store : "");
}

static void stub_shutdown(void) {
    s.shutdown_calls++;
    s.active = 0;
}

static int stub_show_room(const char *room_id, const PeImpRoomLogic *logic, int camera, int floor,
                          int place, double x, double z, int facing, char *why, size_t n) {
    if (!logic) {
        snprintf(why, n, "missing room logic");
        return -1;
    }
    snprintf(s.room, sizeof s.room, "%s", room_id ? room_id : "");
    s.active = 1;
    s.camera = camera;
    s.floor = floor;
    s.x = place ? x : 0;
    s.z = place ? z : 0;
    s.facing = place ? facing : 0;
    return 0;
}

static void stub_hide_room(void) { s.active = 0; }
static int stub_room_active(void) { return s.active; }
static void stub_room_fade(int shade, int curtain, int hold) { s.shade = shade; s.curtain = curtain; s.hold = hold; }
static void stub_player_pose(double *x, double *z, int *facing) { *x = s.x; *z = s.z; *facing = s.facing; }
static int stub_player_floor(void) { return s.floor; }
static void stub_place_player(double x, double z) { s.x = x; s.z = z; }
static void stub_face_player(int facing) { s.facing = facing; }
static int stub_position_blocked(double x, double z) { (void)x; (void)z; return 0; }
static void stub_set_masks(int on) { s.masks = on; }
static void stub_set_player_size(int percent) { s.player_size = percent; }
static double stub_player_scale(void) { return 5.73; }
static void stub_set_flag(int on) { (void)on; }
static void stub_set_placements(const struct PeReEnemyPlacement *placements, int count) {
    (void)placements;
    s.placements = count;
}
static int stub_say(const char *text) {
    if (s.dialogue_busy) return 0;
    snprintf(s.title, sizeof s.title, "%s", text ? text : "");
    s.choice_count = 0;
    s.dialogue_busy = 1;
    return 1;
}
static int stub_choose(const char *title, const char *const labels[], int count, int at) {
    if (s.dialogue_busy || count <= 0 || at < 0 || at >= count) return 0;
    snprintf(s.title, sizeof s.title, "%s", title ? title : "");
    s.choice_count = count > 16 ? 16 : count;
    s.choice_at = at;
    for (int i = 0; i < s.choice_count; i++) {
        snprintf(s.choices[i], sizeof s.choices[i], "%s", labels[i] ? labels[i] : "");
    }
    s.dialogue_busy = 1;
    return 1;
}
static int stub_dialogue_choice(void) { const int c = s.next_choice; s.next_choice = -1; return c; }
static int stub_dialogue_busy(void) { return s.dialogue_busy; }
static void stub_forget_dialogue(void) { s.dialogue_busy = 0; s.next_choice = -1; }
static int stub_field_free(void) { return !s.dialogue_busy; }
static uint16_t stub_held_buttons(void) { return s.buttons; }
static void stub_consume_interact(void) {}
static int stub_native_menu_active(void) { return 0; }
static void stub_bind_lifecycle(const char *mod_id, ReHostCallback frame, ReHostCallback save_read,
                                ReHostCallback new_game) {
    (void)mod_id;
    s.frame = frame;
    s.save_read = save_read;
    s.new_game = new_game;
}

/* ---- Optional callbacks ---- */
static void stub_open_save_screen(int arrange) { (void)arrange; s.save_screen_calls++; }
static void stub_open_load_screen(void) { s.load_screen_calls++; }
static void stub_set_scene_actors(const struct PeReSceneActor *actors, int count) { (void)actors; s.scene_actors = count; }
static void stub_set_effects(const PeImpRoomLogic *logic, const struct PeReEffect *effects, int count) {
    (void)logic; (void)effects;
    s.effects = count;
}
static void stub_scene_controls(int locked, int move_mode) { s.scene_locked = locked; s.scene_move_mode = move_mode; }
static void stub_set_mask_groups(const uint8_t groups[16]) { memcpy(s.mask_groups, groups, 16); }
static int stub_register_progress(const ReHostProgress *progress, ReHostCallback committed) {
    s.progress_registered = 1;
    s.progress = progress;
    s.save_committed = committed;
    return 0;
}
static int stub_enable_progress(void) { s.progress_enabled = 1; return 0; }
static void stub_bind_title(const char *mod_id, ReHostTitleCallback cb, void *user) {
    (void)mod_id;
    s.title_cb = cb;
    s.title_user = user;
}
static void stub_title_draw_rgb24(const uint8_t *rgb24, int y_start, int height) {
    (void)rgb24; (void)y_start; (void)height;
}
static void stub_set_host_blackout(int on) { s.host_blackout = on; }
static void stub_equip_weapon(const char *game, uint16_t item) {
    s.equip_calls++;
    snprintf(s.equipped_game, sizeof s.equipped_game, "%s", game ? game : "");
    s.equipped_item = item;
}
static void stub_screen_fade(unsigned layer, int blend, uint8_t r, uint8_t g, uint8_t b) {
    if (layer >= 4) return;
    s.fades[layer] = (ReHostStubFade){blend, r, g, b};
    if (blend >= 0) s.saw_fade = 1;
}
static void stub_screen_shake(int dx, int dy) {
    s.shake_dx = dx;
    s.shake_dy = dy;
    if (dx || dy) {
        s.saw_shake = 1;
        s.last_shake_dx = dx;
        s.last_shake_dy = dy;
    }
}
static void stub_rumble(int small, int large) {
    s.rumble_small = small;
    s.rumble_large = large;
    if (small || large) s.saw_rumble = 1;
}
static void stub_player_heal(void) { s.heal_calls++; s.is_poisoned = 0; }
static int stub_player_poisoned(void) { s.poisoned_queries++; return s.is_poisoned; }
static void stub_player_cure_poison(void) { s.cure_poison_calls++; s.is_poisoned = 0; }
static void stub_screen_lines(const int16_t *dx, const int16_t *dy) {
    if (!dx || !dy) return;
    s.saw_lines = 1;
    for (int i = 0; i < 240; i++) {
        if (dx[i] || dy[i]) {
            s.lines_nonzero = 1;
            break;
        }
    }
}
static void stub_screen_scroll(int rows, const uint8_t *above) { s.scroll_rows = rows, s.scroll_above = above; }
static void stub_set_shadows(const PeReActorShadow *shadows, int count) {
    s.shadow_count = shadows && count > 0 ? count : 0;
    if (s.shadow_count > 0) {
        s.saw_shadows = 1;
        s.last_shadow_work = shadows[0].work;
        s.last_shadow_rgb[0] = shadows[0].r;
        s.last_shadow_rgb[1] = shadows[0].g;
        s.last_shadow_rgb[2] = shadows[0].b;
        s.last_shadow_half_x = shadows[0].half_x;
        s.last_shadow_half_z = shadows[0].half_z;
    }
}
static void stub_set_room_light(const PeReRoomLight *light) {
    s.room_light_active = light && light->active ? 1 : 0;
    if (s.room_light_active) {
        s.saw_room_light = 1;
        memcpy(s.last_light_ambient, light->ambient, 3);
        memcpy(s.last_light0_rgb, light->light[0].rgb, 3);
        s.last_light0_kido = light->light[0].kido;
        memcpy(s.last_light0_pos, light->light[0].pos, sizeof s.last_light0_pos);
    }
}
static void stub_set_door_models(const PeReDoorModelDraw *doors, int count) {
    s.door_count = doors && count > 0 ? count : 0;
    if (s.door_count > 0) {
        s.saw_doors = 1;
        snprintf(s.last_door_asset, sizeof s.last_door_asset, "%s", doors[0].asset);
        s.last_door_pos[0] = doors[0].x, s.last_door_pos[1] = doors[0].y, s.last_door_pos[2] = doors[0].z;
        s.last_door_dir_y = doors[0].dir_y;
    }
}

static void stub_door_scene(int on, const PeReDoorModelDraw *doors, int count) {
    s.door_scene_on = on;
    s.door_scene_count = on && doors && count > 0 ? count : 0;
    if (on) s.saw_door_scene = 1;
    if (s.door_scene_count) snprintf(s.last_door_scene_asset, sizeof s.last_door_scene_asset, "%s", doors[0].asset);
}

static int stub_arm_backdrop(void) {
    s.arm_calls++;
    if (!s.active) return 0;
    s.backdrop_armed = 1;
    return 1;
}
static void stub_release_backdrop(void) { s.release_calls++; s.backdrop_armed = 0; }
static void stub_battle_bystanders(uint32_t slots, uint32_t alerts) {
    s.bystander_calls++;
    s.bystanders = slots, s.bystander_alerts = alerts;
}
static void stub_set_player_clip(const char *asset, unsigned move, unsigned player, unsigned frame, int loop,
                                 int reverse) {
    (void)player, (void)loop, (void)reverse;
    s.clip_calls++;
    s.clip_active = asset && *asset;
    snprintf(s.clip_asset, sizeof s.clip_asset, "%s", s.clip_active ? asset : "");
    s.clip_move = s.clip_active ? move : 0, s.clip_frame = s.clip_active ? frame : 0;
}

const ReHost *re_host(void) {
    static const ReHost k_full = {
        .struct_size = sizeof(ReHost),
        .init = stub_init,
        .shutdown = stub_shutdown,
        .show_room = stub_show_room,
        .hide_room = stub_hide_room,
        .room_active = stub_room_active,
        .room_fade = stub_room_fade,
        .player_pose = stub_player_pose,
        .player_floor = stub_player_floor,
        .place_player = stub_place_player,
        .face_player = stub_face_player,
        .position_blocked = stub_position_blocked,
        .set_masks = stub_set_masks,
        .set_player_size = stub_set_player_size,
        .player_scale = stub_player_scale,
        .set_placement_markers = stub_set_flag,
        .set_placement_meshes = stub_set_flag,
        .set_placement_idle = stub_set_flag,
        .set_placements = stub_set_placements,
        .say = stub_say,
        .choose = stub_choose,
        .dialogue_choice = stub_dialogue_choice,
        .dialogue_busy = stub_dialogue_busy,
        .forget_dialogue = stub_forget_dialogue,
        .field_free = stub_field_free,
        .held_buttons = stub_held_buttons,
        .consume_native_interact = stub_consume_interact,
        .open_save_screen = stub_open_save_screen,
        .native_menu_active = stub_native_menu_active,
        .arm_backdrop = stub_arm_backdrop,
        .release_backdrop = stub_release_backdrop,
        .bind_lifecycle = stub_bind_lifecycle,
        .set_scene_actors = stub_set_scene_actors,
        .set_effects = stub_set_effects,
        .scene_controls = stub_scene_controls,
        .set_mask_groups = stub_set_mask_groups,
        .register_progress = stub_register_progress,
        .enable_progress = stub_enable_progress,
        .bind_title = stub_bind_title,
        .title_draw_rgb24 = stub_title_draw_rgb24,
        .open_load_screen = stub_open_load_screen,
        .set_host_blackout = stub_set_host_blackout,
        .game = &k_stub_game,
        .equip_weapon = stub_equip_weapon,
        .screen_fade = stub_screen_fade,
        .screen_shake = stub_screen_shake,
        .rumble = stub_rumble,
        .player_heal = stub_player_heal,
        .player_poisoned = stub_player_poisoned,
        .player_cure_poison = stub_player_cure_poison,
        .screen_lines = stub_screen_lines,
        .screen_scroll = stub_screen_scroll,
        .set_shadows = stub_set_shadows,
        .set_room_light = stub_set_room_light,
        .set_door_models = stub_set_door_models,
        .door_scene = stub_door_scene,
        .set_player_clip = stub_set_player_clip,
        .battle_bystanders = stub_battle_bystanders,
    };

    /* Minimal host: only required callbacks up through bind_lifecycle; struct_size truncated
     * right after bind_lifecycle so every optional tail field must be skipped by RE_HOST_HAS. */
    static const ReHost k_minimal = {
        .struct_size = (uint32_t)(offsetof(ReHost, bind_lifecycle) + sizeof k_full.bind_lifecycle),
        .init = stub_init,
        .shutdown = stub_shutdown,
        .show_room = stub_show_room,
        .hide_room = stub_hide_room,
        .room_active = stub_room_active,
        .room_fade = stub_room_fade,
        .player_pose = stub_player_pose,
        .player_floor = stub_player_floor,
        .place_player = stub_place_player,
        .face_player = stub_face_player,
        .position_blocked = stub_position_blocked,
        .set_masks = stub_set_masks,
        .set_player_size = stub_set_player_size,
        .player_scale = stub_player_scale,
        .set_placement_markers = stub_set_flag,
        .set_placement_meshes = stub_set_flag,
        .set_placement_idle = stub_set_flag,
        .set_placements = stub_set_placements,
        .say = stub_say,
        .choose = stub_choose,
        .dialogue_choice = stub_dialogue_choice,
        .dialogue_busy = stub_dialogue_busy,
        .forget_dialogue = stub_forget_dialogue,
        .field_free = stub_field_free,
        .held_buttons = stub_held_buttons,
        .consume_native_interact = stub_consume_interact,
        .native_menu_active = stub_native_menu_active,
        .bind_lifecycle = stub_bind_lifecycle,
    };

    static const ReHost k_invalid = {
        .struct_size = sizeof(ReHost),
        .init = stub_init,
        /* missing required callbacks */
    };

    if (s_mode == RE_STUB_MODE_MINIMAL) return &k_minimal;
    if (s_mode == RE_STUB_MODE_INVALID) return &k_invalid;
    return &k_full;
}
