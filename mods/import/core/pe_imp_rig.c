/* Guest rigs on a host's skeleton (pe_imp_rig.h). */
#include "pe_imp_rig.h"

static int joint(const PeImpSkeleton *host, int j, int *bone) {
    if (j < 0 || j >= PE_JOINTS || host->bone[j] < 0) return -1;
    *bone = host->bone[j];
    return 0;
}

static int seg(const PeImpSkeleton *host, PeImpSeg *s) {
    if (joint(host, s->a, &s->a)) return -1;
    return s->kind == PE_SEG_MID ? joint(host, s->b, &s->b) : 0;
}

int pe_imp_rig_resolve(const PeImpRig *rig, const PeImpSkeleton *host, PeImpRig *out) {
    if (!rig || !host || !out || rig->parts < 0 || rig->parts > PE_RIG_PARTS) return -1;
    *out = *rig;
    for (int i = 0; i < rig->parts; i++)
        if (joint(host, rig->part[i].bone, &out->part[i].bone) || seg(host, &out->part[i].dst[0]) ||
            seg(host, &out->part[i].dst[1]))
            return -1;
    if (rig->torso[0] >= 0 && (seg(host, &out->torso_dst[0]) || seg(host, &out->torso_dst[1]))) return -1;
    return 0;
}

static int in(int v, int from, int end) { return v >= from && v < end; }
static int seg_fits(const PeImpSeg *s, int bones, int parts) {
    return s->kind == PE_SEG_MESH ? in(s->a, 0, parts) : s->kind == PE_SEG_BONE ? in(s->a, 0, bones)
         : s->kind == PE_SEG_MID && in(s->a, 0, bones) && in(s->b, 0, bones);
}
int pe_imp_rig_fits(const PeImpRig *r, int bones, int parts) {
    const int n = r->parts;
    if (!in(n, 1, PE_RIG_PARTS + 1) || n > parts || !in(r->ref_foot, 0, bones < parts ? bones : parts) || !in(r->ref_thigh_l, 0, bones) ||
        !in(r->ref_thigh_r, 0, bones) || !in(r->hips_part, -1, n) || !in(r->chest_part, r->bury_lids ? 0 : -1, n) ||
        !in(r->torso[0], -1, n) || !in(r->torso[1], -1, n))
        return 0;
    if (r->torso[0] >= 0 && (!seg_fits(&r->torso_src[0], bones, parts) || !seg_fits(&r->torso_src[1], bones, parts))) return 0;
    for (int i = 0; i < n; i++) {
        const int torso = i == r->torso[0] || i == r->torso[1];
        if (!in(r->swap[i], -1, n) || !in(r->end_piece[i], -2, n) ||
            (!torso && (!seg_fits(&r->part[i].src[0], bones, parts) || !seg_fits(&r->part[i].src[1], bones, parts))))
            return 0;
    }
    return 1;
}
