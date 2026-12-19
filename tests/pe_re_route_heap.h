/* Memory the scripted run (tests/pe_re_route_test.c) keeps as it goes, room by room. A leak checker sees
 * only memory nothing points at any more when the program ends; memory that is still pointed at but grows
 * every time a room is played (a list that is added to and never cut, a buffer made again on each entry)
 * shows here instead. Game-neutral: it only sees room keys and how much of the heap is in use. */
#ifndef PE_RE_ROUTE_HEAP_H
#define PE_RE_ROUTE_HEAP_H

#include <stddef.h>
#include <stdio.h>

/* Bytes of the heap in use now, or 0 where this C library can't say (or a leak checker took malloc) */
size_t pe_re_heap_in_use(void);

/* A run starts: nothing seen yet; `before` is pe_re_heap_in_use() from before the session started. */
void pe_re_heap_begin(size_t before);
/* One frame in room `key` (0..PE_RE_HEAP_ROOMS-1): a new room since the last frame is an entry. */
#define PE_RE_HEAP_ROOMS 2048
void pe_re_heap_frame(int key);
/* An entry to room `key` with `bytes` in use (the frame hook's own step; the self-check uses it too). */
void pe_re_heap_enter(int key, size_t bytes);

/* Rooms entered at least 3 times whose memory at entry went up on every one of them, by `at_least`
 * bytes in all: the most first, at most `max` written to `rooms` (and their growth to `grew`). */
int pe_re_heap_growing(size_t at_least, int *rooms, size_t *grew, int max);

/* The growing rooms, and what the session left in use after it ended (`after`, read after
 * pe_re_session_end), to `out`. Returns 1 when either looks like a leak. */
int pe_re_heap_report(FILE *out, size_t after, const char *(*room_name)(int key, char *out, size_t n));

/* The growth finder on made-up rooms; 0 when it works. */
int pe_re_heap_self_check(void);

#endif
