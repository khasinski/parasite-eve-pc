#include "pe_frame_cost_host.h"

#include "pe_frame_cost.h"
#include "pe_mod_host.h"

static PeCostMeter s_meter;
static uint32_t s_place_serial;
static int s_installed;

static void report(void) {
    char text[512];
    if (!s_meter.frames) return;
    pe_cost_meter_report(&s_meter, text, sizeof text);
    pe_mod_log(NULL, "%s", text);
}

static void new_scene(const char *place) {
    report();
    pe_cost_meter_scene(&s_meter, place);
}

static int on_frame_drawn(void *ctx, void *user) {
    uint32_t counts[PE_COST_KINDS], serial;
    const char *place = pe_cost_place_get(&serial);
    (void)ctx; (void)user;
    pe_cost_take(counts);                          /* this frame's, before any line of ours adds to them */
    if (serial != s_place_serial) {
        s_place_serial = serial;
        new_scene(place);
    }
    const uint32_t told = pe_cost_meter_frame(&s_meter, counts);
    for (int k = 0; k < PE_COST_KINDS; k++)
        if (told & 1u << k) {
            char text[160];
            pe_cost_meter_churn_line(&s_meter, k, text, sizeof text);
            pe_mod_log(NULL, "%s", text);
        }
    return 0;
}

static int on_scene_end(void *ctx, void *user) {
    (void)ctx; (void)user;
    new_scene(s_meter.place);                      /* the same place may go on in the next scene */
    return 0;
}

void pe_frame_cost_host_install(void) {
    uint32_t drop[PE_COST_KINDS];
    if (s_installed) return;
    s_installed = 1;
    pe_cost_meter_init(&s_meter, NULL);
    pe_cost_take(drop);                            /* what start-up cost isn't a frame's */
    pe_cost_place_get(&s_place_serial);
    pe_hook_add(PE_HOOK_FRAME_DRAWN, on_frame_drawn, NULL, PE_PRIORITY_LATE, NULL);
    pe_hook_add(PE_HOOK_SCENE_END, on_scene_end, NULL, PE_PRIORITY_LATE, NULL);
}

void pe_frame_cost_host_shutdown(void) {
    if (s_installed) report();
    s_installed = 0;
    pe_cost_meter_init(&s_meter, NULL);
}
