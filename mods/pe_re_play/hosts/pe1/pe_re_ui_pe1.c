/* PE1 GPU overlay renderer for RE-Play Phase C (pe_re_ui_pe1.h).
 *
 * Pure presentation + normalized pad-input layer:
 *   - Consumes read-only PeReUiFrame snapshots emitted by PeReMenu.
 *   - Renders crisp antialiased UI via mods/host/ui/pe_ui.h (works at 320x240 and HD/widescreen).
 *   - Captures PS1 pad input with anti-bleed (PE_HOOK_FRAME / PE_HOOK_TEXTBOXES) and plays native
 *     menu SFX on move/confirm/cancel.
 *   - Renders the non-blocking Field Context Prompt Pill via pe_ui_gpu_show_hud() with dirty-check
 *     caching so idle frames do zero rasterization. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pe_re_ui_pe1.h"
#include "pe_re_stage.h"
#include "pe_re_ui_draw.h"
#include "../../pe_re_item_rules.h"
#include "../../pe_re_menu.h"
#include "../../pe_re_session.h"

#include "pe_game.h"
#include "pe_hooks.h"
#include "pe_mod_host.h"
#include "pe1/aya.h"
#include "pe1/field_movement.h"
#include "pe1/field_sfx.h"
#include "pe1/menu_sound.h"
#include "pe1/pad_state.h"
#include "ui/pe_ui.h"

#define FIELD_LOCK   0xFE
#define FIELD_UNLOCK 0xFF

/* PS1 active-high pad bits (~g_PadPackets[0].buttons). */
#define RAW_UP       0x0010u
#define RAW_RIGHT    0x0020u
#define RAW_DOWN     0x0040u
#define RAW_LEFT     0x0080u
#define RAW_L1       0x0400u
#define RAW_R1       0x0800u
#define RAW_TRIANGLE 0x1000u
#define RAW_CIRCLE   0x2000u
#define RAW_CROSS    0x4000u

static int s_open;
static int s_locked;
static int s_taken;
static int s_fresh;
static u32 s_saved_bits;
static u16 s_raw_prev;
static int s_rep_dir;
static int s_rep_timer;
static int s_pending_in;
static int s_pending_delta;
static int s_pending_pane;

static PeSurface s_menu_surf;
static PeRePics s_icons;         /* held while a menu is open */
static PeRePics s_docs;          /* an open file: its cover and page */
static PeReMapArt s_map;
static PeSurface s_prompt_surf;
static PeReFieldPrompt s_last_prompt;
static int s_prompt_visible;

static void field_event(int value) {
    BattleEntity *aya = pe_player();
    Script_QueueFieldSfx(value, 0, 0, aya ? aya->fieldSfxId : 0, 0);
}

int pe_re_ui_pe1_present(const PeReUiFrame *frame) {
    if (!frame || !pe_ui_gpu_ready() || !pe_ui_font_ready()) return 0;
    int win_w = 0, win_h = 0;
    if (!pe_ui_gpu_window_size(&win_w, &win_h) || win_w < 240 || win_h < 180) return 0;

    float sc = (float)win_h / 540.0f;
    if (sc < 0.62f) sc = 0.62f;
    if (sc > 1.75f) sc = 1.75f;

    const int is_box = (frame->screen == PE_RE_SCREEN_ITEM_BOX);
    int pw = (int)((is_box ? 660.0f : 480.0f) * sc);
    int ph = (int)((is_box ? 430.0f : 380.0f) * sc);
    if (pw > win_w - 20) pw = win_w - 20;
    if (ph > win_h - 20) ph = win_h - 20;
    if (pw < 200 || ph < 150) return 0;

    if (!pe_ui_surface_begin(&s_menu_surf, pw, ph)) return 0;
    pe_re_ui_draw(&s_menu_surf, frame, pw, ph, sc,
                  &(PeReUiDraw){.store = pe_re_stage_store(), .icons = &s_icons, .docs = &s_docs, .map = &s_map,
                                .life = g_AyaSaveState.current_hp, .life_max = g_AyaSaveState.max_hp});
    pe_ui_surface_finish(&s_menu_surf);

    const int ox = (win_w - pw) / 2;
    const int oy = (win_h - ph) / 2;
    if (!pe_ui_gpu_show(&s_menu_surf, ox, oy, 0.56f)) return 0;

    if (!s_open) {
        s_open = 1;
        s_fresh = 1;
        s_rep_dir = 0;
        s_rep_timer = 0;
        s_pending_in = PE_RE_UI_IN_NONE;
        if (!s_locked) { field_event(FIELD_LOCK); s_locked = 1; }
    }
    return 1;
}

int pe_re_ui_pe1_poll(int *out_delta, int *out_pane) {
    const int ev = s_pending_in;
    if (out_delta) *out_delta = s_pending_delta;
    if (out_pane) *out_pane = s_pending_pane;
    s_pending_in = PE_RE_UI_IN_NONE;
    s_pending_delta = 0;
    s_pending_pane = 0;
    return ev;
}

void pe_re_ui_pe1_hide(void) {
    if (s_open) {
        pe_ui_gpu_hide();
        s_open = 0;
    }
    pe_re_pics_clear(&s_icons);
    pe_re_pics_clear(&s_docs);
    pe_re_map_art_clear(&s_map);
    if (s_locked) {
        field_event(FIELD_UNLOCK);
        s_locked = 0;
    }
    s_pending_in = PE_RE_UI_IN_NONE;
    s_rep_dir = 0;
    s_rep_timer = 0;
}

void pe_re_ui_pe1_prompt_show(const PeReFieldPrompt *prompt) {
    if (!prompt || !prompt->active || !pe_ui_gpu_ready() || !pe_ui_font_ready()) {
        if (s_prompt_visible) {
            pe_ui_gpu_hide_hud();
            s_prompt_visible = 0;
            memset(&s_last_prompt, 0, sizeof s_last_prompt);
        }
        return;
    }
    if (s_prompt_visible && memcmp(&s_last_prompt, prompt, sizeof s_last_prompt) == 0) return;

    const float em = 16.0f;
    const float pad_x = 14.0f;
    char full[112];
    if (prompt->kind == PE_RE_PROMPT_ITEMS_LEFT) snprintf(full, sizeof full, "%s", prompt->label);   /* nothing to press */
    else snprintf(full, sizeof full, "%s  %s", prompt->hint[0] ? prompt->hint : "[X]", prompt->label);
    int pw = (int)ceilf(pe_ui_text_width(full, em) + pad_x * 2.0f + 10.0f);
    int ph = 36;
    if (pw < 120) pw = 120;
    if (pw > 380) pw = 380;

    if (!pe_ui_surface_begin(&s_prompt_surf, pw, ph)) return;
    pe_re_ui_panel_frame(&s_prompt_surf, pw, ph, 8.0f,
                     (PeColor){0.06f, 0.08f, 0.12f, 0.88f},
                     pe_ui_alpha(pe_ui_accent, 0.85f));
    pe_ui_draw_text(&s_prompt_surf, pad_x, (float)ph * 0.68f, em, full, pe_ui_text, PE_ALIGN_LEFT);
    pe_ui_surface_finish(&s_prompt_surf);

    if (pe_ui_gpu_show_hud(s_prompt_surf.pixels, pw, ph, (float)pw / (float)ph)) {
        s_last_prompt = *prompt;
        s_prompt_visible = 1;
    }
}

static PeSurface s_caption_surf;
static char s_caption[200];                      /* the one drawn, for a window this size */
static int s_caption_win_w, s_caption_win_h;

void pe_re_ui_pe1_caption_show(const char *text) {
    int w = 0, h = 0;
    if (!text || !*text || !pe_ui_gpu_window_size(&w, &h)) {
        if (s_caption[0]) pe_ui_gpu_hide_caption();
        s_caption[0] = 0;
        return;
    }
    if (!strcmp(s_caption, text) && w == s_caption_win_w && h == s_caption_win_h) return;
    const float sc = (float)h / 540.0f;
    if (pe_re_ui_draw_caption(&s_caption_surf, text, w, sc) &&
        pe_ui_gpu_show_caption(s_caption_surf.pixels, s_caption_surf.w, s_caption_surf.h, (int)(30.0f * sc))) {
        snprintf(s_caption, sizeof s_caption, "%s", text);
        s_caption_win_w = w, s_caption_win_h = h;
    }
}

/* Capture PS1 pad before field logic while rich UI is open (anti-bleed). */
static int on_frame(void *ctx, void *user) {
    (void)ctx, (void)user;
    const u16 raw = (u16)~g_PadPackets[0].buttons;
    const u16 edge = (u16)(raw & ~s_raw_prev);
    s_raw_prev = raw;
    if (!s_open) return 0;

    s_saved_bits = g_FieldPadBits;
    g_FieldPadPressed = 0;
    g_FieldPadBits = 0;
    s_taken = 1;

    if (s_fresh) {
        s_fresh = 0;
        return 0;
    }

    if (edge & RAW_CROSS) {
        Menu_PlayConfirmSound();
        s_pending_in = PE_RE_UI_IN_CONFIRM;
        return 0;
    }
    if (edge & (RAW_CIRCLE | RAW_TRIANGLE)) {
        Menu_PlayCancelSound();
        s_pending_in = PE_RE_UI_IN_CANCEL;
        return 0;
    }
    if (edge & RAW_LEFT) {
        Menu_PlayMoveSound();
        s_pending_in = PE_RE_UI_IN_PANE;
        s_pending_pane = 0;
        return 0;
    }
    if (edge & RAW_RIGHT) {
        Menu_PlayMoveSound();
        s_pending_in = PE_RE_UI_IN_PANE;
        s_pending_pane = 1;
        return 0;
    }
    /* Accessible page-up / page-down (L1 / R1 jumps 6 rows). */
    if (edge & RAW_L1) {
        Menu_PlayMoveSound();
        s_pending_in = PE_RE_UI_IN_MOVE;
        s_pending_delta = -6;
        return 0;
    }
    if (edge & RAW_R1) {
        Menu_PlayMoveSound();
        s_pending_in = PE_RE_UI_IN_MOVE;
        s_pending_delta = 6;
        return 0;
    }

    const int dir = (raw & RAW_DOWN) ? 1 : ((raw & RAW_UP) ? -1 : 0);
    if (dir == 0) {
        s_rep_dir = 0;
        s_rep_timer = 0;
    } else if (dir != s_rep_dir) {
        s_rep_dir = dir;
        s_rep_timer = 14;
        Menu_PlayMoveSound();
        s_pending_in = PE_RE_UI_IN_MOVE;
        s_pending_delta = dir;
    } else if (--s_rep_timer <= 0) {
        s_rep_timer = 4;
        Menu_PlayMoveSound();
        s_pending_in = PE_RE_UI_IN_MOVE;
        s_pending_delta = dir;
    }
    return 0;
}

static int on_textboxes(void *ctx, void *user) {
    (void)ctx, (void)user;
    if (s_taken) {
        g_FieldPadBits = s_saved_bits;
        g_FieldPadPressed = 0;
        s_taken = 0;
    }
    return 0;
}

void pe_re_ui_pe1_init(const char *mod_id) {
    pe_hook_add(PE_HOOK_FRAME, on_frame, NULL, PE_PRIORITY_LATE, mod_id);
    pe_hook_add(PE_HOOK_TEXTBOXES, on_textboxes, NULL, PE_PRIORITY_NORMAL, mod_id);
}

void pe_re_ui_pe1_shutdown(void) {
    pe_re_ui_pe1_hide();
    pe_re_ui_pe1_prompt_show(NULL);
    pe_re_ui_pe1_caption_show(NULL);
    pe_ui_surface_free(&s_caption_surf);
    pe_ui_surface_free(&s_menu_surf);
    pe_ui_surface_free(&s_prompt_surf);
}
