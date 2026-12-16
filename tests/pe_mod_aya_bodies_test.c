/* The names of the parts of Aya's bodies (pe_wardrobe/adapters/pe1/pe1_bodies.c), against the models
 * on the disc (PE_TEST_DISC): which part hangs from which, which side it is on, how high it is, and
 * that the grip sits in her right hand where pe1_body_grip_to_hand says in every one of her moves. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pe_imp_pe.h"
#include "adapters/pe1/pe1_bodies.h"

static int s_fail;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); s_fail = 1; } } while (0)
enum { IDLE = 0x15 };

static int named(const Pe1Body *b, const char *name) {
    for (int p = 0; p < b->parts; p++) if (!strcmp(b->part[p], name)) return p;
    return -1;
}

/* A limb, from its end to the body: each must hang from the next. */
static void chain(const Pe1Body *b, const int *parent, const char *const *names, int n) {
    for (int i = 0; i + 1 < n; i++) {
        const int p = named(b, names[i]);
        if (p < 0 || parent[p] != named(b, names[i + 1]))
            printf("%s: \"%s\" (%d) doesn't hang from \"%s\"\n", b->name, names[i], p, names[i + 1]), s_fail = 1;
    }
}

static void names_test(void) {
    for (int i = 0; i < PE1_BODIES; i++) {
        const Pe1Body *b = &g_pe1_body[i];
        for (int p = 0; p < b->parts; p++) {
            CHECK(b->part[p] && b->part[p][0]);
            for (int q = 0; q < p; q++) CHECK(strcmp(b->part[p], b->part[q]));
        }
        CHECK(b->hand_l == named(b, "left hand") && b->hand_r == named(b, "right hand") && b->head == named(b, "head"));
        CHECK(b->foot_l == named(b, "left foot") && b->foot_r == named(b, "right foot") && b->grip_r == named(b, "right grip"));
    }
    CHECK(pe1_body_of(29, 1) == &g_pe1_body[PE1_BODY_USUAL] && pe1_body_of(31, 1) == &g_pe1_body[PE1_BODY_EVENING]);
    CHECK(pe1_body_of(23, 24) == &g_pe1_body[PE1_BODY_LONG] && pe1_body_of(31, 11) == &g_pe1_body[PE1_BODY_TRANSFORMED]);
    CHECK(pe1_body_of(33, 0) == &g_pe1_body[PE1_BODY_USUAL]);                 /* a costume with more parts and a grip */
    CHECK(!pe1_body_of(29, 12) && !pe1_body_of(12, 0) && !pe1_body_of(0, 0));
}

static void disc_test(PeImpPe *pe, const Pe1Body *b) {
    PeImpBuf blob;
    PeImpRec *models = NULL, *rows = NULL;
    PeImpMd m;
    int parent[PE_IMP_PARTS_MAX], checked = 0;
    CHECK(!pe_imp_pe_image(pe, b->image, &blob));
    CHECK(pe_imp_records(&blob, 0x0C, &models) > 0 && !pe_imp_md_decode(&blob, models[0].off, &m));
    CHECK(m.parts == b->parts && !pe_imp_parents(&m, parent));
    CHECK(pe1_body_of(m.parts, m.ptab[PE1_PART_GRIP_R].vc) == b);
    static const char *const limb[][6] = {
        {"left hand", "left forearm", "left upper arm", "left shoulder", "left shoulder joint", "chest"},
        {"right hand", "right forearm", "right upper arm", "right shoulder", "right shoulder joint", "chest"},
        {"left foot", "left shin", "left thigh", "left hip joint", "hips", "root"},
        {"right foot", "right shin", "right thigh", "right hip joint", "hips", "root"}};
    for (int i = 0; i < 4; i++) chain(b, parent, limb[i], 6);
    chain(b, parent, (const char *const[]){"head", "neck", "chest", "root"}, 4);
    if (b->grip_r >= 0) chain(b, parent, (const char *const[]){"right grip end", "right grip", "right grip joint", "right hand"}, 4);
    /* a joint is never drawn and a part with another name always is */
    for (int p = 0; p < b->parts; p++) {
        const int joint = strstr(b->part[p], "joint") || strstr(b->part[p], "grip") || !p;
        if (m.ptab[p].vis == joint && !(joint && m.ptab[p].vc == 2)) printf("%s: \"%s\" (%d) drawn: %d\n", b->name, b->part[p], p, m.ptab[p].vis), s_fail = 1;
    }
    const int n = pe_imp_records(&blob, 0x10, &rows);
    for (int i = 0; i < n; i++)
        for (int f = 0; f < blob.b[rows[i].off + 2]; f++) {
            PeImpFrame fr;
            PeM3 rot[PE_IMP_PARTS_MAX], back, turn;
            double pos[PE_IMP_PARTS_MAX][3], d[3], at[3];
            uint8_t has[PE_IMP_PARTS_MAX];
            if (pe_imp_anim_frame(&blob, rows[i].off, f, &fr) || fr.n != m.parts) continue;
            pe_imp_pose_mats(&m, fr.tr, (const int (*)[3])fr.ang, fr.n, rot, pos, has);
            if (rows[i].slot == IDLE && !f) {
                /* standing: she faces -z, up is -y, so her right is at -x; her feet are lowest, her hands between */
                CHECK(pos[b->hand_r][0] < pos[0][0] && pos[b->hand_l][0] > pos[0][0]);
                if (b != &g_pe1_body[PE1_BODY_TRANSFORMED]) {             /* she floats, curled up */
                    for (int p = 0; p < b->parts; p++) CHECK(p == b->foot_l || p == b->foot_r || (pos[p][1] < pos[b->foot_l][1] && pos[p][1] < pos[b->foot_r][1]));
                    CHECK(pos[b->head][1] < pos[b->hand_r][1] && pos[b->hand_r][1] < pos[b->foot_r][1] - 150);
                    CHECK(pos[b->foot_r][0] < pos[b->foot_l][0]);
                }
            }
            if (b->grip_r < 0) continue;
            pe_imp_transpose(rot[b->hand_r], back);
            pe_imp_mm(back, rot[b->grip_r], turn);
            for (int a = 0; a < 3; a++) d[a] = pos[b->grip_r][a] - pos[b->hand_r][a];
            pe_imp_mv(back, d, at);
            for (int a = 0; a < 3; a++) {
                /* a point 100 along each axis of the grip, both ways round */
                int16_t v[3] = {a == 0 ? 100 : 0, a == 1 ? 100 : 0, a == 2 ? 100 : 0};
                double dir[3] = {a == 0, a == 1, a == 2}, off = 0;
                pe1_body_grip_to_hand(v, dir);
                for (int k = 0; k < 3; k++) {
                    off = fmax(off, fabs(v[k] - (100 * turn[k][a] + at[k])));
                    CHECK(fabs(dir[k] - turn[k][a]) < 0.2);
                }
                CHECK(off < 18);                                             /* in one move (0x0D) she turns it 10 degrees */
            }
            checked++;
        }
    CHECK(b->grip_r < 0 || checked > 400);
    printf("%s: %d parts, the grip checked in %d frames\n", b->name, b->parts, checked);
    free(models), free(rows);
    pe_imp_md_free(&m), pe_imp_buf_free(&blob);
}

int main(void) {
    const char *disc = getenv("PE_TEST_DISC");
    names_test();
    if (disc && *disc) {
        char why[200] = "";
        PeImpPe *pe = pe_imp_pe_open(disc, NULL, why, sizeof why);
        if (!pe) printf("FAIL %s\n", why), s_fail = 1;
        for (int i = 0; pe && i < PE1_BODIES; i++) disc_test(pe, &g_pe1_body[i]);
        if (pe) pe_imp_pe_close(pe);
    } else printf("PE_TEST_DISC not set: the models skipped\n");
    if (!s_fail) printf("aya bodies: ok\n");
    return s_fail;
}
