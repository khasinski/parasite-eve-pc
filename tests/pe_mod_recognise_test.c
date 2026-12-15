/* Skeleton recognition (mods/import/core/pe_imp_recognise.c).
 *
 * Without discs: a body on the canonical 15-bone tree the readers of RE1-3, Dino Crisis, FF7 and
 * FF8 build, standing as a person does; the rig made from what is recognised must be the six games'
 * hand-written rigs (all but each game's own fixes: hip_ring, hip_lift, bury_lids). The same body
 * with its bones numbered differently must give the same joints, and shapes that are not people
 * (lying down, no arms, one leg) must be refused with a reason.
 * With PE_TEST_DISC (Parasite Eve USA disc 1 .cue): Aya, in her idle pose, must be recognised as
 * g_pe1_skeleton says, and Parasite Eve's own characters (built as costumes) are listed beside the
 * game's own mapping of Aya's bones onto theirs; at least 29 of the 37 must be recognised.
 * PE_TEST_PE1_SKINS limits which; PE_DUMP=1 prints each skeleton. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pe_imp_recognise.h"
#include "pe_imp_pe.h"
#include "pe_src_re1.h"
#include "pe_src_re2.h"
#include "pe_src_re3.h"
#include "pe_src_dc1.h"
#include "pe_src_ff7.h"
#include "pe_src_ff8.h"
#include "adapters/pe1/pe1_npc_skin.h"
#include "adapters/pe1/pe1_skins_table.h"

static int s_fail;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "%s:%d: CHECK(%s)\n", __FILE__, __LINE__, #c); s_fail = 1; } } while (0)

static const char *k_joint[PE_JOINTS] = {"chest", "neck", "head", "hips", "upper arm L", "forearm L", "hand L",
                                         "upper arm R", "forearm R", "hand R", "thigh L", "shin L", "foot L",
                                         "thigh R", "shin R", "foot R"};

/* ---- the canonical body ---- */
static const int k_parent[15] = {-1, 0, 1, 2, 3, 1, 5, 6, 0, 0, 9, 10, 0, 12, 13};
static const double k_pos[15][3] = {
    {0, -1300, 0}, {0, -1000, 0},                                    /* chest, hips */
    {120, -950, 0}, {120, -500, 0}, {120, -80, 0},                   /* left leg */
    {-120, -950, 0}, {-120, -500, 0}, {-120, -80, 0},                /* right leg */
    {0, -1500, 0},                                                   /* head */
    {200, -1400, 0}, {480, -1400, 0}, {740, -1400, 0},               /* left arm */
    {-200, -1400, 0}, {-480, -1400, 0}, {-740, -1400, 0},            /* right arm */
};

/* A body from positions: each bone's mesh a little box below (or out from) it. order[i]: the
 * number canonical bone i gets. */
static void body(PeImpBody *b, const int *order, int lying) {
    memset(b, 0, sizeof *b);
    b->bones = 15;
    int first = 1;
    for (int i = 0; i < 15; i++) {
        const int o = order ? order[i] : i;
        b->parent[o] = k_parent[i] < 0 ? -1 : (order ? order[k_parent[i]] : k_parent[i]);
        double p[3] = {k_pos[i][0], k_pos[i][1], k_pos[i][2]};
        double lo[3] = {p[0] - 60, p[1] - 40, p[2] - 60}, hi[3] = {p[0] + 60, p[1] + 40, p[2] + 60};
        if (i == 8) lo[1] = -1750;                                   /* the head's top */
        if (i == 4 || i == 7) hi[1] = 0;                             /* the soles */
        if (i == 11) hi[0] = 820;
        if (i == 14) lo[0] = -820;
        if (lying) {
            double t = p[0]; p[0] = p[1], p[1] = t;
            t = lo[0], lo[0] = lo[1], lo[1] = t;
            t = hi[0], hi[0] = hi[1], hi[1] = t;
        }
        memcpy(b->pos[o], p, sizeof p);
        b->verts[o] = 8, b->top[o] = lo[1];
        for (int c = 0; c < 3; c++) {
            if (first || lo[c] < b->lo[c]) b->lo[c] = lo[c];
            if (first || hi[c] > b->hi[c]) b->hi[c] = hi[c];
        }
        first = 0;
    }
}

static int same_seg(const PeImpSeg *a, const PeImpSeg *b) {
    return a->kind == b->kind && a->a == b->a && (a->kind != PE_SEG_MID || a->b == b->b);
}

static void same_rig(const PeImpRig *got, const PeImpRig *want) {
    int ok = got->parts == want->parts;
    for (int p = 0; ok && p < want->parts; p++) {
        const int part = got->part[p].bone == want->part[p].bone && same_seg(&got->part[p].src[0], &want->part[p].src[0]) &&
                         same_seg(&got->part[p].src[1], &want->part[p].src[1]) && same_seg(&got->part[p].dst[0], &want->part[p].dst[0]) &&
                         same_seg(&got->part[p].dst[1], &want->part[p].dst[1]);
        if (!part) fprintf(stderr, "  %s: part %d differs\n", want->name, p);
        if (got->swap[p] != want->swap[p]) fprintf(stderr, "  %s: swap[%d] %d, want %d\n", want->name, p, got->swap[p], want->swap[p]);
        if (got->end_piece[p] != want->end_piece[p]) fprintf(stderr, "  %s: end_piece[%d] %d, want %d\n", want->name, p, got->end_piece[p], want->end_piece[p]);
        if (got->foot[p] != want->foot[p]) fprintf(stderr, "  %s: foot[%d] %d, want %d\n", want->name, p, got->foot[p], want->foot[p]);
        ok &= part && got->swap[p] == want->swap[p] && got->end_piece[p] == want->end_piece[p] && got->foot[p] == want->foot[p];
    }
    ok &= got->torso[0] == want->torso[0] && got->torso[1] == want->torso[1];
    ok &= same_seg(&got->torso_src[0], &want->torso_src[0]) && same_seg(&got->torso_src[1], &want->torso_src[1]);
    ok &= same_seg(&got->torso_dst[0], &want->torso_dst[0]) && same_seg(&got->torso_dst[1], &want->torso_dst[1]);
    ok &= got->hips_part == want->hips_part && got->chest_part == want->chest_part && got->slim_min == want->slim_min;
    ok &= got->ref_foot == want->ref_foot && got->ref_thigh_l == want->ref_thigh_l && got->ref_thigh_r == want->ref_thigh_r;
    printf("  %-10s %s\n", want->name, ok ? "same" : "DIFFERENT");
    if (!ok) s_fail = 1;
}

static void canonical(void) {
    PeImpBody b;
    PeImpJoints j;
    PeImpRig rig;
    char why[160];
    body(&b, NULL, 0);
    CHECK(pe_imp_recognise(&b, &j, why, sizeof why) == 1);
    static const int want[PE_JOINTS] = {0, 8, 8, 1, 9, 10, 11, 12, 13, 14, 2, 3, 4, 5, 6, 7};
    for (int i = 0; i < PE_JOINTS; i++)
        if (j.bone[i] != want[i]) { fprintf(stderr, "  canonical %s: bone %d, want %d\n", k_joint[i], j.bone[i], want[i]); s_fail = 1; }
    CHECK(!pe_imp_rig_from_joints(&b, &j, "recognised", &rig, why, sizeof why));
    printf("the canonical tree's rig against the hand-written ones:\n");
    const PeImpRig *hand[] = {&g_re1_human_rig, &g_re2_human_rig, &g_re3_human_rig, &g_dc1_human_rig, &g_ff7_human_rig, &g_ff8_human_rig};
    for (int i = 0; i < 6; i++) {
        rig.name = hand[i]->name;
        same_rig(&rig, hand[i]);
    }

    /* the same body numbered another way: the same joints, by their new numbers (the limbs below) */
    static const int order[15] = {3, 0, 14, 7, 12, 1, 9, 5, 10, 2, 13, 6, 4, 11, 8};
    PeImpBody r;
    body(&r, order, 0);
    CHECK(pe_imp_recognise(&r, &j, why, sizeof why) == 1);
    for (int i = 0; i < PE_JOINTS; i++)
        if (i < PE_JOINT_UPPER_ARM_L && j.bone[i] != order[want[i]]) {
            fprintf(stderr, "  renumbered %s: bone %d, want %d\n", k_joint[i], j.bone[i], order[want[i]]);
            s_fail = 1;
        }
    /* sides follow the lower-numbered thigh: either way, a whole leg and the arm on its side */
    const int l = j.bone[PE_JOINT_THIGH_L] == order[2] ? 0 : 1;
    for (int k = 0; k < 3; k++) {
        CHECK(j.bone[PE_JOINT_THIGH_L + k] == order[(l ? 5 : 2) + k] && j.bone[PE_JOINT_THIGH_R + k] == order[(l ? 2 : 5) + k]);
        CHECK(j.bone[PE_JOINT_UPPER_ARM_L + k] == order[(l ? 12 : 9) + k] && j.bone[PE_JOINT_UPPER_ARM_R + k] == order[(l ? 9 : 12) + k]);
    }

    /* turned a quarter turn about y (left-right along z, as RE2 is): still recognised cleanly */
    body(&r, NULL, 0);
    for (int i = 0; i < 15; i++) { const double t = r.pos[i][0]; r.pos[i][0] = r.pos[i][2], r.pos[i][2] = t; }
    { const double t = r.lo[0]; r.lo[0] = r.lo[2], r.lo[2] = t; const double u = r.hi[0]; r.hi[0] = r.hi[2], r.hi[2] = u; }
    CHECK(pe_imp_recognise(&r, &j, why, sizeof why) == 1);
    for (int i = 0; i < PE_JOINTS; i++) CHECK(j.bone[i] == want[i]);

    /* both thighs shifted to one side of the hips (as FF8 Kiros's stance): arms stay on their own sides */
    body(&r, NULL, 0);
    for (int i = 2; i <= 7; i++) r.pos[i][0] -= 150;
    CHECK(pe_imp_recognise(&r, &j, why, sizeof why) == 1);
    for (int i = 0; i < PE_JOINTS; i++) CHECK(j.bone[i] == want[i]);

    /* not people */
    body(&r, NULL, 1);
    CHECK(pe_imp_recognise(&r, &j, why, sizeof why) == 0 && strstr(why, "lying"));      /* a T pose lying down */
    body(&r, NULL, 0);
    for (int i = 9; i < 15; i++) r.pos[i][0] = 0, r.parent[i] = 8, r.pos[i][1] = -1500;     /* no arms: all at the head */
    r.lo[0] = -120, r.hi[0] = 120;
    CHECK(pe_imp_recognise(&r, &j, why, sizeof why) == 0 && strstr(why, "arms"));
    body(&r, NULL, 0);
    for (int i = 5; i < 8; i++) r.pos[i][1] = -1000;                                        /* one leg */
    CHECK(pe_imp_recognise(&r, &j, why, sizeof why) == 0 && strstr(why, "legs"));
    r.bones = 9;
    CHECK(pe_imp_recognise(&r, &j, why, sizeof why) == 0);
    printf("canonical body: ok\n");
}

/* ---- Parasite Eve's models ---- */
/* keep: the decoded model is left in *keep (free it) instead of freed */
static int pe_body(const PeImpBuf *bundle, PeImpBody *b, PeImpMd *keep, char *why, size_t n) {
    PeImpRec *recs = NULL;
    PeImpMd md;
    PeImpFrame idle;
    int k = pe_imp_records(bundle, 0x0C, &recs), parent[PE_IMP_PARTS_MAX], idle_off = -1;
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
    pe_imp_pose_mats(&md, idle.tr, (const int (*)[3])idle.ang, idle.n, rot, pos, has);
    pe_imp_pose(&md, idle.tr, (const int (*)[3])idle.ang, idle.n, w, valid);
    memset(b, 0, sizeof *b);
    b->bones = md.parts;
    int first = 1;
    for (int p = 0; p < md.parts; p++) {
        b->parent[p] = parent[p] < 0 ? -1 : parent[p];
        memcpy(b->pos[p], pos[p], sizeof pos[p]);
        for (int i = md.ptab[p].vs; i < md.ptab[p].vs + md.ptab[p].vc && i < md.verts; i++) {
            if (!valid[i]) continue;
            if (!b->verts[p] || w[i][1] < b->top[p]) b->top[p] = w[i][1];
            b->verts[p]++;
            if (md.ptab[p].vc < 3) continue;                         /* a marker: not in the bounds */
            for (int c = 0; c < 3; c++) {
                if (first || w[i][c] < b->lo[c]) b->lo[c] = w[i][c];
                if (first || w[i][c] > b->hi[c]) b->hi[c] = w[i][c];
            }
            first = 0;
        }
    }
    free(w), free(valid);
    if (keep) *keep = md;
    else pe_imp_md_free(&md);
    return 0;
}

static int only_some(void) { const char *o = getenv("PE_TEST_PE1_SKINS"); return o && *o; }

static void print_joints(const char *name, const PeImpJoints *j) {
    printf("  %-14s", name);
    for (int i = 0; i < PE_JOINTS; i++) printf(" %2d", j->bone[i]);
    printf("\n");
}

static void on_disc(const char *disc1) {
    char disc2[1200], why[300] = "";
    PeImpBuf aya;
    PeImpBody b;
    PeImpJoints j;
    snprintf(disc2, sizeof disc2, "%s", disc1);
    char *d1 = strstr(disc2, "Disc 1");
    if (d1) d1[5] = '2';
    PeImpPe *pe = pe_imp_pe_open(disc1, d1 ? disc2 : NULL, why, sizeof why);
    if (!pe) { fprintf(stderr, "%s\n", why); s_fail = 1; return; }
    if (getenv("PE_TEST_ROOMS")) pe_imp_pe_set_rooms(pe, atoi(getenv("PE_TEST_ROOMS")));
    CHECK(!pe_imp_pe_image(pe, 20, &aya));
    printf("Parasite Eve, joints in the order chest neck head hips, arms L then R, legs L then R:\n");
    PeImpMd aya_md;
    CHECK(!pe_body(&aya, &b, &aya_md, why, sizeof why));
    if (getenv("PE_DUMP")) {
        printf("lo %.0f %.0f %.0f hi %.0f %.0f %.0f\n", b.lo[0], b.lo[1], b.lo[2], b.hi[0], b.hi[1], b.hi[2]);
        for (int i = 0; i < b.bones; i++) printf("  %2d parent %2d pos %6.0f %6.0f %6.0f verts %4d top %6.0f\n", i, b.parent[i], b.pos[i][0], b.pos[i][1], b.pos[i][2], b.verts[i], b.top[i]);
    }
    const int r = pe_imp_recognise(&b, &j, why, sizeof why);
    CHECK(r == 1);
    if (r == 1) {
        print_joints("aya", &j);
        /* g_pe1_skeleton's sides are Aya's own; recognition's _L is the lower-numbered thigh */
        for (int i = 0; i < PE_JOINTS; i++)
            if (j.bone[i] != g_pe1_skeleton.bone[i]) { fprintf(stderr, "  aya %s: bone %d, g_pe1_skeleton %d\n", k_joint[i], j.bone[i], g_pe1_skeleton.bone[i]); s_fail = 1; }
    } else fprintf(stderr, "  aya: %s\n", why);
    int people = 0, total = 0, agree = 0, joints = 0;
    for (int i = 0; i < (int)(sizeof s_pe1_skins / sizeof s_pe1_skins[0]); i++) {
        const PePe1SkinSource *s = &s_pe1_skins[i];
        const Pe1NpcSpec spec = {s->folder, s->map, s->slot, s->disc, s->gown_follow};
        PeSkinOut out;
        const char *only = getenv("PE_TEST_PE1_SKINS");
        if (only && *only && !strstr(only, s->folder)) continue;
        if (pe1_npc_skin_build(pe, &spec, NULL, &out, why, sizeof why)) { printf("  %-14s build: %s\n", s->folder, why); continue; }
        total++;
        PeImpMd md;
        if (pe_body(&out.model, &b, &md, why, sizeof why)) { printf("  %-14s %s\n", s->folder, why); pe_skin_files_free(&out); continue; }
        /* the game's own answer: Aya's bones mapped onto this skeleton (pe_imp_semantic_mapping) */
        PeImpMap mp;
        int ref[PE_JOINTS], have_ref = !pe_imp_semantic_mapping(&md, &aya_md, &mp);
        for (int k = 0; k < PE_JOINTS; k++) ref[k] = have_ref ? mp.map[g_pe1_skeleton.bone[k]] : -1;
        if (getenv("PE_DUMP"))
            for (int i = 0; i < b.bones; i++) printf("    %2d parent %2d pos %6.0f %6.0f %6.0f verts %4d top %6.0f\n", i, b.parent[i], b.pos[i][0], b.pos[i][1], b.pos[i][2], b.verts[i], b.top[i]);
        if (pe_imp_recognise(&b, &j, why, sizeof why) != 1) printf("  %-14s not recognised: %s\n", s->folder, why);
        else {
            int same = 0;
            people++, print_joints(s->folder, &j);
            for (int k = 0; k < PE_JOINTS; k++) same += j.bone[k] == ref[k];
            /* the sides may be the other way round from the mapping's: count the better */
            int mirrored = 0;
            for (int k = 0; k < PE_JOINTS; k++) {
                const int m = k >= PE_JOINT_UPPER_ARM_L && k <= PE_JOINT_HAND_L ? k + 3 : k >= PE_JOINT_UPPER_ARM_R && k <= PE_JOINT_HAND_R ? k - 3
                            : k >= PE_JOINT_THIGH_L && k <= PE_JOINT_FOOT_L ? k + 3 : k >= PE_JOINT_THIGH_R ? k - 3 : k;
                mirrored += j.bone[k] == ref[m];
            }
            if (mirrored > same) same = mirrored;
            agree += same, joints += PE_JOINTS;
            if (same < PE_JOINTS) {
                printf("  %-14s", "  mapping");
                for (int k = 0; k < PE_JOINTS; k++) printf(" %2d", ref[k]);
                printf("   (%d of %d agree)\n", same, PE_JOINTS);
            }
        }
        pe_imp_md_free(&md);
        pe_skin_files_free(&out);
    }
    printf("  %d of %d characters recognised; %d of %d of their joints agree with the game's mapping\n", people, total, agree, joints);
    /* A floor, so recognition cannot quietly get worse: of the 37, the 8 left are a long skirt
     * with no feet (2), an arm raised to aim (4: the guns and the knight's lance), arms held in
     * front (the cameraman, charred). The mapping is an animation retarget's, not ground truth:
     * where they differ it is mostly the hand one bone further out (eddie's bone 7 carries the
     * hand's mesh at the wrist; the mapping says 6, at the elbow). */
    if (!only_some()) CHECK(people >= 29);
    pe_imp_md_free(&aya_md);
    pe_imp_buf_free(&aya);
    pe_imp_pe_close(pe);
}

int main(void) {
    canonical();
    const char *disc = getenv("PE_TEST_DISC");
    if (disc && *disc) on_disc(disc);
    else printf("PE_TEST_DISC not set: the disc part is skipped\n");
    if (s_fail) return 1;
    printf("recognise: ok\n");
    return 0;
}
