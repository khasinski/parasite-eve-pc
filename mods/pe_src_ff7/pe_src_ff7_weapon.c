/* Final Fantasy VII (PS1) party weapons, read from their owners' battle models (ENEMY6/<NAME>.LZS,
 * after LZS). Read only. pe_src_ff7_model.c reads the person in the same file; this reader reads
 * the weapons that ride along with them.
 *
 * Where they are. A battle model's sections are the skeleton, the settings, the animations, the
 * face's TIM, then the weapons. The game picks weapon w (0-15) as one of the last 16 sections
 * (ff7-decomp, BattleLoadPlayerModel), so the weapons are the sections after the TIM that are
 * also among the last 16. The Qhimm/FFRTT wiki ("FF7/Battle model format (PSX)") says they are
 * laid out as the first section, a skeleton with its meshes, and drawn only in colour; ff7-decomp
 * starts them with a bone count (BattleGetWeaponBoneNumAndInitBones). On the USA disc every one is
 * the root form below. All three are read:
 *   root      u32 0 (no bones under the root), u16 0, s16 length, u32 12, then the mesh at 12
 *   skeleton  u32 bones (1..8), 8 bytes, per bone u16 parent (1-based, 0 the root), s16 length,
 *             u32 mesh offset (from the section's start, 0: none); meshes as the body's
 *   mesh      a lone mesh as the body's (u32 vertex bytes, ...), in the hand bone's frame
 * A mesh is u32 vertex bytes, vertices (s16 x y z, pad), then four lists, each u16 count and u16
 * flags: textured triangles (16 B), textured quads (20 B), colour triangles (20 B: u16 index x 8
 * [4], RGB+code x 3) and colour quads (24 B: [4], RGB+code x 4). Weapons are meant to have no
 * textured faces; any that turn up are drawn grey. Bones sit at their parent's end, the parent's
 * length along its z, with no turn: the weapon is stored straight.
 *
 * Which owners. The seven people the body reader reads, by file: CLOUD, BARRETT, TIFA, EARITH,
 * YUFI, VINSENT and CID. HICLOUD (the same weapons again), BARRETT2-4 and VINSENT2-3 (the same file
 * but for the animations), Red XIII, Cait Sith and the enemies are passed over.
 *
 * The neutral frame (pe_imp_weapon.h) is found from the shape, not read: the disc says nothing of
 * how a weapon sits in the hand beyond that its origin is the hand bone's. The longest way through
 * it (its principal axis) is the barrel or blade, pointing at whichever end reaches farther from
 * the hand. A gun and a worn weapon are held at the hand bone's origin; a sword, staff, spear or
 * shuriken where its axis passes the hand. Its top is the side its bulk lies to across the axis
 * (a pistol's barrel above its handle), or, when that is too small to tell, the second longest
 * way through it. Every weapon is read at the scale its owner's body is (BATTLE_SCALE), then
 * scaled once more so its owner stands FF7_WEAPON_HEIGHT, the height its describe gives. All of
 * this wants checking against the disc. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pe_imp.h"
#include "pe_imp_weapon.h"
#include "pe_src_ff7.h"

#define BATTLE_SCALE 3.0                 /* as pe_src_ff7_model.c's */
#define SLOTS 16
#define W_BONES_MAX 8
#define W_VERTS_MAX 2048
#define W_SECTIONS_MAX 1024

typedef struct { const uint8_t *b; uint32_t size; } Buf;
static int ok(const Buf *x, uint64_t at, uint64_t len) { return at <= x->size && len <= x->size - at; }
static unsigned u16at(const Buf *x, uint32_t at) { return x->b[at] | x->b[at + 1] << 8; }
static uint32_t u32at(const Buf *x, uint32_t at) { return u16at(x, at) | (uint32_t)u16at(x, at + 2) << 16; }
static int16_t s16at(const Buf *x, uint32_t at) { return (int16_t)u16at(x, at); }

/* ---- the owners ---- */
#define GUN PE_IMP_WEAPON_GUN
#define MELEE PE_IMP_WEAPON_MELEE
#define HELD PE_IMP_WEAPON_GRIPPED
#define WORN (PE_IMP_WEAPON_GRIPPED | PE_IMP_WEAPON_WORN)
static const struct {
    const char *file, *id, *name;
    uint8_t uses, traits, on_axis;       /* on_axis: held where its axis passes the hand */
} k_owners[] = {
    {"CLOUD", "cloud", "Cloud", MELEE, HELD, 1},             /* swords */
    {"BARRETT", "barret", "Barret", GUN, WORN, 0},           /* gun-arms, in place of his right forearm */
    {"TIFA", "tifa", "Tifa", MELEE, WORN, 0},                /* gloves */
    {"EARITH", "aerith", "Aerith", MELEE, HELD, 1},          /* staves */
    {"YUFI", "yuffie", "Yuffie", MELEE, HELD, 1},            /* shuriken */
    {"VINSENT", "vincent", "Vincent", GUN, HELD, 0},         /* guns */
    {"CID", "cid", "Cid", MELEE, HELD, 1},                   /* spears */
};
#define OWNERS ((int)(sizeof k_owners / sizeof k_owners[0]))

/* The owner whose file this is ("ENEMY6/CLOUD.LZS": Cloud), or -1. */
static int owner_of_file(const char *path) {
    const char *f = strrchr(path, '/');
    f = f ? f + 1 : path;
    for (int i = 0; i < OWNERS; i++) {
        size_t l = strlen(k_owners[i].file);
        if (!strncmp(f, k_owners[i].file, l) && f[l] == '.') return i;
    }
    return -1;
}

/* ---- one weapon section into a Model ---- */
typedef struct { double v[4][3]; uint8_t rgb[4][3]; int corners; } WFace;
typedef struct {
    double (*pt)[3];
    int pts;
    WFace *f;
    int faces, cap;
} Gather;

/* The mesh at `at` (its end at most `end`), its vertices moved `z` along z. 0, or -1. */
static int mesh_read(const Buf *x, uint32_t at, uint32_t end, double z, Gather *g, char *why, size_t n) {
    if (!ok(x, at, 4) || end > x->size) { snprintf(why, n, "FF7 weapon: a mesh out of place"); return -1; }
    const uint32_t vbytes = u32at(x, at), nv = vbytes / 8, vat = at + 4;
    if (vbytes % 8 || !nv || nv > (uint32_t)(W_VERTS_MAX - g->pts) || (uint64_t)vat + vbytes > end) {
        snprintf(why, n, "FF7 weapon: %u vertex bytes", (unsigned)vbytes);
        return -1;
    }
    const int first = g->pts;
    for (uint32_t v = 0; v < nv; v++, g->pts++) {
        g->pt[g->pts][0] = s16at(x, vat + 8 * v);
        g->pt[g->pts][1] = s16at(x, vat + 8 * v + 2);
        g->pt[g->pts][2] = s16at(x, vat + 8 * v + 4) + z;
    }
    uint32_t q = vat + vbytes;
    static const uint32_t rec[4] = {16, 20, 20, 24};
    for (int kind = 0; kind < 4; kind++) {
        if (q + 4ull > end) { snprintf(why, n, "FF7 weapon: a mesh's faces cut short"); return -1; }
        const uint32_t count = u16at(x, q);
        q += 4;
        if (q + (uint64_t)count * rec[kind] > end) { snprintf(why, n, "FF7 weapon: a mesh's faces run past its section"); return -1; }
        for (uint32_t i = 0; i < count; i++, q += rec[kind]) {
            if (g->faces == g->cap) {
                int cap = g->cap ? g->cap * 2 : 64;
                WFace *f = realloc(g->f, (size_t)cap * sizeof *f);
                if (!f) { snprintf(why, n, "out of memory"); return -1; }
                g->f = f, g->cap = cap;
            }
            WFace *f = &g->f[g->faces];
            memset(f, 0, sizeof *f);
            f->corners = kind & 1 ? 4 : 3;
            for (int j = 0; j < f->corners; j++) {
                const uint32_t ix = u16at(x, q + 2 * (uint32_t)j);
                if (ix % 8 || ix / 8 >= nv) { snprintf(why, n, "FF7 weapon: a face points past its vertices"); return -1; }
                memcpy(f->v[j], g->pt[first + (int)(ix / 8)], sizeof f->v[j]);
                if (kind < 2) memset(f->rgb[j], 128, 3);                         /* textured: grey */
                else for (int c = 0; c < 3; c++) f->rgb[j][c] = x->b[q + 8 + 4 * (uint32_t)j + (uint32_t)c];
            }
            g->faces++;
        }
    }
    return 0;
}

/* Eigenvectors of a symmetric 3 x 3 (Jacobi): columns of `vec`, largest value first. */
static void eigen3(double a[3][3], double val[3], double vec[3][3]) {
    double v[3][3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
    for (int sweep = 0; sweep < 50; sweep++) {
        double off = fabs(a[0][1]) + fabs(a[0][2]) + fabs(a[1][2]);
        if (off < 1e-12) break;
        for (int p = 0; p < 2; p++)
            for (int q = p + 1; q < 3; q++) {
                if (fabs(a[p][q]) < 1e-15) continue;
                const double th = (a[q][q] - a[p][p]) / (2 * a[p][q]);
                const double t = (th >= 0 ? 1 : -1) / (fabs(th) + sqrt(th * th + 1));
                const double c = 1 / sqrt(t * t + 1), s = t * c;
                for (int k = 0; k < 3; k++) {                        /* a = J^T a J */
                    const double akp = a[k][p], akq = a[k][q];
                    a[k][p] = c * akp - s * akq, a[k][q] = s * akp + c * akq;
                }
                for (int k = 0; k < 3; k++) {
                    const double apk = a[p][k], aqk = a[q][k];
                    a[p][k] = c * apk - s * aqk, a[q][k] = s * apk + c * aqk;
                }
                for (int k = 0; k < 3; k++) {
                    const double vkp = v[k][p], vkq = v[k][q];
                    v[k][p] = c * vkp - s * vkq, v[k][q] = s * vkp + c * vkq;
                }
            }
    }
    int order[3] = {0, 1, 2};
    for (int i = 0; i < 3; i++)
        for (int j = i + 1; j < 3; j++)
            if (a[order[j]][order[j]] > a[order[i]][order[i]]) { int t = order[i]; order[i] = order[j], order[j] = t; }
    for (int i = 0; i < 3; i++) {
        val[i] = a[order[i]][order[i]];
        for (int k = 0; k < 3; k++) vec[k][i] = v[k][order[i]];
    }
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

/* The neutral frame's turn (rows: its x, y, z in the source's frame) and grip, from the shape. */
static int neutral_frame(const Gather *g, int on_axis, double rot[3][3], double grip[3]) {
    double mean[3] = {0, 0, 0}, cov[3][3] = {{0}}, val[3], vec[3][3];
    if (g->pts < 3) return -1;
    for (int i = 0; i < g->pts; i++) for (int c = 0; c < 3; c++) mean[c] += g->pt[i][c] / g->pts;
    for (int i = 0; i < g->pts; i++)
        for (int r = 0; r < 3; r++)
            for (int c = 0; c < 3; c++) cov[r][c] += (g->pt[i][r] - mean[r]) * (g->pt[i][c] - mean[c]) / g->pts;
    eigen3(cov, val, vec);
    if (!(val[0] > 1e-6)) return -1;
    double f[3] = {vec[0][0], vec[1][0], vec[2][0]}, second[3] = {vec[0][1], vec[1][1], vec[2][1]};
    /* forward: toward the end that reaches farther from the hand (the source's origin) */
    double far = 0, extent = 0;
    for (int i = 0; i < g->pts; i++) {
        const double d = dot(g->pt[i], f);
        if (fabs(d) > fabs(far)) far = d;
    }
    if (far < 0) for (int c = 0; c < 3; c++) f[c] = -f[c];
    if (!on_axis)                                        /* a gun is modelled square to the hand: its stock */
        for (int c = 0; c < 3; c++)                      /* only tilts the long way through it */
            if (fabs(f[c]) > 0.85) { for (int k = 0; k < 3; k++) f[k] = k == c ? (f[c] < 0 ? -1 : 1) : 0; break; }
    if (on_axis) {
        const double t = -dot(mean, f);                  /* the origin, onto the axis through the mean */
        for (int c = 0; c < 3; c++) grip[c] = mean[c] + t * f[c];
    } else {
        grip[0] = grip[1] = grip[2] = 0;
    }
    for (int i = 0; i < g->pts; i++) {
        double d[3];
        for (int c = 0; c < 3; c++) d[c] = g->pt[i][c] - grip[c];
        const double l = sqrt(dot(d, d));
        if (l > extent) extent = l;
    }
    /* up: where its bulk lies across the axis, else the second longest way through it. A gun's is the
     * source's own (y is down there): all 13 of Vincent's, seen in pictures. */
    double up[3] = {0, -extent, 0};
    if (on_axis || fabs(f[1]) > 0.85) for (int c = 0; c < 3; c++) up[c] = mean[c] - grip[c];
    const double along = dot(up, f);
    for (int c = 0; c < 3; c++) up[c] -= along * f[c];
    if (sqrt(dot(up, up)) < 0.02 * extent) {
        int big = 0;
        for (int c = 1; c < 3; c++) if (fabs(second[c]) > fabs(second[big])) big = c;
        for (int c = 0; c < 3; c++) up[c] = second[big] < 0 ? -second[c] : second[c];
        const double a = dot(up, f);
        for (int c = 0; c < 3; c++) up[c] -= a * f[c];
    }
    if (unit(f) || unit(up)) return -1;
    /* rows: z = -forward, y = -up (y is down), x = y cross z (a turn, never a mirror) */
    for (int c = 0; c < 3; c++) rot[2][c] = -f[c], rot[1][c] = -up[c];
    cross(rot[1], rot[2], rot[0]);
    return unit(rot[0]);
}

int ff7_weapon_mesh(const uint8_t *data, uint32_t size, double scale, int on_axis, PeImpModel *m, char *why, size_t n) {
    const Buf x = {data, size};
    Gather g;
    PeImpFace *tri = NULL, *quad = NULL;
    memset(&g, 0, sizeof g);
    memset(m, 0, sizeof *m);
    int rc = -1;
#define BAD(...) do { snprintf(why, n, __VA_ARGS__); goto out; } while (0)
    g.pt = malloc(W_VERTS_MAX * sizeof *g.pt);
    if (!g.pt) BAD("out of memory");
    if (!ok(&x, 0, 4)) { rc = -2; BAD("FF7 weapon: empty"); }
    const uint32_t first = u32at(&x, 0);
    if (first >= 1 && first <= W_BONES_MAX) {                            /* a skeleton with its meshes */
        const uint32_t bones = first, table = 12 + 8 * bones;
        if (!ok(&x, 0, table)) BAD("FF7 weapon: %u bones cut short", (unsigned)bones);
        double along[W_BONES_MAX];
        int length[W_BONES_MAX];
        for (uint32_t k = 0; k < bones; k++) {
            const uint32_t e = 12 + 8 * k, mesh = u32at(&x, e + 4);
            const int parent = (int)u16at(&x, e) - 1;
            length[k] = s16at(&x, e + 2);
            along[k] = parent >= 0 && parent < (int)k ? along[parent] + length[parent] : 0;   /* else a root */
            if (!mesh) continue;
            if (mesh < table || mesh >= size) BAD("FF7 weapon: bone %u's mesh out of place", (unsigned)k);
            if (mesh_read(&x, mesh, size, along[k], &g, why, n)) goto out;
        }
    } else if (!first && ok(&x, 0, 12) && u32at(&x, 8) == 12) {          /* the root alone, with the mesh */
        if (mesh_read(&x, 12, size, 0, &g, why, n)) goto out;
    } else if (first % 8 == 0 && first) {                               /* a lone mesh */
        if (mesh_read(&x, 0, size, 0, &g, why, n)) goto out;
    } else {
        rc = -2;
        BAD("FF7 weapon: not a mesh");
    }
    if (!g.faces) { rc = -2; BAD("FF7 weapon: no faces"); }
    double rot[3][3], grip[3];
    if (neutral_frame(&g, on_axis, rot, grip)) { rc = -2; BAD("FF7 weapon: too flat to tell which way it points"); }
    int tris = 0, quads = 0;
    for (int i = 0; i < g.faces; i++) g.f[i].corners == 4 ? quads++ : tris++;
    tri = tris ? calloc((size_t)tris, sizeof *tri) : NULL;
    quad = quads ? calloc((size_t)quads, sizeof *quad) : NULL;
    if ((tris && !tri) || (quads && !quad)) BAD("out of memory");
    tris = quads = 0;
    for (int i = 0; i < g.faces; i++) {
        const WFace *w = &g.f[i];
        PeImpFace *f = w->corners == 4 ? &quad[quads++] : &tri[tris++];
        double v[4][3];
        for (int j = 0; j < w->corners; j++) {
            double d[3];
            for (int c = 0; c < 3; c++) d[c] = w->v[j][c] - grip[c];
            for (int r = 0; r < 3; r++) {
                v[j][r] = dot(rot[r], d) * scale;
                if (v[j][r] < -32768 || v[j][r] > 32767) BAD("FF7 weapon: a vertex out of range");
                f->v[j][r] = (int16_t)lround(v[j][r]);
            }
            memcpy(f->rgb[j], w->rgb[j], 3);
        }
        double a[3], e[3], nrm[3];                      /* outward: as the body's (corners run the other way) */
        for (int c = 0; c < 3; c++) a[c] = v[2][c] - v[0][c], e[c] = v[1][c] - v[0][c];
        cross(a, e, nrm);
        const double len = sqrt(dot(nrm, nrm));
        for (int j = 0; j < w->corners; j++)
            for (int c = 0; c < 3; c++) f->n[j][c] = len > 0 ? (int16_t)lround(nrm[c] / len * 4096) : 0;
        f->page = PE_IMP_PAGE_COLOUR;
    }
    m->bones = m->parts = 1;
    m->parent = malloc(sizeof *m->parent);
    m->rel = calloc(1, sizeof *m->rel), m->pos = calloc(1, sizeof *m->pos);
    m->part = calloc(1, sizeof *m->part);
    m->image = calloc(1, 1), m->pal = calloc(1, sizeof *m->pal);      /* colour only: the fit layer bakes */
    if (!m->parent || !m->rel || !m->pos || !m->part || !m->image || !m->pal) BAD("out of memory");
    m->parent[0] = -1;
    m->w = m->h = 1, m->pal_rows = 1;
    m->part[0].tri = tri, m->part[0].tris = (uint32_t)tris;
    m->part[0].quad = quad, m->part[0].quads = (uint32_t)quads;
    tri = quad = NULL;
    rc = pe_imp_model_check(m, why, n) ? -1 : 0;
out:
    free(g.pt), free(g.f), free(tri), free(quad);
    if (rc) { pe_imp_model_free(m); memset(m, 0, sizeof *m); }
    return rc;
#undef BAD
}

/* ---- the reader ---- */
/* The body's joint height, as the fit layer measures it (pe_imp_fit.c). */
static double body_height(const PeImpModel *m) {
    int32_t lo = 0, hi = 0;
    for (uint32_t b = 0; b < m->bones; b++) {
        if (!b || m->pos[b][1] < lo) lo = m->pos[b][1];
        if (!b || m->pos[b][1] > hi) hi = m->pos[b][1];
    }
    return hi - lo;
}

int ff7_weapon_slots(const uint8_t *data, uint32_t size, uint32_t *first, uint32_t *count, uint32_t (*at)[2]) {
    const Buf x = {data, size};
    const uint32_t sections = ok(&x, 0, 4) ? u32at(&x, 0) : 0;
    if (sections < 4 || sections > W_SECTIONS_MAX || !ok(&x, 4, 4ull * sections)) return -1;
    uint32_t tim = 0;
    for (uint32_t i = 0; i < sections; i++) {
        const uint32_t o = u32at(&x, 4 + 4 * i), end = i + 1 < sections ? u32at(&x, 8 + 4 * i) : size;
        if (o > size || end > size || end < o) return -1;
        if (!tim && i >= 3 && ok(&x, o, 4) && u32at(&x, o) == 0x10u) tim = i;
    }
    if (!tim) return -1;                                          /* no face: not a person's file */
    *first = sections > SLOTS && sections - SLOTS > tim ? sections - SLOTS : tim + 1;
    *count = sections > *first ? sections - *first : 0;
    for (uint32_t i = 0; i < *count && at; i++) {
        const uint32_t s = *first + i;
        at[i][0] = u32at(&x, 4 + 4 * s);
        at[i][1] = s + 1 < sections ? u32at(&x, 8 + 4 * s) : size;
    }
    return 0;
}

/* -> "weapon/cloud/01" ... "weapon/cloud/16", by slot (the disc names none) */
static int read_weapons(const uint8_t *data, uint32_t size, const char *path, PeImpSink *sink, char *why, size_t n) {
    const int who = owner_of_file(path);
    if (who < 0) return 0;
    uint8_t *raw;
    uint32_t raw_size;
    if (ff7_lzs(data, size, &raw, &raw_size)) { snprintf(why, n, "FF7 weapon: not LZS"); return -1; }
    PeImpModel body;
    int rc = ff7_battle_parse(raw, raw_size, &body, why, n);
    if (rc) { free(raw); return rc == -2 ? 0 : -1; }
    const double height = body_height(&body);
    pe_imp_model_free(&body);
    uint32_t first, count, at[SLOTS][2];
    if (height <= 0 || ff7_weapon_slots(raw, raw_size, &first, &count, at) || count > SLOTS) {
        free(raw);
        snprintf(why, n, "FF7 weapon: no weapons after the face");
        return -1;
    }
    const double scale = BATTLE_SCALE * FF7_WEAPON_HEIGHT / height;
    int emitted = 0, broken = 0;
    char broke[160] = "";
    for (uint32_t i = 0; i < count; i++) {
        const uint32_t s = at[i][0], len = at[i][1] - at[i][0];
        int again = 0;                                            /* the same weapon in an earlier slot */
        for (uint32_t k = 0; k < i && !again; k++)
            again = at[k][1] - at[k][0] == len && !memcmp(raw + at[k][0], raw + s, len);
        if (!len || again) continue;
        PeImpModel *m = calloc(1, sizeof *m);
        if (!m) { free(raw); snprintf(why, n, "out of memory"); return -1; }
        char w[120];
        const int r = ff7_weapon_mesh(raw + s, len, scale, k_owners[who].on_axis, m, w, sizeof w);
        if (r) {
            free(m);
            if (r == -1) broken++, snprintf(broke, sizeof broke, "slot %u: %s", (unsigned)(i + 1), w);
            continue;
        }
        char id[48], name[48];
        snprintf(id, sizeof id, "weapon/%s/%02u", k_owners[who].id, (unsigned)(i + 1));
        snprintf(name, sizeof name, "Weapon %u (%s)", (unsigned)(i + 1), k_owners[who].name);
        if (pe_imp_emit(sink, PE_IMP_MODEL, id, name, m)) { free(raw); snprintf(why, n, "FF7 weapon: couldn't list %s", id); return -1; }
        emitted++;
    }
    free(raw);
    if (!emitted && broken) { snprintf(why, n, "%s", broke); return -1; }
    return 0;
}

const PeImpReader g_ff7_weapon_ps1 = {
    .api = {PE_IMP_API_VERSION, sizeof(PeImpReader)},
    .game = "ff7", .platform = "ps1", .format = "battle-weapon",
    .version = 3, .produces = PE_IMP_MODEL, .match = "ENEMY6/*.LZS",
    .tags = "weapon", .read = read_weapons};

/* ---- describe ---- */
static int describe(const char *local_id, PeImpWeaponInfo *out) {
    if (strncmp(local_id, "weapon/", 7)) return -1;
    const char *who = local_id + 7, *slash = strchr(who, '/');
    if (!slash || slash[1] < '0' || slash[1] > '9' || slash[2] < '0' || slash[2] > '9' || slash[3]) return -1;
    const int slot = (slash[1] - '0') * 10 + (slash[2] - '0');
    if (slot < 1 || slot > SLOTS) return -1;
    for (int i = 0; i < OWNERS; i++) {
        if (strlen(k_owners[i].id) != (size_t)(slash - who) || strncmp(who, k_owners[i].id, (size_t)(slash - who))) continue;
        out->uses = k_owners[i].uses, out->traits = k_owners[i].traits, out->hands = 1;
        out->owner_height = (int32_t)FF7_WEAPON_HEIGHT;
        return 0;                                    /* grip and droop: the frame is already neutral */
    }
    return -1;
}

const PeImpWeaponSource g_ff7_weapon_source = {{PE_IMP_API_VERSION, sizeof(PeImpWeaponSource)}, "ff7", describe};
