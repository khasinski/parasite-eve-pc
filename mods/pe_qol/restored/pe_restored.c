/* Cut-Content Restoration Registry & Unified Hook Dispatcher (owned by pe_qol).
 *
 * Registers one F1 "Restored" page with an independent toggle per restored feature,
 * shares a single PE_HOOK_SCENE_START / PE_HOOK_FRAME / PE_HOOK_FIELD_FOREGROUND dispatch
 * loop with PE_JAPAN and free-field safety guards, and exposes structured live state under
 * pe_mod_state("restored"). */
#include "pe_restored.h"

#include <stdint.h>

#include "pe_game.h"
#include "pe_hooks.h"
#include "pe_mod_host.h"
#include "pe_mod_menu.h"
#include "pe_mod_state.h"
#include "pe_pages.h"
#include "pe1/fixed_point.h"
#include "pe1/game_timers.h"
#include "pe1/pad_state.h"
#include "pe1/player_entity.h"
#include "pe1/scene_dispatch.h"
#include "pe1/script_queue.h"
#include "pe1/textbox.h"

typedef struct RestoredSlot {
    const PeRestoredModule *mod;
    int enabled;
} RestoredSlot;

static RestoredSlot s_slots[PE_RESTORED_MAX_MODULES];
static unsigned s_count;
static int s_transfer_cooldown;

int pe_restored_module_add(const PeRestoredModule *mod) {
    if (!mod || !mod->id || !*mod->id || s_count >= PE_RESTORED_MAX_MODULES) return 0;
    s_slots[s_count].mod = mod;
    s_slots[s_count].enabled = mod->default_enabled ? 1 : 0;
    ++s_count;
    return 1;
}

void pe_restored_transfer(uint32_t token, uint32_t from_var_room, const char *tag) {
    int tok = (int)token;
    int *args[1] = {&tok};
    g_ScriptVariableBank[SCRIPT_VAR_ROOM] = from_var_room;
    Script_EncodeBarcode(args);
    s_transfer_cooldown = 20;
    pe_mod_log("pe_qol", "restored/%s: transfer token=%08X V0x1=0x%X",
               tag ? tag : "door", (unsigned)token, (unsigned)from_var_room);
}

static int on_scene_start(void *ctx, void *user) {
    unsigned i;
    int room;
    (void)ctx;
    (void)user;
    pe_restored_text_close();
    s_transfer_cooldown = 12;
    if (PE_JAPAN || !pe_save_loaded()) return 0;
    room = pe_room_number();
    for (i = 0; i < s_count; ++i) {
        if (s_slots[i].enabled && s_slots[i].mod->on_scene_start) {
            s_slots[i].mod->on_scene_start(room);
        }
    }
    return 0;
}

static int on_field_foreground(void *ctx, void *user) {
    const PeHookFieldForeground *frame = (const PeHookFieldForeground *)ctx;
    unsigned i;
    int room;
    (void)user;
    if (PE_JAPAN || !frame || !frame->ordering || !pe_game_loaded() ||
        pe_in_battle() || g_SceneDispatchCur != g_SceneDispatchToken)
        return 0;
    room = pe_room_number();
    for (i = 0; i < s_count; ++i) {
        if (s_slots[i].enabled && s_slots[i].mod->on_foreground) {
            s_slots[i].mod->on_foreground(room, frame->ordering, frame->slot);
        }
    }
    return 0;
}

static int on_frame(void *ctx, void *user) {
    const FieldActor *aya = g_PlayerEntity;
    uint32_t pressed;
    unsigned i;
    int room, ax, ay, az;
    (void)ctx;
    (void)user;

    if (PE_JAPAN || !pe_game_loaded()) {
        pe_restored_text_close();
        return 0;
    }

    pressed = (uint32_t)g_FieldPadPressed;
    if (pe_restored_text_tick(pressed)) return 0;

    if (s_transfer_cooldown > 0) {
        --s_transfer_cooldown;
        return 0;
    }

    if (!aya || !pe_free_field() || pe_in_battle() || g_TextboxDrawnThisFrame ||
        g_SceneDispatchCur != g_SceneDispatchToken)
        return 0;

    room = pe_room_number();
    ax = (int)Pe1Fixed_Integer(&aya->pos_x);
    ay = (int)Pe1Fixed_Integer(&aya->pos_y);
    az = (int)Pe1Fixed_Integer(&aya->pos_z);
    for (i = 0; i < s_count; ++i) {
        if (s_slots[i].enabled && s_slots[i].mod->on_frame) {
            s_slots[i].mod->on_frame(room, pressed, ax, ay, az);
            if (pe_restored_text_open() || s_transfer_cooldown > 0) break;
        }
    }
    return 0;
}

static void on_mod_state(PeStateWriter *w, void *user) {
    unsigned i;
    (void)user;
    pe_state_int(w, "module_count", (long long)s_count);
    for (i = 0; i < s_count; ++i) {
        pe_state_begin_object(w, s_slots[i].mod->id);
        pe_state_bool(w, "enabled", s_slots[i].enabled);
        if (s_slots[i].mod->on_state) s_slots[i].mod->on_state(w);
        pe_state_end(w);
    }
}

void pe_restored_register(const char *mod_id) {
    unsigned i;
    s_count = 0;

    /* Register built-in cut-content restoration modules here. */
    pe_restored_module_add(&g_pe_restored_precinct);

    pe_menu_begin(PE_MENU_PAGE);
    pe_menu_page(PE_RESTORED_PAGE, "Optional restored cut content (each feature toggles independently).", 46);
    for (i = 0; i < s_count; ++i) {
        pe_menu_register_toggle(PE_RESTORED_PAGE,
                                s_slots[i].mod->label,
                                s_slots[i].mod->description,
                                &s_slots[i].enabled, NULL);
        if (s_slots[i].mod->init) {
            s_slots[i].mod->init(mod_id, &s_slots[i].enabled);
        }
    }
    pe_menu_begin(0);

    pe_hook_add(PE_HOOK_SCENE_START, on_scene_start, NULL, PE_PRIORITY_NORMAL, mod_id);
    pe_hook_add(PE_HOOK_FIELD_FOREGROUND, on_field_foreground, NULL, PE_PRIORITY_NORMAL, mod_id);
    pe_hook_add(PE_HOOK_FRAME, on_frame, NULL, PE_PRIORITY_EARLY, mod_id);
    pe_mod_state_provider("restored", on_mod_state, NULL);
}
