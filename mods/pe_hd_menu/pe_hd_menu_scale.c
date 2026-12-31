/* Pictures made larger. Drawings go through xBR (Hyllian's rule: find where an edge crosses a pixel's corner and
 * cut it there), three doublings; photographs, whose texels all differ, through a cubic. Colours are premultiplied,
 * so transparent texels never bleed in. */
#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "pe_hd_menu_sheet.h"

typedef struct Px { float r, g, b, a; } Px;

static float dist(const Px *p, const Px *q) {
    const float r = p->r - q->r, g = p->g - q->g, b = p->b - q->b, y = r * .299f + g * .587f + b * .114f;
    return fabsf(y) * 48.f + fabsf(b - y) * 3.95f + fabsf(r - y) * 4.28f + fabsf(p->a - q->a) * 60.f;
}
static int differ(const Px *p, const Px *q) { return dist(p, q) > .6f; }
static int alike(const Px *p, const Px *q) { return dist(p, q) <= 4.f; }

static void mix(Px *to, const Px *c, float k) {
    to->r += (c->r - to->r) * k, to->g += (c->g - to->g) * k, to->b += (c->b - to->b) * k, to->a += (c->a - to->a) * k;
}

/* in: w x h; out: 2w x 2h. */
static void twice(const Px *in, int w, int h, Px *out) {
    static const int turn[4][4] = {{1, 0, 0, 1}, {0, -1, 1, 0}, {-1, 0, 0, -1}, {0, 1, -1, 0}};
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            Px *cell[4];
            for (int i = 0; i < 4; i++) *(cell[i] = &out[(y * 2 + i / 2) * w * 2 + x * 2 + i % 2]) = in[y * w + x];
            for (int t = 0; t < 4; t++) {
                const int *m = turn[t];
#define AT(name, dx, dy)                                                                                            \
    int name##x = x + m[0] * (dx) + m[1] * (dy), name##y = y + m[2] * (dx) + m[3] * (dy);                           \
    name##x = name##x < 0 ? 0 : name##x >= w ? w - 1 : name##x, name##y = name##y < 0 ? 0 : name##y >= h ? h - 1 : name##y; \
    const Px *name = &in[name##y * w + name##x]
                AT(E, 0, 0); AT(F, 1, 0); AT(H, 0, 1);
                if (!differ(E, F) || !differ(E, H)) continue;
                AT(B, 0, -1); AT(C, 1, -1); AT(D, -1, 0); AT(G, -1, 1); AT(I, 1, 1);
                AT(F4, 2, 0); AT(I4, 2, 1); AT(H5, 0, 2); AT(I5, 1, 2);
#undef AT
                const float along = dist(E, C) + dist(E, G) + dist(I, F4) + dist(I, H5) + 4.f * dist(H, F);
                const float across = dist(H, D) + dist(H, I5) + dist(F, I4) + dist(F, B) + 4.f * dist(E, I);
                if (along >= across || !((!alike(F, B) && !alike(H, D)) || (alike(E, I) && !alike(F, I4) && !alike(H, I5)) ||
                                         alike(E, G) || alike(E, C)))
                    continue;
                const float fg = dist(F, G), hc = dist(H, C);
                const int low = 2.f * fg <= hc && differ(E, G) && differ(D, G);
                const int high = fg >= 2.f * hc && differ(E, C) && differ(B, C);
                const Px *c = dist(E, F) <= dist(E, H) ? F : H;
                /* the corner's quarter pixel, then the ones beside it, turned as the corner is */
#define QUARTER(sx, sy) cell[((m[2] * (sx) + m[3] * (sy) + 1) / 2) * 2 + (m[0] * (sx) + m[1] * (sy) + 1) / 2]
                mix(QUARTER(1, 1), c, low && high ? .875f : low || high ? .75f : .5f);
                if (low) mix(QUARTER(-1, 1), c, .25f);
                if (high) mix(QUARTER(1, -1), c, .25f);
#undef QUARTER
            }
        }
}

static float weight(float x) {               /* Mitchell */
    x = fabsf(x);
    if (x < 1.f) return (7.f * x * x * x - 12.f * x * x + 16.f / 3.f) / 6.f;
    return x < 2.f ? (-7.f / 3.f * x * x * x + 12.f * x * x - 20.f * x + 32.f / 3.f) / 6.f : 0.f;
}

static void cubic(const Px *in, int w, int h, int s, Px *out) {
    for (int y = 0; y < h * s; y++)
        for (int x = 0; x < w * s; x++) {
            const float fx = (x + .5f) / s - .5f, fy = (y + .5f) / s - .5f;
            const int ix = (int)floorf(fx), iy = (int)floorf(fy);
            Px o = {0, 0, 0, 0};
            for (int j = -1; j < 3; j++)
                for (int i = -1; i < 3; i++) {
                    const int px = ix + i < 0 ? 0 : ix + i >= w ? w - 1 : ix + i, py = iy + j < 0 ? 0 : iy + j >= h ? h - 1 : iy + j;
                    const float k = weight(fx - (float)(ix + i)) * weight(fy - (float)(iy + j));
                    const Px *p = &in[py * w + px];
                    o.r += p->r * k, o.g += p->g * k, o.b += p->b * k, o.a += p->a * k;
                }
            out[y * w * s + x] = o;
        }
}

/* A photograph has nearly as many colours as texels. */
static int photograph(const uint8_t *rgba, int w, int h) {
    uint8_t seen[4096] = {0};
    int colours = 0;
    if (w < 24 || h < 24) return 0;
    for (int i = 0; i < w * h; i++) {
        const int c = (rgba[i * 4] >> 4) << 8 | (rgba[i * 4 + 1] >> 4) << 4 | rgba[i * 4 + 2] >> 4;
        if (rgba[i * 4 + 3] && !seen[c]) seen[c] = 1, colours++;
    }
    return colours > 48;
}

static uint8_t byte(float v) { return v <= 0.f ? 0 : v >= 1.f ? 255 : (uint8_t)(v * 255.f + .5f); }

void pe_hdm_scale(const uint8_t *rgba, int w, int h, int scale, int text, uint8_t *out, int pitch) {
    const size_t n = (size_t)w * h;
    Px *a = malloc(n * 64 * sizeof *a), *b = malloc(n * 64 * sizeof *b);
    if (a && b) {
        for (size_t i = 0; i < n; i++) {
            const float k = rgba[i * 4 + 3] / 255.f;
            a[i] = (Px){rgba[i * 4] / 255.f * k, rgba[i * 4 + 1] / 255.f * k, rgba[i * 4 + 2] / 255.f * k, k};
        }
        int side = 8;                        /* xBR always goes to 8, for its smoothest curves */
        if (text) {                          /* doubled as it is first, so only the edges are soft */
            for (int i = 0; i < w * h * 4; i++) b[i] = a[i / (w * 2) / 2 * w + i % (w * 2) / 2];
            cubic(b, w * 2, h * 2, (side = scale) / 2, a);
            memcpy(b, a, n * side * side * sizeof *b);
        } else if (photograph(rgba, w, h)) cubic(a, w, h, side = scale, b);
        else {
            twice(a, w, h, b), twice(b, w * 2, h * 2, a), twice(a, w * 4, h * 4, b);
        }
        const int step = side / scale;
        for (int y = 0; y < h * scale; y++)
            for (int x = 0; x < w * scale; x++) {
                Px o = {0, 0, 0, 0};
                for (int j = 0; j < step; j++)
                    for (int i = 0; i < step; i++) {
                        const Px *p = &b[(size_t)(y * step + j) * w * side + x * step + i];
                        o.r += p->r, o.g += p->g, o.b += p->b, o.a += p->a;
                    }
                uint8_t *d = out + (size_t)y * pitch + x * 4;
                if (o.a > .002f) d[0] = byte(o.r / o.a), d[1] = byte(o.g / o.a), d[2] = byte(o.b / o.a), d[3] = byte(o.a / (step * step));
                else memset(d, 0, 4);
            }
    }
    free(a);
    free(b);
}
