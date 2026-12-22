/* The texture of a custom model: see pe_imp_atlas.h.
 *
 *   islands  triangles that share texture corners (and a material) are one piece of the unwrapping
 *   pieces   an island wider than `piece` is cut in two, across its longer side, until none is
 *   layout   each piece's box, at one scale for all, on shelves; a smaller scale until everything fits.
 *            Boxes on the same part of the picture (mirrored halves) are laid out once
 *   texels   each averaged over the source texels it stands for, of those its triangles cover (what lies
 *            beside a piece in the picture is another piece's, or nothing); the ones with none take a
 *            neighbour's colour; a transparent one is palette entry 0
 *   colours  a palette per piece (pieces share rows past 256), by median cut */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pe_imp_atlas.h"

#define PAGE_W 256
#define PAGE_H 255                               /* a face's v stops at 254 */
#define EDGE 1                                   /* texels round a piece, for a read just past its edge */
#define GAP 1                                    /* and one between two pieces' edges */
#define INNER_MAX (PAGE_H - 2 * EDGE - GAP)
#define TAPS_MAX 16                              /* source texels averaged per texel, each way */

typedef struct { double u0, v0, u1, v1, du, dv; uint32_t first, count; uint32_t material; int w, h, x, y, page, same, row; } Piece;
typedef struct {
    const PeImpMesh *m;
    uint32_t *order;                             /* triangles, piece by piece */
    Piece *piece;
    uint32_t pieces, cap;
} Work;

void pe_imp_atlas_free(PeImpAtlas *a) {
    if (!a) return;
    free(a->image), free(a->pal), free(a->face);
    memset(a, 0, sizeof *a);
}

static const PeImpPicture *picture_of(const PeImpMesh *m, uint32_t material) {
    const int p = m->material[material].picture;
    return p < 0 ? NULL : &m->picture[p];
}

static void uv_of(const PeImpMesh *m, uint32_t tri, int k, double *u, double *v) {
    const PeImpMeshTri *t = &m->tri[tri];
    const int flat = m->material[t->material].picture < 0;       /* one colour: one spot */
    *u = flat ? 0 : m->vert[t->v[k]].uv[0], *v = flat ? 0 : m->vert[t->v[k]].uv[1];
}

/* ---- islands ---- */
typedef struct { uint32_t material, tri; int64_t u, v; } Corner;

static int corner_cmp(const void *pa, const void *pb) {
    const Corner *a = pa, *b = pb;
    if (a->material != b->material) return a->material < b->material ? -1 : 1;
    if (a->u != b->u) return a->u < b->u ? -1 : 1;
    if (a->v != b->v) return a->v < b->v ? -1 : 1;
    return (a->tri > b->tri) - (a->tri < b->tri);
}

static uint32_t root(uint32_t *par, uint32_t i) {
    while (par[i] != i) par[i] = par[par[i]], i = par[i];
    return i;
}

typedef struct { uint32_t root, tri; } Member;
static int member_cmp(const void *pa, const void *pb) {
    const Member *a = pa, *b = pb;
    if (a->root != b->root) return a->root < b->root ? -1 : 1;
    return (a->tri > b->tri) - (a->tri < b->tri);
}

static int add_piece(Work *w, uint32_t first, uint32_t count) {
    if (w->pieces == w->cap) {
        const uint32_t cap = w->cap ? 2 * w->cap : 256;
        Piece *p = realloc(w->piece, cap * sizeof *p);
        if (!p) return -1;
        w->piece = p, w->cap = cap;
    }
    Piece *p = &w->piece[w->pieces++];
    memset(p, 0, sizeof *p);
    p->first = first, p->count = count, p->material = w->m->tri[w->order[first]].material;
    for (uint32_t i = 0; i < count; i++)
        for (int k = 0; k < 3; k++) {
            double u, v;
            uv_of(w->m, w->order[first + i], k, &u, &v);
            if ((!i && !k) || u < p->u0) p->u0 = u;
            if ((!i && !k) || u > p->u1) p->u1 = u;
            if ((!i && !k) || v < p->v0) p->v0 = v;
            if ((!i && !k) || v > p->v1) p->v1 = v;
        }
    return 0;
}

static int islands(Work *w) {
    const uint32_t n = w->m->tris;
    Corner *c = malloc((size_t)n * 3 * sizeof *c);
    uint32_t *par = malloc((size_t)n * sizeof *par);
    Member *mb = malloc((size_t)n * sizeof *mb);
    int rc = -1;
    if (!c || !par || !mb) goto out;
    for (uint32_t t = 0; t < n; t++) {
        par[t] = t;
        for (int k = 0; k < 3; k++) {
            double u, v;
            uv_of(w->m, t, k, &u, &v);
            c[3 * t + (uint32_t)k] = (Corner){w->m->tri[t].material, t, (int64_t)floor(u * 65536 + 0.5), (int64_t)floor(v * 65536 + 0.5)};
        }
    }
    qsort(c, (size_t)n * 3, sizeof *c, corner_cmp);
    for (uint32_t i = 1; i < 3 * n; i++)
        if (c[i].material == c[i - 1].material && c[i].u == c[i - 1].u && c[i].v == c[i - 1].v) {
            const uint32_t a = root(par, c[i].tri), b = root(par, c[i - 1].tri);
            if (a < b) par[b] = a; else par[a] = b;
        }
    for (uint32_t t = 0; t < n; t++) mb[t] = (Member){root(par, t), t};
    qsort(mb, n, sizeof *mb, member_cmp);
    for (uint32_t t = 0; t < n; t++) w->order[t] = mb[t].tri;
    for (uint32_t t = 0, first = 0; t < n; t++)
        if (t + 1 == n || mb[t + 1].root != mb[t].root) {
            if (add_piece(w, first, t + 1 - first)) goto out;
            first = t + 1;
        }
    rc = 0;
out:
    free(c), free(par), free(mb);
    return rc;
}

/* ---- pieces at a scale ---- */
static int side(double span, uint32_t texels, double scale) {
    const double s = ceil(span * texels * scale - 1e-6) + 1;
    return s < 1 ? 1 : s > INNER_MAX ? INNER_MAX : (int)s;        /* a wider one gives up detail alone */
}

static void size_of(const PeImpMesh *m, double scale, Piece *p) {
    const PeImpPicture *pic = picture_of(m, p->material);
    p->w = pic ? side(p->u1 - p->u0, pic->w, scale) : 1, p->h = pic ? side(p->v1 - p->v0, pic->h, scale) : 1;
}

/* Cut every piece wider than `most` by its triangles' middles; a single triangle stays whole. */
static int cut(Work *w, double scale, int most) {
    for (uint32_t i = 0; i < w->pieces; i++) {
        for (;;) {
            Piece p = w->piece[i];
            size_of(w->m, scale, &p);
            if (p.count < 2 || (p.w <= most && p.h <= most)) break;
            const int down = p.h > p.w;
            const double mid = down ? (p.v0 + p.v1) / 2 : (p.u0 + p.u1) / 2;
            uint32_t lo = p.first, hi = p.first + p.count;
            while (lo < hi) {
                double u, v, s = 0;
                for (int k = 0; k < 3; k++) uv_of(w->m, w->order[lo], k, &u, &v), s += down ? v : u;
                if (s / 3 < mid) lo++;
                else { const uint32_t t = w->order[--hi]; w->order[hi] = w->order[lo], w->order[lo] = t; }
            }
            uint32_t left = lo - p.first;
            if (!left || left == p.count) left = p.count / 2;      /* all on one side: halve the list */
            const uint32_t at = w->pieces;
            if (add_piece(w, p.first, left) || add_piece(w, p.first + left, p.count - left)) return -1;
            w->piece[i] = w->piece[at], w->piece[at] = w->piece[at + 1], w->pieces--;
        }
    }
    return 0;
}

/* Pieces inside another's box on the same material use that one's texels. Each box is first moved to
 * the picture itself (du, dv whole repeats away). */
#define SHARE_MAX 4096                           /* each is compared with each */
static void share(Work *w) {
    for (uint32_t i = 0; i < w->pieces; i++) {
        Piece *a = &w->piece[i];
        a->same = -1, a->du = floor(a->u0 + 1e-6), a->dv = floor(a->v0 + 1e-6);
        a->u0 -= a->du, a->u1 -= a->du, a->v0 -= a->dv, a->v1 -= a->dv;
    }
    for (uint32_t i = 0; i < w->pieces && w->pieces <= SHARE_MAX; i++) {
        Piece *a = &w->piece[i];
        const PeImpPicture *pic = picture_of(w->m, a->material);
        const double eu = pic ? 0.5 / pic->w : 0, ev = pic ? 0.5 / pic->h : 0;
        for (uint32_t k = 0; k < w->pieces && a->same < 0; k++) {
            const Piece *b = &w->piece[k];       /* an earlier one only if it has texels of its own: no circles */
            if (k == i || b->material != a->material || (k < i && b->same >= 0)) continue;
            if (a->u0 >= b->u0 - eu && a->u1 <= b->u1 + eu && a->v0 >= b->v0 - ev && a->v1 <= b->v1 + ev) a->same = (int)k;
        }
    }
    for (uint32_t i = 0; i < w->pieces; i++)
        while (w->piece[i].same >= 0 && w->piece[w->piece[i].same].same >= 0) w->piece[i].same = w->piece[w->piece[i].same].same;
}

static _Thread_local const Piece *t_sort;        /* qsort has no context of its own */
static int tall_cmp(const void *pa, const void *pb) {
    const uint32_t *ia = pa, *ib = pb;
    const Piece *a = &t_sort[*ia], *b = &t_sort[*ib];
    if (a->h != b->h) return b->h - a->h;
    if (a->w != b->w) return b->w - a->w;
    return (a->first > b->first) - (a->first < b->first);
}

/* On shelves, tallest first, each on the first page with room. 1 if all fit. */
static int lay_out(Work *w, double scale, int pages, uint32_t *by) {
    int cx[4] = {0}, cy[4] = {0}, shelf[4] = {0};
    uint32_t n = 0;
    for (uint32_t i = 0; i < w->pieces; i++) if (w->piece[i].same < 0) size_of(w->m, scale, &w->piece[i]), by[n++] = i;
    t_sort = w->piece;
    qsort(by, n, sizeof *by, tall_cmp);
    for (uint32_t i = 0; i < n; i++) {
        Piece *p = &w->piece[by[i]];
        const int pw = p->w + 2 * EDGE + GAP, ph = p->h + 2 * EDGE + GAP;
        int g = 0;
        for (; g < pages; g++) {
            if (cx[g] + pw <= PAGE_W && cy[g] + ph <= PAGE_H) break;
            if (cy[g] + shelf[g] + ph <= PAGE_H) { cx[g] = 0, cy[g] += shelf[g], shelf[g] = 0; break; }
        }
        if (g == pages) return 0;
        p->page = g, p->x = cx[g] + EDGE, p->y = cy[g] + EDGE;
        cx[g] += pw;
        if (ph > shelf[g]) shelf[g] = ph;
    }
    return 1;
}

/* ---- texels ---- */
static uint32_t wrap(double t, uint32_t n) {
    t -= floor(t);
    const uint32_t i = (uint32_t)(t * n);
    return i < n ? i : n - 1;
}

/* Set the mask of every source texel whose middle is in this triangle, moved as its piece is. */
static void cover(const PeImpMesh *m, uint32_t tri, const Piece *p, const PeImpPicture *pic, uint8_t *mask, uint8_t set) {
    double x[3], y[3];
    for (int k = 0; k < 3; k++) uv_of(m, tri, k, &x[k], &y[k]), x[k] = (x[k] - p->du) * pic->w, y[k] = (y[k] - p->dv) * pic->h;
    const double area = (x[1] - x[0]) * (y[2] - y[0]) - (x[2] - x[0]) * (y[1] - y[0]), turn = area < 0 ? -1 : 1;
    if (area == 0) return;
    const double top = fmin(y[0], fmin(y[1], y[2])), end = fmax(y[0], fmax(y[1], y[2]));
    for (double cy = floor(top) + 0.5; cy <= end; cy++) {
        double lo = fmin(x[0], fmin(x[1], x[2])), hi = fmax(x[0], fmax(x[1], x[2]));
        for (int k = 0; k < 3; k++) {                        /* each edge trims the row */
            const int q = (k + 1) % 3;
            const double ex = (x[q] - x[k]) * turn, ey = (y[q] - y[k]) * turn;      /* inside: ex (cy-y) - ey (cx-x) >= 0 */
            if (ey == 0) { if (ex * (cy - y[k]) < 0) hi = lo - 1; continue; }
            const double at = x[k] + ex * (cy - y[k]) / ey;
            if (ey > 0) hi = fmin(hi, at);
            else lo = fmax(lo, at);
        }
        uint8_t *row = mask + (size_t)wrap(cy / pic->h, pic->h) * pic->w;
        for (double cx = ceil(lo - 0.5) + 0.5; cx <= hi; cx++) row[wrap(cx / pic->w, pic->w)] = set;
    }
}

/* The mask of a laid-out piece and of those that share its texels, set or cleared. 0, or 1 when its
 * triangles lie over each other, or repeat the picture, so often that all of its box counts as covered
 * (a tiled cloth has no neighbours in it). */
static int cover_piece(const Work *w, uint32_t i, const PeImpPicture *pic, uint8_t *mask, uint8_t set) {
    const Piece *host = &w->piece[i];
    const int sharing = w->pieces <= SHARE_MAX;
    const double box = ((host->u1 - host->u0) * pic->w + 1) * ((host->v1 - host->v0) * pic->h + 1);
    const double most = fmin(32 * box + 1e5, 16.0 * pic->w * pic->h + 1e5);
    double work = 0;                                         /* source texels to look at */
    for (int pass = 0; pass < 2; pass++)
        for (uint32_t k = sharing ? 0 : i; k < (sharing ? w->pieces : i + 1); k++) {
            const Piece *p = &w->piece[k];
            if (k != i && p->same != (int)i) continue;
            for (uint32_t t = 0; t < p->count; t++) {
                const uint32_t tri = w->order[p->first + t];
                if (pass) { cover(w->m, tri, p, pic, mask, set); continue; }
                double u[3], v[3];
                for (int c = 0; c < 3; c++) uv_of(w->m, tri, c, &u[c], &v[c]);
                work += ((fmax(u[0], fmax(u[1], u[2])) - fmin(u[0], fmin(u[1], u[2]))) * pic->w + 1) *
                        ((fmax(v[0], fmax(v[1], v[2])) - fmin(v[0], fmin(v[1], v[2]))) * pic->h + 1);
                if (!(work <= most)) return 1;
            }
        }
    return 0;
}

/* The colour at (u, v) averaged over the du x dv of the picture round it that `mask` (NULL: all) has:
 * 15 bits, 0 where it is see-through; -1 where the mask has none. */
static int sample(const PeImpMesh *m, uint32_t material, const uint8_t *mask, double u, double v, double du, double dv) {
    const PeImpMeshMaterial *mt = &m->material[material];
    const PeImpPicture *pic = picture_of(m, material);
    double sum[3] = {1, 1, 1}, clear = 0, count = 0;
    if (pic) {
        int nx = (int)ceil(du * pic->w), ny = (int)ceil(dv * pic->h);
        nx = nx < 1 ? 1 : nx > TAPS_MAX ? TAPS_MAX : nx, ny = ny < 1 ? 1 : ny > TAPS_MAX ? TAPS_MAX : ny;
        sum[0] = sum[1] = sum[2] = 0;
        for (int y = 0; y < ny; y++)
            for (int x = 0; x < nx; x++) {
                const size_t at = (size_t)wrap(v + dv * ((y + 0.5) / ny - 0.5), pic->h) * pic->w + wrap(u + du * ((x + 0.5) / nx - 0.5), pic->w);
                const uint8_t *c = pic->rgba + 4 * at;
                if (mask && !mask[at]) continue;
                if (mt->cutout && c[3] < mt->cutoff * 255) { clear++; continue; }
                for (int k = 0; k < 3; k++) sum[k] += c[k] / 255.0;
                count++;
            }
        if (clear + count == 0) return -1;
        if (clear > count) return 0;
        for (int k = 0; k < 3; k++) sum[k] /= count;
    }
    unsigned o = 0;
    for (int k = 0; k < 3; k++) {
        int q = (int)(sum[k] * mt->colour[k] * 31 + 0.5);
        o |= (unsigned)(q < 0 ? 0 : q > 31 ? 31 : q) << (5 * k);
    }
    return (int)(o ? o : 0x0421);                /* 0 is see-through: the nearest black that isn't */
}

/* Texels still without a colour (-1) take a neighbour's: ring by ring while a face could read them,
 * then along the rows. At least one has a colour. */
static void spread(int32_t *c, int w, int h) {
    for (int ring = 0; ring < 2 + EDGE; ring++) {
        for (int y = 0; y < h; y++)
            for (int x = 0; x < w; x++) {
                if (c[y * w + x] != -1) continue;
                static const int near[8][2] = {{0, -1}, {-1, 0}, {1, 0}, {0, 1}, {-1, -1}, {1, -1}, {-1, 1}, {1, 1}};
                for (int k = 0; k < 8; k++) {
                    const int a = x + near[k][0], b = y + near[k][1];
                    if (a < 0 || b < 0 || a >= w || b >= h || c[b * w + a] < 0) continue;
                    c[y * w + x] = -2 - c[b * w + a];        /* not a source until the next ring */
                    break;
                }
            }
        for (int i = 0; i < w * h; i++) if (c[i] <= -2) c[i] = -2 - c[i];
    }
    int last = -1;
    for (int i = 0; i < w * h; i++) if (c[i] >= 0) last = c[i]; else if (last >= 0) c[i] = last;
    for (int i = w * h - 1; i >= 0; i--) if (c[i] >= 0) last = c[i]; else c[i] = last;
}

/* ---- colours ---- */
typedef struct { uint16_t c; uint32_t n; } Tone;
typedef struct { int lo, hi, ch, range; } Box;
static _Thread_local int t_ch;
static int tone_cmp(const void *pa, const void *pb) {
    const Tone *a = pa, *b = pb;
    const int d = (a->c >> t_ch & 31) - (b->c >> t_ch & 31);
    return d ? d : (int)a->c - (int)b->c;
}
static void measure(const Tone *t, Box *b) {
    b->range = -1, b->ch = 0;
    for (int ch = 0; ch <= 10; ch += 5) {
        int lo = 31, hi = 0;
        for (int i = b->lo; i < b->hi; i++) { const int v = t[i].c >> ch & 31; lo = v < lo ? v : lo, hi = v > hi ? v : hi; }
        if (hi - lo > b->range) b->range = hi - lo, b->ch = ch;
    }
}

/* pal[1..255] for the tones, and map[colour] = its entry. */
static void palette(Tone *t, int n, uint16_t pal[256], uint8_t *map) {
    Box box[255];
    int boxes = 1;
    pal[0] = 0;
    box[0] = (Box){0, n, 0, 0};
    measure(t, &box[0]);
    while (boxes < 255) {
        int best = -1;
        for (int i = 0; i < boxes; i++) if (box[i].range > 0 && (best < 0 || box[i].range > box[best].range)) best = i;
        if (best < 0) break;
        Box *b = &box[best];
        t_ch = b->ch;
        qsort(t + b->lo, (size_t)(b->hi - b->lo), sizeof *t, tone_cmp);
        uint64_t all = 0, part = 0;
        for (int i = b->lo; i < b->hi; i++) all += t[i].n;
        int mid = b->lo;
        while (mid < b->hi - 1 && (part += t[mid].n) * 2 < all) mid++;
        mid = mid + 1 < b->hi ? mid + 1 : b->hi - 1;
        box[boxes] = (Box){mid, b->hi, 0, 0}, b->hi = mid;
        measure(t, b), measure(t, &box[boxes]), boxes++;
    }
    for (int i = 0; i < boxes; i++) {
        uint64_t s[3] = {0, 0, 0}, k = 0;
        for (int j = box[i].lo; j < box[i].hi; j++) {
            for (int c = 0; c < 3; c++) s[c] += (uint64_t)(t[j].c >> (5 * c) & 31) * t[j].n;
            k += t[j].n;
        }
        unsigned o = 0;
        for (int c = 0; c < 3 && k; c++) o |= (unsigned)((s[c] + k / 2) / k) << (5 * c);
        pal[i + 1] = (uint16_t)(o ? o : 0x0421);
        for (int j = box[i].lo; j < box[i].hi; j++) map[t[j].c] = (uint8_t)(i + 1);
    }
}

static int paint(Work *w, PeImpAtlas *a, uint32_t laid) {
    uint16_t *raw = calloc((size_t)a->w * a->h, sizeof *raw);
    uint32_t *seen = malloc(32768 * sizeof *seen);
    Tone *tone = malloc(32768 * sizeof *tone);
    uint8_t *map = malloc(32768), *mask = NULL;
    int32_t *box = malloc((size_t)PAGE_W * 256 * sizeof *box);
    size_t texels = 1;
    int rc = -1;
    for (uint32_t i = 0; i < w->m->pictures; i++) {
        const size_t n = (size_t)w->m->picture[i].w * w->m->picture[i].h;
        if (n > texels) texels = n;
    }
    if (!raw || !seen || !tone || !map || !box || !(mask = calloc(texels, 1))) goto out;
    a->pal_rows = laid < 256 ? laid : 256;
    if (!(a->pal = calloc(a->pal_rows, sizeof *a->pal))) goto out;
    for (uint32_t i = 0, k = 0; i < w->pieces; i++) {
        Piece *p = &w->piece[i];
        if (p->same >= 0) continue;
        p->row = (int)((uint64_t)k++ * a->pal_rows / laid);
        const double du = p->w > 1 ? (p->u1 - p->u0) / (p->w - 1) : 0, dv = p->h > 1 ? (p->v1 - p->v0) / (p->h - 1) : 0;
        const PeImpPicture *pic = picture_of(w->m, p->material);
        const int bw = p->w + 2 * EDGE, bh = p->h + 2 * EDGE, whole = !pic || cover_piece(w, i, pic, mask, 1);
        for (int all = whole, found = 0; !found; all = 1)            /* nothing covered, all slivers: the box as it is */
            for (int y = 0; y < bh; y++)
                for (int x = 0; x < bw; x++) {
                    const double u = p->w > 1 ? p->u0 + (x - EDGE) * du : (p->u0 + p->u1) / 2, v = p->h > 1 ? p->v0 + (y - EDGE) * dv : (p->v0 + p->v1) / 2;
                    found |= (box[y * bw + x] = sample(w->m, p->material, all ? NULL : mask, u, v, du, dv)) >= 0;
                }
        if (!whole) cover_piece(w, i, pic, mask, 0);
        spread(box, bw, bh);
        for (int y = 0; y < bh; y++)
            for (int x = 0; x < bw; x++) raw[(size_t)(p->y - EDGE + y) * a->w + (size_t)(p->page * PAGE_W + p->x - EDGE + x)] = (uint16_t)box[y * bw + x];
    }
    for (uint32_t r = 0; r < a->pal_rows; r++)
        for (int pass = 0; pass < 2; pass++) {               /* count a row's colours, then number its texels */
            int n = 0;
            if (!pass) memset(seen, 0, 32768 * sizeof *seen);
            for (uint32_t i = 0; i < w->pieces; i++) {
                const Piece *p = &w->piece[i];
                if (p->same >= 0 || p->row != (int)r) continue;
                for (int y = -EDGE; y < p->h + EDGE; y++)
                    for (int x = -EDGE; x < p->w + EDGE; x++) {
                        const size_t at = (size_t)(p->y + y) * a->w + (size_t)(p->page * PAGE_W + p->x + x);
                        if (!pass) seen[raw[at]]++;
                        else a->image[at] = raw[at] ? map[raw[at]] : 0;
                    }
            }
            if (pass) continue;
            for (int c = 1; c < 32768; c++) if (seen[c]) tone[n++] = (Tone){(uint16_t)c, seen[c]};
            if (n) palette(tone, n, a->pal[r], map);
        }
    rc = 0;
out:
    free(raw), free(seen), free(tone), free(map), free(mask), free(box);
    return rc;
}

static int texel_of(double t, double lo, double hi, int n) {
    if (n < 2 || hi <= lo) return 0;
    const int i = (int)floor((t - lo) / (hi - lo) * (n - 1) + 0.5);
    return i < 0 ? 0 : i >= n ? n - 1 : i;
}

int pe_imp_atlas_build(const PeImpMesh *m, const PeImpAtlasOptions *opt, PeImpAtlas *out, char *why, size_t n) {
    const int pages = opt && opt->pages > 0 && opt->pages < 4 ? opt->pages : 4;
    const int most = opt && opt->piece > 0 ? opt->piece < INNER_MAX ? opt->piece : INNER_MAX : 64;
    Work w = {.m = m};
    uint32_t *by = NULL, laid = 0;
    int rc = -1, used = 0;
    memset(out, 0, sizeof *out);
#define FAIL(...) do { if (why && n) snprintf(why, n, __VA_ARGS__); goto out; } while (0)
    if (!m->tris) FAIL("the model has no triangles");
    if (!(w.order = malloc((size_t)m->tris * sizeof *w.order)) || islands(&w)) FAIL("out of memory");
    for (out->scale = 1;; out->scale *= 0.93) {              /* from the full size down, cut afresh each time */
        if (out->scale < 0.002) FAIL("the texture is in too many pieces (%u) to lay out", w.pieces);
        Work t = {.m = m, .order = malloc((size_t)m->tris * sizeof *t.order), .piece = malloc(w.pieces * sizeof *t.piece), .pieces = w.pieces, .cap = w.pieces};
        if (!t.order || !t.piece) { free(t.order), free(t.piece); FAIL("out of memory"); }
        memcpy(t.order, w.order, (size_t)m->tris * sizeof *t.order), memcpy(t.piece, w.piece, w.pieces * sizeof *t.piece);
        uint32_t *g = NULL;
        int fits = 0;
        if (cut(&t, out->scale, most) || !(g = realloc(by, t.pieces * sizeof *g))) { free(t.order), free(t.piece); FAIL("out of memory"); }
        by = g;
        share(&t);
        fits = lay_out(&t, out->scale, pages, by);
        if (!fits) { free(t.order), free(t.piece); continue; }
        free(w.order), free(w.piece);
        w = t;
        break;
    }
    for (uint32_t i = 0; i < w.pieces; i++) if (w.piece[i].same < 0) { laid++; if (w.piece[i].page >= used) used = w.piece[i].page + 1; }
    out->w = (uint32_t)used * PAGE_W, out->h = 256, out->pieces = laid;
    out->image = calloc((size_t)out->w * out->h, 1), out->face = calloc(m->tris, sizeof *out->face);
    if (!out->image || !out->face || paint(&w, out, laid)) FAIL("out of memory");
    for (uint32_t i = 0; i < w.pieces; i++) {
        const Piece *p = &w.piece[i], *s = p->same >= 0 ? &w.piece[p->same] : p;
        for (uint32_t t = 0; t < p->count; t++) {
            struct PeImpAtlasFace *f = &out->face[w.order[p->first + t]];
            f->clut = (uint16_t)(s->row << 6), f->page = (uint16_t)(2 * s->page);
            for (int k = 0; k < 3; k++) {
                double u, v;
                uv_of(m, w.order[p->first + t], k, &u, &v);
                f->uv[k][0] = (uint8_t)(s->x + texel_of(u - p->du, s->u0, s->u1, s->w));
                f->uv[k][1] = (uint8_t)(s->y + texel_of(v - p->dv, s->v0, s->v1, s->h));
            }
        }
    }
    rc = 0;
out:
#undef FAIL
    free(w.order), free(w.piece), free(by);
    if (rc) pe_imp_atlas_free(out);
    return rc;
}
