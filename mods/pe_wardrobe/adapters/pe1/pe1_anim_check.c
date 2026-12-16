/* A built costume's animations against the game's own: see pe1_anim_check.h. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pe1_anim_check.h"

#define MAXP PE_IMP_PARTS_MAX
enum { JACKET = 20, LONG_DRESS = 19, DRESS = 18, DAY_ONE = 0x1F, DAYS = 8, IDLE_ROW = 0x15, ROOM_SLOT0 = 24 };
enum { LIMBS = 4 };                             /* two arms, then two legs */

/* Where each of the game's skeletons for her keeps its elbows and wrists, knees and ankles. */
typedef struct { int parts, image, mid[LIMBS], end[LIMBS]; } Skeleton;
static const Skeleton k_skeleton[3] = {
    {29, JACKET, {5, 15, 23, 27}, {6, 16, 24, 28}},
    {31, DRESS, {5, 15, 23, 27}, {6, 16, 24, 28}},
    {23, LONG_DRESS, {5, 12, 17, 21}, {6, 13, 18, 22}},
};

typedef struct { const uint8_t *b; uint32_t n; } Row;      /* from a row's first byte to its file's end */

typedef struct {
    PeImpBuf blob[3];
    PeImpMd own[3], skin;                       /* the game's bodies, as k_skeleton; the costume's */
    double height;
    const PeSkinOut *built;
    void (*each)(void *, const Pe1AnimRow *);
    void *user;
    Pe1AnimCheck *out;
} Check;

static uint32_t rd32(const uint8_t *b) { return b[0] | (uint32_t)b[1] << 8 | (uint32_t)b[2] << 16 | (uint32_t)b[3] << 24; }

static double apart(const double *a, const double *b) {
    const double x = a[0] - b[0], y = a[1] - b[1], z = a[2] - b[2];
    return sqrt(x * x + y * y + z * z);
}

static double turned(const PeM3 a, const PeM3 b) {
    double t = 0;
    for (int i = 0; i < 3; i++) for (int j = 0; j < 3; j++) t += a[i][j] * b[i][j];
    t = (t - 1) / 2;
    return acos(t > 1 ? 1 : t < -1 ? -1 : t) * 180 / 3.141592653589793;
}

static int model_of(const PeImpBuf *blob, PeImpMd *md) {
    PeImpRec *r = NULL;
    const int k = pe_imp_records(blob, 0x0C, &r);
    const int bad = k < 1 || pe_imp_md_decode(blob, r[0].off, md);
    free(r);
    return bad ? -1 : 0;
}

/* A bundle's row by id, or b = NULL; the last of an id wins, as in the game's table. */
static Row row_by_id(const PeImpBuf *blob, int id) {
    PeImpRec *r = NULL;
    const int k = pe_imp_records(blob, 0x10, &r);
    Row row = {NULL, 0};
    for (int i = 0; i < k; i++)
        if (r[i].slot == id && r[i].group == 0 && r[i].off < blob->n) row.b = blob->b + r[i].off, row.n = blob->n - r[i].off;
    free(r);
    return row;
}

/* rooms.bin's row for a fingerprint, or b = NULL. */
static Row room_copy(const PeImpBuf *rooms, uint32_t fp) {
    Row row = {NULL, 0};
    if (rooms->n < 8 || memcmp(rooms->b, "PERR", 4)) return row;
    const uint32_t count = rd32(rooms->b + 4);
    if (count > (rooms->n - 8) / 12) return row;
    for (uint32_t i = 0; i < count; i++) {
        const uint8_t *t = rooms->b + 8 + 12 * i;
        const uint32_t off = rd32(t + 4), size = rd32(t + 8);
        if (rd32(t) == fp && off <= rooms->n && size <= rooms->n - off) row.b = rooms->b + off, row.n = size;
    }
    return row;
}

static void worst(Pe1AnimRow *most, const Pe1AnimRow *r, double of, double than) { if (of > than) *most = *r; }

/* One animation: `own` as the game has it, `now` what the costume plays (b NULL: nothing). */
static int measure(Check *c, Pe1AnimRow *r, Row own, Row now) {
    const Skeleton *sk = NULL;
    const PeImpMd *md = NULL;
    r->parts = own.b[1] + 1, r->frames = own.b[2] > 1 ? own.b[2] : 1;
    for (int i = 0; i < 3; i++) if (k_skeleton[i].parts == r->parts) sk = &k_skeleton[i], md = &c->own[i];
    if (!sk) r->fault = "isn't for any of her skeletons";
    else if (!now.b) r->fault = "has no copy for the costume";
    else if (now.n < 12 || now.b[1] + 1 != c->skin.parts) r->fault = "has another number of bones";
    else if (now.b[2] != own.b[2]) r->fault = "has another length";
    else if (memcmp(now.b + 4, own.b + 4, 8)) r->fault = "has another hit window";
    c->out->rows[r->kind]++;
    if (!r->fault) {
        const PeImpBuf a = {(uint8_t *)own.b, own.n}, b = {(uint8_t *)now.b, now.n};
        double was[2][2 * LIMBS][3];
        for (int f = 0; f < r->frames && !r->fault; f++) {
            PeImpFrame fa, fb;
            PeM3 ra[MAXP], rb[MAXP];
            double pa[MAXP][3], pb[MAXP][3];
            uint8_t ha[MAXP], hb[MAXP];
            if (pe_imp_anim_frame(&a, 0, f, &fa)) return -1;
            if (pe_imp_anim_frame(&b, 0, f, &fb)) { r->fault = "can't be read"; break; }
            pe_imp_pose_mats(md, fa.tr, (const int (*)[3])fa.ang, fa.n, ra, pa, ha);
            pe_imp_pose_mats(&c->skin, fb.tr, (const int (*)[3])fb.ang, fb.n, rb, pb, hb);
            c->out->frames++;
            for (int l = 0; l < LIMBS; l++) {
                const int ea = sk->end[l], eb = k_skeleton[0].end[l];
                /* a dress row's root is lowered by her heels, and the hands with it, as between the
                 * game's own rows for her bodies */
                const double meant[3] = {pa[ea][0] + fb.tr[0] - fa.tr[0], pa[ea][1] + fb.tr[1] - fa.tr[1], pa[ea][2] + fb.tr[2] - fa.tr[2]};
                const double off = apart(sk == k_skeleton ? pa[ea] : meant, pb[eb]) / c->height;
                if (l < 2) {
                    const double t = turned(ra[ea], rb[eb]);
                    if (off > r->hand) r->hand = off, r->hand_frame = f;
                    if (t > r->turn) r->turn = t;
                } else if (off > r->foot) r->foot = off;
                const double *at[2][2] = {{pa[ea], pa[sk->mid[l]]}, {pb[eb], pb[k_skeleton[0].mid[l]]}};
                for (int k = 0; k < 2; k++) {
                    if (f) {
                        const double j = (apart(at[1][k], was[1][2 * l + k]) - apart(at[0][k], was[0][2 * l + k])) / c->height;
                        if (j > r->jump) r->jump = j, r->jump_frame = f;
                    }
                    memcpy(was[0][2 * l + k], at[0][k], sizeof was[0][0]), memcpy(was[1][2 * l + k], at[1][k], sizeof was[1][0]);
                }
            }
        }
    }
    if (r->fault) {
        if (!c->out->faults++) c->out->fault = *r;
    } else {
        worst(&c->out->hand, r, r->hand, c->out->hand.hand), worst(&c->out->turn, r, r->turn, c->out->turn.turn);
        worst(&c->out->jump, r, r->jump, c->out->jump.jump);
        if (r->parts == k_skeleton[0].parts) worst(&c->out->foot, r, r->foot, c->out->foot.foot);
    }
    if (c->each) c->each(c->user, r);
    return 0;
}

/* Every row of one of the game's bundles, against the costume's bundle (by id) or, where `made` is
 * NULL, against rooms.bin (by fingerprint). */
static int bundle(Check *c, const PeImpBuf *blob, const PeImpBuf *made, int kind, int index) {
    PeImpRec *r = NULL;
    const int k = pe_imp_records(blob, 0x10, &r);
    int rc = k < 0 ? -1 : 0;
    for (int i = 0; i < k && !rc; i++) {
        uint32_t len;
        const Row own = row_by_id(blob, r[i].slot);
        if (r[i].group || blob->b + r[i].off != own.b) continue;
        if (pe_imp_row_length(own.b, own.n, 0, &len) || len > own.n) { rc = -1; break; }
        Pe1AnimRow a = {.kind = kind, .index = index, .slot = r[i].slot, .fp = pe_imp_fingerprint(own.b, len)};
        /* a dress bundle's own walk, idle and the like (or a row of her jacket's): the costume's
         * bundle or day has that id, and the loader puts that in the slot */
        if (!made && (own.b[1] + 1 == c->skin.parts ||
                      (a.slot < ROOM_SLOT0 && (row_by_id(&c->built->model, a.slot).b || row_by_id(&c->built->day[0], a.slot).b)))) continue;
        rc = measure(c, &a, own, made ? row_by_id(made, a.slot) : room_copy(&c->built->rooms, a.fp));
    }
    free(r);
    return rc;
}

int pe1_anim_check(PeImpPe *pe, const PeSkinOut *built, void (*each)(void *, const Pe1AnimRow *), void *user,
                   Pe1AnimCheck *out, char *err, size_t n) {
    static const char *const kind[PE1_ANIM_KINDS] = {"her animation", "day animation", "room animation", "dress animation"};
    Check c = {.built = built, .each = each, .user = user, .out = out};
    PeImpRoomRow *rr = NULL;
    int nrr = 0, rc = -1;
    memset(out, 0, sizeof *out);
#define FAIL(msg) do { snprintf(err, n, "%s", msg); goto done; } while (0)
    for (int i = 0; i < 3; i++)
        if (pe_imp_pe_image(pe, k_skeleton[i].image, &c.blob[i]) || model_of(&c.blob[i], &c.own[i]) || c.own[i].parts != k_skeleton[i].parts)
            FAIL("the game's models of Aya are unreadable");
    if (model_of(&built->model, &c.skin) || c.skin.parts != k_skeleton[0].parts) FAIL("the costume's model is unreadable");
    {                                           /* her height, standing */
        const Row idle = row_by_id(&c.blob[0], IDLE_ROW);
        const PeImpBuf b = {(uint8_t *)idle.b, idle.n};
        PeImpFrame f;
        double lo = 0, hi = 0, (*w)[3] = malloc((size_t)(c.own[0].verts + 1) * sizeof *w);
        uint8_t *valid = calloc((size_t)c.own[0].verts + 1, 1);
        int first = 1, bad = !w || !valid || !idle.b || pe_imp_anim_frame(&b, 0, 0, &f);
        if (!bad) pe_imp_pose(&c.own[0], f.tr, (const int (*)[3])f.ang, f.n, w, valid);
        for (int i = 0; !bad && i < c.own[0].verts; i++) {
            if (!valid[i]) continue;
            if (first || w[i][1] < lo) lo = w[i][1];
            if (first || w[i][1] > hi) hi = w[i][1];
            first = 0;
        }
        free(w), free(valid);
        if ((c.height = hi - lo) <= 0) FAIL("Aya's idle pose is unreadable");
    }
    if (bundle(&c, &c.blob[0], &built->model, PE1_ANIM_AYA, 0)) FAIL("Aya's animations are unreadable");
    for (int d = 0; d < DAYS; d++) {
        PeImpBuf b;
        if (pe_imp_pe_image(pe, DAY_ONE + d, &b)) FAIL("a day's animations are unreadable");
        const int bad = bundle(&c, &b, &built->day[d], PE1_ANIM_DAY, d + 1);
        pe_imp_buf_free(&b);
        if (bad) FAIL("a day's animations are unreadable");
    }
    if (pe_imp_room_player_rows(pe, &rr, &nrr, NULL)) FAIL("the rooms' animations are unreadable");
    for (int i = 0; i < nrr; i++) {
        const Row own = {rr[i].data.b, rr[i].data.n};
        Pe1AnimRow a = {.kind = PE1_ANIM_ROOM, .slot = -1, .fp = rr[i].fp};
        Row now = room_copy(&built->rooms, a.fp);
        if (!now.b && own.b[1] + 1 == c.skin.parts) now = own;      /* the game's own plays */
        if (measure(&c, &a, own, now)) FAIL("a room's animation is unreadable");
    }
    for (int i = 1; i < 3; i++)
        if (bundle(&c, &c.blob[i], NULL, PE1_ANIM_DRESS, k_skeleton[i].image)) FAIL("a dress's animations are unreadable");
    if (out->faults) {
        const Pe1AnimRow *f = &out->fault;
        char which[40];
        if (f->kind == PE1_ANIM_DAY) snprintf(which, sizeof which, " 0x%02X of day %d", f->slot, f->index);
        else if (f->slot >= 0) snprintf(which, sizeof which, " 0x%02X", f->slot);
        else snprintf(which, sizeof which, " %08X", f->fp);
        snprintf(out->why, sizeof out->why, "%d animation%s can't play as the game expects: %s%s %s", out->faults,
                 out->faults == 1 ? "" : "s", kind[f->kind], which, f->fault);
    }
    rc = 0;
done:
#undef FAIL
    pe_imp_room_rows_free(rr, nrr);
    for (int i = 0; i < 3; i++) pe_imp_md_free(&c.own[i]), pe_imp_buf_free(&c.blob[i]);
    pe_imp_md_free(&c.skin);
    return rc;
}
