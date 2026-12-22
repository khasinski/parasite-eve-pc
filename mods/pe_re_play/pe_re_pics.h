#ifndef PE_RE_PICS_H
#define PE_RE_PICS_H
/* Pictures of one imported Pictures record, decoded as they are asked for and kept until cleared: what a
 * menu draws (item icons, maps). A record that isn't there is looked for once, not every frame. Another
 * record replaces the one held, so the memory is one record's. Host-free. */
#include <stdint.h>

#include "pe_imp_logic.h"

#define PE_RE_PICS_MAX 256
#define PE_RE_PICS_ID 64

typedef struct {
    char asset[PE_RE_PICS_ID];           /* the record held or found missing; empty: none yet */
    PeImpRoomLogic *record;
    struct { uint8_t *rgba; uint16_t w, h; uint8_t bad; } pic[PE_RE_PICS_MAX];
} PeRePics;

/* Picture `index` of `asset` in the import folder `store` as RGBA, alpha 0 where the game's is see-through.
 * NULL: no such record or picture. Valid until pe_re_pics_clear or another asset is asked for. */
const uint8_t *pe_re_pics_get(PeRePics *p, const char *store, const char *asset, int index, unsigned *w, unsigned *h);
/* Lets go of every decoded picture but these two (-1: none); the record stays. */
void pe_re_pics_keep(PeRePics *p, int a, int b);
void pe_re_pics_clear(PeRePics *p);

#endif
