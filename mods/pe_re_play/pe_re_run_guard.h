/* pe_re_run_guard.h - how long one script task may run before it yields. Game-neutral.
 *
 * The games RE-Play plays run each script task until the task yields (a sleep, a wait, the end of the
 * frame's event), with no limit: RE2's Sce_scheduler_main has none, and its loops (For, While, Do)
 * hand back "go on", so a 255-step loop finishes inside one frame. So a script runner here does the
 * same, and keeps no pacing budget: a budget that paused a task part way through a loop ran the loop
 * over several frames, which the game never does (1-03's two 255-step loops, and later tasks losing
 * their frame when an earlier one used the shared budget up).
 *
 * The guard catches only a task that never yields, which would hang the original machine for good. Its
 * limit is many times what any shipped script runs between two yields: the scripted runs over every
 * room record the longest run (PeReRunGuard.longest) and check that it stays below a quarter of the
 * limit, so a real room can't reach it. A task that reaches it is taken as stuck: it is ended, counted,
 * and where it stood is kept, so the report can name the loop, and it costs that frame only. */
#ifndef PE_RE_RUN_GUARD_H
#define PE_RE_RUN_GUARD_H

#include <stdint.h>

#define PE_RE_RUN_LIMIT (1u << 18)                /* commands a task may run between two yields */

typedef struct {
    uint32_t limit;                               /* 0: PE_RE_RUN_LIMIT */
    uint32_t ran;                                 /* commands since this task last yielded */
    uint32_t longest;                             /* the most any task ran between yields */
} PeReRunGuard;

/* A task's turn starts: nothing run yet. */
static inline void pe_re_run_start(PeReRunGuard *g) { g->ran = 0; }

/* One more command: 1 while the task may run it, 0 once it has run the limit without yielding. */
static inline int pe_re_run_step(PeReRunGuard *g) {
    const uint32_t limit = g->limit ? g->limit : PE_RE_RUN_LIMIT;
    if (g->ran >= limit) return 0;
    if (++g->ran > g->longest) g->longest = g->ran;
    return 1;
}

/* Whether a measured longest run leaves the guard its margin (a quarter of the limit), for checks. */
static inline int pe_re_run_margin_ok(uint32_t longest, uint32_t limit) {
    return longest <= (limit ? limit : PE_RE_RUN_LIMIT) / 4;
}

#endif
