/* What a scripted run (tests/pe_re_route_test.c) met, room by room: the script commands that ran and
 * what was drawn there, and the few rooms that between them show all of it (a first playtest's list).
 * Game-neutral: commands by opcode (pe_re_scd_met), drawn things from the scene-object list each
 * game's rules build (pe_re_objects.h). */
#ifndef PE_RE_ROUTE_COVER_H
#define PE_RE_ROUTE_COVER_H

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#include "pe_re_session.h"

/* Features: opcodes 0..255, then what was drawn */
enum {
    PE_RE_COVER_OBJECTS = 256,     /* scene objects shown */
    PE_RE_COVER_BLEND,             /* one drawn see-through */
    PE_RE_COVER_WATER,             /* a surface of cells (water) */
    PE_RE_COVER_PARTED,            /* the surface parted round someone wading */
    PE_RE_COVER_COLOURS,           /* a colour change */
    PE_RE_COVER_TEXELS,            /* a texture change */
    PE_RE_COVER_MIRROR,            /* a mirror */
    PE_RE_COVER_FEATURES
};
#define PE_RE_COVER_WORDS ((PE_RE_COVER_FEATURES + 31) / 32)
#define PE_RE_COVER_ROOMS 2048     /* stage << 8 | room */

/* A run starts: nothing met yet. `name` names an opcode for the report (may be NULL). */
void pe_re_cover_begin(const char *(*name)(unsigned op));
/* One frame played in room `key`: the commands met since the last frame, and what shows now. */
void pe_re_cover_frame(PeReSession *s, int key);
/* Note feature `f` in room `key` (the frame hook's own step; tests use it too). */
void pe_re_cover_note(int key, unsigned f);

/* The rooms that between them have every feature any room has, picked greedily (the room adding the
 * most first; on a tie the one reached first), returned in the order they were reached. `has` is
 * indexed by room key, `order` gives each room's place in the run (0: not reached). Returns how
 * many were written to `picked` (at most `max`). */
int pe_re_cover_pick(const uint32_t (*has)[PE_RE_COVER_WORDS], const int *order, int rooms, int *picked, int max);

/* Totals, the picked rooms and what each adds, to `out`; the picked rooms also to `path` when set,
 * one a line: the room, a tab, what it adds. */
void pe_re_cover_report(FILE *out, const char *path, const char *(*room_name)(int key, char *out, size_t n));

/* The picker on made-up rooms; 0 when it works. */
int pe_re_cover_self_check(void);

#endif
