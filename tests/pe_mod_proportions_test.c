/* The costume's own proportions (pe_skin_build_with, PeSkinFitOptions.proportions): the general
 * costume import's third stage, end to end on models with other proportions than Aya's.
 *
 * Needs PE_TEST_DISC (Parasite Eve USA disc 1 .cue); skipped (77) without it. No Resident Evil disc
 * is needed: the guests are Parasite Eve's own characters, each taken as a neutral Model (their
 * idle pose for a rest pose, one part per bone, a flat texture), so they come in as any imported
 * model does: their skeleton recognised (pe_imp_recognise), the rig made from it, and the fit.
 * Each is built five times, rigid (every part stretched to Aya's bone lengths, as today), with its
 * own proportions, with those and its vertices bound across joints (PeSkinFitOptions.bind, the
 * fifth stage), and with its parts sized across to Aya's too, loose and tight; each is measured against Aya
 * (pe1_fit_check). The character's own skin
 * (pe1_npc_skin: its own model and skeleton) is measured too, for comparison.
 *
 * Checked: both fits build; Aya's hip height is kept (her leg's length is unchanged), and in every
 * frame of every row so are her ankles, with no knee jumping between frames where hers doesn't; the own
 * proportions stretch the limb parts less (the point: the costume keeps its shape); and its joints
 * open no more than GAP_SLACK beyond the rigid fit's (rigid parts part at a bend, whatever their
 * lengths). Bound across joints, no joint opens more, and summed over the characters they open
 * under three quarters as much. Sized across to Aya's as well (PeSkinFitOptions.width, the sixth
 * stage), loose (the default) and tight: no part is wider and no joint opens more, tight is no
 * wider than loose, and summed they are under three quarters (loose) and half (tight) as much wider
 * than hers. Every animation the game can play on her plays on the costume as it expects, its hands
 * and feet where the game's are (pe1_anim_check), and a costume broken on purpose is caught. The
 * rest is listed.
 * PE_TEST_PE1_SKINS: which characters (default daniel,baker,ben,wayne,klamp; maya is not
 * recognised once taken as a Model: a leg has no knee). PE_SNAP=<folder>: each fit, and Aya, posed
 * idle and with her hands together, written there as triangles (<name>.tri) to draw. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pe_imp_recognise.h"
#include "pe_imp_pe.h"
#include "pe_skin_build.h"
#include "adapters/pe1/pe1_anim_check.h"
#include "adapters/pe1/pe1_fit_check.h"
#include "adapters/pe1/pe1_npc_skin.h"
#include "adapters/pe1/pe1_skins_table.h"

static int s_fail;
#define NFITS 5             /* rigid; own proportions; and bound across joints; and sized across, loose; tight */
static const char *fit_name[NFITS] = {"rigid", "own", "bound", "width", "tight"};
#define GAP_SLACK 0.015     /* own proportions may open a joint this much more (share of height) than rigid */
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "%s:%d: CHECK(%s)\n", __FILE__, __LINE__, #c); s_fail = 1; } } while (0)

static int normal_table(int16_t out[240][4]) {
    FILE *f = fopen(PE_SOURCE_DIR "/src/main/render/object.c", "rb");
    if (!f) return -1;
    static char text[1 << 21];
    size_t n = fread(text, 1, sizeof text - 1, f);
    fclose(f);
    text[n] = 0;
    char *p = strstr(text, "g_RenderNormalTable[240] = {");
    if (!p) return -1;
    p = strchr(p, '{') + 1;
    for (int i = 0; i < 240; i++) {
        int x, y, z, w;
        p = strchr(p, '{');
        if (!p || sscanf(p, "{%d,%d,%d,%d}", &x, &y, &z, &w) != 4) return -1;
        out[i][0] = (int16_t)x, out[i][1] = (int16_t)y, out[i][2] = (int16_t)z, out[i][3] = (int16_t)w;
        p++;
    }
    return 0;
}

static int16_t clamp16(double v) { const long r = lround(v); return (int16_t)(r < -32768 ? -32768 : r > 32767 ? 32767 : r); }

static void flat_normal(PeImpFace *f, int corners) {
    double a[3], b[3], c[3];
    for (int k = 0; k < 3; k++) a[k] = f->v[1][k] - f->v[0][k], b[k] = f->v[2][k] - f->v[0][k];
    c[0] = a[1] * b[2] - a[2] * b[1], c[1] = a[2] * b[0] - a[0] * b[2], c[2] = a[0] * b[1] - a[1] * b[0];
    const double l = sqrt(c[0] * c[0] + c[1] * c[1] + c[2] * c[2]);
    for (int j = 0; j < corners; j++)
        for (int k = 0; k < 3; k++) f->n[j][k] = l > 0 ? clamp16(c[k] / l * 4096) : (int16_t)(k == 1 ? -4096 : 0);
}

/* A Parasite Eve bundle's model as a neutral Model, in its idle pose. Faces joining two bones are
 * left out: a rigid Model's faces are each one part's (as every reader's are), and kept, one bone
 * would carry the other's corners off as shards. */
static int model_of(const PeImpBuf *bundle, PeImpModel *m, char *why, size_t n) {
    PeImpRec *recs = NULL;
    PeImpMd md;
    PeImpFrame idle;
    int parent[PE_IMP_PARTS_MAX], idle_off = -1, k = pe_imp_records(bundle, 0x0C, &recs);
    memset(m, 0, sizeof *m);
    if (k < 1 || pe_imp_md_decode(bundle, recs[0].off, &md)) { free(recs); snprintf(why, n, "no model"); return -1; }
    free(recs);
    k = pe_imp_records(bundle, 0x10, &recs);
    for (int i = 0; i < k; i++) if (recs[i].slot == 0x15) idle_off = (int)recs[i].off;
    free(recs);
    if (idle_off < 0 || pe_imp_anim_frame(bundle, (uint32_t)idle_off, 0, &idle) || pe_imp_parents(&md, parent)) {
        pe_imp_md_free(&md);
        snprintf(why, n, "no idle frame");
        return -1;
    }
    PeM3 rot[PE_IMP_PARTS_MAX];
    double pos[PE_IMP_PARTS_MAX][3], (*w)[3] = calloc((size_t)md.verts + 1, sizeof *w);
    uint8_t has[PE_IMP_PARTS_MAX], *valid = calloc((size_t)md.verts + 1, 1);
    int *part_of = calloc((size_t)md.verts + 1, sizeof *part_of);
    pe_imp_pose_mats(&md, idle.tr, (const int (*)[3])idle.ang, idle.n, rot, pos, has);
    pe_imp_pose(&md, idle.tr, (const int (*)[3])idle.ang, idle.n, w, valid);
    for (int p = 0; p < md.parts; p++)
        for (int i = md.ptab[p].vs; i < md.ptab[p].vs + md.ptab[p].vc && i < md.verts; i++) part_of[i] = p;

    m->bones = m->parts = (uint32_t)md.parts;
    m->parent = malloc(md.parts * sizeof *m->parent);
    m->rel = calloc((size_t)md.parts, sizeof *m->rel);
    m->pos = calloc((size_t)md.parts, sizeof *m->pos);
    m->part = calloc((size_t)md.parts, sizeof *m->part);
    for (int p = 0; p < md.parts; p++) {
        m->parent[p] = (int16_t)(parent[p] < 0 ? -1 : parent[p]);
        for (int c = 0; c < 3; c++) m->pos[p][c] = (int32_t)lround(pos[p][c]);
    }
    for (int p = 0; p < md.parts; p++)
        for (int c = 0; c < 3; c++) m->rel[p][c] = m->pos[p][c] - (m->parent[p] >= 0 ? m->pos[m->parent[p]][c] : 0);
    /* faces: quads, then triangles; each in the part of its first corner, corners from that bone */
    for (int pass = 0; pass < 2; pass++) {
        for (int i = 0; i < md.pk[0] + md.pk[1]; i++) {
            const int corners = i < md.pk[0] ? 4 : 3;
            const PeImpPrim *pr = &md.D[i];
            int ok = 1;
            for (int j = 0; j < corners; j++) ok &= pr->idx[j] < md.verts && valid[pr->idx[j]] && part_of[pr->idx[j]] == part_of[pr->idx[0]];
            if (!ok) continue;                     /* a face joining two bones: the guests the fit takes have none */
            PeImpPart *pt = &m->part[part_of[pr->idx[0]]];
            if (pass == 0) { if (corners == 4) pt->quads++; else pt->tris++; continue; }
            PeImpFace *f = corners == 4 ? &pt->quad[pt->quads++] : &pt->tri[pt->tris++];
            memset(f, 0, sizeof *f);
            const int b = part_of[pr->idx[0]];
            for (int j = 0; j < corners; j++) {
                for (int c = 0; c < 3; c++) f->v[j][c] = clamp16(w[pr->idx[j]][c] - m->pos[b][c]);
                f->uv[j][0] = (uint8_t)(j & 1 ? 6 : 1), f->uv[j][1] = (uint8_t)(j & 2 ? 6 : 1);
            }
            flat_normal(f, corners);
        }
        if (pass == 0)
            for (int p = 0; p < md.parts; p++) {
                PeImpPart *pt = &m->part[p];
                pt->quad = pt->quads ? calloc(pt->quads, sizeof *pt->quad) : NULL;
                pt->tri = pt->tris ? calloc(pt->tris, sizeof *pt->tri) : NULL;
                pt->quads = pt->tris = 0;
            }
    }
    /* a flat texture: one grey */
    m->w = m->h = 16, m->pal_rows = 1;
    m->pal = calloc(1, sizeof *m->pal);
    m->image = malloc(16 * 16);
    m->pal[0][1] = 0x4210;
    memset(m->image, 1, 16 * 16);
    free(w), free(valid), free(part_of), pe_imp_md_free(&md);
    return pe_imp_model_check(m, why, n);
}

/* ---- snapshots (PE_SNAP=<folder>): each model posed, as triangles in world space ---- */
static int row_offset(const PeImpBuf *bundle, int row) {
    PeImpRec *recs = NULL;
    int k = pe_imp_records(bundle, 0x10, &recs), off = -1;
    for (int i = 0; i < k; i++) if (recs[i].slot == row) off = (int)recs[i].off;
    free(recs);
    return off;
}

/* "t ax ay az bx by bz cx cy cz" per triangle (quads split), the model in `row`'s `frame` */
static void snap(const PeImpBuf *bundle, int row, int frame, const char *dir, const char *name) {
    PeImpRec *recs = NULL;
    PeImpMd md;
    PeImpFrame f;
    char path[1200];
    const int off = row_offset(bundle, row);
    if (pe_imp_records(bundle, 0x0C, &recs) < 1 || pe_imp_md_decode(bundle, recs[0].off, &md)) { free(recs); return; }
    free(recs);
    if (off < 0 || pe_imp_anim_frame(bundle, (uint32_t)off, frame, &f)) { pe_imp_md_free(&md); return; }
    double (*w)[3] = calloc((size_t)md.verts + 1, sizeof *w);
    uint8_t *valid = calloc((size_t)md.verts + 1, 1);
    pe_imp_pose(&md, f.tr, (const int (*)[3])f.ang, f.n, w, valid);
    snprintf(path, sizeof path, "%s/%s.tri", dir, name);
    FILE *o = fopen(path, "w");
    for (int i = 0; o && i < md.pk[0] + md.pk[1]; i++) {
        const PeImpPrim *pr = &md.D[i];
        const int corners = i < md.pk[0] ? 4 : 3;
        int ok = 1;
        for (int j = 0; j < corners; j++) ok &= pr->idx[j] < md.verts && valid[pr->idx[j]];
        if (!ok) continue;
        static const int tri[2][3] = {{0, 1, 2}, {1, 3, 2}};
        for (int t = 0; t < (corners == 4 ? 2 : 1); t++) {
            fputc('t', o);
            for (int j = 0; j < 3; j++) fprintf(o, " %.1f %.1f %.1f", w[pr->idx[tri[t][j]]][0], w[pr->idx[tri[t][j]]][1], w[pr->idx[tri[t][j]]][2]);
            fputc('\n', o);
        }
    }
    if (o) fclose(o);
    free(w), free(valid), pe_imp_md_free(&md);
}

/* Aya's frame where her hands come closest (a two-handed hold), for the second snapshot */
static void hands_frame(const PeImpBuf *aya, int *row, int *frame) {
    PeImpRec *recs = NULL;
    PeImpMd md;
    double best = 1e30;
    *row = 0x15, *frame = 0;
    if (pe_imp_records(aya, 0x0C, &recs) < 1 || pe_imp_md_decode(aya, recs[0].off, &md)) { free(recs); return; }
    free(recs);
    const int hl = g_pe1_skeleton.bone[PE_JOINT_HAND_L], hr = g_pe1_skeleton.bone[PE_JOINT_HAND_R];
    for (int r = 0; r < 256; r++) {
        const int off = row_offset(aya, r);
        if (off < 0 || (uint32_t)off + 3 > aya->n) continue;
        for (int fr = 0; fr < aya->b[off + 2]; fr += 4) {
            PeImpFrame f;
            PeM3 rot[PE_IMP_PARTS_MAX];
            double pos[PE_IMP_PARTS_MAX][3];
            uint8_t has[PE_IMP_PARTS_MAX];
            if (pe_imp_anim_frame(aya, (uint32_t)off, fr, &f)) break;
            pe_imp_pose_mats(&md, f.tr, (const int (*)[3])f.ang, f.n, rot, pos, has);
            if (!has[hl] || !has[hr]) continue;
            const double d = hypot(hypot(pos[hl][0] - pos[hr][0], pos[hl][1] - pos[hr][1]), pos[hl][2] - pos[hr][2]);
            if (d < best) best = d, *row = r, *frame = fr;
        }
    }
    pe_imp_md_free(&md);
}

static int wanted(const char *name) {
    const char *only = getenv("PE_TEST_PE1_SKINS");
    if (!only || !*only) only = "daniel,baker,ben,wayne,klamp";
    const size_t len = strlen(name);
    for (const char *p = only; (p = strstr(p, name)); p += len)
        if ((p == only || p[-1] == ',') && (p[len] == ',' || !p[len])) return 1;
    return 0;
}

static int leg_length(const PeImpBuf *bundle, int *out) {
    PeImpRec *recs = NULL;
    PeImpMd md;
    if (pe_imp_records(bundle, 0x0C, &recs) < 1 || pe_imp_md_decode(bundle, recs[0].off, &md)) { free(recs); return -1; }
    free(recs);
    out[0] = md.ptab[23].tz + md.ptab[24].tz, out[1] = md.ptab[27].tz + md.ptab[28].tz;
    pe_imp_md_free(&md);
    return 0;
}

/* The ankles of every frame of every row against Aya's: the farthest apart, share of her height
 * (*off), and the most a knee moves between two frames beyond what hers does (*jump). */
static int ankles(const PeImpBuf *aya, const PeImpBuf *skin, double *off, double *jump) {
    static const int knee[2] = {23, 27}, ankle[2] = {24, 28};
    const PeImpBuf *b[2] = {aya, skin};
    PeImpMd md[2];
    int frames = 0;
    *off = *jump = 0;
    for (int i = 0; i < 2; i++) {
        PeImpRec *recs = NULL;
        if (pe_imp_records(b[i], 0x0C, &recs) < 1 || pe_imp_md_decode(b[i], recs[0].off, &md[i])) { free(recs); return 0; }
        free(recs);
    }
    for (int row = 0; row < 256; row++) {
        const int at[2] = {row_offset(aya, row), row_offset(skin, row)};
        double was[2][2][3];
        if (at[0] < 0 || at[1] < 0) continue;
        CHECK(aya->b[at[0] + 2] == skin->b[at[1] + 2]);
        for (int fr = 0; fr < aya->b[at[0] + 2]; fr++, frames++) {
            double pos[2][PE_IMP_PARTS_MAX][3];
            for (int i = 0; i < 2; i++) {
                PeImpFrame f;
                PeM3 rot[PE_IMP_PARTS_MAX];
                uint8_t has[PE_IMP_PARTS_MAX];
                if (pe_imp_anim_frame(b[i], (uint32_t)at[i], fr, &f)) return 0;
                pe_imp_pose_mats(&md[i], f.tr, (const int (*)[3])f.ang, f.n, rot, pos[i], has);
            }
            for (int s = 0; s < 2; s++) {
                double d = 0, m[2] = {0, 0};
                for (int c = 0; c < 3; c++) {
                    d += pow(pos[1][ankle[s]][c] - pos[0][ankle[s]][c], 2);
                    for (int i = 0; i < 2 && fr; i++) m[i] += pow(pos[i][knee[s]][c] - was[i][s][c], 2);
                    for (int i = 0; i < 2; i++) was[i][s][c] = pos[i][knee[s]][c];
                }
                if (sqrt(d) > *off) *off = sqrt(d);
                if (sqrt(m[1]) - sqrt(m[0]) > *jump) *jump = sqrt(m[1]) - sqrt(m[0]);
            }
        }
    }
    pe_imp_md_free(&md[0]), pe_imp_md_free(&md[1]);
    return frames;
}

/* The costume's animations, and that a row missing, of another length or with a hand moved is seen. */
static void animations(PeImpPe *pe, PeSkinOut *built) {
    Pe1AnimCheck a;
    char why[200] = "";
    CHECK(!pe1_anim_check(pe, built, NULL, NULL, &a, why, sizeof why));
    printf("    %d of her animations, %d of days, %d of rooms, %d of dresses, %d frames: hands at most %.2f%% of her height off (%.1f degrees), "
           "ankles %.2f%%, a joint moving %.2f%% more between frames\n", a.rows[PE1_ANIM_AYA], a.rows[PE1_ANIM_DAY], a.rows[PE1_ANIM_ROOM],
           a.rows[PE1_ANIM_DRESS], a.frames, 100 * a.hand.hand, a.turn.turn, 100 * a.foot.foot, 100 * a.jump.jump);
    if (a.faults) fprintf(stderr, "%s\n", a.why);
    CHECK(!a.faults && a.rows[PE1_ANIM_AYA] > 10 && a.rows[PE1_ANIM_DAY] > 50 && a.rows[PE1_ANIM_ROOM] > 0 && a.rows[PE1_ANIM_DRESS] > 0);
    CHECK(a.hand.hand < 0.025 && a.turn.turn < 2.5 && a.foot.foot < 0.01);

    uint8_t *rooms = built->rooms.b;                       /* a room's animation gone */
    CHECK(built->room_rows > 2);
    rooms[8] ^= 1;
    CHECK(!pe1_anim_check(pe, built, NULL, NULL, &a, why, sizeof why) && a.faults >= 1 && strstr(a.why, "has no copy"));
    rooms[8] ^= 1;
    const int idle = row_offset(&built->model, 0x15), walk = row_offset(&built->model, 0x16);
    CHECK(idle > 0 && walk > 0);
    built->model.b[idle + 1]--;                            /* one for another skeleton */
    CHECK(!pe1_anim_check(pe, built, NULL, NULL, &a, why, sizeof why) && a.faults == 1 && strstr(a.why, "number of bones"));
    built->model.b[idle + 1]++;
    built->model.b[walk + 2]--;                            /* one shorter */
    CHECK(!pe1_anim_check(pe, built, NULL, NULL, &a, why, sizeof why) && a.faults == 1 && strstr(a.why, "another length"));
    built->model.b[walk + 2]++;
    built->model.b[walk + 4] ^= 1;                         /* its hit moved */
    CHECK(!pe1_anim_check(pe, built, NULL, NULL, &a, why, sizeof why) && a.faults == 1 && strstr(a.why, "hit window"));
    built->model.b[walk + 4] ^= 1;
    PeImpRec *recs = NULL;                                 /* a longer forearm, her animations as they were */
    CHECK(pe_imp_records(&built->model, 0x0C, &recs) > 0);
    PeImpMd md;
    CHECK(!pe_imp_md_decode(&built->model, recs[0].off, &md));
    const int32_t tz = md.ptab[6].tz;
    int at = -1;
    for (uint32_t i = recs[0].off; i + 4 <= built->model.n && at < 0; i += 4)     /* the hand's entry in the part table */
        if (i + 8 * 4 < built->model.n && !memcmp(built->model.b + i, &tz, 4)) {
            PeImpMd moved;
            const int32_t longer = tz * 2;
            memcpy(built->model.b + i, &longer, 4);
            if (!pe_imp_md_decode(&built->model, recs[0].off, &moved)) { if (moved.ptab[6].tz == longer) at = (int)i; pe_imp_md_free(&moved); }
            if (at < 0) memcpy(built->model.b + i, &tz, 4);
        }
    CHECK(at > 0);
    CHECK(!pe1_anim_check(pe, built, NULL, NULL, &a, why, sizeof why) && !a.faults && a.hand.hand > 0.05);
    if (at > 0) memcpy(built->model.b + at, &tz, 4);
    CHECK(!pe1_anim_check(pe, built, NULL, NULL, &a, why, sizeof why) && !a.faults && a.hand.hand < 0.025);
    pe_imp_md_free(&md), free(recs);
}

int main(void) {
    const char *disc1 = getenv("PE_TEST_DISC");
    if (!disc1 || !*disc1) { printf("PE_TEST_DISC not set: skipped\n"); return 77; }
    char disc2[1200], why[300] = "";
    int16_t normals[240][4];
    PeImpBuf aya;
    CHECK(!normal_table(normals));
    snprintf(disc2, sizeof disc2, "%s", disc1);
    char *d1 = strstr(disc2, "Disc 1");
    if (d1) d1[5] = '2';
    PeImpPe *pe = pe_imp_pe_open(disc1, d1 ? disc2 : NULL, why, sizeof why);
    if (!pe) { fprintf(stderr, "%s\n", why); return 1; }
    if (getenv("PE_TEST_ROOMS")) pe_imp_pe_set_rooms(pe, atoi(getenv("PE_TEST_ROOMS")));
    CHECK(!pe_imp_pe_image(pe, 20, &aya));
    int aya_leg[2];
    CHECK(!leg_length(&aya, aya_leg));
    const char *snap_dir = getenv("PE_SNAP");
    int hold_row = 0x15, hold_frame = 0;
    if (snap_dir && *snap_dir) {
        hands_frame(&aya, &hold_row, &hold_frame);
        printf("snapshots in %s: idle (row 0x15) and hands together (row 0x%02X frame %d)\n", snap_dir, hold_row, hold_frame);
        snap(&aya, 0x15, 0, snap_dir, "aya_idle"), snap(&aya, hold_row, hold_frame, snap_dir, "aya_hold");
    }

    double gap_rigid = 0, gap_own = 0, gap_bound = 0, gap_width = 0, wide_bound = 0, wide_width = 0, wide_tight = 0;
    double stretch_rigid = 0, stretch_own = 0;
    int built = 0;
    printf("%-10s %-8s %7s %6s %6s %6s %6s  %-6s  %s\n", "character", "fit", "stretch", "gap%", "feet%", "hands%", "width%", "", "log");
    for (int i = 0; i < (int)(sizeof s_pe1_skins / sizeof s_pe1_skins[0]); i++) {
        const PePe1SkinSource *s = &s_pe1_skins[i];
        const Pe1NpcSpec spec = {s->folder, s->map, s->slot, s->disc, s->gown_follow};
        PeSkinOut npc, fits[NFITS];
        PeImpModel m;
        PeImpBody body;
        PeImpJoints j;
        PeImpRig rig;
        Pe1FitCheck c[NFITS + 1];
        if (!wanted(s->folder)) continue;
        if (pe1_npc_skin_build(pe, &spec, NULL, &npc, why, sizeof why)) { fprintf(stderr, "%s: %s\n", s->folder, why); s_fail = 1; continue; }
        if (model_of(&npc.model, &m, why, sizeof why) || pe_imp_body_of_model(&m, &body, why, sizeof why) ||
            pe_imp_recognise(&body, &j, why, sizeof why) != 1 || pe_imp_rig_from_joints(&body, &j, s->folder, &rig, why, sizeof why)) {
            fprintf(stderr, "%s: %s\n", s->folder, why);
            s_fail = 1;
            pe_skin_files_free(&npc), pe_imp_model_free(&m);
            continue;
        }
        const PeSkinFitOptions opts[NFITS] = {{0}, {.proportions = 1}, {.proportions = 1, .bind = 1},
                                              {.proportions = 1, .bind = 1, .width = 1},
                                              {.proportions = 1, .bind = 1, .width = 1, .clearance = PE_SKIN_WIDTH_TIGHT}};
        int ok = 1, made = 0;
        for (int f = 0; f < NFITS && ok; f++) {
            if (pe_skin_build_with(pe, &m, &rig, (const int16_t (*)[4])normals, f ? &opts[f] : NULL, NULL, &fits[f], why, sizeof why) ||
                pe1_fit_check(&aya, &fits[f].model, 0, NULL, &c[f], why, sizeof why)) {
                fprintf(stderr, "%s: %s fit: %s\n", s->folder, fit_name[f], why);
                s_fail = 1, ok = 0;
            } else made++;
        }
        if (!ok) for (int f = 0; f < made; f++) pe_skin_files_free(&fits[f]);
        if (ok) {
            CHECK(!pe1_fit_check(&aya, &npc.model, 0, NULL, &c[NFITS], why, sizeof why));
            static const char *v[3] = {"pass", "warn", "refuse"};
            char st[NFITS][16];
            for (int f = 0; f <= NFITS; f++)
                printf("%-10s %-8s %7s %6.2f %6.2f %6.2f %6.2f  %-6s  %s\n", f ? "" : s->folder, f < NFITS ? fit_name[f] : "npc skin",
                       f < NFITS ? (snprintf(st[f], sizeof st[f], "%.2fx", exp(fits[f].stretch)), st[f]) : "", 100 * c[f].gap,
                       100 * c[f].feet, 100 * c[f].hands, 100 * c[f].width, v[c[f].verdict], f < NFITS ? fits[f].log : "");
            if (getenv("PE_WHY")) for (int f = 0; f <= NFITS; f++) printf("    %s\n", c[f].why);
            int leg[2];
            CHECK(!leg_length(&fits[1].model, leg));
            /* her hip height: each leg within a unit or two of hers (rounding) */
            CHECK(abs(leg[0] - aya_leg[0]) <= 2 && abs(leg[1] - aya_leg[1]) <= 2);
            double off, jump;
            const int nf = ankles(&aya, &fits[1].model, &off, &jump);
            printf("    ankles in %d frames: at most %.2f%% of her height off hers; a knee moves at most %.2f%% more between frames; room rows %d (rigid %d)\n",
                   nf, 100 * off / c[1].height, 100 * jump / c[1].height, fits[1].room_rows, fits[0].room_rows);
            CHECK(nf > 100 && off < 0.01 * c[1].height && jump < 0.03 * c[1].height);
            CHECK(fits[1].anims > 80 && fits[0].anims == fits[1].anims);
            CHECK(fits[0].anim_hand < 0.05);                      /* the rigid fit: dress arms a little off hers, none twisted */
            animations(pe, &fits[3]);
            CHECK(c[1].hands < 0.01);                             /* where hers meet, the costume's do */
            CHECK(c[1].feet <= c[0].feet + 0.005);                /* her floor: as the rigid fit's soles */
            CHECK(fits[1].room_rows >= fits[0].room_rows);        /* and rooms' rows for her own skeleton, where the scan has any */
            if (snap_dir && *snap_dir) {
                char nm[96];
                for (int f = 0; f < NFITS; f++) {
                    snprintf(nm, sizeof nm, "%s_%s_idle", s->folder, fit_name[f]), snap(&fits[f].model, 0x15, 0, snap_dir, nm);
                    snprintf(nm, sizeof nm, "%s_%s_hold", s->folder, fit_name[f]), snap(&fits[f].model, hold_row, hold_frame, snap_dir, nm);
                }
            }
            gap_rigid += c[0].gap, gap_own += c[1].gap, gap_bound += c[2].gap, gap_width += c[3].gap, built++;
            wide_bound += c[2].width, wide_width += c[3].width, wide_tight += c[4].width;
            stretch_rigid += fits[0].stretch, stretch_own += fits[1].stretch;
            /* the joints open about as much: within a share of her height of the rigid fit's */
            CHECK(c[1].gap <= c[0].gap + GAP_SLACK);
            /* bound across joints, no joint opens more than without */
            CHECK(c[2].gap <= c[1].gap + 0.001 && fits[2].bound > 0);
            /* sized across to Aya's, no part wider than before, and the joints no worse */
            CHECK(c[3].width <= c[2].width + 0.001 && c[3].gap <= c[2].gap + 0.002);
            CHECK(c[4].width <= c[3].width + 0.001 && c[4].gap <= c[2].gap + 0.002);   /* tight: narrower still */
            for (int f = 0; f < NFITS; f++) pe_skin_files_free(&fits[f]);
        }
        pe_skin_files_free(&npc), pe_imp_model_free(&m);
    }
    printf("over %d characters: the worst stretch, mean %.2fx rigid, %.2fx own proportions; joint gap summed %.2f%% rigid, "
           "%.2f%% own, %.2f%% bound, %.2f%% width; wider than Aya summed %.2f%% bound, %.2f%% width (loose), %.2f%% tight\n", built,
           exp(stretch_rigid / (built ? built : 1)), exp(stretch_own / (built ? built : 1)), 100 * gap_rigid, 100 * gap_own,
           100 * gap_bound, 100 * gap_width, 100 * wide_bound, 100 * wide_width, 100 * wide_tight);
    CHECK(built > 0);
    CHECK(stretch_own < stretch_rigid);
    CHECK(gap_bound < 0.75 * gap_own);       /* and the joints open clearly less over all */
    CHECK(wide_width < 0.75 * wide_bound);   /* loose (the default): the parts clearly narrower over all */
    CHECK(wide_tight < 0.5 * wide_bound);    /* tight: under half */
    pe_imp_buf_free(&aya);
    pe_imp_pe_close(pe);
    if (s_fail) return 1;
    printf("proportions: ok\n");
    return 0;
}
