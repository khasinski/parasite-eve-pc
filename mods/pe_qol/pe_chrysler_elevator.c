/* Chrysler Building elevator +/-10 floor jump (Issue #366):
 * Pressing Right or Left while the Chrysler elevator floor prompt is open feeds up to 10 native
 * Up or Down steps to Script_DispatchCmd as the room script polls them, preserving the script's
 * own unlocked-floor limits on both USA and Japan releases without patching script bytecode.
 *
 * Boundary guard: watches the active elevator textbox key (numeric floor value or sequential
 * page_id) between loop iterations. If the native script clamps at 1F / max_floor, the burst
 * stops immediately; if the native script wraps around past a limit, 1 reverse step snaps back
 * onto the exact boundary so a +/-10 jump never wraps past 1F or max_unlocked_floor. */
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
static u32 s_last_injected_mask;
static int s_idle_frames;
static int s_awaiting_change;
static int s_have_prev_key;
static int s_prev_key;
static int s_step_dir;
static int s_reverse_snap;

static void pe_elevator_clear(void) {
    s_pending_steps = 0;
    s_pending_mask = 0;
    s_last_injected_mask = 0;
    s_idle_frames = 0;
    s_awaiting_change = 0;
    s_have_prev_key = 0;
    s_prev_key = 0;
    s_step_dir = 0;
    s_reverse_snap = 0;
}

static u32 pe_elevator_opposite_mask(u32 mask) {
    return mask == PE_ELEVATOR_PAD_UP ? PE_ELEVATOR_PAD_DOWN : PE_ELEVATOR_PAD_UP;
}

static int pe_is_chrysler_elevator_room(int room) {
    /* 1F lobby/elevator (M289/M290) and all floors' elevator landing/car (M292/M293). */
    return room == 289 || room == 290 || room == 292 || room == 293;
}

static const TextboxEntry *pe_elevator_active_textbox(void) {
    int i;
    for (i = 0; i < 4; ++i) {
        if (g_TextboxEntries[i].state != 0 &&
            !(g_TextboxEntries[i].control.flags & PE_TEXTBOX_FLAG_CHOICE))
            return &g_TextboxEntries[i];
    }
    return 0;
}

/* Decode the displayed floor key from the active elevator textbox: numeric slot 0 when present
 * (e.g., floor 1..70), otherwise the textbox's sequential page_id. */
static int pe_elevator_display_key(const TextboxEntry *tb) {
    if (tb->numbers[0].count > 0 && tb->numbers[0].count <= 5) {
        int val = 0, i;
        for (i = tb->numbers[0].count - 1; i >= 0; --i)
            val = val * 10 + tb->numbers[0].digits[i];
        return val;
    }
    return (int)tb->page_id;
}

static int pe_elevator_context(const TextboxEntry **tb_out) {
    const TextboxEntry *tb;
    if (!s_enabled || !pe_game_loaded() || pe_in_battle()) return 0;
    if (!g_FieldMoveLock) return 0; /* Aya is walking freely, not in the elevator prompt */
    if (!pe_is_chrysler_elevator_room(pe_room_number())) return 0;
    tb = pe_elevator_active_textbox();
    if (!tb) return 0;
    if (tb_out) *tb_out = tb;
    return 1;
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
    if (!pe_elevator_context(0)) {
        pe_elevator_clear();
        return 0;
    }
    if (pressed & (PE_ELEVATOR_PAD_UP | PE_ELEVATOR_PAD_DOWN |
                   PE_ELEVATOR_PAD_CONFIRM | PE_ELEVATOR_PAD_CANCEL)) {
        pe_elevator_clear();
        return 0;
    }
    if (pressed & PE_ELEVATOR_PAD_RIGHT) {
        pe_elevator_clear();
        s_pending_mask = PE_ELEVATOR_PAD_UP;
        s_pending_steps = PE_ELEVATOR_JUMP_STEP;
    } else if (pressed & PE_ELEVATOR_PAD_LEFT) {
        pe_elevator_clear();
        s_pending_mask = PE_ELEVATOR_PAD_DOWN;
        s_pending_steps = PE_ELEVATOR_JUMP_STEP;
    } else if (s_pending_steps > 0 || s_awaiting_change || s_reverse_snap) {
        if (++s_idle_frames > PE_ELEVATOR_IDLE_LIMIT) pe_elevator_clear();
    }
    return 0;
}

static int pe_elevator_on_script_pad(void *ctx, void *user) {
    PeHookScriptPad *pad = (PeHookScriptPad *)ctx;
    const TextboxEntry *tb = 0;
    int current_key;
    (void)user;
    if (!pad || pad->mode != 1) return 0;
    if (s_pending_steps <= 0 && !s_awaiting_change && !s_reverse_snap) return 0;
    if (!pe_elevator_context(&tb)) {
        pe_elevator_clear();
        return 0;
    }
    current_key = pe_elevator_display_key(tb);

    /* If a previous step triggered a wrap-around, snap 1 step back onto the exact limit. */
    if (s_reverse_snap) {
        if (pad->mask != s_pending_mask) return 0;
        pad->state |= s_pending_mask;
        pe_elevator_clear();
        return 1;
    }

    /* Evaluate the result of the previous injected step once the loop returns to the same poll. */
    if (s_awaiting_change && pad->mask == s_last_injected_mask) {
        const int delta = s_have_prev_key ? (current_key - s_prev_key) : 0;
        s_awaiting_change = 0;
        if (s_have_prev_key) {
            if (delta == 0) {
                /* Native script clamped at 1F or max_unlocked_floor: stop cleanly. */
                pe_elevator_clear();
                return 0;
            }
            if (s_step_dir == 0) {
                if (delta == 1 || delta == -1) {
                    s_step_dir = delta;
                } else {
                    /* Wrapped on the very first step (already at limit): snap 1 step back. */
                    s_pending_mask = pe_elevator_opposite_mask(s_last_injected_mask);
                    s_pending_steps = 1;
                    s_reverse_snap = 1;
                    s_idle_frames = 0;
                    return 0;
                }
            } else if ((delta > 0) != (s_step_dir > 0)) {
                /* Wrapped mid-burst or on the final step: snap 1 step back onto the limit. */
                s_pending_mask = pe_elevator_opposite_mask(s_last_injected_mask);
                s_pending_steps = 1;
                s_reverse_snap = 1;
                s_idle_frames = 0;
                return 0;
            }
        }
        if (s_pending_steps <= 0) {
            pe_elevator_clear();
            return 0;
        }
    }

    if (s_pending_steps <= 0 || pad->mask != s_pending_mask) return 0;
    s_prev_key = current_key;
    s_have_prev_key = 1;
    s_last_injected_mask = s_pending_mask;
    s_awaiting_change = 1;
    pad->state |= s_pending_mask;
    --s_pending_steps;
    s_idle_frames = 0;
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
