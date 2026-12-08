/* Colour faces baked into texture (pe_imp.h, pe_imp_bake_colour). Final Fantasy VII draws its
 * people in Gouraud-shaded colour polygons; every builder here draws from a texture, so the fit
 * layer turns each colour face into a textured face on a copy. The stored Model keeps the colours.
 *
 * A tile is 4 x 4 texels: a flat face's tile is its colour (one tile per colour), a shaded face's
 * the gradient between its corners, sampled at the texel centres (corners on texels 0 and 3:
 * triangle 0 (0,0), 1 (3,0), 2 (0,3); quad as the GPU orders it, 0 (0,0), 1 (3,0), 2 (0,3),
 * 3 (3,3)). Faces with the same corner colours share a tile. A model whose shaded tiles would
 * pass half a page (Cloud's detailed battle model has 2,561 colour faces) is baked flat instead,
 * each face the average of its corners, so it still fits a costume's 256 x 255. Tiles fill 128 x 256 pages, 31 by 64,
 * after the pages the model's textured faces use, clustered by colour (below); a tile's colours all go in one palette row,
 * rows after the model's own (clut rows numbered after the highest the model uses). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pe_imp.h"

#define TILE 4
#define PAGE_W 128
#define PAGE_H 256
#define PER_ROW (PAGE_W / TILE - 1)          /* the last column left empty: pages sit side by side */
#define PER_PAGE (PER_ROW * (PAGE_H / TILE))
#define CLUSTERS 24                            /* the costume builder keeps 32 groups of 16 colours */
#define SHADED_MAX (PER_PAGE / 2)              /* more shaded tiles than this: every face flat instead */

typedef struct { int k; uint16_t c[4]; uint16_t texel[TILE * TILE]; int row; uint32_t page, slot; } Tile;

static uint16_t c15(const uint8_t *rgb) {
    uint16_t c = (uint16_t)((rgb[0] >> 3) | (rgb[1] >> 3) << 5 | (rgb[2] >> 3) << 10);
    return c ? c : 0x0421;                    /* 0 is transparent on the PS1: the darkest grey instead */
}

static uint16_t mix(const uint8_t (*rgb)[3], int k, double s, double t) {
    double w[4] = {0, 0, 0, 0}, o[3] = {0, 0, 0};
    if (k == 4) w[0] = (1 - s) * (1 - t), w[1] = s * (1 - t), w[2] = (1 - s) * t, w[3] = s * t;
    else {
        double sum = s + t;
        if (sum > 1) s /= sum, t /= sum;          /* outside the triangle: its nearest edge */
        w[0] = 1 - s - t, w[1] = s, w[2] = t;
    }
    for (int j = 0; j < k; j++) for (int c = 0; c < 3; c++) o[c] += w[j] * rgb[j][c];
    uint8_t b[3];
    for (int c = 0; c < 3; c++) b[c] = (uint8_t)(o[c] + 0.5 > 255 ? 255 : o[c] + 0.5);
    return c15(b);
}

static PeImpFace *face_at(PeImpPart *p, uint32_t i) { return i < p->tris ? &p->tri[i] : &p->quad[i - p->tris]; }

static int fail(char *why, size_t n, const char *msg) {
    if (why && n) snprintf(why, n, "%s", msg);
    return -1;
}

int pe_imp_bake_colour(PeImpModel *m, uint32_t *baked, char *why, size_t n) {
    uint32_t faces = 0, first = 16, last = 0, maxrow = 0, done = 0;
    int textured = 0;
    uint16_t page_bits = 0x0080;              /* 8-bit indexes, as the other readers' faces say */
    if (baked) *baked = 0;
    for (uint32_t p = 0; p < m->parts; p++)
        for (uint32_t i = 0; i < m->part[p].tris + m->part[p].quads; i++) {
            const PeImpFace *f = face_at(&m->part[p], i);
            if (f->page == PE_IMP_PAGE_COLOUR) { faces++; continue; }
            if (!textured) page_bits = (uint16_t)(f->page & ~15u);
            textured = 1;
            if ((f->page & 15u) < first) first = f->page & 15u;
            if ((f->page & 15u) > last) last = f->page & 15u;
            if ((uint32_t)(f->clut >> 6) > maxrow) maxrow = f->clut >> 6;
        }
    if (!faces) return 0;
    if (!textured) first = 0, maxrow = 0;
    /* the old picture keeps its place (pages first ..); tiles start on the page after it */
    const uint32_t keep_w = textured ? m->w : 0, keep_h = textured ? m->h : 0;
    const uint32_t atlas_page = first + (keep_w + PAGE_W - 1) / PAGE_W;
    const uint32_t keep_rows = textured ? m->pal_rows : 0;

    Tile *tile = malloc(faces * sizeof *tile);
    uint32_t *face_tile = malloc(faces * sizeof *face_tile);
    if (!tile || !face_tile) { free(tile), free(face_tile); return fail(why, n, "out of memory"); }
    uint32_t tiles = 0, fi = 0;
    for (int shade = 1; shade >= 0; shade--) {          /* shaded first; flat if that is too many */
        tiles = 0, fi = 0;
        for (uint32_t p = 0; p < m->parts; p++)
            for (uint32_t i = 0; i < m->part[p].tris + m->part[p].quads; i++) {
                const PeImpFace *f = face_at(&m->part[p], i);
                if (f->page != PE_IMP_PAGE_COLOUR) continue;
                Tile t;
                memset(&t, 0, sizeof t);
                t.k = i < m->part[p].tris ? 3 : 4;
                int flat = 1;
                for (int j = 0; j < t.k; j++) t.c[j] = c15(f->rgb[j]), flat &= t.c[j] == t.c[0];
                if (!shade && !flat) {                     /* the corners' average */
                    uint8_t a[3];
                    for (int c = 0; c < 3; c++) {
                        int sum = 0;
                        for (int j = 0; j < t.k; j++) sum += f->rgb[j][c];
                        a[c] = (uint8_t)((sum + t.k / 2) / t.k);
                    }
                    t.c[0] = c15(a), flat = 1;
                }
                if (flat) t.k = 1, t.c[1] = t.c[2] = t.c[3] = 0;
                uint32_t s = 0;
                while (s < tiles && (tile[s].k != t.k || memcmp(tile[s].c, t.c, sizeof t.c))) s++;
                if (s == tiles) {
                    for (int y = 0; y < TILE; y++)
                        for (int x = 0; x < TILE; x++)
                            t.texel[y * TILE + x] = flat ? t.c[0] : mix(f->rgb, t.k, x / (double)(TILE - 1), y / (double)(TILE - 1));
                    tile[tiles++] = t;
                }
                face_tile[fi++] = s;
            }
        if (tiles <= SHADED_MAX) break;
    }

    /* Tiles of like colour are laid out touching, in up to CLUSTERS clusters with an empty tile
     * row (and the last tile column of each page) between them: a builder that groups touching
     * texels, as the costume builder gives each group 16 colours, gets groups of like colour. */
    double (*mean)[3] = calloc(tiles, sizeof *mean), centre[CLUSTERS][3];
    int *cluster = calloc(tiles, sizeof *cluster);
    uint32_t *order = malloc(tiles * sizeof *order);
    if (!mean || !cluster || !order) { free(mean), free(cluster), free(order), free(tile), free(face_tile); return fail(why, n, "out of memory"); }
    for (uint32_t s = 0; s < tiles; s++) {
        for (int q = 0; q < TILE * TILE; q++) {
            uint16_t c = tile[s].texel[q];
            mean[s][0] += c & 31, mean[s][1] += c >> 5 & 31, mean[s][2] += c >> 10 & 31;
        }
        for (int k = 0; k < 3; k++) mean[s][k] /= TILE * TILE;
    }
    const int nc = tiles < CLUSTERS ? (int)tiles : CLUSTERS;
    memcpy(centre[0], mean[0], sizeof centre[0]);         /* farthest-point start, then k-means */
    for (int c = 1; c < nc; c++) {
        double far = -1;
        for (uint32_t s = 0; s < tiles; s++) {
            double best = 1e30;
            for (int e = 0; e < c; e++) {
                double d = 0;
                for (int k = 0; k < 3; k++) d += (mean[s][k] - centre[e][k]) * (mean[s][k] - centre[e][k]);
                if (d < best) best = d;
            }
            if (best > far) far = best, memcpy(centre[c], mean[s], sizeof centre[c]);
        }
    }
    for (int round = 0; round < 8; round++) {
        double sum[CLUSTERS][3] = {{0}};
        int count[CLUSTERS] = {0};
        for (uint32_t s = 0; s < tiles; s++) {
            double best = 1e30;
            for (int c = 0; c < nc; c++) {
                double d = 0;
                for (int k = 0; k < 3; k++) d += (mean[s][k] - centre[c][k]) * (mean[s][k] - centre[c][k]);
                if (d < best) best = d, cluster[s] = c;
            }
            count[cluster[s]]++;
            for (int k = 0; k < 3; k++) sum[cluster[s]][k] += mean[s][k];
        }
        for (int c = 0; c < nc; c++) if (count[c]) for (int k = 0; k < 3; k++) centre[c][k] = sum[c][k] / count[c];
    }
    uint32_t placed = 0;
    for (int c = 0; c < nc; c++) for (uint32_t s = 0; s < tiles; s++) if (cluster[s] == c) order[placed++] = s;
    uint32_t page = 0, slot = 0, pages = 1, tile_rows = 0;
    for (uint32_t o = 0; o < tiles; o++) {
        const uint32_t s = order[o];
        if (o && cluster[s] != cluster[order[o - 1]] && slot % PER_ROW) slot += PER_ROW - slot % PER_ROW;   /* a new row */
        if (o && cluster[s] != cluster[order[o - 1]]) slot += PER_ROW;          /* the gap row */
        if (slot >= PER_PAGE) page++, slot = 0;
        tile[s].page = page, tile[s].slot = slot++;
        if (page + 1 > pages) pages = page + 1;
        if (tile[s].slot / PER_ROW + 1 > tile_rows) tile_rows = tile[s].slot / PER_ROW + 1;
    }
    free(mean), free(cluster);

    /* palette rows: a tile's colours all in one row, rows filled in placing order */
    uint16_t (*row)[256] = calloc(256, sizeof *row);
    int used[256] = {0}, rows = 0, over = 0;
    if (!row) { free(order), free(tile), free(face_tile); return fail(why, n, "out of memory"); }
    for (uint32_t o = 0; o < tiles && !over; o++) {
        const uint32_t s = order[o];
        int r = rows - 1, need = 0;
        for (int q = 0; q < TILE * TILE && r >= 0; q++) {
            int found = 0;
            for (int c = 1; c < used[r] && !found; c++) found = row[r][c] == tile[s].texel[q];
            for (int e = 0; e < q && !found; e++) found = tile[s].texel[e] == tile[s].texel[q];
            need += !found;
        }
        if (r < 0 || used[r] + need > 256) {    /* a new row; index 0 stays transparent */
            if (rows == 256) { over = 1; break; }
            r = rows++, used[r] = 1;
        }
        for (int q = 0; q < TILE * TILE; q++) {
            int c = 1;
            while (c < used[r] && row[r][c] != tile[s].texel[q]) c++;
            if (c == used[r]) row[r][used[r]++] = tile[s].texel[q];
        }
        tile[s].row = r;
    }
    free(order);
    if (!over && atlas_page + pages > 16) { free(row), free(tile), free(face_tile); return fail(why, n, "colour faces: more texture pages than a model has"); }
    if (over || keep_rows + (uint32_t)rows > 256 || maxrow + 1 + (uint32_t)rows > 511) {
        free(row), free(tile), free(face_tile);
        return fail(why, n, "colour faces: more palette rows than a model has");
    }

    /* the new picture: the old one at the left, then the tile pages */
    const uint32_t w = (atlas_page - first + pages) * PAGE_W;
    const uint32_t tile_h = pages > 1 ? PAGE_H : tile_rows * TILE;
    const uint32_t h = keep_h > tile_h ? keep_h : tile_h;
    uint8_t *image = calloc((size_t)w * h, 1);
    uint16_t (*pal)[256] = calloc(keep_rows + (uint32_t)rows, sizeof *pal);
    if (!image || !pal || w > 1024 || h > 1024) {
        free(image), free(pal), free(row), free(tile), free(face_tile);
        return fail(why, n, w > 1024 || h > 1024 ? "colour faces: the texture grows too large" : "out of memory");
    }
    for (uint32_t y = 0; y < keep_h; y++) memcpy(image + (size_t)y * w, m->image + (size_t)y * m->w, keep_w);
    if (keep_rows) memcpy(pal, m->pal, keep_rows * sizeof *pal);
    for (int r = 0; r < rows; r++) memcpy(pal[keep_rows + (uint32_t)r], row[r], sizeof row[r]);
    for (uint32_t s = 0; s < tiles; s++) {
        const uint32_t x0 = (atlas_page - first + tile[s].page) * PAGE_W + tile[s].slot % PER_ROW * TILE, y0 = tile[s].slot / PER_ROW * TILE;
        for (int q = 0; q < TILE * TILE; q++) {
            int c = 1;
            while (row[tile[s].row][c] != tile[s].texel[q]) c++;
            image[(size_t)(y0 + (uint32_t)q / TILE) * w + x0 + (uint32_t)q % TILE] = (uint8_t)c;
        }
    }
    fi = 0;
    for (uint32_t p = 0; p < m->parts; p++)
        for (uint32_t i = 0; i < m->part[p].tris + m->part[p].quads; i++) {
            PeImpFace *f = face_at(&m->part[p], i);
            if (f->page != PE_IMP_PAGE_COLOUR) continue;
            const uint32_t s = face_tile[fi++];
            const uint8_t u0 = (uint8_t)(tile[s].slot % PER_ROW * TILE), v0 = (uint8_t)(tile[s].slot / PER_ROW * TILE);
            static const uint8_t corner[4][2] = {{0, 0}, {TILE - 1, 0}, {0, TILE - 1}, {TILE - 1, TILE - 1}};
            for (int j = 0; j < 4; j++) f->uv[j][0] = (uint8_t)(u0 + corner[j][0]), f->uv[j][1] = (uint8_t)(v0 + corner[j][1]);
            f->page = (uint16_t)(page_bits | (atlas_page + tile[s].page));
            f->clut = (uint16_t)((maxrow + (textured ? 1u : 0u) + (uint32_t)tile[s].row) << 6);
            done++;
        }
    free(m->image), free(m->pal);
    m->image = image, m->pal = pal, m->w = w, m->h = h, m->pal_rows = keep_rows + (uint32_t)rows;
    free(row), free(tile), free(face_tile);
    if (baked) *baked = done;
    return 0;
}
