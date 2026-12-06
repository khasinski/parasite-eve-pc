/* A model viewer for a menu screen (pe_viewer.h). */
#include "pe_viewer.h"

#include <stdio.h>
#include <string.h>
#include "pe_main_menu.h"
#include "pe_mod_host.h"
#include "pe_translate.h"
#include "pe1/menu_draw_list.h"
#include "pe1/menu_sound.h"
#include "pe1/mod_text.h"
#include "pe1/text.h"
#include "pe_gametext.h"

/* A glyph's bytes, never reading past left (an unterminated or cut-short text). */
static unsigned pe_glyph_bytes(const unsigned char *p, unsigned left) {
    return left >= 4 && p[0] == 0xF1u && Pe_ExtendedGlyph(p, NULL) ? 4u : 1u;
}

unsigned char *pe_viewer_fit(unsigned char *text, unsigned size, int width) {
    unsigned char probe[256], dots[4];
    unsigned n = 0, cut = 0, i, d;
    int cut_short;
    if (!text || !size) return text;
    if (size > sizeof probe - 4) size = sizeof probe - 4;
    while (n + 1 < size && text[n] != G_END) {       /* whole glyphs that fit the buffer */
        const unsigned g = pe_glyph_bytes(text + n, size - n);
        if (g == 1 && text[n] == 0xF1u && (size - n < 4 || text[n + 1] == 0xC5u)) break;   /* a cut glyph */
        if (n + g + 1 > size) break;
        n += g;
    }
    cut_short = text[n] != G_END;                      /* the buffer ended it: it needs "..." too */
    text[n] = G_END;
    if (!cut_short && Draw_MeasureTextWidth(text) <= width) return text;
    pe_text_from_ascii(dots, sizeof dots, "...");
    for (d = 0; dots[d] != G_END; ++d) {}
    for (i = 0; i < n;) {                              /* the longest prefix that fits with "..." */
        const unsigned g = pe_glyph_bytes(text + i, n - i);
        if (i + g + d + 1 > size) break;
        memcpy(probe, text, i + g);
        memcpy(probe + i + g, dots, d + 1);
        if (Draw_MeasureTextWidth(probe) > width) break;
        cut = i += g;
    }
    if (cut + d + 1 <= size) { memcpy(text + cut, dots, d + 1); }
    else text[cut] = G_END;
    if (Draw_MeasureTextWidth(text) > width) text[0] = G_END;   /* not even "..." fits */
    return text;
}

void pe_viewer_state(PeStateWriter *w, const char *key, const PeViewer *v) {
    int count = 1, row = -1;
    const int anim = pe_stage_anim(&v->stage, &count, &row);
    pe_state_begin_object(w, key);
    pe_state_bool(w, "shown", v->stage.shown);
    pe_state_bool(w, "has_model", v->stage.has_source && v->stage.model != NULL);
    pe_state_bool(w, "fullscreen", v->stage.fullscreen);
    pe_state_bool(w, "paused", v->paused);
    pe_state_bool(w, "manual", v->stage.manual);
    pe_state_int(w, "yaw", v->stage.yaw & 4095);
    pe_state_bool(w, "silhouette", v->stage.silhouette);
    pe_state_int(w, "anim", anim);
    pe_state_int(w, "anim_count", count);
    pe_state_int(w, "anim_row", row);
    pe_state_text(w, "note", pe_viewer_note_text(v));
    pe_state_end(w);
}

void pe_viewer_init(PeViewer *v, int slot, uint32_t box_rgb) {
    pe_stage_init(&v->stage, slot, box_rgb);
    v->paused = 0;
    v->tick = v->drawn_tick = 0;
    v->note_tick = -PE_VIEWER_NOTE_TICKS;
    v->note[0] = 0;
}

void pe_viewer_place(PeViewer *v, int x, int y, int w, int h, int top) {
    if (w > PE_VIEWER_PICTURE) x += (w - PE_VIEWER_PICTURE) / 2, w = PE_VIEWER_PICTURE;
    if (h > PE_VIEWER_PICTURE) y += (h - PE_VIEWER_PICTURE) / 2, h = PE_VIEWER_PICTURE;
    pe_stage_place(&v->stage, x, y, w, h);
    pe_stage_fullscreen_top(&v->stage, top);
}

int pe_viewer_show(PeViewer *v, const PeModelSource *src, int silhouette) {
    return pe_stage_show(&v->stage, src, silhouette);
}

void pe_viewer_drawn(PeViewer *v) { v->drawn_tick = v->tick; }

void pe_viewer_draw(PeViewer *v) {
    /* Smooth turning: the menu delivers Left / Right as a press, then a repeat every few frames after
     * a pause; the held pad state turns the model a little every frame instead. */
    const unsigned held = (unsigned)Draw_RemapStatusFlags();
    if ((held & PE_VIEWER_LEFT) && !(held & PE_VIEWER_RIGHT)) pe_stage_turn(&v->stage, -PE_VIEWER_TURN_FRAME);
    if ((held & PE_VIEWER_RIGHT) && !(held & PE_VIEWER_LEFT)) pe_stage_turn(&v->stage, PE_VIEWER_TURN_FRAME);
    pe_stage_pause(&v->stage, v->paused);
    pe_stage_draw(&v->stage);
}

void pe_viewer_hide(PeViewer *v) { pe_stage_hide(&v->stage); }

void pe_viewer_fullscreen(PeViewer *v, int on) { pe_stage_fullscreen(&v->stage, on); }

int pe_viewer_frame(PeViewer *v, int showing) {
    ++v->tick;
    if (!showing || v->tick - v->drawn_tick <= 2) return 0;
    pe_stage_hide(&v->stage);
    return 1;
}

void pe_viewer_note(PeViewer *v, const char *text) {
    snprintf(v->note, sizeof v->note, "%s", text ? text : "");
    v->note_tick = v->tick;
}

const char *pe_viewer_note_text(const PeViewer *v) {
    return v->note[0] && v->tick - v->note_tick < PE_VIEWER_NOTE_TICKS ? v->note : NULL;
}

static void pe_viewer_say_anim(PeViewer *v) {
    char line[48];
    int count = 1;
    int row = -1;
    const int index = pe_stage_anim(&v->stage, &count, &row);
    snprintf(line, sizeof line, "%s %d / %d", pe_l10n_ui("Animation"), index + 1, count);
    pe_viewer_note(v, line);
    pe_log("viewer", "animation %d / %d (row %d)", index + 1, count, row);   /* the harness reads this */
}

int pe_viewer_input_fullscreen(PeViewer *v, unsigned int buttons) {
    if (!v->stage.fullscreen || !(buttons & (PE_MENU_CIRCLE | PE_MENU_CROSS | PE_VIEWER_TRIANGLE))) return 0;
    pe_stage_fullscreen(&v->stage, 0);
    Menu_PlayCancelSound();
    return 1;
}

int pe_viewer_input(PeViewer *v, unsigned int buttons, int can_view) {
    const int once = !(buttons & PE_VIEWER_REPEAT);
    if (buttons & PE_VIEWER_TRIANGLE) {
        if (!can_view) { Menu_PlayErrorSound(); return 1; }
        pe_stage_fullscreen(&v->stage, 1);
        Menu_PlayConfirmSound();
        return 1;
    }
    if (buttons & (PE_VIEWER_LEFT | PE_VIEWER_RIGHT)) return 1;   /* turned as it draws (held state) */
    if (buttons & (PE_VIEWER_L2 | PE_VIEWER_R2)) {
        int count = 1;
        const int index = pe_stage_anim(&v->stage, &count, NULL);
        if (count < 2 || !v->stage.model) { if (once) Menu_PlayErrorSound(); return 1; }
        pe_stage_set_anim(&v->stage, index + ((buttons & PE_VIEWER_R2) ? 1 : -1));
        pe_viewer_say_anim(v);
        Menu_PlayMoveSound();
        return 1;
    }
    if ((buttons & PE_VIEWER_SQUARE) && once) {
        v->paused = !v->paused;
        pe_viewer_note(v, pe_l10n_ui(v->paused ? "Paused" : "Playing"));
        Menu_PlayMoveSound();
        return 1;
    }
    if ((buttons & PE_VIEWER_START) && once) {
        pe_stage_reset_yaw(&v->stage);
        pe_viewer_note(v, pe_l10n_ui("Front view"));
        Menu_PlayMoveSound();
        return 1;
    }
    return v->stage.fullscreen && (buttons & ~PE_VIEWER_REPEAT);   /* nothing acts behind the picture */
}

static int pe_viewer_anims(const PeViewer *v) {
    int count = 1;
    if (v->stage.model) pe_stage_anim(&v->stage, &count, NULL);
    return count;
}

int pe_viewer_help_pages(const PeViewer *v, int l2r2_in_box) {
    return 2 + (pe_viewer_anims(v) > 1 && (v->stage.fullscreen || l2r2_in_box));
}

void pe_viewer_help(const PeViewer *v, int l2r2_in_box, int page, char *out, size_t size) {
    (void)l2r2_in_box;
    if (page == 0)
        snprintf(out, size, "%s", pe_l10n_ui(v->stage.fullscreen ? "Left Right: Turn   Triangle: Back" : "Left Right: Turn   Triangle: View"));
    else if (page == 1) snprintf(out, size, "%s", pe_l10n_ui("Square: Pause   Start: Front view"));
    else {
        int count = 1;
        const int index = pe_stage_anim(&v->stage, &count, NULL);
        snprintf(out, size, "%s   %d / %d", pe_l10n_ui("L2 R2: Animation"), index + 1, count);
    }
}
