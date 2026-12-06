/* pe_precinct: Restores the cut NYPD Police HQ rooms (Issue #241: M053/M054 on Days 1-2,
 * M109/M110 on Day 3) via Wayne's Weapons Storage (M052/M108), with:
 *   - Part A: 15-bit RGB5551 visual NYPD steel door overlay (POLY_FT4, bucket 4094),
 *             doorway sparkle, Action-button transfer, and byte-verified M053 exit patch.
 *   - Part B: Examine lines in the restored Armory and Garage (native PE1 textbox).
 *   - Part C: Tactical Training Unit (Officer Ranking Board + Day 3 M110 live-fire drill
 *             persisted in .pe-ext).
 *
 * Opt-in via PE_EXTRA_MODS. Safe no-op when disabled or on PE_JAPAN discs. */
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "pe_game.h"
#include "pe_hooks.h"
#include "pe_mod_host.h"
#include "pe_mod_menu.h"
#include "pe_mod_state.h"
#include "pe_precinct_door.h"
#include "pe_precinct_drill.h"
#include "pe_precinct_rooms.h"
#include "pe_precinct_text.h"
#include "pe1/fixed_point.h"
#include "pe1/game_state.h"
#include "pe1/game_timers.h"
#include "pe1/pad_state.h"
#include "pe1/player_entity.h"
#include "pe1/scene_dispatch.h"
#include "pe1/scene_room.h"
#include "pe1/script_queue.h"
#include "pe1/textbox.h"

#define MOD_ID "pe_precinct"
#define PAGE_NAME "Precinct"
#define BTN_CROSS 0x0040u

static int s_enabled = 1;
static int s_visual_door = 1;
static int s_sparkle = 1;
static int s_examine = 1;
static int s_drill_enabled = 1;
static int s_m053_patched;
static int s_door_cooldown;

static int in_door_zone(const PePrecinctDoor *d, const FieldActor *aya) {
    int64_t dx, dz;
    if (!d || !aya) return 0;
    dx = Pe1Fixed_Integer(&aya->pos_x) - d->x;
    dz = Pe1Fixed_Integer(&aya->pos_z) - d->z;
    return dx * dx + dz * dz <= (int64_t)d->radius * (int64_t)d->radius;
}

static int on_scene_start(void *ctx, void *user) {
    int room;
    (void)ctx;
    (void)user;
    pe_precinct_text_close();
    s_door_cooldown = 12;
    if (!s_enabled || PE_JAPAN || !pe_game_loaded()) return 0;

    room = pe_room_number();
    /* Part A: patch M053's 6 copy-pasted Day 3 values atomically on US discs. */
    if (room == PE_PRECINCT_M053_ARMORY && g_GameState.loaded_scene_assets) {
        size_t bytes = (size_t)g_RoomSectorTable[PE_PRECINCT_M053_ARMORY - 1].roomSectors * 2048u;
        s_m053_patched = pe_precinct_patch_m053((uint8_t *)g_GameState.loaded_scene_assets, bytes);
        pe_mod_log(MOD_ID, "M053 Day 1-2 exit patch: %s", s_m053_patched ? "applied" : "skipped (bytes differed)");
    }

    /* Part A: upload 15-bit visual NYPD armory door texture to spare VRAM in M052/M108. */
    if (s_visual_door && (room == PE_PRECINCT_M052_OFFICE || room == PE_PRECINCT_M108_OFFICE)) {
        pe_precinct_door_upload(room == PE_PRECINCT_M108_OFFICE);
    }

    /* Cancel armed drill if the player leaves the Day 3 Armory/Garage wing. */
    if (pe_precinct_drill_is_armed() &&
        room != PE_PRECINCT_M109_ARMORY && room != PE_PRECINCT_M110_GARAGE) {
        pe_precinct_drill_cancel();
    }
    return 0;
}

static int on_field_foreground(void *ctx, void *user) {
    const PeHookFieldForeground *frame = (const PeHookFieldForeground *)ctx;
    const PePrecinctDoor *door;
    int room;
    (void)user;
    if (!s_enabled || PE_JAPAN || !frame || !frame->ordering || !pe_game_loaded() ||
        pe_in_battle() || g_SceneDispatchCur != g_SceneDispatchToken)
        return 0;
    room = pe_room_number();
    door = pe_precinct_door_for_room(room);
    if (!door) return 0;
    pe_precinct_door_draw(door, frame->ordering, frame->slot,
                          s_visual_door, s_sparkle, room == PE_PRECINCT_M108_OFFICE);
    return 0;
}

static void trigger_room_transfer(uint32_t token, uint32_t from_var_room) {
    int tok = (int)token;
    int *args[1] = {&tok};
    g_ScriptVariableBank[SCRIPT_VAR_ROOM] = from_var_room;
    Script_EncodeBarcode(args);
    s_door_cooldown = 20;
    pe_mod_log(MOD_ID, "transfer: token=%08X V0x1=0x%X", (unsigned)token, (unsigned)from_var_room);
}

static void handle_examine(const PePrecinctExamine *ex) {
    char msg[280];
    PePrecinctRanking *r = pe_precinct_ranking_state();

    if (ex->is_board) {
        char board[180];
        pe_precinct_ranking_format(r, board, sizeof board);
        if (ex->room == PE_PRECINCT_M109_ARMORY && s_drill_enabled) {
            if (!pe_precinct_drill_is_armed()) {
                pe_precinct_drill_arm();
                snprintf(msg, sizeof msg,
                         "TTU Officer Ranking (Drill Armed - Enter Garage):\n%s", board);
            } else {
                snprintf(msg, sizeof msg,
                         "TTU Officer Ranking (Head to Garage for live drill):\n%s", board);
            }
        } else {
            snprintf(msg, sizeof msg, "NYPD Tactical Training Unit:\n%s", board);
        }
        pe_precinct_text_show(msg);
        return;
    }

    if (ex->is_supply && !r->supply_claimed) {
        r->supply_claimed = 1u;
        snprintf(msg, sizeof msg, "%s Found spare tactical supplies.", ex->text);
        pe_precinct_text_show(msg);
        return;
    }

    pe_precinct_text_show(ex->text);
}

static int on_frame(void *ctx, void *user) {
    const FieldActor *aya = g_PlayerEntity;
    const PePrecinctDoor *door;
    const PePrecinctExamine *ex;
    int room;
    u32 pressed;
    (void)ctx;
    (void)user;

    if (!s_enabled || PE_JAPAN || !pe_game_loaded()) {
        pe_precinct_text_close();
        return 0;
    }

    pressed = g_FieldPadPressed;
    if (pe_precinct_text_tick(pressed)) return 0;

    if (s_door_cooldown > 0) {
        --s_door_cooldown;
        return 0;
    }

    if (!aya || !pe_free_field() || pe_in_battle() || g_TextboxDrawnThisFrame ||
        g_SceneDispatchCur != g_SceneDispatchToken)
        return 0;

    if (!(pressed & BTN_CROSS)) return 0;

    room = pe_room_number();
    door = pe_precinct_door_for_room(room);
    if (door && in_door_zone(door, aya)) {
        trigger_room_transfer(door->to_token, door->from_var_room);
        return 0;
    }

    if (s_examine) {
        ex = pe_precinct_find_examine(room,
                                      (int)Pe1Fixed_Integer(&aya->pos_x),
                                      (int)Pe1Fixed_Integer(&aya->pos_z));
        if (ex) handle_examine(ex);
    }
    return 0;
}

static void on_mod_state(PeStateWriter *w, void *user) {
    const PePrecinctRanking *r = pe_precinct_ranking_state();
    (void)user;
    pe_state_bool(w, "enabled", s_enabled);
    pe_state_bool(w, "visual_door", s_visual_door);
    pe_state_bool(w, "m053_patched", s_m053_patched);
    pe_state_bool(w, "drill_armed", pe_precinct_drill_is_armed());
    pe_state_bool(w, "drill_active", pe_precinct_drill_is_active());
    pe_state_int(w, "runs_completed", (int)r->runs_completed);
    pe_state_int(w, "last_rank", pe_precinct_drill_last_rank());
    pe_state_int(w, "last_score", (int)pe_precinct_drill_last_score());
    pe_state_text(w, "top_officer", r->rows[0].name);
    pe_state_int(w, "top_score", (int)r->rows[0].score);
}

static int precinct_init(void) {
    pe_precinct_drill_register(MOD_ID);
    pe_hook_add(PE_HOOK_SCENE_START, on_scene_start, NULL, PE_PRIORITY_NORMAL, MOD_ID);
    pe_hook_add(PE_HOOK_FIELD_FOREGROUND, on_field_foreground, NULL, PE_PRIORITY_NORMAL, MOD_ID);
    pe_hook_add(PE_HOOK_FRAME, on_frame, NULL, PE_PRIORITY_LATE, MOD_ID);
    pe_mod_state_provider(MOD_ID, on_mod_state, NULL);

    pe_menu_begin(PAGE_NAME);
    pe_menu_page(PAGE_NAME, "Restored cut NYPD Police HQ rooms (M053/M054/M109/M110).", 58);
    pe_menu_register_toggle(PAGE_NAME, "Restore Cut NYPD Rooms",
        "Enable the doorway in Wayne's Weapons Storage into the cut Armory & Garage.",
        &s_enabled, NULL);
    pe_menu_register_toggle(PAGE_NAME, "Visual Armory Door",
        "Draw the NYPD steel armory door on the left wall of Wayne's Weapons Storage.",
        &s_visual_door, NULL);
    pe_menu_register_toggle(PAGE_NAME, "Doorway Sparkle",
        "Show a subtle shine cue on the restored Armory doorway.",
        &s_sparkle, NULL);
    pe_menu_register_toggle(PAGE_NAME, "Examine Lines",
        "Enable flavor examine text in the restored Armory and Garage.",
        &s_examine, NULL);
    pe_menu_register_toggle(PAGE_NAME, "Tactical Training Drill",
        "Examine the Officer Ranking board on Day 3 to arm a scored live-fire drill in M110.",
        &s_drill_enabled, NULL);
    pe_menu_begin(0);
    return 0;
}

const PeMod pe_mod_pe_precinct = {MOD_ID, "Precinct Rooms", "0.1", NULL, precinct_init, NULL};
