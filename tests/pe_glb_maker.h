#ifndef PE_GLB_MAKER_H
#define PE_GLB_MAKER_H
/* A made-up person as a .glb, for the custom-model tests: a box per body part on a named skeleton,
 * corners shared half and half between a joint and its parent, a PNG over all of it. */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct { uint8_t *b; size_t n, cap; } GlbBuf;
static void gb_put(GlbBuf *o, const void *p, size_t n) {
    if (o->n + n > o->cap) { o->cap = 2 * (o->n + n) + 256; o->b = realloc(o->b, o->cap); if (!o->b) abort(); }
    memcpy(o->b + o->n, p, n), o->n += n;
}
static void gb_le32(GlbBuf *o, uint32_t v) { const uint8_t b[4] = {(uint8_t)v, (uint8_t)(v >> 8), (uint8_t)(v >> 16), (uint8_t)(v >> 24)}; gb_put(o, b, 4); }
static void gb_be32(GlbBuf *o, uint32_t v) { const uint8_t b[4] = {(uint8_t)(v >> 24), (uint8_t)(v >> 16), (uint8_t)(v >> 8), (uint8_t)v}; gb_put(o, b, 4); }
static void gb_f32(GlbBuf *o, double d) { const float f = (float)d; uint32_t v; memcpy(&v, &f, 4); gb_le32(o, v); }

/* An RGBA PNG, its data stored and not compressed. */
static GlbBuf glb_png(const uint8_t *rgba, uint32_t w, uint32_t h) {
    GlbBuf z = {0}, o = {0};
    uint32_t a = 1, b = 0;
    gb_put(&z, "\x78\x01", 2);
    for (uint32_t y = 0; y < h; y++) {
        const uint32_t len = 1 + 4 * w;
        const uint8_t head[6] = {(uint8_t)(y + 1 == h), (uint8_t)len, (uint8_t)(len >> 8), (uint8_t)~len, (uint8_t)(~len >> 8), 0};
        gb_put(&z, head, 6), gb_put(&z, rgba + (size_t)4 * w * y, 4 * (size_t)w);
        for (uint32_t i = 0; i < len; i++) a = (a + z.b[z.n - len + i]) % 65521, b = (b + a) % 65521;
    }
    gb_be32(&z, b << 16 | a);
    gb_put(&o, "\x89PNG\r\n\x1a\n", 8);
    for (int c = 0; c < 3; c++) {
        GlbBuf k = {0};
        gb_put(&k, c == 0 ? "IHDR" : c == 1 ? "IDAT" : "IEND", 4);
        if (c == 0) gb_be32(&k, w), gb_be32(&k, h), gb_put(&k, "\x08\x06\0\0\0", 5);
        if (c == 1) gb_put(&k, z.b, z.n);
        uint32_t crc = ~0u;
        for (size_t i = 0; i < k.n; i++) { crc ^= k.b[i]; for (int q = 0; q < 8; q++) crc = crc >> 1 ^ (0xEDB88320u & (0u - (crc & 1))); }
        gb_be32(&o, (uint32_t)k.n - 4), gb_put(&o, k.b, k.n), gb_be32(&o, ~crc);
        free(k.b);
    }
    free(z.b);
    return o;
}

enum { GM_JOINTS = 19 };
/* hips, spine, chest, neck, head; per side collar, upper arm, forearm, hand, then thigh, shin, foot */
static const int k_gm_parent[GM_JOINTS] = {-1, 0, 1, 2, 3, 2, 5, 6, 7, 2, 9, 10, 11, 0, 13, 14, 0, 16, 17};
static const double k_gm_pos[GM_JOINTS][3] = {
    {0, 1.00, 0}, {0, 1.12, 0}, {0, 1.28, 0}, {0, 1.48, 0}, {0, 1.56, 0},
    {0.04, 1.42, 0}, {0.17, 1.42, 0}, {0.44, 1.42, 0}, {0.68, 1.42, 0},
    {-0.04, 1.42, 0}, {-0.17, 1.42, 0}, {-0.44, 1.42, 0}, {-0.68, 1.42, 0},
    {0.09, 0.95, 0}, {0.09, 0.52, 0}, {0.09, 0.09, -0.02}, {-0.09, 0.95, 0}, {-0.09, 0.52, 0}, {-0.09, 0.09, -0.02}};
static const double k_gm_box[GM_JOINTS][2][3] = {        /* from the joint */
    {{-.15, -.08, -.09}, {.15, .08, .09}}, {{-.13, -.04, -.08}, {.13, .13, .08}}, {{-.16, -.03, -.09}, {.16, .16, .10}},
    {{-.05, -.03, -.05}, {.05, .08, .05}}, {{-.08, 0, -.09}, {.08, .24, .10}},
    {{0, -.04, -.04}, {.1, .04, .04}}, {{0, -.05, -.05}, {.27, .05, .05}}, {{0, -.04, -.04}, {.24, .04, .04}}, {{0, -.02, -.05}, {.17, .02, .05}},
    {{-.1, -.04, -.04}, {0, .04, .04}}, {{-.27, -.05, -.05}, {0, .05, .05}}, {{-.24, -.04, -.04}, {0, .04, .04}}, {{-.17, -.02, -.05}, {0, .02, .05}},
    {{-.07, -.43, -.08}, {.07, 0, .08}}, {{-.05, -.43, -.06}, {.05, 0, .06}}, {{-.04, -.09, -.05}, {.04, 0, .17}},
    {{-.07, -.43, -.08}, {.07, 0, .08}}, {{-.05, -.43, -.06}, {.05, 0, .06}}, {{-.04, -.09, -.05}, {.04, 0, .17}}};
static const char *const k_gm_mixamo[GM_JOINTS] = {"mixamorig:Hips", "mixamorig:Spine", "mixamorig:Spine2", "mixamorig:Neck", "mixamorig:Head",
    "mixamorig:LeftShoulder", "mixamorig:LeftArm", "mixamorig:LeftForeArm", "mixamorig:LeftHand",
    "mixamorig:RightShoulder", "mixamorig:RightArm", "mixamorig:RightForeArm", "mixamorig:RightHand",
    "mixamorig:LeftUpLeg", "mixamorig:LeftLeg", "mixamorig:LeftFoot", "mixamorig:RightUpLeg", "mixamorig:RightLeg", "mixamorig:RightFoot"};

typedef struct {
    const char *const *names;        /* NULL: "n0", "n1", ... */
    double yaw;                      /* turned about the vertical, degrees */
    double size;                     /* 0: 1 */
    int grid;                        /* each box side in grid x grid squares; 0: 2 */
    int no_skin;
    int lying;
    int picture;                     /* its side; 0: 256 */
    const char *required;            /* an extension the file asks for */
    const char *cut;                 /* with: text of the JSON swapped for `paste` */
    const char *paste;
} GlbWant;

static GlbBuf glb_person(const GlbWant *w) {
    const int grid = w->grid ? w->grid : 2, side = w->picture ? w->picture : 256;
    const double k = w->size ? w->size : 1, co = cos(w->yaw * 3.14159265358979 / 180), si = sin(w->yaw * 3.14159265358979 / 180);
    GlbBuf pos = {0}, nrm = {0}, uv = {0}, jt = {0}, wt = {0}, ix = {0}, ib = {0}, bin = {0}, json = {0}, out = {0};
    uint32_t verts = 0;
#define TURN(v, o) do { const double x_ = (v)[0], y_ = w->lying ? -(v)[2] : (v)[1], z_ = w->lying ? (v)[1] : (v)[2]; \
        (o)[0] = co * x_ + si * z_, (o)[1] = y_, (o)[2] = -si * x_ + co * z_; } while (0)
    for (int j = 0; j < GM_JOINTS; j++)
        for (int f = 0; f < 6; f++) {
            const int ax = f / 2, up = f & 1, a = (ax + 1) % 3, b = (ax + 2) % 3;
            for (int q = 0; q <= grid; q++)
                for (int r = 0; r <= grid; r++) {
                    double v[3], n[3] = {0, 0, 0}, t[3];
                    v[ax] = k_gm_box[j][up][ax], n[ax] = up ? 1 : -1;
                    v[a] = k_gm_box[j][0][a] + (k_gm_box[j][1][a] - k_gm_box[j][0][a]) * q / grid;
                    v[b] = k_gm_box[j][0][b] + (k_gm_box[j][1][b] - k_gm_box[j][0][b]) * r / grid;
                    for (int c = 0; c < 3; c++) v[c] = (v[c] + k_gm_pos[j][c]) * k;
                    TURN(v, t);
                    for (int c = 0; c < 3; c++) gb_f32(&pos, t[c]);
                    TURN(n, t);
                    for (int c = 0; c < 3; c++) gb_f32(&nrm, t[c]);
                    /* 19 x 6 cells of the picture, its edges clear of the next cell's */
                    gb_f32(&uv, (j + 0.1 + 0.8 * q / grid) / GM_JOINTS), gb_f32(&uv, (f + 0.1 + 0.8 * r / grid) / 6);
                    const uint8_t follows[4] = {(uint8_t)j, (uint8_t)(k_gm_parent[j] < 0 ? 0 : k_gm_parent[j]), 0, 0};
                    const double share = q == 0 && k_gm_parent[j] >= 0 ? 0.25 : 0;
                    gb_put(&jt, follows, 4), gb_f32(&wt, 1 - share), gb_f32(&wt, share), gb_f32(&wt, 0), gb_f32(&wt, 0);
                }
            for (int q = 0; q < grid; q++)
                for (int r = 0; r < grid; r++) {
                    const uint32_t i = verts + (uint32_t)(q * (grid + 1) + r), d = (uint32_t)grid + 1;
                    const uint32_t tri[6] = {i, up ? i + d : i + 1, i + d + 1, i, up ? i + d + 1 : i + d + 1, up ? i + 1 : i + d};
                    for (int c = 0; c < 6; c++) gb_le32(&ix, tri[c]);
                }
            verts += (uint32_t)((grid + 1) * (grid + 1));
        }
    for (int j = 0; j < GM_JOINTS; j++) {                /* the bind matrices: a move back, by column */
        double v[3], t[3];
        for (int c = 0; c < 3; c++) v[c] = k_gm_pos[j][c] * k;
        TURN(v, t);
        for (int c = 0; c < 16; c++) gb_f32(&ib, c % 5 == 0 ? 1 : c >= 12 ? -t[c - 12] : 0);
    }
    uint8_t *rgba = malloc((size_t)side * (size_t)side * 4);
    for (int y = 0; y < side; y++)                       /* each part its own colour, shaded down */
        for (int x = 0; x < side; x++) {
            const int j = x * GM_JOINTS / side;
            uint8_t *c = rgba + 4 * (y * side + x);
            c[0] = (uint8_t)(40 + j * 11), c[1] = (uint8_t)(230 - j * 10), c[2] = (uint8_t)(60 + y * 120 / side), c[3] = 255;
        }
    GlbBuf png = glb_png(rgba, (uint32_t)side, (uint32_t)side);
    free(rgba);
    GlbBuf *const part[8] = {&pos, &nrm, &uv, &jt, &wt, &ix, &ib, &png};
    char s[4096];
#define J(...) gb_put(&json, s, (size_t)snprintf(s, sizeof s, __VA_ARGS__))
    J("{\"asset\":{\"version\":\"2.0\"},%s%s%s\"scene\":0,\"scenes\":[{\"nodes\":[0,1]}],\"nodes\":[", w->required ? "\"extensionsRequired\":[\"" : "", w->required ? w->required : "", w->required ? "\"]," : "");
    J("{\"name\":\"Body\",\"mesh\":0%s}", w->no_skin ? "" : ",\"skin\":0");
    for (int j = 0; j < GM_JOINTS; j++) {
        double v[3], t[3];
        for (int c = 0; c < 3; c++) v[c] = (k_gm_pos[j][c] - (k_gm_parent[j] < 0 ? 0 : k_gm_pos[k_gm_parent[j]][c])) * k;
        TURN(v, t);
        char name[64];
        snprintf(name, sizeof name, "n%d", j);
        J(",{\"name\":\"%s\",\"translation\":[%.9g,%.9g,%.6e]", w->names ? w->names[j] : name, t[0], t[1], t[2]);
        int kids = 0;
        for (int c = 0; c < GM_JOINTS; c++) if (k_gm_parent[c] == j) J("%s%d", kids++ ? "," : ",\"children\":[", c + 1);
        J("%s}", kids ? "]" : "");
    }
    J("],");
    if (!w->no_skin) {
        J("\"skins\":[{\"inverseBindMatrices\":6,\"joints\":[");
        for (int j = 0; j < GM_JOINTS; j++) J("%s%d", j ? "," : "", j + 1);
        J("]}],");
    }
    J("\"meshes\":[{\"primitives\":[{\"attributes\":{\"POSITION\":0,\"NORMAL\":1,\"TEXCOORD_0\":2%s},\"indices\":5,\"material\":0}]}],", w->no_skin ? "" : ",\"JOINTS_0\":3,\"WEIGHTS_0\":4");
    J("\"materials\":[{\"pbrMetallicRoughness\":{\"baseColorTexture\":{\"index\":0}}}],\"textures\":[{\"source\":0}],\"images\":[{\"mimeType\":\"image/png\",\"bufferView\":7}],\"accessors\":[");
    static const char *const shape[7] = {"VEC3", "VEC3", "VEC2", "VEC4", "VEC4", "SCALAR", "MAT4"};
    static const int type[7] = {5126, 5126, 5126, 5121, 5126, 5125, 5126};
    for (int a = 0; a < 7; a++) J("%s{\"bufferView\":%d,\"componentType\":%d,\"type\":\"%s\",\"count\":%u}", a ? "," : "", a, type[a], shape[a], a < 5 ? verts : a == 5 ? (unsigned)(ix.n / 4) : GM_JOINTS);
    J("],\"bufferViews\":[");
    for (int a = 0; a < 8; a++) {
        J("%s{\"buffer\":0,\"byteOffset\":%zu,\"byteLength\":%zu}", a ? "," : "", bin.n, part[a]->n);
        gb_put(&bin, part[a]->b, part[a]->n);
        while (bin.n % 4) gb_put(&bin, "", 1);
        free(part[a]->b);
    }
    J("],\"buffers\":[{\"byteLength\":%zu}]}", bin.n);
#undef J
#undef TURN
    if (w->cut) {                                        /* one change to the text */
        gb_put(&json, "", 1);
        char *at = strstr((char *)json.b, w->cut);
        GlbBuf o = {0};
        if (!at) abort();
        gb_put(&o, json.b, (size_t)(at - (char *)json.b)), gb_put(&o, w->paste, strlen(w->paste)), gb_put(&o, at + strlen(w->cut), strlen(at + strlen(w->cut)));
        free(json.b), json = o;
    }
    while (json.n % 4) gb_put(&json, " ", 1);
    gb_put(&out, "glTF", 4), gb_le32(&out, 2), gb_le32(&out, (uint32_t)(12 + 8 + json.n + 8 + bin.n));
    gb_le32(&out, (uint32_t)json.n), gb_put(&out, "JSON", 4), gb_put(&out, json.b, json.n);
    gb_le32(&out, (uint32_t)bin.n), gb_put(&out, "BIN", 4), gb_put(&out, bin.b, bin.n);
    free(json.b), free(bin.b);
    return out;
}
#endif
