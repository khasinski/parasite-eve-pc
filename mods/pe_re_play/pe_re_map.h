#ifndef PE_RE_MAP_H
#define PE_RE_MAP_H
/* RE2's map screen (ST_SUB00.C St_disp_map): which map page a room is on, the rooms drawn on it and in
 * which of their colours, and the picture put together from the imported pages. The room table is the
 * player's own (PE_IMP_EXE_MAPR), as are the locked doors' marks (PE_IMP_EXE_MAPK), the pages "re2:maps/all" with the status screen's palettes, the player's
 * arrow "re2:maps/marks". Host-free. */
#include <stdint.h>

#include "pe_re_session.h"

#define PE_RE_MAP_PAGES 20
#define PE_RE_MAP_PIECES 32                    /* the most on a page: 18 rooms, two labels, 6 locked doors */
#define PE_RE_MAP_WIDE 320
#define PE_RE_MAP_TALL 240

/* One cut of the page, w x h at (u, v), put at (x, y) of the 320 x 240 screen in palette `pal` of the
 * record's PALS. */
typedef struct { uint8_t u, v, w, h, pal, now, left, key; int16_t x, y; } PeReMapPiece;   /* left: items were left
                                                * there; key: a locked door's mark, the item it was found to need */

typedef struct {
    uint8_t on;                                /* a map to draw */
    uint8_t page, picture;                     /* Map_no; its picture in maps/all */
    uint8_t up, down;                          /* the page a floor up or down, once opened; 0: none */
    uint8_t count, locks;                      /* pieces; how many of them are locked doors' marks */
    uint8_t arrow, heading;                    /* the player is on this page, facing heading (0 right, 2 down) */
    int16_t arrow_x, arrow_y;                  /* its 12 x 12 arrow's corner */
    PeReMapPiece piece[PE_RE_MAP_PIECES];      /* in drawing order */
} PeReMapView;

/* Check_map_no: the page the player's room is on (it depends on the floor and the story for some). */
int pe_re_map_page(const PeReSession *s);
/* Check_room_no: a room's place in a page's room list, or past its end when it isn't on it. */
unsigned pe_re_map_room(unsigned page, unsigned room);
/* Page `page` as the map screen shows it now (-1: the player's). 0, or -1 (`out` off) when the session's
 * game has no map table or no such page. */
int pe_re_map_view(const PeReSession *s, int page, PeReMapView *out);

/* The player was told door lock `lock_id` needs `item`: its mark on the map names it from now on. RE-Play's own,
 * kept in the upper half of Key_flg's group (31), 64 bits in the game: four for each mark. Nothing for a
 * lock without a mark, or before the marks are imported. */
void pe_re_map_learn_key(PeReSession *s, unsigned lock_id, unsigned item);

/* The picture of a view, kept until another is asked for: RGBA, cut to what it shows. */
typedef struct {
    int looked;                                /* the records were looked for */
    PeImpRoomLogic *pages;
    uint8_t *marks;                            /* the arrows, 256 wide */
    unsigned marks_w, marks_h;
    PeReMapView view;
    uint8_t *rgba;
    int w, h, x0, y0;                          /* its size, and where its corner is on the 320 x 240 screen */
} PeReMapArt;

int pe_re_map_art_there(const char *store);    /* the map's pictures are imported */
/* NULL when they aren't. */
const uint8_t *pe_re_map_art(PeReMapArt *a, const char *store, const PeReMapView *v, int *w, int *h);
void pe_re_map_art_clear(PeReMapArt *a);

#endif
