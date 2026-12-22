#ifndef RE2_TRACE_H
#define RE2_TRACE_H
/* The state of RE2's room scripts around one frame, as tests/pe_re_route_trace.c records it from RE-Play and
 * tools/re2_trace/oracle.c gives it to the standalone RE2 port. Positions in a script are offsets into the
 * room file. Written and read on the same computer: native byte order.
 *
 * File: "RE2TRC01", then records: a RtHead, then
 *   RT_ROOM   the room file (size bytes)
 *   RT_ENTER  the state before and after the room's first run of its scripts, each as changes
 *   RT_TICK   the same for one frame
 * "Changes" are against the last state written (all zero at the start): a uint32_t count, then each as
 * uint32_t offset, uint32_t length, the bytes. */
#include <stdint.h>

#define RT_MAGIC "RE2TRC01"
enum { RT_ROOM = 1, RT_ENTER, RT_TICK };
enum { RT_TASKS = 10, RT_WORKS = 64, RT_MEMBERS = 44, RT_GROUPS = 40, RT_VARS = 36, RT_AOTS = 32 };

typedef struct { uint32_t kind, stage, room, size, tick; } RtHead;

typedef struct {
    int32_t status, sub, work, sp, routine0;      /* sp: pS_SP counted from Stack[0][0] */
    int32_t ifel[4], loop[4], loop_if[4][4];
    uint32_t pc, ret[4], stack[4][8], lstack[4][4], lbreak[4][4];
    int32_t lcnt[4][4], spd[12];
    uint32_t r_no_bak;
} RtTask;

typedef struct {
    uint32_t flags[RT_GROUPS][8];                 /* RE2's own words: script bit n is 0x80000000 >> (n & 31) */
    int32_t vars[RT_VARS];                        /* SaveData from F_atari on */
    int32_t works[RT_WORKS][RT_MEMBERS];
    RtTask task[RT_TASKS];
    uint32_t aot[RT_AOTS];                        /* each zone id's command, 0 none */
    uint32_t random_base, key, key_trg;
    int32_t cut_old, poisoned;
    int32_t equipped_count;                       /* -1: the host can't say */
    uint8_t has[256];                             /* the items in the pocket */
} RtState;
#endif
