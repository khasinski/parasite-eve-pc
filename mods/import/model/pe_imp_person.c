/* A custom model of a person as a Model: see pe_imp_person.h. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pe_imp_bones.h"
#include "pe_imp_person.h"
#include "pe_imp_recognise.h"

#define BONES 15
enum { B_CHEST, B_HIPS, B_THIGH_L, B_SHIN_L, B_FOOT_L, B_THIGH_R, B_SHIN_R, B_FOOT_R, B_HEAD,
       B_UPPER_ARM_L, B_FOREARM_L, B_HAND_L, B_UPPER_ARM_R, B_FOREARM_R, B_HAND_R };
static const int16_t k_parent[BONES] = {-1, 0, 1, 2, 3, 1, 5, 6, 0, 0, 9, 10, 0, 12, 13};
/* each joint's bone (the neck is the head's: its part turns there) */
static const int k_bone[PE_JOINTS] = {
    B_CHEST, B_HEAD, B_HEAD, B_HIPS, B_UPPER_ARM_L, B_FOREARM_L, B_HAND_L, B_UPPER_ARM_R, B_FOREARM_R, B_HAND_R,
    B_THIGH_L, B_SHIN_L, B_FOOT_L, B_THIGH_R, B_SHIN_R, B_FOOT_R};
#define HEIGHT 1800.0
#define WAIST 0.35                               /* a spine joint under this share of the way to the neck turns with the hips */

/* ---- the rig ---- */
const PeImpRig *pe_imp_person_rig(void) {
    static PeImpRig rig;
    static int made;
    if (!made) {
        PeImpBody b;
        PeImpJoints j = {.side = 1};
        char why[160];
        memset(&b, 0, sizeof b);
        b.bones = BONES;
        for (int i = 0; i < BONES; i++) b.parent[i] = k_parent[i];
        memcpy(j.bone, k_bone, sizeof j.bone);
        if (pe_imp_rig_from_joints(&b, &j, "custom/person", &rig, why, sizeof why)) return NULL;
        rig.faces[2] = -1;                       /* should a foot's middle be straight above its ankle */
        made = 1;
    }
    return &rig;
}

/* ---- joints ---- */
static int above(const PeImpMesh *m, int a, int j) {
    for (; j >= 0; j = m->joint[j].parent) if (j == a) return 1;
    return 0;
}

/* By place, for names that say nothing: the same recognition other games' skeletons go through, which
 * has y down. Which side is left then rests on the standard's facing (+z). */
static int by_place(const PeImpMesh *m, int joint[PE_JOINTS], char *why, size_t n) {
    PeImpBody b;
    PeImpJoints found;
    memset(&b, 0, sizeof b);
    if (m->joints > PE_IMP_BODY_BONES) { snprintf(why, n, "%u joints: more than %d", m->joints, PE_IMP_BODY_BONES); return -1; }
    b.bones = (int)m->joints;
    for (uint32_t i = 0; i < m->joints; i++) {
        b.parent[i] = m->joint[i].parent;
        b.pos[i][0] = m->joint[i].pos[0], b.pos[i][1] = -m->joint[i].pos[1], b.pos[i][2] = -m->joint[i].pos[2];
    }
    int any = 0;
    for (uint32_t i = 0; i < 3 * m->tris; i++) {
        const PeImpMeshVertex *v = &m->vert[m->tri[i / 3].v[i % 3]];
        const double p[3] = {v->p[0], -v->p[1], -v->p[2]};
        int best = 0;
        for (int k = 1; k < 4; k++) if (v->weight[k] > v->weight[best]) best = k;
        const int j = v->joint[best];
        if (!b.verts[j] || p[1] < b.top[j]) b.top[j] = p[1];
        b.verts[j]++;
        for (int c = 0; c < 3; c++) {
            if (!any || p[c] < b.lo[c]) b.lo[c] = p[c];
            if (!any || p[c] > b.hi[c]) b.hi[c] = p[c];
        }
        any = 1;
    }
    if (!pe_imp_recognise(&b, &found, why, n)) return -1;
    memcpy(joint, found.bone, sizeof found.bone);
    if (m->joint[joint[PE_JOINT_THIGH_L]].pos[0] < m->joint[joint[PE_JOINT_THIGH_R]].pos[0]) {
        static const int pair[2] = {PE_JOINT_UPPER_ARM_L, PE_JOINT_THIGH_L};
        for (int p = 0; p < 2; p++)
            for (int k = 0; k < 3; k++) {
                const int t = joint[pair[p] + k];
                joint[pair[p] + k] = joint[pair[p] + 3 + k], joint[pair[p] + 3 + k] = t;
            }
    }
    return 0;
}

static void sub(const double *a, const double *b, double *o) { for (int c = 0; c < 3; c++) o[c] = a[c] - b[c]; }
static double len(const double *a) { return sqrt(a[0] * a[0] + a[1] * a[1] + a[2] * a[2]); }

/* ---- the model ---- */
typedef struct {
    const PeImpMesh *m;
    int joint[PE_JOINTS];
    uint8_t *bone;                               /* each joint's part */
    double pos[BONES][3];                        /* the bones, in the file's frame */
    double left[3], front[3];                    /* the person's own, level */
    double origin[3], scale;
} Person;

/* The neck-hips line carries the two torso bones, so that each has a length of its own to stand on
 * whatever the file's spine is like: the chest's where the spine's middle is, the hips' at least a
 * little above the legs. */
static int frame(Person *p, double height, char *why, size_t n) {
    double at[PE_JOINTS][3], legs[3], up[3], side[3], d[3];
    for (int j = 0; j < PE_JOINTS; j++) memcpy(at[j], p->m->joint[p->joint[j]].pos, sizeof at[j]);
    for (int j = 0; j < PE_JOINTS; j++) memcpy(p->pos[k_bone[j]], at[j], sizeof at[j]);
    memcpy(p->pos[B_HEAD], at[PE_JOINT_NECK], sizeof at[0]);
    for (int c = 0; c < 3; c++) legs[c] = (at[PE_JOINT_THIGH_L][c] + at[PE_JOINT_THIGH_R][c]) / 2;
    sub(at[PE_JOINT_NECK], legs, up);
    const double torso = len(up), tall = at[PE_JOINT_NECK][1] - fmin(at[PE_JOINT_FOOT_L][1], at[PE_JOINT_FOOT_R][1]);
    for (int s = 0; s < 2; s++) {
        sub(at[s ? PE_JOINT_THIGH_R : PE_JOINT_THIGH_L], at[s ? PE_JOINT_FOOT_R : PE_JOINT_FOOT_L], d);
        if (d[1] < 0.2 * tall || up[1] < 0.5 * torso || !(tall > 0)) {
            snprintf(why, n, "the model is not standing up in its rest pose");
            return -1;
        }
    }
    for (int k = 0; k < 2; k++) {                /* chest, hips: how far along */
        const int b = k ? B_HIPS : B_CHEST;
        double t = 0;
        sub(at[k ? PE_JOINT_HIPS : PE_JOINT_CHEST], legs, d);
        for (int c = 0; c < 3; c++) t += d[c] * up[c] / (torso * torso);
        if (k) t = t < 0.1 ? 0.1 : t > 0.3 ? 0.3 : t;
        else t = t < 0.5 ? 0.5 : t > 0.7 ? 0.7 : t;
        for (int c = 0; c < 3; c++) p->pos[b][c] = legs[c] + t * up[c];
    }
    for (int c = 0; c < 3; c++)
        side[c] = at[PE_JOINT_THIGH_L][c] - at[PE_JOINT_THIGH_R][c] + at[PE_JOINT_UPPER_ARM_L][c] - at[PE_JOINT_UPPER_ARM_R][c];
    side[1] = 0;
    const double w = len(side);
    if (w < 0.02 * tall) { snprintf(why, n, "the model's left and right limbs are in the same place"); return -1; }
    for (int c = 0; c < 3; c++) p->left[c] = side[c] / w;
    p->front[0] = -p->left[2], p->front[1] = 0, p->front[2] = p->left[0];
    for (int l = PE_JOINT_UPPER_ARM_L; l < PE_JOINTS; l += 3)
        for (int k = 0; k < 2; k++) {
            sub(at[l + k + 1], at[l + k], d);
            if (len(d) < 0.02 * tall) { snprintf(why, n, "joints %.40s and %.40s are in the same place", p->m->joint[p->joint[l + k]].name, p->m->joint[p->joint[l + k + 1]].name); return -1; }
        }
    double lo = p->pos[0][1], hi = lo;
    for (int b = 1; b < BONES; b++) lo = fmin(lo, p->pos[b][1]), hi = fmax(hi, p->pos[b][1]);
    p->scale = height / (hi - lo);
    p->origin[0] = legs[0], p->origin[1] = lo, p->origin[2] = legs[2];
    return 0;
}

/* From the file's frame (y up, facing anywhere) to the Model's (y down, facing -z, left at +x). */
static void turn(const Person *p, const double *d, double *o) {
    o[0] = d[0] * p->left[0] + d[2] * p->left[2], o[1] = -d[1], o[2] = -(d[0] * p->front[0] + d[2] * p->front[2]);
}
static void to_model(const Person *p, const double *at, double *o) {
    double d[3];
    sub(at, p->origin, d);
    turn(p, d, o);
    for (int c = 0; c < 3; c++) o[c] *= p->scale;
}

/* Which part each of the file's joints moves with. */
static int assign(Person *p) {
    const PeImpMesh *m = p->m;
    const int *J = p->joint;
    if (!(p->bone = malloc(m->joints ? m->joints : 1))) return -1;
    double legs = (m->joint[J[PE_JOINT_THIGH_L]].pos[1] + m->joint[J[PE_JOINT_THIGH_R]].pos[1]) / 2, neck = m->joint[J[PE_JOINT_NECK]].pos[1];
    for (uint32_t i = 0; i < m->joints; i++) {
        p->bone[i] = B_HIPS;                     /* above them all, with the hips */
        for (int a = (int)i; a >= 0; a = m->joint[a].parent) {
            int b = -1;
            for (int j = 0; j < PE_JOINTS; j++) if (J[j] == a) b = k_bone[j];      /* where two share a joint, the lower on the body */
            if (b < 0 && above(m, J[PE_JOINT_HIPS], a) && above(m, a, J[PE_JOINT_CHEST]))       /* the spine */
                b = m->joint[a].pos[1] - legs < WAIST * (neck - legs) ? B_HIPS : B_CHEST;
            if (b >= 0) { p->bone[i] = (uint8_t)b; break; }
        }
    }
    return 0;
}

/* A triangle goes whole with the part its corners follow most; at a shoulder or a hip, with the limb as
 * soon as one corner does. A builder closes those joints by putting the limb's top on the body, so what
 * crosses one has to be the limb's: left on the body, its outer corner would stand out as the limb turns. */
static int part_of(const Person *p, const PeImpMeshTri *t) {
    double sum[BONES] = {0};
    int best = 0, limb = -1;
    for (int k = 0; k < 3; k++) {
        const PeImpMeshVertex *v = &p->m->vert[t->v[k]];
        double own[BONES] = {0};
        int most = 0;
        for (int q = 0; q < 4; q++) if (v->weight[q] > 0) own[p->bone[v->joint[q]]] += v->weight[q];
        for (int b = 0; b < BONES; b++) sum[b] += own[b], most = own[b] > own[most] ? b : most;
        if (most == B_UPPER_ARM_L || most == B_UPPER_ARM_R || most == B_THIGH_L || most == B_THIGH_R) limb = limb < 0 || limb == most ? most : BONES;
    }
    for (int b = 1; b < BONES; b++) if (sum[b] > sum[best]) best = b;
    return limb > 0 && limb < BONES && k_parent[limb] == best ? limb : best;       /* between two legs: the body's */
}

static int fill(const Person *p, const PeImpAtlas *a, PeImpModel *o, char *why, size_t n) {
    static const char *const k_say[BONES] = {"chest", "hips", "left thigh", "left shin", "left foot", "right thigh", "right shin", "right foot",
                                             "head", "left upper arm", "left forearm", "left hand", "right upper arm", "right forearm", "right hand"};
    const PeImpMesh *m = p->m;
    uint32_t count[BONES] = {0};
    o->bones = o->parts = BONES;
    o->parent = malloc(BONES * sizeof *o->parent), o->rel = malloc(BONES * sizeof *o->rel), o->pos = malloc(BONES * sizeof *o->pos);
    o->part = calloc(BONES, sizeof *o->part);
    if (!o->parent || !o->rel || !o->pos || !o->part) { snprintf(why, n, "out of memory"); return -1; }
    memcpy(o->parent, k_parent, sizeof k_parent);
    for (int b = 0; b < BONES; b++) {
        double v[3];
        to_model(p, p->pos[b], v);
        for (int c = 0; c < 3; c++) o->pos[b][c] = (int32_t)lround(v[c]), o->rel[b][c] = o->pos[b][c] - (b ? o->pos[k_parent[b]][c] : 0);
    }
    for (uint32_t t = 0; t < m->tris; t++) count[part_of(p, &m->tri[t])]++;
    for (int b = 0; b < BONES; b++) {
        const int needed = b == B_HEAD || b == B_HAND_L || b == B_HAND_R || b == B_FOOT_L || b == B_FOOT_R;      /* each turns by its mesh */
        if (!count[b] && needed) { snprintf(why, n, "no part of the model follows the %s's joint", k_say[b]); return -1; }
        if (count[b] && !(o->part[b].tri = malloc(count[b] * sizeof *o->part[b].tri))) { snprintf(why, n, "out of memory"); return -1; }
    }
    for (uint32_t t = 0; t < m->tris; t++) {
        const int b = part_of(p, &m->tri[t]);
        PeImpFace *f = &o->part[b].tri[o->part[b].tris++];
        memset(f, 0, sizeof *f);
        memcpy(f->uv, a->face[t].uv, sizeof a->face[t].uv);
        f->clut = a->face[t].clut, f->page = a->face[t].page;
        for (int k = 0; k < 3; k++) {
            const PeImpMeshVertex *s = &m->vert[m->tri[t].v[k]];
            const double at[3] = {s->p[0], s->p[1], s->p[2]}, dir[3] = {s->n[0], s->n[1], s->n[2]};
            double v[3], d[3];
            to_model(p, at, v), turn(p, dir, d);
            for (int c = 0; c < 3; c++) {
                const long x = lround(fmax(-1e6, fmin(1e6, v[c] - o->pos[b][c])));
                if (x < -32768 || x > 32767) { snprintf(why, n, "part of the model is too far from its %s", k_say[b]); return -1; }
                f->v[k][c] = (int16_t)x, f->n[k][c] = (int16_t)lround(d[c] * 4096);
            }
        }
    }
    return 0;
}

int pe_imp_person_build(const PeImpMesh *m, const PeImpPersonOptions *opt, PeImpModel *out, PeImpPersonInfo *info, char *why, size_t n) {
    Person p = {.m = m};
    PeImpAtlas atlas = {0};
    PeImpPersonInfo in = {0};
    char said[256] = "", names[200] = "", place[160] = "";
    int rc = -1;
    memset(out, 0, sizeof *out);
#define FAIL(...) do { snprintf(said, sizeof said, __VA_ARGS__); goto out; } while (0)
    in.joints = m->joints, in.faces = m->tris, in.loose_tris = m->loose_tris;
    char many[96] = "";
    if (m->tris > PE_IMP_MODEL_FACES_MAX)
        snprintf(many, sizeof many, "%u triangles: the most a model may have is %d", m->tris, PE_IMP_MODEL_FACES_MAX);
    if (!m->joints) FAIL("the model has no skeleton: rig it as a person first%s%s", many[0] ? "; it also has " : "", many);
    if (many[0]) FAIL("%s", many);
    if (!m->tris) FAIL("no triangles follow the skeleton");
    in.by_name = !pe_imp_bones_by_name(m, p.joint, names, sizeof names);
    if (!in.by_name && by_place(m, p.joint, place, sizeof place)) FAIL("not a person's skeleton: %.130s (by place: %.100s)", names, place);
    if (frame(&p, opt && opt->height > 0 ? opt->height : HEIGHT, said, sizeof said)) goto out;
    if (assign(&p)) FAIL("out of memory");
    if (pe_imp_atlas_build(m, opt ? &opt->atlas : NULL, &atlas, said, sizeof said) || fill(&p, &atlas, out, said, sizeof said)) goto out;
    in.pieces = atlas.pieces, in.texture_scale = atlas.scale;
    out->w = atlas.w, out->h = atlas.h, out->pal_rows = atlas.pal_rows, out->image = atlas.image, out->pal = atlas.pal;
    atlas.image = NULL, atlas.pal = NULL;
    rc = pe_imp_model_check(out, said, sizeof said);
out:
#undef FAIL
    free(p.bone);
    pe_imp_atlas_free(&atlas);
    if (rc) pe_imp_model_free(out);
    if (rc && why && n) snprintf(why, n, "%s", said);
    if (info) *info = in;
    return rc;
}
