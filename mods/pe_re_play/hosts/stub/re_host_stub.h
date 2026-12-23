#ifndef RE_HOST_STUB_H
#define RE_HOST_STUB_H

#include <stddef.h>
#include <stdint.h>

#include "re_host.h"

/* A standalone second ReHost adapter with no game engine dependencies. It records every call
 * across the ReHost boundary so tests can verify the shared runtime against both a full adapter
 * and a minimal adapter that implements only the required callbacks. */

enum {
    RE_STUB_MODE_FULL = 0,
    RE_STUB_MODE_MINIMAL = 1,
    RE_STUB_MODE_INVALID = 2,
    /* The full host cut short at re_host_stub_cut()'s size: struct_size says so, and the bytes after it
     * sit on a page nothing may read (POSIX and Windows), so a tail member read without RE_HOST_HAS
     * stops the program there instead of reading whatever follows a shorter, older host. */
    RE_STUB_MODE_CUT = 3
};

/* A rich menu frame as the stub saw it (ReHost.ui_present), and the field prompt (prompt_show) */
#define RE_STUB_UI_ROWS 24
#define RE_STUB_UI_INPUTS 8
typedef struct ReHostStubUi {
    int screen, row_count, cursor;
    char title[80];
    char rows[RE_STUB_UI_ROWS][48];
    int actions[RE_STUB_UI_ROWS];
} ReHostStubUi;

typedef struct ReHostStubFade {
    int blend;
    uint8_t r, g, b;
} ReHostStubFade;

typedef struct ReHostStubState {
    int reset_serial;                 /* which re_host_stub_reset this state came from */
    int init_calls, shutdown_calls;
    char mod_id[64], store[256];
    char room[PE_IMP_ID_MAX];
    int active, camera, floor;
    double x, z;
    int facing;
    int shade, curtain, hold;
    int masks, player_size;
    int placements;
    int scene_actors, effects;
    uint8_t mask_groups[16];
    int scene_locked, scene_move_mode;
    int host_blackout;

    /* Dialogue & menus */
    char title[128];
    char choices[16][64];
    int choice_count, choice_at;
    int dialogue_busy, next_choice;
    uint16_t buttons;

    /* Optional callbacks observed */
    int load_screen_calls, save_screen_calls;
    int progress_registered, progress_enabled;
    const ReHostProgress *progress;
    int heal_calls, cure_poison_calls, poisoned_queries;
    int is_poisoned;
    int equip_calls;
    char equipped_game[16];
    uint16_t equipped_item;
    ReHostStubFade fades[4];
    int saw_fade;
    int shake_dx, shake_dy, last_shake_dx, last_shake_dy, saw_shake;
    int saw_lines, lines_nonzero;
    int scroll_rows;                  /* screen_scroll's last rows, and whether it had a picture above */
    const uint8_t *scroll_above;
    int rumble_small, rumble_large, saw_rumble;
    int shadow_count, saw_shadows;
    int last_shadow_work;
    uint8_t last_shadow_rgb[3];
    int16_t last_shadow_half_x, last_shadow_half_z;
    int room_light_active, saw_room_light;
    int door_count, saw_doors;
    char last_door_asset[64];
    int16_t last_door_pos[3], last_door_dir_y;
    int door_scene_on, door_scene_count, saw_door_scene;   /* ReHost.door_scene */
    char last_door_scene_asset[64];
    uint8_t last_light_ambient[3];
    uint8_t last_light0_rgb[3];
    uint16_t last_light0_kido;
    int16_t last_light0_pos[3];

    /* A battle in front of the room (arm/release_backdrop, battle_bystanders, set_player_clip) */
    int backdrop_armed, arm_calls, release_calls;
    uint32_t bystanders, bystander_alerts;
    int bystander_calls;
    int clip_active, clip_calls;
    char clip_asset[64];
    unsigned clip_move, clip_frame;

    /* The optional overlay, field prompt, weapon box, recovery and host menu members (Phase C to F) */
    int rich_ui;                      /* 1: ui_present takes the frame; 0: refuses it (text menus) */
    int ui_present_calls, ui_poll_calls, ui_hide_calls, ui_shown;
    ReHostStubUi ui;                  /* the last frame ui_present took */
    struct { int input, delta, pane; } ui_inputs[RE_STUB_UI_INPUTS];
    int ui_input_count;               /* ui_poll hands these out in turn, then PE_RE_UI_IN_NONE */
    int prompt_calls, prompt_active;
    char prompt_label[64];
    int caption_calls;
    char caption[200];                /* the subtitle up now (caption_show) */
    int weapon_store_calls, weapon_withdraw_calls;
    uint16_t last_stored, last_withdrawn;
    int recover_calls, last_recover_pct, last_recover_cure, last_recover_battle;
    int native_menu_calls, last_native_menu;
    int zone_hurt_calls, zone_hurt_frames;   /* player_zone_hurt: calls, and the frames it answers */
    int tank_calls, tank_on;                 /* set_tank_walk: calls, and whether the last one had a rule */
    int points_calls;                        /* add_points: kills paid */
    unsigned points;                         /* BP added in all */
    int level;                               /* player_level answers this */
    int carried;                             /* ammo_carried answers this */
    int drop_calls;                          /* give_drop: rare drops handed over */
    uint16_t drop_item;                      /* the last one */
    unsigned drop_rounds;
    int upgrade_calls;                       /* weapon_upgrade: parts fitted (answers 1, changes nothing) */
    uint16_t upgrade_from, upgrade_to;       /* the last one */
    int height_calls;                        /* set_player_height */
    double last_height;
    int last_zone_hurt_amount, last_zone_hurt_kind, last_zone_hurt_heading;

    /* Lifecycle & title hooks registered by the runtime */
    ReHostCallback frame, save_read, new_game, save_committed;
    ReHostTitleCallback title_cb;
    void *title_user;
} ReHostStubState;

void re_host_stub_reset(int mode);
/* RE_STUB_MODE_CUT's size in bytes (from 0 up to sizeof(ReHost)), kept over a reset. */
void re_host_stub_cut(size_t bytes);
/* 1 when a cut host ends on a page nothing may read; 0 where none could be made (the cut still applies). */
int re_host_stub_guard_ready(void);
/* The ReHost byte a read at `addr` was after, when `addr` lies on the guard page after a cut host; else -1.
 * Safe in a signal handler. */
long re_host_stub_guard_offset(const void *addr);
ReHostStubState *re_host_stub_state(void);

#endif
