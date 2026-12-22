/* What each frame costs (mods/host/pe_frame_cost.c) and its log (pe_frame_cost_host.c): the meter keeps a
 * scene's worst frame, tells churn once a kind a scene when a cost comes back past its rule, starts again
 * with each scene or named place, and never tells uploads or draw waits; the host reads the counts once a
 * drawn frame. Fake hooks and counters; the real meter and host. */
#include <assert.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include "pe_frame_cost.h"
#include "pe_frame_cost_host.h"
#include "pe_mod_host.h"

/* ---- fakes: hooks, the log, the core's counters ---- */
static PeHookFn s_hook[PE_HOOK_COUNT];
static char s_log[16][600];
static int s_logged;
static uint32_t s_cost[PE_COST_KINDS];
static char s_place[48];
static uint32_t s_serial;

int pe_hook_add(int id, PeHookFn fn, void *user, int priority, const char *mod) {
    (void)user; (void)priority; (void)mod;
    assert(id >= 0 && id < PE_HOOK_COUNT && !s_hook[id]);
    s_hook[id] = fn;
    return 0;
}
void pe_mod_log(const char *mod, const char *format, ...) {
    va_list args;
    (void)mod;
    va_start(args, format);
    vsnprintf(s_log[s_logged & 15], sizeof s_log[0], format, args);
    va_end(args);
    ++s_logged;
    pe_cost_note(PE_COST_LOG_WRITE, 1);              /* as the real log does */
}
void pe_cost_note(int kind, uint32_t n) { if (kind >= 0 && kind < PE_COST_KINDS) s_cost[kind] += n; }
void pe_cost_take(uint32_t out[PE_COST_KINDS]) { memcpy(out, s_cost, sizeof s_cost), memset(s_cost, 0, sizeof s_cost); }
void pe_cost_place(const char *name) { snprintf(s_place, sizeof s_place, "%s", name), ++s_serial; }
const char *pe_cost_place_get(uint32_t *serial) { if (serial) *serial = s_serial; return s_place; }

static const char *last_log(void) { return s_logged ? s_log[(s_logged - 1) & 15] : ""; }
static int logged_with(const char *text) {
    for (int i = 0; i < 16 && i < s_logged; i++) if (strstr(s_log[(s_logged - 1 - i) & 15], text)) return 1;
    return 0;
}

static uint32_t frame(PeCostMeter *m, int kind, uint32_t n) {
    uint32_t c[PE_COST_KINDS] = {0};
    if (kind >= 0) c[kind] = n;
    return pe_cost_meter_frame(m, c);
}

/* ---- the meter ---- */

static void test_worst_frame(void) {
    PeCostMeter m;
    pe_cost_meter_init(&m, NULL);
    pe_cost_meter_scene(&m, "1-01");
    frame(&m, PE_COST_UPLOAD, 3);
    frame(&m, PE_COST_UPLOAD, 9);
    frame(&m, -1, 0);
    frame(&m, PE_COST_UPLOAD, 2);
    assert(m.frames == 4);
    assert(m.count[PE_COST_UPLOAD].total == 14 && m.count[PE_COST_UPLOAD].worst == 9);
    assert(m.count[PE_COST_UPLOAD].worst_at == 1 && m.count[PE_COST_UPLOAD].longest == 2);
    char text[600];
    pe_cost_meter_report(&m, text, sizeof text);
    assert(strstr(text, "frame cost in 1-01: 4 frames"));
    assert(strstr(text, "texture uploads 9 (frame 1)"));
    assert(strstr(text, "churn: none"));
    /* a short buffer is cut, never overrun */
    char small[20];
    memset(small, 'x', sizeof small);
    assert(pe_cost_meter_report(&m, small, sizeof small) == sizeof small - 1 && small[sizeof small - 1] == 0);
}

static void test_churn_told_once(void) {
    PeCostMeter m;
    pe_cost_meter_init(&m, NULL);
    pe_cost_meter_scene(&m, "2-04");
    /* a hold every frame: told on the 8th frame running, and only then */
    for (int f = 0; f < 7; f++) assert(!frame(&m, PE_COST_TEX_HOLD, 1));
    assert(frame(&m, PE_COST_TEX_HOLD, 1) == 1u << PE_COST_TEX_HOLD);
    for (int f = 0; f < 40; f++) assert(!frame(&m, PE_COST_TEX_HOLD, 1));
    char line[160];
    pe_cost_meter_churn_line(&m, PE_COST_TEX_HOLD, line, sizeof line);
    assert(!strcmp(line, "frame cost: texture holds every frame for 48 frames in 2-04"));
    /* a break resets the run: 7 then a gap then 7 is never churn */
    pe_cost_meter_scene(&m, "2-05");
    for (int round = 0; round < 3; round++) {
        for (int f = 0; f < 7; f++) assert(!frame(&m, PE_COST_TEX_DROP, 1));
        assert(!frame(&m, -1, 0));
    }
    /* a new scene tells again, and churned keeps what was ever told */
    for (int f = 0; f < 8; f++) frame(&m, PE_COST_TEX_HOLD, 1);
    assert(m.told == 1u << PE_COST_TEX_HOLD && m.churned == 1u << PE_COST_TEX_HOLD);
    char text[600];
    pe_cost_meter_report(&m, text, sizeof text);
    assert(strstr(text, "churn: texture holds (8 frames running)"));
}

static void test_rules(void) {
    PeCostMeter m;
    pe_cost_meter_init(&m, NULL);
    /* uploads and draw waits every frame for a long movie: reported, never told */
    for (int f = 0; f < 600; f++) {
        uint32_t c[PE_COST_KINDS] = {0};
        c[PE_COST_UPLOAD] = 1, c[PE_COST_DRAW_WAIT] = 2;
        assert(!pe_cost_meter_frame(&m, c));
    }
    /* an audio stream opened two frames running: told; the log needs 30 */
    assert(!frame(&m, PE_COST_AUDIO_OPEN, 1));
    assert(frame(&m, PE_COST_AUDIO_OPEN, 1) == 1u << PE_COST_AUDIO_OPEN);
    for (int f = 0; f < 29; f++) assert(!frame(&m, PE_COST_LOG_WRITE, 1));
    assert(frame(&m, PE_COST_LOG_WRITE, 1) == 1u << PE_COST_LOG_WRITE);
    /* a host's own rules */
    static const PeCostRule strict[PE_COST_KINDS] = {[PE_COST_UPLOAD] = {"uploads", 3}};
    pe_cost_meter_init(&m, strict);
    frame(&m, PE_COST_UPLOAD, 1), frame(&m, PE_COST_UPLOAD, 1);
    assert(frame(&m, PE_COST_UPLOAD, 1) == 1u << PE_COST_UPLOAD);
    for (int f = 0; f < 100; f++) assert(!frame(&m, PE_COST_TEX_HOLD, 1));   /* 0: never */
    /* every kind has a name, and the defaults never tell uploads or draw waits */
    for (int k = 0; k < PE_COST_KINDS; k++) assert(pe_cost_default_rules[k].name && pe_cost_default_rules[k].name[0]);
    assert(!pe_cost_default_rules[PE_COST_UPLOAD].churn && !pe_cost_default_rules[PE_COST_DRAW_WAIT].churn);
}

/* Work that failed for an input isn't tried again until the input changes */
static void test_gate(void) {
    PeCostGate g = {0};
    const uint64_t cam3 = pe_cost_gate_key("1-01", 3), cam4 = pe_cost_gate_key("1-01", 4);
    assert(cam3 != cam4 && cam3 != pe_cost_gate_key("1-02", 3) && cam3 == pe_cost_gate_key("1-01", 3));
    assert(pe_cost_gate_key(NULL, 0) == pe_cost_gate_key("", 0));
    int tries = 0;
    for (int f = 0; f < 100; f++)                     /* camera 3 can't be drawn: tried once, not 100 times */
        if (pe_cost_gate_open(&g, cam3)) tries++, pe_cost_gate_result(&g, cam3, 0);
    assert(tries == 1);
    assert(pe_cost_gate_open(&g, cam4));              /* another camera is tried */
    pe_cost_gate_result(&g, cam4, 1);
    assert(pe_cost_gate_open(&g, cam4) && pe_cost_gate_open(&g, cam3));   /* a success opens it; so does a new key */
}

/* ---- the host ---- */

static void drawn(void) { assert(s_hook[PE_HOOK_FRAME_DRAWN]); s_hook[PE_HOOK_FRAME_DRAWN](NULL, NULL); }

static void test_host(void) {
    pe_cost_note(PE_COST_UPLOAD, 50);                 /* start-up: not a frame's */
    pe_frame_cost_host_install();
    pe_cost_place("1-00");
    s_logged = 0;
    /* a quiet room: no line until it ends */
    for (int f = 0; f < 20; f++) pe_cost_note(PE_COST_UPLOAD, 1), drawn();
    assert(s_logged == 0);
    /* the next room reports the last one, with its worst frame; start-up isn't in it */
    pe_cost_place("1-01");
    drawn();
    assert(s_logged == 1 && strstr(last_log(), "frame cost in 1-00: 20 frames"));
    assert(strstr(last_log(), "texture uploads 1 (frame 0)"));
    /* the log every frame: told once, after 30, and our own lines never feed it */
    s_logged = 0;
    for (int f = 0; f < 60; f++) pe_cost_note(PE_COST_LOG_WRITE, 1), drawn();
    assert(s_logged == 1 && logged_with("frame cost: log writes every frame for 30 frames in 1-01"));
    /* our lines alone never churn: a line a frame from us would be */
    s_logged = 0;
    for (int f = 0; f < 60; f++) drawn();
    assert(s_logged == 0);
    /* a scene's end reports and starts the same place again */
    s_hook[PE_HOOK_SCENE_END](NULL, NULL);
    assert(s_logged == 1 && strstr(last_log(), "frame cost in 1-01: 121 frames"));
    assert(strstr(last_log(), "churn: log writes"));
    drawn();
    s_hook[PE_HOOK_SCENE_END](NULL, NULL);
    assert(s_logged == 2 && strstr(last_log(), "frame cost in 1-01: 1 frames") && strstr(last_log(), "churn: none"));
    /* an empty scene says nothing */
    s_hook[PE_HOOK_SCENE_END](NULL, NULL);
    assert(s_logged == 2);
    pe_frame_cost_host_shutdown();
}

int main(void) {
    test_worst_frame();
    test_churn_told_once();
    test_rules();
    test_gate();
    test_host();
    puts("frame cost passed");
    return 0;
}
