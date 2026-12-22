/* The skins builder target (see pe_skin_build.h). A port of tools/re2-skin/build_re2_skin.py:
 * the same steps in the same order, Python's evaluation order and rounding kept, so the files are
 * byte for byte the same (texture.bin aside: our colour reduction replaces Pillow's).
 *
 *   1. Aya from the PE disc: her jacket bundle (image 20), idle pose (row 0x15), world matrices.
 *   2. The fit: each source part placed over the Aya bone it matches (rig profile), in that bone's frame.
 *      With PeSkinFitOptions.proportions, first the costume's own bone lengths (pe1_fit_own_lengths) on her
 *      skeleton, and the parts placed on that; not in build_re2_skin.py.
 *      With PeSkinFitOptions.width, body and limb parts narrowed to Aya's across (pe1_fit_width); with
 *      PeSkinFitOptions.bind, each vertex past a joint goes to the bone beyond it (pe1_fit_bind_joints,
 *      pe1_fit_corner_bone); neither is in build_re2_skin.py.
 *   3. Faces hidden inside the body left out; texture groups packed into Aya's 4-bit page, or, a texture
 *      too big for it, over several (host/pe_skin_pages.h; not in build_re2_skin.py).
 *   4. model.bin (Aya's bundle with the new mesh), day1-8.bin, texture.bin, meta.bin.
 *   5. rooms.bin: the rows rooms install for Aya's 31- and 23-part skeletons, retarget to 29. */
#include "pe1_skin_fit.h"
#include "pe1_anim_check.h"
#include "../../pe_skin_quant.h"
#include "pe1_wardrobe_adapter.h"
#include "../../../host/pe_skin_pages.h"
#include "pe1/entity_allocation.h"

#define AYA_ENTRY 20
#define AYA_TEX 15
#define PAGE_WORDS (64 * 255)   /* a page's picture as the atlas fills it */
#define ROW_LEAST 300    /* the shortest row the loader takes: one frame on the 23-part dress */

/* ---- Aya ---- */
static void aya_free(Aya *a) {
    pe_imp_buf_free(&a->blob), pe_imp_md_free(&a->md), free(a->world), free(a->wvalid), pe_imp_buf_free(&a->raw);
}

static int rows_of(const PeImpBuf *blob, int row_of[256]) {
    PeImpRec *r;
    int n = pe_imp_records(blob, 0x10, &r);
    for (int i = 0; i < 256; i++) row_of[i] = -1;
    if (n < 0) return -1;
    for (int i = 0; i < n; i++) row_of[r[i].slot] = (int)r[i].off;      /* a dict: the last wins */
    free(r);
    return 0;
}

static int first_model(const PeImpBuf *blob, uint32_t *off, uint32_t *trailing) {
    PeImpRec *r;
    int n = pe_imp_records(blob, 0x0C, &r);
    if (n < 1) { free(r); return -1; }
    *off = r[0].off, *trailing = r[0].group;
    free(r);
    return 0;
}

static int load_aya(PeImpPe *pe, Aya *a) {
    memset(a, 0, sizeof *a);
    uint32_t end, uv;
    if (pe_imp_pe_image(pe, AYA_ENTRY, &a->blob) || first_model(&a->blob, &a->off, &a->trailing) ||
        pe_imp_md_decode(&a->blob, a->off, &a->md) || rows_of(&a->blob, a->row_of) || a->row_of[IDLE_ROW] < 0 ||
        pe_imp_anim_frame(&a->blob, (uint32_t)a->row_of[IDLE_ROW], 0, &a->idle) ||
        pe_imp_md_extent(&a->blob, a->off, &end, &uv) || (uint64_t)a->off + end > a->blob.n)
        return -1;
    a->world = calloc((size_t)a->md.verts + 1, sizeof *a->world);
    a->wvalid = calloc((size_t)a->md.verts + 1, 1);
    a->raw.b = malloc(end ? end : 1), a->raw.n = end;
    if (!a->world || !a->wvalid || !a->raw.b) return -1;
    pe1_fit_pose_aya(a);
    memcpy(a->raw.b, a->blob.b + a->off, end);
    return 0;
}

/* ---- faces: what's buried inside the body is left out ---- */
typedef PeSkinFace Face;

static int collect_faces(const PeImpModel *m, const Fit *fit, Face **out, int *count) {
    const PeImpRig *rig = fit->rig;
    int cap = 0, n = 0;
    for (int p = 0; p < rig->parts; p++) cap += (int)(m->part[p].tris + m->part[p].quads);
    Face *fs = malloc((size_t)(cap ? cap : 1) * sizeof *fs);
    if (!fs) return -1;
    double bottom = 0;
    int first = 1, low = 0;
    if (rig->bury_lids) {
        const Placed *pc = &fit->part[rig->chest_part];
        FOR_CORNERS(m, rig->chest_part, f, k, {
            V3 w;
            pe1_fit_vertex(fit, pc, f->v[k], w);
            if (first || w[1] > bottom) bottom = w[1];
            if (first || f->v[k][1] > low) low = f->v[k][1];
            first = 0;
        })
    }
    int hips_out = 0, lid_out = 0;
    for (int p = 0; p < rig->parts; p++) {
        for (int kind = 1; kind >= 0; kind--) {                    /* quads, then triangles */
            const PeImpPart *pt = &m->part[p];
            int nf = kind ? (int)pt->quads : (int)pt->tris, nc = kind ? 4 : 3;
            for (int i = 0; i < nf; i++) {
                const PeImpFace *f = kind ? &pt->quad[i] : &pt->tri[i];
                if (rig->bury_lids && p == rig->hips_part) {
                    int all = 1;
                    for (int k = 0; k < nc; k++) { V3 w; pe1_fit_vertex(fit, &fit->part[p], f->v[k], w); all &= w[1] < bottom; }
                    if (all) { hips_out++; continue; }
                }
                if (rig->bury_lids && p == rig->chest_part) {
                    int all = 1;
                    for (int k = 0; k < nc; k++) all &= f->v[k][1] > low - 10;
                    if (all) { lid_out++; continue; }
                }
                fs[n].f = f, fs[n].part = p, fs[n].corners = nc, fs[n].page_base = fs[n].dx = fs[n].dy = fs[n].page = 0, n++;
            }
        }
    }
    *out = fs, *count = n;
    return 0;
}

/* Portable 4bpp texture atlas repacker & 16-color CLUT quantizer live in pe_skin_quant.c. */

static int write_texture(PeImpPe *pe, const uint16_t *image, const uint16_t *pal, PeImpBuf *out) {
    if (pe_imp_pe_image(pe, AYA_TEX, out)) return -1;
    uint32_t td, tdesc;
    if (pe_imp_word(out, 4, &td) || pe_imp_word(out, td + 0x28, &tdesc)) return -1;
    uint32_t tat = tdesc & 0x3fffff;
    int done_img = 0, done_pal = 0;
    for (uint32_t i = 0; i < (tdesc >> 22); i++) {
        uint32_t r = tat + 20 * i, src, rect, sec, rect2;
        if (pe_imp_word(out, r + 4, &src) || pe_imp_word(out, r + 8, &rect) || pe_imp_word(out, r + 12, &sec) || pe_imp_word(out, r + 16, &rect2)) return -1;
        uint32_t x = (rect >> 10) & 0x7ff, y = rect >> 21, w = rect & 0x3ff, h = (src >> 24) ? (src >> 24) : 256;
        if (x == 960 && y == 256 && w == 64) {
            uint32_t cnt = w * h < 64 * 255 ? w * h : 64 * 255;
            for (uint32_t k = 0; k < cnt; k++) {
                uint32_t o = (src & 0xffffff) + 2 * k;
                if (o + 2 > out->n) return -1;
                out->b[o] = (uint8_t)image[k], out->b[o + 1] = (uint8_t)(image[k] >> 8);
            }
            done_img = 1;
        }
        if (x == 0 && y == 448 && w == 256) {
            uint32_t cnt = w * h < 512 ? w * h : 512;
            for (uint32_t k = 0; k < cnt; k++) {
                uint32_t o = (src & 0xffffff) + 2 * k;
                if (o + 2 > out->n) return -1;
                out->b[o] = (uint8_t)pal[k], out->b[o + 1] = (uint8_t)(pal[k] >> 8);
            }
            done_pal = 1;
        }
        if (sec & 0xffffff) {
            uint32_t x2 = (rect2 >> 10) & 0x7ff, y2 = rect2 >> 21, w2 = rect2 & 0x3ff, h2 = sec >> 24;
            if (x2 == 0 && y2 == 448 && w2 == 256) {
                uint32_t base = (src & 0xffffff) + (sec & 0xffffff), cnt = w2 * h2 < 512 ? w2 * h2 : 512;
                for (uint32_t k = 0; k < cnt; k++) {
                    uint32_t o = base + 2 * k;
                    if (o + 2 > out->n) return -1;
                    out->b[o] = (uint8_t)pal[k], out->b[o + 1] = (uint8_t)(pal[k] >> 8);
                }
                done_pal = 1;
            }
        }
    }
    return done_img && done_pal ? 0 : -1;
}

/* ---- a texture of several pages ---- */
/* The faces sorted by page, the order within a page kept, with the first one model.bin writes (the quads,
 * then the triangles) on page 0: pages swap numbers for that. start[g] is page g's first face. */
static int sort_pages(Face *fs, int nf, int pages, int start[PE_SKIN_ATLAS_PAGES + 1]) {
    int first = 0, n = 0;
    while (first < nf && fs[first].corners != 4) first++;
    first = nf ? fs[first < nf ? first : 0].page : 0;
    Face *by = malloc((size_t)(nf ? nf : 1) * sizeof *by);
    if (!by) return -1;
    for (int i = 0; i < nf; i++) fs[i].page = fs[i].page == first ? 0 : fs[i].page == 0 ? first : fs[i].page;
    for (int g = 0; g < pages; g++) {
        start[g] = n;
        for (int i = 0; i < nf; i++) if (fs[i].page == g) by[n++] = fs[i];
    }
    start[pages] = n;
    memcpy(fs, by, (size_t)nf * sizeof *fs);
    free(by);
    return n == nf ? 0 : -1;
}

/* Pages 1 and up, after the texture's own data. words, pal: every page's, one after another. */
static int append_pages(PeImpBuf *tex, const uint16_t *words, const uint16_t *pal, int pages) {
    const size_t more = (size_t)(pages - 1) * PE_SKIN_PAGE_BYTES + PE_SKIN_PAGES_END;
    if (pages < 2) return 0;
    uint8_t *b = realloc(tex->b, tex->n + more), *o;
    if (!b) return -1;
    tex->b = b, o = b + tex->n, tex->n += (uint32_t)more;
    memset(o, 0, more);
    for (int g = 1; g < pages; g++, o += PE_SKIN_PAGE_BYTES) {
        const uint16_t *w = words + (size_t)g * PAGE_WORDS, *c = pal + (size_t)g * PE_SKIN_PAGE_COLOURS;
        uint8_t *oc = o + 2 * PE_SKIN_PAGE_HALFWORDS;
        for (int k = 0; k < PAGE_WORDS; k++) o[2 * k] = (uint8_t)w[k], o[2 * k + 1] = (uint8_t)(w[k] >> 8);
        for (int k = 0; k < PE_SKIN_PAGE_COLOURS; k++) oc[2 * k] = (uint8_t)c[k], oc[2 * k + 1] = (uint8_t)(c[k] >> 8);
    }
    memcpy(o, "PEXT", 4), o[4] = (uint8_t)(pages - 1);
    return 0;
}

/* ---- model.bin's mesh ---- */
static int winding_sign_i(const int16_t (*pts)[3], const long long *n) {
    long long ab[3], ac[3], c[3];
    for (int k = 0; k < 3; k++) ab[k] = pts[1][k] - pts[0][k], ac[k] = pts[2][k] - pts[0][k];
    c[0] = ab[1] * ac[2] - ab[2] * ac[1], c[1] = ab[2] * ac[0] - ab[0] * ac[2], c[2] = ab[0] * ac[1] - ab[1] * ac[0];
    return c[0] * n[0] + c[1] * n[1] + c[2] * n[2] > 0 ? 1 : -1;
}

static int aya_winding(const Aya *a, const double (*tab)[3]) {
    const PeImpMd *md = &a->md;
    int votes = 0;
    for (int d = 0; d < md->pk[0] + md->pk[1] && d < md->nd; d++) {
        const uint16_t *idx = md->D[d].idx;
        V3 nsum = {0, 0, 0}, pts[3];
        for (int j = 0; j < 3; j++) {
            if (idx[j] >= md->verts) return 1;
            uint32_t at = 0x1C + 12u * (uint32_t)md->parts + 8u * idx[j] + 6;
            int pad = (int16_t)(a->raw.b[at] | a->raw.b[at + 1] << 8);
            if (pad < 0) pad += 240;
            if (pad < 0 || pad >= 240) return 1;
            for (int c = 0; c < 3; c++) pts[j][c] = md->V[idx[j]][c];
            vadd(j ? nsum : (double[3]){0, 0, 0}, tab[pad], nsum);
        }
        V3 ab, ac, cr;
        vsub(pts[1], pts[0], ab), vsub(pts[2], pts[0], ac), vcross(ab, ac, cr);
        votes += vdot(cr, nsum) > 0 ? 1 : -1;
    }
    return votes > 0 ? 1 : -1;
}

typedef struct { int part; int16_t v[3]; double p[3], nsum[3]; int index; } VKey;

static int build_model(const Aya *a, const Fit *fit, const Face *fs, int nf, const int *face_pal,
                       const double (*tab)[3], PeImpBuf *out, PeSkinOut *info) {
    const PeImpMd *md = &a->md;
    int votes = 0;
    for (int i = 0; i < nf; i++) {
        long long n[3];
        for (int c = 0; c < 3; c++) n[c] = (long long)fs[i].f->n[0][c] + fs[i].f->n[1][c] + fs[i].f->n[2][c];
        votes += winding_sign_i(fs[i].f->v, n);
    }
    int flip = (votes > 0 ? 1 : -1) != aya_winding(a, tab);
    /* per Aya bone, the source vertices (part, position) in first-seen order */
    int cap = 0;
    for (int i = 0; i < nf; i++) cap += fs[i].corners;
    VKey *keys = malloc((size_t)(cap ? cap : 1) * sizeof *keys);
    int *bone_of = malloc((size_t)(cap ? cap : 1) * sizeof *bone_of), nk = 0;
    if (!keys || !bone_of) { free(keys), free(bone_of); return -1; }
    for (int i = 0; i < nf; i++) {
        const Placed *pl = &fit->part[fs[i].part];
        for (int j = 0; j < fs[i].corners; j++) {
            const int bone = pe1_fit_corner_bone(fit, pl, fs[i].f->v[j]);
            PeM3 Rt;
            pe_imp_transpose(a->rot[bone], Rt);
            int k = -1;
            for (int q = 0; q < nk; q++)
                if (bone_of[q] == bone && keys[q].part == fs[i].part && !memcmp(keys[q].v, fs[i].f->v[j], sizeof keys[q].v)) { k = q; break; }
            if (k < 0) {
                k = nk++;
                bone_of[k] = bone, keys[k].part = fs[i].part;
                memcpy(keys[k].v, fs[i].f->v[j], sizeof keys[k].v);
                V3 w, t;
                pe1_fit_vertex(fit, pl, fs[i].f->v[j], w);
                vsub(w, a->pos[bone], t);
                pe_imp_mv(Rt, t, keys[k].p);
                keys[k].nsum[0] = keys[k].nsum[1] = keys[k].nsum[2] = 0;
                if (bone != pl->bone) info->bound++;
            }
            V3 nw, nu, t;
            pe1_fit_normal(fit, pl, fs[i].f->n[j], nw);
            vunit(nw, nu);
            pe_imp_mv(Rt, nu, t);
            vadd(keys[k].nsum, t, keys[k].nsum);
        }
    }
    /* vertices bone by bone; each vertex's normal: the table entry closest to its average */
    uint8_t *vb = malloc((size_t)(nk ? nk : 1) * 8);
    uint8_t *ptab = malloc((size_t)md->parts * 12 + 1);
    int nv = 0;
    if (!vb || !ptab) { free(keys), free(bone_of), free(vb), free(ptab); return -1; }
    for (int b = 0; b < md->parts; b++) {
        int start = nv;
        for (int q = 0; q < nk; q++) {
            if (bone_of[q] != b) continue;
            V3 n;
            vunit(keys[q].nsum, n);
            int pad = 0;
            double best = 0;
            for (int i = 0; i < 240; i++) { double d = vdot(tab[i], n); if (!i || d > best) best = d, pad = i; }
            keys[q].index = nv;
            for (int c = 0; c < 3; c++) {
                double r = nearbyint(keys[q].p[c]);
                long long v = (long long)r;
                v = v < -32768 ? -32768 : v > 32767 ? 32767 : v;
                vb[8 * nv + 2 * c] = (uint8_t)v, vb[8 * nv + 2 * c + 1] = (uint8_t)((uint16_t)v >> 8);
            }
            vb[8 * nv + 6] = (uint8_t)pad, vb[8 * nv + 7] = (uint8_t)((uint16_t)pad >> 8);
            nv++;
        }
        const PeImpPtab *pt = &md->ptab[b];
        uint8_t *e = ptab + 12 * b;
        memset(e, 0, 12);
        e[0] = (uint8_t)start, e[1] = (uint8_t)(start >> 8), e[2] = (uint8_t)(nv - start), e[3] = (uint8_t)((nv - start) >> 8);
        e[4] = pt->vis;
        for (int k = 0; k < 4; k++) e[8 + k] = (uint8_t)((uint32_t)pt->tz >> 8 * k);
    }
    /* faces: quads then triangles; their palette from the texture groups */
    int nq = 0, nt = 0;
    for (int i = 0; i < nf; i++) { if (fs[i].corners == 4) nq++; else nt++; }
    uint8_t *D = malloc((size_t)(nf ? nf : 1) * 12), *UV = malloc((size_t)(nf ? nf : 1) * 16);
    size_t dn = 0, un = 0;
    int bad = !D || !UV;
    for (int pass = 0; pass < 2 && !bad; pass++) {
        for (int i = 0; i < nf && !bad; i++) {
            int quad = fs[i].corners == 4;
            if (quad != (pass == 0)) continue;
            int order[4] = {0, 1, 2, 3}, n = fs[i].corners;
            if (flip) { order[1] = 2, order[2] = 1; }
            const Placed *pl = &fit->part[fs[i].part];
            uint16_t ids[4] = {0, 0, 0, 0};
            for (int j = 0; j < n; j++) {
                const int bone = pe1_fit_corner_bone(fit, pl, fs[i].f->v[order[j]]);
                int k = -1;
                for (int q = 0; q < nk; q++)
                    if (bone_of[q] == bone && keys[q].part == fs[i].part && !memcmp(keys[q].v, fs[i].f->v[order[j]], sizeof keys[q].v)) { k = q; break; }
                if (k < 0) { bad = 1; break; }
                ids[j] = (uint16_t)keys[k].index;
            }
            D[dn++] = 0x80, D[dn++] = 0x80, D[dn++] = 0x80, D[dn++] = (uint8_t)((quad ? 0x0a : 0x0f) + (fs[i].f->page & PE_IMP_FACE_BLEND ? 1 : 0));   /* 0x0b, 0x10: blended */
            for (int j = 0; j < 4; j++) D[dn++] = (uint8_t)ids[j], D[dn++] = (uint8_t)(ids[j] >> 8);
            int gi = face_pal[i];
            unsigned clut = (unsigned)(((448 + 2 * fs[i].page + gi / 16) << 6) | (gi % 16));
            int uv[4][2];
            for (int j = 0; j < n; j++) {
                pe_skin_face_atlas_xy(&fs[i], order[j], &uv[j][0], &uv[j][1]);
                if (uv[j][0] > 255) bad = 1;                              /* struct 'B' would refuse it */
            }
            unsigned rec[12] = {(unsigned)uv[0][0], (unsigned)uv[0][1], clut, (unsigned)uv[1][0], (unsigned)uv[1][1], 31u - (unsigned)fs[i].page,
                                (unsigned)uv[2][0], (unsigned)uv[2][1], 0, 0, 0, 0};
            if (quad) rec[9] = (unsigned)uv[3][0], rec[10] = (unsigned)uv[3][1], rec[11] = 0;
            for (int q = 0; q < (quad ? 4 : 3); q++)
                UV[un++] = (uint8_t)rec[3 * q], UV[un++] = (uint8_t)rec[3 * q + 1], UV[un++] = (uint8_t)rec[3 * q + 2], UV[un++] = (uint8_t)(rec[3 * q + 2] >> 8);
        }
    }
    const uint8_t *raw = a->raw.b;
    uint32_t parts = (uint32_t)md->parts, averts = (uint32_t)md->verts, nd = (uint32_t)(md->pk[0] + md->pk[1] + md->pk[2] + md->pk[3]);
    uint32_t at = 0x1C + 12 * parts + 8 * averts + 4 * averts + 12 * nd;
    uint32_t mcb = raw[0x18] | raw[0x19] << 8, tail_n = 16 + 16 * parts + 8, cmd_n = (mcb + 3) / 4 * 4;
    if (bad || at + tail_n + cmd_n > a->raw.n) { free(keys), free(bone_of), free(vb), free(ptab), free(D), free(UV); return -1; }
    size_t total = 0x1C + 12 * parts + (size_t)nv * 8 + (size_t)nv * 4 + dn + tail_n + cmd_n + un;
    out->b = malloc(total), out->n = (uint32_t)total;
    if (!out->b) { free(keys), free(bone_of), free(vb), free(ptab), free(D), free(UV); return -1; }
    uint8_t *o = out->b;
    memcpy(o, raw, 0x1C);
    o[4] = (uint8_t)(nq + nt), o[5] = (uint8_t)((nq + nt) >> 8), o[6] = (uint8_t)nv, o[7] = (uint8_t)(nv >> 8);
    uint16_t pk[4] = {(uint16_t)nq, (uint16_t)nt, 0, 0};
    for (int k = 0; k < 4; k++) o[8 + 2 * k] = (uint8_t)pk[k], o[9 + 2 * k] = (uint8_t)(pk[k] >> 8);
    size_t p = 0x1C;
    memcpy(o + p, ptab, 12 * parts), p += 12 * parts;
    memcpy(o + p, vb, (size_t)nv * 8), p += (size_t)nv * 8;
    const uint8_t *col = raw + 0x1C + 12 * parts + 8 * averts;
    for (int i = 0; i < nv; i++) memcpy(o + p, col, 4), p += 4;
    memcpy(o + p, D, dn), p += dn;
    memcpy(o + p, raw + at, tail_n), p += tail_n;
    memcpy(o + p, raw + at + tail_n, cmd_n), p += cmd_n;
    memcpy(o + p, UV, un);
    info->vertices = nv, info->quads = nq, info->tris = nt;
    free(keys), free(bone_of), free(vb), free(ptab), free(D), free(UV);
    return 0;
}

/* ---- rows: Aya's own, copied; rooms', retargeted ---- */
typedef struct { PeImpBuf *rows; uint8_t *ids; int n; } RowList;

static void rowlist_free(RowList *l) {
    for (int i = 0; i < l->n; i++) pe_imp_buf_free(&l->rows[i]);
    free(l->rows), free(l->ids);
    memset(l, 0, sizeof *l);
}

static int aya_rows(const PeImpBuf *blob, RowList *l) {
    PeImpRec *r;
    int n = pe_imp_records(blob, 0x10, &r);
    memset(l, 0, sizeof *l);
    if (n < 0) return -1;
    l->rows = calloc((size_t)(n ? n : 1), sizeof *l->rows), l->ids = malloc((size_t)(n ? n : 1));
    if (!l->rows || !l->ids) { free(r); return -1; }
    for (int i = 0; i < n; i++) {
        uint32_t len;
        if (pe_imp_row_length(blob->b, blob->n, r[i].off, &len)) { free(r); return -1; }
        uint32_t take = r[i].off + len <= blob->n ? len : blob->n - r[i].off;
        l->rows[i].b = malloc(take ? take : 1), l->rows[i].n = take, l->ids[i] = r[i].slot;
        if (!l->rows[i].b) { free(r); return -1; }
        memcpy(l->rows[i].b, blob->b + r[i].off, take);
        l->n++;
    }
    free(r);
    return 0;
}

/* Her rows on the costume's legs (rows of another skeleton are left as they are). */
static int rows_on_limbs(const Aya *a, RowList *l) {
    for (int i = 0; a->own_limbs && i < l->n; i++) {
        PeImpBuf solved;
        if (l->rows[i].n < 12 || l->rows[i].b[1] + 1 != a->md.parts) continue;
        if (pe1_fit_limbs_row(&l->rows[i], &a->md, a->limb, &solved)) return -1;
        pe_imp_buf_free(&l->rows[i]);
        l->rows[i] = solved;
    }
    return 0;
}

static int blob_of_rows(const PeImpBlobModel *m, int nm, const RowList *l, PeImpBuf *out) {
    PeImpBlobRow *r = malloc((size_t)(l->n ? l->n : 1) * sizeof *r);
    if (!r) return -1;
    for (int i = 0; i < l->n; i++) r[i].raw = l->rows[i].b, r[i].n = l->rows[i].n, r[i].id = l->ids[i];
    int rc = pe_imp_write_blob(m, nm, r, l->n, out);
    free(r);
    return rc;
}

typedef struct { int parts; PeImpMd src; PeImpMap mp; PeImpCorr corr; int img; } Alt;

static int full_legs(const PeImpMd *src, const PeImpMd *dst, PeImpMap *mp) {
    int parent[MAXP];
    PeImpChain s[CH_COUNT], d[CH_COUNT];
    if (pe_imp_parents(src, parent) || pe_imp_chains(src, s) || pe_imp_chains(dst, d)) return -1;
    long long weight[MAXP];
    /* weight(n) = vertices of n and everything under it */
    for (int n = 0; n < MAXP; n++) weight[n] = 0;
    for (int n = 0; n < src->parts; n++) {
        for (int x = n; x >= 0 && x < MAXP; x = parent[x]) { weight[x] += src->ptab[n].vc; if (parent[x] < 0) break; }
    }
    for (int k = CH_LEGA; k <= CH_LEGB; k++) {
        int run[MAXP], nr = 0;
        run[nr++] = s[k].p[0];
        for (;;) {
            int last = run[nr - 1], best = -1;
            for (int c = 0; c < MAXP; c++)                          /* kids ascending; max: the first */
                if (parent[c] == last && (best < 0 || weight[c] > weight[best])) best = c;
            if (best < 0 || nr == MAXP) break;
            run[nr++] = best;
        }
        for (int i = 0; i < d[k].n && i < nr; i++)
            if (mp->map[d[k].p[i]] < 0) mp->map[d[k].p[i]] = run[i];
    }
    return 0;
}

static double sole(const PeImpMd *md, const int tr[3], const int (*ang)[3], int nang, const int *parts, int np, double *w, uint8_t *valid) {
    pe_imp_pose(md, tr, ang, nang, (double (*)[3])w, valid);
    double best = 0;
    int first = 1;
    for (int q = 0; q < np; q++) {
        int p = parts[q];
        for (int i = md->ptab[p].vs; i < md->ptab[p].vs + md->ptab[p].vc; i++)
            if (i < md->verts && valid[i] && (first || w[3 * i + 1] > best)) best = w[3 * i + 1], first = 0;
    }
    return best;
}

static int row_frames(const PeImpBuf *row, int *frames) {
    if (row->n < 12) return -1;
    *frames = row->b[2] > 1 ? row->b[2] : 1;
    return 0;
}

static int dress_row(const PeImpBuf *data, const PeImpMd *mesh, const PeImpMd *md_new, const PeImpFrame *idle, const Alt *alt, int nalt,
                     const double (*made)[2], PeImpBuf *out, int *done) {
    *done = 0;
    int parts = data->b[1] + 1;
    const Alt *al = NULL;
    for (int i = 0; i < nalt; i++) if (alt[i].parts == parts && (parts == 31 || parts == 23)) al = &alt[i];
    if (!al) return 0;
    const int feet[2] = {pe1_leg_bone(0, LEG_FOOT), pe1_leg_bone(1, LEG_FOOT)};
    int feet_src[2], nfs = 0, frames;
    for (int q = 0; q < 2; q++) if (al->mp.map[feet[q]] >= 0) feet_src[nfs++] = al->mp.map[feet[q]];
    uint8_t straight[MAXP];
    pe_imp_straight_parts(mesh, straight);
    if (row_frames(data, &frames)) return -1;
    double (*trs)[3] = malloc((size_t)frames * sizeof *trs), *drops = malloc((size_t)frames * sizeof *drops);
    int (*angs)[3] = malloc((size_t)frames * md_new->parts * sizeof *angs);
    int maxv = al->src.verts > md_new->verts ? al->src.verts : md_new->verts;
    double *w = malloc((size_t)(maxv + 1) * 3 * sizeof *w);
    uint8_t *valid = malloc((size_t)maxv + 1);
    int rc = -1;
    if (!trs || !drops || !angs || !w || !valid) goto out;
    for (int f = 0; f < frames; f++) {
        PeImpFrame fr;
        if (pe_imp_anim_frame(data, 0, f, &fr)) goto out;
        int skin[MAXP][3];
        memset(skin, 0, sizeof skin);
        pe_imp_retarget_world(&al->src, fr.ang, fr.n, md_new, &al->mp, idle->ang, idle->n, &al->corr, straight, skin);
        if (made) {
            /* her feet as her own would stand, her hands where the dress's are; the root's drop below
             * (her heels) then moves both, as the game's own rows differ between the bodies */
            PeM3 rot[MAXP], turn[MAXP];
            double pos[MAXP][3];
            uint8_t has[MAXP], turns[MAXP];
            pe_imp_world_rotations(md_new, (const int (*)[3])skin, md_new->parts, turn, turns);
            /* the angles as pe_imp_encode_row will round them, so the limbs make up for the body's */
            for (int p = 0; p < md_new->parts; p++) for (int k = 0; k < 3; k++) skin[p][k] = (skin[p][k] + 8) & 4080;
            pe_imp_pose_mats(&al->src, fr.tr, (const int (*)[3])fr.ang, fr.n, rot, pos, has);
            for (int l = 0; l < LIMBS; l++) {
                const int hand = l >= LIMB_ARM ? al->mp.map[pe1_limb_bone(l, LIMB_END)] : -1;
                pe1_fit_solve_limb(md_new, l, made[l], fr.tr, 16, skin, hand >= 0 && has[hand] ? pos[hand] : NULL,
                                   (const double (*)[3])turn[pe1_limb_bone(l, LIMB_END)]);
            }
        }
        double a = sole(&al->src, fr.tr, fr.ang, fr.n, feet_src, nfs, w, valid);
        double b = sole(md_new, fr.tr, (const int (*)[3])skin, md_new->parts, feet, 2, w, valid);
        double d = a - b;
        d = d < 40 ? d : 40;
        drops[f] = d > -10 ? d : -10;
        for (int c = 0; c < 3; c++) trs[f][c] = fr.tr[c];
        memcpy(angs + (size_t)f * md_new->parts, skin, (size_t)md_new->parts * sizeof *angs);
    }
    for (int i = 0; i < frames; i++) {                                 /* averaged over 5 frames */
        int lo = i - 2 > 0 ? i - 2 : 0, hi = i + 3 < frames ? i + 3 : frames;
        double s = 0;
        for (int k = lo; k < hi; k++) s = s + drops[k];
        double avg = s / (hi - lo);
        trs[i][1] = trs[i][1] + nearbyint(avg);
    }
    uint16_t hit[4];
    for (int k = 0; k < 4; k++) hit[k] = (uint16_t)(data->b[4 + 2 * k] | data->b[5 + 2 * k] << 8);
    rc = pe_imp_encode_row(frames, (const double (*)[3])trs, (const int (*)[3])angs, md_new->parts, hit, out);
    if (!rc) *done = 1;
out:
    free(trs), free(drops), free(angs), free(w), free(valid);
    return rc;
}

static int retarget_row(const PeImpBuf *data, const PeImpMd *aya, const PeImpMd *md, const PeImpMap *mp,
                        const PeImpFrame *idle, const PeImpCorr *corr, const Alt *alt, int nalt, const double (*made)[2], PeImpBuf *out) {
    int frames, parts = data->b[1] + 1;
    if (row_frames(data, &frames)) return -1;
    const PeImpMd *src = aya;
    const PeImpMap *smp = mp;
    const PeImpCorr *scorr = corr;
    if (parts != aya->parts)
        for (int i = 0; i < nalt; i++) if (alt[i].parts == parts) src = &alt[i].src, smp = &alt[i].mp, scorr = &alt[i].corr;
    uint8_t straight[MAXP];
    pe_imp_straight_parts(md, straight);
    double (*trs)[3] = malloc((size_t)frames * sizeof *trs);
    int (*angs)[3] = malloc((size_t)frames * md->parts * sizeof *angs);
    int rc = -1;
    if (!trs || !angs) goto out;
    for (int f = 0; f < frames; f++) {
        PeImpFrame fr;
        if (pe_imp_anim_frame(data, 0, f, &fr)) goto out;
        int skin[MAXP][3];
        memset(skin, 0, sizeof skin);
        pe_imp_retarget_world(src, fr.ang, fr.n, md, smp, idle->ang, idle->n, scorr, straight, skin);
        if (made) pe1_fit_solve_limbs(md, made, fr.tr, 16, skin);
        memcpy(angs + (size_t)f * md->parts, skin, (size_t)md->parts * sizeof *angs);
        for (int c = 0; c < 3; c++) trs[f][c] = fr.tr[c] * 1.0;
    }
    uint16_t hit[4];
    for (int k = 0; k < 4; k++) hit[k] = (uint16_t)(data->b[4 + 2 * k] | data->b[5 + 2 * k] << 8);
    rc = pe_imp_encode_row(frames, (const double (*)[3])trs, (const int (*)[3])angs, md->parts, hit, out);
out:
    free(trs), free(angs);
    return rc;
}

/* The rows of her other skeletons are mapped onto hers by their meshes: Aya's own for hers, since a
 * costume's has her bones but not her vertices, and a thin or bulky arm could pass for another joint
 * (the hands came out twisted on about half the RE2 and FF8 models). */
static int write_rooms(PeImpPe *pe, const Aya *a, const PeImpMd *md_new, PeImpBuf *out, int *count, const PeImpProgress *prog) {
    const PeImpMd *mesh = &a->md;
    Alt alt[2];
    int nalt = 0, rc = -1;
    memset(alt, 0, sizeof alt);
    for (int area = 10; area <= 11; area++) {                          /* alt_sources: images 18, 19 */
        PeImpBuf b;
        uint32_t off, tr;
        int row_of[256];
        Alt *al = &alt[nalt];
        if (pe_imp_pe_image(pe, area + 8, &b)) return -1;
        if (first_model(&b, &off, &tr) || pe_imp_md_decode(&b, off, &al->src) || rows_of(&b, row_of)) { pe_imp_buf_free(&b); goto out; }
        PeImpFrame sidle;
        memset(&sidle, 0, sizeof sidle);
        if (row_of[IDLE_ROW] >= 0) { if (pe_imp_anim_frame(&b, (uint32_t)row_of[IDLE_ROW], 0, &sidle)) { pe_imp_buf_free(&b); goto out; } }
        else sidle.n = al->src.parts;
        pe_imp_semantic_mapping(&al->src, mesh, &al->mp);
        pe_imp_shoulder_deltas(&al->src, mesh, &al->mp, sidle.ang, sidle.n, a->idle.ang, a->idle.n, &al->corr);
        al->parts = al->src.parts, al->img = area + 8;
        nalt++;
        pe_imp_buf_free(&b);
    }
    for (int i = 0; i < nalt; i++) if (full_legs(&alt[i].src, mesh, &alt[i].mp)) goto out;
    static const struct { int parts, img; } dress[2] = {{31, 18}, {23, 19}};
    for (int q = 0; q < 2; q++) {                                      /* dress_feet */
        Alt *al = NULL;
        for (int i = 0; i < nalt; i++) if (alt[i].parts == dress[q].parts) al = &alt[i];
        if (!al) continue;
        PeImpBuf b;
        int row_of[256];
        PeImpFrame f;
        if (pe_imp_pe_image(pe, dress[q].img, &b)) goto out;
        if (rows_of(&b, row_of) || row_of[IDLE_ROW] < 0 || pe_imp_anim_frame(&b, (uint32_t)row_of[IDLE_ROW], 0, &f)) { pe_imp_buf_free(&b); goto out; }
        pe_imp_buf_free(&b);
        PeM3 sw[MAXP], tw[MAXP], t;
        uint8_t sh[MAXP], th[MAXP];
        pe_imp_world_rotations(&al->src, f.ang, f.n, sw, sh);
        pe_imp_world_rotations(md_new, a->idle.ang, a->idle.n, tw, th);
        for (int k = 0; k < 2; k++) {
            int p = pe1_leg_bone(k, LEG_FOOT), s = al->mp.map[p];
            if (s < 0) continue;
            pe_imp_transpose(sw[s], t);
            pe_imp_mm(t, tw[p], al->corr.m[p]);
            al->corr.has[p] = 1;
        }
    }
    /* the rows: rooms' (not already for this skeleton, unless its limbs are the costume's: those are
     * solved onto them), then the dress bundles' own */
    PeImpRoomRow *rr = NULL;
    int nrr = 0;
    if (pe_imp_room_player_rows(pe, &rr, &nrr, prog)) goto out;
    typedef struct { uint32_t fp; const PeImpBuf *d; } Item;
    Item *items = malloc((size_t)(nrr + 512) * sizeof *items);
    RowList dl[2];
    memset(dl, 0, sizeof dl);
    int ni = 0;
    if (!items) { pe_imp_room_rows_free(rr, nrr); goto out; }
    for (int i = 0; i < nrr; i++) if (a->own_limbs || rr[i].data.b[1] + 1 != md_new->parts) items[ni].fp = rr[i].fp, items[ni].d = &rr[i].data, ni++;
    for (int q = 0; q < 2; q++) {
        PeImpBuf b;
        if (pe_imp_pe_image(pe, 18 + q, &b) || aya_rows(&b, &dl[q])) { pe_imp_buf_free(&b); goto rows_out; }
        pe_imp_buf_free(&b);
        for (int i = 0; i < dl[q].n; i++) {
            const PeImpBuf *d = &dl[q].rows[i];
            if (d->n < ROW_LEAST || d->b[1] + 1 == md_new->parts) continue;
            uint32_t len, fp;
            if (pe_imp_row_length(d->b, d->n, 0, &len)) goto rows_out;
            fp = pe_imp_fingerprint(d->b, len < d->n ? len : d->n);
            int dup = 0;
            for (int k = 0; k < ni; k++) if (items[k].fp == fp) { dup = 1; break; }
            if (!dup && ni < nrr + 512) items[ni].fp = fp, items[ni].d = d, ni++;
        }
    }
    for (int i = 1; i < ni; i++)                                       /* sorted by fingerprint */
        for (int j = i; j > 0 && items[j - 1].fp > items[j].fp; j--) { Item t = items[j]; items[j] = items[j - 1], items[j - 1] = t; }
    PeImpMap mp;
    PeImpCorr corr;
    pe_imp_semantic_mapping(&a->md, md_new, &mp);
    pe_imp_shoulder_deltas(&a->md, md_new, &mp, a->idle.ang, a->idle.n, a->idle.ang, a->idle.n, &corr);
    {
        uint32_t head = 8 + 12u * (uint32_t)ni;
        size_t cap = 1 << 20, bn = 0;
        uint8_t *body = malloc(cap), *table = malloc((size_t)ni * 12 + 1);
        int ok = body && table;
        for (int i = 0; i < ni && ok; i++) {
            PeImpBuf row;
            int done;
            const double (*made)[2] = a->own ? a->limb : NULL;
            if (a->own_limbs && items[i].d->b[1] + 1 == md_new->parts) {
                if (pe1_fit_limbs_row(items[i].d, md_new, made, &row)) { ok = 0; break; }
            } else {
                if (dress_row(items[i].d, mesh, md_new, &a->idle, alt, nalt, made, &row, &done)) { ok = 0; break; }
                if (!done && retarget_row(items[i].d, &a->md, md_new, &mp, &a->idle, &corr, alt, nalt, made, &row)) { ok = 0; break; }
            }
            uint32_t vals[3] = {items[i].fp, head + (uint32_t)bn, row.n};
            for (int k = 0; k < 3; k++) for (int q = 0; q < 4; q++) table[12 * i + 4 * k + q] = (uint8_t)(vals[k] >> 8 * q);
            while (bn + row.n + 4 > cap) { cap *= 2; uint8_t *g = realloc(body, cap); if (!g) { ok = 0; break; } body = g; }
            if (ok) { memcpy(body + bn, row.b, row.n); bn += row.n; while (bn % 4) body[bn++] = 0; }
            pe_imp_buf_free(&row);
        }
        if (ok) {
            out->n = (uint32_t)(head + bn);
            out->b = malloc(out->n);
            if (out->b) {
                memcpy(out->b, "PERR", 4);
                for (int q = 0; q < 4; q++) out->b[4 + q] = (uint8_t)((uint32_t)ni >> 8 * q);
                memcpy(out->b + 8, table, (size_t)ni * 12);
                memcpy(out->b + head, body, bn);
                *count = ni;
                rc = 0;
            }
        }
        free(body), free(table);
    }
rows_out:
    rowlist_free(&dl[0]), rowlist_free(&dl[1]);
    free(items);
    pe_imp_room_rows_free(rr, nrr);
out:
    for (int i = 0; i < 2; i++) pe_imp_md_free(&alt[i].src);
    return rc;
}

/* ---- the whole build ---- */
void pe_skin_files_free(PeSkinOut *f) {
    pe_imp_buf_free(&f->model), pe_imp_buf_free(&f->texture), pe_imp_buf_free(&f->rooms), pe_imp_buf_free(&f->meta);
    for (int d = 0; d < 8; d++) pe_imp_buf_free(&f->day[d]);
}

int pe_skin_build(PeImpPe *pe, const PeImpModel *src, const PeImpRig *guest_rig, const int16_t (*normals)[4],
                  const PeImpProgress *prog, PeSkinOut *out, char *why, size_t n) {
    return pe_skin_build_with(pe, src, guest_rig, normals, NULL, prog, out, why, n);
}

int pe_skin_build_with(PeImpPe *pe, const PeImpModel *src, const PeImpRig *guest_rig, const int16_t (*normals)[4],
                       const PeSkinFitOptions *opt, const PeImpProgress *prog, PeSkinOut *out, char *why, size_t n) {
    memset(out, 0, sizeof *out);
    out->narrowest = 1;
    PeImpRig resolved;
    if (pe_imp_rig_resolve(guest_rig, &g_pe1_skeleton, &resolved)) {
        if (why && n) snprintf(why, n, "the rig %s doesn't fit Aya's skeleton", guest_rig && guest_rig->name ? guest_rig->name : "?");
        return -1;
    }
    const PeImpRig *rig = &resolved;
    Aya a;
    Fit fit;
    Face *fs = NULL;
    int nf = 0, *face_pal = NULL, pages = 1, start[PE_SKIN_ATLAS_PAGES + 1], rc = -1;
    double (*tab)[3] = malloc(240 * sizeof *tab);
    uint16_t *words = NULL, *pal = NULL;
    PeImpBuf raw = {0};
    RowList rows = {0};
    memset(&fit, 0, sizeof fit);
#define FAIL(msg) do { if (why && n) snprintf(why, n, "%s", msg); goto out; } while (0)
    if (load_aya(pe, &a)) { aya_free(&a); FAIL("Aya's bundle could not be read from the Parasite Eve disc"); }
    if (!tab) FAIL("out of memory");
    if ((int)src->parts < rig->parts || (int)src->bones <= rig->ref_thigh_r) FAIL("the model doesn't match its rig profile");
    for (int i = 0; i < 240; i++) { V3 v = {normals[i][0], normals[i][1], normals[i][2]}; vunit(v, tab[i]); }
    PE_IMP_PROGRESS(prog, "fitting the model", 1, 4);
    if (pe1_fit_frames(src, &a, rig, &fit)) FAIL("the model's foot doesn't show which way it faces, and its rig doesn't say");
    char lengths[256] = "";
    if (opt && opt->proportions) {                                    /* the costume's lengths, then the frame again on them */
        a.own = 1;
        pe1_fit_own_lengths(src, &a, rig, &fit, opt, lengths, sizeof lengths);
        if (pe1_fit_frames(src, &a, rig, &fit)) FAIL("the model's foot doesn't show which way it faces, and its rig doesn't say");
    }
    if (pe1_fit_place(src, &a, rig, &fit, out->log, sizeof out->log)) FAIL("fitting failed");
    if (opt && opt->width && (out->narrowest = pe1_fit_width(src, &a, &fit, opt->clearance > 0 ? opt->clearance : PE_SKIN_WIDTH_LOOSE)) < 0)
        FAIL("out of memory");
    if (opt && opt->bind) {
        if (pe1_fit_bind_joints(&a, &fit)) FAIL("Aya's bone tree could not be read");
        fit.bind = 1;
    }
    out->stretch = fit.stretch;
    if (opt && opt->width) out->log[0] = 0;                           /* the legs' slimming: replaced by pe1_fit_width */
    if (lengths[0]) {
        const size_t u = strlen(out->log);
        snprintf(out->log + u, sizeof out->log - u, "%s%s", u ? "; " : "", lengths);
    }
    PE_IMP_PROGRESS(prog, "packing the texture", 2, 4);
    if (collect_faces(src, &fit, &fs, &nf)) FAIL("out of memory");
    if (pe_skin_atlas_fit(src, fs, nf, PE_SKIN_PAGES_MAX, &pages, why, n)) goto out;             /* its reason is in `why` */
    face_pal = malloc((size_t)(nf ? nf : 1) * sizeof *face_pal);
    words = calloc((size_t)pages * PAGE_WORDS, sizeof *words), pal = calloc((size_t)pages * PE_SKIN_PAGE_COLOURS, sizeof *pal);
    if (!face_pal || !words || !pal || sort_pages(fs, nf, pages, start)) FAIL("out of memory");
    for (int g = 0; g < pages; g++) {                                 /* each page has its own 32 palettes */
        int groups = 0;
        if (pe_skin_build_atlas_4bpp(src, fs + start[g], start[g + 1] - start[g], words + (size_t)g * PAGE_WORDS,
                                     pal + (size_t)g * PE_SKIN_PAGE_COLOURS, face_pal + start[g], &groups)) FAIL("the texture could not be packed");
        out->groups += groups;
    }
    out->pages = pages;
    PE_IMP_PROGRESS(prog, "writing the model", 3, 4);
    if (build_model(&a, &fit, fs, nf, face_pal, (const double (*)[3])tab, &raw, out)) FAIL("the model could not be written");
    {                                                                 /* the loader refuses it later, without saying so */
        const u32 need = Entity_ModelAllocationSize((const RenderObjectHeader *)raw.b, 1);
        if (need > ENTITY_ALLOCATION_LARGEST) {
            if (why && n) snprintf(why, n, "%d faces: the game has room for about %d, so the model needs fewer", nf, (int)((long long)nf * ENTITY_ALLOCATION_LARGEST / need));
            goto out;
        }
    }
    if (fit.bind) {
        const size_t u = strlen(out->log);
        snprintf(out->log + u, sizeof out->log - u, "%s%d vertices bound across joints", u ? "; " : "", out->bound);
    }
    if (fit.width) {
        const size_t u = strlen(out->log);
        snprintf(out->log + u, sizeof out->log - u, "%snarrowed to at most %.2f of its width", u ? "; " : "", out->narrowest);
    }
    if (aya_rows(&a.blob, &rows) || rows_on_limbs(&a, &rows)) FAIL("Aya's rows could not be read");
    PeImpBlobModel bm = {raw.b, raw.n, 0, a.trailing};
    if (blob_of_rows(&bm, 1, &rows, &out->model)) FAIL("out of memory");
    for (int d = 0; d < 8; d++) {
        PeImpBuf b;
        RowList dr;
        if (pe_imp_pe_image(pe, 0x16 + 8 + d + 1, &b)) FAIL("a day's rows could not be read");
        int bad = aya_rows(&b, &dr) || rows_on_limbs(&a, &dr) || blob_of_rows(NULL, 0, &dr, &out->day[d]);
        pe_imp_buf_free(&b), rowlist_free(&dr);
        if (bad) FAIL("a day's rows could not be read");
    }
    if (write_texture(pe, words, pal, &out->texture) || append_pages(&out->texture, words, pal, pages)) FAIL("Aya's texture could not be rewritten");
    out->meta.b = malloc(8), out->meta.n = 8;
    if (!out->meta.b) FAIL("out of memory");
    memcpy(out->meta.b, "PEMT\x12\0\0\0", 8);
    {
        PeImpMd md_new;
        uint32_t off, tr;
        if (first_model(&out->model, &off, &tr) || pe_imp_md_decode(&out->model, off, &md_new)) FAIL("the new model could not be read back");
        int bad = write_rooms(pe, &a, &md_new, &out->rooms, &out->room_rows, prog);
        pe_imp_md_free(&md_new);
        if (bad) FAIL("the room animations could not be retargeted");
    }
    {
        Pe1AnimCheck ac;
        if (pe1_anim_check(pe, out, NULL, NULL, &ac, why, n)) goto out;
        if (ac.faults) FAIL(ac.why);
        for (int k = 0; k < PE1_ANIM_KINDS; k++) out->anims += ac.rows[k];
        out->anim_hand = ac.hand.hand;
    }
    rc = 0;
out:
#undef FAIL
    if (rc) pe_skin_files_free(out);
    aya_free(&a);
    free(fs), free(face_pal), free(tab), free(words), free(pal), free(fit.worn);
    pe_imp_buf_free(&raw);
    rowlist_free(&rows);
    return rc;
}

#include "../../pe_skin_write_files.h"

int pe_skin_write(const PeSkinOut *f, const char *folder, char *why, size_t n) {
    return pe_skin_write_files(f, folder, why, n);
}

static int pe1_pack_and_write_with(const void *build_ctx, const void *model, const void *rig, unsigned flags,
                                   const char *folder, char *log, size_t logn, char *why, size_t n) {
    const PeImpBuild *ctx = (const PeImpBuild *)build_ctx;
    const PeImpPe1Build *pe1 = ctx->host;               /* Aya's data: the PE1 import host's */
    if (!pe1 || !pe1->pe) { snprintf(why, n, "the game gave no Parasite Eve data to build with"); return -1; }
    PeSkinOut f;
    PeSkinFitOptions opt = {.proportions = !!(flags & PE_WARDROBE_PACK_OWN_PROPORTIONS),
                            .bind = !!(flags & PE_WARDROBE_PACK_BIND_JOINTS)};
    if (flags & PE_WARDROBE_PACK_FIT_WIDTH) {                  /* how wide: loose, or PE_COSTUME_WIDTH */
        const char *setting = getenv(PE_SKIN_WIDTH_ENV);
        if (pe_skin_width_setting(setting, &opt.width, &opt.clearance)) {
            snprintf(why, n, "%s=%s: use tight, loose, off or a percentage", PE_SKIN_WIDTH_ENV, setting);
            return -1;
        }
    }
    int rc = pe_skin_build_with(pe1->pe, (const PeImpModel *)model, (const PeImpRig *)rig, pe1->normals,
                                flags ? &opt : NULL, ctx->progress, &f, why, n);
    if (rc) return -1;
    if (log && logn) {
        int u = snprintf(log, logn, "%d vertices, %d texture groups, %d room animations; limbs stretched at most %.2fx",
                         f.vertices, f.groups, f.room_rows, exp(f.stretch));
        if (f.pages > 1 && u > 0 && (size_t)u < logn) u += snprintf(log + u, logn - (size_t)u, "; texture on %d pages", f.pages);
        if (f.bound && u > 0 && (size_t)u < logn) u += snprintf(log + u, logn - (size_t)u, "; %d vertices bound across joints", f.bound);
        if (opt.width && u > 0 && (size_t)u < logn)
            u += snprintf(log + u, logn - (size_t)u, "; parts at most %.0f%% wider than Aya's, narrowed to at least %.2f of their width",
                          100 * (opt.clearance - 1), f.narrowest);
        if (f.anims && u > 0 && (size_t)u < logn)
            snprintf(log + u, logn - (size_t)u, "; %d animations checked, hands within %.1f%% of her height of Aya's", f.anims, 100 * f.anim_hand);
    }
    rc = pe_skin_write(&f, folder, why, n);
    pe_skin_files_free(&f);
    return rc;
}

static int pe1_pack_and_write(const void *build_ctx, const void *model, const void *rig,
                              const char *folder, char *log, size_t logn, char *why, size_t n) {
    return pe1_pack_and_write_with(build_ctx, model, rig, 0, folder, log, logn, why, n);
}

void pe1_skin_packer_register(void) {
    static const PeWardrobeSkinPacker k_pe1_packer = { "pe1", 1, pe1_pack_and_write, pe1_pack_and_write_with };
    pe_wardrobe_packer_register(&k_pe1_packer);
}
