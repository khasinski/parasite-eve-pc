/* The route's script state, frame by frame, for tools/re2_trace_diff.py (see pe_re_route_trace.h). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pe_re_route_trace.h"
#include "pe_re_scd.h"
#include "../tools/re2_trace/re2_trace.h"

_Static_assert(RT_TASKS == PE_RE_TASKS && RT_WORKS == PE_RE_WORKS && RT_MEMBERS == PE_RE_MEMBERS &&
               RT_GROUPS == PE_RE_FLAG_GROUPS, "the trace holds RE-Play's whole script state");

static FILE *s_out;
static RtState s_last, s_before;
static RtHead s_head;
static uint64_t s_frames, s_seen;
static int s_skip;                               /* this frame's state has been recorded often enough */

/* A room left alone runs the same frame over and over: each state, whatever the random number, is kept REPEATS
 * times. A set of hashes; when it is full every frame is kept. Taken from RE-Play's own state, before anything is
 * unpacked: there are millions of frames. The pocket isn't in it (asking for every item is slow). */
enum { REPEATS = 4, SEEN = 1 << 24 };
static struct { uint64_t hash; uint32_t times; } *s_set;
static uint32_t s_set_used;
static uint64_t mixed(uint64_t x, const void *p, size_t n) {
    uint64_t lane[4] = {x, x ^ 0x9E3779B97F4A7C15u, x ^ 0xC2B2AE3D27D4EB4Fu, x ^ 0x165667B19E3779F9u}, w[4];
    const uint8_t *b = p;
    for (; n; b += n < 32 ? n : 32, n -= n < 32 ? n : 32) {
        if (n < 32) memset(w, 0, sizeof w);
        memcpy(w, b, n < 32 ? n : 32);
        for (int i = 0; i < 4; i++) lane[i] = (lane[i] ^ w[i]) * 0xD6E8FEB86659FD93u, lane[i] ^= lane[i] >> 32;
    }
    for (int i = 1; i < 4; i++) lane[0] = (lane[0] ^ lane[i]) * 0xD6E8FEB86659FD93u, lane[0] ^= lane[0] >> 32;
    return lane[0];
}
static int seen_often(const PeReFlags *f, const PeReScdHost *h, const PeReScdRun *r) {
    if (!s_set || s_set_used > SEEN / 4 * 3) return 0;
    static PeReFlags t;
    t = *f;
    t.work[PE_RE_WORK_RANDOM] = 0;
    const uint32_t more[4] = {h ? h->key : 0, h ? h->key_trg : 0, r->camera_lock, (uint32_t)r->cut_old};
    uint64_t x = mixed(1, &t, sizeof t);
    x = mixed(x, r->works, sizeof r->works), x = mixed(x, r->task, sizeof r->task);
    x = mixed(x, r->slot, sizeof r->slot), x = mixed(x, more, sizeof more);
    uint32_t at = (uint32_t)x & (SEEN - 1);
    while (s_set[at].times && s_set[at].hash != x) at = (at + 1) & (SEEN - 1);
    if (!s_set[at].times) s_set[at].hash = x, s_set_used++;
    return s_set[at].times >= REPEATS || (s_set[at].times++, 0);
}

static void put(const void *p, size_t n) { if (s_out && n) fwrite(p, 1, n, s_out); }

static void put_changes(const RtState *now) {
    enum { WORDS = sizeof(RtState) / 4 };
    _Static_assert(sizeof(RtState) % 4 == 0, "whole words");
    static uint32_t at[WORDS / 2 + 1][2];
    const uint8_t *a = (const uint8_t *)&s_last, *b = (const uint8_t *)now;
    uint32_t n = 0;
    for (uint32_t block = 0; block < sizeof(RtState); block += 256) {   /* most of it is as it was */
        const uint32_t end = block + 256 < sizeof(RtState) ? block + 256 : (uint32_t)sizeof(RtState);
        if (!memcmp(a + block, b + block, end - block)) continue;
        for (uint32_t i = block; i < end;) {
            if (!memcmp(a + i, b + i, 4)) { i += 4; continue; }
            const uint32_t from = i;
            while (i < end && memcmp(a + i, b + i, 4)) i += 4;
            at[n][0] = from, at[n++][1] = i - from;
        }
    }
    put(&n, sizeof n);
    for (uint32_t i = 0; i < n; i++) put(at[i], sizeof at[i]), put(b + at[i][0], at[i][1]), memcpy((uint8_t *)&s_last + at[i][0], b + at[i][0], at[i][1]);
}

static void pack(RtState *o, const PeReFlags *f, const PeReScdHost *h, const PeReScdRun *r, uint32_t base) {
    static uint8_t turned[256];                           /* a byte's bits the other way round */
    if (!turned[1]) for (unsigned i = 0; i < 256; i++) for (unsigned b = 0; b < 8; b++) if (i >> b & 1) turned[i] |= (uint8_t)(0x80u >> b);
    memset(o, 0, sizeof *o);
    for (unsigned g = 0; g < RT_GROUPS; g++)              /* bit n of pe_re_flag is byte n >> 3's 1 << (n & 7) */
        for (unsigned b = 0; b < 32; b++) o->flags[g][b >> 2] |= (uint32_t)turned[f->bits[g][b]] << (24 - 8 * (b & 3));
    const uint32_t lock = 0x80000000u >> (31 - 8);        /* STAT_CAM_LOCK is run->camera_lock here */
    const uint32_t voice = 0x80000000u >> PE_RE_STAT_XA_VOICE;   /* and STAT_XA_VOICE the host's, when it plays voices */
    o->flags[PE_RE_FG_STATUS][0] = (o->flags[PE_RE_FG_STATUS][0] & ~lock) | (r->camera_lock ? lock : 0);
    if (r->voice_managed) o->flags[PE_RE_FG_STATUS][0] = (o->flags[PE_RE_FG_STATUS][0] & ~voice) | (r->voice_busy ? voice : 0);
    for (int i = 0; i < RT_VARS; i++) o->vars[i] = f->work[i];
    for (int w = 0; w < RT_WORKS; w++)
        for (int m = 0; m < RT_MEMBERS; m++) o->works[w][m] = r->works[w][m];
    for (int i = 0; i < RT_TASKS; i++) {
        const PeReScdTask *t = &r->task[i];
        RtTask *k = &o->task[i];
        k->status = t->status, k->sub = t->sub, k->work = t->work, k->sp = t->sp, k->routine0 = t->routine0;
        k->pc = t->pc, k->r_no_bak = t->r_no_bak;
        for (int s = 0; s < 4; s++) {
            k->ifel[s] = t->ifel[s], k->loop[s] = t->loop[s], k->ret[s] = t->ret[s];
            for (int j = 0; j < 4; j++) k->loop_if[s][j] = t->loop_if[s][j], k->lstack[s][j] = t->lstack[s][j],
                k->lbreak[s][j] = t->lbreak[s][j], k->lcnt[s][j] = t->lcnt[s][j];
            for (int j = 0; j < 8; j++) k->stack[s][j] = t->ifend[s][j];
        }
        for (int j = 0; j < 12; j++) k->spd[j] = t->spd[j];
    }
    for (int i = 0; i < RT_AOTS; i++) o->aot[i] = r->slot[i];
    o->random_base = base, o->cut_old = r->cut_old, o->equipped_count = -1;
    if (!h) return;
    o->key = h->key, o->key_trg = h->key_trg;
    o->poisoned = h->poisoned && h->poisoned(h->ctx);
    if (h->equipped_count) o->equipped_count = h->equipped_count(h->ctx);
    if (o != &s_before) { memcpy(o->has, s_before.has, sizeof o->has); return; }
    for (unsigned i = 1; h->has && i < 256; i++) o->has[i] = h->has(h->ctx, (uint16_t)i) != 0;
}

static void seen(PeReScdTracePoint at, const uint8_t *rdt, uint32_t size, const PeReFlags *f, const PeReScdHost *h,
                 const PeReScdRun *r, uint32_t base) {
    if (!s_out) return;
    if (at == PE_RE_TRACE_ENTER || at == PE_RE_TRACE_FRAME) {
        s_seen++, s_skip = at == PE_RE_TRACE_FRAME && seen_often(f, h, r);
        if (s_skip) return;
        pack(&s_before, f, h, r, base);
        s_head.stage = (uint32_t)f->work[PE_RE_WORK_STAGE], s_head.room = (uint32_t)f->work[PE_RE_WORK_ROOM];
        s_head.tick = r->ticks, s_head.kind = at == PE_RE_TRACE_ENTER ? RT_ENTER : RT_TICK;
        if (at == PE_RE_TRACE_ENTER) {
            const RtHead room = {RT_ROOM, s_head.stage, s_head.room, size, 0};
            put(&room, sizeof room), put(rdt, size);
        }
        return;
    }
    if (s_skip) return;
    static RtState after;
    pack(&after, f, h, r, base);
    put(&s_head, sizeof s_head);
    put_changes(&s_before), put_changes(&after);
    s_frames++;
}

int pe_re_route_trace_begin(const char *path) {
    if (!path || !*path) return 0;
    s_out = fopen(path, "wb");
    if (!s_out) { printf("trace: can't write %s\n", path); return -1; }
    s_set = calloc(SEEN, sizeof *s_set);
    put(RT_MAGIC, 8);
    pe_re_scd_trace(seen);
    return 0;
}

int pe_re_route_trace_end(void) {
    if (!s_out) return 0;
    pe_re_scd_trace(NULL);
    const int bad = ferror(s_out) != 0;
    const int closed = fclose(s_out);
    s_out = NULL;
    free(s_set), s_set = NULL;
    printf("trace: %llu frames, %llu of them recorded%s\n", (unsigned long long)s_seen, (unsigned long long)s_frames, bad || closed ? ", NOT all written" : "");
    return bad || closed ? -1 : 0;
}
