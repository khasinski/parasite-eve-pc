#ifndef PE_VIEWER_H
#define PE_VIEWER_H

/* A model viewer for a menu screen (the Bestiary, the Wardrobe): the stage on show and its presenter
 * slot, pause, the standard viewer buttons, and the watchdog that hides the picture once the screen
 * stops drawing (a battle, a closed menu). The screen keeps what is its own: lists, groups, panels,
 * its Cross and Select, which model to show. Layers: pe_model (data) -> pe_model_view (pose and
 * raster) -> pe_model_stage (picture and presenter) -> pe_viewer (controls) -> the screens. */

#include "pe_model_stage.h"

#define PE_VIEWER_PICTURE 128     /* largest model picture in the box */
#define PE_VIEWER_TURN    96      /* Left / Right: one press's turn (4096 a turn) */
/* The menu's button bits the viewer reads (Circle and Cross: pe_main_menu.h). */
#define PE_VIEWER_LEFT     0x8000u
#define PE_VIEWER_RIGHT    0x2000u
#define PE_VIEWER_TRIANGLE 0x10u
#define PE_VIEWER_SQUARE   0x80u
#define PE_VIEWER_REPEAT   0x20000u    /* a held button's repeat */

typedef struct PeViewer {
    PeModelStage stage;
    int paused;                   /* Square */
    int tick, drawn_tick;
} PeViewer;

void pe_viewer_init(PeViewer *v, int slot, uint32_t box_rgb);
/* The box inside the screen's model panel: the picture at most PE_VIEWER_PICTURE square, centred. */
void pe_viewer_place(PeViewer *v, int x, int y, int w, int h);
/* What to show (NULL: an empty box); see pe_stage_show. */
int pe_viewer_show(PeViewer *v, const PeModelSource *src, int silhouette);
/* The screen drew this menu frame (call even when it then hides the picture, e.g. under a Yes / No). */
void pe_viewer_drawn(PeViewer *v);
/* Draw the picture, paused or running. */
void pe_viewer_draw(PeViewer *v);
void pe_viewer_hide(PeViewer *v);
/* Each game frame. With something shown and the screen not drawn for 2 frames, the picture is hidden
 * and this returns 1 (the screen then forgets what it showed). */
int pe_viewer_frame(PeViewer *v, int showing);

/* Buttons, as the menu delivers them. Full screen first: there, Circle, Cross and Triangle go back
 * (1: handled). Call before the screen's own buttons. */
int pe_viewer_input_fullscreen(PeViewer *v, unsigned int buttons);
/* Then, after the screen's own: Triangle full screen (when can_view, else an error sound),
 * Left / Right turn, Square pause. 1 if handled. */
int pe_viewer_input(PeViewer *v, unsigned int buttons, int can_view);

#endif
