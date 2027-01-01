/* PS1 SEQ + VAB playback (mods/import/core/pe_imp_seq.c).
 *   made-up   a one-tone bank (a looping square wave) and short sequences: a half-second note
 *             plays for half a second plus its release, then the song ends; a note an octave up
 *             steps twice as fast (half the period); a loop section plays as many times as asked;
 *             truncated sequences and banks never read past their ends; bank headers whose sizes
 *             run past the file are refused
 * Each source game's own songs are tested where its readers live (FF7's AKAO: mod-akao). */
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pe_imp.h"
#include "pe_imp_internal.h"
#include "pe_imp_seq.h"

static uint8_t vab[32 + 128 * 16 + 16 * 32 + 512], smp[48];

static void put16(uint8_t *p, unsigned v) { p[0] = (uint8_t)v, p[1] = (uint8_t)(v >> 8); }

/* one program, one tone: centre note 60, every key, instant attack, full sustain, fast release;
 * sample 1: three blocks, each +4096 then -4096 (shift 0: nibble x 4096), looping from block 1 */
static void bank(void) {
    memset(vab, 0, sizeof vab), memset(smp, 0, sizeof smp);
    memcpy(vab, "pBAV", 4);
    put16(vab + 18, 1), put16(vab + 20, 1), put16(vab + 22, 1);
    vab[24] = 127;
    uint8_t *prog = vab + 32;
    prog[0] = 1, prog[1] = 0, prog[4] = 64;            /* volume 0: taken as full */
    uint8_t *tone = vab + 32 + 128 * 16;
    tone[2] = 127, tone[3] = 64, tone[4] = 60, tone[6] = 0, tone[7] = 127, tone[12] = 2, tone[13] = 2;
    put16(tone + 16, 0x00ff);                          /* attack rate 0 (fastest), sustain level max */
    put16(tone + 18, 0x1fc0 | 0x0a);                   /* sustain holds, release rate 10 */
    put16(tone + 22, 1);
    put16(vab + 32 + 128 * 16 + 16 * 32 + 2, 48 / 8);  /* sample 1: 48 bytes */
    for (int b = 0; b < 3; b++) {
        uint8_t *k = smp + 16 * b;
        k[0] = 0x00;                                   /* predictor 0, shift 0 */
        k[1] = b == 1 ? 4 : b == 2 ? 3 : 0;            /* loop start at block 1, loop end + repeat at 2 */
        for (int j = 0; j < 14; j++) k[2 + j] = j < 7 ? 0x11 : 0xff;   /* 14 x +1, 14 x -1 */
    }
}

static uint8_t seq[256];
static uint32_t seq_n;
static void seq_begin(void) {
    static const uint8_t h[15] = {'p', 'Q', 'E', 'S', 0, 0, 0, 1, 0, 48, 0x07, 0xa1, 0x20, 4, 2};
    memcpy(seq, h, 15), seq_n = 15;
}
static void ev(const uint8_t *b, unsigned n) { memcpy(seq + seq_n, b, n), seq_n += n; }

static uint32_t render_all(PeImpSeqPlayer *p, uint32_t cap, int16_t **pcm) {
    *pcm = malloc((size_t)cap * 2 * sizeof **pcm);
    uint32_t total = 0, got;
    while (total < cap && (got = pe_imp_seq_render(p, *pcm + 2 * total, cap - total < 4096 ? cap - total : 4096)) > 0) total += got;
    return total;
}

static void made_up(void) {
    char why[200] = "";
    bank();
    /* a half-second note (48 ticks at 120 bpm), then the end */
    seq_begin();
    ev((const uint8_t[]){0x00, 0xc0, 0x00, 0x00, 0x90, 60, 127, 0x30, 0x80, 60, 0, 0x00, 0xff, 0x2f, 0x00}, 15);
    PeImpSeqPlayer *p = pe_imp_seq_open(seq, seq_n, vab, sizeof vab, smp, sizeof smp, 0, why, sizeof why);
    if (!p) printf("refused: %s\n", why);
    assert(p);
    int16_t *pcm;
    uint32_t n = render_all(p, 5 * PE_IMP_SEQ_RATE, &pcm);
    printf("half-second note: %u frames until silence (%.2f s)\n", n, n / (double)PE_IMP_SEQ_RATE);
    assert(n > PE_IMP_SEQ_RATE / 2 && n < PE_IMP_SEQ_RATE);       /* the note, then a short release */
    assert(pe_imp_seq_voices(p) == 0 && pe_imp_seq_tick(p) == 48);
    /* the square wave: 14 frames up, 14 down at the centre note; centred pan gives both sides */
    int peak = 0;
    for (uint32_t i = 1000; i < 2000; i++) peak = abs(pcm[2 * i]) > peak ? abs(pcm[2 * i]) : peak;
    assert(peak > 1500 && pcm[2 * 1000] == pcm[2 * 1000 + 1]);    /* 4096 at half gain */
    int flips = 0;
    for (uint32_t i = 1001; i < 1001 + 280; i++) flips += (pcm[2 * i] > 0) != (pcm[2 * i - 2] > 0);
    assert(flips >= 19 && flips <= 21);                            /* 28-frame period: 20 flips */
    free(pcm);
    pe_imp_seq_close(p);

    /* an octave up: twice the steps, so twice the flips */
    seq[15 + 5] = 72;
    p = pe_imp_seq_open(seq, seq_n, vab, sizeof vab, smp, sizeof smp, 0, why, sizeof why);
    render_all(p, PE_IMP_SEQ_RATE, &pcm);
    flips = 0;
    for (uint32_t i = 1001; i < 1001 + 280; i++) flips += (pcm[2 * i] > 0) != (pcm[2 * i - 2] > 0);
    assert(flips >= 39 && flips <= 41);
    free(pcm);
    pe_imp_seq_close(p);

    /* a loop section of 48 ticks (marked by controller 99 = 20 ... 30, count 127: forever) */
    seq_begin();
    ev((const uint8_t[]){0x00, 0xb0, 99, 20, 0x00, 0xb0, 6, 127, 0x00, 0x90, 60, 100, 0x30, 0x80, 60, 0,
                         0x00, 0xb0, 99, 30, 0x00, 0xff, 0x2f, 0x00}, 24);
    for (unsigned loops = 1; loops <= 3; loops++) {
        p = pe_imp_seq_open(seq, seq_n, vab, sizeof vab, smp, sizeof smp, loops, why, sizeof why);
        uint32_t frames = render_all(p, 10 * PE_IMP_SEQ_RATE, &pcm);
        printf("loop played %u time(s): %llu ticks, %.2f s\n", loops, (unsigned long long)pe_imp_seq_tick(p), frames / (double)PE_IMP_SEQ_RATE);
        assert(pe_imp_seq_tick(p) == 48ull * loops);
        free(pcm);
        pe_imp_seq_close(p);
    }
    p = pe_imp_seq_open(seq, seq_n, vab, sizeof vab, smp, sizeof smp, 0, why, sizeof why);   /* forever */
    uint32_t frames = render_all(p, 10 * PE_IMP_SEQ_RATE, &pcm);
    assert(frames == 10 * PE_IMP_SEQ_RATE && pe_imp_seq_tick(p) >= 48 * 19);
    free(pcm);
    pe_imp_seq_close(p);

    /* an empty loop (no time between the marks) can't hang: the song plays on and ends */
    seq_begin();
    ev((const uint8_t[]){0x00, 0xb0, 99, 20, 0x00, 0xb0, 99, 30, 0x00, 0xff, 0x2f, 0x00}, 12);
    p = pe_imp_seq_open(seq, seq_n, vab, sizeof vab, smp, sizeof smp, 0, why, sizeof why);
    assert(p && render_all(p, PE_IMP_SEQ_RATE, &pcm) < PE_IMP_SEQ_RATE);
    free(pcm);
    pe_imp_seq_close(p);

    /* truncated sequences end (or are refused); truncated banks are refused */
    seq_begin();
    ev((const uint8_t[]){0x00, 0xc0, 0x00, 0x00, 0x90, 60, 127, 0x30, 0x80, 60, 0, 0x00, 0xff, 0x2f, 0x00}, 15);
    for (uint32_t cut = 0; cut < seq_n; cut++) {
        uint8_t *copy = malloc(cut ? cut : 1);
        memcpy(copy, seq, cut);
        p = pe_imp_seq_open(copy, cut, vab, sizeof vab, smp, sizeof smp, 0, why, sizeof why);
        if (p) { render_all(p, 2 * PE_IMP_SEQ_RATE, &pcm); free(pcm); pe_imp_seq_close(p); }
        free(copy);
    }
    for (uint32_t cut = 0; cut < sizeof vab; cut += 97)
        assert(!pe_imp_seq_open(seq, seq_n, vab, cut, smp, sizeof smp, 0, why, sizeof why));
    assert(!pe_imp_seq_open(seq, seq_n, vab, sizeof vab, smp, 32, 0, why, sizeof why));
    printf("made-up songs: timing, pitch, loops, truncation\n");
}

/* bank headers whose sizes run past the file, by a little or by a lot */
static void damaged_banks(void) {
    char why[200] = "";
    seq_begin();
    ev((const uint8_t[]){0x00, 0xc0, 0x00, 0x00, 0x90, 60, 127, 0x30, 0x80, 60, 0, 0x00, 0xff, 0x2f, 0x00}, 15);
    bank();
    put16(vab + 18, 128);                                /* 128 programs' tones: 64 KB of header in 2.6 KB */
    assert(!pe_imp_seq_open(seq, seq_n, vab, sizeof vab, smp, sizeof smp, 0, why, sizeof why) && strstr(why, "bank sizes"));
    bank();
    put16(vab + 18, 129);                                /* more programs than a bank holds */
    assert(!pe_imp_seq_open(seq, seq_n, vab, sizeof vab, smp, sizeof smp, 0, why, sizeof why) && strstr(why, "bank sizes"));
    bank();
    put16(vab + 22, 255);                                /* more samples than a bank holds */
    assert(!pe_imp_seq_open(seq, seq_n, vab, sizeof vab, smp, sizeof smp, 0, why, sizeof why) && strstr(why, "bank sizes"));
    bank();
}

int main(void) {
    made_up();
    damaged_banks();
    printf("sequence playback passed\n");
    return 0;
}
