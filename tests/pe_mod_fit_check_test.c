/* The costume check (mods/pe_wardrobe/adapters/pe1/pe1_fit_check.c).
 *
 * Without discs: made-up 29-part models on Aya's numbering, where each measure (a joint opening, a
 * sole off the floor, hands apart) is set up on purpose and must come out as built.
 * With PE_TEST_DISC (Parasite Eve USA disc 1 .cue): Aya against herself must measure nothing, and
 * Parasite Eve's own characters as costumes (pe1_npc_skin.c) are measured and listed. Those are
 * reported, not judged: the limits are starting values. PE_TEST_PE1_SKINS limits which. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "pe_imp_pe.h"
#include "adapters/pe1/pe1_fit_check.h"
#include "adapters/pe1/pe1_npc_skin.h"
#include "adapters/pe1/pe1_skins_table.h"

static int s_fail;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "%s:%d: CHECK(%s)\n", __FILE__, __LINE__, #c); s_fail = 1; } } while (0)

enum { PARTS = 29, THIGH = 22, SHIN = 23, FOOT = 24, HAND_R = 16 };

typedef struct { int part; int16_t v[3]; } Vert;

/* A chain 0 -> 1 -> ... -> 28 (each part the child of the one before), vertices given per part. */
static void make(PeImpMd *md, const Vert *vs, int nv, const int32_t *tz) {
    memset(md, 0, sizeof *md);
    md->parts = PARTS, md->verts = nv, md->ncmds = PARTS;
    md->V = calloc((size_t)nv, sizeof *md->V);
    md->cmds = calloc(PARTS, 1);
    md->D = calloc(1, sizeof *md->D);
    for (int i = 0; i < PARTS; i++) md->cmds[i] = (int8_t)i;
    int at = 0;
    for (int p = 0; p < PARTS; p++) {
        md->ptab[p].vs = (uint16_t)at, md->ptab[p].vis = 1, md->ptab[p].tz = tz ? tz[p] : 0;
        for (int i = 0; i < nv; i++)
            if (vs[i].part == p) memcpy(md->V[at++], vs[i].v, sizeof vs[i].v);
        md->ptab[p].vc = (uint16_t)(at - md->ptab[p].vs);
    }
}

/* w: how far the thigh's and shin's side vertices sit from the bone; drop: the foot moved down. */
static void body(PeImpMd *md, int w, int drop, const int32_t *tz) {
    const Vert vs[] = {
        {0, {0, 0, 0}}, {0, {0, -400, 0}},                         /* the root; with the side vertices 400 + w tall */
        {THIGH, {0, 0, 0}}, {THIGH, {0, (int16_t)w, 200}}, {THIGH, {0, 0, 200}},
        {SHIN, {0, 0, 0}}, {SHIN, {0, (int16_t)w, 0}}, {SHIN, {0, 0, 200}},
        {FOOT, {0, (int16_t)drop, 0}}, {FOOT, {0, (int16_t)drop, 40}},
    };
    make(md, vs, (int)(sizeof vs / sizeof vs[0]), tz);
}

static void frames(PeImpFrame *idle, PeImpFrame *bent) {
    memset(idle, 0, sizeof *idle), memset(bent, 0, sizeof *bent);
    idle->n = bent->n = PARTS;
    bent->ang[SHIN][0] = 1024;                                    /* the knee bent a quarter turn */
}

static void made_up(void) {
    static int32_t tz[PARTS];
    PeImpMd aya, same, wide, low, reach;
    PeImpFrame idle, bent;
    Pe1FitCheck c;
    char err[160];
    frames(&idle, &bent);
    tz[SHIN] = 200, tz[FOOT] = 200;
    const Pe1FitPose poses[2] = {{&idle, &idle, 0x15, 0}, {&bent, &bent, 0x16, 4}};
    body(&aya, 10, 0, tz), body(&same, 10, 0, tz);
    body(&wide, 20, 0, tz);                                       /* side vertices twice as far out */
    body(&low, 10, 24, tz);                                       /* the foot 24 units down */
    int32_t tz2[PARTS];
    memcpy(tz2, tz, sizeof tz2), tz2[HAND_R] = 40;                /* the right hand 40 units from the left */
    body(&reach, 10, 0, tz2);

    CHECK(!pe1_fit_measure(&aya, &same, poses, 2, NULL, &c, err, sizeof err));
    CHECK(c.poses == 2 && fabs(c.height - 410) < 1e-9);
    CHECK(c.gap < 1e-9 && c.feet < 1e-9 && c.hands < 1e-9 && c.verdict == PE1_FIT_PASS && !c.why[0]);

    /* Bent, the shin's side vertex sits w from the thigh's nearest (the joint): 20 for the costume,
     * 10 for Aya, so 10/410 = 2.4% beyond hers, a warning. */
    CHECK(!pe1_fit_measure(&aya, &wide, poses, 2, NULL, &c, err, sizeof err));
    CHECK(fabs(c.gap - 10.0 / 410) < 1e-9 && c.gap_part == SHIN && c.gap_row == 0x16 && c.gap_frame == 4);
    CHECK(c.verdict == PE1_FIT_WARN && strstr(c.why, "part 23"));

    /* A sole 24 units off hers: 5.9%, refused. */
    CHECK(!pe1_fit_measure(&aya, &low, poses, 2, NULL, &c, err, sizeof err));
    CHECK(fabs(c.feet - 24.0 / 410) < 1e-9 && c.verdict == PE1_FIT_REFUSE && strstr(c.why, "sole"));

    /* Aya's hands meet (both at one point); the costume's are 40 apart: 9.8%, refused. */
    CHECK(!pe1_fit_measure(&aya, &reach, poses, 2, NULL, &c, err, sizeof err));
    CHECK(fabs(c.hands - 40.0 / 410) < 1e-9 && c.verdict == PE1_FIT_REFUSE && strstr(c.why, "hands"));

    /* Looser limits pass the same costume. */
    const Pe1FitLimits loose = {1, 1, 1, 1, 1, 1};
    CHECK(!pe1_fit_measure(&aya, &reach, poses, 2, &loose, &c, err, sizeof err) && c.verdict == PE1_FIT_PASS);

    /* A model on another skeleton is refused with a reason. */
    PeImpMd other = same;
    other.parts = 28;
    CHECK(pe1_fit_measure(&aya, &other, poses, 2, NULL, &c, err, sizeof err) == -1 && strstr(err, "parts"));
    CHECK(pe1_fit_measure(&aya, &same, poses, 0, NULL, &c, err, sizeof err) == -1);

    PeImpMd *all[] = {&aya, &same, &wide, &low, &reach};
    for (int i = 0; i < 5; i++) pe_imp_md_free(all[i]);
    printf("made-up models: ok\n");
}

static int wanted(const char *name) {
    const char *only = getenv("PE_TEST_PE1_SKINS");
    size_t len = strlen(name);
    if (!only || !*only) return 1;
    for (const char *p = only; (p = strstr(p, name)); p += len)
        if ((p == only || p[-1] == ',') && (p[len] == ',' || !p[len])) return 1;
    return 0;
}

static const char *verdict_name(int v) { return v == PE1_FIT_PASS ? "pass" : v == PE1_FIT_WARN ? "warn" : "refuse"; }

static void on_disc(const char *disc1) {
    char disc2[1200], why[300] = "";
    PeImpBuf aya;
    Pe1FitCheck c;
    snprintf(disc2, sizeof disc2, "%s", disc1);
    char *d1 = strstr(disc2, "Disc 1");
    if (d1) d1[5] = '2';
    PeImpPe *pe = pe_imp_pe_open(disc1, d1 ? disc2 : NULL, why, sizeof why);
    if (!pe) { fprintf(stderr, "%s\n", why); s_fail = 1; return; }
    if (getenv("PE_TEST_ROOMS")) pe_imp_pe_set_rooms(pe, atoi(getenv("PE_TEST_ROOMS")));
    CHECK(!pe_imp_pe_image(pe, 20, &aya));

    clock_t t0 = clock();
    CHECK(!pe1_fit_check(&aya, &aya, 0, NULL, &c, why, sizeof why));
    printf("Aya against herself: %d frames, height %.0f, gap %.4f feet %.4f hands %.4f, %s (%.2fs)\n", c.poses, c.height,
           c.gap, c.feet, c.hands, verdict_name(c.verdict), (double)(clock() - t0) / CLOCKS_PER_SEC);
    CHECK(c.poses > 10 && c.gap < 1e-9 && c.feet < 1e-9 && c.hands < 1e-9 && c.verdict == PE1_FIT_PASS);

    printf("%-14s %6s %6s %6s  %-6s  %s\n", "costume", "gap%", "feet%", "hands%", "", "why");
    for (int i = 0; i < (int)(sizeof s_pe1_skins / sizeof s_pe1_skins[0]); i++) {
        const PePe1SkinSource *s = &s_pe1_skins[i];
        const Pe1NpcSpec spec = {s->folder, s->map, s->slot, s->disc, s->gown_follow};
        PeSkinOut out;
        if (!wanted(s->folder)) continue;
        if (pe1_npc_skin_build(pe, &spec, NULL, &out, why, sizeof why)) { printf("%-14s build: %s\n", s->folder, why); continue; }
        if (pe1_fit_check(&aya, &out.model, 0, NULL, &c, why, sizeof why)) printf("%-14s check: %s\n", s->folder, why);
        else printf("%-14s %6.2f %6.2f %6.2f  %-6s  %s\n", s->folder, 100 * c.gap, 100 * c.feet, 100 * c.hands,
                    verdict_name(c.verdict), c.why);
        pe_skin_files_free(&out);
    }
    pe_imp_buf_free(&aya);
    pe_imp_pe_close(pe);
}

int main(void) {
    made_up();
    const char *disc = getenv("PE_TEST_DISC");
    if (disc && *disc) on_disc(disc);
    else printf("PE_TEST_DISC not set: the disc part is skipped\n");
    if (s_fail) return 1;
    printf("fit check: ok\n");
    return 0;
}
