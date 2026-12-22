#ifndef PE_FRAME_COST_H
#define PE_FRAME_COST_H
/* What each frame costs, for any game and any host: images put into texture memory, waits for the
 * drawing to finish, texture memory taken and given back, audio streams opened and lines written to the
 * log. Anyone notes a cost with pe_cost_note (cheap: one add); once a frame the host takes the counts
 * (pe_cost_take) and feeds a meter, which keeps each scene's worst frame and tells, once a kind a scene,
 * when a cost comes back frame after frame for longer than its rule allows ("churn"): a texture held and
 * let go every frame, an audio stream reopened mid-scene, the log written every frame.
 *
 * The rules are data (PeCostRule), so a host or a check can set its own. The counters live in the mod
 * core (pe_mod_core.c); the meter (pe_frame_cost.c) touches nothing outside its own struct. */
#include <stddef.h>
#include <stdint.h>

typedef enum {
    PE_COST_UPLOAD,      /* an image put into texture memory (the game's or a mod's) */
    PE_COST_DRAW_WAIT,   /* a wait for the drawing to finish (DrawSync) */
    PE_COST_TEX_HOLD,    /* texture memory taken from the shared manager */
    PE_COST_TEX_DROP,    /* texture memory given back */
    PE_COST_AUDIO_OPEN,  /* an audio stream opened */
    PE_COST_LOG_WRITE,   /* a line written to a log file */
    PE_COST_KINDS
} PeCostKind;

/* Note `n` of `kind` for this frame. Out-of-range kinds are ignored. */
void pe_cost_note(int kind, uint32_t n);
/* This frame's counts into out[PE_COST_KINDS], and start the next frame at zero. */
void pe_cost_take(uint32_t out[PE_COST_KINDS]);
/* A mod names where the game now is (a room's id): the host starts a new scene on its next frame. */
void pe_cost_place(const char *name);
/* The last name given ("" for none), and a number that goes up each time one is given. */
const char *pe_cost_place_get(uint32_t *serial);

typedef struct {
    const char *name;     /* for the log: "texture holds" */
    uint16_t churn;       /* told once a scene when it comes back this many frames in a row; 0 = never */
} PeCostRule;

/* The rules every host starts with: a hold or a drop 8 frames running, an audio stream opened 2 frames
 * running, the log written 30 frames running. Uploads and draw waits are reported, never told: a movie
 * or a scrolling picture uploads every frame on purpose. */
extern const PeCostRule pe_cost_default_rules[PE_COST_KINDS];

typedef struct {
    uint32_t total, worst, worst_at;   /* this scene: all of them, the most in one frame and that frame */
    uint32_t run, longest;             /* frames in a row with some, now and at most */
    uint8_t told;
} PeCostCount;

typedef struct {
    const PeCostRule *rule;            /* PE_COST_KINDS rules; NULL = the defaults */
    uint32_t frames;                   /* this scene */
    uint32_t told;                     /* bit per kind, this scene */
    uint32_t churned;                  /* bit per kind ever told since the meter was made */
    PeCostCount count[PE_COST_KINDS];
    char place[48];                    /* the scene's name, for the log, "" when none was given */
} PeCostMeter;

void pe_cost_meter_init(PeCostMeter *m, const PeCostRule *rules);
/* A new scene (its name, or NULL): counts start again, rules and churned are kept. */
void pe_cost_meter_scene(PeCostMeter *m, const char *place);
/* One frame's counts. The bits of kinds whose churn rule was reached on this frame (each once a scene). */
uint32_t pe_cost_meter_frame(PeCostMeter *m, const uint32_t counts[PE_COST_KINDS]);
/* "frame cost in <place>: N frames; worst frame: ...; churn: ..." into out. The length written. */
size_t pe_cost_meter_report(const PeCostMeter *m, char *out, size_t n);
/* "<kind> every frame for N frames in <place>" for one told kind. */
size_t pe_cost_meter_churn_line(const PeCostMeter *m, int kind, char *out, size_t n);

/* A gate for work tried every frame that can fail: once it fails for an input, it isn't tried (or logged)
 * again until the input changes. Keys are the caller's (a room and a camera, a file and a frame). */
typedef struct {
    uint64_t key;
    uint8_t failed;
} PeCostGate;
static inline int pe_cost_gate_open(const PeCostGate *g, uint64_t key) { return !(g->failed && g->key == key); }
static inline void pe_cost_gate_result(PeCostGate *g, uint64_t key, int ok) { g->key = key, g->failed = !ok; }
/* A key from a name and a number: FNV-1a over the name, then the number. */
static inline uint64_t pe_cost_gate_key(const char *name, uint32_t n) {
    uint64_t h = 1469598103934665603ull;
    for (const unsigned char *c = (const unsigned char *)(name ? name : ""); *c; c++) h = (h ^ *c) * 1099511628211ull;
    for (int i = 0; i < 4; i++) h = (h ^ (n >> (8 * i) & 0xFFu)) * 1099511628211ull;
    return h;
}

#endif
