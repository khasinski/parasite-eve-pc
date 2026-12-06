/* A model viewer for a menu screen (pe_viewer.h). */
#include "pe_viewer.h"

#include "pe_main_menu.h"
#include "pe1/menu_sound.h"

void pe_viewer_init(PeViewer *v, int slot, uint32_t box_rgb) {
    pe_stage_init(&v->stage, slot, box_rgb);
    v->paused = 0;
    v->tick = v->drawn_tick = 0;
}

void pe_viewer_place(PeViewer *v, int x, int y, int w, int h) {
    if (w > PE_VIEWER_PICTURE) x += (w - PE_VIEWER_PICTURE) / 2, w = PE_VIEWER_PICTURE;
    if (h > PE_VIEWER_PICTURE) y += (h - PE_VIEWER_PICTURE) / 2, h = PE_VIEWER_PICTURE;
    pe_stage_place(&v->stage, x, y, w, h);
}

int pe_viewer_show(PeViewer *v, const PeModelSource *src, int silhouette) {
    return pe_stage_show(&v->stage, src, silhouette);
}

void pe_viewer_drawn(PeViewer *v) { v->drawn_tick = v->tick; }

void pe_viewer_draw(PeViewer *v) {
    pe_stage_pause(&v->stage, v->paused);
    pe_stage_draw(&v->stage);
}

void pe_viewer_hide(PeViewer *v) { pe_stage_hide(&v->stage); }

int pe_viewer_frame(PeViewer *v, int showing) {
    ++v->tick;
    if (!showing || v->tick - v->drawn_tick <= 2) return 0;
    pe_stage_hide(&v->stage);
    return 1;
}

int pe_viewer_input_fullscreen(PeViewer *v, unsigned int buttons) {
    if (!v->stage.fullscreen || !(buttons & (PE_MENU_CIRCLE | PE_MENU_CROSS | PE_VIEWER_TRIANGLE))) return 0;
    pe_stage_fullscreen(&v->stage, 0);
    Menu_PlayCancelSound();
    return 1;
}

int pe_viewer_input(PeViewer *v, unsigned int buttons, int can_view) {
    if (buttons & PE_VIEWER_TRIANGLE) {
        if (!can_view) { Menu_PlayErrorSound(); return 1; }
        pe_stage_fullscreen(&v->stage, 1);
        Menu_PlayConfirmSound();
        return 1;
    }
    if (buttons & (PE_VIEWER_LEFT | PE_VIEWER_RIGHT)) {
        pe_stage_turn(&v->stage, (buttons & PE_VIEWER_RIGHT) ? PE_VIEWER_TURN : -PE_VIEWER_TURN);
        return 1;
    }
    if ((buttons & PE_VIEWER_SQUARE) && !(buttons & PE_VIEWER_REPEAT)) {
        v->paused = !v->paused;
        Menu_PlayMoveSound();
        return 1;
    }
    return 0;
}
