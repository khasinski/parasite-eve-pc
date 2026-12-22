#ifndef PE_RE_UI_DRAW_H
#define PE_RE_UI_DRAW_H
/* RE-Play's menus drawn into a picture (pe_re_menu.h frames, mods/host/ui): no game state, so a test can
 * draw them without a window. pe_re_ui_pe1.c puts the picture on screen. */
#include "../../pe_re_menu.h"
#include "../../pe_re_pics.h"
#include "ui/pe_ui.h"

typedef struct {
    const char *store;                   /* the import folder; NULL: no pictures */
    PeRePics *icons;                     /* the caller's, cleared when the menu closes */
    PeRePics *docs;                      /* the same for readable files */
    PeReMapArt *map;                     /* the same for the map; NULL: rows only */
    unsigned life, life_max;             /* the player's, shown on the status screen; max 0: not */
} PeReUiDraw;

void pe_re_ui_panel_frame(PeSurface *s, int w, int h, float rad, PeColor bg, PeColor border);
/* `f` as a pw x ph panel, sizes scaled by sc (1 at a 540-line window). */
void pe_re_ui_draw(PeSurface *s, const PeReUiFrame *f, int pw, int ph, float sc, const PeReUiDraw *d);

/* A subtitle for a window `win_w` wide, wrapped to at most three lines on a dark strip, into `s` (its w and h
 * then say the size). 0 when there is no font or memory. */
int pe_re_ui_draw_caption(PeSurface *s, const char *text, int win_w, float sc);

#endif
