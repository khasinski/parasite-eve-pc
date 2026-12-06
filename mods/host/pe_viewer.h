#ifndef PE_VIEWER_H
#define PE_VIEWER_H

/* A model viewer for a menu screen (the Bestiary, the Wardrobe): the stage on show and its presenter
 * slot, pause, the standard viewer buttons, the title bar's notes and help pages for them, and the
 * watchdog that hides the picture once the screen stops drawing (a battle, a closed menu). The screen
 * keeps what is its own: lists, groups, panels, its Cross and Select, which model to show. Layers:
 * pe_model (data) -> pe_model_view (pose and raster) -> pe_model_stage (picture and presenter) ->
 * pe_viewer (controls) -> the screens.
 *
 * The standard buttons, the same on both screens:
 *   Left / Right   turn, smoothly while held (from the held pad state, not the menu's repeat)
 *   L2 / R2        previous / next animation (a screen may keep them for itself in the box)
 *   Square         pause
 *   Start          reset the view: face front, turning slowly by itself again
 *   Triangle       full screen; in full screen Triangle, Cross and Circle go back to the box
 * Full screen starts below the title bar, so a note ("Animation 3 / 8", an item's name) stays
 * readable. */

#include <stddef.h>
#include "pe_model_stage.h"
#include "pe_mod_state.h"

#define PE_VIEWER_PICTURE    128     /* largest model picture in the box */
#define PE_VIEWER_TURN_FRAME 40      /* held Left / Right: turn a menu frame (4096 a turn; the menu draws 30 a second: about 105 degrees a second) */
#define PE_VIEWER_NOTE_TICKS 150     /* a note stays in the title bar this long */
/* The menu's button bits the viewer reads (Circle and Cross: pe_main_menu.h). */
#define PE_VIEWER_L2       0x1u
#define PE_VIEWER_R2       0x2u
#define PE_VIEWER_TRIANGLE 0x10u
#define PE_VIEWER_SQUARE   0x80u
#define PE_VIEWER_START    0x800u
#define PE_VIEWER_RIGHT    0x2000u
#define PE_VIEWER_LEFT     0x8000u
#define PE_VIEWER_REPEAT   0x20000u    /* a held button's repeat */

typedef struct PeViewer {
    PeModelStage stage;
    int paused;                   /* Square */
    int tick, drawn_tick;
    int note_tick;
    char note[96];
} PeViewer;

void pe_viewer_init(PeViewer *v, int slot, uint32_t box_rgb);
/* The box inside the screen's model panel: the picture at most PE_VIEWER_PICTURE square, centred.
 * top: the first line under the title bar, where full screen starts. */
void pe_viewer_place(PeViewer *v, int x, int y, int w, int h, int top);
/* What to show (NULL: an empty box); see pe_stage_show. A new model starts at its idle. */
int pe_viewer_show(PeViewer *v, const PeModelSource *src, int silhouette);
/* The screen drew this menu frame (call even when it then hides the picture, e.g. under a Yes / No). */
void pe_viewer_drawn(PeViewer *v);
/* Draw the picture, paused or running, turned by a held Left / Right. */
void pe_viewer_draw(PeViewer *v);
void pe_viewer_hide(PeViewer *v);
void pe_viewer_fullscreen(PeViewer *v, int on);
/* Each game frame. With something shown and the screen not drawn for 2 frames, the picture is hidden
 * and this returns 1 (the screen then forgets what it showed). */
int pe_viewer_frame(PeViewer *v, int showing);

/* Buttons, as the menu delivers them. Full screen first: there, Circle, Cross and Triangle go back
 * (1: handled). Call before the screen's own buttons. */
int pe_viewer_input_fullscreen(PeViewer *v, unsigned int buttons);
/* Then, after the screen's own: Triangle full screen (when can_view, else an error sound), Left /
 * Right (taken: the turn comes from the held pad state as the picture draws), L2 / R2 animation,
 * Square pause, Start reset view. In full screen every other button is taken too, so nothing acts
 * unseen behind the picture. 1 if handled. */
int pe_viewer_input(PeViewer *v, unsigned int buttons, int can_view);

/* The title bar. A note: a change just made, said for PE_VIEWER_NOTE_TICKS (the screen's own notes go
 * through here too). pe_viewer_note_text: the note while it's fresh, else NULL. */
void pe_viewer_note(PeViewer *v, const char *text);
const char *pe_viewer_note_text(const PeViewer *v);
/* The viewer's help pages for what's on show: how many, and page k (translated).
 * L2 R2 is listed when the model has more than one animation, and in the box only if l2r2_in_box
 * (the screen hasn't kept them for itself there). */
int pe_viewer_help_pages(const PeViewer *v, int l2r2_in_box);
void pe_viewer_help(const PeViewer *v, int l2r2_in_box, int page, char *out, size_t size);

/* For a screen's live-state provider (pe_mod_state.h): the viewer as an object under key. Reads
 * only. shown, has_model, fullscreen, paused, manual (turned by hand), yaw (0-4095), silhouette,
 * anim (0 = the idle), anim_count, anim_row (the model's row id, -1 for none), note (or null). */
void pe_viewer_state(PeStateWriter *w, const char *key, const PeViewer *v);

/* Fit game-encoded text (G_END-terminated, in a buffer of size bytes) to width pixels: whole
 * glyphs only, an extended glyph's four bytes kept together, "..." where it was cut (by the
 * width or by size). A half glyph at
 * the end (a pack's text cut short by the encoder) is dropped first. Returns text. */
#define PE_VIEWER_TITLE_WIDTH 278   /* a menu title bar, left of the clock */
unsigned char *pe_viewer_fit(unsigned char *text, unsigned size, int width);

#endif
