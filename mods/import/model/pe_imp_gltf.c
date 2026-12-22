/* The .glb reader (pe_imp_gltf.h). The file is two chunks: JSON that describes, and a buffer of numbers
 * it points into. Order here: the container, accessors (typed arrays in the buffer), nodes and their
 * place in the world, skins and joints, materials and pictures, then the meshes the scene shows. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pe_bytes.h"
#include "pe_imp_gltf.h"
#include "pe_imp_json.h"

#define NODES_MAX 16384
#define GLB_JSON 0x4E4F534Au
#define GLB_BIN 0x004E4942u

typedef double M4[4][4];                         /* row, column; a point is a column */
typedef struct { const PjNode **at; int n; } List;   /* an array's items, for lookup by index */
typedef struct {
    PjNode *root;
    const uint8_t *bin;
    uint32_t bin_size;
    List accessors, views, nodes, meshes, skins, materials, textures, images;
    int *parent, *joint_of;                      /* per node: its parent; its joint in the mesh, or -1 */
    uint8_t *shown;
    M4 *world;
    uint32_t cap_verts, cap_tris;
    uint64_t pixels;                             /* of the pictures decoded so far */
    PeImpMesh *m;
    char *why;
    size_t n;
} Gltf;

static int bad(Gltf *g, const char *fmt, long a, long b) {
    if (g->why && g->n) snprintf(g->why, g->n, fmt, a, b);
    return -1;
}
static int bad_s(Gltf *g, const char *fmt, const char *s) {
    if (g->why && g->n) snprintf(g->why, g->n, fmt, s);
    return -1;
}
static int no_memory(Gltf *g) { return bad(g, "out of memory", 0, 0); }

static int list(Gltf *g, const char *key, List *l) {
    const PjNode *a = pj_get(g->root, key);
    memset(l, 0, sizeof *l);
    if (!a) return 0;
    if (a->kind != PJ_ARRAY) return bad_s(g, "the file's \"%s\" is not a list", key);
    if (!a->count) return 0;
    if (!(l->at = malloc((size_t)a->count * sizeof *l->at))) return no_memory(g);
    for (const PjNode *c = a->child; c; c = c->next) l->at[l->n++] = c;
    return 0;
}
static const PjNode *item(const List *l, long long i) { return i >= 0 && i < l->n ? l->at[i] : NULL; }

/* ---- accessors ---- */
typedef struct { const uint8_t *p; uint32_t count, stride; int comps, type, normal; } Acc;   /* p NULL: all zero */

static int comp_bytes(int type) { return type == 5120 || type == 5121 ? 1 : type == 5122 || type == 5123 ? 2 : type == 5125 || type == 5126 ? 4 : 0; }

static int accessor(Gltf *g, const PjNode *ref, const char *what, int comps, Acc *out) {
    static const struct { const char *name; int comps; } k_shape[] = {{"SCALAR", 1}, {"VEC2", 2}, {"VEC3", 3}, {"VEC4", 4}, {"MAT4", 16}};
    const PjNode *a = item(&g->accessors, pj_int(ref, -1));
    const char *shape = pj_str(pj_get(a, "type"), "");
    memset(out, 0, sizeof *out);
    if (!a) return bad_s(g, "the file's %s are missing", what);
    for (unsigned i = 0; i < sizeof k_shape / sizeof *k_shape; i++) if (!strcmp(shape, k_shape[i].name)) out->comps = k_shape[i].comps;
    const long long count = pj_int(pj_get(a, "count"), -1), at = pj_int(pj_get(a, "byteOffset"), 0);
    out->type = (int)pj_int(pj_get(a, "componentType"), 0);
    const PjNode *norm = pj_get(a, "normalized");
    out->normal = norm && norm->kind == PJ_BOOL && norm->i;
    if (pj_get(a, "sparse")) return bad_s(g, "the file's %s are stored as sparse data, which isn't supported", what);
    if (out->comps != comps || !comp_bytes(out->type) || count < 0 || count > PE_IMP_MESH_VERTS_MAX * 3ll || at < 0)
        return bad_s(g, "the file's %s are in a form glTF doesn't have for them", what);
    out->count = (uint32_t)count;
    const uint32_t elem = (uint32_t)(comps * comp_bytes(out->type));
    const PjNode *vr = pj_get(a, "bufferView");
    if (!vr) return 0;                           /* no data: zeros, by the standard */
    const PjNode *v = item(&g->views, pj_int(vr, -1));
    if (!v) return bad_s(g, "the file's %s point outside the file", what);
    if (pj_int(pj_get(v, "buffer"), -1) != 0) return bad_s(g, "the file's %s are in another file: export as one .glb", what);
    const long long vat = pj_int(pj_get(v, "byteOffset"), 0), vlen = pj_int(pj_get(v, "byteLength"), -1), stride = pj_int(pj_get(v, "byteStride"), elem);
    if (vat < 0 || vlen < 0 || vat > g->bin_size || vlen > g->bin_size - vat || stride < elem || stride > 4096 || at > vlen ||
        (count && (count - 1) * stride + elem > vlen - at))
        return bad_s(g, "the file's %s point outside the file", what);
    out->p = g->bin + vat + at, out->stride = (uint32_t)stride;
    return 0;
}

static double number(const Acc *a, uint32_t i, int c) {
    if (!a->p) return 0;
    const uint8_t *p = a->p + (size_t)i * a->stride + (size_t)(c * comp_bytes(a->type));
    double v, most;
    switch (a->type) {
    case 5120: v = (int8_t)*p, most = 127; break;
    case 5121: v = *p, most = 255; break;
    case 5122: v = pe_le16s(p), most = 32767; break;
    case 5123: v = pe_le16(p), most = 65535; break;
    case 5125: v = pe_le32(p), most = 4294967295.0; break;
    default: {
        const uint32_t bits = pe_le32(p);
        float f;
        memcpy(&f, &bits, sizeof f);
        return f;
    }
    }
    return !a->normal ? v : v / most < -1 ? -1 : v / most;
}

/* ---- nodes ---- */
static void mul(M4 a, M4 b, M4 o) {
    M4 t;
    for (int r = 0; r < 4; r++)
        for (int c = 0; c < 4; c++) t[r][c] = a[r][0] * b[0][c] + a[r][1] * b[1][c] + a[r][2] * b[2][c] + a[r][3] * b[3][c];
    memcpy(o, t, sizeof t);
}

static void numbers(const PjNode *a, double *out, int n) {
    int i = 0;
    for (const PjNode *c = a && a->kind == PJ_ARRAY ? a->child : NULL; c && i < n; c = c->next, i++) out[i] = pj_real(c, out[i]);
}

static void local_matrix(const PjNode *node, M4 o) {
    const PjNode *m = pj_get(node, "matrix");
    if (m) {
        double v[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
        numbers(m, v, 16);
        for (int r = 0; r < 4; r++) for (int c = 0; c < 4; c++) o[r][c] = v[c * 4 + r];
        return;
    }
    double t[3] = {0, 0, 0}, q[4] = {0, 0, 0, 1}, s[3] = {1, 1, 1};
    numbers(pj_get(node, "translation"), t, 3), numbers(pj_get(node, "rotation"), q, 4), numbers(pj_get(node, "scale"), s, 3);
    const double len = sqrt(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]);
    if (len > 0) for (int i = 0; i < 4; i++) q[i] /= len; else q[3] = 1;
    const double x = q[0], y = q[1], z = q[2], w = q[3];
    const double r[3][3] = {{1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)},
                            {2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)},
                            {2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)}};
    memset(o, 0, sizeof(M4));
    for (int i = 0; i < 3; i++) { for (int c = 0; c < 3; c++) o[i][c] = r[i][c] * s[c]; o[i][3] = t[i]; }
    o[3][3] = 1;
}

/* Parents, world matrices and which nodes the shown scene holds. */
static int read_nodes(Gltf *g) {
    const int count = g->nodes.n;
    if (count > NODES_MAX) return bad(g, "%ld nodes: more than %ld", count, NODES_MAX);
    if (!count) return bad(g, "the file shows no model", 0, 0);
    int *queue = malloc((size_t)count * sizeof *queue), head = 0, tail = 0, rc = -1;
    g->parent = malloc((size_t)count * sizeof *g->parent), g->joint_of = malloc((size_t)count * sizeof *g->joint_of);
    g->shown = calloc((size_t)count, 1), g->world = malloc((size_t)count * sizeof *g->world);
    if (!queue || !g->parent || !g->joint_of || !g->shown || !g->world) { no_memory(g); goto out; }
    for (int i = 0; i < count; i++) g->parent[i] = g->joint_of[i] = -1;
    for (int i = 0; i < count; i++) {
        const PjNode *kids = pj_get(g->nodes.at[i], "children");
        for (const PjNode *c = kids && kids->kind == PJ_ARRAY ? kids->child : NULL; c; c = c->next) {
            const long long k = pj_int(c, -1);
            if (k < 0 || k >= count || k == i || g->parent[k] >= 0) { bad(g, "node %ld's children are broken", i, 0); goto out; }
            g->parent[k] = i;
        }
    }
    const PjNode *scene = pj_at(pj_get(g->root, "scenes"), (int)pj_int(pj_get(g->root, "scene"), 0)), *top = pj_get(scene, "nodes");
    for (const PjNode *c = top && top->kind == PJ_ARRAY ? top->child : NULL; c; c = c->next)
        if (pj_int(c, -1) >= 0 && pj_int(c, -1) < count) g->shown[pj_int(c, -1)] = 1;
    for (int i = 0; i < count; i++) if (g->parent[i] < 0) queue[tail++] = i;
    while (head < tail) {                        /* parents before children */
        const int i = queue[head++], p = g->parent[i];
        local_matrix(g->nodes.at[i], g->world[i]);
        if (p >= 0) mul(g->world[p], g->world[i], g->world[i]), g->shown[i] |= g->shown[p];
        if (!scene) g->shown[i] = 1;
        const PjNode *kids = pj_get(g->nodes.at[i], "children");
        for (const PjNode *c = kids && kids->kind == PJ_ARRAY ? kids->child : NULL; c; c = c->next) queue[tail++] = (int)pj_int(c, 0);
    }
    if (tail != count) { bad(g, "the file's nodes go round in a circle", 0, 0); goto out; }
    rc = 0;
out:
    free(queue);
    return rc;
}

/* ---- joints: every node a skin names, its parent the nearest one above it ---- */
static int read_joints(Gltf *g) {
    PeImpMesh *m = g->m;
    uint32_t n = 0;
    for (int s = 0; s < g->skins.n; s++) {
        const PjNode *js = pj_get(g->skins.at[s], "joints");
        for (const PjNode *c = js && js->kind == PJ_ARRAY ? js->child : NULL; c; c = c->next) {
            const long long k = pj_int(c, -1);
            if (k < 0 || k >= g->nodes.n) return bad(g, "skin %ld names a missing joint", s, 0);
            if (g->joint_of[k] < 0) g->joint_of[k] = 0, n++;
        }
    }
    if (n > PE_IMP_MESH_JOINTS_MAX) return bad(g, "%ld joints: more than %ld", (long)n, PE_IMP_MESH_JOINTS_MAX);
    if (n && !(m->joint = calloc(n, sizeof *m->joint))) return no_memory(g);
    for (int i = 0; i < g->nodes.n; i++) if (g->joint_of[i] >= 0) g->joint_of[i] = (int)m->joints++;
    for (int i = 0; i < g->nodes.n; i++) {
        if (g->joint_of[i] < 0) continue;
        PeImpMeshJoint *j = &m->joint[g->joint_of[i]];
        int p = g->parent[i];
        while (p >= 0 && g->joint_of[p] < 0) p = g->parent[p];
        j->parent = p < 0 ? -1 : g->joint_of[p];
        snprintf(j->name, sizeof j->name, "%s", pj_str(pj_get(g->nodes.at[i], "name"), ""));
        for (int c = 0; c < 3; c++) j->pos[c] = g->world[i][c][3];
    }
    return 0;
}

/* ---- materials: base colour only, what a PlayStation texture can show ---- */
static float srgb(double v) {
    v = v < 0 ? 0 : v > 1 ? 1 : v;
    return (float)(v <= 0.0031308 ? 12.92 * v : 1.055 * pow(v, 1 / 2.4) - 0.055);
}

static int picture(Gltf *g, long long image, int *map) {
    if (image < 0 || image >= g->images.n) return bad(g, "a material's picture is missing", 0, 0);
    if (map[image] >= 0) return map[image];
    const PjNode *im = g->images.at[image], *v = item(&g->views, pj_int(pj_get(im, "bufferView"), -1));
    if (!v || pj_int(pj_get(v, "buffer"), -1) != 0) return bad(g, "a picture is not inside the file: export as one .glb", 0, 0);
    const long long at = pj_int(pj_get(v, "byteOffset"), 0), len = pj_int(pj_get(v, "byteLength"), -1);
    if (at < 0 || len <= 0 || at > g->bin_size || len > g->bin_size - at) return bad(g, "a picture points outside the file", 0, 0);
    if (pe_imp_picture_decode(g->bin + at, (size_t)len, &g->m->picture[g->m->pictures], g->why, g->n)) return -1;
    const PeImpPicture *p = &g->m->picture[g->m->pictures];
    map[image] = (int)g->m->pictures++;
    if ((g->pixels += (uint64_t)p->w * p->h) > PE_IMP_MESH_PIXELS_MAX)      /* a small file can hold many large ones */
        return bad(g, "the model's pictures are too large together: the most is %ld million pixels", PE_IMP_MESH_PIXELS_MAX >> 20, 0);
    return map[image];
}

static int read_materials(Gltf *g) {
    PeImpMesh *m = g->m;
    const int n = g->materials.n;
    int *map = malloc((size_t)(g->images.n + 1) * sizeof *map), rc = -1;
    m->material = calloc((size_t)n + 1, sizeof *m->material);             /* the last: for meshes that name none */
    m->picture = calloc((size_t)g->images.n + 1, sizeof *m->picture);
    if (!map || !m->material || !m->picture) { no_memory(g); goto out; }
    for (int i = 0; i < g->images.n; i++) map[i] = -1;
    for (int i = 0; i <= n; i++) {
        PeImpMeshMaterial *o = &m->material[i];
        const PjNode *src = i < n ? g->materials.at[i] : NULL, *pbr = pj_get(src, "pbrMetallicRoughness"), *t = pj_get(pbr, "baseColorTexture");
        double c[4] = {1, 1, 1, 1};
        numbers(pj_get(pbr, "baseColorFactor"), c, 4);
        for (int k = 0; k < 3; k++) o->colour[k] = srgb(c[k]);
        const char *alpha = pj_str(pj_get(src, "alphaMode"), "OPAQUE");
        o->cutout = !!strcmp(alpha, "OPAQUE");
        o->cutoff = strcmp(alpha, "MASK") ? 0.5f : (float)pj_real(pj_get(src, "alphaCutoff"), 0.5);
        o->picture = -1;
        if (!t) continue;
        if (pj_int(pj_get(t, "texCoord"), 0) != 0) { bad(g, "material %ld uses a second set of texture coordinates", i, 0); goto out; }
        const PjNode *tex = item(&g->textures, pj_int(pj_get(t, "index"), -1));
        if (!tex || !pj_get(tex, "source")) { bad(g, "material %ld's picture is missing, or in a format only an extension names", i, 0); goto out; }
        if ((o->picture = picture(g, pj_int(pj_get(tex, "source"), -1), map)) < 0) goto out;
    }
    m->materials = (uint32_t)n + 1;
    rc = 0;
out:
    free(map);
    return rc;
}

/* ---- meshes ---- */
static int grow(Gltf *g, uint32_t verts, uint32_t tris) {
    PeImpMesh *m = g->m;
    if (verts > PE_IMP_MESH_VERTS_MAX - m->verts || tris > PE_IMP_MESH_TRIS_MAX - m->tris)
        return bad(g, "the model has more than %ld triangles", PE_IMP_MESH_TRIS_MAX, 0);
    if (m->verts + verts > g->cap_verts) {
        const uint32_t cap = m->verts + verts + g->cap_verts / 2;
        PeImpMeshVertex *v = realloc(m->vert, (size_t)cap * sizeof *v);
        if (!v) return no_memory(g);
        m->vert = v, g->cap_verts = cap;
    }
    if (m->tris + tris > g->cap_tris) {
        const uint32_t cap = m->tris + tris + g->cap_tris / 2;
        PeImpMeshTri *t = realloc(m->tri, (size_t)cap * sizeof *t);
        if (!t) return no_memory(g);
        m->tri = t, g->cap_tris = cap;
    }
    return 0;
}

typedef struct { int n; int *joint; M4 *place; } Skin;                /* a skin's joints in the mesh; joint * inverse bind */

static int read_skin(Gltf *g, int s, Skin *o) {
    const PjNode *js = pj_get(g->skins.at[s], "joints"), *ib = pj_get(g->skins.at[s], "inverseBindMatrices");
    Acc a;
    memset(o, 0, sizeof *o);
    if (!js || js->kind != PJ_ARRAY || !js->count) return bad(g, "skin %ld has no joints", s, 0);
    if (ib && accessor(g, ib, "bind matrices", 16, &a)) return -1;
    if (ib && (a.count < (uint32_t)js->count || !a.p)) return bad(g, "skin %ld lacks bind matrices for its joints", s, 0);
    o->joint = malloc((size_t)js->count * sizeof *o->joint), o->place = malloc((size_t)js->count * sizeof *o->place);
    if (!o->joint || !o->place) return no_memory(g);
    for (const PjNode *c = js->child; c; c = c->next) {
        const int node = (int)pj_int(c, 0);
        memcpy(o->place[o->n], g->world[node], sizeof(M4));
        if (ib) {
            M4 b;
            for (int r = 0; r < 4; r++) for (int k = 0; k < 4; k++) b[r][k] = number(&a, (uint32_t)o->n, k * 4 + r);
            mul(g->world[node], b, o->place[o->n]);
        }
        o->joint[o->n++] = g->joint_of[node];
    }
    return 0;
}

static void place(M4 w, const double *p, double k, const double *d, double *out, double *dir) {
    for (int r = 0; r < 3; r++) {
        out[r] += k * (w[r][0] * p[0] + w[r][1] * p[1] + w[r][2] * p[2] + w[r][3]);
        dir[r] += k * (w[r][0] * d[0] + w[r][1] * d[1] + w[r][2] * d[2]);
    }
}

static double det3(M4 w) {
    return w[0][0] * (w[1][1] * w[2][2] - w[1][2] * w[2][1]) - w[0][1] * (w[1][0] * w[2][2] - w[1][2] * w[2][0]) +
           w[0][2] * (w[1][0] * w[2][1] - w[1][1] * w[2][0]);
}

static int read_primitive(Gltf *g, const PjNode *prim, int node, const Skin *skin) {
    PeImpMesh *m = g->m;
    const PjNode *at = pj_get(prim, "attributes"), *idx = pj_get(prim, "indices"), *e = pj_get(prim, "extensions");
    const long long mode = pj_int(pj_get(prim, "mode"), 4), mat = pj_int(pj_get(prim, "material"), g->materials.n);
    if (mode < 4 || mode > 6) return 0;          /* points and lines: nothing to wear */
    if (pj_get(e, "KHR_draco_mesh_compression")) return bad(g, "the file's geometry is Draco compressed: export without compression", 0, 0);
    if (mat < 0 || mat > g->materials.n) return bad(g, "a mesh names a missing material", 0, 0);
    Acc pos, nrm = {0}, uv = {0}, jt = {0}, wt = {0}, in = {0};
    const PjNode *hn = pj_get(at, "NORMAL"), *hu = pj_get(at, "TEXCOORD_0"), *hj = pj_get(at, "JOINTS_0"), *hw = pj_get(at, "WEIGHTS_0");
    if (accessor(g, pj_get(at, "POSITION"), "vertices", 3, &pos) || (hn && accessor(g, hn, "normals", 3, &nrm)) ||
        (hu && accessor(g, hu, "texture coordinates", 2, &uv)) || (idx && accessor(g, idx, "triangles", 1, &in)))
        return -1;
    if (skin && (!hj || !hw)) return bad(g, "a skinned mesh has no joint weights", 0, 0);
    if (skin && (accessor(g, hj, "joint numbers", 4, &jt) || accessor(g, hw, "joint weights", 4, &wt))) return -1;
    if ((hn && nrm.count != pos.count) || (hu && uv.count != pos.count) || (skin && (jt.count != pos.count || wt.count != pos.count)))
        return bad(g, "a mesh's vertex lists differ in length", 0, 0);
    if (idx && in.type == 5126) return bad(g, "a mesh's triangles are not whole numbers", 0, 0);

    int holder = -1;                             /* unskinned: the joint it hangs from */
    if (!skin) for (int p = node; p >= 0 && holder < 0; p = g->parent[p]) holder = g->joint_of[p];
    const uint32_t corners = idx ? in.count : pos.count, tris = mode == 4 ? corners / 3 : corners >= 3 ? corners - 2 : 0;
    if (!skin && holder < 0 && m->joints) { m->loose_tris += tris; return 0; }
    if (grow(g, pos.count, tris)) return -1;

    const uint32_t base = m->verts;
    for (uint32_t i = 0; i < pos.count; i++) {
        PeImpMeshVertex *v = &m->vert[m->verts++];
        double p[3], d[3], o[3] = {0, 0, 0}, od[3] = {0, 0, 0}, sum = 0;
        memset(v, 0, sizeof *v);
        for (int c = 0; c < 3; c++) p[c] = number(&pos, i, c), d[c] = hn ? number(&nrm, i, c) : 0;
        for (int c = 0; c < 2; c++) v->uv[c] = hu ? (float)number(&uv, i, c) : 0;
        for (int k = 0; skin && k < 4; k++) {
            const double w = number(&wt, i, k), j = number(&jt, i, k);
            if (!(w > 0)) continue;
            if (!(j >= 0 && j < skin->n)) return bad(g, "a vertex follows joint %ld of a skin with %ld", (long)j, skin->n);
            v->joint[k] = (uint16_t)skin->joint[(int)j], v->weight[k] = (float)w, sum += w;
        }
        if (skin) {
            if (!(sum > 0) || !isfinite(sum)) return bad(g, "vertex %ld follows no joint", (long)i, 0);
            for (int k = 0; k < 4; k++)
                if (v->weight[k] > 0) place(skin->place[(int)number(&jt, i, k)], p, v->weight[k] / sum, d, o, od), v->weight[k] = (float)(v->weight[k] / sum);
        } else {
            place(g->world[node], p, 1, d, o, od);
            if (holder >= 0) v->joint[0] = (uint16_t)holder, v->weight[0] = 1;
        }
        const double len = sqrt(od[0] * od[0] + od[1] * od[1] + od[2] * od[2]);
        for (int c = 0; c < 3; c++) v->p[c] = (float)o[c], v->n[c] = len > 0 ? (float)(od[c] / len) : 0;
    }
    const int mirrored = !skin && det3(g->world[node]) < 0;
    for (uint32_t t = 0; t < tris; t++) {
        uint32_t a[3];
        if (mode == 4) a[0] = 3 * t, a[1] = a[0] + 1, a[2] = a[0] + 2;
        else if (mode == 5) a[0] = t, a[1] = t + 1 + (t & 1), a[2] = t + 2 - (t & 1);
        else a[0] = t + 1, a[1] = t + 2, a[2] = 0;
        PeImpMeshTri *o = &m->tri[m->tris++];
        o->material = (uint32_t)mat;
        for (int k = 0; k < 3; k++) {
            const uint32_t v = idx ? (uint32_t)number(&in, a[k], 0) : a[k];
            if (v >= pos.count) return bad(g, "a triangle has a missing vertex", 0, 0);
            o->v[k] = base + v;
        }
        if (mirrored) { const uint32_t s = o->v[1]; o->v[1] = o->v[2], o->v[2] = s; }
        if (hn) continue;                        /* no normals: each corner faces as its last triangle does */
        double e1[3], e2[3], c[3];
        for (int k = 0; k < 3; k++) e1[k] = m->vert[o->v[1]].p[k] - m->vert[o->v[0]].p[k], e2[k] = m->vert[o->v[2]].p[k] - m->vert[o->v[0]].p[k];
        c[0] = e1[1] * e2[2] - e1[2] * e2[1], c[1] = e1[2] * e2[0] - e1[0] * e2[2], c[2] = e1[0] * e2[1] - e1[1] * e2[0];
        const double len = sqrt(c[0] * c[0] + c[1] * c[1] + c[2] * c[2]);
        for (int k = 0; k < 3 && len > 0; k++) for (int q = 0; q < 3; q++) m->vert[o->v[k]].n[q] = (float)(c[q] / len);
    }
    return 0;
}

static int read_meshes(Gltf *g) {
    for (int i = 0; i < g->nodes.n; i++) {
        const PjNode *node = g->nodes.at[i], *ref = pj_get(node, "mesh"), *sr = pj_get(node, "skin");
        if (!g->shown[i] || !ref) continue;
        const PjNode *mesh = item(&g->meshes, pj_int(ref, -1)), *prims = pj_get(mesh, "primitives");
        if (!prims || prims->kind != PJ_ARRAY) return bad(g, "node %ld shows a missing mesh", i, 0);
        Skin skin = {0};
        const int s = (int)pj_int(sr, -1);
        int rc = sr && (s < 0 || s >= g->skins.n) ? bad(g, "node %ld names a missing skin", i, 0) : sr ? read_skin(g, s, &skin) : 0;
        for (const PjNode *p = prims->child; p && !rc; p = p->next) rc = read_primitive(g, p, i, sr ? &skin : NULL);
        free(skin.joint), free(skin.place);
        if (rc) return -1;
    }
    return g->m->tris || g->m->loose_tris ? 0 : bad(g, "the file shows no triangles", 0, 0);
}

/* ---- the container ---- */
static int extensions(Gltf *g) {
    /* those that change only how a surface shines, or that this reader does */
    const PjNode *req = pj_get(g->root, "extensionsRequired");
    for (const PjNode *c = req && req->kind == PJ_ARRAY ? req->child : NULL; c; c = c->next) {
        const char *name = pj_str(c, "?");
        if (!strncmp(name, "KHR_materials_", 14) || !strcmp(name, "KHR_mesh_quantization")) continue;
        if (strstr(name, "draco") || strstr(name, "meshopt")) return bad(g, "the file's geometry is compressed: export without compression", 0, 0);
        return bad_s(g, "the file needs the extension %.60s, which isn't supported", name);
    }
    return 0;
}

static int container(Gltf *g, const uint8_t *d, uint32_t size) {
    if (size < 20 || memcmp(d, "glTF", 4)) return bad(g, "not a binary glTF file (.glb)", 0, 0);
    if (pe_le32(d + 4) != 2) return bad(g, "glTF version %ld: only 2 is supported", (long)pe_le32(d + 4), 0);
    const uint32_t len = pe_le32(d + 8);
    if (len > size || len < 20) return bad(g, "the file is cut short", 0, 0);
    const uint32_t json = pe_le32(d + 12);
    if (pe_le32(d + 16) != GLB_JSON || json > len - 20) return bad(g, "the file's description is missing", 0, 0);
    for (uint32_t at = 20 + json; at <= len && len - at >= 8;) {
        const uint32_t n = pe_le32(d + at), kind = pe_le32(d + at + 4);
        if (n > len - at - 8) return bad(g, "the file is cut short", 0, 0);
        if (kind == GLB_BIN && !g->bin) g->bin = d + at + 8, g->bin_size = n;
        at += 8 + n;
    }
    char why[120] = "";
    g->root = pj_parse_real((const char *)d + 20, json, why, sizeof why);
    if (!g->root) return bad_s(g, "the file's description is broken (%s)", why);
    if (g->root->kind != PJ_OBJECT) return bad(g, "the file's description is broken", 0, 0);
    const PjNode *buffer = pj_at(pj_get(g->root, "buffers"), 0);
    if (pj_get(buffer, "uri")) return bad(g, "the model's data is in another file: export as one .glb", 0, 0);
    const long long want = pj_int(pj_get(buffer, "byteLength"), 0);
    if (want < 0 || want > g->bin_size) return bad(g, "the file is cut short", 0, 0);
    return 0;
}

int pe_imp_gltf_read(const uint8_t *data, uint32_t size, PeImpMesh *out, char *why, size_t n) {
    Gltf g = {.m = out, .why = why, .n = n};
    memset(out, 0, sizeof *out);
    int rc = container(&g, data, size) || extensions(&g) || list(&g, "accessors", &g.accessors) || list(&g, "bufferViews", &g.views) ||
             list(&g, "nodes", &g.nodes) || list(&g, "meshes", &g.meshes) || list(&g, "skins", &g.skins) ||
             list(&g, "materials", &g.materials) || list(&g, "textures", &g.textures) || list(&g, "images", &g.images) ||
             read_nodes(&g) || read_joints(&g) || read_materials(&g) || read_meshes(&g) || pe_imp_mesh_check(out, why, n);
    free(g.accessors.at), free(g.views.at), free(g.nodes.at), free(g.meshes.at);
    free(g.skins.at), free(g.materials.at), free(g.textures.at), free(g.images.at);
    free(g.parent), free(g.joint_of), free(g.shown), free(g.world);
    pj_free(g.root);
    if (rc) pe_imp_mesh_free(out);
    return rc ? -1 : 0;
}
