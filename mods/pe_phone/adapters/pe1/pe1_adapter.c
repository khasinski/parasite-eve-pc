/* Parasite Eve 1 game adapter for Phone Calls v2.
 * Wires PE1's field state, save-phone spotter, dialogue box, SFX, pose, text codec, progress
 * trackers, and game-state conditions into the game-agnostic pe_phone core. */
#include <stdio.h>
#include <string.h>

#include "pe_game.h"
#include "pe_mod_host.h"
#include "pe1/game_state.h"
#include "pe1/scene_dispatch.h"
#include "pe1/script_queue.h"
#include "pe1_adapter.h"

#define PE_STORY_VAR 74

static int pe1_game_loaded(void) { return pe_game_loaded(); }
static int pe1_scene_token(void) { return g_SceneDispatchToken; }
static int pe1_player_ready(void) { return pe_player() != NULL; }
static int pe1_settled(void) {
    return pe_free_field() && !pe1_box_any() && !(g_GameState.flags & 0x9000);
}
static int pe1_ready_while_held(void) {
    return !(g_GameState.flags & 0x9000) && !pe1_box_any() && pe_player() != NULL;
}

void pe1_spot_here(PePhoneSpot *out) {
    memset(out, 0, sizeof *out);
    out->room = pe_room_number();
    out->story = g_ScriptVariableBank[PE_STORY_VAR];
    out->day = pe_phone_story_day(out->story);
    snprintf(out->game, sizeof out->game, "pe1");
    if (out->room >= 0) snprintf(out->room_name, sizeof out->room_name, "%d", out->room);
}

static void pe1_sound(int cue, const PePhoneSpot *spot, int on_phone) { pe1_sound_play(cue, spot->room, on_phone); }
static void pe1_pose(const PePhoneSpot *spot) { (void)pe1_hold_pose(spot->room); }

static void pe1_init(const char *mod_id) {
    pe1_spot_register(mod_id);
    pe1_hold_register(mod_id);
}

static const PePhoneGame k_pe1 = {
    "pe1",
    pe1_init,
    pe1_game_loaded,
    pe1_scene_token,
    pe1_player_ready,
    pe1_settled,
    pe1_ready_while_held,
    pe1_spot_here,
    pe1_spot_tick,
    pe1_spot_ready,
    pe1_spot_clear,
    pe1_spot_quiet,
    pe1_spot_inject,
    pe1_spot_status,
    pe1_font_ready,
    pe1_font_advance,
    pe1_encode_active,
    pe1_box_show,
    pe1_box_show_question,
    pe1_box_question_open,
    pe1_box_open,
    pe1_box_choice,
    pe1_box_close,
    pe1_box_forget,
    pe1_lock,
    pe1_unlock,
    pe1_pad_take,
    pe1_pad_pressed,
    pe1_pad_give,
    pe1_sound,
    pe1_sound_tick,
    pe1_sound_stop,
    pe1_hold_active,
    pe1_hold_release,
    pe1_pose,
    pe1_hold_tick,
    pe1_hold_forget,
    pe1_builtin_condition,
};

void pe_phone_game_register_builtin(void) {
    pe1_text_register();
    pe_phone_progress_register("pe1.story", 0, 0xFFFFu, PE_PROGRESS_STORY);
    pe_phone_progress_register("pe1.day", 1, 6, PE_PROGRESS_DAY);
    pe_phone_game_register(&k_pe1);
}
