#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "pe_game.h"
#include "pe_mod_host.h"
#include "pe_mod_menu.h"
#include "pe1/field_actor.h"
#include "pe1/game_state.h"
#include "pe1/player_entity.h"
#include "pe1/script_node.h"
#include "pe1/script_queue.h"

u32 g_FieldPadPressed;
FieldActor *g_CurrentEntity;
u32 g_ScriptVariableBank[512];
int g_ScriptNodeActiveFlags[64];

static FieldActor s_actor;
static int s_room = 293;
static int *s_toggle;
static PeHookFn s_frame_hook, s_pad_hook;

int pe_room_number(void) { return s_room; }
int pe_hook_add(int id, PeHookFn fn, void *user, int prio, const char *mod) {
    (void)user; (void)prio; (void)mod;
    if (id == PE_HOOK_FRAME) s_frame_hook = fn;
    if (id == PE_HOOK_SCRIPT_PAD) s_pad_hook = fn;
    return 0;
}
int pe_menu_register_toggle(const char *sub, const char *label, const char *desc, int *value, PeMenuPerFrame tick) {
    (void)sub; (void)label; (void)desc; (void)tick;
    s_toggle = value;
    return 0;
}
void pe_chrysler_elevator_register(const char *mod_id);

enum { UP = 0x08, RIGHT = 0x10, DOWN = 0x20, LEFT = 0x40 };
#define PAGE  g_CurrentEntity->pad_0AC[6]
#define LIMIT g_CurrentEntity->pad_0AC[9]
#define FLOOR g_ScriptVariableBank[6]

static u32 s_held;
static int s_sleep, s_steps;

/* Script_DispatchCmd's held (mode 0) or pressed (mode 1) poll. */
static int poll(int mode, u32 mask) {
    PeHookScriptPad pad = {mode, mask, mode ? g_FieldPadPressed : s_held};
    s_pad_hook(&pad, NULL);
    return (pad.state & mask) == mask;
}

/* One frame of M293's floor loop, transcribed from the USA disc's script (0x1214-0x1670 in the
 * room's data): Up sleeps 3 frames and steps unless the page is the best key's; Down sleeps 5 and
 * steps unless the page is 11 (1F). s_sleep > 0 is Entity_SetCurrentNodeActive. */
static void script_frame(void) {
    static int at;               /* 0 loop top, 1 after Up's sleep, 2 after Down's */
    int k;
    if (s_sleep > 0 && --s_sleep > 0) return;
    if (at == 0) {
        if (poll(0, UP)) {
            for (k = 6; k >= 0; --k)
                if (g_ScriptNodeActiveFlags[26 + k]) { LIMIT = 20 + 10 * k; break; }
            if (PAGE != LIMIT) { at = 1; s_sleep = 3; return; }
        }
    } else if (at == 1) { ++PAGE; ++FLOOR; ++s_steps; }
    if (at != 2) {
        if (poll(0, DOWN) && PAGE != 11) { at = 2; s_sleep = 5; return; }
    } else { --PAGE; --FLOOR; ++s_steps; }
    at = 0;
    s_sleep = 1;
}

static void run(u32 buttons, int frames) {
    while (frames-- > 0) {
        g_FieldPadPressed = buttons & ~s_held;
        s_held = buttons;
        s_frame_hook(NULL, NULL);
        script_frame();
        assert(PAGE == FLOOR + 10);
    }
}

static void at_floor(int floor, int keys) {
    int k;
    run(0, 20);
    for (k = 0; k < 7; ++k) g_ScriptNodeActiveFlags[26 + k] = k < keys;
    FLOOR = (u32)floor; PAGE = (u32)floor + 10; s_steps = 0;
}

static int tap(int floor, int keys, u32 button) {
    at_floor(floor, keys);
    run(button, 4);
    run(0, 30);
    return (int)FLOOR;
}

int main(void) {
    int offset;
    g_CurrentEntity = &s_actor;
    FLOOR = 1; PAGE = 11;
    pe_chrysler_elevator_register("pe_qol");
    assert(s_toggle && *s_toggle == 1 && s_frame_hook && s_pad_hook);

    /* One press, ten floors, by one step of the script's own. */
    assert(tap(25, 7, RIGHT) == 35 && s_steps == 1);
    assert(tap(35, 7, LEFT) == 25 && s_steps == 1);
    /* Holding doesn't repeat; a second press does. */
    at_floor(5, 7); run(RIGHT, 200); assert(FLOOR == 15);
    at_floor(45, 7); run(LEFT, 200); assert(FLOOR == 35);
    at_floor(5, 7); run(RIGHT, 4); run(0, 4); run(RIGHT, 4); run(0, 30); assert(FLOOR == 25);
    /* A one-frame press is kept whichever frame of the loop's sleep it lands on. */
    for (offset = 0; offset < 8; ++offset) {
        at_floor(30, 7);
        run(DOWN, 1 + offset); run(0, 1);
        { const u32 before = FLOOR; run(LEFT, 1); run(0, 30); assert(before - FLOOR >= 10 && before - FLOOR <= 11); }
    }

    /* Stops at 1F and at the best key's floor. */
    assert(tap(65, 7, RIGHT) == 70 && tap(70, 7, RIGHT) == 70 && !s_steps);
    assert(tap(69, 7, RIGHT) == 70 && tap(60, 7, RIGHT) == 70);
    assert(tap(4, 7, LEFT) == 1 && tap(2, 7, LEFT) == 1 && tap(11, 7, LEFT) == 1 && tap(12, 7, LEFT) == 2);
    assert(tap(1, 7, LEFT) == 1 && !s_steps);
    assert(tap(5, 1, RIGHT) == 10 && tap(15, 2, RIGHT) == 20 && tap(1, 3, RIGHT) == 11);
    /* No key, or above the key's floor (the stairs): no jump up; down still works. */
    assert(tap(3, 0, RIGHT) == 3 && tap(15, 1, RIGHT) == 15 && tap(15, 1, LEFT) == 5);

    /* Up and Down keep the script's own step. */
    at_floor(20, 7); run(UP, 1); run(0, 20); assert(FLOOR == 21);
    at_floor(20, 7); run(DOWN, 1); run(0, 20); assert(FLOOR == 19);

    /* A press made before the display opened is forgotten. */
    at_floor(20, 7);
    g_FieldPadPressed = RIGHT; s_frame_hook(NULL, NULL); g_FieldPadPressed = 0;
    for (offset = 0; offset < 10; ++offset) s_frame_hook(NULL, NULL);
    run(0, 30); assert(FLOOR == 20);

    /* Other rooms, other loops, pressed / released polls and the option off are untouched. */
    s_room = 268; assert(tap(20, 7, RIGHT) == 20 && tap(20, 7, LEFT) == 20); s_room = 293;
    at_floor(20, 7);
    g_FieldPadPressed = RIGHT; s_frame_hook(NULL, NULL);
    {
        PeHookScriptPad pad = {1, UP, 0};
        assert(!s_pad_hook(&pad, NULL) && !pad.state && FLOOR == 20);
        pad.mode = 0; pad.mask = 0x100;
        assert(!s_pad_hook(&pad, NULL) && !pad.state && FLOOR == 20);
        pad.mask = UP; PAGE = 99;
        assert(!s_pad_hook(&pad, NULL) && !pad.state && FLOOR == 20 && PAGE == 99);
        PAGE = 30;
    }
    *s_toggle = 0; assert(tap(20, 7, RIGHT) == 20); *s_toggle = 1;

    puts("Chrysler elevator: +/-10 per press, key and 1F limits, other scripts passed");
    return 0;
}
