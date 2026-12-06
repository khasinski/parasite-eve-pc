/* A Parasite Eve character as a player skin: build_skin.py's build() in C (see the header).
 *
 * Ported from psxrecomp-decomp-bridge tools/pe_assets (build_skin.py with its gown legs and
 * movement radius, retarget.py's to_yxz with its gimbal case; MIT) on top of the importer's
 * byte-exact ports of the same tools (mods/host/import/pe_imp_pe*.c). Python's evaluation order is
 * kept: sums start at 0 and add left to right, round() is half to even (nearbyint), dicts keep the
 * last value written for a key, sorted() sorts. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pe1_npc_skin.h"
#include "pe1_disc_layout.h"

#define AYA_AREA     12
#define AYA_BUNDLE   (AYA_AREA + 8)   /* PE.IMG entry 20: Aya in the jacket */
#define AYA_TEXTURE  (AYA_AREA + 3)   /* entry 15: her texture blob */
#define IDLE_ROW     0x15
#define MAXP         PE_IMP_PARTS_MAX
#define VRAM_WORDS   (1024u * 512u)

#define SAY(...) do { if (why && why_size) snprintf(why, why_size, __VA_ARGS__); } while (0)

static const double PI = 3.141592653589793;   /* Python's math.pi */
static const PeM3 I3 = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};

static uint16_t rd16(const uint8_t *p) { return (uint16_t)(p[0] | (p[1] << 8)); }
static uint32_t rd32(const uint8_t *p) { return (uint32_t)rd16(p) | (uint32_t)rd16(p + 2) << 16; }
static void wr16(uint8_t *p, uint16_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
static void wr32(uint8_t *p, uint32_t v) { wr16(p, (uint16_t)v); wr16(p + 2, (uint16_t)(v >> 16)); }

/* ---- retarget.py, as build_skin uses it ---- */

static int round_turn(double a) { return (int)((long long)nearbyint(a * 4096 / (2 * PI)) & 4095); }

/* to_yxz: at gimbal lock (Aya's forearm rests at x = 3072) y and z share one axis; all of it goes
 * on y. This is the bridge's current to_yxz; the importer's shared one (pe_imp_to_yxz) keeps an
 * older gimbal rule for the re2 skins, so it is not used here. */
static void to_yxz(const PeM3 m, int out[3]) {
    double sx = -m[1][2], x, y, z;
    sx = sx < -1.0 ? -1.0 : sx > 1.0 ? 1.0 : sx;
    x = asin(sx);
    if (fabs(sx) > 0.99999) y = atan2(-m[2][0], m[0][0]), z = 0.0;
    else y = atan2(m[0][2], m[2][2]), z = atan2(m[1][0], m[1][1]);
    out[0] = round_turn(x), out[1] = round_turn(y), out[2] = round_turn(z);
}

/* retarget_world with the to_yxz above. Parts the commands never visit stay zero (None there). */
static void retarget_world(const PeImpMd *src, const int (*ang)[3], int nang, const PeImpMd *dst, const PeImpMap *mp,
                           const int (*idle)[3], int nidle, const PeImpCorr *corr, const uint8_t *straight,
                           int (*out)[3]) {
    PeM3 sw[MAXP], tw[MAXP];
    uint8_t shas[MAXP];
    int parent[MAXP];
    pe_imp_world_rotations(src, ang, nang, sw, shas);
    pe_imp_parents(dst, parent);
    memset(out, 0, sizeof(int[3]) * (size_t)(dst->parts > 0 ? dst->parts : 0));
    for (int i = 0; i < dst->ncmds; i++) {
        const int c = dst->cmds[i];
        PeM3 local;
        if (c < 0 || c >= MAXP) continue;
        const double (*pw)[3] = parent[c] >= 0 ? (const double (*)[3])tw[parent[c]] : I3;
        const int s = mp->map[c];
        int a[3];
        if (s >= 0 && shas[s]) {
            PeM3 want, t;
            memcpy(want, sw[s], sizeof want);
            if (corr && corr->has[c]) pe_imp_mm(want, corr->m[c], want);
            pe_imp_transpose(pw, t);
            pe_imp_mm(t, want, local);
            to_yxz(local, a);
        } else {
            if (straight[c]) a[0] = a[1] = a[2] = 0;
            else if (c < nidle) memcpy(a, idle[c], sizeof a);
            else a[0] = a[1] = a[2] = 0;
            pe_imp_rot_yxz(a, local);
        }
        if (c < dst->parts) memcpy(out[c], a, sizeof a);
        pe_imp_mm(pw, local, tw[c]);
    }
}

/* ---- build_skin.damp_angle ---- */
static void quat_of(const PeM3 M, double q[4]) {
    const double t = M[0][0] + M[1][1] + M[2][2];
    double s, n;
    if (t > 0) {
        s = sqrt(t + 1.0) * 2;
        q[0] = 0.25 * s, q[1] = (M[2][1] - M[1][2]) / s, q[2] = (M[0][2] - M[2][0]) / s, q[3] = (M[1][0] - M[0][1]) / s;
    } else if (M[0][0] > M[1][1] && M[0][0] > M[2][2]) {
        s = sqrt(1.0 + M[0][0] - M[1][1] - M[2][2]) * 2;
        q[0] = (M[2][1] - M[1][2]) / s, q[1] = 0.25 * s, q[2] = (M[0][1] + M[1][0]) / s, q[3] = (M[0][2] + M[2][0]) / s;
    } else if (M[1][1] > M[2][2]) {
        s = sqrt(1.0 + M[1][1] - M[0][0] - M[2][2]) * 2;
        q[0] = (M[0][2] - M[2][0]) / s, q[1] = (M[0][1] + M[1][0]) / s, q[2] = 0.25 * s, q[3] = (M[1][2] + M[2][1]) / s;
    } else {
        s = sqrt(1.0 + M[2][2] - M[0][0] - M[1][1]) * 2;
        q[0] = (M[1][0] - M[0][1]) / s, q[1] = (M[0][2] + M[2][0]) / s, q[2] = (M[1][2] + M[2][1]) / s, q[3] = 0.25 * s;
    }
    n = sqrt((((0.0 + q[0] * q[0]) + q[1] * q[1]) + q[2] * q[2]) + q[3] * q[3]);
    for (int i = 0; i < 4; i++) q[i] = q[i] / n;
}

static void damp_angle(const int angle[3], const int rest[3], double k, int out[3]) {
    PeM3 R0, R1, R0t, d, Q, M;
    double q[4], half, s, w, x, y, z;
    pe_imp_rot_yxz(rest, R0);
    pe_imp_rot_yxz(angle, R1);
    pe_imp_transpose(R0, R0t);
    pe_imp_mm(R0t, R1, d);                                  /* rest -> angle */
    quat_of(d, q);
    if (q[0] < 0) for (int i = 0; i < 4; i++) q[i] = -q[i];
    half = acos(q[0] < -1.0 ? -1.0 : q[0] > 1.0 ? 1.0 : q[0]);
    if (half < 1e-6) { memcpy(out, rest, sizeof(int[3])); return; }
    s = sin(half * k) / sin(half);
    w = cos(half * k), x = q[1] * s, y = q[2] * s, z = q[3] * s;
    Q[0][0] = 1 - 2 * (y * y + z * z), Q[0][1] = 2 * (x * y - z * w), Q[0][2] = 2 * (x * z + y * w);
    Q[1][0] = 2 * (x * y + z * w), Q[1][1] = 1 - 2 * (x * x + z * z), Q[1][2] = 2 * (y * z - x * w);
    Q[2][0] = 2 * (x * z - y * w), Q[2][1] = 2 * (y * z + x * w), Q[2][2] = 1 - 2 * (x * x + y * y);
    pe_imp_mm(R0, Q, M);
    to_yxz(M, out);
}

/* ---- AyaLayout: the skin's parts renumbered to Aya's, on Aya's tree ---- */
typedef struct {
    int n;                         /* Aya's parts */
    int aya_parent[MAXP], skin_parent[MAXP];   /* -1 None, -2 not a part */
    int32_t aya_tz[MAXP];
    int mp[MAXP];                  /* skin part -> Aya part (< n), -1 */
    int by_aya[MAXP];              /* Aya part -> skin part, -1 */
    int via[MAXP][MAXP], nvia[MAXP];   /* unmapped pieces above a mapped part, nearest first */
    uint8_t passthru[MAXP];
    int extras[MAXP], nextras, owner[MAXP];
    PeImpMap held[2];              /* semantic_mapping(src, aya) for the other skeletons */
    int held_parts[2];
} Layout;

typedef struct {
    PeImpMd src;
    PeImpMap mp;
    PeImpCorr corr;
    int used;
} AltSource;

typedef struct {
    const Pe1NpcSpec *spec;
    PeImpBuf aya_blob;
    PeImpMd aya;
    uint32_t aya_off;
    uint8_t aya_group;             /* the model record's byte 11: write_blob's "trailing" */
    int aya_idle[MAXP][3], naya_idle;
    int32_t aya_row_of_slot[256];  /* aya_rows: {slot: off}, the last record wins; -1 none */
    PeImpMd md;                    /* the character */
    int idle[MAXP][3], nidle;
    PeImpMap mp;
    PeImpCorr corr;
    uint8_t straight[MAXP];
    AltSource alt[2];              /* bank 10 (image 18, evening dress) and 11 (image 19, long dress) */
    uint8_t gown_legs[MAXP];
    int gown;
    double follow, ratio;
    Layout L;
} Ctx;

static int layout_init(Layout *L, const PeImpMd *aya, const PeImpMd *md, const PeImpMap *mp, char *why, size_t why_size) {
    memset(L, 0, sizeof *L);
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

static void const_angle(const Ctx *c, int s, int out[3]) {
    if (c->straight[s] || s >= c->nidle) out[0] = out[1] = out[2] = 0;
    else memcpy(out, c->idle[s], sizeof(int[3]));
}

/* piece(s): (rotation, translation) of skin part s in its skin parent's frame */
static void piece(const Ctx *c, int s, PeM3 r, double tr[3]) {
    int a[3];
    const_angle(c, s, a);
    pe_imp_rot_yxz(a, r);
    tr[0] = 0, tr[1] = 0, tr[2] = (double)c->md.ptab[s].tz;
}

/* to_owner(e): piece e's frame to its owner's frame */
static int to_owner(const Ctx *c, int e, PeM3 Rm, double t[3]) {
    int x = e, guard = 0;
    memcpy(Rm, I3, sizeof(PeM3));
    t[0] = t[1] = t[2] = 0;
    while (x != c->L.owner[e]) {
        PeM3 r, nr;
        double tr[3], v[3];
        if (x < 0 || x >= c->md.parts || ++guard > MAXP) return -1;
        piece(c, x, r, tr);
        pe_imp_mm(r, Rm, nr);
        memcpy(Rm, nr, sizeof nr);
        pe_imp_mv(r, t, v);
        for (int i = 0; i < 3; i++) t[i] = v[i] + tr[i];
        x = c->L.skin_parent[x];
    }
    return 0;
}

static int32_t joint_tz(const Ctx *c, int s) {
    double vec[3] = {0, 0, (double)c->md.ptab[s].tz};
    for (int i = 0; i < c->L.nvia[s]; i++) {
        PeM3 r;
        double tr[3], v[3];
        piece(c, c->L.via[s][i], r, tr);
        pe_imp_mv(r, vec, v);
        for (int k = 0; k < 3; k++) vec[k] = v[k] + tr[k];
    }
    if (fabs(vec[0]) > 2 || fabs(vec[1]) > 2)                 /* a bent folded piece: the length on z */
        return (int32_t)nearbyint(copysign(sqrt(((0.0 + vec[0] * vec[0]) + vec[1] * vec[1]) + vec[2] * vec[2]),
                                           vec[2] != 0 ? vec[2] : 1));
    return (int32_t)nearbyint(vec[2]);
}

/* held_angles: a row of another Aya skeleton as angles indexed like the jacket's */
static void held_angles(const Ctx *c, int which, const int (*ang)[3], int nang, int (*out)[3]) {
    const PeImpMap *m = &c->L.held[which];
    for (int a = 0; a < c->L.n; a++) {
        if (m->map[a] >= 0 && m->map[a] < nang) memcpy(out[a], ang[m->map[a]], sizeof(int[3]));
        else if (a < c->naya_idle) memcpy(out[a], c->aya_idle[a], sizeof(int[3]));
        else out[a][0] = out[a][1] = out[a][2] = 0;
    }
}

static void layout_angles(const Ctx *c, const int (*skin)[3], const int (*aya_ang)[3], int naya, int (*out)[3]) {
    const Layout *L = &c->L;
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
                to_yxz(Rm, out[a]);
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

/* AyaLayout.model: Aya's part table and tree, vertices regrouped per part. */
static int layout_model(const Ctx *c, const uint8_t *raw, uint32_t rawn, PeImpBuf *res, char *why, size_t why_size) {
    const Layout *L = &c->L;
    const PeImpMd *aya = &c->aya;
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
                    if (to_owner(c, e, Rm, t)) { SAY("a folded piece has no owner"); goto done; }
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
                wr32(row + 8, (uint32_t)joint_tz(c, s));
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

/* skin_collision.movement_radius_offset */
static int movement_radius_at(const uint8_t *m, uint64_t size, uint64_t off, uint64_t *at) {
    uint64_t parts, verts, packets = 0, section;
    if (off + 28 > size) return -1;
    parts = m[off + 2], verts = rd16(m + off + 6);
    for (int k = 0; k < 4; k++) packets += rd16(m + off + 8 + 2 * k);
    section = off + 28 + 12 * parts + 12 * verts + 12 * packets;
    if (!parts || section + 16 > size) return -1;
    *at = section + 6;
    return 0;
}

/* ---- loading ---- */

static void ctx_free(Ctx *c) {
    pe_imp_buf_free(&c->aya_blob);
    pe_imp_md_free(&c->aya);
    pe_imp_md_free(&c->md);
    for (int i = 0; i < 2; i++) pe_imp_md_free(&c->alt[i].src);
}

/* Aya: her bundle, model, rows by slot and idle (row 0x15, frame 0). Takes the blob. */
static int load_aya(Ctx *c, PeImpBuf *blob, char *why, size_t why_size) {
    PeImpRec *recs = NULL;
    int n;
    PeImpFrame f;
    c->aya_blob = *blob, blob->b = NULL, blob->n = 0;
    for (int s = 0; s < 256; s++) c->aya_row_of_slot[s] = -1;
    n = pe_imp_records(&c->aya_blob, 0x0C, &recs);
    if (n < 1) { free(recs); SAY("Aya's bundle can't be read"); return -1; }
    c->aya_off = recs[0].off, c->aya_group = recs[0].group;
    free(recs);
    if (pe_imp_md_decode(&c->aya_blob, c->aya_off, &c->aya)) { SAY("Aya's model can't be read"); return -1; }
    n = pe_imp_records(&c->aya_blob, 0x10, &recs);
    if (n < 0) { SAY("Aya's rows can't be read"); return -1; }
    for (int i = 0; i < n; i++) c->aya_row_of_slot[recs[i].slot] = (int32_t)recs[i].off;
    free(recs);
    if (c->aya_row_of_slot[IDLE_ROW] < 0 || pe_imp_anim_frame(&c->aya_blob, (uint32_t)c->aya_row_of_slot[IDLE_ROW], 0, &f)) {
        SAY("Aya's idle row can't be read");
        return -1;
    }
    memcpy(c->aya_idle, f.ang, sizeof f.ang), c->naya_idle = f.n;
    return 0;
}

/* The character's model and idle from the room data (copy of the model bytes in *raw, relocated). */
static int load_character(Ctx *c, const PeImpBuf *room, Pe1NpcModel *m, uint8_t **raw, uint32_t *need,
                          char *why, size_t why_size) {
    int r = pe1_layout_find_model(room, (unsigned)c->spec->slot, m, need, why, why_size);
    if (r != 1) return r;
    if (pe_imp_md_decode(room, m->off, &c->md)) { SAY("the character model can't be read"); return 0; }
    if (!(*raw = malloc(m->end ? m->end : 1))) { SAY("out of memory"); return 0; }
    memcpy(*raw, room->b + m->off, m->end);
    pe1_layout_relocate(*raw, m, &c->md);
    return 1;
}

static int load_idle(Ctx *c, const PeImpBuf *room) {
    PeImpRec *recs = NULL;
    const int n = pe_imp_records(room, 0x10, &recs);
    int best = -1;
    PeImpFrame f;
    if (n < 0) return -1;                                  /* build() raises here */
    for (int i = 0; i < n; i++) {                          /* sorted((slot, off)) of group == slot: the first */
        if (recs[i].group != (unsigned)c->spec->slot) continue;
        if (best < 0 || recs[i].slot < recs[best].slot || (recs[i].slot == recs[best].slot && recs[i].off < recs[best].off))
            best = i;
    }
    if (best >= 0) {
        const int bad = pe_imp_anim_frame(room, recs[best].off, 0, &f);
        free(recs);
        if (bad) return -1;
        memcpy(c->idle, f.ang, sizeof f.ang), c->nidle = f.n;
        return 0;
    }
    free(recs);
    memset(c->idle, 0, sizeof c->idle), c->nidle = c->md.parts;
    return 0;
}

static double leg_length(const PeImpMd *md) {
    PeImpChain ch[CH_COUNT];
    long long sum = 0;
    if (pe_imp_chains(md, ch)) return 1;
    for (int i = 0; i < ch[CH_LEGA].n; i++) sum += llabs((long long)md->ptab[ch[CH_LEGA].p[i]].tz);
    return sum ? (double)sum : 1;
}

/* gown_legs: skin parts mapped onto a part below Aya's pelvis (20) */
static void gown_legs(const PeImpMd *aya, const PeImpMap *mp, uint8_t legs[MAXP]) {
    int par[MAXP];
    memset(legs, 0, MAXP);
    if (pe_imp_parents(aya, par)) return;
    for (int s = 0; s < MAXP; s++) {
        int a = mp->map[s], p;
        if (a < 0 || a >= MAXP) continue;
        p = par[a];
        while (p >= 0) {
            if (p == 20) { legs[s] = 1; break; }
            p = par[p];
        }
    }
}

/* alt_sources: the evening dress (image 18) and long dress (image 19) skeletons */
static int load_alt_sources(Ctx *c, PeImpPe *pe, char *why, size_t why_size) {
    for (int i = 0; i < 2; i++) {
        AltSource *a = &c->alt[i];
        PeImpBuf b;
        PeImpRec *recs = NULL;
        int n, idle_off = -1, nidle;
        int idle[MAXP][3];
        PeImpFrame f;
        if (pe_imp_pe_image(pe, 10 + i + 8, &b)) { SAY("Aya's dress bundles can't be read"); return -1; }
        n = pe_imp_records(&b, 0x0C, &recs);
        if (n < 1 || pe_imp_md_decode(&b, recs[0].off, &a->src)) { free(recs); pe_imp_buf_free(&b); SAY("Aya's dress models can't be read"); return -1; }
        free(recs), recs = NULL;
        n = pe_imp_records(&b, 0x10, &recs);
        if (n < 0) { pe_imp_buf_free(&b); SAY("Aya's dress rows can't be read"); return -1; }
        for (int k = 0; k < n; k++) if (recs[k].slot == IDLE_ROW) idle_off = (int)recs[k].off;
        free(recs);
        if (idle_off >= 0) {
            if (pe_imp_anim_frame(&b, (uint32_t)idle_off, 0, &f)) { pe_imp_buf_free(&b); SAY("Aya's dress rows can't be read"); return -1; }
            memcpy(idle, f.ang, sizeof f.ang), nidle = f.n;
        } else {
            memset(idle, 0, sizeof idle), nidle = a->src.parts;
        }
        pe_imp_buf_free(&b);
        if (pe_imp_semantic_mapping(&a->src, &c->md, &a->mp)) { SAY("Aya's dress skeletons can't be mapped"); return -1; }
        pe_imp_shoulder_deltas(&a->src, &c->md, &a->mp, (const int (*)[3])idle, nidle, (const int (*)[3])c->idle, c->nidle, &a->corr);
        a->used = 1;
    }
    /* ALT_SOURCES is keyed by part count: a later skeleton with the same count replaces the earlier */
    if (c->alt[0].used && c->alt[1].used && c->alt[0].src.parts == c->alt[1].src.parts) c->alt[0].used = 0;
    for (int i = 0; i < 2; i++) {
        c->L.held_parts[i] = c->alt[i].src.parts;
        if (pe_imp_semantic_mapping(&c->alt[i].src, &c->aya, &c->L.held[i])) { SAY("Aya's dress skeletons can't be mapped"); return -1; }
    }
    return 0;
}

/* ---- rows ---- */

static int retarget_row(const Ctx *c, const PeImpBuf *blob, uint32_t off, PeImpBuf *out) {
    const int n = c->L.n;
    int frames, parts, which = -1, rc = -1;
    uint16_t hit[4];
    double (*tr)[3] = NULL;
    int (*ang)[3] = NULL;
    if ((uint64_t)off + 12 > blob->n) return -1;
    frames = blob->b[off + 2] ? blob->b[off + 2] : 1;
    for (int k = 0; k < 4; k++) hit[k] = rd16(blob->b + off + 4 + 2 * k);
    parts = blob->b[off + 1] + 1;
    if (parts != c->aya.parts)
        for (int i = 0; i < 2; i++) if (c->alt[i].used && c->alt[i].src.parts == parts) which = i;
    tr = malloc((size_t)frames * sizeof *tr);
    ang = malloc((size_t)frames * (size_t)n * sizeof *ang);
    if (!tr || !ang) goto done;
    for (int f = 0; f < frames; f++) {
        PeImpFrame fr;
        int skin[MAXP][3], held[MAXP][3];
        const PeImpMd *src = which < 0 ? &c->aya : &c->alt[which].src;
        const PeImpMap *smp = which < 0 ? &c->mp : &c->alt[which].mp;
        const PeImpCorr *scorr = which < 0 ? &c->corr : &c->alt[which].corr;
        if (pe_imp_anim_frame(blob, off, f, &fr)) goto done;
        retarget_world(src, (const int (*)[3])fr.ang, fr.n, &c->md, smp, (const int (*)[3])c->idle, c->nidle, scorr,
                       c->straight, skin);
        if (c->gown)
            for (int s = 0; s < c->md.parts; s++)
                if (c->gown_legs[s] && s < c->nidle) damp_angle(skin[s], c->idle[s], c->follow, skin[s]);
        if (which < 0) {
            layout_angles(c, (const int (*)[3])skin, (const int (*)[3])fr.ang, fr.n, ang + (size_t)f * n);
        } else {
            held_angles(c, which, (const int (*)[3])fr.ang, fr.n, held);
            layout_angles(c, (const int (*)[3])skin, (const int (*)[3])held, n, ang + (size_t)f * n);
        }
        for (int k = 0; k < 3; k++) tr[f][k] = (double)fr.tr[k] * c->ratio;
    }
    rc = pe_imp_encode_row(frames, (const double (*)[3])tr, (const int (*)[3])ang, n, hit, out);
done:
    free(tr), free(ang);
    return rc;
}

/* rows of a blob, retargeted, as write_blob row entries */
typedef struct { PeImpBuf *rows; PeImpBlobRow *br; int n; } Rows;

static void rows_free(Rows *r) {
    for (int i = 0; r->rows && i < r->n; i++) pe_imp_buf_free(&r->rows[i]);
    free(r->rows), free(r->br);
    memset(r, 0, sizeof *r);
}

static int rows_add(Rows *r, int cap, const Ctx *c, const PeImpBuf *blob, uint32_t off, uint8_t id) {
    if (!r->rows) {
        r->rows = calloc((size_t)(cap ? cap : 1), sizeof *r->rows);
        r->br = calloc((size_t)(cap ? cap : 1), sizeof *r->br);
        if (!r->rows || !r->br) return -1;
    }
    if (retarget_row(c, blob, off, &r->rows[r->n])) return -1;
    r->br[r->n].raw = r->rows[r->n].b, r->br[r->n].n = r->rows[r->n].n, r->br[r->n].id = id;
    r->n++;
    return 0;
}

static int u32_cmp(const void *a, const void *b) {
    const uint32_t x = *(const uint32_t *)a, y = *(const uint32_t *)b;
    return x < y ? -1 : x > y;
}
static int fp_cmp(const void *a, const void *b) {
    const uint32_t x = ((const PeImpRoomRow *)a)->fp, y = ((const PeImpRoomRow *)b)->fp;
    return x < y ? -1 : x > y;
}

/* with_bundle_rows: the long dress bundle's room-slot rows (24 and up) added where new */
static int with_bundle_rows(PeImpPe *pe, PeImpRoomRow **rows, int *count) {
    PeImpBuf b;
    PeImpRec *recs = NULL;
    uint32_t *offs = NULL;
    int n, no = 0, rc = -1;
    if (pe_imp_pe_image(pe, 19, &b)) return -1;
    n = pe_imp_records(&b, 0x10, &recs);
    if (n < 0 || !(offs = malloc((size_t)(n + 1) * sizeof *offs))) goto done;
    for (int i = 0; i < n; i++) offs[no++] = recs[i].off;
    qsort(offs, (size_t)no, sizeof *offs, u32_cmp);
    {
        int u = 0;
        for (int i = 0; i < no; i++) if (!u || offs[u - 1] != offs[i]) offs[u++] = offs[i];
        offs[u++] = b.n, no = u;
    }
    for (int i = 0; i < n; i++) {
        uint32_t o = recs[i].off, next = 0, len, fp;
        int found = 0, dup = 0;
        if (recs[i].slot < 24) continue;
        for (int k = 0; k < no; k++) if (offs[k] > o) { next = offs[k], found = 1; break; }
        if (!found || next > b.n) goto done;                   /* next() / slicing past the end: raises */
        if (pe_imp_row_length(b.b + o, next - o, 0, &len)) goto done;
        if (len > next - o) len = next - o;
        fp = pe_imp_fingerprint(b.b + o, len);
        for (int k = 0; k < *count; k++) if ((*rows)[k].fp == fp) { dup = 1; break; }
        if (dup) continue;                                     /* setdefault: what is there stays */
        {
            PeImpRoomRow *g = realloc(*rows, (size_t)(*count + 1) * sizeof *g);
            if (!g) goto done;
            *rows = g;
            g[*count].fp = fp;
            g[*count].data.n = len;
            if (!(g[*count].data.b = malloc(len ? len : 1))) goto done;
            memcpy(g[*count].data.b, b.b + o, len);
            (*count)++;
        }
    }
    if (*count) qsort(*rows, (size_t)*count, sizeof **rows, fp_cmp);
    rc = 0;
done:
    free(offs), free(recs);
    pe_imp_buf_free(&b);
    return rc;
}

/* write_room_rows: 'PERR', count, {fingerprint, offset, size} per row, then the rows */
static int room_rows_file(const Ctx *c, PeImpPe *pe, const PeImpProgress *progress, PeImpBuf *out) {
    PeImpRoomRow *rows = NULL;
    int count = 0, rc = -1;
    uint8_t *o = NULL;
    size_t used, cap;
    if (pe_imp_room_player_rows(pe, &rows, &count, progress)) return -1;
    if (with_bundle_rows(pe, &rows, &count)) goto done;
    used = 8 + 12 * (size_t)count, cap = used + 4096;
    if (!(o = calloc(1, cap))) goto done;
    memcpy(o, "PERR", 4), wr32(o + 4, (uint32_t)count);
    for (int i = 0; i < count; i++) {
        PeImpBuf row;
        if (i % 64 == 0) PE_IMP_PROGRESS(progress, "room animations", i, count);
        if (retarget_row(c, &rows[i].data, 0, &row)) goto done;
        if (used + row.n + 4 > cap) {
            size_t ncap = (used + row.n + 4) * 2;
            uint8_t *g = realloc(o, ncap);
            if (!g) { pe_imp_buf_free(&row); goto done; }
            memset(g + cap, 0, ncap - cap);
            o = g, cap = ncap;
        }
        wr32(o + 8 + 12 * i, rows[i].fp), wr32(o + 12 + 12 * i, (uint32_t)used), wr32(o + 16 + 12 * i, row.n);
        memcpy(o + used, row.b, row.n);
        used += row.n;
        while (used % 4) o[used++] = 0;
        pe_imp_buf_free(&row);
    }
    out->b = o, out->n = (uint32_t)used, o = NULL;
    rc = 0;
done:
    free(o);
    pe_imp_room_rows_free(rows, count);
    return rc;
}

/* texture.bin: Aya's entry-15 blob with the image and palette pixels replaced in place */
static int patch_texture(PeImpBuf *tex, const uint16_t image[64 * 255], const uint16_t pal[512]) {
    uint32_t td, tdesc, tat;
    if (tex->n < 8) return -1;
    td = rd32(tex->b + 4);
    if ((uint64_t)td + 0x2C > tex->n) return -1;
    tdesc = rd32(tex->b + td + 0x28), tat = tdesc & 0x3FFFFFu;
    for (uint32_t i = 0; i < tdesc >> 22; i++) {
        const uint64_t r = (uint64_t)tat + 20ull * i;
        uint32_t src, rect, sec, rect2, x, y, w, h;
        if (r + 20 > tex->n) return -1;
        src = rd32(tex->b + r + 4), rect = rd32(tex->b + r + 8), sec = rd32(tex->b + r + 12), rect2 = rd32(tex->b + r + 16);
        x = (rect >> 10) & 0x7FF, y = rect >> 21, w = rect & 0x3FF, h = (src >> 24) ? (src >> 24) : 256;
        if ((x == 960 && y == 256 && w == 64) || (x == 0 && y == 448 && w == 256)) {
            const uint16_t *from = x == 960 ? image : pal;
            const uint64_t avail = x == 960 ? 64 * 255 : 512, count = (uint64_t)w * h < avail ? (uint64_t)w * h : avail;
            const uint64_t o = src & 0xFFFFFF;
            if (o + 2 * count > tex->n) return -1;              /* pack_into raises */
            for (uint64_t k = 0; k < count; k++) wr16(tex->b + o + 2 * k, from[k]);
        }
        if (sec & 0xFFFFFF) {
            const uint32_t x2 = (rect2 >> 10) & 0x7FF, y2 = rect2 >> 21, w2 = rect2 & 0x3FF, h2 = sec >> 24;
            if (x2 == 0 && y2 == 448 && w2 == 256) {
                const uint64_t count = (uint64_t)w2 * h2 < 512 ? (uint64_t)w2 * h2 : 512;
                const uint64_t o = (uint64_t)(src & 0xFFFFFF) + (sec & 0xFFFFFF);
                if (o + 2 * count > tex->n) return -1;
                for (uint64_t k = 0; k < count; k++) wr16(tex->b + o + 2 * k, pal[k]);
            }
        }
    }
    return 0;
}

/* ---- the checks and the build ---- */

/* Everything build() decides before it retargets: shared by the check and the build. */
static int prepare(Ctx *c, const PeImpBuf *room, Pe1NpcModel *m, uint8_t **raw, Pe1TexScan *scan, uint32_t *need,
                   char *why, size_t why_size) {
    const int r = load_character(c, room, m, raw, need, why, why_size);
    if (r != 1) return r;
    if (pe1_layout_scan_texture(*raw, m, &c->md, scan, why, why_size) != 1) return 0;
    if (pe_imp_semantic_mapping(&c->aya, &c->md, &c->mp)) { SAY("the character's skeleton is not a body Aya's moves fit"); return 0; }
    if (layout_init(&c->L, &c->aya, &c->md, &c->mp, why, why_size)) return 0;
    return 1;
}

int pe1_npc_skin_check(const PeImpBuf *aya_bundle, const PeImpBuf *room, const Pe1NpcSpec *spec, uint32_t *need,
                       char *why, size_t why_size) {
    Ctx *c = calloc(1, sizeof *c);
    PeImpBuf copy = {0};
    Pe1NpcModel m;
    Pe1TexScan scan;
    uint8_t *raw = NULL;
    int r = 0;
    if (need) *need = 0;
    if (!c || !(copy.b = malloc(aya_bundle->n ? aya_bundle->n : 1))) { free(c); SAY("out of memory"); return 0; }
    memcpy(copy.b, aya_bundle->b, aya_bundle->n), copy.n = aya_bundle->n;
    c->spec = spec;
    if (!load_aya(c, &copy, why, why_size)) r = prepare(c, room, &m, &raw, &scan, need, why, why_size);
    free(raw);
    ctx_free(c);
    free(c);
    return r;
}

int pe1_npc_skin_build(PeImpPe *pe, const Pe1NpcSpec *spec, const PeImpProgress *progress, PeSkinOut *out,
                       char *why, size_t why_size) {
    Ctx *c = calloc(1, sizeof *c);
    PeImpBuf blob = {0}, room = {0}, runs[2] = {{0}}, model = {0}, tex = {0};
    Pe1NpcModel m;
    Pe1TexScan scan;
    uint8_t *raw = NULL;
    uint16_t *vram = NULL, image[64 * 255], pal[512];
    uint64_t rad_at;
    int16_t radius;
    Rows rows = {0};
    int rc = -1;
    memset(out, 0, sizeof *out);
    if (!c) { SAY("out of memory"); return -1; }
    c->spec = spec;
#define FAIL(...) do { SAY(__VA_ARGS__); goto done; } while (0)
    PE_IMP_PROGRESS(progress, "reading the character", 0, 4);
    if (pe_imp_pe_image(pe, AYA_BUNDLE, &blob)) FAIL("Aya's bundle can't be read from disc 1");
    if (load_aya(c, &blob, why, why_size)) goto done;
    if (pe_imp_pe_room(pe, spec->map, spec->disc, &room)) FAIL("room %d can't be read from disc %d", spec->map, spec->disc);
    if (!(vram = calloc(VRAM_WORDS, sizeof *vram))) FAIL("out of memory");
    for (int w = 0; w < 2; w++) {                                     /* room_vram */
        if (pe_imp_pe_room_texture(pe, spec->map, spec->disc, w, &runs[w])) FAIL("room %d's textures can't be read", spec->map);
        if (runs[w].n) pe1_layout_upload_tims(vram, &runs[w]);
    }
    {
        uint32_t need;
        if (prepare(c, &room, &m, &raw, &scan, &need, why, why_size) != 1) {
            if (need) SAY("room %d is cut short", spec->map);
            goto done;
        }
    }
    if (load_idle(c, &room)) FAIL("the character's animations can't be read");
    pe_imp_straight_parts(&c->md, c->straight);
    pe_imp_shoulder_deltas(&c->aya, &c->md, &c->mp, (const int (*)[3])c->aya_idle, c->naya_idle,
                           (const int (*)[3])c->idle, c->nidle, &c->corr);
    if (load_alt_sources(c, pe, why, why_size)) goto done;
    if (spec->gown_follow > 0) c->gown = 1, c->follow = spec->gown_follow, gown_legs(&c->aya, &c->mp, c->gown_legs);
    c->ratio = leg_length(&c->md) / leg_length(&c->aya);

    /* the model, its texture moved to the player's slot and its parts to Aya's */
    pe1_layout_copy_texture(vram, &scan, image, pal);
    pe1_layout_retarget_uvs(raw, &m, &c->md, &scan);
    if (layout_model(c, raw, m.end, &model, why, why_size)) goto done;
    if (movement_radius_at(c->aya_blob.b, c->aya_blob.n, c->aya_off, &rad_at)) FAIL("Aya's model can't be read");
    radius = (int16_t)rd16(c->aya_blob.b + rad_at);
    if (radius <= 0 || movement_radius_at(model.b, model.n, 0, &rad_at)) FAIL("the character model can't be read back");
    wr16(model.b + rad_at, (uint16_t)radius);

    PE_IMP_PROGRESS(progress, "retargeting Aya's moves", 1, 4);
    for (int s = 0; s < 256; s++) {                                   /* sorted(aya_rows.items()) */
        if (c->aya_row_of_slot[s] < 0) continue;
        if (rows_add(&rows, 256, c, &c->aya_blob, (uint32_t)c->aya_row_of_slot[s], (uint8_t)s)) FAIL("one of Aya's moves can't be retargeted");
    }
    {
        PeImpBlobModel bm = {model.b, model.n, 0, c->aya_group};
        if (pe_imp_write_blob(&bm, 1, rows.br, rows.n, &out->model)) FAIL("out of memory");
    }
    rows_free(&rows);
    for (int d = 0; d < 8; d++) {
        PeImpBuf db;
        PeImpRec *recs = NULL;
        int n, bad = 0;
        if (pe_imp_pe_image(pe, 0x16 + 8 + d + 1, &db)) FAIL("day %d's moves can't be read", d + 1);
        n = pe_imp_records(&db, 0x10, &recs);
        bad = n < 0;
        for (int i = 0; !bad && i < n; i++) bad = rows_add(&rows, n, c, &db, recs[i].off, recs[i].slot) != 0;
        if (!bad) bad = pe_imp_write_blob(NULL, 0, rows.br, rows.n, &out->day[d]) != 0;
        rows_free(&rows);
        free(recs);
        pe_imp_buf_free(&db);
        if (bad) FAIL("day %d's moves can't be retargeted", d + 1);
    }
    PE_IMP_PROGRESS(progress, "retargeting the room animations", 2, 4);
    if (room_rows_file(c, pe, progress, &out->rooms)) FAIL("the room animations can't be retargeted");

    PE_IMP_PROGRESS(progress, "writing the texture", 3, 4);
    if (pe_imp_pe_image(pe, AYA_TEXTURE, &tex) || patch_texture(&tex, image, pal)) FAIL("Aya's texture can't be rewritten");
    out->texture = tex, tex.b = NULL, tex.n = 0;

    out->meta.n = c->gown ? 12 : 8;                                   /* PEMT, the gun part, GWN1 */
    if (!(out->meta.b = malloc(out->meta.n))) FAIL("out of memory");
    memcpy(out->meta.b, "PEMT", 4), wr32(out->meta.b + 4, 0x12);
    if (c->gown) memcpy(out->meta.b + 8, "GWN1", 4);
    out->room_rows = (int)rd32(out->rooms.b + 4);
    out->vertices = (int)rd16(model.b + 6);
    out->quads = c->md.pk[0], out->tris = c->md.pk[1], out->groups = scan.ncluts;
    snprintf(out->log, sizeof out->log, "%s: %d parts -> %d, %d room animations", spec->name ? spec->name : "skin",
             c->md.parts, c->L.n, out->room_rows);
    rc = 0;
done:
#undef FAIL
    if (rc) pe_skin_files_free(out);
    rows_free(&rows);
    pe_imp_buf_free(&blob), pe_imp_buf_free(&room), pe_imp_buf_free(&runs[0]), pe_imp_buf_free(&runs[1]);
    pe_imp_buf_free(&model), pe_imp_buf_free(&tex);
    free(raw), free(vram);
    ctx_free(c);
    free(c);
    return rc;
}
