#ifndef PE_IMP_AUDIT_H
#define PE_IMP_AUDIT_H
/* Read-only quality checks for decoded sound clips, for any game: the same rules for every bank an
 * importer produces, so a decoder or bank-layout fault shows up as a count, not by ear. The limits are
 * data (PeImpAuditLimits) so a game whose sounds are hotter or quieter can tune them without new code. */
#include <stdint.h>

enum {
    PE_IMP_AUDIT_EMPTY = 1u << 0,      /* no frames, or every frame is zero */
    PE_IMP_AUDIT_DC = 1u << 1,         /* the mean sits far from zero (a decoder offset or a bad predictor) */
    PE_IMP_AUDIT_CLIP = 1u << 2,       /* a loud value held for a long run: clipping, or padding decoded as sound */
    PE_IMP_AUDIT_END_SPIKE = 1u << 3,  /* the last block is far louder than the sound before it */
    PE_IMP_AUDIT_END_STEP = 1u << 4,   /* the last frame is far from zero: a click when the voice stops */
    PE_IMP_AUDIT_FLAGS = 5
};

typedef struct {
    int dc_limit;                /* |mean| above this is DC (on clips of at least dc_frames) */
    uint32_t dc_frames;
    uint32_t clip_run;           /* this many frames in a row held at one value ... */
    int clip_floor;              /* ... at least this loud is clipping (full scale counts; so does 0x77 padding) */
    uint32_t end_frames;         /* the tail checked for a spike (one PS1 ADPCM block: 28) */
    int spike_floor;             /* the tail's peak must pass this ... */
    int spike_ratio;             /* ... and this many times the RMS of the sound before it */
    int step_limit;              /* |last frame| above this is a step */
} PeImpAuditLimits;
extern const PeImpAuditLimits pe_imp_audit_limits;   /* the defaults */

typedef struct {
    uint32_t frames, clip_run;   /* clip_run: the longest loud held run */
    int mean, peak, end_peak, body_rms, last;
    unsigned flags;              /* PE_IMP_AUDIT_* */
} PeImpAuditWave;

/* Checks one clip; returns its flags. limits NULL: the defaults. */
unsigned pe_imp_audit_pcm(const int16_t *pcm, uint32_t frames, const PeImpAuditLimits *limits, PeImpAuditWave *out);
/* A flag's short name ("empty", "dc", "clip", "end-spike", "end-step"), or "?" */
const char *pe_imp_audit_flag_name(unsigned flag);
#endif
