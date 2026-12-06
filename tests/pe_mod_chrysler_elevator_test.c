#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "pe_game.h"
#include "pe_mod_host.h"
#include "pe_mod_menu.h"
#include "pe1/game_state.h"
#include "pe1/textbox.h"

/* Stubs for game/host state referenced by pe_chrysler_elevator.c. */
int g_FieldMoveLock;
u32 g_FieldPadPressed;
TextboxEntry g_TextboxEntries[4];

static int s_loaded = 1;
static int s_in_battle;
static int s_room = 293;
static int *s_toggle_ptr;

int pe_game_loaded(void) { return s_loaded; }
int pe_in_battle(void) { return s_in_battle; }
int pe_room_number(void) { return s_room; }
int pe_hook_add(int id, PeHookFn fn, void *user, int prio, const char *mod) {
    (void)id; (void)fn; (void)user; (void)prio; (void)mod;
    return 0;
}
int pe_menu_register_toggle(const char *sub, const char *label, const char *desc,
                            int *value, PeMenuPerFrame tick) {
    (void)sub; (void)label; (void)desc; (void)tick;
    s_toggle_ptr = value;
    return 0;
}

#include "../mods/pe_qol/pe_chrysler_elevator.c"

static int poll_pad(u32 mask) {
    PeHookScriptPad pad = { .mode = 1, .mask = mask, .state = g_FieldPadPressed };
    if (pe_elevator_on_script_pad(&pad, NULL)) {
        return (pad.state & mask) == mask;
    }
    return (g_FieldPadPressed & mask) == mask;
}

int main(void) {
    pe_chrysler_elevator_register("pe_qol");
    assert(s_toggle_ptr == &s_enabled && s_enabled == 1);

    memset(g_TextboxEntries, 0, sizeof g_TextboxEntries);
    g_FieldMoveLock = 1;
    g_TextboxEntries[0].state = 2; /* active elevator floor textbox (non-choice) */

    /* 1. Pressing Right in M293 delivers exactly 10 PAD_UP steps even when polled every 3rd frame. */
    g_FieldPadPressed = PE_ELEVATOR_PAD_RIGHT;
    pe_elevator_on_frame(NULL, NULL);
    g_FieldPadPressed = 0;
    int up_steps = 0;
    for (int f = 0; f < 40; ++f) {
        pe_elevator_on_frame(NULL, NULL);
        if (f % 3 == 0) {
            assert(!poll_pad(PE_ELEVATOR_PAD_DOWN));
            up_steps += poll_pad(PE_ELEVATOR_PAD_UP);
        }
    }
    assert(up_steps == 10 && s_pending_steps == 0);

    /* 2. Pressing Left delivers exactly 10 PAD_DOWN steps. */
    g_FieldPadPressed = PE_ELEVATOR_PAD_LEFT;
    pe_elevator_on_frame(NULL, NULL);
    g_FieldPadPressed = 0;
    int down_steps = 0;
    for (int f = 0; f < 15; ++f) {
        pe_elevator_on_frame(NULL, NULL);
        down_steps += poll_pad(PE_ELEVATOR_PAD_DOWN);
    }
    assert(down_steps == 10 && s_pending_steps == 0);

    /* 3. Pressing Confirm mid-burst immediately cancels remaining steps. */
    g_FieldPadPressed = PE_ELEVATOR_PAD_RIGHT;
    pe_elevator_on_frame(NULL, NULL);
    g_FieldPadPressed = 0;
    assert(poll_pad(PE_ELEVATOR_PAD_UP) == 1 && s_pending_steps == 9);
    g_FieldPadPressed = PE_ELEVATOR_PAD_CONFIRM;
    pe_elevator_on_frame(NULL, NULL);
    g_FieldPadPressed = 0;
    assert(s_pending_steps == 0 && poll_pad(PE_ELEVATOR_PAD_UP) == 0);

    /* 4. Plain dialogue where script never polls Up/Down auto-expires after PE_ELEVATOR_IDLE_LIMIT frames. */
    g_FieldPadPressed = PE_ELEVATOR_PAD_RIGHT;
    pe_elevator_on_frame(NULL, NULL);
    g_FieldPadPressed = 0;
    for (int f = 0; f <= PE_ELEVATOR_IDLE_LIMIT + 1; ++f) pe_elevator_on_frame(NULL, NULL);
    assert(s_pending_steps == 0);

    /* 5. Ignored when walking freely, on Yes/No choice boxes, outside Chrysler elevator rooms,
     *    in battle, or when toggle is OFF. */
    g_FieldMoveLock = 0;
    g_FieldPadPressed = PE_ELEVATOR_PAD_RIGHT;
    pe_elevator_on_frame(NULL, NULL);
    assert(s_pending_steps == 0);
    g_FieldMoveLock = 1;

    g_TextboxEntries[0].control.flags = PE_TEXTBOX_FLAG_CHOICE;
    pe_elevator_on_frame(NULL, NULL);
    assert(s_pending_steps == 0);
    g_TextboxEntries[0].control.flags = 0;

    s_room = 10; /* non-Chrysler room */
    pe_elevator_on_frame(NULL, NULL);
    assert(s_pending_steps == 0);
    s_room = 290; /* 1F Chrysler elevator */
    pe_elevator_on_frame(NULL, NULL);
    assert(s_pending_steps == 10);

    pe_elevator_on_scene_start(NULL, NULL);
    assert(s_pending_steps == 0);

    s_enabled = 0;
    pe_elevator_on_frame(NULL, NULL);
    assert(s_pending_steps == 0);

    puts("Passed Chrysler elevator +/-10 tests: exact 10-step bursts, cadence independence, cancel, timeout, room/textbox/choice/battle/toggle guards.");
    return 0;
}
