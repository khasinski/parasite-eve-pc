/* Chrysler Building elevator +/-10 floors (issue #366): with the floor display open in the car
 * (M293), Right / Left moves ten floors where Up / Down moves one.
 *
 * The car's script loops on two held-button polls, Up then Down. A poll that answers yes moves the
 * page and the floor by one and redraws the box. On a new Left / Right press this moves both to one
 * floor short of the target and answers the matching poll, so the script itself takes the last
 * step. The target stays within 1F and the floor the carried elevator keys reach.
 *
 * The script's state, from its bytecode on the USA disc:
 *   actor var 6    the box's page: floor + 10
 *   script var 6   the floor shown (var 4 is the floor the car is on)
 *   flags 26..32   how many of each elevator key Aya has: 10F, 20F ... 70F */
#include "pe_game.h"
#include "pe_mod_host.h"
#include "pe_mod_menu.h"
#include "pe_pages.h"
#include "pe1/field_actor.h"
#include "pe1/game_state.h"
#include "pe1/player_entity.h"
#include "pe1/script_node.h"
#include "pe1/script_queue.h"

enum {
    PE_ELEVATOR_ROOM = 293,
    PE_ELEVATOR_JUMP = 10,
    PE_ELEVATOR_UP = 0x08, PE_ELEVATOR_RIGHT = 0x10, PE_ELEVATOR_DOWN = 0x20, PE_ELEVATOR_LEFT = 0x40,
    PE_ELEVATOR_PAGE = 6, PE_ELEVATOR_PAGE_BASE = 10,
    PE_ELEVATOR_FLOOR = 6,
    PE_ELEVATOR_KEYS = 26, PE_ELEVATOR_KEY_COUNT = 7,
    PE_ELEVATOR_LATCH = 8,   /* frames a press waits: the script sleeps 3 to 6 between polls */
};

static int s_enabled = 1;
static unsigned s_press;     /* the Left / Right press no poll has taken yet */
static int s_press_frames;

/* The highest floor the keys reach, as the script works it out; 0 without a key. */
static int pe_elevator_top(void) {
    int k;
    for (k = PE_ELEVATOR_KEY_COUNT; k > 0; --k)
        if (g_ScriptNodeActiveFlags[PE_ELEVATOR_KEYS + k - 1]) return k * 10;
    return 0;
}

static int pe_elevator_on_frame(void *ctx, void *user) {
    const unsigned pressed = g_FieldPadPressed & (PE_ELEVATOR_RIGHT | PE_ELEVATOR_LEFT);
    (void)ctx;
    (void)user;
    if (pressed) {
        s_press = pressed;
        s_press_frames = PE_ELEVATOR_LATCH;
    } else if (s_press && --s_press_frames <= 0) {
        s_press = 0;
    }
    return 0;
}

static int pe_elevator_on_script_pad(void *ctx, void *user) {
    PeHookScriptPad *pad = (PeHookScriptPad *)ctx;
    const int up = pad->mask == PE_ELEVATOR_UP;
    const unsigned wanted = up ? PE_ELEVATOR_RIGHT : PE_ELEVATOR_LEFT;
    int floor, target, top;
    (void)user;
    if (pad->mode != 0 || (!up && pad->mask != PE_ELEVATOR_DOWN)) return 0;
    if (!s_enabled || s_press != wanted || !g_CurrentEntity || pe_room_number() != PE_ELEVATOR_ROOM) return 0;
    floor = (int)g_ScriptVariableBank[PE_ELEVATOR_FLOOR];
    if (floor < 1 || floor > PE_ELEVATOR_KEY_COUNT * 10 ||
        (int)g_CurrentEntity->pad_0AC[PE_ELEVATOR_PAGE] != floor + PE_ELEVATOR_PAGE_BASE)
        return 0;                                      /* not the floor display's loop */
    s_press = 0;
    top = pe_elevator_top();
    target = up ? floor + PE_ELEVATOR_JUMP : floor - PE_ELEVATOR_JUMP;
    if (up && target > top) target = top;
    if (target < 1) target = 1;
    if (up ? target <= floor : target >= floor) return 0;   /* already at that end */
    floor = up ? target - 1 : target + 1;
    g_ScriptVariableBank[PE_ELEVATOR_FLOOR] = (u32)floor;
    g_CurrentEntity->pad_0AC[PE_ELEVATOR_PAGE] = (unsigned)(floor + PE_ELEVATOR_PAGE_BASE);
    pad->state |= pad->mask;
    return 1;
}

void pe_chrysler_elevator_register(const char *mod_id) {
    pe_menu_register_toggle(PE_PAGE_MOVEMENT, "Chrysler elevator +/-10",
        "Press Left or Right on the Chrysler Building elevator to jump 10 floors.",
        &s_enabled, NULL);
    pe_hook_add(PE_HOOK_FRAME, pe_elevator_on_frame, NULL, PE_PRIORITY_NORMAL, mod_id);
    pe_hook_add(PE_HOOK_SCRIPT_PAD, pe_elevator_on_script_pad, NULL, PE_PRIORITY_NORMAL, mod_id);
}
