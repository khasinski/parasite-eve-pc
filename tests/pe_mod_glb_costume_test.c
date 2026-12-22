/* A custom model to a costume, as F1 > Import does it (pe_import_job.c): a made-up .glb in the import
 * folder is read, built by the Wardrobe's own-proportions target into packs/custom-local, then measured
 * in the player character's own animations (pe1_fit_check). A second run builds nothing; a changed file
 * is built again; one that can't be used is reported and leaves the others alone; one with more faces
 * than the game has room for is refused when it is built.
 * Needs PE_TEST_DISC (Parasite Eve disc 1 .cue); else 77. PE_TEST_GLB=<file> adds a file of your own.
 * The results stay in PE_TEST_DIR for a look. */
#include <stdarg.h>
#include <SDL3/SDL.h>

#include "adapters/pe1/pe1_fit_check.h"
#include "pe_glb_maker.h"
#include "pe_imp_internal.h"
#include "pe_imp_pe.h"
#include "pe_import.h"
#include "pe_mod_api.h"
#include "pe_skin_pages.h"
#include "pe_skin_build.h"
#include "pe_wardrobe.h"

extern const PeMod pe_mod_pe_src_glb;
extern void pe1_skin_packer_register(void);

static int s_fail;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "%s:%d: CHECK(%s)\n", __FILE__, __LINE__, #c); s_fail = 1; } } while (0)
static char s_log[400];
void pe_mod_log(const char *mod, const char *fmt, ...) {
    (void)mod;
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(s_log, sizeof s_log, fmt, ap);
    va_end(ap);
    printf("  log: %s\n", s_log);
}

static int16_t s_normals[240][4];
static int normal_table(void) {
    static char text[1 << 21];
    FILE *f = fopen(PE_SOURCE_DIR "/src/main/render/object.c", "rb");
    if (!f) return -1;
    text[fread(text, 1, sizeof text - 1, f)] = 0;
    fclose(f);
    char *p = strstr(text, "g_RenderNormalTable[240] = {");
    if (!p) return -1;
    p = strchr(p, '{') + 1;
    for (int i = 0; i < 240; i++, p++) {
        int v[4];
        if (!(p = strchr(p, '{')) || sscanf(p, "{%d,%d,%d,%d}", &v[0], &v[1], &v[2], &v[3]) != 4) return -1;
        for (int k = 0; k < 4; k++) s_normals[i][k] = (int16_t)v[k];
    }
    return 0;
}

static PeImpPe1Build s_targets;
static void host_init(void) {}
static const void *host_open(char *why, size_t n) {
    char two[1200];
    const char *one = getenv("PE_TEST_DISC");
    snprintf(two, sizeof two, "%s", one);
    char *d = strstr(two, "Disc 1");
    if (d) d[5] = '2';
    if (!(s_targets.pe = pe_imp_pe_open(one, d ? two : NULL, why, n))) return NULL;
    pe_imp_pe_set_rooms(s_targets.pe, 20);
    s_targets.normals = (const int16_t (*)[4])s_normals;
    return &s_targets;
}
static void host_close(const void *t) { if (t) pe_imp_pe_close(s_targets.pe), s_targets.pe = NULL; }
static void host_frame(const char *id, int (*frame)(void *, void *)) { (void)id, (void)frame; }
static const ImportHost k_host = {sizeof k_host, host_init, host_open, host_close, host_frame};

static void write_file(const char *path, const void *b, size_t n) {
    FILE *f = fopen(path, "wb");
    CHECK(f && fwrite(b, 1, n, f) == n);
    if (f) fclose(f);
}

static int load(const char *folder, const char *file, PeImpBuf *o) {
    char path[1300];
    size_t n = 0;
    snprintf(path, sizeof path, "%s/%s", folder, file);
    void *d = SDL_LoadFile(path, &n);
    memset(o, 0, sizeof *o);
    if (!d) return -1;
    o->b = malloc(n), o->n = (uint32_t)n;
    memcpy(o->b, d, n);
    SDL_free(d);
    return 0;
}

static void measure(const char *folder, const PeImpBuf *aya) {
    PeImpBuf skin;
    Pe1FitCheck c;
    char why[300] = "";
    CHECK(!load(folder, "model.bin", &skin));
    if (!skin.b) return;
    if (pe1_fit_check(aya, &skin, 0, NULL, &c, why, sizeof why)) { fprintf(stderr, "%s: %s\n", folder, why); s_fail = 1; }
    else {
        static const char *const v[3] = {"pass", "warn", "refuse"};
        printf("  in %d poses: joints open %.2f%%, feet off %.2f%%, hands off %.2f%%, wider by %.2f%%: %s %s\n", c.poses, 100 * c.gap,
               100 * c.feet, 100 * c.hands, 100 * c.width, v[c.verdict], c.why);
        CHECK(c.verdict != PE1_FIT_REFUSE);
    }
    pe_imp_buf_free(&skin);
}

/* The finished files drawn back: every face's texels, through its page and its 16 colours as the game
 * finds them (pe_skin_pages.h), have the colour the made-up picture gives that part of the body. The chest
 * has five: its own, the collars' and the tops of both arms. */
static int s_seen_pages;
static void colours(const char *folder) {
    static uint16_t vram[512][1024];
    PeImpBuf mb, tb;
    PeImpRec *recs = NULL;
    PeImpMd md;
    uint32_t td, desc, end, uv;
    CHECK(!load(folder, "model.bin", &mb) && !load(folder, "texture.bin", &tb));
    if (!mb.b || !tb.b) return;
    const int pages = s_seen_pages = pe_skin_pages(tb.b, tb.n);
#define PUT(at, x, y, w, h) do { const uint8_t *s_ = (at); for (uint32_t k_ = 0; k_ < (uint32_t)(w) * (h); k_++) \
        vram[((y) + k_ / (w)) & 511][((x) + k_ % (w)) & 1023] = (uint16_t)(s_[2 * k_] | s_[2 * k_ + 1] << 8); } while (0)
    CHECK(!pe_imp_word(&tb, 4, &td) && !pe_imp_word(&tb, td + 0x28, &desc));
    for (uint32_t i = 0; i < desc >> 22; i++) {
        uint32_t r = (desc & 0x3fffff) + 20 * i, src = 0, rect = 0, sec = 0, rect2 = 0;
        CHECK(!pe_imp_word(&tb, r + 4, &src) && !pe_imp_word(&tb, r + 8, &rect) && !pe_imp_word(&tb, r + 12, &sec) && !pe_imp_word(&tb, r + 16, &rect2));
        const uint32_t w = rect & 0x3ff, h = src >> 24 ? src >> 24 : 256, w2 = rect2 & 0x3ff, h2 = sec >> 24;
        src &= 0xffffff;
        if (w && src + 2 * w * h <= tb.n) PUT(tb.b + src, rect >> 10 & 0x7ff, rect >> 21, w, h);
        src += sec & 0xffffff;
        if (sec & 0xffffff && w2 && src + 2 * w2 * h2 <= tb.n) PUT(tb.b + src, rect2 >> 10 & 0x7ff, rect2 >> 21, w2, h2);
    }
    for (int g = 1; g < pages; g++) {
        const uint8_t *p = pe_skin_page(tb.b, tb.n, pages, g);
        PUT(p, 960 - 64 * g, 256, 64, 256);
        PUT(p + 2 * PE_SKIN_PAGE_HALFWORDS, 0, 448 + 2 * g, 256, 2);
    }
#undef PUT
    if (pe_imp_records(&mb, 0x0C, &recs) < 1 || pe_imp_md_decode(&mb, recs[0].off, &md) || pe_imp_md_extent(&mb, recs[0].off, &end, &uv)) { CHECK(!"a model"); return; }
    const uint8_t *q = mb.b + recs[0].off + uv;
    uint32_t has[PE_IMP_PARTS_MAX] = {0};
    int worst = 0, faces = 0;
    for (int i = 0; i < md.pk[0] + md.pk[1]; i++) {
        const int n = i < md.pk[0] ? 4 : 3, clut = q[2] | q[3] << 8, page = q[6] | q[7] << 8;
        int part[3] = {-1, -1, -1}, u = 0, v = 0;
        for (int k = 0; k < 3; k++) {
            u += q[4 * k], v += q[4 * k + 1];
            for (int p = 0; p < md.parts; p++) if (md.D[i].idx[k] >= md.ptab[p].vs && md.D[i].idx[k] < md.ptab[p].vs + md.ptab[p].vc) part[k] = p;
        }
        q += 4 * n, u /= 3, v /= 3;
        const int index = vram[((page >> 4 & 1) * 256 + v) & 511][((page & 15) * 64 + u / 4) & 1023] >> 4 * (u & 3) & 15;
        const uint16_t c = vram[clut >> 6 & 511][((clut & 63) * 16 + index) & 1023];
        int best = 999, joint = 0;
        for (int j = 0; j < GM_JOINTS; j++) {
            const int off = abs((c & 31) * 255 / 31 - (40 + j * 11)) + abs((c >> 5 & 31) * 255 / 31 - (230 - j * 10));
            if (off < best) best = off, joint = j;
        }
        if (best > worst) worst = best;
        if (part[0] >= 0 && part[0] == part[1] && part[1] == part[2]) has[part[0]] |= 1u << joint, faces++;
    }
    uint32_t any = 0;
    int most = 0;
    for (int p = 0; p < md.parts; p++) {
        int n = 0;
        for (uint32_t b = has[p]; b; b &= b - 1) n++;
        if (n > most) most = n;
        any |= has[p];
    }
    printf("  drawn back: %d pages, %d faces, colours within %d, at most %d body parts' on one\n", pages, faces, worst, most);
    CHECK(worst <= 24 && most <= 5 && any == (1u << GM_JOINTS) - 1 && faces > 1000);
    free(recs), pe_imp_md_free(&md), pe_imp_buf_free(&mb), pe_imp_buf_free(&tb);
}

int main(void) {
    const char *disc = getenv("PE_TEST_DISC"), *own = getenv("PE_TEST_GLB");
    if (!disc || !*disc) { printf("PE_TEST_DISC not set: skipped\n"); return 77; }
    setvbuf(stdout, NULL, _IONBF, 0);
    static PeImportJob j;
    char file[1200], folder[1300], path[1400];
    j.host = &k_host;
    snprintf(j.discs, sizeof j.discs, "%s/glb-flow/models", PE_TEST_DIR), snprintf(j.store, sizeof j.store, "%s/glb-flow/store", PE_TEST_DIR);
    snprintf(j.packs, sizeof j.packs, "%s/glb-flow/packs", PE_TEST_DIR);
    CHECK(!normal_table() && !pe_imp_mkdirs(j.discs));
    const char *const old[] = {"images.json", "custom/catalog.json", "custom/sources.json", "custom/discs.json"};      /* a run before this one */
    for (int i = 0; i < 4; i++) snprintf(path, sizeof path, "%s/%s", j.store, old[i]), remove(path);
    int count = 0;
    char **left = SDL_GlobDirectory(j.discs, "*.glb", 0, &count);
    for (int i = 0; i < count; i++) snprintf(path, sizeof path, "%s/%s", j.discs, left[i]), remove(path);
    SDL_free(left);
    snprintf(folder, sizeof folder, "%s/custom-local/characters/made_up_own.custom", j.packs);
    snprintf(path, sizeof path, "%s/custom-local/characters/your_own_own.custom/character.json", j.packs), remove(path);
    snprintf(path, sizeof path, "%s/character.json", folder), remove(path);

    CHECK(!pe_mod_pe_src_glb.init() && !pe_skin_target_register());
    pe1_skin_packer_register();
    PeImpPe *pe = host_open(path, sizeof path) ? s_targets.pe : NULL;
    PeImpBuf aya = {0};
    CHECK(pe && !pe_imp_pe_image(pe, 20, &aya));
    host_close(&s_targets);
    if (!aya.b) { fprintf(stderr, "%s\n", path); return 1; }

    GlbBuf f = glb_person(&(GlbWant){.names = k_gm_mixamo, .grid = 3, .picture = 512});
    snprintf(file, sizeof file, "%s/Made Up.glb", j.discs);
    write_file(file, f.b, f.n);
    pe_import_job_run(&j);
    printf("first run: %d read, built %d (%s), failed %d %s\n", j.discs_read, j.built, j.built_names, j.failed, j.problem);
    CHECK(j.discs_read == 1 && j.built == 1 && !j.failed && !j.missing && strstr(j.games, "Custom models"));
    if (j.built == 1) {
        measure(folder, &aya);
        colours(folder);
        PeImpBuf t;
        CHECK(!load(folder, "character.json", &t) && strstr((char *)t.b, "Made Up (CUSTOM, own proportions)") && strstr((char *)t.b, "\"Custom\""));
        pe_imp_buf_free(&t);
        snprintf(path, sizeof path, "%s/custom-local", j.packs);
        CHECK(!load(path, "LICENSE", &t) && strstr((char *)t.b, "whoever made them"));
        pe_imp_buf_free(&t);
    }
    pe_import_job_run(&j);
    CHECK(!j.discs_read && j.unchanged == 1 && !j.built && j.current == 1 && !j.failed);

    /* another of the same name, in a folder of its own: said, not mixed up with the first */
    char twin[1200];
    snprintf(twin, sizeof twin, "%s/other", j.discs);
    CHECK(!pe_imp_mkdirs(twin));
    snprintf(twin, sizeof twin, "%s/other/made up.glb", j.discs);
    write_file(twin, f.b, f.n);
    pe_import_job_run(&j);
    CHECK(!j.discs_read && j.failed == 1 && strstr(j.problem, "same name"));
    remove(twin);

    /* changed, with a broken one and a heavy one beside it */
    free(f.b);
    f = glb_person(&(GlbWant){.names = k_gm_mixamo, .grid = 4, .yaw = 45, .size = 100, .picture = 512});
    write_file(file, f.b, f.n);
    snprintf(path, sizeof path, "%s/Broken.glb", j.discs);
    write_file(path, f.b, f.n / 2);
    free(f.b);
    f = glb_person(&(GlbWant){.names = k_gm_mixamo, .grid = 9, .picture = 64});
    snprintf(path, sizeof path, "%s/Heavy.glb", j.discs);
    write_file(path, f.b, f.n);
    free(f.b);
    pe_import_job_run(&j);
    printf("third run: %d read, built %d (%s), failed %d: %s\n", j.discs_read, j.built, j.built_names, j.failed, j.problem);
    CHECK(j.discs_read == 2 && j.built == 1 && j.failed == 2 && strstr(j.problem, "Heavy") && strstr(j.problem, "needs fewer"));
    measure(folder, &aya);
    colours(folder);
    CHECK(s_seen_pages > 1);                      /* or the palettes of several pages went untested */
    remove(path);                                  /* taken out again: no longer anyone's problem */
    pe_import_job_run(&j);
    printf("heavy one removed: built %d, current %d, failed %d %s\n", j.built, j.current, j.failed, j.problem);
    CHECK(!j.built && j.current == 1 && !j.missing && !strstr(j.problem, "Heavy"));

    if (own && *own) {
        size_t n = 0;
        void *d = SDL_LoadFile(own, &n);
        snprintf(path, sizeof path, "%s/Your Own.glb", j.discs);
        CHECK(d);
        if (d) write_file(path, d, n);
        SDL_free(d);
        pe_import_job_run(&j);
        printf("your own: built %d (%s), %s\n", j.built, j.built_names, j.problem);
        snprintf(folder, sizeof folder, "%s/custom-local/characters/your_own_own.custom", j.packs);
        if (j.built) measure(folder, &aya);
    }
    pe_imp_buf_free(&aya);
    puts(s_fail ? "FAILED" : "custom model to costume: ok");
    return s_fail;
}
