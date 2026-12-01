/*
 * On-demand PE1 NPC skin builder (C port of build_skin.py reusing mods/host/import/pe_imp_pe.h
 * and pe_skin_write). Extracts and retargets a PE1 room character onto Aya's skeleton directly
 * from the player's mounted PE1 disc (g_CdImageVolumes[0..1], CUE/BIN or CHD).
 */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pe_pe1_skin_builder.h"
#include "pe_imp_pe.h"
#include "pe_mod_host.h"
#include "pe_skin_build.h"
#include "pe_skin_collision.h"
#include "pe_wardrobe.h"
#include "pe1/cdrom.h"
#include "pe1/field_bg_load.h"
#include "pe1/scene_room.h"

#define PE1_SECTOR      2048u
#define PE1_BLOB_MAX    (64u << 20)
#define PE1_AYA_AREA    12
#define PE1_AYA_BUNDLE  (PE1_AYA_AREA + 8) /* PE.IMG entry 20: Aya jacket */
#define PE1_AYA_TEX     (PE1_AYA_AREA + 3) /* PE.IMG entry 15: Aya textures */
#define PE1_IDLE_ROW    0x15u
#define PE1_VRAM_WORDS  (1024u * 512u)

/* All 37 single-page PE1 NPC skins from gen_collection_data.py (eve uses 2 texture pages). */
static const PePe1SkinSource s_pe1_skins[] = {
    { "melissa",       4,   3, 1, 0.2f },
    { "daniel",        25,  3, 1, 0.0f },
    { "maeda",         25,  4, 1, 0.0f },
    { "maya",          11,  2, 1, 0.0f },
    { "baker",         41,  3, 1, 0.0f },
    { "daniel_gun",    94,  4, 1, 0.0f },
    { "maeda_pack",    90,  2, 1, 0.0f },
    { "date",          2,   2, 1, 0.0f },
    { "wayne",         48,  2, 1, 0.0f },
    { "cathy",         43,  4, 1, 0.0f },
    { "torres",        52,  3, 1, 0.0f },
    { "eddie",         1,   3, 1, 0.0f },
    { "warner",        41,  4, 1, 0.0f },
    { "nix",           41,  5, 1, 0.0f },
    { "opera_actress", 49,  2, 1, 0.2f },
    { "opera_doublet", 49,  3, 1, 0.0f },
    { "opera_king",    49,  4, 1, 0.0f },
    { "opera_knight",  49,  5, 1, 0.0f },
    { "harlequin",     17,  1, 1, 0.0f },
    { "usher",         2,   3, 1, 0.0f },
    { "crew",          275, 3, 1, 0.0f },
    { "scientist",     117, 2, 1, 0.0f },
    { "klamp",         146, 3, 1, 0.0f },
    { "ben",           6,   2, 1, 0.0f },
    { "nurse",         147, 2, 1, 0.0f },
    { "guard",         191, 3, 1, 0.0f },
    { "soldier",       259, 4, 1, 0.0f },
    { "cameraman",     359, 4, 1, 0.0f },
    { "admiral",       271, 2, 2, 0.0f },
    { "captain",       271, 4, 2, 0.0f },
    { "policewoman",   108, 2, 1, 0.0f },
    { "police_light",  1,   2, 1, 0.0f },
    { "police_cap",    1,   4, 1, 0.0f },
    { "klamp_coat",    196, 2, 1, 0.0f },
    { "nix_gun",       116, 3, 1, 0.0f },
    { "eddie_gun",     102, 2, 1, 0.0f },
    { "charred",       3,   3, 1, 0.0f },
};

int pe_pe1_skin_count(void) {
    return (int)(sizeof s_pe1_skins / sizeof s_pe1_skins[0]);
}

const PePe1SkinSource *pe_pe1_skin_at(int index) {
    if (index < 0 || index >= pe_pe1_skin_count()) return NULL;
    return &s_pe1_skins[index];
}

const PePe1SkinSource *pe_pe1_skin_find(const char *folder) {
    int i;
    if (!folder || !*folder) return NULL;
    for (i = 0; i < pe_pe1_skin_count(); ++i) {
        if (strcmp(s_pe1_skins[i].folder, folder) == 0) return &s_pe1_skins[i];
    }
    return NULL;
}

/* ---- Little-endian helpers ---- */
static uint16_t rd16(const uint8_t *p) { return (uint16_t)(p[0] | (p[1] << 8)); }
static uint32_t rd32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}
static void wr16(uint8_t *p, uint16_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
static void wr32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24);
}

/* ---- Mounted PE1 disc readers (zero startup I/O) ---- */
static int pe1_archive(int disc, PeDisc **d, PeDiscFile *file) {
    *d = (disc >= 1 && disc <= 2) ? g_CdImageVolumes[disc - 1] : NULL;
    return (*d && pe_disc_find(*d, "\\PE.IMG;1", file) && !file->directory) ? 0 : -1;
}

static int pe1_read_run(int disc, uint64_t start, uint64_t sectors, PeImpBuf *out) {
    PeDisc *d;
    PeDiscFile f;
    uint64_t off, bytes;
    out->b = NULL; out->n = 0;
    if (pe1_archive(disc, &d, &f) || sectors * PE1_SECTOR > PE1_BLOB_MAX) return -1;
    off = start * PE1_SECTOR;
    bytes = sectors * PE1_SECTOR;
    if (off > f.size || bytes > f.size - off) return -1;
    if (!(out->b = malloc(bytes ? (size_t)bytes : 1u))) return -1;
    if (bytes && !pe_disc_read(d, &f, off, out->b, (size_t)bytes)) {
        pe_imp_buf_free(out);
        return -1;
    }
    out->n = (uint32_t)bytes;
    return 0;
}

static int pe1_read_image(int idx, PeImpBuf *out) {
    if (idx < 0 || g_PeImageSectorTable[idx + 1] < g_PeImageSectorTable[idx]) {
        out->b = NULL; out->n = 0;
        return -1;
    }
    return pe1_read_run(1, g_PeImageSectorTable[idx],
                        (uint64_t)g_PeImageSectorTable[idx + 1] - g_PeImageSectorTable[idx], out);
}

/* ---- TIM upload into 1024x512 16-bit VRAM ---- */
static void upload_tim_rect(uint16_t *vram, const uint8_t *b, uint32_t size,
                            uint32_t off, uint32_t rect, uint32_t src_word) {
    unsigned x = (rect >> 10) & 0x7FFu;
    unsigned y = rect >> 21;
    unsigned w = rect & 0x3FFu;
    unsigned h = src_word >> 24;
    unsigned row, col;
    if (h == 0) h = 256u;
    if (!w || off >= size || (uint64_t)w * h * 2u > size - off) return;
    for (row = 0; row < h; ++row) {
        unsigned vy = (y + row) & 511u;
        for (col = 0; col < w; ++col) {
            unsigned vx = (x + col) & 1023u;
            vram[vy * 1024u + vx] = rd16(b + off + 2u * (row * w + col));
        }
    }
}

static void upload_tim_blob(uint16_t *vram, const PeImpBuf *b) {
    uint32_t dir, desc, at, count, i;
    if (!b || !b->b || b->n < 8) return;
    dir = rd32(b->b + 4);
    if (dir > b->n || b->n - dir < 0x2Cu) return;
    desc = rd32(b->b + dir + 0x28u);
    at = desc & 0x3FFFFFu;
    count = desc >> 22;
    for (i = 0; i < count; ++i) {
        uint32_t r = at + 20u * i;
        uint32_t src, rect, sec, rect2;
        if (r + 20u > b->n) break;
        src = rd32(b->b + r + 4u);
        rect = rd32(b->b + r + 8u);
        sec = rd32(b->b + r + 12u);
        rect2 = rd32(b->b + r + 16u);
        upload_tim_rect(vram, b->b, b->n, src & 0xFFFFFFu, rect, src);
        if (sec & 0xFFFFFFu) {
            upload_tim_rect(vram, b->b, b->n, (src & 0xFFFFFFu) + (sec & 0xFFFFFFu), rect2, sec);
        }
    }
}

/* ---- Texture repack onto player slot (page 31 = x960 y256, 4-bit; palettes rows 448-449) ---- */
static int repack_npc_texture(uint8_t *raw, uint32_t uv_start, const PeImpMd *md,
                              uint32_t trailing, const uint16_t *vram,
                              uint16_t image[64 * 255], uint16_t pal[512]) {
    int total = md->pk[0] + md->pk[1];
    int i, ncluts = 0;
    int page = -1;
    uint16_t cluts[32];
    uint16_t remap[32];
    int reloc = ((trailing >> 8) & 0xFu) != 0;
    int dx = (int)((trailing >> 6) & 0x3C0u);
    int dy = (int)((trailing >> 9) & 0x180u);
    int clut_y = (int)(((trailing >> 18) & 0xFFu) + 0x1C0u);
    uint32_t pos = uv_start;

    memset(pal, 0, 512 * sizeof *pal);

    /* Pass 1: apply trailing relocation (if any) and discover single 4-bit page + CLUTs */
    for (i = 0; i < total; ++i) {
        int stride = (i < md->pk[0]) ? 16 : 12;
        uint16_t clut = rd16(raw + pos + 2);
        uint16_t tpage = rd16(raw + pos + 6);
        int p, j;
        if (reloc) {
            int px = ((tpage & 15) * 64 + dx) & 0x3FF;
            int py = (((tpage >> 4) & 1) * 256 + dy) & 0x1FF;
            tpage = (uint16_t)((tpage & ~0x1Fu) | ((px / 64) & 15) | (((py / 256) & 1) << 4));
            clut = (uint16_t)((clut & 0x3Fu) | ((clut_y & 0x1FF) << 6));
            wr16(raw + pos + 2, clut);
            wr16(raw + pos + 6, tpage);
        }
        p = tpage & 0x1FF;
        if (page < 0) page = p;
        else if (page != p) return -1; /* multi-page models unsupported */
        if ((page >> 7) & 3) return -1; /* 4-bit pages only */
        for (j = 0; j < ncluts; ++j) if (cluts[j] == clut) break;
        if (j == ncluts) {
            if (ncluts >= 32) return -1;
            cluts[ncluts++] = clut;
        }
        pos += (uint32_t)stride;
    }
    if (page < 0) return -1;

    /* Copy 64x255 4-bit page halfwords */
    {
        unsigned px = (unsigned)(page & 15) * 64u;
        unsigned py = (unsigned)((page >> 4) & 1) * 256u;
        unsigned y, x;
        for (y = 0; y < 255u; ++y) {
            for (x = 0; x < 64u; ++x) {
                image[y * 64u + x] = vram[((py + y) & 511u) * 1024u + ((px + x) & 1023u)];
            }
        }
    }

    /* Copy up to 32 palettes into rows 448..449 and build remap table */
    for (i = 0; i < ncluts; ++i) {
        unsigned cx = (unsigned)(cluts[i] & 63u) * 16u;
        unsigned cy = (unsigned)(cluts[i] >> 6) & 511u;
        unsigned k;
        for (k = 0; k < 16u; ++k) {
            pal[(i / 16) * 256 + (i % 16) * 16 + k] = vram[cy * 1024u + ((cx + k) & 1023u)];
        }
        remap[i] = (uint16_t)(((448 + i / 16) << 6) | (i % 16));
    }

    /* Pass 2: rewrite CLUT and tpage (page 31 = x960 y256, 4-bit) in UV records */
    pos = uv_start;
    for (i = 0; i < total; ++i) {
        int stride = (i < md->pk[0]) ? 16 : 12;
        uint16_t clut = rd16(raw + pos + 2);
        uint16_t tpage = rd16(raw + pos + 6);
        int j;
        for (j = 0; j < ncluts; ++j) if (cluts[j] == clut) { clut = remap[j]; break; }
        tpage = (uint16_t)((tpage & ~0x1FFu) | 31u);
        wr16(raw + pos + 2, clut);
        wr16(raw + pos + 6, tpage);
        pos += (uint32_t)stride;
    }
    return 0;
}

/* ---- Leg-length ratio & gown leg damping ---- */
static double chain_len(const PeImpMd *md, const PeImpChain *ch) {
    double s = 0.0;
    int i;
    for (i = 0; i < ch->n; ++i) s += fabs((double)md->ptab[ch->p[i]].tz);
    return s;
}

static double leg_length(const PeImpMd *md) {
    PeImpChain ch[CH_COUNT];
    if (pe_imp_chains(md, ch) < 0) return 1.0;
    {
        double a = chain_len(md, &ch[CH_LEGA]), b = chain_len(md, &ch[CH_LEGB]);
        double avg = 0.5 * (a + b);
        return avg > 1e-3 ? avg : 1.0;
    }
}

static void mark_gown_legs(const PeImpMd *aya, const PeImpMap *mp, uint8_t is_leg[PE_IMP_PARTS_MAX]) {
    int parent[PE_IMP_PARTS_MAX];
    int i;
    memset(is_leg, 0, PE_IMP_PARTS_MAX);
    if (pe_imp_parents(aya, parent) < 0) return;
    for (i = 0; i < PE_IMP_PARTS_MAX; ++i) {
        int s = mp->map[i];
        while (s >= 0 && s < PE_IMP_PARTS_MAX) {
            if (s == 20) { is_leg[i] = 1; break; } /* part 20 = Aya's pelvis */
            s = parent[s];
        }
    }
}

static void damp_yxz(const int ang[3], const int rest[3], double k, int out[3]) {
    PeM3 r0, r1, r0t, d, m;
    double q[4], t, s, n, half, sf;
    pe_imp_rot_yxz(rest, r0);
    pe_imp_rot_yxz(ang, r1);
    pe_imp_transpose(r0, r0t);
    pe_imp_mm(r0t, r1, d);
    t = d[0][0] + d[1][1] + d[2][2];
    if (t > 0.0) {
        s = sqrt(t + 1.0) * 2.0;
        q[0] = 0.25 * s; q[1] = (d[2][1] - d[1][2]) / s; q[2] = (d[0][2] - d[2][0]) / s; q[3] = (d[1][0] - d[0][1]) / s;
    } else if (d[0][0] > d[1][1] && d[0][0] > d[2][2]) {
        s = sqrt(1.0 + d[0][0] - d[1][1] - d[2][2]) * 2.0;
        q[0] = (d[2][1] - d[1][2]) / s; q[1] = 0.25 * s; q[2] = (d[0][1] + d[1][0]) / s; q[3] = (d[0][2] + d[2][0]) / s;
    } else if (d[1][1] > d[2][2]) {
        s = sqrt(1.0 + d[1][1] - d[0][0] - d[2][2]) * 2.0;
        q[0] = (d[0][2] - d[2][0]) / s; q[1] = (d[0][1] + d[1][0]) / s; q[2] = 0.25 * s; q[3] = (d[1][2] + d[2][1]) / s;
    } else {
        s = sqrt(1.0 + d[2][2] - d[0][0] - d[1][1]) * 2.0;
        q[0] = (d[1][0] - d[0][1]) / s; q[1] = (d[0][2] + d[2][0]) / s; q[2] = (d[1][2] + d[2][1]) / s; q[3] = 0.25 * s;
    }
    n = sqrt(q[0]*q[0] + q[1]*q[1] + q[2]*q[2] + q[3]*q[3]);
    if (n < 1e-9) { out[0] = rest[0]; out[1] = rest[1]; out[2] = rest[2]; return; }
    q[0] /= n; q[1] /= n; q[2] /= n; q[3] /= n;
    if (q[0] < 0.0) { q[0] = -q[0]; q[1] = -q[1]; q[2] = -q[2]; q[3] = -q[3]; }
    if (q[0] > 1.0) q[0] = 1.0;
    half = acos(q[0]);
    if (half < 1e-6) { out[0] = rest[0]; out[1] = rest[1]; out[2] = rest[2]; return; }
    sf = sin(half * k) / sin(half);
    {
        double w = cos(half * k), x = q[1] * sf, y = q[2] * sf, z = q[3] * sf;
        PeM3 p = {
            { 1.0 - 2.0*(y*y + z*z), 2.0*(x*y - z*w),       2.0*(x*z + y*w) },
            { 2.0*(x*y + z*w),       1.0 - 2.0*(x*x + z*z), 2.0*(y*z - x*w) },
            { 2.0*(x*z - y*w),       2.0*(y*z + x*w),       1.0 - 2.0*(x*x + y*y) }
        };
        pe_imp_mm(r0, p, m);
        pe_imp_to_yxz(m, out);
    }
}

/* ---- Retarget one animation row ---- */
static int retarget_one_row(const PeImpBuf *src_blob, uint32_t row_off,
                            const PeImpMd *aya, const PeImpMd *npc,
                            const PeImpMap *mp, const PeImpFrame *npc_idle,
                            const PeImpCorr *corr, const uint8_t *straight,
                            const uint8_t *gown_legs, float gown_follow,
                            double ratio, PeImpBuf *out) {
    int nframes, f, p;
    uint16_t hit[4];
    double (*tr)[3];
    int (*ang)[3];
    int rc;
    if (row_off + 12u > src_blob->n) return -1;
    nframes = src_blob->b[row_off + 2];
    if (nframes <= 0) return -1;
    for (f = 0; f < 4; ++f) hit[f] = rd16(src_blob->b + row_off + 4u + 2u * (uint32_t)f);
    tr = malloc((size_t)nframes * sizeof *tr);
    ang = calloc((size_t)nframes * (size_t)npc->parts, sizeof *ang);
    if (!tr || !ang) { free(tr); free(ang); return -1; }
    for (f = 0; f < nframes; ++f) {
        PeImpFrame fr;
        int (*row_ang)[3] = ang + f * npc->parts;
        if (pe_imp_anim_frame(src_blob, row_off, f, &fr) < 0) { free(tr); free(ang); return -1; }
        tr[f][0] = (double)fr.tr[0] * ratio;
        tr[f][1] = (double)fr.tr[1] * ratio;
        tr[f][2] = (double)fr.tr[2] * ratio;
        pe_imp_retarget_world(aya, (const int (*)[3])fr.ang, fr.n, npc, mp,
                              (const int (*)[3])npc_idle->ang, npc_idle->n, corr, straight, row_ang);
        if (gown_follow > 0.0f) {
            for (p = 0; p < npc->parts; ++p) {
                if (gown_legs[p]) {
                    int damped[3];
                    damp_yxz(row_ang[p], npc_idle->ang[p], (double)gown_follow, damped);
                    row_ang[p][0] = damped[0];
                    row_ang[p][1] = damped[1];
                    row_ang[p][2] = damped[2];
                }
            }
        }
    }
    rc = pe_imp_encode_row(nframes, (const double (*)[3])tr, (const int (*)[3])ang, npc->parts, hit, out);
    free(tr);
    free(ang);
    return rc;
}

static uint32_t find_gun_part(const PeImpMap *mp, int npc_parts) {
    static const int hands[3] = { 18, 17, 16 };
    int h, p;
    for (h = 0; h < 3; ++h) {
        for (p = 0; p < npc_parts; ++p) {
            if (mp->map[p] == hands[h]) return (uint32_t)p;
        }
    }
    return 0x12u;
}

/* ---- Core build for one PE1 character ---- */
static int build_pe1_skin(const PePe1SkinSource *src, char *why, size_t why_sz) {
    PeImpBuf aya_blob = {0}, tex_blob = {0}, room_scratch = {0}, room_tex = {0}, room_data = {0};
    PeImpMd aya_md = {0}, npc_md = {0};
    PeImpRec *aya_mrecs = NULL, *aya_rrecs = NULL, *npc_mrecs = NULL, *npc_rrecs = NULL;
    int n_am = 0, n_ar = 0, n_nr = 0;
    uint16_t *vram = NULL, *image = NULL, *pal = NULL;
    uint8_t *raw_model = NULL;
    PeSkinOut out;
    PeImpMap mp;
    PeImpCorr corr;
    PeImpFrame aya_idle, npc_idle;
    uint8_t straight[PE_IMP_PARTS_MAX], gown_legs[PE_IMP_PARTS_MAX];
    uint32_t npc_off = 0, npc_trailing = 0, aya_trailing = 0, model_end = 0, uv_start = 0;
    int found_npc = 0, i, d, rc = 0;
    double ratio;
    char rel[160], dest_dir[1200];
    const SceneRoomSectorRange *rr;

    memset(&out, 0, sizeof out);
    memset(&aya_idle, 0, sizeof aya_idle);
    memset(&npc_idle, 0, sizeof npc_idle);

#define BAIL(m) do { if (why && why_sz) snprintf(why, why_sz, "%s", m); goto cleanup; } while (0)

    if (src->map < 1 || src->map > SCENE_ROOM_COUNT) BAIL("Invalid room map");
    if (pe1_read_image(PE1_AYA_BUNDLE, &aya_blob) < 0) BAIL("Mount PE1 Disc 1 to build skins");
    if (pe1_read_image(PE1_AYA_TEX, &tex_blob) < 0) BAIL("Could not read Aya textures from Disc 1");

    rr = &g_RoomSectorTable[src->map - 1];
    if (pe1_read_run(src->disc, rr->start, rr->scratchSectors, &room_scratch) < 0 ||
        pe1_read_run(src->disc, (uint64_t)rr->start + rr->scratchSectors, rr->textureSectors, &room_tex) < 0 ||
        pe1_read_run(src->disc, (uint64_t)rr->start + rr->scratchSectors + rr->textureSectors, rr->roomSectors, &room_data) < 0) {
        if (why && why_sz) snprintf(why, why_sz, "Mount PE1 Disc %u to build %s", (unsigned)src->disc, src->folder);
        goto cleanup;
    }

    n_am = pe_imp_records(&aya_blob, 0x0Cu, &aya_mrecs);
    n_ar = pe_imp_records(&aya_blob, 0x10u, &aya_rrecs);
    if (n_am <= 0 || n_ar <= 0) BAIL("Could not parse Aya bundle");
    if (pe_imp_md_decode(&aya_blob, aya_mrecs[0].off, &aya_md) < 0) BAIL("Could not decode Aya model");
    {
        uint32_t dir = rd32(aya_blob.b + 4);
        uint32_t desc = rd32(aya_blob.b + dir + 0x0Cu);
        aya_trailing = rd32(aya_blob.b + (desc & 0x3FFFFFu) + 8u);
    }
    for (i = 0; i < n_ar; ++i) {
        if (aya_rrecs[i].slot == PE1_IDLE_ROW) {
            pe_imp_anim_frame(&aya_blob, aya_rrecs[i].off, 0, &aya_idle);
            break;
        }
    }

    /* Find NPC model record by slot */
    {
        uint32_t dir = rd32(room_data.b + 4);
        uint32_t desc = rd32(room_data.b + dir + 0x0Cu);
        uint32_t at = desc & 0x3FFFFFu;
        uint32_t cnt = desc >> 22;
        uint32_t j;
        for (j = 0; j < cnt; ++j) {
            uint32_t w = rd32(room_data.b + at + 12u * j + 4u);
            if ((w >> 24) == src->slot) {
                npc_off = w & 0xFFFFFFu;
                npc_trailing = rd32(room_data.b + at + 12u * j + 8u);
                found_npc = 1;
                break;
            }
        }
    }
    if (!found_npc) BAIL("Character model not found in room");
    if (pe_imp_md_decode(&room_data, npc_off, &npc_md) < 0) BAIL("Could not decode character model");
    if (pe_imp_md_extent(&room_data, npc_off, &model_end, &uv_start) < 0) BAIL("Could not measure character model");

    n_nr = pe_imp_records(&room_data, 0x10u, &npc_rrecs);
    npc_idle.n = npc_md.parts;
    for (i = 0; i < n_nr; ++i) {
        if (npc_rrecs[i].group == src->slot) {
            pe_imp_anim_frame(&room_data, npc_rrecs[i].off, 0, &npc_idle);
            break;
        }
    }

    vram = calloc(PE1_VRAM_WORDS, sizeof *vram);
    image = calloc(64u * 255u, sizeof *image);
    pal = calloc(512u, sizeof *pal);
    raw_model = malloc(model_end);
    if (!vram || !image || !pal || !raw_model) BAIL("Out of memory building skin");

    upload_tim_blob(vram, &room_scratch);
    upload_tim_blob(vram, &room_tex);
    memcpy(raw_model, room_data.b + npc_off, model_end);
    if (repack_npc_texture(raw_model, uv_start - npc_off, &npc_md, npc_trailing, vram, image, pal) < 0) {
        BAIL("Character texture layout unsupported");
    }

    if (pe_imp_semantic_mapping(&aya_md, &npc_md, &mp) < 0) BAIL("Could not map character skeleton");
    pe_imp_straight_parts(&npc_md, straight);
    pe_imp_shoulder_deltas(&aya_md, &npc_md, &mp,
                           (const int (*)[3])aya_idle.ang, aya_idle.n,
                           (const int (*)[3])npc_idle.ang, npc_idle.n, &corr);
    mark_gown_legs(&aya_md, &mp, gown_legs);
    ratio = leg_length(&npc_md) / leg_length(&aya_md);

    /* Retarget bundle rows -> model.bin */
    {
        PeImpBuf *rows = calloc((size_t)n_ar, sizeof *rows);
        PeImpBlobRow *brows = calloc((size_t)n_ar, sizeof *brows);
        PeImpBlobModel bm = { raw_model, model_end, 0, aya_trailing };
        int ok = rows && brows;
        for (i = 0; ok && i < n_ar; ++i) {
            if (retarget_one_row(&aya_blob, aya_rrecs[i].off, &aya_md, &npc_md, &mp, &npc_idle,
                                 &corr, straight, gown_legs, src->gown_follow, ratio, &rows[i]) < 0) {
                ok = 0;
            } else {
                brows[i].raw = rows[i].b;
                brows[i].n = rows[i].n;
                brows[i].id = aya_rrecs[i].slot;
            }
        }
        if (ok && pe_imp_write_blob(&bm, 1, brows, n_ar, &out.model) < 0) ok = 0;
        for (i = 0; rows && i < n_ar; ++i) pe_imp_buf_free(&rows[i]);
        free(rows); free(brows);
        if (!ok) BAIL("Failed to retarget main animations");
        pe_skin_normalize_movement(out.model.b, out.model.n);
    }

    /* Retarget day1.bin..day8.bin */
    for (d = 0; d < 8; ++d) {
        PeImpBuf dblob = {0};
        PeImpRec *drecs = NULL;
        int nd = 0;
        PeImpBuf *rows = NULL;
        PeImpBlobRow *brows = NULL;
        int ok = 1;
        if (pe1_read_image(0x16 + 8 + d + 1, &dblob) < 0) BAIL("Failed reading day animations");
        nd = pe_imp_records(&dblob, 0x10u, &drecs);
        if (nd < 0) { pe_imp_buf_free(&dblob); BAIL("Failed parsing day animations"); }
        rows = calloc((size_t)(nd ? nd : 1), sizeof *rows);
        brows = calloc((size_t)(nd ? nd : 1), sizeof *brows);
        if (!rows || !brows) ok = 0;
        for (i = 0; ok && i < nd; ++i) {
            if (retarget_one_row(&dblob, drecs[i].off, &aya_md, &npc_md, &mp, &npc_idle,
                                 &corr, straight, gown_legs, src->gown_follow, ratio, &rows[i]) < 0) {
                ok = 0;
            } else {
                brows[i].raw = rows[i].b;
                brows[i].n = rows[i].n;
                brows[i].id = drecs[i].slot;
            }
        }
        if (ok && pe_imp_write_blob(NULL, 0, brows, nd, &out.day[d]) < 0) ok = 0;
        for (i = 0; rows && i < nd; ++i) pe_imp_buf_free(&rows[i]);
        free(rows); free(brows); free(drecs);
        pe_imp_buf_free(&dblob);
        if (!ok) BAIL("Failed retargeting day animations");
    }

    /* Patch Aya's entry-15 texture blob in place -> texture.bin */
    {
        uint32_t td = rd32(tex_blob.b + 4);
        uint32_t tdesc = rd32(tex_blob.b + td + 0x28u);
        uint32_t tat = tdesc & 0x3FFFFFu;
        uint32_t cnt = tdesc >> 22;
        uint32_t j, k;
        for (j = 0; j < cnt; ++j) {
            uint32_t r = tat + 20u * j;
            uint32_t s = rd32(tex_blob.b + r + 4u);
            uint32_t rect = rd32(tex_blob.b + r + 8u);
            uint32_t sec = rd32(tex_blob.b + r + 12u);
            uint32_t rect2 = rd32(tex_blob.b + r + 16u);
            unsigned x = (rect >> 10) & 0x7FFu, y = rect >> 21, w = rect & 0x3FFu, h = s >> 24;
            if (!h) h = 256u;
            if (x == 960u && y == 256u && w == 64u) {
                uint32_t o = s & 0xFFFFFFu;
                unsigned n = w * h;
                if (n > 64u * 255u) n = 64u * 255u;
                for (k = 0; k < n; ++k) wr16(tex_blob.b + o + 2u * k, image[k]);
            }
            if (x == 0u && y == 448u && w == 256u) {
                uint32_t o = s & 0xFFFFFFu;
                unsigned n = w * h;
                if (n > 512u) n = 512u;
                for (k = 0; k < n; ++k) wr16(tex_blob.b + o + 2u * k, pal[k]);
            }
            if (sec & 0xFFFFFFu) {
                unsigned x2 = (rect2 >> 10) & 0x7FFu, y2 = rect2 >> 21, w2 = rect2 & 0x3FFu, h2 = sec >> 24;
                if (x2 == 0u && y2 == 448u && w2 == 256u) {
                    uint32_t o = (s & 0xFFFFFFu) + (sec & 0xFFFFFFu);
                    unsigned n = w2 * h2;
                    if (n > 512u) n = 512u;
                    for (k = 0; k < n; ++k) wr16(tex_blob.b + o + 2u * k, pal[k]);
                }
            }
        }
        out.texture = tex_blob;
        tex_blob.b = NULL; tex_blob.n = 0;
    }

    /* meta.bin: "PEMT" + u32 gun part */
    out.meta.b = malloc(8u);
    if (!out.meta.b) BAIL("Out of memory writing meta.bin");
    out.meta.n = 8u;
    memcpy(out.meta.b, "PEMT", 4u);
    wr32(out.meta.b + 4u, find_gun_part(&mp, npc_md.parts));

    snprintf(rel, sizeof rel, "pe_skins/%s", src->folder);
    if (pe_mod_path(dest_dir, sizeof dest_dir, rel) != 0) BAIL("Could not resolve pe_skins path");
    if (pe_skin_write(&out, dest_dir, why, why_sz) != 0) goto cleanup;

    pe_log("pe1_skins", "built pe_skins/%s from map %u slot %u (disc %u)",
           src->folder, (unsigned)src->map, (unsigned)src->slot, (unsigned)src->disc);
    rc = 1;

cleanup:
#undef BAIL
    pe_skin_files_free(&out);
    pe_imp_md_free(&aya_md);
    pe_imp_md_free(&npc_md);
    free(aya_mrecs); free(aya_rrecs); free(npc_mrecs); free(npc_rrecs);
    free(vram); free(image); free(pal); free(raw_model);
    pe_imp_buf_free(&aya_blob);
    pe_imp_buf_free(&tex_blob);
    pe_imp_buf_free(&room_scratch);
    pe_imp_buf_free(&room_tex);
    pe_imp_buf_free(&room_data);
    return rc;
}

/* ---- PeSkinAutoBuilder callbacks ---- */
static int pe1_can_build(const char *folder) {
    const PePe1SkinSource *src = pe_pe1_skin_find(folder);
    PeDisc *d1, *dn;
    PeDiscFile f1, fn;
    if (!src) return 0;
    if (pe1_archive(1, &d1, &f1) != 0) return 0;
    if (src->disc != 1 && pe1_archive(src->disc, &dn, &fn) != 0) return 0;
    return 1;
}

static int pe1_build_cb(const char *folder, char *why, size_t size) {
    const PePe1SkinSource *src = pe_pe1_skin_find(folder);
    if (!src) {
        if (why && size) snprintf(why, size, "Unknown PE1 skin: %s", folder ? folder : "?");
        return 0;
    }
    return build_pe1_skin(src, why, size);
}

static int pe1_preview_cb(const char *folder, PeModelSource *out) {
    const PePe1SkinSource *src = pe_pe1_skin_find(folder);
    if (!src || !out) return 0;
    memset(out, 0, sizeof *out);
    out->kind = PE_MODEL_ROOM;
    out->map = src->map;
    out->actor = src->slot;
    return 1;
}

static const PeSkinAutoBuilder s_pe1_builder = {
    pe1_can_build,
    pe1_build_cb,
    pe1_preview_cb
};

static unsigned s_startup_discs_done;

static void pe1_startup_build_if_needed(void) {
    PeDisc *d1, *d2;
    PeDiscFile f1, f2;
    unsigned avail_discs = 0;
    int built = 0, skipped = 0, failed = 0;
    char msg[80];
    if (g_RoomSectorTable[0].roomSectors == 0) return; /* sector tables not loaded yet */
    if (pe1_archive(1, &d1, &f1) == 0) avail_discs |= 1u;
    if (pe1_archive(2, &d2, &f2) == 0) avail_discs |= 2u;
    if (!avail_discs || (avail_discs & ~s_startup_discs_done) == 0u) return;
    s_startup_discs_done |= avail_discs;
    pe_pe1_skin_build_all(&built, &skipped, &failed);
    if (built > 0) {
        pe_log("pe1_skins", "startup build: %d built, %d ready/skipped, %d failed", built, skipped, failed);
        snprintf(msg, sizeof msg, "Wardrobe: built %d PE1 character skins", built);
        pe_toast(msg);
    }
}

static int hook_startup_build(void *ctx, void *user) {
    (void)ctx;
    (void)user;
    pe1_startup_build_if_needed();
    return 0;
}

void pe_pe1_skin_builder_register(const char *mod_id) {
    pe_skin_register_builder(&s_pe1_builder);
    pe_hook_add(PE_HOOK_TITLE_FRAME, hook_startup_build, NULL, PE_PRIORITY_NORMAL, mod_id);
    pe_hook_add(PE_HOOK_SCENE_START, hook_startup_build, NULL, PE_PRIORITY_NORMAL, mod_id);
}

int pe_pe1_skin_rebuild_one(const char *folder, char *why, size_t size) {
    const PePe1SkinSource *src = pe_pe1_skin_find(folder);
    if (!src) {
        if (why && size) snprintf(why, size, "Selected costume is not a built-in PE1 skin");
        return 0;
    }
    if (!build_pe1_skin(src, why, size)) return 0;
    pe_skin_invalidate_cache(folder);
    return 1;
}

int pe_pe1_skin_build_all(int *built_out, int *skipped_out, int *failed_out) {
    int i, built = 0, skipped = 0, failed = 0;
    char why[96];
    for (i = 0; i < pe_pe1_skin_count(); ++i) {
        const PePe1SkinSource *src = &s_pe1_skins[i];
        if (pe_skin_on_disk(src->folder)) { ++skipped; continue; }
        if (!pe1_can_build(src->folder)) { ++skipped; continue; }
        if (build_pe1_skin(src, why, sizeof why)) {
            pe_skin_invalidate_cache(src->folder);
            ++built;
        } else {
            ++failed;
        }
    }
    if (built_out) *built_out = built;
    if (skipped_out) *skipped_out = skipped;
    if (failed_out) *failed_out = failed;
    return built;
}
