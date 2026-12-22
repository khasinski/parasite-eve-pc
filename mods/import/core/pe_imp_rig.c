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
