/* Visual NYPD armory door overlay (15-bit RGB5551 POLY_FT4) + doorway sparkle cue
 * rendered on PE_HOOK_FIELD_FOREGROUND in Wayne's Weapons Storage (M052 / M108). */
#ifndef PE_PRECINCT_DOOR_H
#define PE_PRECINCT_DOOR_H

#include "pe_precinct_rooms.h"

/* Upload the 15-bit NYPD steel armory door texture to spare VRAM (zero CLUT conflict).
 * `day3_alert` tints the door's status indicator amber/red on Day 3. */
void pe_precinct_door_upload(int day3_alert);

/* Draw the 3D-projected visual door quad (bucket 4094, behind Aya) and optional
 * doorway sparkle cue (bucket 3) for the active room. */
void pe_precinct_door_draw(const PePrecinctDoor *door, void *ordering, int slot,
                           int draw_door, int draw_sparkle, int day3_alert);

#endif
