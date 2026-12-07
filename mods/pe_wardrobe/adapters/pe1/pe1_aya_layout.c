/* AyaLayout for the on-demand costume builder (see the header). Ported from the bridge's
 * tools/pe_assets/build_skin.py (psxrecomp-decomp-bridge, MIT), operation for operation, so the
 * model and angles come out with build_skin.py's bytes. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pe1_aya_layout.h"

#define MAXP PE_IMP_PARTS_MAX
#define SAY(...) do { if (why && why_size) snprintf(why, why_size, __VA_ARGS__); } while (0)

static const PeM3 I3 = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};

static uint16_t rd16(const uint8_t *p) { return (uint16_t)(p[0] | (p[1] << 8)); }
static void wr16(uint8_t *p, uint16_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
static void wr32(uint8_t *p, uint32_t v) { wr16(p, (uint16_t)v); wr16(p + 2, (uint16_t)(v >> 16)); }


int pe1_aya_layout_fit(Pe1AyaLayout *L, const PeImpMd *aya, const PeImpMd *md, const PeImpMap *mp, char *why,
                       size_t why_size) {
    memset(L, 0, sizeof *L);
    L->aya = aya, L->md = md;
    L->n = aya->parts;
    if (pe_imp_parents(aya, L->aya_parent) || pe_imp_parents(md, L->skin_parent)) { SAY("a skeleton can't be read"); return -1; }
    for (int a = 0; a < MAXP; a++) L->aya_tz[a] = a < aya->parts ? aya->ptab[a].tz : 0;
    for (int s = 0; s < MAXP; s++) L->mp[s] = mp->map[s] >= 0 && mp->map[s] < L->n ? mp->map[s] : -1;
    for (;;) {                     /* a mapped part that doesn't fit Aya's tree becomes a folded piece */
        int bad[MAXP], nbad = 0, folded = 0;
        for (int a = 0; a < MAXP; a++) L->by_aya[a] = -1;
        for (int s = 0; s < MAXP; s++) if (L->mp[s] >= 0) L->by_aya[L->mp[s]] = s;
        memset(L->passthru, 0, sizeof L->passthru);
        for (int s = 0; s < MAXP; s++) {
            int p, target, q;
            const int a = L->mp[s];
            if (a < 0) continue;
            L->nvia[s] = 0;
            p = L->skin_parent[s];
            while (p >= 0 && L->mp[p] < 0) { L->via[s][L->nvia[s]++] = p; p = L->skin_parent[p]; }
            if (p == -2) { SAY("the character's skeleton is broken"); return -1; }
            target = p >= 0 ? L->mp[p] : -1;
            q = L->aya_parent[a];
            while (q != target) {
                if (q == -2) { SAY("Aya's skeleton is broken"); return -1; }
                if (q == -1 || L->by_aya[q] >= 0) { bad[nbad++] = s; break; }
                L->passthru[q] = 1;
                q = L->aya_parent[q];
            }
        }
        if (!nbad) break;
        for (int i = 0; i < nbad; i++) if (L->mp[bad[i]] != 0) folded++;   /* never the root */
        if (!folded) { SAY("the character's skeleton does not fit Aya's"); return -1; }
        for (int i = 0; i < nbad; i++) if (L->mp[bad[i]] != 0) L->mp[bad[i]] = -1;
    }
    if (L->by_aya[0] < 0) { SAY("the character has no root part"); return -1; }
    L->nextras = 0;
    for (int s = 0; s < md->parts; s++) {
        int p;
        if (L->mp[s] >= 0) continue;
        L->extras[L->nextras++] = s;
        p = L->skin_parent[s];
        while (p >= 0 && L->mp[p] < 0) p = L->skin_parent[p];
        if (p == -2) { SAY("the character's skeleton is broken"); return -1; }
        L->owner[s] = p >= 0 ? p : L->by_aya[0];
    }
    return 0;
}

static void const_angle(const Pe1AyaPose *P, int s, int out[3]) {
    if (P->straight[s] || s >= P->nidle) out[0] = out[1] = out[2] = 0;
    else memcpy(out, P->idle[s], sizeof(int[3]));
}

/* piece(s): (rotation, translation) of skin part s in its skin parent's frame */
static void piece(const Pe1AyaLayout *L, const Pe1AyaPose *P, int s, PeM3 r, double tr[3]) {
    int a[3];
    const_angle(P, s, a);
    pe_imp_rot_yxz(a, r);
    tr[0] = 0, tr[1] = 0, tr[2] = (double)L->md->ptab[s].tz;
}

/* to_owner(e): piece e's frame to its owner's frame */
static int to_owner(const Pe1AyaLayout *L, const Pe1AyaPose *P, int e, PeM3 Rm, double t[3]) {
    int x = e, guard = 0;
    memcpy(Rm, I3, sizeof(PeM3));
    t[0] = t[1] = t[2] = 0;
    while (x != L->owner[e]) {
        PeM3 r, nr;
        double tr[3], v[3];
        if (x < 0 || x >= L->md->parts || ++guard > MAXP) return -1;
        piece(L, P, x, r, tr);
        pe_imp_mm(r, Rm, nr);
        memcpy(Rm, nr, sizeof nr);
        pe_imp_mv(r, t, v);
        for (int i = 0; i < 3; i++) t[i] = v[i] + tr[i];
        x = L->skin_parent[x];
    }
    return 0;
}

static int32_t joint_tz(const Pe1AyaLayout *L, const Pe1AyaPose *P, int s) {
    double vec[3] = {0, 0, (double)L->md->ptab[s].tz};
    for (int i = 0; i < L->nvia[s]; i++) {
        PeM3 r;
        double tr[3], v[3];
        piece(L, P, L->via[s][i], r, tr);
        pe_imp_mv(r, vec, v);
        for (int k = 0; k < 3; k++) vec[k] = v[k] + tr[k];
    }
    if (fabs(vec[0]) > 2 || fabs(vec[1]) > 2)                 /* a bent folded piece: the length on z */
        return (int32_t)nearbyint(copysign(sqrt(((0.0 + vec[0] * vec[0]) + vec[1] * vec[1]) + vec[2] * vec[2]),
                                           vec[2] != 0 ? vec[2] : 1));
    return (int32_t)nearbyint(vec[2]);
}

void pe1_aya_layout_angles(const Pe1AyaLayout *L, const int (*skin)[3], const int (*aya_ang)[3], int naya,
                           int (*out)[3]) {
    for (int a = 0; a < L->n; a++) {
        const int s = L->by_aya[a];
        if (s >= 0) {
            if (L->nvia[s]) {
                PeM3 Rm, r, nr;
                pe_imp_rot_yxz(skin[s], Rm);
                for (int i = 0; i < L->nvia[s]; i++) {
                    pe_imp_rot_yxz(skin[L->via[s][i]], r);
                    pe_imp_mm(r, Rm, nr);
                    memcpy(Rm, nr, sizeof nr);
                }
                pe_imp_to_yxz_onto_y(Rm, out[a]);
            } else {
                memcpy(out[a], skin[s], sizeof(int[3]));
            }
        } else if (L->passthru[a] || a >= naya) {
            out[a][0] = out[a][1] = out[a][2] = 0;
        } else {
            memcpy(out[a], aya_ang[a], sizeof(int[3]));
        }
    }
}

int pe1_aya_layout_model(const Pe1AyaLayout *L, const Pe1AyaPose *P, const uint8_t *raw, uint32_t rawn,
                         PeImpBuf *res, char *why, size_t why_size) {
    const PeImpMd *aya = L->aya;
    uint32_t parts, verts, nd, mcb, at, vat, cat, dat, sec_at, bounds_at, proj_at, uv_at;
    uint32_t pk[4];
    int32_t *remap = NULL;
    uint8_t *o = NULL;
    uint32_t nremap = 0, total_v = 0;
    int rc = -1;
    if (rawn < 0x1C) { SAY("the character model is cut short"); return -1; }
    parts = raw[2], verts = rd16(raw + 6), mcb = rd16(raw + 0x18);
    for (int k = 0; k < 4; k++) pk[k] = rd16(raw + 8 + 2 * k);
    nd = pk[0] + pk[1] + pk[2] + pk[3];
    at = 0x1C + 12 * parts;
    vat = at, at += 8 * verts;
    cat = at, at += 4 * verts;
    dat = at, at += 12 * nd;
    sec_at = at, at += 16;
    bounds_at = at, at += 16 * parts;
    proj_at = at, at += 8;
    at += (mcb + 3) / 4 * 4;
    uv_at = at;
    if (uv_at > rawn || parts > MAXP) { SAY("the character model is cut short"); return -1; }

    /* vertices in the new order: for each Aya part, its skin part's, then its folded pieces' */
    for (int a = 0; a < L->n; a++) {
        const int s = L->by_aya[a];
        if (s < 0) continue;
        total_v += rd16(raw + 0x1C + 12 * s + 2);
        for (int i = 0; i < L->nextras; i++)
            if (L->owner[L->extras[i]] == s) total_v += rd16(raw + 0x1C + 12 * L->extras[i] + 2);
    }
    {
        const uint64_t size = 0x1Cull + 12ull * L->n + 12ull * total_v + 12ull * nd + 16 + 16ull * L->n + 8 +
                              ((uint64_t)aya->ncmds + 3) / 4 * 4 + (rawn - uv_at);
        if (total_v > 0xFFFF || size > (64u << 20)) { SAY("the character model is too large"); return -1; }
        o = calloc(1, (size_t)size);
        remap = malloc((verts ? verts : 1) * sizeof *remap);
        if (!o || !remap) { SAY("out of memory"); goto done; }
        res->n = (uint32_t)size;
    }
    for (uint32_t i = 0; i < verts; i++) remap[i] = -1;
    {
        const uint32_t pt = 0x1C, nv = pt + 12u * (uint32_t)L->n, nc = nv + 8u * total_v, ndat = nc + 4u * total_v;
        const uint32_t nsec = ndat + 12u * nd, nbounds = nsec + 16, nproj = nbounds + 16u * (uint32_t)L->n;
        const uint32_t ncmd = nproj + 8, nuv = ncmd + ((uint32_t)aya->ncmds + 3) / 4 * 4;
        uint32_t out_v = 0;
        memcpy(o, raw, 0x1C);
        for (int a = 0; a < L->n; a++) {
            const int s = L->by_aya[a];
            uint8_t *row = o + pt + 12u * (uint32_t)a;
            if (s >= 0) {
                const uint32_t start = out_v, vs = rd16(raw + 0x1C + 12 * s), vc = rd16(raw + 0x1C + 12 * s + 2);
                if (vs + vc > verts) { SAY("the character model's parts run past its vertices"); goto done; }
                for (uint32_t i = vs; i < vs + vc; i++) {
                    if (remap[i] < 0) nremap++;
                    remap[i] = (int32_t)out_v;
                    memcpy(o + nv + 8 * out_v, raw + vat + 8 * i, 8);
                    memcpy(o + nc + 4 * out_v, raw + cat + 4 * i, 4);
                    out_v++;
                }
                for (int x = 0; x < L->nextras; x++) {
                    const int e = L->extras[x];
                    PeM3 Rm;
                    double t[3];
                    uint32_t evs, evc;
                    if (L->owner[e] != s) continue;
                    if (to_owner(L, P, e, Rm, t)) { SAY("a folded piece has no owner"); goto done; }
                    evs = rd16(raw + 0x1C + 12 * e), evc = rd16(raw + 0x1C + 12 * e + 2);
                    if (evs + evc > verts) { SAY("the character model's parts run past its vertices"); goto done; }
                    for (uint32_t i = evs; i < evs + evc; i++) {
                        const uint8_t *v = raw + vat + 8 * i;
                        const double p[3] = {(int16_t)rd16(v), (int16_t)rd16(v + 2), (int16_t)rd16(v + 4)};
                        double q[3];
                        pe_imp_mv(Rm, p, q);
                        if (remap[i] < 0) nremap++;
                        remap[i] = (int32_t)out_v;
                        for (int k = 0; k < 3; k++) {
                            const double r = nearbyint(q[k] + t[k]);
                            const long long w = r < -32768 ? -32768 : r > 32767 ? 32767 : (long long)r;
                            wr16(o + nv + 8 * out_v + 2 * k, (uint16_t)(int16_t)w);
                        }
                        memcpy(o + nv + 8 * out_v + 6, v + 6, 2);
                        memcpy(o + nc + 4 * out_v, raw + cat + 4 * i, 4);
                        out_v++;
                    }
                }
                wr16(row, (uint16_t)start);
                wr16(row + 2, (uint16_t)(out_v - start));
                row[4] = raw[0x1C + 12 * s + 4];
                wr32(row + 8, (uint32_t)joint_tz(L, P, s));
                memcpy(o + nbounds + 16u * (uint32_t)a, raw + bounds_at + 16u * (uint32_t)s, 16);
            } else {
                row[4] = 1;
                wr32(row + 8, (uint32_t)(L->passthru[a] ? 0 : L->aya_tz[a]));
                wr16(o + nbounds + 16u * (uint32_t)a + 14, 0xFFFF);        /* 0, .., 0, -1 */
            }
        }
        if (nremap != verts) { SAY("regrouping the character's vertices lost %u", (unsigned)(verts - nremap)); goto done; }
        memcpy(o + ndat, raw + dat, 12u * nd);
        for (uint32_t k = 0; k < nd; k++)
            for (int j = 0; j < 4; j++) {
                uint8_t *p = o + ndat + 12 * k + 4 + 2 * j;
                const uint16_t v = rd16(p);
                if (v < verts && remap[v] >= 0) wr16(p, (uint16_t)remap[v]);
            }
        memcpy(o + nsec, raw + sec_at, 16);
        memcpy(o + nproj, raw + proj_at, 8);
        for (int i = 0; i < aya->ncmds; i++) o[ncmd + i] = (uint8_t)aya->cmds[i];
        memcpy(o + nuv, raw + uv_at, rawn - uv_at);
        o[2] = (uint8_t)L->n;
        {
            const unsigned anchor = rd16(raw + 0x12);
            int anchor_skin = L->by_aya[0], mp_of;
            if (anchor < MAXP && L->mp[anchor] >= 0) anchor_skin = (int)anchor;
            else
                for (int x = 0; x < L->nextras; x++) if ((unsigned)L->extras[x] == anchor) anchor_skin = L->owner[anchor];
            mp_of = anchor_skin >= 0 && anchor_skin < MAXP && L->mp[anchor_skin] >= 0 ? L->mp[anchor_skin] : 0;
            wr16(o + 0x12, (uint16_t)mp_of);
        }
        wr16(o + 0x18, (uint16_t)aya->ncmds);
    }
    res->b = o, o = NULL;
    rc = 0;
done:
    if (rc) res->b = NULL, res->n = 0;
    free(o), free(remap);
    return rc;
}
