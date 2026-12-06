/* Chrysler Building elevator +/-10 floor jump (Issue #366):
 * Pressing Right or Left while the Chrysler elevator floor prompt is open feeds 10 native
 * Up or Down steps to Script_DispatchCmd as the room script polls them, preserving the script's
 * own unlocked-floor clamping on both USA and Japan releases without patching script bytecode. */
#include "pe_game.h"
#include "pe_mod_host.h"
#include "pe_mod_menu.h"
#include "pe_pages.h"
#include "pe1/game_state.h"
#include "pe1/textbox.h"

enum {
    PE_ELEVATOR_JUMP_STEP = 10,
    PE_ELEVATOR_IDLE_LIMIT = 15,
    PE_ELEVATOR_PAD_UP = 0x08u,
    PE_ELEVATOR_PAD_RIGHT = 0x10u,
    PE_ELEVATOR_PAD_DOWN = 0x20u,
    PE_ELEVATOR_PAD_LEFT = 0x40u,
    PE_ELEVATOR_PAD_CONFIRM = 0x100u,
    PE_ELEVATOR_PAD_CANCEL = 0x400u,
    PE_TEXTBOX_FLAG_CHOICE = 0x200000u,
};

static int s_enabled = 1;
static int s_pending_steps;
static u32 s_pending_mask;
static int s_idle_frames;

static void pe_elevator_clear(void) {
    s_pending_steps = 0;
    s_pending_mask = 0;
    s_idle_frames = 0;
}

static int pe_is_chrysler_elevator_room(int room) {
    /* 1F lobby/elevator (M289/M290) and all floors' elevator landing/car (M292/M293). */
    return room == 289 || room == 290 || room == 292 || room == 293;
}

static int pe_elevator_textbox_active(void) {
    int i;
    for (i = 0; i < 4; ++i) {
        if (g_TextboxEntries[i].state != 0 &&
            !(g_TextboxEntries[i].control.flags & PE_TEXTBOX_FLAG_CHOICE))
            return 1;
    }
    return 0;
}

static int pe_elevator_context(void) {
    if (!s_enabled || !pe_game_loaded() || pe_in_battle()) return 0;
    if (!g_FieldMoveLock) return 0; /* Aya is walking freely, not in the elevator prompt */
    if (!pe_is_chrysler_elevator_room(pe_room_number())) return 0;
    return pe_elevator_textbox_active();
}

static int pe_elevator_on_scene_start(void *ctx, void *user) {
    (void)ctx;
    (void)user;
    pe_elevator_clear();
    return 0;
}

static int pe_elevator_on_frame(void *ctx, void *user) {
    const u32 pressed = g_FieldPadPressed;
    (void)ctx;
    (void)user;
    if (!pe_elevator_context()) {
        pe_elevator_clear();
        return 0;
    }
    if (pressed & (PE_ELEVATOR_PAD_UP | PE_ELEVATOR_PAD_DOWN |
                   PE_ELEVATOR_PAD_CONFIRM | PE_ELEVATOR_PAD_CANCEL)) {
        pe_elevator_clear();
        return 0;
    }
    if (pressed & PE_ELEVATOR_PAD_RIGHT) {
        s_pending_mask = PE_ELEVATOR_PAD_UP;
        s_pending_steps = PE_ELEVATOR_JUMP_STEP;
        s_idle_frames = 0;
    } else if (pressed & PE_ELEVATOR_PAD_LEFT) {
        s_pending_mask = PE_ELEVATOR_PAD_DOWN;
        s_pending_steps = PE_ELEVATOR_JUMP_STEP;
        s_idle_frames = 0;
    } else if (s_pending_steps > 0) {
        if (++s_idle_frames > PE_ELEVATOR_IDLE_LIMIT) pe_elevator_clear();
    }
    return 0;
}

static int pe_elevator_on_script_pad(void *ctx, void *user) {
    PeHookScriptPad *pad = (PeHookScriptPad *)ctx;
    (void)user;
    if (s_pending_steps <= 0 || !pad || pad->mode != 1 || pad->mask != s_pending_mask)
        return 0;
    if (!pe_elevator_context()) {
        pe_elevator_clear();
        return 0;
    }
    pad->state |= s_pending_mask;
    --s_pending_steps;
    s_idle_frames = 0;
    if (s_pending_steps <= 0) pe_elevator_clear();
    return 1;
}

void pe_chrysler_elevator_register(const char *mod_id) {
    pe_menu_register_toggle(PE_PAGE_MOVEMENT, "Chrysler elevator +/-10",
        "Press Left or Right on the Chrysler Building elevator to jump 10 floors.",
        &s_enabled, NULL);
    pe_hook_add(PE_HOOK_SCENE_START, pe_elevator_on_scene_start, NULL, PE_PRIORITY_NORMAL, mod_id);
    pe_hook_add(PE_HOOK_FRAME, pe_elevator_on_frame, NULL, PE_PRIORITY_NORMAL, mod_id);
    pe_hook_add(PE_HOOK_SCRIPT_PAD, pe_elevator_on_script_pad, NULL, PE_PRIORITY_NORMAL, mod_id);
}
