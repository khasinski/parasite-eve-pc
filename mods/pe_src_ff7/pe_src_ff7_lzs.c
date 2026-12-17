/* Final Fantasy VII's LZS: u32 compressed size, then LZSS (a flag byte, low bit first, 1 = a
 * literal; a reference b0 | (b1 & 0xF0) << 4 into a 4 KiB ring that starts at 0xFEE, length
 * (b1 & 15) + 3). Field and battle models and field music all use it. */
#include <stdlib.h>

#include "pe_src_ff7.h"

#define LZS_MAX (2u << 20)

static uint32_t le32(const uint8_t *p) { return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }

int ff7_lzs(const uint8_t *data, uint32_t size, uint8_t **out, uint32_t *out_size) {
    *out = NULL, *out_size = 0;
    if (size < 4) return -1;
    uint32_t n = le32(data);
    if (n > size - 4) return -1;
    const uint8_t *src = data + 4;
    uint8_t ring[4096] = {0};
    unsigned r = 0xfee;
    uint32_t cap = n * 2 + 64, len = 0, i = 0;
    uint8_t *o = malloc(cap);
    if (!o) return -1;
    while (i < n) {
        unsigned fl = src[i++];
        for (int k = 0; k < 8 && i < n; k++) {
            if (fl >> k & 1) {
                if (len == cap) {
                    if (cap >= LZS_MAX) { free(o); return -1; }
                    uint8_t *g = realloc(o, cap *= 2);
                    if (!g) { free(o); return -1; }
                    o = g;
                }
                o[len++] = ring[r] = src[i++], r = (r + 1) & 0xfff;
                continue;
            }
            if (i + 1 >= n) break;
            unsigned off = src[i] | (src[i + 1] & 0xf0u) << 4, run = (src[i + 1] & 15u) + 3;
            i += 2;
            for (unsigned j = 0; j < run; j++) {
                if (len == cap) {
                    if (cap >= LZS_MAX) { free(o); return -1; }
                    uint8_t *g = realloc(o, cap *= 2);
                    if (!g) { free(o); return -1; }
                    o = g;
                }
                uint8_t c = ring[(off + j) & 0xfff];
                o[len++] = ring[r] = c, r = (r + 1) & 0xfff;
            }
        }
    }
    *out = o, *out_size = len;
    return 0;
}
