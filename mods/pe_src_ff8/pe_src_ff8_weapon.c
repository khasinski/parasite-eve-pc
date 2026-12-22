/* Final Fantasy VIII (PS1) party weapons (FF8/BATTLE/D<owner>W<n>.DAT, listed by pe_imp_ff8_img.c).
 * Read only.
 *
 * Format (NTSC-U SLUS_008.92, all 32 weapons): the characters' .DAT container with other sections.
 *   8 sections  a held weapon: 0 skeleton (2..9 bones), 1 geometry, 2 animations, 6 textures
 *   5 sections  gloves and paired blades, hung on their owner's own hand bones: 0 geometry, 4 textures
 * Skeleton, geometry, animation and texture are laid out as in pe_src_ff8_model.c; the one texture is
 * 8-bit, 128 wide.
 *
 * The neutral frame (pe_imp_weapon.h). FF8 animates a weapon beside its owner instead of hanging it
 * on them, but in nearly every animation the weapon's origin starts at one fixed spot of one hand, a
 * palm's length past the wrist: its origin is its grip (ff8_weapon_grip measures it). The barrel or
 * blade runs along the bones' -z, and +x points away from the wrist, so down. A weapon is stored
 * straight, as its bones lie with no turn, at the scale its owner's costume is read at. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pe_imp.h"
#include "pe_imp_weapon.h"
#include "pe_src_ff8.h"
#include "pe_src_ff8_dat.h"

#define WEAPON_BONES_MAX 16
#define OWNER_BONES_MAX 64
#define WEAPON_VERTS_MAX 2048
#define WEAPON_HANDS_MAX 2
#define PAIR_APART 300                          /* half the gap a pair is shown with, model units */

/* ---- The container ---- */
typedef struct { uint32_t sections, at[13]; } Dat;

static int dat_read(const Buf *x, Dat *d, char *why, size_t n) {
    if (!ok(x, 0, 8)) { snprintf(why, n, "FF8 weapon: no header"); return -1; }
    d->sections = u32at(x, 0);
    if (d->sections < 1 || d->sections > 12 || !ok(x, 4, 4u * (d->sections + 1u))) {
        snprintf(why, n, "FF8 weapon: %u sections", (unsigned)d->sections);
        return -1;
    }
    for (uint32_t i = 0; i <= d->sections; i++) {
        d->at[i] = u32at(x, 4 + 4 * i);
        if (d->at[i] > x->size || d->at[i] < (i ? d->at[i - 1] : 4u + 4u * (d->sections + 1u))) {
            snprintf(why, n, "FF8 weapon: section %u out of place", (unsigned)i);
            return -1;
        }
    }
    return 0;
}

/* Bone count, or -1. Parents come before their children, so walks over `parent` end. */
static int skeleton_read(const Buf *x, const Dat *d, int max, int16_t *size, int *parent) {
    const uint32_t s = d->at[0], end = d->at[1];
    if (end - s < 16u) return -1;
    const int bones = (int)u16at(x, s);
    if (bones < 1 || bones > max || 16u + 48u * (uint32_t)bones > end - s) return -1;
    for (int b = 0; b < bones; b++) {
        const uint32_t at = s + 16u + 48u * (uint32_t)b;
        const unsigned p = u16at(x, at);
        parent[b] = p == 0xFFFFu ? -1 : (int)p;
        size[b] = s16at(x, at + 2);
        if (parent[b] >= b) return -1;
    }
    return bones;
}

/* ---- The texture ---- */
static int texture_read(const Buf *x, uint32_t s, uint32_t end, PeImpModel *m, uint32_t *top, char *why, size_t n) {
#define BAD(...) do { snprintf(why, n, "FF8 weapon: " __VA_ARGS__); return -1; } while (0)
    const Buf t = {x->b + s, end - s};                           /* nothing here leaves the section */
    if (!ok(&t, 0, 8) || u32at(&t, 0) != 1u) BAD("expected one texture");
    const uint32_t tim = u32at(&t, 4);
    if (!ok(&t, tim, 20) || u32at(&t, tim) != 0x10u || (u32at(&t, tim + 4) & 0xBu) != 9u) BAD("not an 8-bit texture");
    const uint32_t colours = u16at(&t, tim + 16), clut_size = u32at(&t, tim + 8);
    if (colours < 16 || colours > 256 || !ok(&t, (uint64_t)tim + 20, 2u * colours) || clut_size < 12u + 2u * colours)
        BAD("bad palette");
    const uint64_t img = (uint64_t)tim + 8u + clut_size;
    if (!ok(&t, img, 12)) BAD("no picture");
    const uint32_t w = u16at(&t, (uint32_t)img + 8) * 2u, h = u16at(&t, (uint32_t)img + 10);
    *top = u16at(&t, (uint32_t)img + 6) & 255u;
    if (!w || w > 256 || !h || *top + h > 256 || !ok(&t, img + 12, (uint64_t)w * h)) BAD("a %ux%u picture", (unsigned)w, (unsigned)h);
    m->w = w, m->h = h, m->pal_rows = 1;
    m->pal = calloc(1, sizeof *m->pal);
    m->image = malloc((size_t)w * h);
    if (!m->pal || !m->image) BAD("out of memory");
    for (uint32_t c = 0; c < colours; c++) m->pal[0][c] = (uint16_t)u16at(&t, tim + 20 + 2 * c);
    memcpy(m->image, t.b + img + 12, (size_t)w * h);
    return 0;
#undef BAD
}

/* ---- The mesh ---- */
typedef struct {
    int hands, hand_bone[WEAPON_HANDS_MAX];      /* worn: the owner's bones it hangs on, in order met */
    int held;                                    /* its own skeleton, all one part */
    int bones;
    double along[WEAPON_BONES_MAX];              /* each bone's origin along z with no turns */
} Rig;

/* The part (hand) bone `b` belongs to, or -1. */
static int part_of(Rig *r, int b) {
    if (r->held) return b < r->bones ? 0 : -1;
    for (int h = 0; h < r->hands; h++) if (r->hand_bone[h] == b) return h;
    if (b >= OWNER_BONES_MAX || r->hands == WEAPON_HANDS_MAX) return -1;
    r->hand_bone[r->hands] = b;
    return r->hands++;
}

static int mesh_read(const Buf *x, uint32_t s, uint32_t end, Rig *r, double scale, uint32_t top, const PeImpModel *m,
                     FaceList out[WEAPON_HANDS_MAX][2], char *why, size_t n) {
#define BAD(...) do { snprintf(why, n, "FF8 weapon: " __VA_ARGS__); free(vert); return -1; } while (0)
    typedef struct { double p[3]; int part; } Vert;
    const Buf g = {x->b + s, end - s};
    Vert *vert = malloc(WEAPON_VERTS_MAX * sizeof *vert);
    if (!vert) BAD("out of memory");
    const uint32_t objects = ok(&g, 0, 4) ? u32at(&g, 0) : 0;
    if (!objects || objects > 16 || !ok(&g, 4, 4u * objects)) BAD("%u objects", (unsigned)objects);
    for (uint32_t o = 0; o < objects; o++) {
        uint64_t p = u32at(&g, 4 + 4 * o);
        uint32_t verts = 0;
        if (!ok(&g, p, 2)) BAD("object %u out of place", (unsigned)o);
        const unsigned groups = u16at(&g, (uint32_t)p);
        p += 2;
        for (unsigned k = 0; k < groups; k++) {
            if (!ok(&g, p, 4)) BAD("vertices cut short");
            const int b = (int)u16at(&g, (uint32_t)p), part = part_of(r, b);
            const uint32_t nv = u16at(&g, (uint32_t)p + 2);
            p += 4;
            if (part < 0) BAD("vertices on bone %d", b);
            if (nv > WEAPON_VERTS_MAX - verts || !ok(&g, p, 6ull * nv)) BAD("vertices cut short");
            for (uint32_t v = 0; v < nv; v++, p += 6) {
                /* FF8's vertex is (-x, -y, z) in its bone's frame; then the neutral frame: down is
                 * +x there, the barrel -z, and the third axis follows (a turn, never a mirror). */
                const double q[3] = {-(double)s16at(&g, (uint32_t)p), -(double)s16at(&g, (uint32_t)p + 2),
                                     (double)s16at(&g, (uint32_t)p + 4) + (r->held ? r->along[b] : 0)};
                vert[verts].p[0] = -q[1] * scale, vert[verts].p[1] = q[0] * scale, vert[verts].p[2] = q[2] * scale;
                vert[verts++].part = part;
            }
        }
        p = (p + 3u) & ~(uint64_t)3u;                            /* aligned within the section */
        if (!ok(&g, p, 12)) BAD("no faces");
        const uint32_t count[2] = {u16at(&g, (uint32_t)p), u16at(&g, (uint32_t)p + 2)};
        p += 12;
        for (int quad = 0; quad < 2; quad++) {
            static const uint8_t uv_at[2][4] = {{8, 12, 6, 0}, {8, 12, 16, 18}};
            static const int wind[4] = {0, 2, 1, 3};             /* outward, as the characters' */
            const uint32_t stride = quad ? 20u : 16u;
            const int corners = quad ? 4 : 3;
            if (!ok(&g, p, (uint64_t)count[quad] * stride)) BAD("faces cut short");
            for (uint32_t i = 0; i < count[quad]; i++, p += stride) {
                PeImpFace f;
                int part = -1;
                memset(&f, 0, sizeof f);
                for (int j = 0; j < corners; j++) {
                    const uint32_t c = (uint32_t)wind[j], vi = u16at(&g, (uint32_t)p + 2 * c) & 0xFFFu;
                    if (vi >= verts) BAD("a face points past its vertices");
                    if (part >= 0 && vert[vi].part != part) BAD("a face joins both hands");
                    part = vert[vi].part;
                    for (int a = 0; a < 3; a++) f.v[j][a] = clamp_s16(vert[vi].p[a]);
                    const uint32_t t = (uint32_t)p + uv_at[quad][c];
                    const uint32_t u = g.b[t], v = g.b[t + 1] < top ? 0 : g.b[t + 1] - top;
                    f.uv[j][0] = (uint8_t)(u < m->w ? u : m->w - 1);
                    f.uv[j][1] = (uint8_t)(v < m->h ? v : m->h - 1);
                }
                compute_face_normal(&f, corners);
                f.page = 0x80;                                   /* 8-bit, the first page; palette row 0 */
                if (fl_push(&out[part][quad], &f)) BAD("out of memory");
            }
        }
    }
    free(vert);
    return 0;
#undef BAD
}

int ff8_weapon_parse(const uint8_t *data, uint32_t size, const uint8_t *owner, uint32_t owner_size, PeImpModel *m,
                     char *why, size_t n) {
    const Buf x = {data, size};
    FaceList out[WEAPON_HANDS_MAX][2];
    Rig r;
    Dat d;
    double scale;
    uint32_t top = 0;
    memset(m, 0, sizeof *m), memset(out, 0, sizeof out), memset(&r, 0, sizeof r);
    if (dat_read(&x, &d, why, n)) return -1;
    if (d.sections != 8 && d.sections != 5) { snprintf(why, n, "FF8 weapon: %u sections", (unsigned)d.sections); return -1; }
    if (ff8_battle_char_scale(owner, owner_size, &scale, why, n)) return -1;
    r.held = d.sections == 8;
    if (r.held) {
        int16_t len[WEAPON_BONES_MAX];
        int parent[WEAPON_BONES_MAX];
        r.bones = skeleton_read(&x, &d, WEAPON_BONES_MAX, len, parent);
        if (r.bones < 0) { snprintf(why, n, "FF8 weapon: bad skeleton"); return -1; }
        for (int b = 0; b < r.bones; b++) r.along[b] = parent[b] < 0 ? 0 : r.along[parent[b]] + len[parent[b]];
        r.hands = 1;
    }
    const uint32_t mesh = r.held ? 1u : 0u, tex = r.held ? 6u : 4u;
    if (texture_read(&x, d.at[tex], d.at[tex + 1], m, &top, why, n) ||
        mesh_read(&x, d.at[mesh], d.at[mesh + 1], &r, scale, top, m, out, why, n))
        goto bad;
    if (!r.hands) { snprintf(why, n, "FF8 weapon: no mesh"); goto bad; }
    m->bones = m->parts = (uint32_t)r.hands;
    m->parent = malloc(m->bones * sizeof *m->parent);
    m->rel = calloc(m->bones, sizeof *m->rel), m->pos = calloc(m->bones, sizeof *m->pos);
    m->part = calloc(m->parts, sizeof *m->part);
    if (!m->parent || !m->rel || !m->pos || !m->part) { snprintf(why, n, "out of memory"); goto bad; }
    for (int h = 0; h < r.hands; h++) {
        m->parent[h] = -1;                                       /* a pair: side by side, to look at */
        if (r.hands > 1) m->pos[h][0] = m->rel[h][0] = h ? PAIR_APART : -PAIR_APART;
        m->part[h].tri = out[h][0].f, m->part[h].tris = out[h][0].count;
        m->part[h].quad = out[h][1].f, m->part[h].quads = out[h][1].count;
        out[h][0].f = out[h][1].f = NULL;
    }
    if (!pe_imp_model_check(m, why, n)) return 0;
bad:
    for (int h = 0; h < WEAPON_HANDS_MAX; h++) free(out[h][0].f), free(out[h][1].f);
    pe_imp_model_free(m);
    memset(m, 0, sizeof *m);
    return -1;
}

/* ---- Where it is held ---- */
int ff8_weapon_grip(const uint8_t *data, uint32_t size, const uint8_t *owner, uint32_t owner_size, Ff8Grip *grip,
                    char *why, size_t n) {
    const Buf x = {data, size}, o = {owner, owner_size};
    Dat d, od;
    int16_t len[WEAPON_BONES_MAX], olen[OWNER_BONES_MAX];
    int parent[WEAPON_BONES_MAX], oparent[OWNER_BONES_MAX];
    double scale;
    memset(grip, 0, sizeof *grip);
    if (dat_read(&x, &d, why, n) || dat_read(&o, &od, why, n) || ff8_battle_char_scale(owner, owner_size, &scale, why, n)) return -1;
    const int bones = d.sections == 8 ? skeleton_read(&x, &d, WEAPON_BONES_MAX, len, parent) : -1;
    const int obones = od.sections >= 3 ? skeleton_read(&o, &od, OWNER_BONES_MAX, olen, oparent) : -1;
    if (bones < 0 || obones < 0) { snprintf(why, n, "FF8 weapon: not a held weapon"); return -1; }
    enum { ANIMS = 128 };
    double (*at)[OWNER_BONES_MAX][3] = malloc(ANIMS * sizeof *at);  /* the weapon's origin from each owner bone */
    if (!at) { snprintf(why, n, "out of memory"); return -1; }
    int anims = 0;
    for (uint32_t a = 0; a < ANIMS; a++) {
        Mat3 L[OWNER_BONES_MAX], R[OWNER_BONES_MAX], wl[WEAPON_BONES_MAX], wr[WEAPON_BONES_MAX];
        double T[OWNER_BONES_MAX][3], wt[WEAPON_BONES_MAX][3], root[3], wroot[3];
        if (ff8_pose(&o, od.at[2], od.at[3], a, olen, oparent, obones, L, R, T, root) ||
            ff8_pose(&x, d.at[2], d.at[3], a, len, parent, bones, wl, wr, wt, wroot))
            break;
        for (int b = 0; b < obones; b++)
            for (int c = 0; c < 3; c++) {
                at[anims][b][c] = 0;
                for (int k = 0; k < 3; k++) at[anims][b][c] += R[b][k][c] * (wroot[k] - T[b][k] - root[k]) * scale;
            }
        anims++;
    }
    /* The owner's bone it keeps closest to one spot of: the spot is the place among those taken that
     * most animations agree on (the one with the most others within reach). */
    const double reach = FF8_TARGET_HEIGHT * 0.01;
    for (int b = 0; b < obones; b++)
        for (int i = 0; i < anims; i++) {
            int near = 0;
            double miss = 0;
            for (int j = 0; j < anims; j++) {
                double e = 0;
                for (int c = 0; c < 3; c++) e += (at[j][b][c] - at[i][b][c]) * (at[j][b][c] - at[i][b][c]);
                if (e <= reach * reach) near++, miss += sqrt(e);
            }
            if (near < grip->agree || (near == grip->agree && miss >= grip->miss)) continue;
            grip->agree = near, grip->miss = miss, grip->bone = b;
            memcpy(grip->at, at[i][b], sizeof grip->at);
        }
    grip->anims = anims;
    if (grip->agree) grip->miss /= grip->agree;
    free(at);
    if (!anims) { snprintf(why, n, "FF8 weapon: no animation reads"); return -1; }
    return 0;
}

/* ---- The weapons ----
 * The disc names none; these follow each owner's upgrade order, which is the files' order. The grip
 * and droop (pe_imp_weapon.h) are read off side-on drawings: the Model's origin is the owner's hand
 * bone, a little ahead of the handle, and -Z runs to the tip, not along the barrel. */
#define GUN PE_IMP_WEAPON_GUN
#define MELEE PE_IMP_WEAPON_MELEE
#define HELD PE_IMP_WEAPON_GRIPPED
#define BENDS (PE_IMP_WEAPON_GRIPPED | PE_IMP_WEAPON_JOINTED)
#define WORN (PE_IMP_WEAPON_GRIPPED | PE_IMP_WEAPON_WORN)
static const struct { const char *id; uint8_t uses, traits, hands; int16_t grip_y, grip_z, droop; } k_weapons[] = {
    {"revolver", GUN | MELEE, HELD, 1, 31, 79, 25}, {"shear_trigger", GUN | MELEE, HELD, 1, 45, 89, 30},
    {"cutting_trigger", GUN | MELEE, HELD, 1, 31, 79, 25}, {"flame_saber", GUN | MELEE, HELD, 1, 45, 89, 30},
    {"twin_lance", GUN | MELEE, HELD, 1, 31, 79, 25}, {"punishment", GUN | MELEE, HELD, 1, 45, 89, 30},
    {"lion_heart", GUN | MELEE, HELD, 1, 10, 58, 20}, {"hyperion", GUN | MELEE, HELD, 1, 10, 10, 40},
    {"valiant", GUN, HELD, 1, 17, 99, 57}, {"ulysses", GUN, HELD, 1, 21, 99, 63}, {"bismarck", GUN, HELD, 1, 31, 123, 57}, {"exeter", GUN, HELD, 1, 27, 110, 54},
    {"machine_gun", GUN, HELD, 1, 7, 55, 125}, {"harpoon", MELEE, HELD, 1}, {"katals", MELEE, HELD, 2},
    {"pinwheel", MELEE, WORN, 1}, {"valkyrie", MELEE, WORN, 1}, {"rising_sun", MELEE, WORN, 1},
    {"cardinal", MELEE, WORN, 1}, {"shooting_star", MELEE, WORN, 1},
    {"flail", MELEE, BENDS, 1}, {"morning_star", MELEE, BENDS, 1}, {"crescent_wish", MELEE, BENDS, 1},
    {"strange_vision", MELEE, BENDS, 1},
    {"chain_whip", MELEE, BENDS, 1}, {"slaying_tail", MELEE, BENDS, 1}, {"red_scorpion", MELEE, BENDS, 1},
    {"save_the_queen", MELEE, BENDS, 1},
    {"metal_knuckle", MELEE, WORN, 2}, {"maverick", MELEE, WORN, 2}, {"gauntlet", MELEE, WORN, 2},
    {"ehrgeiz", MELEE, WORN, 2},
};

static int describe(const char *local_id, PeImpWeaponInfo *out) {
    if (strncmp(local_id, "weapon/", 7)) return -1;
    for (size_t i = 0; i < sizeof k_weapons / sizeof k_weapons[0]; i++) {
        if (strcmp(local_id + 7, k_weapons[i].id)) continue;
        out->uses = k_weapons[i].uses, out->traits = k_weapons[i].traits, out->hands = k_weapons[i].hands;
        out->owner_height = (int32_t)FF8_TARGET_HEIGHT;
        out->grip[1] = k_weapons[i].grip_y, out->grip[2] = k_weapons[i].grip_z, out->droop = k_weapons[i].droop;
        return 0;
    }
    return -1;
}

const PeImpWeaponSource g_ff8_weapon_source = {{PE_IMP_API_VERSION, sizeof(PeImpWeaponSource)}, "ff8", describe};

/* "FF8/BATTLE/D0W003.DAT" belongs to "FF8/BATTLE/D0C000.DAT" */
static int find_owner(PeImpDisc *disc, const char *path) {
    char owner[64];
    const char *slash = strrchr(path, '/'), *w = slash ? strchr(slash, 'W') : NULL;
    if (!w || snprintf(owner, sizeof owner, "%.*sC000.DAT", (int)(w - path), path) >= (int)sizeof owner) return -1;
    return pe_imp_disc_find(disc, owner);
}

/* -> proposed "weapon/d0w003" */
static int read_weapon(const uint8_t *data, uint32_t size, const uint8_t *owner, uint32_t owner_size, const char *path,
                       PeImpSink *sink, char *why, size_t n) {
    const char *s = strrchr(path, '/');
    char id[40] = "weapon/", stem[16] = "";
    size_t k = 0;
    if (!owner || !owner_size) { snprintf(why, n, "FF8 weapon: its owner isn't on the disc"); return -1; }
    for (s = s ? s + 1 : path; s[k] && s[k] != '.' && k + 1 < sizeof stem; k++) {
        stem[k] = s[k];
        id[7 + k] = (char)(s[k] >= 'A' && s[k] <= 'Z' ? s[k] + 32 : s[k]);
    }
    PeImpModel *m = calloc(1, sizeof *m);
    if (!m) { snprintf(why, n, "out of memory"); return -1; }
    if (ff8_weapon_parse(data, size, owner, owner_size, m, why, n)) { free(m); return -1; }
    return pe_imp_emit(sink, PE_IMP_MODEL, id, stem, m);
}

const PeImpReader g_ff8_weapon_ps1 = {
    .api = {PE_IMP_API_VERSION, sizeof(PeImpReader)},
    .game = "ff8", .platform = "ps1", .format = "battle-weapon",
    .version = 1, .produces = PE_IMP_MODEL, .match = "FF8/BATTLE/D*W*.DAT",
    .tags = "weapon", .read_pair = read_weapon, .find_companion = find_owner, .path_key = 1
};
