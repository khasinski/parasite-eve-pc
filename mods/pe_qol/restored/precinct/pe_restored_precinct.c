/* Cut-content restoration module: NYPD Police HQ Cut Rooms (Issue #241)
 * Implements PeRestoredModule and plugs into pe_qol/restored/pe_restored.c. */
#include "pe_restored_precinct.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "pe_disc_assets.h"
#include "pe_encounter.h"
#include "pe_extension_store.h"
#include "pe_game.h"
#include "pe_hooks.h"
#include "pe_mod_host.h"
#include "pe_mod_menu.h"
#include "pe_mod_state.h"
#include "pe_npc_loader.h"
#include "pe1/battle_runtime.h"
#include "pe1/cdrom.h"
#include "pe1/game_state.h"
#include "pe1/game_timers.h"
#include "pe1/pe_image.h"
#include "pe1/player_entity.h"
#include "pe1/scene_room.h"
#include "pe1/script_queue.h"

static int *s_mod_enabled;
static int s_sparkle = 1;
static int s_examine = 1;
static int s_drill_enabled = 1;
static int s_desk_npc = 1;
static int s_m109_patched;
static int s_prev_room;
static int s_place_at_hatch;
static int s_viewing_board;
static int s_npc_handle = -1;

/* Story guard: Torres dies at the start of the Day 3 NYPD attack (story progress V0x4A >= 0x178).
 * Never spawn Torres once he is dead — Wayne takes over the Armory desk instead. */
static int torres_is_alive(void) {
    return g_GameState.current_story_day <= 2 && g_ScriptVariableBank[74] < 0x178u;
}

static const PeNpcSpec k_npc_torres = {
    .owner = "precinct",
    .name = "Torres",
    .donor_map = 52,
    .donor_slot = 3,
    .disc = 1,
    .x = 520, .y = 0, .z = -2520,
    .yaw = 0x0000,
    .talk_radius = 260,
    .view_group = 0,
    .dialogue = "Torres: Didn't expect to see you down in the Tactical Training wing, Aya. Check the ranking board if you want to see who's on top."
};

static const PeNpcSpec k_npc_wayne = {
    .owner = "precinct",
    .name = "Wayne",
    .donor_map = 48,
    .donor_slot = 2,
    .disc = 1,
    .x = 520, .y = 0, .z = -2520,
    .yaw = 0x0000,
    .talk_radius = 260,
    .view_group = 0,
    .dialogue = "Wayne: Torres used to run the drills down here... I'm keeping the armory and ranking board up in his memory. Check the board if you're ready for a live drill in the garage."
};

static PePrecinctRanking s_ranking;
static const PeExtensionSection s_ext_section = {
    .key = "pe_qol/restored_precinct_ranking",
    .version = 1,
    .min_reader = 1,
    .size = sizeof s_ranking,
    .data = &s_ranking,
    .check = pe_precinct_ranking_check
};

static int s_drill_armed;
static int s_drill_active;
static int s_drill_fought;      /* the drill's battle has begun: free field after it means it is over */
static uint32_t s_drill_frames;
static uint32_t s_drill_damage;
static int s_prev_hp = -1;
static int s_last_rank;
static uint32_t s_last_score;

static PePrecinctRanking *ranking_state(void) {
    if (s_ranking.magic != 0x54545531u) pe_precinct_ranking_init(&s_ranking);
    return &s_ranking;
}

static void drill_cancel(void) {
    s_drill_armed = 0;
    s_drill_active = 0;
    s_drill_fought = 0;
    s_prev_hp = -1;
}

/* The save keeps the board from its first change on: enable the section before changing it. */
static PePrecinctRanking *ranking_change(void) {
    const PeRegResult r = pe_extension_enable(&s_ext_section);
    if (r != PE_REG_OK)
        pe_mod_log("pe_qol", "restored/precinct: ranking not kept in the save (%d)", (int)r);
    return ranking_state();
}

/* ---- Days 1-2 rooms (see pe_precinct_build_rooms) ---- */

static uint8_t s_garage_data[PE_PRECINCT_GARAGE_SECTORS * PE_PRECINCT_SECTOR];
static uint8_t s_armory_data[PE_PRECINCT_ARMORY_SECTORS * PE_PRECINCT_SECTOR];
static const void *s_built_disc;   /* the disc s_built is about */
static int s_built;

/* Both rooms' data can be matched up on this disc. Until it can, the hatch stays shut: the disc's own
 * M053 leads to Day 3. */
static int early_rooms_ready(void) {
    PeRoomBlobs m053, m054;
    if (PE_JAPAN || !g_CdImage) return 0;
    if (s_built_disc == g_CdImage) return s_built;
    s_built = 0;
    if (pe_disc_room(PE_PRECINCT_M053_GARAGE, &m053)) {
        if (pe_disc_room(PE_PRECINCT_M054_ARMORY, &m054)) {
            s_built = pe_precinct_build_rooms(m053.data, m053.data_size, m054.data, m054.data_size,
                                              s_garage_data, s_armory_data);
            s_built_disc = g_CdImage;
            pe_disc_room_free(&m054);
        }
        pe_disc_room_free(&m053);
    }
    pe_mod_log("pe_qol", "restored/precinct: M053/M054 %s", s_built ? "matched up" : "not as expected, left alone");
    return s_built;
}

/* Runs with the feature off too: nothing in the game leads here, and a save made in these rooms must
 * not load the crossed ones. The room's first read sets its row's size, its last gets the new data. */
static int on_disc_read(void *ctx, void *user) {
    const PeHookDiscRead *read = (const PeHookDiscRead *)ctx;
    int map;
    (void)user;
    for (map = PE_PRECINCT_M053_GARAGE; map <= PE_PRECINCT_M054_ARMORY; ++map) {
        SceneRoomSectorRange *row = &g_RoomSectorTable[map - 1];
        const int garage = map == PE_PRECINCT_M053_GARAGE;
        const unsigned sectors = garage ? PE_PRECINCT_GARAGE_SECTORS : PE_PRECINCT_ARMORY_SECTORS;
        if (read->sector < row->start ||
            read->sector > row->start + row->scratchSectors + row->textureSectors || !early_rooms_ready())
            continue;
        if (read->sector == row->start && read->count == row->scratchSectors)
            row->roomSectors = sectors;
        else if (read->sector == row->start + row->scratchSectors + row->textureSectors && read->count == sectors)
            memcpy(read->data, garage ? s_garage_data : s_armory_data, (size_t)sectors * PE_PRECINCT_SECTOR);
    }
    return 0;
}

/* The room's hatch, while where it leads is sound. */
static const PeRestoredDoor *open_door(int room) {
    if (room == PE_PRECINCT_M052_OFFICE && !early_rooms_ready()) return NULL;
    return pe_precinct_door_for_room(room);
}

static int in_door_zone(const PeRestoredDoor *d, int x, int z) {
    int64_t dx = (int64_t)x - d->x;
    int64_t dz = (int64_t)z - d->z;
    return dx * dx + dz * dz <= (int64_t)d->radius * (int64_t)d->radius;
}

/* ---- Day 3 M110 Live-Fire Drill hooks ---- */

static int on_script_random(void *ctx, void *user) {
    PeHookScriptRandom *roll = (PeHookScriptRandom *)ctx;
    SceneAssetView *room;
    size_t bytes, offset;
    uintptr_t base, next;
    (void)user;
    if (!s_mod_enabled || !*s_mod_enabled || !s_drill_armed || !pe_game_loaded() ||
        pe_in_battle() || pe_room_number() != PE_PRECINCT_M110_GARAGE || !roll || !roll->next ||
        *roll->start != 0 || *roll->end < 2 || *roll->end > 0x1000)
        return 0;
    room = g_GameState.loaded_scene_assets;
    if (!room) return 0;
    bytes = (size_t)g_RoomSectorTable[PE_PRECINCT_M110_GARAGE - 1].roomSectors * 2048u;
    base = (uintptr_t)room;
    next = (uintptr_t)roll->next;
    if (next < base || next - base > bytes || next - base < 20u) return 0;
    offset = (size_t)(next - base) - 20u;
    if (!pe_encounter_roll((const unsigned char *)room + offset, bytes - offset)) return 0;
    *roll->end = 1;
    s_drill_armed = 0;
    s_drill_active = 1;
    s_drill_fought = 0;
    s_drill_frames = 0;
    s_drill_damage = 0;
    s_prev_hp = (int)g_AyaSaveState.current_hp;
    pe_mod_log("pe_qol", "restored/precinct: live-fire drill started in M110 (HP=%d)", s_prev_hp);
    return 0;
}

static int on_battle_update(void *ctx, void *user) {
    int hp;
    (void)ctx;
    (void)user;
    if (!s_drill_active) return 0;
    s_drill_fought = 1;
    ++s_drill_frames;
    hp = (int)g_AyaSaveState.current_hp;
    if (s_prev_hp >= 0 && hp < s_prev_hp) s_drill_damage += (uint32_t)(s_prev_hp - hp);
    s_prev_hp = hp;
    return 0;
}

/* Won battles end at their rewards. Back in the field without them, Aya fled: no score, and the next
 * battle is not the drill. */
static int on_field_frame(void *ctx, void *user) {
    (void)ctx;
    (void)user;
    if (s_drill_active && s_drill_fought && !pe_in_battle() && pe_free_field()) {
        drill_cancel();
        pe_mod_log("pe_qol", "restored/precinct: drill left without a win, no score");
    }
    return 0;
}

static int on_battle_rewards(void *ctx, void *user) {
    PePrecinctRanking *r;
    uint32_t score;
    int rank;
    (void)ctx;
    (void)user;
    if (!s_drill_active) return 0;
    drill_cancel();
    r = ranking_change();
    score = pe_precinct_drill_score(s_drill_frames, s_drill_damage);
    rank = pe_precinct_ranking_insert(r, "Aya", score, s_drill_frames, s_drill_damage);
    s_last_score = score;
    s_last_rank = rank;
    if (rank == 1 && !r->first_place_rewarded) r->first_place_rewarded = 1u;
    pe_mod_log("pe_qol", "restored/precinct: drill score=%u rank=%d (frames=%u dmg=%u)",
               (unsigned)score, rank, (unsigned)s_drill_frames, (unsigned)s_drill_damage);
    return 0;
}

static int on_new_game(void *ctx, void *user) {
    (void)ctx;
    (void)user;
    pe_precinct_ranking_init(&s_ranking);
    pe_npc_despawn_owner("precinct");
    s_npc_handle = -1;
    drill_cancel();
    s_last_rank = 0;
    s_last_score = 0;
    return 0;
}

static int on_save_read(void *ctx, void *user) {
    (void)ctx;
    (void)user;
    (void)ranking_state();   /* a save without the record has the default board */
    s_prev_room = 0;
    pe_npc_despawn_owner("precinct");
    s_npc_handle = -1;
    drill_cancel();
    return 0;
}

/* ---- PeRestoredModule callbacks ---- */

static void precinct_init(const char *mod_id, int *enabled_flag) {
    s_mod_enabled = enabled_flag;
    pe_precinct_ranking_init(&s_ranking);
    if (pe_extension_register(&s_ext_section) < 0)
        pe_mod_log(mod_id, "restored/precinct: ranking section not registered, scores won't be saved");
    pe_hook_add(PE_HOOK_DISC_READ, on_disc_read, NULL, PE_PRIORITY_EARLY, mod_id);
    pe_hook_add(PE_HOOK_FRAME, on_field_frame, NULL, PE_PRIORITY_EARLY, mod_id);
    /* Before Battle frequency and the other roll changers, which would hide the encounter roll. */
    pe_hook_add(PE_HOOK_SCRIPT_RANDOM, on_script_random, NULL, PE_PRIORITY_EARLY, mod_id);
    pe_hook_add(PE_HOOK_BATTLE_UPDATE, on_battle_update, NULL, PE_PRIORITY_NORMAL, mod_id);
    pe_hook_add(PE_HOOK_BATTLE_REWARDS, on_battle_rewards, NULL, PE_PRIORITY_NORMAL, mod_id);
    pe_hook_add(PE_HOOK_NEW_GAME, on_new_game, NULL, PE_PRIORITY_NORMAL, mod_id);
    pe_hook_add(PE_HOOK_SAVE_READ, on_save_read, NULL, PE_PRIORITY_NORMAL, mod_id);

    pe_menu_page("Restored/NYPD Police HQ", "Fine-grained options for the restored NYPD Armory & Garage.", 10);
    pe_menu_register_toggle("Restored/NYPD Police HQ", "Doorway Sparkle",
        "Show a subtle shine cue on the restored Armory doorway.",
        &s_sparkle, NULL);
    pe_menu_register_toggle("Restored/NYPD Police HQ", "Examine Lines",
        "Enable examine text in the restored Armory and Garage.",
        &s_examine, NULL);
    pe_menu_register_toggle("Restored/NYPD Police HQ", "Tactical Training Drill",
        "Examine the Officer Ranking board on Day 3 to arm a scored drill in M110.",
        &s_drill_enabled, NULL);
    pe_menu_register_toggle("Restored/NYPD Police HQ", "Armory Desk NPC (Torres/Wayne)",
        "Place Torres (Days 1-2) and Wayne (Day 3+) at the Armory desk.",
        &s_desk_npc, NULL);
}

static void set_camera_view(int view) {
    int v = view;
    int *args[1] = {&v};
    Script_LoadGeomState(args);
}

static void precinct_scene_start(int room) {
    const uint32_t from_var = g_ScriptVariableBank[SCRIPT_VAR_ROOM];
    s_viewing_board = 0;
    pe_npc_despawn_owner("precinct");
    s_npc_handle = -1;

    if (room == PE_PRECINCT_M054_ARMORY && g_GameState.loaded_scene_assets) {
        if (s_desk_npc && early_rooms_ready()) {
            /* Torres only appears while alive (Days 1-2); after he dies, Wayne takes over. */
            s_npc_handle = pe_npc_spawn(torres_is_alive() ? &k_npc_torres : &k_npc_wayne);
        }
    } else if (room == PE_PRECINCT_M109_ARMORY && g_GameState.loaded_scene_assets) {
        size_t bytes = (size_t)g_RoomSectorTable[PE_PRECINCT_M109_ARMORY - 1].roomSectors * 2048u;
        s_m109_patched = pe_precinct_patch_m109((uint8_t *)g_GameState.loaded_scene_assets, bytes);
        pe_mod_log("pe_qol", "restored/precinct: M109 board-view patch %s",
                   s_m109_patched ? "applied" : "skipped");
        if (s_desk_npc && !torres_is_alive()) {
            s_npc_handle = pe_npc_spawn(&k_npc_wayne);
        }
    }
    /* When returning from the restored Armory to Wayne's Weapons Storage, place Aya back at the sparkle. */
    s_place_at_hatch = 0;
    if ((room == PE_PRECINCT_M052_OFFICE &&
         (s_prev_room == PE_PRECINCT_M054_ARMORY || from_var == PE_VAR_M053)) ||
        (room == PE_PRECINCT_M108_OFFICE &&
         (s_prev_room == PE_PRECINCT_M109_ARMORY || from_var == PE_VAR_M109))) {
        s_place_at_hatch = 2;
    }
    if (s_drill_armed && room != PE_PRECINCT_M109_ARMORY && room != PE_PRECINCT_M110_GARAGE) {
        drill_cancel();
    }
    s_prev_room = room;
}

static void on_hatch_confirm(int confirmed, void *user) {
    const PeRestoredDoor *door = (const PeRestoredDoor *)user;
    if (!confirmed || !door) return;
    pe_restored_transfer(door->to_token, door->from_var_room, "precinct");
}

static void precinct_foreground(int room, void *ordering, int slot) {
    const PeRestoredDoor *door = open_door(room);
    if (door && s_sparkle) pe_restored_door_sparkle(door, ordering, slot);
    if (s_desk_npc && (room == PE_PRECINCT_M054_ARMORY || room == PE_PRECINCT_M109_ARMORY)) {
        pe_npc_draw_all();
    }
}

static void handle_examine(const PeRestoredExamine *ex) {
    char msg[280];
    PePrecinctRanking *r = ranking_state();

    if (ex->flags & PE_PRECINCT_EX_BOARD) {
        char board[180];
        pe_precinct_ranking_format(r, board, sizeof board);
        if (ex->room == PE_PRECINCT_M109_ARMORY && s_drill_enabled) {
            if (!s_drill_armed) {
                s_drill_armed = 1;
                snprintf(msg, sizeof msg,
                         "TTU Officer Ranking. Drill armed, enter the garage.\n%s", board);
            } else {
                snprintf(msg, sizeof msg,
                         "TTU Officer Ranking. Head to the garage for the drill.\n%s", board);
            }
        } else {
            snprintf(msg, sizeof msg, "NYPD Tactical Training Unit:\n%s", board);
        }
        if (pe_restored_text_show(msg)) {
            set_camera_view(1);
            s_viewing_board = 1;
        }
        return;
    }

    if ((ex->flags & PE_PRECINCT_EX_SUPPLY) && !r->supply_claimed) {
        ranking_change()->supply_claimed = 1u;
        snprintf(msg, sizeof msg, "%s Found spare tactical supplies.", ex->text);
        pe_restored_text_show(msg);
        return;
    }

    pe_restored_text_show(ex->text);
}

static void precinct_frame(int room, uint32_t pad_pressed, int aya_x, int aya_y, int aya_z) {
    const PeRestoredDoor *door;
    const PeRestoredExamine *ex;
    (void)aya_y;

    if (s_viewing_board && !pe_restored_text_open()) {
        set_camera_view(0);
        s_viewing_board = 0;
        return;
    }

    door = open_door(room);
    if (s_place_at_hatch > 0 && door && g_PlayerEntity) {
        --s_place_at_hatch;
        if (s_place_at_hatch == 0) {
            g_PlayerEntity->pos_x = (s32)((u32)(s16)door->x << 16);
            g_PlayerEntity->pos_y = (s32)((u32)(s16)door->y << 16);
            g_PlayerEntity->pos_z = (s32)((u32)(s16)door->z << 16);
            pe_mod_log("pe_qol", "restored/precinct: returned Aya to hatch (%d, %d, %d)",
                       door->x, door->y, door->z);
        }
        return;
    }

    if (!(pad_pressed & PE_RESTORED_BTN_CROSS)) return;

    if (door && in_door_zone(door, aya_x, aya_z)) {
        pe_restored_confirm("Go down the hatch?", "Yes", "No", on_hatch_confirm, (void *)door);
        return;
    }

    if (s_desk_npc && (room == PE_PRECINCT_M054_ARMORY || room == PE_PRECINCT_M109_ARMORY)) {
        PeNpcSpec hit;
        if (pe_npc_find_near(aya_x, aya_z, "precinct", &hit) >= 0 && hit.dialogue) {
            if (pe_restored_text_show(hit.dialogue)) return;
        }
    }

    if (s_examine) {
        ex = pe_restored_find_examine(k_pe_precinct_examines, k_pe_precinct_examine_count,
                                      room, aya_x, aya_z);
        if (ex) handle_examine(ex);
    }
}

static void precinct_state(PeStateWriter *w) {
    const PePrecinctRanking *r = ranking_state();
    pe_state_bool(w, "early_rooms", early_rooms_ready());
    pe_state_bool(w, "drill_armed", s_drill_armed);
    pe_state_bool(w, "drill_active", s_drill_active);
    pe_state_int(w, "runs_completed", (long long)r->runs_completed);
    pe_state_int(w, "last_rank", s_last_rank);
    pe_state_int(w, "last_score", (long long)s_last_score);
    pe_state_text(w, "top_officer", r->rows[0].name);
    pe_state_int(w, "top_score", (long long)r->rows[0].score);
    pe_state_text(w, "desk_npc", pe_npc_name(s_npc_handle));
}

const PeRestoredModule g_pe_restored_precinct = {
    .id = "precinct_rooms",
    .label = "Cut NYPD Police HQ Rooms",
    .description = "Restore cut Armory & Garage (M053/M054, M109/M110) via Wayne's Weapons Storage.",
    .default_enabled = 0, /* new rooms in the story: opt in under F1 > PE Enhancements > Restored */
    .init = precinct_init,
    .on_scene_start = precinct_scene_start,
    .on_frame = precinct_frame,
    .on_foreground = precinct_foreground,
    .on_state = precinct_state,
};
