/* The sound audit (mod-re-audio): the game-neutral clip checks (pe_imp_audit.h), the decoder's stop at a
 * loop end (pe_imp_spu.h), the RE engine's effect-table check (pe_re_se_map, pe_re_door_edt_len) and the
 * whole audit over a made-up source (pe_re_audio.h). Every check is shown both firing and staying quiet,
 * so a limit that drifts or a decoder that plays padding again fails here before it reaches a player. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "pe_imp_audit.h"
#include "pe_imp_spu.h"
#include "pe_re_scd.h"
#include "pe_re_audio.h"
#include "pe_imp.h"

static int failures;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #c); failures++; } } while (0)

enum { N = 28 * 40 };

/* a soft tone that fades in and out: what a clean effect looks like */
static void tone(int16_t *pcm, unsigned n, int amp) {
    for (unsigned i = 0; i < n; i++) {
        const double env = i < 64 ? i / 64.0 : i >= n - 64 ? (n - 1 - i) / 64.0 : 1.0;
        pcm[i] = (int16_t)lrint(amp * env * sin(i * 0.11));
    }
}

static void pcm_checks(void) {
    static int16_t pcm[N];
    PeImpAuditWave w;
    tone(pcm, N, 9000);
    CHECK(pe_imp_audit_pcm(pcm, N, NULL, &w) == 0);
    CHECK(w.frames == N && w.peak > 8000 && w.last == 0);

    CHECK(pe_imp_audit_pcm(pcm, 0, NULL, &w) == PE_IMP_AUDIT_EMPTY);
    CHECK(pe_imp_audit_pcm(NULL, 5, NULL, NULL) == PE_IMP_AUDIT_EMPTY);
    memset(pcm, 0, sizeof pcm);
    CHECK(pe_imp_audit_pcm(pcm, N, NULL, &w) & PE_IMP_AUDIT_EMPTY);

    tone(pcm, N, 4000);                                   /* sitting on an offset */
    for (unsigned i = 0; i < N; i++) pcm[i] = (int16_t)(pcm[i] + 5000);
    pcm[N - 1] = 0;
    CHECK(pe_imp_audit_pcm(pcm, N, NULL, &w) == PE_IMP_AUDIT_DC);
    CHECK(w.mean > 4500 && w.mean < 5500);
    PeImpAuditLimits loose = pe_imp_audit_limits;          /* limits are data: a game can widen them */
    loose.dc_limit = 6000;
    CHECK(pe_imp_audit_pcm(pcm, N, &loose, NULL) == 0);
    CHECK(!(pe_imp_audit_pcm(pcm, 100, NULL, NULL) & PE_IMP_AUDIT_DC));   /* too short to judge DC */

    tone(pcm, N, 9000);                                   /* a run at full scale */
    for (unsigned i = 300; i < 300 + pe_imp_audit_limits.clip_run; i++) pcm[i] = 32767;
    CHECK(pe_imp_audit_pcm(pcm, N, NULL, &w) == PE_IMP_AUDIT_CLIP);
    CHECK(w.clip_run == pe_imp_audit_limits.clip_run);
    pcm[300 + 3] = 0;                                     /* broken up: peaks, not clipping */
    CHECK(pe_imp_audit_pcm(pcm, N, NULL, NULL) == 0);
    for (unsigned i = 300; i < 340; i++) pcm[i] = (int16_t)(i & 1 ? 30000 : -30000);   /* loud but moving */
    CHECK(pe_imp_audit_pcm(pcm, N, NULL, NULL) == 0);
    for (unsigned i = 300; i < 340; i++) pcm[i] = 1000;   /* held, but quiet */
    CHECK(pe_imp_audit_pcm(pcm, N, NULL, NULL) == 0);

    tone(pcm, N, 500);                                    /* quiet, then a loud last block */
    for (unsigned i = N - 28; i < N - 1; i++) pcm[i] = (int16_t)(i & 1 ? 28000 : -28000);
    pcm[N - 1] = 0;
    CHECK(pe_imp_audit_pcm(pcm, N, NULL, &w) == PE_IMP_AUDIT_END_SPIKE);
    CHECK(w.end_peak == 28000 && w.body_rms < 1000);
    for (unsigned i = N - 28; i < N - 1; i++) pcm[i] = 28672;   /* a padding block played: held and loud */
    CHECK(pe_imp_audit_pcm(pcm, N, NULL, &w) == (PE_IMP_AUDIT_END_SPIKE | PE_IMP_AUDIT_CLIP));
    tone(pcm, N, 20000);                                  /* the same tail on a loud sound is its own body */
    for (unsigned i = N - 28; i < N - 1; i++) pcm[i] = (int16_t)(pcm[i] / 2 + 9000);
    pcm[N - 1] = 0;
    CHECK(!(pe_imp_audit_pcm(pcm, N, NULL, NULL) & PE_IMP_AUDIT_END_SPIKE));

    tone(pcm, N, 9000);                                   /* stops mid-swing: a click */
    pcm[N - 1] = 12000;
    CHECK(pe_imp_audit_pcm(pcm, N, NULL, &w) == PE_IMP_AUDIT_END_STEP);
    CHECK(w.last == 12000);

    for (unsigned b = 0; b < PE_IMP_AUDIT_FLAGS; b++) CHECK(strcmp(pe_imp_audit_flag_name(1u << b), "?") != 0);
    CHECK(!strcmp(pe_imp_audit_flag_name(0), "?"));
}

/* ADPCM block: filter 0 (no prediction), shift, flags, every nibble the same */
static void block(uint8_t *b, unsigned shift, unsigned flags, unsigned nibble) {
    b[0] = (uint8_t)shift, b[1] = (uint8_t)flags;
    memset(b + 2, (int)(nibble | nibble << 4), 14);
}

static void decoder_checks(void) {
    uint8_t wave[16 * 4];
    int16_t pcm[28 * 4];
    /* a sound, its loop end (repeat set), then padding: 0x07 with 0x77 nibbles, a full-scale burst if played */
    block(wave, 10, 0, 1);
    block(wave + 16, 10, 0x02 | 0x01, 2);
    block(wave + 32, 0, 0x07, 7);
    block(wave + 48, 0, 0x07, 7);
    CHECK(pe_imp_spu_decode(wave, sizeof wave, pcm) == 0);
    CHECK(pcm[0] == 4 && pcm[28] == 8);
    for (unsigned i = 56; i < 28 * 4; i++) CHECK(pcm[i] == 0);
    CHECK(pe_imp_audit_pcm(pcm, 28 * 4, NULL, NULL) == 0);
    /* the padding on its own is what the audit is there to catch */
    CHECK(pe_imp_spu_decode(wave + 32, 16, pcm) == 0);
    CHECK(pcm[0] == 28672);
    block(wave, 0, 0, 7), block(wave + 16, 0, 0, 7);
    int16_t burst[28 * 8];
    tone(burst, 28 * 6, 400);
    CHECK(pe_imp_spu_decode(wave, 32, burst + 28 * 6) == 0);  /* a quiet sound, then padding played */
    CHECK(pe_imp_audit_pcm(burst, 28 * 8, NULL, NULL) & (PE_IMP_AUDIT_CLIP | PE_IMP_AUDIT_END_SPIKE));

    block(wave, 10, 0, 1);                                 /* one-shot end: the same stop */
    block(wave + 16, 10, 0x01, 2);
    block(wave + 32, 0, 0x07, 7);
    CHECK(pe_imp_spu_decode(wave, 48, pcm) == 0 && pcm[28] == 8 && pcm[56] == 0);
    block(wave + 16, 10, 0x04, 2);                         /* loop start alone, or no flag: played on */
    block(wave + 32, 10, 0x00, 2);
    CHECK(pe_imp_spu_decode(wave, 48, pcm) == 0 && pcm[28] == 8 && pcm[56] == 8);
    block(wave + 16, 10, 0x02, 2);                         /* repeat without loop end: no stop either */
    CHECK(pe_imp_spu_decode(wave, 48, pcm) == 0 && pcm[56] == 8);
}

/* a VAB header (no samples) with one program: tone t plays wave[t] (0: none) */
enum { VH = 0x820 + 512 };
static void vab(uint8_t *vh, unsigned waves, const unsigned wave[16]) {
    memset(vh, 0, VH);
    memcpy(vh, "pBAV", 4);
    vh[18] = 1, vh[22] = (uint8_t)waves;
    for (unsigned t = 0; t < 16; t++) vh[0x820 + t * 32 + 22] = (uint8_t)wave[t];
}
/* EDT entry: program, first tone, tones after it */
static void effect(uint8_t *e, unsigned program, unsigned first, unsigned more) {
    e[0] = 0, e[1] = (uint8_t)program, e[2] = (uint8_t)(first << 4), e[3] = (uint8_t)(more << 5);
}

static uint8_t g_vh[VH], g_edt[4 * 8];

static void table_checks(void) {
    const unsigned waves[16] = {1, 2, 0, 3, [15] = 0};
    vab(g_vh, 3, waves);
    effect(g_edt + 0, 0, 0, 0);          /* tone 0: wave 1 */
    effect(g_edt + 4, 0, 0, 1);          /* tones 0-1: waves 1, 2 */
    effect(g_edt + 8, 0, 1, 1);          /* tones 1-2: wave 2, then none */
    effect(g_edt + 12, 0, 2, 0);         /* tone 2 alone: nothing */
    effect(g_edt + 16, 5, 0, 0);         /* program 5: past this header */
    memset(g_edt + 20, 0xFF, 4);         /* no effect */
    effect(g_edt + 24, 0, 15, 1);        /* tone 15 and one past the last */
    effect(g_edt + 28, 0, 3, 0);         /* tone 3: wave 3 */
    static const PeReSeMap want[8] = {PE_RE_SE_OK, PE_RE_SE_OK, PE_RE_SE_PARTIAL, PE_RE_SE_BROKEN,
                                      PE_RE_SE_BROKEN, PE_RE_SE_EMPTY, PE_RE_SE_BROKEN, PE_RE_SE_OK};
    for (unsigned se = 0; se < 8; se++) {
        CHECK(pe_re_se_map(g_edt, sizeof g_edt, se, g_vh, VH) == want[se]);
        uint8_t out[8];                  /* the check agrees with what playback keys */
        const unsigned n = pe_re_se_waves(g_edt, sizeof g_edt, se, g_vh, VH, out);
        CHECK((n > 0) == (want[se] == PE_RE_SE_OK || want[se] == PE_RE_SE_PARTIAL));
    }
    CHECK(pe_re_se_map(g_edt, sizeof g_edt, 8, g_vh, VH) == PE_RE_SE_EMPTY);
    CHECK(pe_re_se_map(NULL, 0, 0, g_vh, VH) == PE_RE_SE_EMPTY);
    CHECK(pe_re_se_map(g_edt, sizeof g_edt, 0, NULL, 0) == PE_RE_SE_BROKEN);
    CHECK(pe_re_se_map(g_edt, sizeof g_edt, 0, g_vh, 0x81F) == PE_RE_SE_BROKEN);
    CHECK(pe_re_se_map(g_edt, sizeof g_edt, 0, g_vh, 0x820 + 20) == PE_RE_SE_BROKEN);  /* tone cut off */

    uint8_t head[16] = {0};
    head[4] = 16;
    CHECK(pe_re_door_edt_len(head, 16) == 4);
    head[4] = 0, head[12] = 16;
    CHECK(pe_re_door_edt_len(head, 16) == 12);
    head[12] = 0;
    CHECK(pe_re_door_edt_len(head, 16) == 16);
    CHECK(pe_re_door_edt_len(head, 8) == 8);
    CHECK(pe_re_door_edt_len(NULL, 8) == 0);
}

/* ---- the whole audit over a made-up import ---- */

typedef struct { const char *id; int kind; } Clip;   /* kind 0 clean, 1 end spike, 2 doesn't load, 3 silent */
typedef struct { const Clip *clips; unsigned n; int with_tables, broken_list; } Fake;

static int fake_sounds(void *ctx, PeReAudioEachId each, void *u) {
    const Fake *f = ctx;
    if (f->broken_list) return -1;
    for (unsigned i = f->n; i-- > 0;) each(u, f->clips[i].id);   /* any order */
    return 0;
}
static PeImpSound *fake_sound(void *ctx, const char *id) {
    const Fake *f = ctx;
    for (unsigned i = 0; i < f->n; i++) {
        if (strcmp(f->clips[i].id, id) || f->clips[i].kind == 2) continue;
        PeImpSound *s = pe_imp_sound_alloc(44100, N);
        if (!s) return NULL;
        if (f->clips[i].kind == 3) memset(s->pcm, 0, N * sizeof *s->pcm);
        else tone(s->pcm, N, f->clips[i].kind == 1 ? 300 : 9000);
        if (f->clips[i].kind == 1)
            for (unsigned k = N - 28; k < N; k++) s->pcm[k] = 28672;
        return s;
    }
    return NULL;
}
static int fake_tables(void *ctx, PeReAudioEachTable each, void *u) {
    const Fake *f = ctx;
    if (!f->with_tables) return 0;
    const PeReAudioTable t = {.where = "soundtable/core00", .bank = "core00", .edt = g_edt, .edt_len = sizeof g_edt,
                              .vh = g_vh, .vh_len = VH};
    each(u, &t);
    return 0;
}

static unsigned g_lines, g_wave03;
static void count(void *u, const char *line) {
    (void)u;
    g_lines++;
    g_wave03 += strstr(line, "wave03") != NULL;
}

static void audit_checks(void) {
    /* door01/wave02 is silent and no effect plays it: a bank's filler slot, counted apart */
    const Clip clips[] = {{"sound/core00/wave01", 0}, {"sound/core00/wave02", 1}, {"sound/door01/wave01", 2},
                          {"sound/door01/wave02", 3}};
    Fake f = {clips, 4, 1, 0};
    PeReAudioSource src = {&f, fake_sounds, fake_sound, fake_tables};
    PeReAudioSummary s;
    g_lines = g_wave03 = 0;
    CHECK(pe_re_audio_audit(&src, NULL, count, NULL, &s) == 0);
    CHECK(s.waves == 4 && s.unreadable == 1 && s.flagged_waves == 1 && s.unplayed_silent == 1);
    CHECK(s.flags[3] == 1);                               /* PE_IMP_AUDIT_END_SPIKE is bit 3 */
    CHECK(s.tables == 1 && s.effects == 8 && s.empty == 1 && s.ok == 3 && s.partial == 1 && s.broken == 3);
    CHECK(s.missing == 1);                                /* effect 7 plays wave03, which wasn't kept */
    CHECK(g_wave03 == 1);
    CHECK(g_lines == 1 + 1 + 1 + 3 + 1);                  /* unreadable, flagged, partial, 3 broken, missing */
    CHECK(!pe_re_audio_clean(&s));
    CHECK(pe_re_audio_audit(&src, NULL, NULL, NULL, NULL) == 0);   /* reporting is optional */

    const Clip good[] = {{"sound/core00/wave01", 0}, {"sound/core00/wave02", 0}};
    Fake clean = {good, 2, 0, 0};
    src.ctx = &clean;
    CHECK(pe_re_audio_audit(&src, NULL, count, NULL, &s) == 0);
    CHECK(s.waves == 2 && pe_re_audio_clean(&s));

    /* silence an effect does play (core00/wave01) is a finding */
    const Clip mute[] = {{"sound/core00/wave01", 3}, {"sound/core00/wave02", 0}, {"sound/core00/wave03", 0}};
    Fake played = {mute, 3, 1, 0};
    src.ctx = &played;
    CHECK(pe_re_audio_audit(&src, NULL, NULL, NULL, &s) == 0);
    CHECK(s.flagged_waves == 1 && s.flags[0] == 1 && s.unplayed_silent == 0);   /* PE_IMP_AUDIT_EMPTY is bit 0 */

    Fake bad = {good, 2, 0, 1};
    src.ctx = &bad;
    CHECK(pe_re_audio_audit(&src, NULL, NULL, NULL, &s) == -1);
    CHECK(pe_re_audio_audit(NULL, NULL, NULL, NULL, &s) == -1);
    CHECK(!pe_re_audio_clean(NULL));
    PeReAudioSource *none = pe_re_audio_store("/nonexistent-store", "re2");
    if (none) {
        CHECK(pe_re_audio_audit(none, NULL, NULL, NULL, &s) == 0 && s.waves == 0 && s.tables == 0);
        pe_re_audio_store_free(none);
    }
    pe_re_audio_store_free(NULL);
}

static void count_id(void *u, const char *id) {
    char *last = u;
    snprintf(last, 64, "%s", id);
    last[63]++;                                    /* the count rides in the last byte */
}

/* The store source over a catalog laid out as the importer writes it: ids carry the game in front
 * ("re2:sound/..."). An audit that compared the whole id against "sound/" found no clip on a real import. */
static void store_checks(void) {
    const char *root = "pe_re_audio_store_test";
    char dir[256], path[300];
    snprintf(dir, sizeof dir, "%s/re2", root);
    CHECK(!pe_imp_mkdirs(dir));
    snprintf(path, sizeof path, "%s/catalog.json", dir);
    FILE *f = fopen(path, "w");
    CHECK(f != NULL);
    if (!f) return;
    fputs("{\"re2:sound/core00/wave01\": {\"name\": \"CORE00 waveform 01\", \"type\": \"Sound\", \"tags\": \"sound sample\", "
          "\"sources\": [{\"sha256\": \"00\", \"item\": \"0\", \"platform\": \"ps1\", \"image\": \"x.cue\", "
          "\"path\": \"COMMON/SOUND/CORE00.EDH\", \"reader\": \"vab\"}]},\n"
          " \"re2:card/bg\": {\"name\": \"card\", \"type\": \"Image\", \"tags\": \"\", \"sources\": []}}\n", f);
    fclose(f);
    PeReAudioSource *src = pe_re_audio_store(root, "re2");
    CHECK(src != NULL);
    if (!src) return;
    char last[64] = {0};
    CHECK(src->sounds(src->ctx, count_id, last) == 0);
    CHECK(last[63] == 1);
    last[63] = 0;
    CHECK(!strcmp(last, "sound/core00/wave01"));
    pe_re_audio_store_free(src);
    remove(path);
}

int main(void) {
    pcm_checks();
    decoder_checks();
    table_checks();
    audit_checks();
    store_checks();
    if (failures) {
        fprintf(stderr, "mod-re-audio: %d failed\n", failures);
        return 1;
    }
    printf("mod-re-audio: ok\n");
    return 0;
}
