/* Game speed requests from mods (pe_speed.h). */
#include <stddef.h>
#include "pe_mod_host.h"
#include "pe_speed.h"

#define PE_SPEED_MAX_REQUESTS 8

static struct {
    unsigned factor;   /* 0: not asking */
    int renewed;       /* asked again since the last field frame's check */
} s_requests[PE_SPEED_MAX_REQUESTS];
static int s_count;
static unsigned s_most = 1, s_told = 1;
static void (*s_changed)(void);

unsigned pe_speed_wanted(void) {
    unsigned best = 1;
    int i;
    for (i = 0; i < s_count; ++i)
        if (s_requests[i].factor > best) best = s_requests[i].factor;
    return best < s_most ? best : s_most;
}

static void pe_speed_tell(void) {
    const unsigned now = pe_speed_wanted();
    pe_speed_label(now);   /* before the check: pe_speed_clear() leaves the label to the next frame */
    if (now == s_told) return;
    s_told = now;
    if (s_changed) s_changed();
}

/* Once per field frame. Before or after the mods' own handlers makes no difference: a request
 * renewed every frame is always renewed between two checks. */
static int pe_speed_on_frame(void *ctx, void *user) {
    int i;
    (void)ctx; (void)user;
    for (i = 0; i < s_count; ++i) {
        if (!s_requests[i].renewed) s_requests[i].factor = 0;
        s_requests[i].renewed = 0;
    }
    pe_speed_tell();
    return 0;
}

static int pe_speed_on_scene_end(void *ctx, void *user) {
    int i;
    (void)ctx; (void)user;
    for (i = 0; i < s_count; ++i) s_requests[i].factor = 0;
    pe_speed_tell();
    return 0;
}

int pe_speed_open(const char *name) {
    if (!name || !name[0] || s_count >= PE_SPEED_MAX_REQUESTS) return -1;
    if (s_count == 0) {   /* the host's own handlers: they go on when the asking mod is stopped */
        if (pe_hook_add(PE_HOOK_FRAME, pe_speed_on_frame, NULL, PE_PRIORITY_EARLY, "speed") ||
            pe_hook_add(PE_HOOK_SCENE_END, pe_speed_on_scene_end, NULL, PE_PRIORITY_EARLY, "speed"))
            return -1;
    }
    return s_count++;
}

void pe_speed_want(int id, unsigned factor) {
    if (id < 0 || id >= s_count) return;
    s_requests[id].factor = factor > 1 ? factor : 0;
    s_requests[id].renewed = 1;
    pe_speed_tell();
}

void pe_speed_bind(void (*changed)(void), unsigned most) {
    s_changed = changed;
    s_most = most ? most : 1;
    s_told = pe_speed_wanted();
}

void pe_speed_clear(void) {
    int i;
    for (i = 0; i < s_count; ++i) s_requests[i].factor = 0;
    s_told = 1;
}
