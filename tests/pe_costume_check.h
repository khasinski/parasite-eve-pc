/* What every built costume must hold to, whatever game it came from: shared by the disc tests. */
#ifndef PE_COSTUME_CHECK_H
#define PE_COSTUME_CHECK_H
#include <stdint.h>

#include "pe_imp_internal.h"
#include "pe_skin_build.h"
#include "pe_skin_pages.h"

static uint32_t costume_u32(const uint8_t *p) { return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }

/* The model block inside model.bin: its part records start 28 bytes in, its vertices after them. */
static const uint8_t *costume_block(const PeImpBuf *b) {
    const uint32_t records = costume_u32(b->b + costume_u32(b->b + 4) + 12) & 0x3FFFFFu;
    return b->b + (costume_u32(b->b + records + 4) & 0xFFFFFFu);
}

/* Vertices on a body part the game doesn't draw: they would be missing from the costume. */
static int costume_hidden(const PeImpBuf *b) {
    const uint8_t *m = costume_block(b);
    int n = 0;
    for (int p = 0; p < m[2]; p++) if (m[28 + 12 * p + 4] != 1) n += m[28 + 12 * p + 2] | m[28 + 12 * p + 3] << 8;
    return n;
}

/* The smallest measure of the part with the most vertices: next to nothing if the body came out flat. */
static int costume_thin(const PeImpBuf *b) {
    const uint8_t *m = costume_block(b), *part = NULL;
    int most = 0, thin = 1 << 20;
    for (int p = 0; p < m[2]; p++) {
        const uint8_t *r = m + 28 + 12 * p;
        if ((r[2] | r[3] << 8) > most) most = r[2] | r[3] << 8, part = r;
    }
    if (!part) return 0;
    const uint8_t *v = m + 28 + 12 * m[2] + 8 * (part[0] | part[1] << 8);
    for (int c = 0; c < 3; c++) {
        int lo = 32767, hi = -32768;
        for (int i = 0; i < most; i++) {
            const int at = (int16_t)(v[8 * i + 2 * c] | v[8 * i + 2 * c + 1] << 8);
            lo = at < lo ? at : lo, hi = at > hi ? at : hi;
        }
        thin = hi - lo < thin ? hi - lo : thin;
    }
    return thin;
}

/* Faces drawn half see-through (primitive kinds 0x0b and 0x10). */
static int costume_blended(const PeImpBuf *b) {
    const uint8_t *m = costume_block(b), *f = m + 28 + 12 * m[2] + 12 * (m[6] | m[7] << 8);
    int faces = 0, n = 0;
    for (int k = 0; k < 4; k++) faces += m[8 + 2 * k] | m[9 + 2 * k] << 8;
    for (int i = 0; i < faces; i++) n += f[12 * i + 3] == 0x0b || f[12 * i + 3] == 0x10;
    return n;
}

static int costume_pages(const PeSkinOut *o) { return pe_skin_pages(o->texture.b, o->texture.n); }

/* 1 if the costume is whole: nothing hidden, a body with some depth, and a texture that reads back. */
static int costume_whole(const PeSkinOut *o) {
    return costume_hidden(&o->model) == 0 && costume_thin(&o->model) >= 20 && costume_pages(o) >= 1;
}
#endif
