/* See pe_hd_menu_sheet.h. */
#include "pe_hd_menu_sheet.h"

#include <math.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>

#define SHEET_W 2048
#define GUTTER 2
#define TEXELS (120 * 32)                    /* the largest cell */

void pe_hdm_cells(PeHdmCell *cells, const uint8_t *d, int count) {
    memset(cells, 0, sizeof *cells * PE_HDM_CELLS);
    for (int i = 0; i < PE_HDM_PICTURES && i < count; i++, d += 8) {
        const PeHdmCell c = {PE_HDM_PICTURE_PAGE, d[6] & 3, d[0], d[1], d[4], d[5], (uint16_t)(d[2] | d[3] << 8), 0, 0};
        if (c.w && c.h && c.w * c.h <= TEXELS && c.mode < 2 && c.u + c.w <= 256 && c.v + c.h <= 256) cells[i] = c;
    }
    for (int i = 0; i < PE_HDM_LETTERS; i++)
        cells[PE_HDM_PICTURES + i] = (PeHdmCell){PE_HDM_LETTER_PAGE, 0, (uint8_t)(i % 21 * 12), (uint8_t)(i / 21 * 12), 12, 12,
                                                 PE_HDM_LETTER_CLUT, 0, 0};
}

static unsigned texel(const PeHdmCell *c, const uint16_t *vram, int x, int y) {
    const int u = c->u + x, shift = c->mode ? 1 : 2, bits = c->mode ? 8 : 4;
    const unsigned word = vram[(c->v + y) * 1024 + c->page * 64 + (u >> shift)];
    return word >> (u & ((1 << shift) - 1)) * bits & ((1u << bits) - 1);
}

static uint16_t colour(const PeHdmCell *c, const uint16_t *vram, unsigned index) {
    return vram[(c->clut >> 6 & 511) * 1024 + (((c->clut & 63) * 16 + index) & 1023)];
}

static uint64_t fnv(uint64_t h, unsigned v) { return (h ^ v) * UINT64_C(1099511628211); }
#define FNV UINT64_C(14695981039346656037)

uint64_t pe_hdm_source(const PeHdmCell *cells, const uint16_t *vram) {
    uint64_t h = FNV;
    for (int i = 0; i < PE_HDM_CELLS; i++)
        for (int y = 0; y < cells[i].h; y++)
            for (int x = 0; x < cells[i].w; x++) h = fnv(h, colour(&cells[i], vram, texel(&cells[i], vram, x, y)));
    return h;
}

/* ---- pictures of words, written again ---- */

typedef enum Kind {
    LABEL,                                   /* small capitals in a dark box, on a coloured flag */
    SHADED,                                  /* light letters with a shadow, on nothing */
    OUTLINED,                                /* light capitals with a dark outline */
    PLATE,                                   /* capitals on a small plate */
    DIGITS                                   /* 0 to 9, five texels each */
} Kind;

typedef struct Word {
    uint8_t cell, kind;
    uint16_t ink;                            /* the palette entries its letters use, one bit each */
    uint8_t face, back;                      /* the letters' entry; the box's, the shadow's or the outline's */
    uint32_t looks;                          /* the original picture's texels, hashed: any other is only smoothed */
    const char *text;
} Word;

static const Word k_words[] = {
#include "pe_hd_menu_words.inc"
};

typedef struct Rgb { float r, g, b; } Rgb;
static Rgb rgb(uint16_t c) { return (Rgb){(c & 31) / 31.f, (c >> 5 & 31) / 31.f, (c >> 10 & 31) / 31.f}; }

typedef struct Art {                         /* one cell being drawn, premultiplied */
    int w, h, s;                             /* pixels; to a texel */
    float *px;
    uint8_t *mask;
} Art;

static void over(Art *a, int x, int y, Rgb c, float k) {
    if (x < 0 || y < 0 || x >= a->w || y >= a->h || k <= 0.f) return;
    float *p = a->px + ((size_t)y * a->w + x) * 4;
    if (k > 1.f) k = 1.f;
    p[0] = p[0] * (1 - k) + c.r * k, p[1] = p[1] * (1 - k) + c.g * k, p[2] = p[2] * (1 - k) + c.b * k, p[3] = p[3] * (1 - k) + k;
}

/* Adds a glyph to the mask; returns the pen's move. */
static float stamp(Art *a, PeHdmGlyph glyph, int cp, float em_x, float em_y, float pen, float base) {
    static uint8_t shape[200 * 200];
    int w, h, x0, y0;
    float advance = 0;
    if (!glyph(cp, em_x, em_y, shape, sizeof shape, &w, &h, &x0, &y0, &advance)) return advance;
    const int ox = (int)floorf(pen + .5f) + x0, oy = (int)floorf(base + .5f) + y0;
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            const int px = ox + x, py = oy + y;
            if (px < 0 || py < 0 || px >= a->w || py >= a->h) continue;
            uint8_t *m = &a->mask[(size_t)py * a->w + px];
            if (shape[y * w + x] > *m) *m = shape[y * w + x];
        }
    return advance;
}

/* The mask drawn in one colour, grown by `r` pixels and moved by (dx, dy). */
static void ink(Art *a, Rgb c, float r, int dx, int dy) {
    const int n = (int)ceilf(r);
    for (int y = 0; y < a->h; y++)
        for (int x = 0; x < a->w; x++) {
            float best = 0;
            for (int j = -n; j <= n; j++)
                for (int i = -n; i <= n; i++) {
                    const int px = x - dx + i, py = y - dy + j;
                    if (px < 0 || py < 0 || px >= a->w || py >= a->h) continue;
                    float k = r + 1.f - sqrtf((float)(i * i + j * j));
                    k = (k > 1.f ? 1.f : k) * a->mask[(size_t)py * a->w + px] / 255.f;
                    if (k > best) best = k;
                }
            over(a, x, y, c, best);
        }
}

typedef struct Box { int x0, y0, x1, y1; } Box;   /* x1, y1: one past */
static Box box_of(const uint8_t *index, int w, int x0, int x1, int h, unsigned set) {
    Box b = {x1, h, x0, 0};
    for (int y = 0; y < h; y++)
        for (int x = x0; x < x1; x++)
            if (set >> index[y * w + x] & 1) {
                if (x < b.x0) b.x0 = x;
                if (x >= b.x1) b.x1 = x + 1;
                if (y < b.y0) b.y0 = y;
                if (y >= b.y1) b.y1 = y + 1;
            }
    return b;
}

#define CAPITAL .698f                        /* the font's capitals, to its em */

/* `text` into the mask, its capitals `cap` texels tall from `base`, squeezed into x0..x1. Lower case letters
 * are small capitals when `small`. */
static void write_line(Art *a, PeHdmGlyph glyph, const char *text, float x0, float x1, float base, float cap, int small, int centre) {
    const float em = cap * a->s / CAPITAL, room = (x1 - x0) * a->s;
    float wide = 0;
    for (int pass = 0; pass < 2; pass++) {
        float squeeze = pass && wide > room ? room / wide : 1.f, pen = x0 * a->s;
        if (pass && !centre && wide < room) squeeze = room / wide > 1.15f ? 1.15f : room / wide;
        if (pass && centre && wide * squeeze < room) pen += (room - wide * squeeze) / 2;
        for (const char *t = text; *t; t++) {
            int cp = (unsigned char)*t;
            float size = em;
            if (small && cp >= 'a' && cp <= 'z') cp -= 32, size *= .74f;
            if (small && cp == ' ') size *= .45f;
            float advance = 0;
            int w, h, gx, gy;
            if (pass) advance = stamp(a, glyph, cp, size * squeeze, size, pen, base * a->s);
            else glyph(cp, size, size, NULL, 0, &w, &h, &gx, &gy, &advance);
            if (pass) pen += advance;
            else wide += advance;
        }
    }
}

/* Larger, of `rgba` with the letters taken out. */
static int lay(Art *a, const uint8_t *rgba, int w, int h) {
    uint8_t *big = malloc((size_t)a->w * a->h * 4);
    if (!big) return -1;
    pe_hdm_scale(rgba, w, h, a->s, 0, big, a->w * 4);
    for (int i = 0; i < a->w * a->h; i++) {
        const uint8_t *p = big + i * 4;
        over(a, i % a->w, i / a->w, (Rgb){p[0] / 255.f, p[1] / 255.f, p[2] / 255.f}, p[3] / 255.f);
    }
    free(big);
    return 0;
}

static void put(uint8_t *p, uint16_t c, int on) {
    const Rgb k = rgb(c);
    p[0] = (uint8_t)(k.r * 255.f + .5f), p[1] = (uint8_t)(k.g * 255.f + .5f), p[2] = (uint8_t)(k.b * 255.f + .5f), p[3] = on ? 255 : 0;
}

static int draw_word(Art *a, const Word *word, const uint8_t *index, const uint16_t *pal, int w, int h, PeHdmGlyph glyph) {
    static uint8_t flat[TEXELS * 4];
    const float s = (float)a->s;
    const Rgb face = rgb(pal[word->face]), back = rgb(pal[word->back]);
    const Box b = box_of(index, w, 0, w, h, word->ink);
    if (b.x1 <= b.x0) return -1;
    if (word->kind == LABEL) {               /* the flag, then the box over it, then the letters */
        const unsigned boxed = word->ink | 1u << word->back;
        for (int y = 0; y < h; y++)
            for (int x = 0; x < w; x++) {
                int from = x, row = y;       /* the flag goes on under the box: the nearest of its texels */
                while (from < w && (boxed >> index[row * w + from] & 1 || !index[row * w + from])) from++;
                if (from == w)
                    for (row = 0, from = x; row < h - 1 && (boxed >> index[row * w + from] & 1 || !index[row * w + from]);) row++;
                const int i = index[row * w + from];
                put(flat + (y * w + x) * 4, pal[boxed >> i & 1 ? word->back : i], index[y * w + x] && !(boxed >> index[y * w + x] & 1));
            }
        if (lay(a, flat, w, h)) return -1;
        for (int i = 0; i < w * h; i++) put(flat + i * 4, pal[word->back], boxed >> index[i] & 1);
        if (lay(a, flat, w, h)) return -1;
        write_line(a, glyph, word->text, (float)b.x0, (float)b.x1, (float)b.y1, (float)(b.y1 - b.y0), 1, 0);
        ink(a, face, s * .06f, 0, 0);
    } else if (word->kind == SHADED) {
        write_line(a, glyph, word->text, (float)b.x0, (float)b.x1, (float)b.y1, (float)(b.y1 - b.y0), 0, 0);
        ink(a, back, s * .08f, (int)(s * .8f), (int)(s * .8f));
        ink(a, face, s * .04f, 0, 0);
    } else if (word->kind == OUTLINED) {
        write_line(a, glyph, word->text, (float)b.x0, (float)b.x1, (float)b.y1, (float)(b.y1 - b.y0), 0, 1);
        ink(a, back, s * .9f, 0, 0);
        ink(a, face, s * .08f, 0, 0);
    } else {                                 /* on a plate: each letter's texels as the plate beside them */
        for (int y = 0; y < h; y++)
            for (int x = 0; x < w; x++) {
                int from = x;
                while (from < w && word->ink >> index[y * w + from] & 1) from++;
                if (from == w)
                    for (from = x; from > 0 && word->ink >> index[y * w + from] & 1;) from--;
                const int i = word->ink >> index[y * w + from] & 1 ? word->back : index[y * w + from];
                put(flat + (y * w + x) * 4, pal[i], i != 0);
            }
        if (lay(a, flat, w, h)) return -1;
        if (word->kind == PLATE) write_line(a, glyph, word->text, (float)b.x0, (float)b.x1, (float)b.y1, (float)(b.y1 - b.y0), 0, 1);
        else
            for (int i = 0; i < 10; i++) {
                const char digit[2] = {(char)('0' + i), 0};
                write_line(a, glyph, digit, (float)i * 5, (float)i * 5 + 4, (float)b.y1, (float)(b.y1 - b.y0), 0, 1);
            }
        ink(a, face, s * .05f, 0, 0);
    }
    return 0;
}

/* ---- the font, written again ---- */

static const char k_letters[] = "0123456789+-=*% ABCDEFGHIJKLMNOPQRSTUVWXYZ&!?\"'.abcdefghijklmnopqrstuvwxyz:,/";
#define PE_HDM_FONT_LOOKS UINT32_C(0xdc0a9390)      /* the USA font; any other (a pack's, F1 > Font) is smoothed */

static int draw_letter(Art *a, int code, const uint8_t *index, const uint16_t *pal, PeHdmGlyph glyph) {
    const int cp = k_letters[code];
    const float s = (float)a->s, em = 8.f * s / CAPITAL;     /* capitals: eight texels, standing on the ninth row */
    const Box b = box_of(index, 12, 0, 12, 12, 1u << 1);
    int w, h, x0, y0;
    float advance;
    if (b.x1 <= b.x0 || !glyph(cp, em, em, NULL, 0, &w, &h, &x0, &y0, &advance) || w <= 0) return -1;
    const float room = (b.x1 - b.x0) * s;    /* the original's width, or near it: the game's own spacing stays */
    float squeeze = room / w;
    squeeze = squeeze > 1.12f ? 1.12f : squeeze < .8f ? .8f : squeeze;
    const float pen = (b.x0 + b.x1) * .5f * s - (x0 + w * .5f) * squeeze;
    stamp(a, glyph, cp, em * squeeze, em, pen < -x0 * squeeze ? -x0 * squeeze : pen, 9.f * s);
    ink(a, rgb(pal[2]), s * .06f, (int)(s * .8f), (int)(s * .8f));
    ink(a, rgb(pal[1]), s * .05f, 0, 0);
    return 0;
}

/* ---- the sheet ---- */

static uint32_t looks(const uint8_t *index, int n) {
    uint64_t h = FNV;
    for (int i = 0; i < n; i++) h = fnv(h, index[i]);
    return (uint32_t)(h ^ h >> 32);
}

uint32_t pe_hdm_looks(const PeHdmCell *cells, const uint16_t *vram, int first, int count) {
    uint32_t sum = 0;
    uint8_t index[TEXELS];
    for (int i = first; i < first + count; i++) {
        for (int k = 0; k < cells[i].w * cells[i].h; k++) index[k] = (uint8_t)texel(&cells[i], vram, k % cells[i].w, k / cells[i].w);
        sum = sum * 16777619u ^ looks(index, cells[i].w * cells[i].h);
    }
    return sum;
}

int pe_hdm_build(PeHdmSheet *sheet, const PeHdmCell *cells, const uint16_t *vram, int scale, PeHdmStyle style, PeHdmGlyph glyph) {
    int x = 0, y = 0, row = 0, order[PE_HDM_CELLS], n = 0;
    memset(sheet, 0, sizeof *sheet);
    memcpy(sheet->cell, cells, sizeof sheet->cell);
    for (int i = 0; i < PE_HDM_CELLS; i++) {  /* tallest first, in rows */
        if (!cells[i].w) continue;
        int k = n++;
        for (; k && cells[order[k - 1]].h < cells[i].h; k--) order[k] = order[k - 1];
        order[k] = i;
    }
    for (int k = 0; k < n; k++) {
        PeHdmCell *c = &sheet->cell[order[k]];
        const int w = c->w * scale + 2 * GUTTER, h = c->h * scale + 2 * GUTTER;
        if (x + w > SHEET_W) x = 0, y += row, row = 0;
        c->x = x + GUTTER, c->y = y + GUTTER;
        x += w;
        if (h > row) row = h;
    }
    sheet->scale = scale, sheet->w = SHEET_W, sheet->h = y + row;
    if (sheet->h <= 0 || sheet->h > 4096 || !(sheet->rgba = calloc((size_t)sheet->w * sheet->h, 4))) return -1;
    const int font_known = style == PE_HDM_REDRAWN && glyph &&
                           pe_hdm_looks(cells, vram, PE_HDM_PICTURES, PE_HDM_LETTERS) == PE_HDM_FONT_LOOKS;
    for (int k = 0; k < n; k++) {
        const int id = order[k];
        const PeHdmCell *c = &sheet->cell[id];
        uint8_t index[TEXELS], rgba[TEXELS * 4], *to = sheet->rgba + ((size_t)c->y * sheet->w + c->x) * 4;
        uint16_t pal[16];
        for (int i = 0; i < c->w * c->h; i++) {
            index[i] = (uint8_t)texel(c, vram, i % c->w, i / c->w);
            const uint16_t v = colour(c, vram, index[i]);
            put(rgba + i * 4, v, v != 0);
        }
        for (unsigned i = 0; i < 16; i++) pal[i] = colour(c, vram, i);
        const Word *word = NULL;
        for (size_t i = 0; i < sizeof k_words / sizeof *k_words; i++)
            if (k_words[i].cell == id && k_words[i].looks == looks(index, c->w * c->h)) word = &k_words[i];
        int drawn = 0;
        if (style == PE_HDM_REDRAWN && glyph && (word || (font_known && id >= PE_HDM_PICTURES))) {
            Art a = {c->w * scale, c->h * scale, scale, NULL, NULL};
            a.px = calloc((size_t)a.w * a.h, 4 * sizeof *a.px), a.mask = calloc((size_t)a.w, (size_t)a.h);
            if (a.px && a.mask) drawn = !(word ? draw_word(&a, word, index, pal, c->w, c->h, glyph) : draw_letter(&a, id - PE_HDM_PICTURES, index, pal, glyph));
            for (int py = 0; drawn && py < a.h; py++)
                for (int px = 0; px < a.w; px++) {
                    const float *p = a.px + ((size_t)py * a.w + px) * 4;
                    uint8_t *d = to + ((size_t)py * sheet->w + px) * 4;
                    for (int i = 0; i < 3; i++) d[i] = p[3] > .002f ? (uint8_t)(p[i] / p[3] * 255.f + .5f) : 0;
                    d[3] = (uint8_t)(p[3] * 255.f + .5f);
                }
            free(a.px);
            free(a.mask);
            sheet->redrawn += drawn;
        }
        if (!drawn) pe_hdm_scale(rgba, c->w, c->h, scale, word || id >= PE_HDM_PICTURES || c->h <= 8, to, sheet->w * 4);
        /* the edges go on into the gutter, so filtering never reads a neighbour */
        const int w = c->w * scale, h = c->h * scale;
        for (int py = -GUTTER; py < h + GUTTER; py++)
            for (int px = -GUTTER; px < w + GUTTER; px++) {
                if (px >= 0 && py >= 0 && px < w && py < h) { px = w - 1; continue; }
                const int qx = px < 0 ? 0 : px >= w ? w - 1 : px, qy = py < 0 ? 0 : py >= h ? h - 1 : py;
                memcpy(to + ((ptrdiff_t)py * sheet->w + px) * 4, to + ((size_t)qy * sheet->w + qx) * 4, 4);
            }
    }
    return 0;
}

void pe_hdm_free(PeHdmSheet *sheet) {
    free(sheet->rgba);
    sheet->rgba = NULL;
}

/* One axis: texels a..b of a primitive `size` wide. Mirrored ones run from the last texel to one before the first;
 * a slice of a bar shows one texel all along. */
static int span(int a, int b, int size, float *from, float *to, int *low, int *count) {
    if (a == b) return *from = *to = a + .5f, *low = a, *count = 1, 1;
    if (((a - b) & 255) == size && a + 1 >= size) return *from = (float)(a + 1), *to = (float)(a + 1 - size), *low = a + 1 - size, *count = size, 1;
    if (((b - a) & 255) == (size & 255)) return *from = (float)a, *to = (float)(a + size), *low = a, *count = size, 1;
    if (b > a) return *from = (float)a, *to = (float)b, *low = a, *count = b - a, 1;
    return 0;
}

int pe_hdm_find(const PeHdmSheet *sheet, int page, int mode, unsigned clut, int u0, int v0, int u1, int v1, int w, int h, float *rect) {
    float x0, x1, y0, y1;
    int u, v, uw, vh, best = -1;
    if (!sheet->rgba && !sheet->w) return 0;
    if (!span(u0, u1, w, &x0, &x1, &u, &uw) || !span(v0, v1, h, &y0, &y1, &v, &vh)) return 0;
    for (int i = 0; i < PE_HDM_CELLS; i++) {
        const PeHdmCell *c = &sheet->cell[i];
        if (!c->w || c->page != page || c->mode != mode || c->clut != clut || u < c->u || v < c->v || u + uw > c->u + c->w ||
            v + vh > c->v + c->h)
            continue;
        if (best < 0 || c->w * c->h < sheet->cell[best].w * sheet->cell[best].h) best = i;
    }
    if (best < 0) return 0;
    const PeHdmCell *c = &sheet->cell[best];
    rect[0] = c->x + (x0 - c->u) * sheet->scale, rect[1] = c->y + (y0 - c->v) * sheet->scale;
    rect[2] = c->x + (x1 - c->u) * sheet->scale, rect[3] = c->y + (y1 - c->v) * sheet->scale;
    return 1;
}
