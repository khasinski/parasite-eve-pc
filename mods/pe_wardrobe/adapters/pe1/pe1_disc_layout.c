/* PE1 room model layout and texture moves for the on-demand costume builder (see the header).
 * Ported from the bridge's tools/pe_assets (build_skin.py model_extent / repack_texture,
 * render_models.py relocate / upload_tims; psxrecomp-decomp-bridge, MIT). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pe1_disc_layout.h"

#define SAY(...) do { if (why && why_size) snprintf(why, why_size, __VA_ARGS__); } while (0)

static uint16_t rd16(const uint8_t *p) { return (uint16_t)(p[0] | (p[1] << 8)); }
static uint32_t rd32(const uint8_t *p) { return (uint32_t)rd16(p) | (uint32_t)rd16(p + 2) << 16; }
static void wr16(uint8_t *p, uint16_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }

/* Is [at, at + len) inside n bytes? If not, *need says how many bytes would do. */
static int have(uint32_t n, uint64_t at, uint64_t len, uint32_t *need) {
    const uint64_t want = at + len;
    if (want <= n) return 1;
    if (need) *need = want > 0xFFFFFFFFu ? 0xFFFFFFFFu : (uint32_t)want;
    return 0;
}

int pe1_layout_find_model(const PeImpBuf *room, unsigned slot, Pe1NpcModel *out, uint32_t *need,
                          char *why, size_t why_size) {
    uint32_t dir, desc, at, count, i, end = 0, uv = 0;
    const uint8_t *b = room ? room->b : NULL;
    const uint32_t n = b ? room->n : 0;
    uint64_t textured;
    int found = 0;
    memset(out, 0, sizeof *out);
    if (need) *need = 0;

    /* The directory pointer, then its model-table descriptor (field 0x0C). */
    if (!have(n, 4, 4, need)) return -1;
    dir = rd32(b + 4);
    if (!have(n, (uint64_t)dir + 0x0C, 4, need)) return -1;
    desc = rd32(b + dir + 0x0C);
    at = desc & 0x3FFFFFu;
    count = desc >> 22;
    if (!have(n, at, 12ull * count, need)) return -1;

    for (i = 0; i < count; ++i) {             /* as build(): the last record for the slot wins */
        const uint32_t w = rd32(b + at + 12u * i + 4u);
        if ((w >> 24) != slot) continue;
        out->off = w & 0xFFFFFFu;
        out->trailing = rd32(b + at + 12u * i + 8u);
        found = 1;
    }
    if (!found) { SAY("character %u is not in this room", slot); return 0; }

    /* The model's header, then its full extent (pe_imp_md_extent counts from the model). */
    if (!have(n, out->off, 0x1C, need)) return -1;
    if (pe_imp_md_extent(room, out->off, &end, &uv) < 0) { SAY("the character model can't be measured"); return 0; }
    textured = 16ull * rd16(b + out->off + 8) + 12ull * rd16(b + out->off + 10);
    if (uv < 0x1Cu || end < uv || (uint64_t)uv + textured != end) {
        SAY("the character model has an impossible layout");
        return 0;
    }
    if (!have(n, out->off, end, need)) return -1;
    out->end = end;
    out->uv = uv;
    return 1;
}

/* Python's >> on a negative int floors. */
static long long shr_floor(long long v, int s) { return v >= 0 ? v >> s : -((-v + (1ll << s) - 1) >> s); }

void pe1_layout_relocate(uint8_t *raw, const Pe1NpcModel *m, const PeImpMd *md) {
    static const int vq[4] = {1, 5, 9, 13}, vt[3] = {1, 5, 9};   /* v bytes of a quad's / tri's UVs */
    const uint32_t t = m->trailing;
    const int x = (int)((t >> 6) & 0x3C0u), y = (int)((t >> 9) & 0x180u), row = (int)(((t >> 18) & 0xFFu) + 0x1C0u);
    const int half = y == 128, total = md->pk[0] + md->pk[1];
    long long page, po;
    int pal, i;
    uint64_t pos = m->uv;
    if (!((t >> 8) & 0xFu)) return;                           /* build(): relocate only when asked */
    if (x == 960 && total > 0 && rd16(raw + m->uv + 6) == 31) return;   /* already placed (the player) */
    page = (long long)(((x >> 6) - 8) * 2) + (y >> 7) + ((y >> 8) * 30);
    po = x != 960 ? shr_floor(page, 1) : (long long)(((uint64_t)page << 16) & 0xFFFFFFFFull) >> 17;
    pal = row * 64 - 0x7080;
    for (i = 0; i < total; ++i) {
        const int quad = i < md->pk[0];
        uint8_t *r = raw + pos;
        uint16_t tpage = rd16(r + 6);
        if (half) {
            const long long add = r[1] < 128 ? po : po + 1;
            for (int k = 0; k < (quad ? 4 : 3); ++k) r[quad ? vq[k] : vt[k]] = (uint8_t)(r[quad ? vq[k] : vt[k]] + 128);
            tpage = (uint16_t)(tpage + add);
        } else {
            tpage = (uint16_t)(tpage + po);
        }
        wr16(r + 6, tpage);
        wr16(r + 2, (uint16_t)(rd16(r + 2) + pal));
        pos += quad ? 16u : 12u;
    }
}

int pe1_layout_scan_texture(const uint8_t *raw, const Pe1NpcModel *m, const PeImpMd *md, Pe1TexScan *out,
                            char *why, size_t why_size) {
    const int total = md->pk[0] + md->pk[1];
    uint8_t seen[65536 / 8];          /* the palettes used, as a set */
    int nseen = 0, i;
    uint64_t pos = m->uv;
    memset(out, 0, sizeof *out);
    memset(seen, 0, sizeof seen);
    out->page = -1;
    if ((uint64_t)m->uv + 16ull * (uint64_t)md->pk[0] + 12ull * (uint64_t)md->pk[1] > m->end) {
        SAY("the character's texture records run past its model");
        return 0;
    }
    /* repack_texture's order: one page, then 4-bit, then at most 32 palettes */
    for (i = 0; i < total; ++i) {
        const uint16_t clut = rd16(raw + pos + 2);
        const int p = rd16(raw + pos + 6) & 0x1FF;
        if (out->page < 0) out->page = p;
        else if (out->page != p) { SAY("the character's texture spans several pages"); return 0; }
        if (!(seen[clut >> 3] & (1u << (clut & 7)))) seen[clut >> 3] |= (uint8_t)(1u << (clut & 7)), nseen++;
        pos += i < md->pk[0] ? 16u : 12u;
    }
    if (out->page < 0) { SAY("the character model has no textured faces"); return 0; }
    if ((out->page >> 7) & 3) { SAY("the character's texture is not 4-bit"); return 0; }
    if (nseen > 32) { SAY("the character's texture uses over 32 palettes"); return 0; }
    for (i = 0; i < 65536; ++i)                                /* sorted(set(...)) */
        if (seen[i >> 3] & (1u << (i & 7))) out->cluts[out->ncluts++] = (uint16_t)i;
    return 1;
}

void pe1_layout_retarget_uvs(uint8_t *raw, const Pe1NpcModel *m, const PeImpMd *md, const Pe1TexScan *scan) {
    const int total = md->pk[0] + md->pk[1];
    uint64_t pos = m->uv;
    int i, j;
    for (i = 0; i < total; ++i) {
        uint16_t clut = rd16(raw + pos + 2);
        const uint16_t tpage = rd16(raw + pos + 6);
        for (j = 0; j < scan->ncluts; ++j) {
            if (scan->cluts[j] == clut) { clut = (uint16_t)(((448 + j / 16) << 6) | (j % 16)); break; }
        }
        wr16(raw + pos + 2, clut);
        wr16(raw + pos + 6, (uint16_t)((tpage & ~0x1FFu) | 31u));
        pos += i < md->pk[0] ? 16u : 12u;
    }
}

void pe1_layout_copy_texture(const uint16_t *vram, const Pe1TexScan *scan, uint16_t image[64 * 255], uint16_t pal[512]) {
    const unsigned px = (unsigned)(scan->page & 15) * 64u, py = (unsigned)((scan->page >> 4) & 1) * 256u;
    unsigned x, y;
    int i;
    for (y = 0; y < 255u; ++y)
        for (x = 0; x < 64u; ++x) image[y * 64u + x] = vram[(py + y) * 1024u + px + x];
    memset(pal, 0, 512 * sizeof *pal);
    for (i = 0; i < scan->ncluts; ++i) {
        const unsigned cx = (scan->cluts[i] & 63u) * 16u, cy = (scan->cluts[i] >> 6) & 511u;
        for (unsigned k = 0; k < 16u; ++k) pal[(i / 16) * 256 + (i % 16) * 16 + (int)k] = vram[cy * 1024u + cx + k];
    }
}

/* upload_tims' put(): pixel by pixel, inside the blob and inside VRAM only. */
static void put_rect(uint16_t *vram, const PeImpBuf *blob, uint64_t off, uint32_t rc, unsigned h) {
    const unsigned x = (rc >> 10) & 0x7FFu, y = rc >> 21, w = rc & 0x3FFu;
    for (unsigned yy = 0; yy < h; ++yy) {
        if (y + yy >= 512u) break;
        for (unsigned xx = 0; xx < w; ++xx) {
            const uint64_t p = off + 2ull * ((uint64_t)yy * w + xx);
            if (p + 2 <= blob->n && x + xx < 1024u) vram[(y + yy) * 1024u + x + xx] = rd16(blob->b + p);
        }
    }
}

void pe1_layout_upload_tims(uint16_t *vram, const PeImpBuf *blob) {
    uint32_t d, desc, at, i;
    if (!blob || !blob->b || blob->n < 8) return;
    d = rd32(blob->b + 4);
    if ((uint64_t)d + 0x28 + 4 > blob->n) return;
    desc = rd32(blob->b + d + 0x28);
    at = desc & 0x3FFFFFu;
    for (i = 0; i < desc >> 22; ++i) {
        const uint64_t r = (uint64_t)at + 20ull * i;
        uint32_t src, rect, sec, rect2;
        if (r + 20 > blob->n) return;                 /* word() raises: the upload stops here */
        src = rd32(blob->b + r + 4), rect = rd32(blob->b + r + 8), sec = rd32(blob->b + r + 12), rect2 = rd32(blob->b + r + 16);
        put_rect(vram, blob, src & 0xFFFFFFu, rect, (src >> 24) ? (src >> 24) : 256u);
        if (sec & 0xFFFFFFu) put_rect(vram, blob, (uint64_t)(src & 0xFFFFFFu) + (sec & 0xFFFFFFu), rect2, sec >> 24);
    }
}
