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
    RE_STUB_MODE_INVALID = 2
};

typedef struct ReHostStubFade {
    int blend;
    uint8_t r, g, b;
} ReHostStubFade;

typedef struct ReHostStubState {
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

    /* Lifecycle & title hooks registered by the runtime */
    ReHostCallback frame, save_read, new_game, save_committed;
    ReHostTitleCallback title_cb;
    void *title_user;
} ReHostStubState;

void re_host_stub_reset(int mode);
ReHostStubState *re_host_stub_state(void);

#endif
