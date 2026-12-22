/* Portable PS1 4bpp texture atlas repacker & 16-color CLUT quantizer.
 * Extracted verbatim from pe_skin_build.c to preserve byte-for-byte parity while making the
 * entire PS1 texture/CLUT pipeline reusable across PE1, PE2, RE2, MGS, and other PS1 recomps. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pe_skin_quant.h"

void pe_skin_face_src_xy(const PeSkinFace *fc, int j, int *x, int *y) {
    const PeImpFace *f = fc->f;
    *x = ((f->page & 15) - fc->page_base) * 128 + f->uv[j][0];
    *y = f->uv[j][1] < 254 ? f->uv[j][1] : 254;
}

void pe_skin_face_atlas_xy(const PeSkinFace *fc, int j, int *x, int *y) {
    pe_skin_face_src_xy(fc, j, x, y);
    *x += fc->dx;
    *y += fc->dy;
}

static int uf_find(int *par, int i) {
    while (par[i] != i) par[i] = par[par[i]], i = par[i];
    return i;
}

/* Pieces over several pages: each on the first page with room, on its last shelf or a new one, tallest
 * first (by_h). A box's pad past the picture's edge is left out when only that keeps it from fitting.
 * Returns the pages used, 0 if more than max_pages are needed or a piece is larger than a page. */
static int spread(int (*piece)[4], const int *by_h, int pieces, int max_pages, int *at, int *page) {
    int cx[PE_SKIN_ATLAS_PAGES], cy[PE_SKIN_ATLAS_PAGES], shelf[PE_SKIN_ATLAS_PAGES], used = 0;
    if (max_pages > PE_SKIN_ATLAS_PAGES) max_pages = PE_SKIN_ATLAS_PAGES;
    for (int q = 0; q < pieces; q++) {
        int p = by_h[q], w, h, g;
        if (piece[p][3] > 254) piece[p][3] = 254;             /* no texel is read from the last row */
        w = piece[p][2] - piece[p][0] + 1, h = piece[p][3] - piece[p][1] + 1;
        if (w > 256 || h > 255) return 0;
        for (g = 0; g < max_pages; g++) {
            if (g == used) cx[g] = cy[g] = shelf[g] = 0, used++;
            if (cx[g] + w <= 256 && cy[g] + h <= 255) break;
            if (cy[g] + shelf[g] + h <= 255) { cx[g] = 0, cy[g] += shelf[g], shelf[g] = 0; break; }
        }
        if (g == max_pages) return 0;
        page[p] = g, at[2 * p] = cx[g], at[2 * p + 1] = cy[g];
        cx[g] += w;
        if (h > shelf[g]) shelf[g] = h;
    }
    return used;
}

/* Returns the pages used, or -1. */
static int repack(PeSkinFace *fs, int nf, int max_pages, char *why, size_t n) {
    int (*box)[4] = malloc((size_t)nf * sizeof *box), *par = malloc((size_t)nf * sizeof *par), *order = malloc((size_t)nf * sizeof *order);
    int (*piece)[4] = malloc((size_t)nf * sizeof *piece), *at = malloc((size_t)nf * 2 * sizeof *at), *page = calloc((size_t)nf, sizeof *page), rc = -1;
    if (!box || !par || !order || !piece || !at || !page) { if (why && n) snprintf(why, n, "out of memory"); goto done; }
    for (int i = 0; i < nf; i++) {
        int x, y;
        box[i][0] = box[i][1] = 1 << 30, box[i][2] = box[i][3] = -1, par[i] = i;
        for (int j = 0; j < fs[i].corners; j++) {
            pe_skin_face_src_xy(&fs[i], j, &x, &y);
            if (x - 1 < box[i][0]) box[i][0] = x - 1;
            if (y - 1 < box[i][1]) box[i][1] = y - 1;
            if (x + 1 > box[i][2]) box[i][2] = x + 1;
            if (y + 1 > box[i][3]) box[i][3] = y + 1;
        }
        if (box[i][0] < 0) box[i][0] = 0;
        if (box[i][1] < 0) box[i][1] = 0;
    }
    for (int i = 0; i < nf; i++)
        for (int k = i + 1; k < nf; k++)
            if (box[i][0] <= box[k][2] && box[k][0] <= box[i][2] && box[i][1] <= box[k][3] && box[k][1] <= box[i][3])
                par[uf_find(par, k)] = uf_find(par, i);
    int pieces = 0;
    for (int i = 0; i < nf; i++) {
        int r = uf_find(par, i), p = -1;
        for (int q = 0; q < pieces; q++) if (uf_find(par, order[q]) == r) { p = q; break; }
        if (p < 0) p = pieces, order[pieces] = i, memcpy(piece[pieces], box[i], sizeof piece[0]), pieces++;
        if (box[i][0] < piece[p][0]) piece[p][0] = box[i][0];
        if (box[i][1] < piece[p][1]) piece[p][1] = box[i][1];
        if (box[i][2] > piece[p][2]) piece[p][2] = box[i][2];
        if (box[i][3] > piece[p][3]) piece[p][3] = box[i][3];
    }
    int *by_h = malloc((size_t)(pieces ? pieces : 1) * sizeof *by_h);
    if (!by_h) { if (why && n) snprintf(why, n, "out of memory"); goto done; }
    for (int q = 0; q < pieces; q++) by_h[q] = q;
    for (int q = 1; q < pieces; q++)
        for (int k = q; k > 0 && piece[by_h[k - 1]][3] - piece[by_h[k - 1]][1] < piece[by_h[k]][3] - piece[by_h[k]][1]; k--) {
            int t = by_h[k]; by_h[k] = by_h[k - 1], by_h[k - 1] = t;
        }
    int cx = 0, cy = 0, shelf = 0, fit = 1;
    for (int q = 0; q < pieces && fit; q++) {
        int p = by_h[q], w = piece[p][2] - piece[p][0] + 1, h = piece[p][3] - piece[p][1] + 1;
        if (cx + w > 256) cx = 0, cy += shelf, shelf = 0;
        if (w > 256 || cy + h > 255) { fit = 0; break; }
        at[2 * p] = cx, at[2 * p + 1] = cy;
        cx += w;
        if (h > shelf) shelf = h;
    }
    if (!fit && max_pages > 1) fit = spread(piece, by_h, pieces, max_pages, at, page);
    free(by_h);
    if (!fit) {
        if (why && n && max_pages > 1) snprintf(why, n, "the model's texture doesn't fit a costume's %d pages of 256 x 255, even repacked", max_pages);
        else if (why && n) snprintf(why, n, "the model's texture doesn't fit a costume's 256 x 255, even repacked");
        goto done;
    }
    for (int i = 0; i < nf; i++) {
        int r = uf_find(par, i), p = 0;
        for (int q = 0; q < pieces; q++) if (uf_find(par, order[q]) == r) { p = q; break; }
        fs[i].dx = at[2 * p] - piece[p][0], fs[i].dy = at[2 * p + 1] - piece[p][1], fs[i].page = page[p];
    }
    rc = fit;
done:
    free(page), free(box), free(par), free(order), free(piece), free(at);
    return rc;
}

/* Each face's palette: a model's clut rows are the source's own numbers, and its `pal` holds the ones it
 * uses in order. Ranked over the whole model, since a page's faces alone use only some of them. */
static int rank_rows(const PeImpModel *m, PeSkinFace *fs, int nf) {
    int rank[1024] = {0}, used = 0;
    for (int i = 0; i < nf; i++) rank[fs[i].f->clut >> 6] = 1;
    for (int r = 0; r < 1024; r++) if (rank[r]) rank[r] = used++;
    for (int i = 0; i < nf; i++) fs[i].row = rank[fs[i].f->clut >> 6];
    return used <= (int)m->pal_rows ? 0 : -1;
}

int pe_skin_atlas_fit(const PeImpModel *m, PeSkinFace *fs, int nf, int max_pages, int *pages, char *why, size_t n) {
    int lo = 15, hi = 0, used = 1;
    for (int i = 0; i < nf; i++) {
        int pg = fs[i].f->page & 15;
        if (pg < lo) lo = pg;
        if (pg > hi) hi = pg;
    }
    int off = 0;
    for (int i = 0; i < nf; i++) {
        fs[i].page_base = nf ? lo : 0, fs[i].dx = fs[i].dy = fs[i].page = 0;
        for (int j = 0; j < fs[i].corners; j++) {
            int x, y;
            pe_skin_face_src_xy(&fs[i], j, &x, &y);
            if (x < 0 || (uint32_t)x >= m->w || (uint32_t)y >= m->h) { off++; break; }
        }
    }
    if (off) {
        if (why && n) snprintf(why, n, "%d of the model's faces point outside its %ux%u texture", off, (unsigned)m->w, (unsigned)m->h);
        return -1;
    }
    if (rank_rows(m, fs, nf)) {
        if (why && n) snprintf(why, n, "the model's faces use more palettes than the %u it has", (unsigned)m->pal_rows);
        return -1;
    }
    if (nf && hi - lo > 1 && (used = repack(fs, nf, max_pages, why, n)) < 0) return -1;
    if (pages) *pages = used;
    return 0;
}

static int in_tri(double px, double py, const int *a, const int *b, const int *c, double pad) {
    const int *e0[3] = {a, b, c}, *e1[3] = {b, c, a};
    double d[3];
    for (int i = 0; i < 3; i++) {
        double ex = e1[i][0] - e0[i][0], ey = e1[i][1] - e0[i][1], ln = sqrt(ex * ex + ey * ey);
        if (ln == 0) ln = 1;
        d[i] = ((px - e0[i][0]) * ey - (py - e0[i][1]) * ex) / ln;
    }
    return (d[0] <= pad && d[1] <= pad && d[2] <= pad) || (d[0] >= -pad && d[1] >= -pad && d[2] >= -pad);
}

typedef struct { int *px; uint8_t *own; int n; } Cover;      /* own: drawn by the face itself, not its 1-texel pad */

static int cover_face(const PeSkinFace *fc, Cover *cv) {
    int pts[4][2], n = fc->corners, mnx = 1 << 30, mxx = -1, mny = 1 << 30, mxy = -1;
    for (int j = 0; j < n; j++) {
        pe_skin_face_atlas_xy(fc, j, &pts[j][0], &pts[j][1]);
        if (pts[j][0] < mnx) mnx = pts[j][0];
        if (pts[j][0] > mxx) mxx = pts[j][0];
        if (pts[j][1] < mny) mny = pts[j][1];
        if (pts[j][1] > mxy) mxy = pts[j][1];
    }
    int x0 = mnx - 1 > 0 ? mnx - 1 : 0, x1 = mxx + 1 < 255 ? mxx + 1 : 255;
    int y0 = mny - 1 > 0 ? mny - 1 : 0, y1 = mxy + 1 < 254 ? mxy + 1 : 254;
    int cap = (x1 >= x0 && y1 >= y0) ? (x1 - x0 + 1) * (y1 - y0 + 1) : 0;
    cv->px = malloc((size_t)(cap ? cap : 1) * sizeof *cv->px), cv->own = malloc((size_t)(cap ? cap : 1)), cv->n = 0;
    if (!cv->px || !cv->own) return -1;
    for (int x = x0; x <= x1; x++)
        for (int y = y0; y <= y1; y++) {
            int hit = in_tri(x + 0.5, y + 0.5, pts[0], pts[1], pts[2], 1.0) ||
                      (n == 4 && in_tri(x + 0.5, y + 0.5, pts[1], pts[3], pts[2], 1.0));
            if (!hit) continue;
            cv->own[cv->n] = (uint8_t)(in_tri(x + 0.5, y + 0.5, pts[0], pts[1], pts[2], 0) ||
                                       (n == 4 && in_tri(x + 0.5, y + 0.5, pts[1], pts[3], pts[2], 0)));
            cv->px[cv->n++] = x * 256 + y;
        }
    return 0;
}

static int has_px(const Cover *c, int key) {
    int lo = 0, hi = c->n - 1;
    while (lo <= hi) { int mid = (lo + hi) / 2; if (c->px[mid] == key) return 1; if (c->px[mid] < key) lo = mid + 1; else hi = mid - 1; }
    return 0;
}

/* The source texel there, 0 where the PS1 draws nothing. */
static unsigned texel(const PeImpModel *m, int x, int y, int row) {
    /* The 1-texel pad round a face can fall off the image's edge. */
    x = x < 0 ? 0 : x >= (int)m->w ? (int)m->w - 1 : x;
    y = y < 0 ? 0 : y >= (int)m->h ? (int)m->h - 1 : y;
    return m->pal[row][m->image[(size_t)y * m->w + (size_t)x]];
}

static PeSkinRgb colour(const PeImpModel *m, int x, int y, int row) {
    unsigned c = texel(m, x, y, row);
    PeSkinRgb o = {0, 0, 0};
    if (c) o.r = (int)((c & 31) << 3), o.g = (int)(((c >> 5) & 31) << 3), o.b = (int)(((c >> 10) & 31) << 3);
    return o;
}

/* at[] of the first texel beside `key` (x * 256 + y) that has one, its sides before its corners; else 0. */
#define SPREAD 3
static int beside(const int *at, int key) {
    static const int near[8][2] = {{-1, 0}, {1, 0}, {0, -1}, {0, 1}, {-1, -1}, {1, -1}, {-1, 1}, {1, 1}};
    for (int k = 0; k < 8; k++) {
        const int x = key / 256 + near[k][0], y = key % 256 + near[k][1];
        if (x >= 0 && y >= 0 && x < 256 && y < 255 && at[x * 256 + y] > 0) return at[x * 256 + y];
    }
    return 0;
}

typedef struct { int lo, hi; } Box;
static int ch_of(const PeSkinRgb *c, int ch) { return ch == 0 ? c->r : ch == 1 ? c->g : c->b; }
static int s_sort_ch;
static int rgb_cmp(const void *a, const void *b) {
    const PeSkinRgb *x = a, *y = b;
    int d = ch_of(x, s_sort_ch) - ch_of(y, s_sort_ch);
    if (d) return d;
    return (x->r - y->r) ? x->r - y->r : (x->g - y->g) ? x->g - y->g : x->b - y->b;
}

static void quantize(const PeSkinRgb *cols, int n, int most, PeSkinRgb pal[16], int *npal, uint8_t *idx) {
    PeSkinRgb *c = malloc((size_t)(n ? n : 1) * sizeof *c);
    Box box[16];
    int nb = 1;
    memcpy(c, cols, (size_t)n * sizeof *c);
    box[0].lo = 0, box[0].hi = n;
    while (nb < most) {
        int best = -1, bch = 0, brange = 0;
        for (int i = 0; i < nb; i++) {
            if (box[i].hi - box[i].lo < 2) continue;
            for (int ch = 0; ch < 3; ch++) {
                int mn = 255, mx = 0;
                for (int k = box[i].lo; k < box[i].hi; k++) { int v = ch_of(&c[k], ch); mn = v < mn ? v : mn; mx = v > mx ? v : mx; }
                if (mx - mn > brange) brange = mx - mn, best = i, bch = ch;
            }
        }
        if (best < 0) break;
        s_sort_ch = bch;
        qsort(c + box[best].lo, (size_t)(box[best].hi - box[best].lo), sizeof *c, rgb_cmp);
        int mid = (box[best].lo + box[best].hi) / 2;
        int v = ch_of(&c[mid], bch);
        while (mid > box[best].lo && ch_of(&c[mid - 1], bch) == v) mid--;
        if (mid == box[best].lo) { mid = (box[best].lo + box[best].hi) / 2; while (mid < box[best].hi && ch_of(&c[mid], bch) == v) mid++; }
        if (mid == box[best].hi) break;
        box[nb].lo = mid, box[nb].hi = box[best].hi, box[best].hi = mid, nb++;
    }
    for (int i = 0; i < nb; i++) {
        long long s[3] = {0, 0, 0}, k = box[i].hi - box[i].lo;
        for (int j = box[i].lo; j < box[i].hi; j++) s[0] += c[j].r, s[1] += c[j].g, s[2] += c[j].b;
        pal[i].r = k ? (int)((s[0] + k / 2) / k) : 0, pal[i].g = k ? (int)((s[1] + k / 2) / k) : 0, pal[i].b = k ? (int)((s[2] + k / 2) / k) : 0;
    }
    *npal = nb;
    for (int j = 0; j < n; j++) {
        int best = 0;
        long long bd = -1;
        for (int i = 0; i < nb; i++) {
            long long dr = cols[j].r - pal[i].r, dg = cols[j].g - pal[i].g, db = cols[j].b - pal[i].b, d = dr * dr + dg * dg + db * db;
            if (bd < 0 || d < bd) bd = d, best = i;
        }
        idx[j] = (uint8_t)best;
    }
    free(c);
}

void pe_skin_quantize16(const PeSkinRgb *cols, int n, PeSkinRgb pal[16], int *npal, uint8_t *idx) {
    quantize(cols, n, 16, pal, npal, idx);
}

int pe_skin_build_atlas_4bpp(const PeImpModel *m, const PeSkinFace *fs, int nf,
                             uint16_t *words, uint16_t *pal, int *face_pal, int *ngroups) {
    int rc = -1;
    for (int i = 0; i < nf; i++) if (fs[i].row < 0 || fs[i].row >= (int)m->pal_rows) return -1;
    Cover *cv = calloc((size_t)(nf ? nf : 1), sizeof *cv);
    int *par = malloc((size_t)(nf ? nf : 1) * sizeof *par), *owner = malloc(256 * 256 * sizeof *owner);
    int *gid = malloc((size_t)(nf ? nf : 1) * sizeof *gid), *gorder = malloc((size_t)(nf ? nf : 1) * sizeof *gorder);
    int *at = malloc(256 * 256 * sizeof *at);
    uint8_t *img = calloc(256 * 255, 1);
    if (!cv || !par || !owner || !gid || !gorder || !img || !at) goto out;
    for (int i = 0; i < 256 * 256; i++) owner[i] = -1;
    for (int i = 0; i < nf; i++) { par[i] = i; if (cover_face(&fs[i], &cv[i])) goto out; }
    for (int i = 0; i < nf; i++)
        for (int k = 0; k < cv[i].n; k++) {
            int p = cv[i].px[k];
            if (owner[p] >= 0) par[uf_find(par, i)] = uf_find(par, owner[p]);
            else owner[p] = i;
        }
    int ng = 0;
    for (int i = 0; i < nf; i++) {
        int r = uf_find(par, i), g = -1;
        for (int k = 0; k < ng; k++) if (uf_find(par, gorder[k]) == r) { g = k; break; }
        if (g < 0) g = ng, gorder[ng++] = i;
        gid[i] = g;
    }
    int *gpix = calloc((size_t)(ng ? ng : 1), sizeof *gpix), *slot = malloc((size_t)(ng ? ng : 1) * sizeof *slot);
    int *cnt = malloc((size_t)(ng ? ng : 1) * sizeof *cnt);
    double (*mean)[3] = malloc((size_t)(ng ? ng : 1) * sizeof *mean);
    uint8_t *mark = calloc(256 * 256, 1);
    if (!gpix || !slot || !mark || !cnt || !mean) { free(gpix), free(slot), free(mark), free(cnt), free(mean); goto out; }
    for (int g = 0; g < ng; g++) slot[g] = g;
    int live = ng;
#define PIXELS_OF(G, ...)                                                                      \
    do {                                                                                       \
        memset(mark, 0, 256 * 256);                                                            \
        for (int i_ = 0; i_ < nf; i_++) if (gid[i_] == (G)) for (int k_ = 0; k_ < cv[i_].n; k_++) mark[cv[i_].px[k_]] = 1; \
        for (int key = 0; key < 256 * 256; key++) if (mark[key]) __VA_ARGS__                    \
    } while (0)
    while (live > 32) {
        for (int s = 0; s < live; s++) { int c = 0; PIXELS_OF(slot[s], { (void)key; c++; }); cnt[s] = c; }
        for (int i = 1; i < live; i++)
            for (int j = i; j > 0 && cnt[j - 1] > cnt[j]; j--) {
                int t = cnt[j]; cnt[j] = cnt[j - 1], cnt[j - 1] = t;
                t = slot[j]; slot[j] = slot[j - 1], slot[j - 1] = t;
            }
        int small = slot[0];
        for (int s = 0; s < live; s++) {
            double sum[3] = {0, 0, 0};
            int c = 0;
            int gg = slot[s];
            PIXELS_OF(gg, {
                int x = key / 256, y = key % 256, fi = -1;
                for (int i = 0; i < nf && fi < 0; i++) if (gid[i] == gg && has_px(&cv[i], key)) fi = i;
                for (int i = 0; i < nf && fi < 0; i++) if (gid[i] == gg) fi = i;
                PeSkinRgb col = colour(m, x - fs[fi].dx, y - fs[fi].dy, fs[fi].row);
                sum[0] += col.r, sum[1] += col.g, sum[2] += col.b, c++;
            });
            for (int k = 0; k < 3; k++) mean[s][k] = c ? sum[k] / c : 0;
        }
        int best = 1;
        double bd = -1;
        for (int s = 1; s < live; s++) {
            double d = 0;
            for (int k = 0; k < 3; k++) d += (mean[0][k] - mean[s][k]) * (mean[0][k] - mean[s][k]);
            if (bd < 0 || d < bd) bd = d, best = s;
        }
        for (int i = 0; i < nf; i++) if (gid[i] == small) gid[i] = slot[best];
        for (int s = 0; s + 1 < live; s++) slot[s] = slot[s + 1];
        live--;
    }
    memset(pal, 0, 512 * sizeof *pal);
    for (int s = 0; s < live; s++) {
        int g = slot[s], n = 0;
        PIXELS_OF(g, { (void)key; n++; });
        int *keys = malloc((size_t)(n ? n : 1) * sizeof *keys);
        PeSkinRgb *cols = malloc((size_t)(n ? n : 1) * sizeof *cols);
        uint8_t *idx = malloc((size_t)(n ? n : 1)), *clear = calloc((size_t)(n ? n : 1), 1);
        int *next = malloc((size_t)(n ? n : 1) * sizeof *next);
        if (!keys || !cols || !idx || !clear || !next) { free(keys), free(cols), free(idx), free(clear), free(next); free(gpix), free(slot), free(mark), free(cnt), free(mean); goto out; }
        int k2 = 0, firstf = -1, holes = 0, solid = 0;
        for (int i = 0; i < nf && firstf < 0; i++) if (gid[i] == g) firstf = i;
        PIXELS_OF(g, { keys[k2++] = key; });
        for (int j = 0; j < n; j++) {
            int x = keys[j] / 256, y = keys[j] % 256, row = fs[firstf].row, here = firstf;
            for (int i = 0; i < nf; i++) if (gid[i] == g && has_px(&cv[i], keys[j])) { row = fs[i].row; here = i; break; }
            const int sx = x - fs[here].dx, sy = y - fs[here].dy;
            cols[j] = colour(m, sx, sy, row);
            clear[j] = texel(m, sx, sy, row) == 0;
        }
        /* `at`: where each of the group's texels is in keys, + 1, negative for one only in a pad */
        memset(at, 0, 256 * 256 * sizeof *at);
        for (int j = 0; j < n; j++) at[keys[j]] = -(j + 1);
        for (int i = 0; i < nf; i++)
            for (int k = 0; k < cv[i].n && gid[i] == g; k++) if (cv[i].own[k]) at[cv[i].px[k]] = abs(at[cv[i].px[k]]);
        /* A pad's see-through texel is between the source's pieces, where a face's edge can still read
         * it, so it takes what the drawn texel beside it has, from the pieces' edges outwards. */
        for (int j = 0; j < n; j++) holes |= clear[j] && at[keys[j]] > 0;
        for (int step = 0; step < SPREAD; step++) {
            for (int j = 0; j < n; j++) next[j] = clear[j] && at[keys[j]] < 0 ? beside(at, keys[j]) : 0;
            for (int j = 0; j < n; j++) {
                const int from = next[j] - 1;
                if (from >= 0) cols[j] = cols[from], clear[j] = clear[from], at[keys[j]] = j + 1;
            }
        }
        /* A group whose faces draw see-through texels keeps index 0 for them, as the PS1 reads it, and
         * has 15 colours; in any other, one left in a pad is black. */
        if (holes) {
            for (int j = 0; j < n; j++) if (!clear[j]) cols[solid++] = cols[j];
        } else solid = n;
        PeSkinRgb qp[16];
        int np;
        unsigned blend = 0;                                       /* only colours with the top bit blend, on faces that do */
        for (int i = 0; i < nf; i++) if (gid[i] == g && fs[i].f->page & PE_IMP_FACE_BLEND) blend = 0x8000u;
        quantize(cols, solid, holes ? 15 : 16, qp, &np, idx);
        if (holes) {                                              /* back to every texel, from the last */
            for (int j = n - 1, from = solid; j >= 0; j--) idx[j] = clear[j] ? 0 : (uint8_t)(idx[--from] + 1);
        }
        for (int k = 0; k < 16; k++) {
            const int q = k - holes;
            unsigned c = q >= 0 && q < np ? (unsigned)((qp[q].r >> 3) | ((qp[q].g >> 3) << 5) | ((qp[q].b >> 3) << 10)) : 0;
            pal[(s / 16) * 256 + (s % 16) * 16 + k] = (uint16_t)(holes && !k ? 0 : (c ? c : 0x0421) | blend);
        }
        for (int j = 0; j < n; j++) img[(keys[j] % 256) * 256 + keys[j] / 256] = idx[j];
        for (int i = 0; i < nf; i++) if (gid[i] == g) face_pal[i] = s;
        free(keys), free(cols), free(idx), free(clear), free(next);
    }
    /* a little of each piece's edge over the empty texels round it, for a pixel read just past the pad */
    for (int key = 0; key < 256 * 256; key++) at[key] = owner[key] >= 0 ? key + 1 : 0;
    for (int step = 0; step < SPREAD; step++) {
        memcpy(owner, at, 256 * 256 * sizeof *at);
        for (int key = 0; key < 256 * 256; key++) {
            const int from = owner[key] || key % 256 == 255 ? 0 : beside(owner, key);
            if (from) img[key % 256 * 256 + key / 256] = img[(from - 1) % 256 * 256 + (from - 1) / 256], at[key] = key + 1;
        }
    }
    for (int y = 0; y < 255; y++)
        for (int hx = 0; hx < 64; hx++) {
            unsigned v = 0;
            for (int q = 0; q < 4; q++) v |= (unsigned)(img[y * 256 + hx * 4 + q] & 15) << (4 * q);
            words[y * 64 + hx] = (uint16_t)v;
        }
    *ngroups = live;
    free(gpix), free(slot), free(mark), free(cnt), free(mean);
    rc = 0;
out:
    if (cv) for (int i = 0; i < nf; i++) free(cv[i].px), free(cv[i].own);
    free(cv), free(par), free(owner), free(gid), free(gorder), free(img), free(at);
    return rc;
#undef PIXELS_OF
}
