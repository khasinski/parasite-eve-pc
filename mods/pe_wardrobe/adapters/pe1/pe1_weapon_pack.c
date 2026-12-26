/* A weapon from another game as one of Aya's own. See pe1_weapon_pack.h. */
#include "pe1_weapon_pack.h"
#include "pe1_bodies.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pe1/render_object.h"
#include "pe_tex_types.h"

#define NORMALS 240
#define QUAD 0x0a                            /* textured, solid: the kinds her own weapons use */
#define TRI 0x0f

/* texture records, as Render_SetupEntityPrims reads them */
typedef struct { uint8_t u0, v0; uint16_t clut; uint8_t u1, v1; uint16_t page; uint8_t u2, v2, u3, v3; } Tex;
_Static_assert(sizeof(Tex) == 12, "a triangle's texture record");

typedef struct { const PeImpPart *p; uint32_t part, parts, i; int only; const PeImpModel *m; } Walk;
static Walk walk(const PeImpModel *m, int only) { Walk w = {.m = m, .parts = m->parts, .only = only}; return w; }
/* each face in turn; *corners 4 or 3 */
static const PeImpFace *next(Walk *w, int *corners) {
    for (; w->part < w->parts; w->part++, w->i = 0) {
        if (w->only >= 0 && w->part != (uint32_t)w->only) continue;
        w->p = &w->m->part[w->part];
        if (w->i >= w->p->tris + w->p->quads) continue;
        *corners = w->i < w->p->tris ? 3 : 4;
        const PeImpFace *f = w->i < w->p->tris ? &w->p->tri[w->i] : &w->p->quad[w->i - w->p->tris];
        w->i++;
        return f;
    }
    return NULL;
}

/* The Model keeps the source's own page and palette words; its picture starts at the lowest page and
 * its palettes are stored in the order of their rows (as pe_model_from_imp reads it). */
static int first_page(const PeImpModel *m) {
    int first = 16, c;
    const PeImpFace *f;
    for (Walk w = walk(m, -1); (f = next(&w, &c));) if ((f->page & 15) < first) first = f->page & 15;
    return first;
}
static int pal_rank(const PeImpModel *m, int row) {
    uint8_t seen[1024] = {0};
    int rank = 0, c;
    const PeImpFace *f;
    for (Walk w = walk(m, -1); (f = next(&w, &c));) seen[f->clut >> 6 & 1023] = 1;
    for (int r = 0; r < row; r++) rank += seen[r];
    return rank;
}

void pe1_weapon_art_free(Pe1WeaponArt *art) {
    for (int i = 0; i < art->pages; i++) free(art->page[i].pixels), free(art->page[i].cluts);
    memset(art, 0, sizeof *art);
}

static int art_find(const Pe1WeaponArt *a, int page) {
    for (int i = 0; i < a->pages; i++) if (a->page[i].page == page) return i;
    return -1;
}

int pe1_weapon_art(const PeImpModel *m, int part, Pe1WeaponArt *out, char *why, size_t n) {
    const int first = first_page(m);
    int c;
    const PeImpFace *f;
    memset(out, 0, sizeof *out);
#define REFUSE(...) do { snprintf(why, n, __VA_ARGS__); pe1_weapon_art_free(out); return -1; } while (0)
    for (Walk w = walk(m, part); (f = next(&w, &c));) {
        if (f->page == PE_IMP_PAGE_COLOUR) REFUSE("its plain colours weren't made into a picture");
        const int page = (f->page & 15) - first, row = f->clut >> 6;
        int at = art_find(out, page), r = 0;
        if (at < 0) {
            if (out->pages == PE1_WEAPON_PAGES) REFUSE("its picture is spread over more than %d pages", PE1_WEAPON_PAGES);
            at = out->pages++;
            out->page[at].page = page;
        }
        Pe1WeaponPage *p = &out->page[at];
        while (r < p->rows && p->row[r] != row) r++;
        if (r == p->rows) {
            if (r == PE1_WEAPON_ROWS) REFUSE("it has more than %d palettes", PE1_WEAPON_ROWS);
            p->row[p->rows++] = row;
        }
        for (int j = 0; j < c; j++) {
            if (f->uv[j][0] / 2 + 1 > p->w) p->w = f->uv[j][0] / 2 + 1;
            if (f->uv[j][1] + 1 > p->h) p->h = f->uv[j][1] + 1;
        }
    }
    if (!out->pages) REFUSE("it has no faces");
    for (int i = 0; i < out->pages; i++) {
        Pe1WeaponPage *p = &out->page[i];
        p->pixels = calloc((size_t)(p->w * p->h), 2), p->cluts = calloc((size_t)p->rows * 256, 2);
        if (!p->pixels || !p->cluts) REFUSE("out of memory");
        for (int y = 0; y < p->h && y < (int)m->h; y++)
            for (int x = 0; x < 2 * p->w && p->page * 128 + x < (int)m->w; x++)
                p->pixels[y * p->w + x / 2] |= (uint16_t)(m->image[(size_t)y * m->w + (size_t)(p->page * 128 + x)] << (x & 1) * 8);
        for (int r = 0; r < p->rows; r++) {
            const int rank = pal_rank(m, p->row[r]);
            if (rank >= (int)m->pal_rows) REFUSE("palette %d is missing", rank);
            p->palette[r] = rank;
            memcpy(p->cluts + r * 256, m->pal[rank], 512);
        }
    }
    return 0;
#undef REFUSE
}

/* ---- the block ---- */
typedef struct { int16_t src[3]; uint32_t part; double n[3]; } Corner;

static void cross_of(const int16_t a[3], const int16_t b[3], const int16_t c[3], double out[3]) {
    const double e[3] = {b[0] - a[0], b[1] - a[1], b[2] - a[2]}, g[3] = {c[0] - a[0], c[1] - a[1], c[2] - a[2]};
    for (int i = 0; i < 3; i++) out[i] = e[(i + 1) % 3] * g[(i + 2) % 3] - e[(i + 2) % 3] * g[(i + 1) % 3];
}

/* +1 when a face's corners run so that (b - a) x (c - a) points out of the weapon, -1 the other way.
 * From the source's normals when it has them; else from most of its area facing away from its middle. */
static int winding(const PeImpModel *m, int part) {
    double mid[3] = {0}, votes = 0, area = 0, x[3];
    int c, count = 0;
    const PeImpFace *f;
    for (Walk w = walk(m, part); (f = next(&w, &c));)
        for (int j = 0; j < c; j++, count++) for (int a = 0; a < 3; a++) mid[a] += f->v[j][a];
    for (Walk w = walk(m, part); (f = next(&w, &c));) {
        cross_of(f->v[0], f->v[1], f->v[2], x);
        double by_n = 0, by_mid = 0;
        for (int a = 0; a < 3; a++) {
            by_n += x[a] * (f->n[0][a] + f->n[1][a] + f->n[2][a]);
            by_mid += x[a] * (f->v[0][a] - mid[a] / count);
        }
        votes += by_n > 0 ? 1 : by_n < 0 ? -1 : 0;
        area += by_mid > 0 ? sqrt(x[0] * x[0] + x[1] * x[1] + x[2] * x[2]) : by_mid < 0 ? -sqrt(x[0] * x[0] + x[1] * x[1] + x[2] * x[2]) : 0;
    }
    return (votes != 0 ? votes : area) < 0 ? -1 : 1;
}

typedef struct {
    const RenderObjectHeader *h;
    const RenderObjectPart *part;
    const RenderVec3s *vert, *bounds;        /* bounds: the body, each part's pair, the origin */
    const RenderPrimitiveDescriptor *desc;
    const uint8_t *command;
} Own;

/* Her own, in the one shape every one of them has: an unseen root, then the weapon. */
static int own_open(const void *own, Own *o) {
    if (!own) return -1;
    o->h = own;
    if (o->h->part_count != 2 || o->h->matrix_command_bytes != 2 || !o->h->vertex_count) return -1;
    o->part = (const void *)(o->h + 1);
    o->vert = (const void *)(o->part + 2);
    o->desc = (const void *)((const uint32_t *)(o->vert + o->h->vertex_count) + o->h->vertex_count);
    o->bounds = (const void *)(o->desc + o->h->packet34_count + o->h->packet28_count + o->h->packet24_count + o->h->packet1c_count);
    o->command = (const void *)(o->bounds + 2 + 4 + 1);
    return o->part[1].visible == 1 && o->part[1].vertex_start + o->part[1].vertex_count <= o->h->vertex_count &&
           o->command[0] == 0 && o->command[1] == 1 ? 0 : -1;
}

static int own_winding(const Own *o, const int16_t (*normals)[4]) {
    int votes = 0;
    for (int i = 0; i < o->h->packet34_count + o->h->packet28_count; i++) {
        const uint16_t *at = o->desc[i].lookup_indices;
        double x[3], d = 0;
        if (at[0] >= o->h->vertex_count || at[1] >= o->h->vertex_count || at[2] >= o->h->vertex_count) continue;
        const RenderVec3s *v[3] = {&o->vert[at[0]], &o->vert[at[1]], &o->vert[at[2]]};
        cross_of(&v[0]->x, &v[1]->x, &v[2]->x, x);
        for (int j = 0; j < 3; j++)
            if (v[j]->pad >= 0 && v[j]->pad < NORMALS) for (int a = 0; a < 3; a++) d += x[a] * normals[v[j]->pad][a];
        votes += d > 0 ? 1 : d < 0 ? -1 : 0;
    }
    return votes < 0 ? -1 : 1;
}

int pe1_weapon_pack(const PeImpModel *m, int part, const Pe1WeaponHold *hold, const Pe1WeaponArt *art,
                    const Pe1WeaponSpot *spots, const void *own, const int16_t (*normals)[4], int kind, int by_hand,
                    Pe1WeaponBlock *out, char *why, size_t n) {
    Own o;
    int faces = 0, quads = 0, corners = 0, c, count = 0, rc = -1;
    const PeImpFace *f;
    memset(out, 0, sizeof *out);
    if (own_open(own, &o)) { snprintf(why, n, "her own weapon isn't laid out as expected"); return -1; }
    for (Walk w = walk(m, part); (f = next(&w, &c));) faces++, quads += c == 4, corners += c;
    if (!faces || corners > 30000) { snprintf(why, n, "%d faces", faces); return -1; }
    const int turn = winding(m, part), flip = turn != own_winding(&o, normals);

    Corner *v = malloc((size_t)corners * sizeof *v);
    uint16_t *index = malloc((size_t)faces * 4 * sizeof *index);
    if (!v || !index) { snprintf(why, n, "out of memory"); goto done; }
    /* one vertex for each place, its normal shared by the faces that meet there */
    int at = 0;
    for (Walk w = walk(m, part); (f = next(&w, &c)); at++) {
        double face_n[3];
        cross_of(f->v[0], f->v[1], f->v[2], face_n);
        for (int j = 0; j < c; j++) {
            int k = 0;
            const int given = f->n[j][0] || f->n[j][1] || f->n[j][2];
            while (k < count && (v[k].part != w.part || memcmp(v[k].src, f->v[j], sizeof v[k].src))) k++;
            if (k == count) v[count] = (Corner){.part = w.part}, memcpy(v[count++].src, f->v[j], sizeof v[k].src);
            for (int a = 0; a < 3; a++) v[k].n[a] += given ? f->n[j][a] : turn * face_n[a];
            index[at * 4 + j] = (uint16_t)(k + 1);
        }
    }

    const int tris = faces - quads, verts = count + 1;
    const size_t size = sizeof *o.h + 2 * sizeof *o.part + (size_t)verts * (sizeof *o.vert + 4) + (size_t)faces * sizeof *o.desc +
                        7 * sizeof *o.bounds + 4 + (size_t)quads * 16 + (size_t)tris * 12;
    uint8_t *block = calloc(1, size);
    if (!block) { snprintf(why, n, "out of memory"); goto done; }
    RenderObjectHeader *h = (void *)block;
    *h = *o.h;
    h->vertex_count = (uint16_t)verts, h->packet34_count = (uint16_t)quads, h->packet28_count = (uint16_t)tris;
    h->packet24_count = h->packet1c_count = 0;
    RenderObjectPart *pt = (void *)(h + 1);
    memcpy(pt, o.part, 2 * sizeof *pt);
    pt[0].vertex_start = 0, pt[0].vertex_count = 1, pt[0].visible = 0;
    pt[1].vertex_start = 1, pt[1].vertex_count = (uint16_t)count;
    RenderVec3s *vert = (void *)(pt + 2);
    out->tip = out->own_tip = 0;
    const int way = pe1_weapon_kind(kind)->use == PE_IMP_WEAPON_MELEE ? -1 : 1;     /* the club's striking end is at -Y */
    for (int i = 0; i < count; i++) {
        int16_t p[1][3];
        double nn[3] = {0}, best = -1e30;
        for (int a = 0; a < 3; a++) p[0][a] = (int16_t)(v[i].src[a] + (v[i].part < m->bones ? m->pos[v[i].part][a] : 0));
        pe1_weapon_place(hold, p, 1);
        for (int r = 0; r < 3; r++) for (int a = 0; a < 3; a++) nn[r] += hold->turn[r][a] * v[i].n[a];
        if (p[0][1] * way > out->tip) out->tip = p[0][1] * way;
        if (by_hand) pe1_body_grip_to_hand(p[0], nn);
        RenderVec3s *q = &vert[i + 1];
        q->x = p[0][0], q->y = p[0][1], q->z = p[0][2];
        for (int t = 0; t < NORMALS; t++) {
            const double d = nn[0] * normals[t][0] + nn[1] * normals[t][1] + nn[2] * normals[t][2];
            if (d > best) best = d, q->pad = (int16_t)t;
        }
    }
    for (int i = 0; i < o.part[1].vertex_count; i++) {
        const int y = o.vert[o.part[1].vertex_start + i].y * way;
        if (y > out->own_tip) out->own_tip = y;
    }
    uint32_t *colour = (void *)(vert + verts);
    for (int i = 0; i < verts; i++) colour[i] = 0x00808080;
    RenderPrimitiveDescriptor *desc = (void *)(colour + verts);
    uint8_t *tail = (void *)(desc + faces);
    memcpy(tail, o.bounds, 7 * sizeof *o.bounds);            /* her own one's spheres: reach and hits don't change */
    tail += 7 * sizeof *o.bounds;
    tail[0] = 0, tail[1] = 1;                                /* draw order: the root, then the weapon */
    tail += 4;
    for (int pass = 4; pass >= 3; pass--) {                  /* four-cornered faces first */
        at = 0;
        for (Walk w = walk(m, part); (f = next(&w, &c)); at++) {
            if (c != pass) continue;
            const int order[4] = {0, flip ? 2 : 1, flip ? 1 : 2, 3};
            const int pg = art_find(art, (f->page & 15) - first_page(m));
            int row = 0;
            if (pg < 0) { snprintf(why, n, "a face has no picture"); free(block); goto done; }
            while (row < art->page[pg].rows - 1 && art->page[pg].row[row] != f->clut >> 6) row++;
            desc->reserved00[0] = desc->reserved00[1] = desc->reserved00[2] = 0x80;
            desc->kind = c == 4 ? QUAD : TRI;
            for (int j = 0; j < c; j++) desc->lookup_indices[j] = index[at * 4 + order[j]];
            desc++;
            const uint8_t *uv[4];
            for (int j = 0; j < 4; j++) uv[j] = f->uv[order[j < c ? j : 0]];
            const Tex t = {uv[0][0], uv[0][1], pe_tex_clut_row(spots[pg].clut, row), uv[1][0], uv[1][1], spots[pg].tpage,
                           uv[2][0], uv[2][1], 0, 0};
            memcpy(tail, &t, sizeof t);
            if (c == 4) tail[12] = uv[3][0], tail[13] = uv[3][1];
            tail += c == 4 ? 16 : 12;
        }
    }
    out->model = block, out->size = size, out->verts = verts, out->quads = quads, out->tris = tris;
    out->packets = 2 * ((size_t)quads * sizeof(RenderPacket34) + (size_t)tris * sizeof(RenderPacket28)) +
                   2 * (sizeof(RenderAnimationLookupEntry) + sizeof(RenderMatrix));
    rc = 0;
done:
    free(v), free(index);
    return rc;
}
