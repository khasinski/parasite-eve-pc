/* Custom models (mods/import/model, docs/CUSTOM_MODELS.md), with made-up .glb files and no disc:
 * reading, joints by name and by place, the Model a costume is built from, its texture, what is
 * refused and how, broken files, and a file going through the importer's scan to its catalog.
 * PE_TEST_GLB=<file> also reports on a file of your own. */
#include "pe_glb_maker.h"
#include "pe_imp_bones.h"
#include "pe_imp_fit.h"
#include "pe_imp_gltf.h"
#include "pe_imp_json.h"
#include "pe_imp_person.h"
#include "pe_mod_api.h"

static int s_fail;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "%s:%d: CHECK(%s)\n", __FILE__, __LINE__, #c); s_fail = 1; } } while (0)
void pe_mod_log(const char *mod, const char *fmt, ...) { (void)mod, (void)fmt; }
extern const PeMod pe_mod_pe_src_glb;

static int make(const GlbWant *w, const PeImpPersonOptions *opt, PeImpModel *m, PeImpPersonInfo *info, char *why, size_t n) {
    GlbBuf f = glb_person(w);
    PeImpMesh mesh;
    memset(m, 0, sizeof *m), why[0] = 0;
    int rc = pe_imp_gltf_read(f.b, (uint32_t)f.n, &mesh, why, n);
    if (!rc) rc = pe_imp_person_build(&mesh, opt, m, info, why, n), pe_imp_mesh_free(&mesh);
    free(f.b);
    return rc;
}

static void numbers(void) {
    static const char text[] = "[0.5,-2.25e2,1e-3,7,0.000001234567,123456789012345678901,-0.0,6.02e23,1e-320]";
    static const double want[] = {0.5, -225, 1e-3, 7, 0.000001234567, 123456789012345678901.0, 0, 6.02e23, 1e-320};
    char why[100];
    PjNode *r = pj_parse_real(text, strlen(text), why, sizeof why);
    CHECK(r && r->count == 9);
    for (int i = 0; r && i < 9; i++) CHECK(fabs(pj_real(pj_at(r, i), -1) - want[i]) <= fabs(want[i]) * 1e-12 + 1e-320);
    CHECK(pj_at(r, 3)->kind == PJ_INT);
    pj_free(r);
    CHECK(!pj_parse(text, strlen(text), why, sizeof why));             /* the importer's own files: whole numbers */
    static const char *const broken[] = {"1.", "1e", "1e999", "-", ".5", "1.5.2"};
    for (unsigned i = 0; i < sizeof broken / sizeof *broken; i++) CHECK(!pj_parse_real(broken[i], strlen(broken[i]), why, sizeof why));
}

/* Where a model's corners are, all parts together. */
static void extent(const PeImpModel *m, double lo[3], double hi[3]) {
    for (int c = 0; c < 3; c++) lo[c] = 1e9, hi[c] = -1e9;
    for (uint32_t p = 0; p < m->parts; p++)
        for (uint32_t i = 0; i < m->part[p].tris; i++)
            for (int k = 0; k < 3; k++)
                for (int c = 0; c < 3; c++) {
                    const double v = m->pos[p][c] + m->part[p].tri[i].v[k][c];
                    lo[c] = fmin(lo[c], v), hi[c] = fmax(hi[c], v);
                }
}

static void person(const char *what, const GlbWant *w, int by_name) {
    PeImpModel m, fitted;
    PeImpPersonInfo info;
    PeImpFitInfo fit;
    char why[256];
    if (make(w, NULL, &m, &info, why, sizeof why)) { fprintf(stderr, "%s: %s\n", what, why); s_fail = 1; return; }
    const int grid = w->grid ? w->grid : 2;
    CHECK(info.by_name == by_name && info.joints == GM_JOINTS && info.faces == (uint32_t)(GM_JOINTS * 6 * 2 * grid * grid));
    /* a person to the fit layer, nothing dropped but nothing-sized faces */
    CHECK(!pe_imp_fit_model(&m, NULL, PE_IMP_USE_COSTUME, &fitted, &fit, why, sizeof why) && fit.person && !fit.skinned);
    CHECK(fit.faces == info.faces && fit.height == 1800);
    pe_imp_model_free(&fitted);
    /* standing on y = its lowest, left at +x, toes to -z, whichever way the file had it */
    CHECK(abs(m.pos[2][0] + m.pos[5][0]) < 3 && m.pos[2][0] > 80 && m.pos[9][0] > 150 && m.pos[12][0] < -150);
    CHECK(m.pos[8][1] < m.pos[0][1] && m.pos[0][1] < m.pos[1][1] && m.pos[1][1] < m.pos[2][1] && m.pos[2][1] < m.pos[3][1]);
    double z = 0;
    for (uint32_t i = 0; i < m.part[4].tris; i++) for (int k = 0; k < 3; k++) z += m.part[4].tri[i].v[k][2];
    CHECK(z < 0);
    double lo[3], hi[3];
    extent(&m, lo, hi);
    const double unit = 1800 / (1.48 - 0.09);                  /* the neck to the ankle */
    CHECK(fabs(hi[1] - lo[1] - 1.80 * unit) < 4 && fabs(hi[0] - lo[0] - 1.70 * unit) < 4);
    /* each box on the part it was made for: collars with the chest, the spine with what it is nearest */
    const uint32_t box = (uint32_t)(12 * grid * grid);
    static const int k_part[GM_JOINTS] = {1, 1, 0, 8, 8, 0, 9, 10, 11, 0, 12, 13, 14, 2, 3, 4, 5, 6, 7};
    uint32_t want[15] = {0};
    for (int j = 0; j < GM_JOINTS; j++) want[k_part[j]] += box;
    for (int p = 0; p < 15; p++) if (m.part[p].tris != want[p]) { fprintf(stderr, "%s: part %d has %u faces, want %u\n", what, p, m.part[p].tris, want[p]); s_fail = 1; }
    /* normals still point out, and the colours are the picture's */
    double worst = 0;
    int out = 0, all = 0;
    for (uint32_t p = 0; p < m.parts; p++)
        for (uint32_t i = 0; i < m.part[p].tris; i++) {
            const PeImpFace *f = &m.part[p].tri[i];
            double e1[3], e2[3];
            for (int c = 0; c < 3; c++) e1[c] = f->v[1][c] - f->v[0][c], e2[c] = f->v[2][c] - f->v[0][c];
            const double d = (e1[1] * e2[2] - e1[2] * e2[1]) * f->n[0][0] + (e1[2] * e2[0] - e1[0] * e2[2]) * f->n[0][1] + (e1[0] * e2[1] - e1[1] * e2[0]) * f->n[0][2];
            out += d > 0, all++;
            for (int k = 0; k < 3; k++) {
                const uint32_t x = (f->page & 15u) * 128 + f->uv[k][0], y = f->uv[k][1];
                CHECK(x < m.w && y < 255 && (f->clut >> 6) < m.pal_rows);
                const uint8_t at = m.image[y * m.w + x];
                const uint16_t c = m.pal[f->clut >> 6][at];
                CHECK(at && c);
                int best = 999;                                   /* one of the parts' reds and greens, as the picture has them */
                for (int j = 0; j < GM_JOINTS; j++) {
                    const int r = abs((c & 31) * 255 / 31 - (40 + j * 11)), g = abs((c >> 5 & 31) * 255 / 31 - (230 - j * 10));
                    if (k_part[j] == (int)p && r + g < best) best = r + g;
                }
                worst = fmax(worst, best);
            }
        }
    CHECK(out == all);
    if (worst > 16) { fprintf(stderr, "%s: a colour is %g off\n", what, worst); s_fail = 1; }
    printf("  %-28s %u faces, %u pieces at %.2f, texture %ux%u, colours within %g\n", what, info.faces, info.pieces, info.texture_scale, m.w, m.h, worst);
    pe_imp_model_free(&m);
}

static void names(void) {
    static const char *const k_sets[][GM_JOINTS] = {
        {"pelvis", "spine_01", "spine_03", "neck_01", "head", "clavicle_l", "upperarm_l", "lowerarm_l", "hand_l", "clavicle_r", "upperarm_r", "lowerarm_r", "hand_r",
         "thigh_l", "calf_l", "foot_l", "thigh_r", "calf_r", "foot_r"},
        {"Bip01 Pelvis", "Bip01 Spine", "Bip01 Spine1", "Bip01 Neck", "Bip01 Head", "Bip01 L Clavicle", "Bip01 L UpperArm", "Bip01 L Forearm", "Bip01 L Hand",
         "Bip01 R Clavicle", "Bip01 R UpperArm", "Bip01 R Forearm", "Bip01 R Hand", "Bip01 L Thigh", "Bip01 L Calf", "Bip01 L Foot", "Bip01 R Thigh", "Bip01 R Calf", "Bip01 R Foot"},
        {"J_Bip_C_Hips", "J_Bip_C_Spine", "J_Bip_C_UpperChest", "J_Bip_C_Neck", "J_Bip_C_Head", "J_Bip_L_Shoulder", "J_Bip_L_UpperArm", "J_Bip_L_LowerArm", "J_Bip_L_Hand",
         "J_Bip_R_Shoulder", "J_Bip_R_UpperArm", "J_Bip_R_LowerArm", "J_Bip_R_Hand", "J_Bip_L_UpperLeg", "J_Bip_L_LowerLeg", "J_Bip_L_Foot", "J_Bip_R_UpperLeg", "J_Bip_R_LowerLeg", "J_Bip_R_Foot"},
        {"DEF-hips", "DEF-spine.001", "DEF-spine.003", "DEF-neck", "DEF-head", "DEF-shoulder.L", "DEF-upper_arm.L", "DEF-forearm.L", "DEF-hand.L",
         "DEF-shoulder.R", "DEF-upper_arm.R", "DEF-forearm.R", "DEF-hand.R", "DEF-thigh.L", "DEF-shin.L", "DEF-foot.L", "DEF-thigh.R", "DEF-shin.R", "DEF-foot.R"},
        {"hip", "spine", "chest", "neck", "head", "leftshoulder", "leftarm", "leftforearm", "lefthand", "rightshoulder", "rightarm", "rightforearm", "righthand",
         "leftupleg", "leftleg", "leftfoot", "rightupleg", "rightleg", "rightfoot"},
        {"CC_Base_Hip", "CC_Base_Waist", "CC_Base_Spine02", "CC_Base_NeckTwist01", "CC_Base_Head", "CC_Base_L_Clavicle", "CC_Base_L_Upperarm", "CC_Base_L_Forearm", "CC_Base_L_Hand",
         "CC_Base_R_Clavicle", "CC_Base_R_Upperarm", "CC_Base_R_Forearm", "CC_Base_R_Hand", "CC_Base_L_Thigh", "CC_Base_L_Calf", "CC_Base_L_Foot", "CC_Base_R_Thigh", "CC_Base_R_Calf", "CC_Base_R_Foot"},
    };
    static const char *const k_say[] = {"Unreal names", "Biped names", "VRM names", "Rigify names", "one-word names", "Character Creator names"};
    for (unsigned i = 0; i < sizeof k_sets / sizeof *k_sets; i++) {
        GlbBuf f = glb_person(&(GlbWant){.names = k_sets[i]});
        PeImpMesh m;
        int j[PE_JOINTS];
        char why[200];
        static const int want[PE_JOINTS] = {2, 3, 4, 0, 6, 7, 8, 10, 11, 12, 13, 14, 15, 16, 17, 18};
        CHECK(!pe_imp_gltf_read(f.b, (uint32_t)f.n, &m, why, sizeof why));
        if (pe_imp_bones_by_name(&m, j, why, sizeof why)) { fprintf(stderr, "%s: %s\n", k_say[i], why); s_fail = 1; }
        else for (int q = 0; q < PE_JOINTS; q++)
            if (j[q] != want[q] && !(q == PE_JOINT_NECK && i == 5)) { fprintf(stderr, "%s: joint %d is %d, want %d\n", k_say[i], q, j[q], want[q]); s_fail = 1; }
        pe_imp_mesh_free(&m), free(f.b);
    }
    /* another tool's words */
    static const char *k_mine[GM_JOINTS];
    memcpy(k_mine, k_sets[0], sizeof k_mine);
    k_mine[4] = "cabeza";
    GlbBuf f = glb_person(&(GlbWant){.names = k_mine});
    PeImpMesh m;
    int j[PE_JOINTS];
    char why[200];
    CHECK(!pe_imp_gltf_read(f.b, (uint32_t)f.n, &m, why, sizeof why));
    CHECK(pe_imp_bones_by_name(&m, j, why, sizeof why) == -1 && strstr(why, "head"));
    CHECK(!pe_imp_bones_add_name("cabeza", PE_BONE_HEAD) && !pe_imp_bones_by_name(&m, j, why, sizeof why) && j[PE_JOINT_HEAD] == 4);
    pe_imp_mesh_free(&m), free(f.b);
}

static void refuse(const char *what, const GlbWant *w, const char *says) {
    PeImpModel m;
    char why[256];
    const int rc = make(w, NULL, &m, NULL, why, sizeof why);
    if (!rc || !strstr(why, says)) { fprintf(stderr, "%s: %s\n", what, rc ? why : "accepted"); s_fail = 1; }
    else printf("  %-28s refused: %s\n", what, why);
    if (!rc) pe_imp_model_free(&m);
}

/* Every cut and a few thousand changed bytes: an answer, never a crash (run it under a sanitizer). */
static void broken(void) {
    GlbBuf f = glb_person(&(GlbWant){.names = k_gm_mixamo, .grid = 1, .picture = 32});
    char why[256];
    uint32_t seed = 12345, taken = 0, refused = 0;
    uint8_t *b = malloc(f.n);
    const uint32_t json = (uint32_t)f.b[12] | (uint32_t)f.b[13] << 8;
    const int rounds = getenv("PE_TEST_ROUNDS") ? atoi(getenv("PE_TEST_ROUNDS")) : 4000;
    for (int i = 0; i < rounds; i++) {
        uint32_t size = (uint32_t)f.n;
        memcpy(b, f.b, f.n);
        for (int k = 0; k < 1 + i % 3; k++) {
            seed = seed * 1103515245u + 12345u;
            const uint32_t at = i % 2 ? 20 + (seed >> 8) % json : (seed >> 8) % size;
            b[at] = i % 2 ? (uint8_t)"0123456789-.e\"[]{}:,"[(seed >> 4) % 20] : (uint8_t)(seed >> 3);
        }
        if (i % 5 == 0) size = (seed >> 6) % size;
        uint8_t *exact = malloc(size ? size : 1);          /* its own allocation, so a read past it shows */
        memcpy(exact, b, size);
        PeImpMesh m;
        PeImpModel o;
        if (pe_imp_gltf_read(exact, size, &m, why, sizeof why)) refused++;
        else {
            if (pe_imp_person_build(&m, NULL, &o, NULL, why, sizeof why)) refused++;
            else taken++, pe_imp_model_free(&o);
            pe_imp_mesh_free(&m);
        }
        free(exact);
    }
    free(b), free(f.b);
    printf("  %u broken files refused, %u harmless changes read\n", refused, taken);
    CHECK(refused > (uint32_t)rounds / 4);
}

static int fake_picture(const uint8_t *d, size_t n, PeImpPicture *o, char *why, size_t wn) {
    (void)why, (void)wn;
    if (n < 4 || memcmp(d, "FAKE", 4)) return 1;
    o->w = o->h = 1;
    return (o->rgba = calloc(1, 4)) ? 0 : -1;
}

/* stands in for a decoder that finds an 8192 x 8192 picture; never read, so nothing is behind it */
static int s_vast;
static int vast_picture(const uint8_t *d, size_t n, PeImpPicture *o, char *why, size_t wn) {
    (void)d, (void)n, (void)why, (void)wn;
    if (!s_vast) return 1;
    o->w = o->h = PE_IMP_PICTURE_SIDE_MAX;
    return (o->rgba = calloc(1, 4)) ? 0 : -1;
}

/* Many large pictures compress into a small file: refused before they fill the memory. */
static void many_pictures(void) {
#define MAT(i) "{\"pbrMetallicRoughness\":{\"baseColorTexture\":{\"index\":" #i "}}}"
#define PIC "{\"mimeType\":\"image/png\",\"bufferView\":7}"
    CHECK(!pe_imp_add_picture_decoder(vast_picture));
    s_vast = 1;
    refuse("three pictures of 8192 a side", &(GlbWant){.names = k_gm_mixamo,
           .cut = MAT(0) "],\"textures\":[{\"source\":0}],\"images\":[",
           .paste = MAT(0) "," MAT(1) "," MAT(2) "],\"textures\":[{\"source\":0},{\"source\":1},{\"source\":2}],\"images\":[" PIC "," PIC ","}, "too large together");
    s_vast = 0;
}

static void pictures(void) {
    PeImpPicture p;
    char why[120];
    CHECK(pe_imp_picture_decode((const uint8_t *)"FAKE", 4, &p, why, sizeof why) == -1);
    CHECK(!pe_imp_add_picture_decoder(fake_picture) && !pe_imp_picture_decode((const uint8_t *)"FAKE", 4, &p, why, sizeof why) && p.w == 1);
    free(p.rgba);
}

/* Holes stay holes, a repeat past the picture's edge reads it again, a colour alone needs no picture. */
static void surfaces(void) {
    uint8_t px[4 * 64];
    for (int i = 0; i < 64; i++) px[4 * i] = 255, px[4 * i + 1] = px[4 * i + 2] = 0, px[4 * i + 3] = i % 8 < 4 ? 255 : 0;
    PeImpPicture pic = {8, 8, px};
    PeImpMeshMaterial mt[2] = {{{1, 1, 1}, 0, 1, 0.5f}, {{0, 1, 0}, -1, 0, 0}};
    PeImpMeshVertex v[6] = {0};
    static const float uv[6][2] = {{3.05f, -1.95f}, {3.95f, -1.95f}, {3.05f, -1.05f}, {0, 0}, {9, 9}, {0, 9}};
    for (int i = 0; i < 6; i++) memcpy(v[i].uv, uv[i], sizeof uv[i]);
    PeImpMeshTri t[2] = {{{0, 1, 2}, 0}, {{3, 4, 5}, 1}};
    PeImpMesh m = {.verts = 6, .tris = 2, .materials = 2, .pictures = 1, .vert = v, .tri = t, .material = mt, .picture = &pic};
    PeImpAtlas a;
    char why[160];
    CHECK(!pe_imp_atlas_build(&m, NULL, &a, why, sizeof why));
    uint16_t c[2][3];
    for (int i = 0; i < 2; i++)
        for (int k = 0; k < 3; k++) c[i][k] = a.pal[a.face[i].clut >> 6][a.image[a.face[i].uv[k][1] * a.w + (a.face[i].page & 15u) * 128 + a.face[i].uv[k][0]]];
    CHECK(c[0][0] == 31 && c[0][1] == 0 && c[0][2] == 31);
    CHECK(c[1][0] == 31 << 5 && c[1][1] == 31 << 5 && c[1][2] == 31 << 5);
    pe_imp_atlas_free(&a);
}

/* A piece's neighbours in the picture never colour it, however much smaller it becomes: a red strip on
 * a picture that is blue everywhere else, 8 source texels to one. */
static void seams(void) {
    enum { SIDE = 2048, N = 60 };
    uint8_t *px = malloc(4 * SIDE * SIDE);
    PeImpMeshVertex *v = calloc(N * 3, sizeof *v);
    PeImpMeshTri *t = calloc(N, sizeof *t);
    for (int y = 0; y < SIDE; y++)
        for (int x = 0; x < SIDE; x++) {
            uint8_t *c = px + 4 * (y * SIDE + x);
            const int in = x - y >= -1 && x - y <= 201;          /* a texel more than the strip */
            c[0] = in ? 255 : 0, c[1] = 0, c[2] = in ? 0 : 255, c[3] = 255;
        }
    for (int i = 0; i < N; i++) {                                /* a slanted strip, every other triangle its own piece */
        const double a = 30.0 * i + 10;
        const double at[3][2] = {{a, a}, {a + 200, a}, {a + 30 + 200 * (i & 1), a + 30}};
        for (int k = 0; k < 3; k++) v[3 * i + k].uv[0] = (float)(at[k][0] / SIDE), v[3 * i + k].uv[1] = (float)(at[k][1] / SIDE), t[i].v[k] = (uint32_t)(3 * i + k);
    }
    PeImpPicture pic = {SIDE, SIDE, px};
    PeImpMeshMaterial mt = {{1, 1, 1}, 0, 0, 0};
    PeImpMesh m = {.verts = 3 * N, .tris = N, .materials = 1, .pictures = 1, .vert = v, .tri = t, .material = &mt, .picture = &pic};
    PeImpAtlas a;
    char why[160];
    int blue = 0, all = 0;
    CHECK(!pe_imp_atlas_build(&m, &(PeImpAtlasOptions){.pages = 1}, &a, why, sizeof why));
    CHECK(a.scale < 0.9);
    for (uint32_t y = 0; y < a.h; y++)
        for (uint32_t x = 0; x < a.w; x++) if (a.image[y * a.w + x]) all++, blue += a.pal[0][a.image[y * a.w + x]] >> 10 != 0;
    CHECK(all > 1000 && !blue);
    printf("  seams: %d texels at %.2f, %d of them the neighbours'\n", all, a.scale, blue);
    pe_imp_atlas_free(&a);
    /* a cloth that repeats a few times, and coordinates nobody meant: an answer, soon */
    static const float k_far[] = {40, 3e5f, 1e30f};
    for (int i = 0; i < 3; i++) {
        for (int k = 0; k < 3 * N; k++) v[k].uv[0] = k % 3 == 1 ? k_far[i] : 0, v[k].uv[1] = k % 3 == 2 ? k_far[i] : 0;
        CHECK(!pe_imp_atlas_build(&m, NULL, &a, why, sizeof why));
        pe_imp_atlas_free(&a);
    }
    free(px), free(v), free(t);
}

/* A file in a folder to a catalogued model, through the same scan a disc image takes. */
static void scan(void) {
    char root[600], file[700], why[200];
    snprintf(root, sizeof root, "%s/glb-store", PE_TEST_DIR);
    snprintf(file, sizeof file, "%s/Night_Dress #2.glb", PE_TEST_DIR);
    CHECK(!pe_mod_pe_src_glb.init());
    CHECK(pe_imp_is_loose("C:\\models\\Any.GLB") && pe_imp_is_loose(file) && !pe_imp_is_loose("disc.iso"));
    GlbBuf f = glb_person(&(GlbWant){.names = k_gm_mixamo});
    CHECK(!pe_imp_mkdirs(root));
    FILE *o = fopen(file, "wb");
    CHECK(o && fwrite(f.b, 1, f.n, o) == f.n);
    if (o) fclose(o);
    PeImpScan sc;
    CHECK(!pe_imp_scan(root, file, NULL, &sc) && !strcmp(sc.game, "custom") && !sc.refused);
    PeImpAsset *a = NULL;
    const int n = pe_imp_catalog_assets(root, "custom", &a);
    CHECK(n == 1);
    if (n == 1) {
        PeImpModel m;
        CHECK(!strncmp(a[0].id, "custom:player/night_dress_2_", 28) && !strcmp(a[0].name, "Night Dress #2") && pe_imp_rig_for(a[0].id));
        CHECK(!pe_imp_catalog_model(root, a[0].id, &m, why, sizeof why) && m.bones == 15);
        pe_imp_model_free(&m);
        char folder[1100];
        CHECK(!pe_imp_pack_folder("p", &a[0], "own", folder, sizeof folder) && strstr(folder, "_own.custom"));
    }
    free(a);
    /* a file that can't be used says why */
    f.b[20] = '!';
    o = fopen(file, "wb");
    if (o) fwrite(f.b, 1, f.n, o), fclose(o);
    const int rc = pe_imp_scan(root, file, NULL, &sc);
    CHECK((rc || sc.refused) && strstr(sc.last_error, "description"));
    pe_imp_catalog_release();
    remove(file), free(f.b);
}

/* Names that differ only in their spaces are different models. */
static void spellings(void) {
    static const char *const k_name[] = {"Made Up.glb", "made_up.glb", "Made-Up.glb", "Made  Up.glb"};
    char root[600], file[700];
    snprintf(root, sizeof root, "%s/glb-names", PE_TEST_DIR);
    CHECK(!pe_imp_mkdirs(root));
    GlbBuf f = glb_person(&(GlbWant){.names = k_gm_mixamo});
    for (int i = 0; i < 4; i++) {
        snprintf(file, sizeof file, "%s/%s", root, k_name[i]);
        FILE *o = fopen(file, "wb");
        CHECK(o && fwrite(f.b, 1, f.n, o) == f.n);
        if (o) fclose(o);
        PeImpScan sc;
        CHECK(!pe_imp_scan(root, file, NULL, &sc) && !sc.refused);
        remove(file);
    }
    PeImpAsset *a = NULL;
    const int n = pe_imp_catalog_assets(root, "custom", &a);
    CHECK(n == 4);
    int plain = 0;
    for (int i = 0; i < n; i++) plain += !strcmp(a[i].id, "custom:player/made_up") && !strcmp(a[i].name, "Made Up");
    CHECK(plain == 1);
    free(a), free(f.b);
    pe_imp_catalog_release();
}

static void own_file(const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) { printf("  %s can't be opened\n", path); s_fail = 1; return; }
    fseek(f, 0, SEEK_END);
    const long size = ftell(f);
    uint8_t *b = malloc((size_t)size + 1);
    rewind(f);
    const size_t got = fread(b, 1, (size_t)size, f);
    fclose(f);
    PeImpMesh mesh;
    PeImpModel m;
    PeImpPersonInfo info = {0};
    char why[256] = "";
    int rc = pe_imp_gltf_read(b, (uint32_t)got, &mesh, why, sizeof why);
    if (!rc) {
        printf("  read: %u joints, %u triangles, %u pictures\n", mesh.joints, mesh.tris, mesh.pictures);
        rc = pe_imp_person_build(&mesh, NULL, &m, &info, why, sizeof why), pe_imp_mesh_free(&mesh);
    }
    if (rc) printf("  refused: %s\n", why);
    else printf("  a person: %u faces, %u pieces at %.3f, joints by %s\n", info.faces, info.pieces, info.texture_scale, info.by_name ? "name" : "place"), pe_imp_model_free(&m);
    free(b);
}

int main(void) {
    numbers();
    person("a person", &(GlbWant){.names = k_gm_mixamo}, 1);
    person("in centimetres, finer", &(GlbWant){.names = k_gm_mixamo, .size = 100, .grid = 5, .picture = 1024}, 1);
    person("facing +x", &(GlbWant){.names = k_gm_mixamo, .yaw = 90}, 1);
    person("facing away", &(GlbWant){.names = k_gm_mixamo, .yaw = 180}, 1);
    person("names that say nothing", &(GlbWant){.names = NULL}, 0);
    names();
    refuse("no skeleton", &(GlbWant){.no_skin = 1}, "no skeleton");
    refuse("lying down", &(GlbWant){.names = k_gm_mixamo, .lying = 1}, "not standing");
    refuse("too many triangles", &(GlbWant){.names = k_gm_mixamo, .grid = 18}, "triangles: the most");
    refuse("compressed", &(GlbWant){.names = k_gm_mixamo, .required = "KHR_draco_mesh_compression"}, "without compression");
    refuse("an unknown extension", &(GlbWant){.names = k_gm_mixamo, .required = "X_future"}, "X_future");
    refuse("a picture outside", &(GlbWant){.names = k_gm_mixamo, .cut = "\"bufferView\":7}", .paste = "\"uri\":\"a.png\"}"}, "not inside the file");
    refuse("data outside", &(GlbWant){.names = k_gm_mixamo, .cut = "\"buffers\":[{", .paste = "\"buffers\":[{\"uri\":\"a.bin\","}, "another file");
    refuse("a list past the end", &(GlbWant){.names = k_gm_mixamo, .cut = "\"byteLength\":", .paste = "\"byteLength\":9"}, "outside the file");
    pictures();
    many_pictures();
    surfaces();
    seams();
    broken();
    scan();
    spellings();
    if (getenv("PE_TEST_GLB")) own_file(getenv("PE_TEST_GLB"));
    puts(s_fail ? "FAILED" : "custom models: ok");
    return s_fail;
}
