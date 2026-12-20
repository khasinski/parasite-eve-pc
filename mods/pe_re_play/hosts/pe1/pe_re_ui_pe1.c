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
static PeSurface s_prompt_surf;
static PeReFieldPrompt s_last_prompt;
static int s_prompt_visible;

static void field_event(int value) {
    BattleEntity *aya = pe_player();
    Script_QueueFieldSfx(value, 0, 0, aya ? aya->fieldSfxId : 0, 0);
}

static PeColor cat_color(uint8_t cat) {
    switch (cat) {
    case PE_RE_CAT_KEY:        return (PeColor){0.92f, 0.76f, 0.28f, 1.0f};
    case PE_RE_CAT_WEAPON:     return (PeColor){0.86f, 0.30f, 0.32f, 1.0f};
    case PE_RE_CAT_AMMO:       return (PeColor){0.90f, 0.56f, 0.24f, 1.0f};
    case PE_RE_CAT_RECOVERY:   return (PeColor){0.28f, 0.78f, 0.48f, 1.0f};
    case PE_RE_CAT_UPGRADE:    return (PeColor){0.32f, 0.74f, 0.92f, 1.0f};
    case PE_RE_CAT_SAVE_TOKEN: return (PeColor){0.72f, 0.48f, 0.90f, 1.0f};
    case PE_RE_CAT_FILE:       return (PeColor){0.42f, 0.72f, 0.95f, 1.0f};
    default:                   return (PeColor){0.55f, 0.62f, 0.72f, 1.0f};
    }
}

static const char *cat_tag(uint8_t cat) {
    switch (cat) {
    case PE_RE_CAT_KEY:        return "KEY";
    case PE_RE_CAT_WEAPON:     return "WEP";
    case PE_RE_CAT_AMMO:       return "AMO";
    case PE_RE_CAT_RECOVERY:   return "MED";
    case PE_RE_CAT_UPGRADE:    return "UPG";
    case PE_RE_CAT_SAVE_TOKEN: return "SAV";
    case PE_RE_CAT_FILE:       return "FIL";
    default:                   return "ITM";
    }
}

static void draw_panel_frame(PeSurface *s, int w, int h, float rad, PeColor bg, PeColor border) {
    pe_ui_fill_round_rect(s, 0.0f, 0.0f, (float)w, (float)h, rad, border);
    pe_ui_fill_round_rect(s, 2.0f, 2.0f, (float)(w - 4), (float)(h - 4), rad > 2.0f ? rad - 2.0f : 0.0f, bg);
}

static void draw_row(PeSurface *s, const PeReUiRow *r, float x, float y, float w, float h,
                     float em, int selected, int pane_active, int show_cat) {
    if (selected) {
        PeColor hi = pane_active ? (PeColor){0.24f, 0.38f, 0.58f, 0.92f} : (PeColor){0.18f, 0.22f, 0.30f, 0.72f};
        pe_ui_fill_round_rect(s, x, y, w, h, 4.0f, hi);
        if (pane_active)
            pe_ui_fill_rect(s, (int)x, (int)(y + 3.0f), 3, (int)(h - 6.0f), pe_ui_accent);
    }
    float tx = x + 10.0f;
    const float base = y + h * 0.70f;
    if (show_cat && r->item != 0) {
        const float bw = em * 2.45f;
        const float bh = h * 0.64f;
        const float by = y + (h - bh) * 0.5f;
        PeColor cc = cat_color(r->category);
        pe_ui_fill_round_rect(s, tx, by, bw, bh, 3.0f, pe_ui_alpha(cc, 0.22f));
        pe_ui_draw_text(s, tx + bw * 0.5f, by + bh * 0.76f, em * 0.68f, cat_tag(r->category), cc, PE_ALIGN_CENTRE);
        tx += bw + 8.0f;
    }
    PeColor tc = !r->enabled ? pe_ui_muted : (selected ? (PeColor){1.0f, 1.0f, 1.0f, 1.0f} : pe_ui_text);
    pe_ui_draw_text(s, tx, base, em, r->label, tc, PE_ALIGN_LEFT);

    if (r->badge == 1) {
        pe_ui_draw_text(s, x + w - 10.0f, base, em * 0.78f, "[EQUIP]", (PeColor){0.95f, 0.80f, 0.35f, 1.0f}, PE_ALIGN_RIGHT);
    } else if (r->badge == 2) {
        pe_ui_draw_text(s, x + w - 10.0f, base, em * 0.78f, "[MIX]", (PeColor){0.35f, 0.85f, 0.60f, 1.0f}, PE_ALIGN_RIGHT);
    }
}

static void render_item_box(PeSurface *s, const PeReUiFrame *f, int pw, int ph, float sc) {
    const PeColor bg = {0.06f, 0.08f, 0.11f, 0.95f};
    const PeColor bdr = {0.26f, 0.34f, 0.46f, 0.95f};
    const PeColor sub_bg = {0.09f, 0.11f, 0.16f, 0.92f};
    draw_panel_frame(s, pw, ph, 10.0f * sc, bg, bdr);

    const float pad = 16.0f * sc;
    const float hdr_h = 38.0f * sc;
    const float ftr_h = 46.0f * sc;
    const float em_title = 17.0f * sc;
    const float em_body = 13.5f * sc;
    const float em_small = 11.5f * sc;

    /* Header */
    pe_ui_draw_text(s, pad, pad + em_title * 0.9f, em_title, f->title[0] ? f->title : "ITEM BOX", pe_ui_text, PE_ALIGN_LEFT);
    char cap_buf[64];
    snprintf(cap_buf, sizeof cap_buf, "Pocket %d/%d   |   Box %d/%d",
             f->slots_used, f->slots_max, f->box_used, f->box_max);
    pe_ui_draw_text(s, (float)pw - pad, pad + em_title * 0.85f, em_small, cap_buf, pe_ui_muted, PE_ALIGN_RIGHT);
    pe_ui_fill_rect(s, (int)pad, (int)(pad + hdr_h - 4.0f * sc), (int)(pw - 2.0f * pad), 1, pe_ui_alpha(bdr, 0.6f));

    /* Two columns: Left = Carried (pane 0), Right = Item Box (pane 1) */
    const float gap = 14.0f * sc;
    const float col_w = ((float)pw - 2.0f * pad - gap) * 0.5f;
    const float col_y = pad + hdr_h + 6.0f * sc;
    const float col_h = (float)ph - col_y - ftr_h - pad;

    for (int pane = 0; pane < 2; pane++) {
        const float cx = pad + (float)pane * (col_w + gap);
        const int active = (f->active_pane == pane);
        PeColor pbdr = active ? pe_ui_accent : pe_ui_alpha(bdr, 0.5f);
        pe_ui_fill_round_rect(s, cx, col_y, col_w, col_h, 6.0f * sc, pbdr);
        pe_ui_fill_round_rect(s, cx + 1.5f, col_y + 1.5f, col_w - 3.0f, col_h - 3.0f, 5.0f * sc, sub_bg);

        char hdr[48];
        if (pane == 0) snprintf(hdr, sizeof hdr, "CARRIED (%d/%d)", f->slots_used, f->slots_max);
        else snprintf(hdr, sizeof hdr, "ITEM BOX (%d/%d)", f->box_used, f->box_max);
        pe_ui_draw_text(s, cx + 10.0f * sc, col_y + 20.0f * sc, em_small, hdr,
                        active ? pe_ui_accent : pe_ui_muted, PE_ALIGN_LEFT);

        /* Collect rows belonging to this pane. */
        int rows[PE_RE_MENU_ROWS_MAX];
        int count = 0, cur_local = -1;
        for (int i = 0; i < f->row_count; i++) {
            if (f->rows[i].pane == (uint8_t)pane) {
                if (i == f->cursor) cur_local = count;
                rows[count++] = i;
            }
        }
        const float list_y = col_y + 28.0f * sc;
        const float list_h = col_h - 34.0f * sc;
        const float row_h = 26.0f * sc;
        int visible = (int)(list_h / row_h);
        if (visible < 1) visible = 1;

        if (count == 0) {
            pe_ui_draw_text(s, cx + col_w * 0.5f, list_y + list_h * 0.45f, em_small,
                            pane == 0 ? "(Pocket empty)" : "(Item Box empty)", pe_ui_muted, PE_ALIGN_CENTRE);
            continue;
        }
        int scroll = 0;
        if (cur_local >= 0 && count > visible) {
            scroll = cur_local - visible / 2;
            if (scroll < 0) scroll = 0;
            if (scroll > count - visible) scroll = count - visible;
        }
        for (int v = 0; v < visible && scroll + v < count; v++) {
            const int idx = rows[scroll + v];
            draw_row(s, &f->rows[idx], cx + 6.0f * sc, list_y + (float)v * row_h,
                     col_w - 16.0f * sc, row_h - 2.0f * sc, em_body,
                     idx == f->cursor, active, 1);
        }
        /* Scrollbar thumb when list overflows */
        if (count > visible) {
            const float sb_x = cx + col_w - 7.0f * sc;
            const float sb_h = list_h;
            const float thumb_h = fmaxf(16.0f * sc, sb_h * ((float)visible / (float)count));
            const float thumb_y = list_y + (sb_h - thumb_h) * ((float)scroll / (float)(count - visible));
            pe_ui_fill_rect(s, (int)sb_x, (int)list_y, (int)(3.0f * sc + 1.0f), (int)sb_h, pe_ui_alpha(bdr, 0.25f));
            pe_ui_fill_round_rect(s, sb_x, thumb_y, 3.5f * sc, thumb_h, 2.0f, active ? pe_ui_accent : pe_ui_muted);
        }
    }

    /* Footer: description + control hint */
    const float fy = (float)ph - ftr_h - pad * 0.5f;
    if (f->description[0])
        pe_ui_draw_text(s, pad, fy + 16.0f * sc, em_small, f->description, pe_ui_text, PE_ALIGN_LEFT);
    pe_ui_draw_text(s, pad, fy + 36.0f * sc, em_small * 0.92f,
                    f->hint[0] ? f->hint : "[L/R] Switch Pane   [Up/Down] Move   [X] Store/Take   [O] Close",
                    pe_ui_muted, PE_ALIGN_LEFT);
}

static void render_single_pane(PeSurface *s, const PeReUiFrame *f, int pw, int ph, float sc) {
    const PeColor bg = {0.06f, 0.08f, 0.11f, 0.95f};
    const PeColor bdr = {0.26f, 0.34f, 0.46f, 0.95f};
    draw_panel_frame(s, pw, ph, 10.0f * sc, bg, bdr);

    const float pad = 16.0f * sc;
    const float hdr_h = 38.0f * sc;
    const float ftr_h = 46.0f * sc;
    const float em_title = 17.0f * sc;
    const float em_body = 14.0f * sc;
    const float em_small = 11.5f * sc;

    pe_ui_draw_text(s, pad, pad + em_title * 0.9f, em_title, f->title[0] ? f->title : "RE-PLAY", pe_ui_text, PE_ALIGN_LEFT);

    /* Right header info: pocket slots + Aya HP/PE on Status screen */
    char meta[96] = "";
    if (f->screen == PE_RE_SCREEN_STATUS) {
        if (g_AyaSaveState.max_hp > 0)
            snprintf(meta, sizeof meta, "HP %u/%u   |   Pocket %d/%d",
                     (unsigned)g_AyaSaveState.current_hp, (unsigned)g_AyaSaveState.max_hp,
                     f->slots_used, f->slots_max);
        else
            snprintf(meta, sizeof meta, "Pocket %d/%d", f->slots_used, f->slots_max);
    } else if (f->screen == PE_RE_SCREEN_KEY_PICKER) {
        snprintf(meta, sizeof meta, "Pocket %d/%d", f->slots_used, f->slots_max);
    }
    if (meta[0])
        pe_ui_draw_text(s, (float)pw - pad, pad + em_title * 0.85f, em_small, meta, pe_ui_muted, PE_ALIGN_RIGHT);

    pe_ui_fill_rect(s, (int)pad, (int)(pad + hdr_h - 4.0f * sc), (int)(pw - 2.0f * pad), 1, pe_ui_alpha(bdr, 0.6f));

    float list_y = pad + hdr_h + 6.0f * sc;
    /* Phase F: Tab bar on Status screen (Inventory | Map | Files | System). */
    if (f->screen == PE_RE_SCREEN_STATUS) {
        static const char *const k_tabs[4] = {"Inventory", "Map", "Files", "System"};
        const float tab_h = 24.0f * sc;
        const float tab_w = ((float)pw - 2.0f * pad - 12.0f * sc) * 0.25f;
        for (int t = 0; t < 4; t++) {
            const float tx = pad + (float)t * (tab_w + 4.0f * sc);
            const int active = ((f->active_tab & 3) == t);
            pe_ui_fill_round_rect(s, tx, list_y, tab_w, tab_h, 4.0f * sc,
                                  active ? pe_ui_alpha(pe_ui_accent, 0.30f) : (PeColor){0.10f, 0.13f, 0.18f, 0.80f});
            pe_ui_draw_text(s, tx + tab_w * 0.5f, list_y + tab_h * 0.70f, em_small, k_tabs[t],
                            active ? pe_ui_accent : pe_ui_muted, PE_ALIGN_CENTRE);
        }
        list_y += tab_h + 8.0f * sc;
    }
    const float list_h = (float)ph - list_y - ftr_h - pad;
    const float row_h = 28.0f * sc;
    int visible = (int)(list_h / row_h);
    if (visible < 1) visible = 1;

    int scroll = 0;
    if (f->row_count > visible) {
        scroll = f->cursor - visible / 2;
        if (scroll < 0) scroll = 0;
        if (scroll > f->row_count - visible) scroll = f->row_count - visible;
    }
    const int show_cat = (f->screen == PE_RE_SCREEN_STATUS || f->screen == PE_RE_SCREEN_COMBINE ||
                          f->screen == PE_RE_SCREEN_KEY_PICKER);
    for (int v = 0; v < visible && scroll + v < f->row_count; v++) {
        const int idx = scroll + v;
        draw_row(s, &f->rows[idx], pad, list_y + (float)v * row_h,
                 (float)pw - 2.0f * pad - (f->row_count > visible ? 10.0f * sc : 0.0f),
                 row_h - 3.0f * sc, em_body, idx == f->cursor, 1, show_cat);
    }

    if (f->row_count > visible) {
        const float sb_x = (float)pw - pad - 5.0f * sc;
        const float thumb_h = fmaxf(16.0f * sc, list_h * ((float)visible / (float)f->row_count));
        const float thumb_y = list_y + (list_h - thumb_h) * ((float)scroll / (float)(f->row_count - visible));
        pe_ui_fill_rect(s, (int)sb_x, (int)list_y, (int)(3.0f * sc + 1.0f), (int)list_h, pe_ui_alpha(bdr, 0.25f));
        pe_ui_fill_round_rect(s, sb_x, thumb_y, 3.5f * sc, thumb_h, 2.0f, pe_ui_accent);
    }

    const float fy = (float)ph - ftr_h - pad * 0.5f;
    pe_ui_fill_rect(s, (int)pad, (int)(fy - 4.0f * sc), (int)(pw - 2.0f * pad), 1, pe_ui_alpha(bdr, 0.4f));
    if (f->description[0])
        pe_ui_draw_text(s, pad, fy + 16.0f * sc, em_small, f->description, pe_ui_text, PE_ALIGN_LEFT);
    pe_ui_draw_text(s, pad, fy + 36.0f * sc, em_small * 0.92f,
                    f->hint[0] ? f->hint : "[Up/Down] Move   [X] Confirm   [O] Back",
                    pe_ui_muted, PE_ALIGN_LEFT);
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
    if (is_box) render_item_box(&s_menu_surf, frame, pw, ph, sc);
    else render_single_pane(&s_menu_surf, frame, pw, ph, sc);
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
    snprintf(full, sizeof full, "%s  %s", prompt->hint[0] ? prompt->hint : "[X]", prompt->label);
    int pw = (int)ceilf(pe_ui_text_width(full, em) + pad_x * 2.0f + 10.0f);
    int ph = 36;
    if (pw < 120) pw = 120;
    if (pw > 380) pw = 380;

    if (!pe_ui_surface_begin(&s_prompt_surf, pw, ph)) return;
    draw_panel_frame(&s_prompt_surf, pw, ph, 8.0f,
                     (PeColor){0.06f, 0.08f, 0.12f, 0.88f},
                     pe_ui_alpha(pe_ui_accent, 0.85f));
    pe_ui_draw_text(&s_prompt_surf, pad_x, (float)ph * 0.68f, em, full, pe_ui_text, PE_ALIGN_LEFT);
    pe_ui_surface_finish(&s_prompt_surf);

    if (pe_ui_gpu_show_hud(s_prompt_surf.pixels, pw, ph, (float)pw / (float)ph)) {
        s_last_prompt = *prompt;
        s_prompt_visible = 1;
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
    pe_ui_surface_free(&s_menu_surf);
    pe_ui_surface_free(&s_prompt_surf);
}
