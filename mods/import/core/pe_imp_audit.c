/* pe_imp_audit.h */
#include <math.h>
#include <string.h>
#include "pe_imp_audit.h"

const PeImpAuditLimits pe_imp_audit_limits = {
    .dc_limit = 2048, .dc_frames = 28 * 8, .clip_run = 16, .clip_floor = 16384, .end_frames = 28,
    .spike_floor = 8192, .spike_ratio = 6, .step_limit = 4096,
};

unsigned pe_imp_audit_pcm(const int16_t *pcm, uint32_t frames, const PeImpAuditLimits *limits, PeImpAuditWave *out)
{
    const PeImpAuditLimits *l = limits ? limits : &pe_imp_audit_limits;
    PeImpAuditWave w;
    memset(&w, 0, sizeof w);
    w.frames = frames;
    if (!pcm || !frames) {
        w.flags = PE_IMP_AUDIT_EMPTY;
        if (out) *out = w;
        return w.flags;
    }
    int64_t sum = 0;
    uint32_t run = 0, nonzero = 0;
    const uint32_t tail = frames > l->end_frames ? l->end_frames : 0;
    double body = 0;
    for (uint32_t i = 0; i < frames; i++) {
        const int v = pcm[i], a = v < 0 ? -v : v;
        sum += v;
        nonzero += v != 0;
        if (a > w.peak) w.peak = a;
        run = a >= l->clip_floor && (run == 0 || v == pcm[i - 1]) ? run + 1 : 0;
        if (run > w.clip_run) w.clip_run = run;
        if (tail && i >= frames - tail) {
            if (a > w.end_peak) w.end_peak = a;
        } else {
            body += (double)v * v;
        }
    }
    w.mean = (int)(sum / (int64_t)frames);
    w.last = pcm[frames - 1];
    if (tail) w.body_rms = (int)sqrt(body / (double)(frames - tail));
    if (!nonzero) w.flags |= PE_IMP_AUDIT_EMPTY;
    if (frames >= l->dc_frames && (w.mean > l->dc_limit || w.mean < -l->dc_limit)) w.flags |= PE_IMP_AUDIT_DC;
    if (w.clip_run >= l->clip_run) w.flags |= PE_IMP_AUDIT_CLIP;
    if (tail && w.end_peak >= l->spike_floor && w.end_peak > (int64_t)l->spike_ratio * w.body_rms)
        w.flags |= PE_IMP_AUDIT_END_SPIKE;
    if (w.last > l->step_limit || w.last < -l->step_limit) w.flags |= PE_IMP_AUDIT_END_STEP;
    if (out) *out = w;
    return w.flags;
}

const char *pe_imp_audit_flag_name(unsigned flag)
{
    switch (flag) {
    case PE_IMP_AUDIT_EMPTY: return "empty";
    case PE_IMP_AUDIT_DC: return "dc";
    case PE_IMP_AUDIT_CLIP: return "clip";
    case PE_IMP_AUDIT_END_SPIKE: return "end-spike";
    case PE_IMP_AUDIT_END_STEP: return "end-step";
    default: return "?";
    }
}
