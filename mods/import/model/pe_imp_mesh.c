/* The neutral mesh (pe_imp_mesh.h): its release and its check. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pe_imp_mesh.h"

void pe_imp_mesh_free(PeImpMesh *m) {
    if (!m) return;
    for (uint32_t i = 0; m->picture && i < m->pictures; i++) free(m->picture[i].rgba);
    free(m->joint), free(m->vert), free(m->tri), free(m->material), free(m->picture);
    memset(m, 0, sizeof *m);
}

static int finite3(const float *f, int k) {
    for (int i = 0; i < k; i++) if (!isfinite(f[i]) || fabsf(f[i]) > 1e9f) return 0;
    return 1;
}

int pe_imp_mesh_check(const PeImpMesh *m, char *why, size_t n) {
#define BAD(...) do { if (why && n) snprintf(why, n, __VA_ARGS__); return -1; } while (0)
    if (m->joints > PE_IMP_MESH_JOINTS_MAX) BAD("%u joints: more than %d", m->joints, PE_IMP_MESH_JOINTS_MAX);
    if (m->tris > PE_IMP_MESH_TRIS_MAX || m->verts > PE_IMP_MESH_VERTS_MAX) BAD("%u triangles: too many to read", m->tris);
    if ((m->joints && !m->joint) || (m->verts && !m->vert) || (m->tris && !m->tri) || (m->materials && !m->material) ||
        (m->pictures && !m->picture)) BAD("the mesh is incomplete");
    for (uint32_t i = 0; i < m->joints; i++) {
        uint32_t steps = 0;
        for (int p = (int)i; p >= 0; p = m->joint[p].parent)
            if (p >= (int)m->joints || ++steps > m->joints) BAD("joint %u's chain is broken", i);
        for (int c = 0; c < 3; c++) if (!isfinite(m->joint[i].pos[c]) || fabs(m->joint[i].pos[c]) > 1e9) BAD("joint %u is nowhere", i);
    }
    for (uint32_t i = 0; i < m->verts; i++) {
        const PeImpMeshVertex *v = &m->vert[i];
        if (!finite3(v->p, 3) || !finite3(v->n, 3) || !finite3(v->uv, 2) || !finite3(v->weight, 4)) BAD("vertex %u holds a number out of range", i);
        for (int k = 0; k < 4; k++) if (v->weight[k] != 0 && v->joint[k] >= m->joints) BAD("vertex %u follows a missing joint", i);
    }
    for (uint32_t i = 0; i < m->tris; i++) {
        for (int k = 0; k < 3; k++) if (m->tri[i].v[k] >= m->verts) BAD("triangle %u has a missing vertex", i);
        if (m->tri[i].material >= m->materials) BAD("triangle %u has a missing material", i);
    }
    for (uint32_t i = 0; i < m->materials; i++)
        if (m->material[i].picture < -1 || m->material[i].picture >= (int)m->pictures) BAD("material %u has a missing picture", i);
    for (uint32_t i = 0; i < m->pictures; i++)
        if (!m->picture[i].rgba || !m->picture[i].w || !m->picture[i].h) BAD("picture %u is empty", i);
    return 0;
#undef BAD
}
