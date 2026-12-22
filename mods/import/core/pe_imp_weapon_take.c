/* A weapon out of the hand it is modelled in, for games that store the two as one part: see
 * pe_imp_weapon_take in pe_imp_weapon.h. Knows no game by name; the source says how its hands close.
 * The hand and the weapon share no vertex, so the part falls into connected pieces: the hand is the
 * one round the wrist's axis and no bigger than a hand, with any small piece in it (a thumb).
 * Tested by pe_mod_weapon_view_test.c. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pe_imp_weapon.h"

#define FACES_MAX 2000                       /* a weapon and a hand are some 100 */
/* A hand, by its owner's joint height: how far it reaches along the forearm, how wide it is either
 * side of it, how near the wrist it starts; and where along it a fist closes. */
#define HAND_LONG 0.18
#define HAND_WIDE 0.075
#define HAND_STARTS 0.02
#define FIST 0.64
/* A piece at least this many times as long as it is thick shows which way the weapon points. Barrels that lie
 * on a slant are 2.7 and up; a rifle's receiver and handle in one piece is 1.5, a launcher with a bent stock
 * 1.8, and their long way is only a diagonal. */
#define SLENDER 2.2

#define PAGE_W 128u                          /* texels across a page of an 8-bit picture */

typedef struct { double lo[3], hi[3]; int faces; } Box;

static const PeImpFace *face_at(const PeImpPart *p, uint32_t k, int *corners) {
    *corners = k < p->tris ? 3 : 4;
    return k < p->tris ? &p->tri[k] : &p->quad[k - p->tris];
}
static double dot(const double a[3], const double b[3]) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
static void cross(const double a[3], const double b[3], double o[3]) {
    o[0] = a[1] * b[2] - a[2] * b[1], o[1] = a[2] * b[0] - a[0] * b[2], o[2] = a[0] * b[1] - a[1] * b[0];
}
static int unit(double a[3]) {
    const double l = sqrt(dot(a, a));
    if (!(l > 1e-9)) return -1;
    for (int c = 0; c < 3; c++) a[c] /= l;
    return 0;
}

static int touch(const PeImpPart *p, uint32_t a, uint32_t b) {
    int na, nb;
    const PeImpFace *f = face_at(p, a, &na), *g = face_at(p, b, &nb);
    for (int i = 0; i < na; i++)
        for (int j = 0; j < nb; j++) if (!memcmp(f->v[i], g->v[j], sizeof f->v[i])) return 1;
    return 0;
}
static int root(int *of, int k) { while (of[k] != k) k = of[k] = of[of[k]]; return k; }

/* The long way through one piece (its principal axis), from `near` on. */
static void long_way(const PeImpPart *p, int *of, int piece, const double near[3], double out[3]) {
    const uint32_t faces = p->tris + p->quads;
    double mean[3] = {0}, cov[3][3] = {{0}};
    int n = 0, corners;
    for (int pass = 0; pass < 2; pass++)
        for (uint32_t k = 0; k < faces; k++) {
            if (root(of, (int)k) != piece) continue;
            const PeImpFace *f = face_at(p, k, &corners);
            for (int j = 0; j < corners; j++) {
                if (!pass) { n++; for (int c = 0; c < 3; c++) mean[c] += f->v[j][c]; continue; }
                for (int r = 0; r < 3; r++)
                    for (int c = 0; c < 3; c++) cov[r][c] += (f->v[j][r] - mean[r] / n) * (f->v[j][c] - mean[c] / n) / n;
            }
        }
    for (int c = 0; c < 3; c++) out[c] = near[c] + 0.1 * (c + 1);
    for (int step = 0; step < 200; step++) {
        double v[3];
        for (int r = 0; r < 3; r++) v[r] = dot(cov[r], out);
        if (unit(v)) { memcpy(out, near, 3 * sizeof *out); return; }
        memcpy(out, v, sizeof v);
    }
}

/* How many times as long as thick one piece is: along `way`, and across it in the plane of the forearm and
 * the thumb (`side`: that plane's normal). */
static double slender(const PeImpPart *p, int *of, int piece, const double way[3], const double side[3]) {
    double lo[2] = {0}, hi[2] = {0}, thick[3];
    int any = 0, corners;
    cross(way, side, thick);
    for (uint32_t k = 0; k < p->tris + p->quads; k++) {
        if (root(of, (int)k) != piece) continue;
        const PeImpFace *f = face_at(p, k, &corners);
        for (int j = 0; j < corners; j++, any = 1) {
            const double v[3] = {f->v[j][0], f->v[j][1], f->v[j][2]}, d[2] = {dot(way, v), dot(thick, v)};
            for (int c = 0; c < 2; c++) {
                if (!any || d[c] < lo[c]) lo[c] = d[c];
                if (!any || d[c] > hi[c]) hi[c] = d[c];
            }
        }
    }
    return (hi[0] - lo[0]) / (hi[1] - lo[1] + 1);
}

/* The picture and palettes the kept faces use. A Model's first page and palette are the lowest its
 * faces name (pe_model_imp.c, the fit layer), so a part of one can't keep the whole of either. */
static int own_picture(const PeImpModel *from, const PeImpPart *p, const uint8_t *keep, PeImpModel *out) {
    uint8_t row[1024] = {0}, used[1024] = {0};
    uint32_t first = 16, lo = 16, hi = 0, rows = 0;
    int corners;
    for (uint32_t a = 0; a < from->parts; a++)
        for (uint32_t k = 0; k < from->part[a].tris + from->part[a].quads; k++) {
            const PeImpFace *f = face_at(&from->part[a], k, &corners);
            if (f->page == PE_IMP_PAGE_COLOUR) return -1;
            if ((f->page & 15u) < first) first = f->page & 15u;
            row[f->clut >> 6] = 1;
        }
    for (uint32_t k = 0; k < p->tris + p->quads; k++) {
        if (!keep[k]) continue;
        const PeImpFace *f = face_at(p, k, &corners);
        if ((f->page & 15u) < lo) lo = f->page & 15u;
        if ((f->page & 15u) > hi) hi = f->page & 15u;
        rows += !used[f->clut >> 6], used[f->clut >> 6] = 1;
    }
    const uint32_t x = (lo - first) * PAGE_W;
    if (x >= from->w) return -1;
    out->w = (hi - lo + 1) * PAGE_W, out->h = from->h, out->pal_rows = rows;
    if (out->w > from->w - x) out->w = from->w - x;
    out->image = malloc((size_t)out->w * out->h), out->pal = malloc(rows * sizeof *out->pal);
    if (!out->image || !out->pal) return -1;
    for (uint32_t y = 0; y < out->h; y++) memcpy(out->image + (size_t)y * out->w, from->image + (size_t)y * from->w + x, out->w);
    for (uint32_t r = 0, rank = 0, to = 0; r < 1024; r++) {
        if (!row[r]) continue;
        if (used[r]) {
            if (rank >= from->pal_rows) return -1;
            memcpy(out->pal[to++], from->pal[rank], sizeof *out->pal);
        }
        rank++;
    }
    return 0;
}

int pe_imp_weapon_take(const PeImpModel *from, int part, const PeImpHand *hand, uint32_t use, PeImpModel *out, char *why, size_t n) {
    int rc = -1, *of = NULL, corners;
    uint8_t *keep = NULL;
    Box *box = NULL;
    PeImpPart *to = NULL;
    memset(out, 0, sizeof *out);
#define BAD(...) do { snprintf(why, n, __VA_ARGS__); goto done; } while (0)
    if (part < 0 || (uint32_t)part >= from->parts) BAD("no such part");
    const PeImpPart *p = &from->part[part];
    const uint32_t faces = p->tris + p->quads;
    if (!faces || faces > FACES_MAX) BAD("%u faces in the hand", (unsigned)faces);
    double lo = 0, hi = 0;
    for (uint32_t b = 0; b < from->bones; b++) {
        if (!b || from->pos[b][1] < lo) lo = from->pos[b][1];
        if (!b || from->pos[b][1] > hi) hi = from->pos[b][1];
    }
    const double tall = hi - lo;
    if (tall <= 0) BAD("its owner has no height");

    of = malloc(faces * sizeof *of), box = calloc(faces, sizeof *box), keep = calloc(faces, 1);
    if (!of || !box || !keep) BAD("out of memory");
    for (uint32_t k = 0; k < faces; k++) of[k] = (int)k;
    for (uint32_t k = 1; k < faces; k++)
        for (uint32_t i = 0; i < k; i++) if (root(of, (int)i) != root(of, (int)k) && touch(p, i, k)) of[root(of, (int)k)] = root(of, (int)i);

    /* bounds of each piece: along the forearm, toward the thumb, across */
    double axis[3][3];
    for (int c = 0; c < 3; c++) axis[0][c] = hand->out[c], axis[1][c] = hand->thumb[c];
    cross(axis[1], axis[0], axis[2]);
    for (uint32_t k = 0; k < faces; k++) {
        Box *b = &box[root(of, (int)k)];
        const PeImpFace *f = face_at(p, k, &corners);
        for (int j = 0; j < corners; j++) {
            const double v[3] = {f->v[j][0], f->v[j][1], f->v[j][2]};
            for (int c = 0; c < 3; c++) {
                const double d = dot(axis[c], v);
                if ((!b->faces && !j) || d < b->lo[c]) b->lo[c] = d;
                if ((!b->faces && !j) || d > b->hi[c]) b->hi[c] = d;
            }
        }
        b->faces++;
    }
    int own = -1;
    for (uint32_t k = 0; k < faces; k++) {
        const Box *b = &box[k];
        if (!b->faces || b->lo[0] < -HAND_STARTS * tall || b->lo[0] > HAND_STARTS * tall || b->hi[0] > HAND_LONG * tall) continue;
        int round = 1;
        for (int c = 1; c < 3; c++)
            if (b->lo[c] >= 0 || b->hi[c] <= 0 || -b->lo[c] > HAND_WIDE * tall || b->hi[c] > HAND_WIDE * tall) round = 0;
        if (round && (own < 0 || b->faces > box[own].faces)) own = (int)k;
    }
    if (own < 0) BAD("the hand can't be told from the weapon");
    const Box *h = &box[own];
    uint32_t tris = 0, quads = 0;
    for (uint32_t k = 0; k < faces; k++) {
        const Box *b = &box[root(of, (int)k)];
        int in = 1;                                                      /* its middle in the hand, at most half its size */
        for (int c = 0; c < 3 && b != h; c++) {
            const double at = (b->lo[c] + b->hi[c]) / 2;
            if (at < h->lo[c] || at > h->hi[c] || b->hi[c] - b->lo[c] > (h->hi[c] - h->lo[c]) / 2) in = 0;
        }
        keep[k] = (uint8_t)!in;
        if (!in) k < p->tris ? tris++ : quads++;
    }
    if (!tris && !quads) { rc = 1; BAD("an empty hand"); }

    /* the middle of the fist, then which way the weapon points and its top lies */
    double grip[3], fwd[3], up[3], left[3], way[3];
    const double mid[3] = {h->lo[0] + FIST * (h->hi[0] - h->lo[0]), (h->lo[1] + h->hi[1]) / 2, (h->lo[2] + h->hi[2]) / 2};
    for (int c = 0; c < 3; c++) grip[c] = mid[0] * axis[0][c] + mid[1] * axis[1][c] + mid[2] * axis[2][c];
    const int gun = (use & PE_IMP_WEAPON_GUN) != 0;                      /* out along the forearm; a blade, along the thumb */
    memcpy(fwd, axis[gun ? 0 : 1], sizeof fwd);
    for (int c = 0; c < 3; c++) up[c] = gun ? axis[1][c] : -axis[0][c];
    int barrel = -1;                                                     /* the piece that reaches farthest that way */
    const int c0 = gun ? 0 : 1;
    for (uint32_t k = 0; k < faces; k++)
        if (box[k].faces && keep[k] && (barrel < 0 || box[k].hi[c0] - box[k].lo[c0] > box[barrel].hi[c0] - box[barrel].lo[c0])) barrel = (int)k;
    long_way(p, of, barrel, fwd, way);
    if (dot(way, fwd) < 0) for (int c = 0; c < 3; c++) way[c] = -way[c];
    /* a long gun lies across the fist, its other end in the other hand: straightened; a short one's
     * few degrees are only its shape, and a stubby piece's long way is only its diagonal */
    if (dot(way, fwd) > 0.5 && dot(way, fwd) < (gun ? 0.985 : 1.0) && slender(p, of, barrel, way, axis[2]) >= SLENDER)
        memcpy(fwd, way, sizeof fwd);
    if (!gun) {                                                          /* held either way up: the blade is the longer end */
        double far = 0;
        for (uint32_t k = 0; k < faces; k++) {
            if (!keep[k]) continue;
            const PeImpFace *f = face_at(p, k, &corners);
            for (int j = 0; j < corners; j++) {
                const double v[3] = {f->v[j][0] - grip[0], f->v[j][1] - grip[1], f->v[j][2] - grip[2]}, d = dot(v, fwd);
                if (fabs(d) > fabs(far)) far = d;
            }
        }
        if (far < 0) for (int c = 0; c < 3; c++) fwd[c] = -fwd[c];
    }
    const double lean = dot(up, fwd);
    for (int c = 0; c < 3; c++) up[c] -= lean * fwd[c];
    if (unit(up)) BAD("it points at the thumb");
    cross(up, fwd, left);

    out->bones = out->parts = 1;
    out->parent = malloc(sizeof *out->parent);
    out->rel = calloc(1, sizeof *out->rel), out->pos = calloc(1, sizeof *out->pos);
    out->part = to = calloc(1, sizeof *out->part);
    if (!out->parent || !out->rel || !out->pos || !to) BAD("out of memory");
    out->parent[0] = -1;
    if (own_picture(from, p, keep, out)) BAD("its picture can't be cut out");
    to->tri = tris ? malloc(tris * sizeof *to->tri) : NULL, to->quad = quads ? malloc(quads * sizeof *to->quad) : NULL;
    if ((tris && !to->tri) || (quads && !to->quad)) BAD("out of memory");
    const double scale = PE_IMP_WEAPON_TAKEN_HEIGHT / tall;
    for (uint32_t k = 0; k < faces; k++) {
        if (!keep[k]) continue;
        PeImpFace *f = k < p->tris ? &to->tri[to->tris++] : &to->quad[to->quads++];
        *f = *face_at(p, k, &corners);
        for (int j = 0; j < corners; j++) {
            const double v[3] = {(f->v[j][0] - grip[0]) * scale, (f->v[j][1] - grip[1]) * scale, (f->v[j][2] - grip[2]) * scale};
            const double m[3] = {f->n[j][0], f->n[j][1], f->n[j][2]};
            const double at[3] = {dot(left, v), -dot(up, v), -dot(fwd, v)}, nn[3] = {dot(left, m), -dot(up, m), -dot(fwd, m)};
            for (int c = 0; c < 3; c++) {
                if (fabs(at[c]) > 32767) BAD("a vertex out of range");
                f->v[j][c] = (int16_t)lround(at[c]);
                f->n[j][c] = (int16_t)lround(nn[c] < -32768 ? -32768 : nn[c] > 32767 ? 32767 : nn[c]);
            }
        }
    }
    rc = pe_imp_model_check(out, why, n) ? -1 : 0;
done:
    free(of), free(box), free(keep);
    if (rc) { pe_imp_model_free(out); memset(out, 0, sizeof *out); }
    return rc;
#undef BAD
}

int pe_imp_weapon_take_emit(PeImpSink *sink, const PeImpModel *from, int part, const PeImpHand *hand, uint32_t use,
                            const char *id, const char *name, char *why, size_t n) {
    char quiet[160];
    PeImpModel *m = calloc(1, sizeof *m);
    if (!m) { snprintf(why, n, "out of memory"); return -1; }
    const int rc = pe_imp_weapon_take(from, part, hand, use, m, quiet, sizeof quiet);
    if (rc) { free(m); return 0; }                                       /* the rest of the file is still good */
    if (!pe_imp_emit(sink, PE_IMP_MODEL, id, name, m)) return 0;
    snprintf(why, n, "could not catalog %s", id);
    return -1;
}
