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

static void set_floor_page(int floor) {
    g_TextboxEntries[0].page_id = (u16)(100 + floor);
    g_TextboxEntries[0].numbers[0].count = 0;
}

static void set_floor_number(int floor) {
    g_TextboxEntries[0].page_id = 42;
    g_TextboxEntries[0].numbers[0].digits[0] = (u8)(floor % 10);
    g_TextboxEntries[0].numbers[0].digits[1] = (u8)(floor / 10);
    g_TextboxEntries[0].numbers[0].count = floor >= 10 ? 2 : 1;
}

/* Simulate a Chrysler elevator script polling UP/DOWN every `cadence` frames. */
static int run_elevator_sim(int start_floor, int max_floor, int wraps, int use_number,
                            u32 press_dir, int cadence, int *steps_taken_out) {
    int floor = start_floor;
    int steps = 0;
    if (use_number) set_floor_number(floor); else set_floor_page(floor);
    g_FieldPadPressed = press_dir;
    pe_elevator_on_frame(NULL, NULL);
    g_FieldPadPressed = 0;
    for (int f = 0; f < 60; ++f) {
        pe_elevator_on_frame(NULL, NULL);
        if (f % cadence == 0) {
            if (poll_pad(PE_ELEVATOR_PAD_UP)) {
                ++steps;
                if (floor < max_floor) ++floor;
                else if (wraps) floor = 1;
                if (use_number) set_floor_number(floor); else set_floor_page(floor);
            }
            if (poll_pad(PE_ELEVATOR_PAD_DOWN)) {
                ++steps;
                if (floor > 1) --floor;
                else if (wraps) floor = max_floor;
                if (use_number) set_floor_number(floor); else set_floor_page(floor);
            }
        }
    }
    if (steps_taken_out) *steps_taken_out = steps;
    return floor;
}

int main(void) {
    pe_chrysler_elevator_register("pe_qol");
    assert(s_toggle_ptr == &s_enabled && s_enabled == 1);

    memset(g_TextboxEntries, 0, sizeof g_TextboxEntries);
    g_FieldMoveLock = 1;
    g_TextboxEntries[0].state = 2; /* active elevator floor textbox (non-choice) */

    int steps = 0;
    /* 1. Mid-range Right (+10) & Left (-10), even when polled every 3rd frame. */
    assert(run_elevator_sim(25, 70, 0, 0, PE_ELEVATOR_PAD_RIGHT, 3, &steps) == 35 && steps == 10);
    assert(run_elevator_sim(35, 70, 0, 0, PE_ELEVATOR_PAD_LEFT, 2, &steps) == 25 && steps == 10);

    /* 2. Clamping script at top (65 -> 70) and bottom (4 -> 1): stops immediately on clamp. */
    assert(run_elevator_sim(65, 70, 0, 0, PE_ELEVATOR_PAD_RIGHT, 1, &steps) == 70 && steps == 6);
    assert(run_elevator_sim(4, 70, 0, 0, PE_ELEVATOR_PAD_LEFT, 1, &steps) == 1 && steps == 4);

    /* 3. Wrapping script: never wraps past 70F or 1F (mid-burst, step 10, step 1, and bottom). */
    assert(run_elevator_sim(65, 70, 1, 0, PE_ELEVATOR_PAD_RIGHT, 1, &steps) == 70);
    assert(run_elevator_sim(61, 70, 1, 0, PE_ELEVATOR_PAD_RIGHT, 1, &steps) == 70);
    assert(run_elevator_sim(70, 70, 1, 0, PE_ELEVATOR_PAD_RIGHT, 1, &steps) == 70);
    assert(run_elevator_sim(5, 70, 1, 0, PE_ELEVATOR_PAD_LEFT, 1, &steps) == 1);
    assert(run_elevator_sim(1, 70, 1, 0, PE_ELEVATOR_PAD_LEFT, 1, &steps) == 1);

    /* 4. Numeric textbox display (numbers[0]) works identically. */
    assert(run_elevator_sim(12, 70, 1, 1, PE_ELEVATOR_PAD_RIGHT, 1, &steps) == 22 && steps == 10);
    assert(run_elevator_sim(66, 70, 1, 1, PE_ELEVATOR_PAD_RIGHT, 1, &steps) == 70);

    /* 5. Pressing Confirm mid-burst immediately cancels remaining steps. */
    set_floor_page(20);
    g_FieldPadPressed = PE_ELEVATOR_PAD_RIGHT;
    pe_elevator_on_frame(NULL, NULL);
    g_FieldPadPressed = 0;
    assert(poll_pad(PE_ELEVATOR_PAD_UP) == 1 && s_pending_steps == 9);
    g_FieldPadPressed = PE_ELEVATOR_PAD_CONFIRM;
    pe_elevator_on_frame(NULL, NULL);
    g_FieldPadPressed = 0;
    assert(s_pending_steps == 0 && poll_pad(PE_ELEVATOR_PAD_UP) == 0);

    /* 6. Plain dialogue where script never polls Up/Down auto-expires after PE_ELEVATOR_IDLE_LIMIT frames. */
    g_FieldPadPressed = PE_ELEVATOR_PAD_RIGHT;
    pe_elevator_on_frame(NULL, NULL);
    g_FieldPadPressed = 0;
    for (int f = 0; f <= PE_ELEVATOR_IDLE_LIMIT + 1; ++f) pe_elevator_on_frame(NULL, NULL);
    assert(s_pending_steps == 0);

    /* 7. Ignored when walking freely, on Yes/No choice boxes, outside Chrysler elevator rooms,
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

    puts("Passed Chrysler elevator +/-10 tests: mid-range jumps, clamping & wrap-around boundary protection (page_id & numbers[0]), cancel, timeout, and context guards.");
    return 0;
}
