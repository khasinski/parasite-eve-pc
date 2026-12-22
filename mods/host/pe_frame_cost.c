#include "pe_frame_cost.h"

#include <stdio.h>
#include <string.h>

const PeCostRule pe_cost_default_rules[PE_COST_KINDS] = {
    [PE_COST_UPLOAD] = {"texture uploads", 0},     [PE_COST_DRAW_WAIT] = {"draw waits", 0},
    [PE_COST_TEX_HOLD] = {"texture holds", 8},     [PE_COST_TEX_DROP] = {"texture drops", 8},
    [PE_COST_AUDIO_OPEN] = {"audio opens", 2},     [PE_COST_LOG_WRITE] = {"log writes", 30},
};

static const PeCostRule *rules(const PeCostMeter *m) { return m->rule ? m->rule : pe_cost_default_rules; }

void pe_cost_meter_init(PeCostMeter *m, const PeCostRule *r) {
    memset(m, 0, sizeof *m);
    m->rule = r;
}

void pe_cost_meter_scene(PeCostMeter *m, const char *place) {
    const PeCostRule *r = m->rule;
    const uint32_t churned = m->churned;
    char name[sizeof m->place] = "";
    if (place) snprintf(name, sizeof name, "%s", place);    /* place may be m->place itself */
    memset(m, 0, sizeof *m);
    m->rule = r, m->churned = churned;
    memcpy(m->place, name, sizeof name);
}

uint32_t pe_cost_meter_frame(PeCostMeter *m, const uint32_t counts[PE_COST_KINDS]) {
    uint32_t now = 0;
    for (int k = 0; k < PE_COST_KINDS; k++) {
        PeCostCount *c = &m->count[k];
        const uint32_t n = counts[k];
        if (!n) {
            c->run = 0;
            continue;
        }
        c->total += n;
        if (n > c->worst) c->worst = n, c->worst_at = m->frames;
        if (++c->run > c->longest) c->longest = c->run;
        const uint16_t limit = rules(m)[k].churn;
        if (limit && c->run >= limit && !(m->told & 1u << k)) {
            m->told |= 1u << k, m->churned |= 1u << k, now |= 1u << k;
            c->told = 1;
        }
    }
    m->frames++;
    return now;
}

static const char *where(const PeCostMeter *m) { return m->place[0] ? m->place : "this scene"; }

size_t pe_cost_meter_churn_line(const PeCostMeter *m, int kind, char *out, size_t n) {
    if (kind < 0 || kind >= PE_COST_KINDS || !n) return 0;
    const int w = snprintf(out, n, "frame cost: %s every frame for %u frames in %s", rules(m)[kind].name,
                           (unsigned)m->count[kind].run, where(m));
    return w < 0 ? 0 : (size_t)w < n ? (size_t)w : n - 1;
}

size_t pe_cost_meter_report(const PeCostMeter *m, char *out, size_t n) {
    size_t used = 0;
    int w;
#define ADD(...) do { if (used < n && (w = snprintf(out + used, n - used, __VA_ARGS__)) > 0) used += (size_t)w; } while (0)
    if (!n) return 0;
    out[0] = 0;
    ADD("frame cost in %s: %u frames; worst frame:", where(m), (unsigned)m->frames);
    for (int k = 0; k < PE_COST_KINDS; k++)
        ADD(" %s %u (frame %u)%s", rules(m)[k].name, (unsigned)m->count[k].worst, (unsigned)m->count[k].worst_at,
            k + 1 < PE_COST_KINDS ? "," : "");
    ADD("; churn:");
    if (!m->told) ADD(" none");
    for (int k = 0; k < PE_COST_KINDS; k++)
        if (m->told & 1u << k) ADD(" %s (%u frames running)", rules(m)[k].name, (unsigned)m->count[k].longest);
#undef ADD
    return used < n ? used : n - 1;
}
