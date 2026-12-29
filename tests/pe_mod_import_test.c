/* Importer core (mods/import/core) on made-up data: SHA-256, the JSON reader, file patterns, the
 * model store round trip, made-up disc images (cooked .iso, raw .bin behind a .cue) scanned into a
 * store and catalog by a made-up model reader, naming, disc IDs, companion files (a VAB bank) and
 * disc-backed loading. No game's reader is needed: each source game's own readers are tested
 * where they live. */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif
#include "pe_imp.h"
#include "pe_imp_disc_pool.h"
#include "pe_imp_internal.h"
#include "pe_imp_pe.h"
#include "pe_imp_scan_mt.h"
#include "pe_imp_spu.h"

static int s_fail;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "%s:%d: CHECK(%s)\n", __FILE__, __LINE__, #c); s_fail = 1; } } while (0)

/* ---- little-endian writer ---- */
typedef struct { uint8_t *b; size_t n, cap; } W;
static void put(W *w, const void *p, size_t n) {
    if (w->n + n > w->cap) { w->cap = (w->n + n) * 2 + 64; w->b = realloc(w->b, w->cap); assert(w->b); }
    memcpy(w->b + w->n, p, n), w->n += n;
}
static void p8(W *w, unsigned v) { uint8_t b = (uint8_t)v; put(w, &b, 1); }
static void p16(W *w, unsigned v) { p8(w, v), p8(w, v >> 8); }
static void p32(W *w, uint32_t v) { p16(w, v & 0xffff), p16(w, v >> 16); }
static void at32(W *w, size_t at, uint32_t v) { for (int i = 0; i < 4; i++) w->b[at + i] = (uint8_t)(v >> 8 * i); }

/* A made-up model: 3 bones (0 root, 1 and 2 children of 0), 2 parts (part 0: one triangle,
 * part 1: one quad), a 4x2 image with one 256-colour palette. */
static void made_up_model(PeImpModel *m) {
    memset(m, 0, sizeof *m);
    static const int32_t rel[3][3] = {{0, -100, 0}, {10, 20, 30}, {-10, 20, 30}};
    m->bones = 3;
    m->parent = malloc(3 * sizeof *m->parent), m->rel = malloc(3 * sizeof *m->rel), m->pos = malloc(3 * sizeof *m->pos);
    assert(m->parent && m->rel && m->pos);
    for (int i = 0; i < 3; i++) {
        m->parent[i] = (int16_t)(i ? 0 : -1);
        for (int c = 0; c < 3; c++) m->rel[i][c] = rel[i][c], m->pos[i][c] = rel[i][c] + (i ? rel[0][c] : 0);
    }
    m->parts = 2;
    m->part = calloc(2, sizeof *m->part);
    assert(m->part);
    for (int part = 0; part < 2; part++) {
        const int k = part ? 4 : 3;
        PeImpFace *f = calloc(1, sizeof *f);
        assert(f);
        for (int j = 0; j < k; j++) {
            const int v = k - 1 - j;                              /* corners in reverse, as some sources store them */
            f->v[j][0] = (int16_t)(v * 7 + part), f->v[j][1] = (int16_t)-v, f->v[j][2] = 3;
            f->n[j][1] = 4096;
            f->uv[j][0] = (uint8_t)j, f->uv[j][1] = 1;
        }
        f->clut = 0x7F00, f->page = 0x001F;
        if (part) m->part[part].quad = f, m->part[part].quads = 1;
        else m->part[part].tri = f, m->part[part].tris = 1;
    }
    m->pal_rows = 1;
    m->pal = calloc(1, sizeof *m->pal);
    m->w = 4, m->h = 2;
    m->image = malloc(8);
    assert(m->pal && m->image);
    for (int c = 0; c < 256; c++) m->pal[0][c] = (uint16_t)(c * 3);
    for (int i = 0; i < 8; i++) m->image[i] = (uint8_t)(i * 11);
}

/* Its file on a made-up disc: "MDL1" and a version word. Anything else is refused. */
static const uint8_t k_model_file[8] = {'M', 'D', 'L', '1', 1, 0, 0, 0};
static int read_model(const uint8_t *data, uint32_t size, const char *path, PeImpSink *sink, char *why, size_t n) {
    (void)path;
    if (size != sizeof k_model_file || memcmp(data, k_model_file, sizeof k_model_file)) {
        snprintf(why, n, "not a made-up model (%u bytes)", (unsigned)size);
        return -1;
    }
    PeImpModel *m = malloc(sizeof *m);
    if (!m) return -1;
    made_up_model(m);
    return pe_imp_emit(sink, PE_IMP_MODEL, "model/one", "ONE", m);
}
static const PeImpReader k_model_reader = {
    {PE_IMP_API_VERSION, sizeof(PeImpReader)}, "test", "ps1", "mdl", 1, PE_IMP_MODEL,
    "GAME/MDL/*.MDL", "human player", read_model};
static const char k_naming[] = "{\"model/one\": {\"id\": \"player/one\", \"name\": \"One\"}}";
static const char k_naming_b[] = "{\"model/one\": {\"id\": \"player/one_b\", \"name\": \"One B\"}}";

/* A VAB bank (header file + its .VB companion), read by the core's own pair reader. */
static const PeImpReader k_sound_reader = {
    .api = {PE_IMP_API_VERSION, sizeof(PeImpReader)},
    .game = "test", .platform = "ps1", .format = "vab",
    .version = 1, .produces = PE_IMP_SOUND, .match = "COMMON/SOUND/*.EDH",
    .tags = "sound sample", .companion = ".VB", .read_pair = pe_imp_vab_pair
};

static void test_basics(void) {
    char h[65];
    pe_imp_sha256_hex((const uint8_t *)"", 0, h);
    CHECK(!strcmp(h, "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855"));
    pe_imp_sha256_hex((const uint8_t *)"abc", 3, h);
    CHECK(!strcmp(h, "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"));
    char m56[] = "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq";
    pe_imp_sha256_hex((const uint8_t *)m56, strlen(m56), h);
    CHECK(!strcmp(h, "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1"));

    const char *good = "{\"a\": [1, -2, {\"b\": \"x\\u00e9\\n\"}], \"t\": true, \"z\": null}";
    char why[160];
    PjNode *j = pj_parse(good, strlen(good), why, sizeof why);
    CHECK(j && pj_int(pj_at(pj_get(j, "a"), 1), 0) == -2);
    CHECK(j && !strcmp(pj_str(pj_get(pj_at(pj_get(j, "a"), 2), "b"), ""), "x\xc3\xa9\n"));
    pj_free(j);
    const char *bad[] = {"", "{", "[1,]", "{\"a\" 1}", "1.5", "\"\\ud800\"", "[1] 2", "\"a", "{\"a\":tru}"};
    for (size_t i = 0; i < sizeof bad / sizeof *bad; i++) {
        j = pj_parse(bad[i], strlen(bad[i]), why, sizeof why);
        CHECK(!j);
        pj_free(j);
    }
    char deep[200];
    memset(deep, '[', sizeof deep);
    CHECK(!pj_parse(deep, sizeof deep, why, sizeof why));

    CHECK(pe_imp_match("DT?/MDL/MD??.MDL", "DT1/MDL/MD01.MDL"));
    CHECK(pe_imp_match("dt?/mdl/md??.mdl", "DT0/MDL/MD0C.MDL"));
    CHECK(!pe_imp_match("DT?/MDL/MD??.MDL", "DT1/MDL/MD01W00.MDW"));
    CHECK(!pe_imp_match("DT?/MDL/MD??.MDL", "DT1/MDL/X/MD01.MDL"));
    CHECK(pe_imp_match("*/FO*.MDL", "FOES/FO1000.MDL"));
    CHECK(!pe_imp_match("*.MDL", "FOES/FO1000.MDL"));
}

static void test_model(void) {
    PeImpModel m;
    char why[200] = "";
    made_up_model(&m);
    CHECK(!pe_imp_model_check(&m, why, sizeof why));
    CHECK(m.pos[1][0] == 10 && m.pos[1][1] == -80 && m.pos[2][2] == 30);
    /* store round trip */
    CHECK(!pe_imp_mkdirs("pe-import-test/model"));
    CHECK(!pe_imp_model_save(&m, "pe-import-test/model", why, sizeof why));
    PeImpModel back;
    CHECK(!pe_imp_model_load("pe-import-test/model", &back, why, sizeof why));
    CHECK(back.bones == m.bones && back.parts == m.parts && back.w == m.w &&
          back.parent[0] == -1 && back.parent[1] == 0 && back.parent[2] == 0 &&
          !memcmp(back.pos, m.pos, m.bones * sizeof *m.pos) &&
          back.part[0].tris == 1 && back.part[1].quads == 1 &&
          !memcmp(back.part[1].quad, m.part[1].quad, sizeof *m.part[1].quad) &&
          back.part[1].quad[0].v[0][0] == 3 * 7 + 1 && back.part[0].tri[0].clut == 0x7F00 &&
          back.part[0].tri[0].page == 0x001F && back.part[0].tri[0].n[1][1] == 4096 &&
          back.image[7] == 77 && back.pal_rows == 1 && back.pal[0][2] == 6 &&
          !memcmp(back.image, m.image, (size_t)m.w * m.h) && !memcmp(back.pal, m.pal, sizeof *m.pal));
    pe_imp_model_free(&back);
    pe_imp_model_free(&m);
    /* the made-up reader refuses anything but its own file */
    for (uint32_t cut = 0; cut < sizeof k_model_file; cut++)
        CHECK(read_model(k_model_file, cut, "GAME/MDL/ONE.MDL", NULL, why, sizeof why) == -1);
}

/* ---- made-up disc images: ISO 9660 with GAME/MDL/ONE.MDL ---- */
static void dirrec(W *w, const char *name, uint32_t lba, uint32_t size, int dir) {
    size_t nl = name[0] ? strlen(name) : 1, len = 33 + nl + (nl % 2 == 0);   /* "\0" is the folder itself */
    p8(w, (unsigned)len), p8(w, 0);
    p32(w, lba), p8(w, lba >> 24), p8(w, lba >> 16), p8(w, lba >> 8), p8(w, lba);
    p32(w, size), p8(w, size >> 24), p8(w, size >> 16), p8(w, size >> 8), p8(w, size);
    for (int i = 0; i < 7; i++) p8(w, 0);
    p8(w, dir ? 2 : 0), p8(w, 0), p8(w, 0), p16(w, 1), p8(w, 0), p8(w, 1);
    p8(w, (unsigned)nl);
    put(w, name, nl);
    if (nl % 2 == 0) p8(w, 0);
}

static void sector_pad(W *w) { while (w->n % 2048) p8(w, 0); }

static uint8_t *make_iso(const uint8_t *file, uint32_t fsize, size_t *out) {
    W w = {0};
    for (int i = 0; i < 16 * 2048; i++) p8(&w, 0);
    p8(&w, 1), put(&w, "CD001", 5), p8(&w, 1);                 /* PVD, root record at 156 */
    while (w.n < 16 * 2048 + 156) p8(&w, 0);
    dirrec(&w, "\0", 18, 2048, 1);
    sector_pad(&w);
    p8(&w, 255), put(&w, "CD001", 5), p8(&w, 1);               /* terminator */
    sector_pad(&w);
    /* sector 18: root -> GAME (19); 19: GAME -> MDL (20); 20: MDL -> ONE.MDL;1 (21) */
    dirrec(&w, "\0", 18, 2048, 1), dirrec(&w, "\1", 18, 2048, 1), dirrec(&w, "GAME", 19, 2048, 1), sector_pad(&w);
    dirrec(&w, "\0", 19, 2048, 1), dirrec(&w, "\1", 18, 2048, 1), dirrec(&w, "MDL", 20, 2048, 1), sector_pad(&w);
    dirrec(&w, "\0", 20, 2048, 1), dirrec(&w, "\1", 19, 2048, 1), dirrec(&w, "ONE.MDL;1", 21, fsize, 0);
    dirrec(&w, "README.TXT;1", 21, 4, 0), sector_pad(&w);
    put(&w, file, fsize), sector_pad(&w);
    *out = w.n;
    return w.b;
}

static void write_file(const char *path, const void *data, size_t n) {
    FILE *f = fopen(path, "wb");
    assert(f);
    fwrite(data, 1, n, f);
    fclose(f);
}

/* Several readers of the same file (a room file's logic, objects, pictures...): each one's items stay in the
 * catalog however often the disc is scanned, and when only one of the readers is a newer version. */
static int read_one(PeImpSink *sink, const char *id) {
    PeImpSound *clip = calloc(1, sizeof *clip + sizeof(int16_t));
    if (!clip) return -1;
    clip->rate = 22050, clip->frames = 1;
    return pe_imp_emit(sink, PE_IMP_SOUND, id, id, clip);
}
static int read_first(const uint8_t *d, uint32_t size, const char *path, PeImpSink *sink, char *why, size_t n) {
    (void)d, (void)size, (void)path, (void)why, (void)n;
    return read_one(sink, "sound/first");
}
static int read_second(const uint8_t *d, uint32_t size, const char *path, PeImpSink *sink, char *why, size_t n) {
    (void)d, (void)size, (void)path, (void)why, (void)n;
    return read_one(sink, "sound/second");
}
static int read_third(const uint8_t *d, uint32_t size, const char *path, PeImpSink *sink, char *why, size_t n) {
    (void)d, (void)size, (void)path, (void)why, (void)n;
    return read_one(sink, "sound/third");
}

static void test_shared_file(void) {
    static PeImpReader rd[3] = {{.read = read_first, .format = "first"}, {.read = read_second, .format = "second"},
                                {.read = read_third, .format = "third"}};
    const char *image = "pe-import-test/discs/shared.iso", *store = "pe-import-test/shared-store";
    size_t size;
    uint8_t *iso = make_iso((const uint8_t *)"shared file", 11, &size);
    CHECK(!pe_imp_mkdirs("pe-import-test/discs"));
    write_file(image, iso, size);
    free(iso);
    remove("pe-import-test/shared-store/test/catalog.json");
    remove("pe-import-test/shared-store/test/sources.json");
    for (int i = 0; i < 3; i++) {
        rd[i].api = (PeImpApi){PE_IMP_API_VERSION, sizeof(PeImpReader)};
        rd[i].game = "test", rd[i].platform = "ps1", rd[i].version = 1, rd[i].produces = PE_IMP_SOUND;
        rd[i].match = "GAME/MDL/*.MDL", rd[i].tags = "sound";
    }
    for (int scan = 0; scan < 5; scan++) {
        if (scan == 3) rd[1].version = 2;
        pe_imp_registry_reset();
        for (int i = 0; i < 3; i++) CHECK(!pe_imp_add_reader(&rd[i]));
        PeImpScan sc;
        CHECK(!pe_imp_scan(store, image, "test", &sc) && !sc.refused);
        CHECK(sc.skipped == (scan == 0 ? 0 : scan == 3 ? 2 : 3));
        PeImpAsset *a;
        const int n = pe_imp_catalog_assets(store, "test", &a);
        CHECK(n == 3 && !strcmp(a[0].id, "test:sound/first") && !strcmp(a[1].id, "test:sound/second") && !strcmp(a[2].id, "test:sound/third"));
        free(a);
    }
}

/* Records (pe_imp.h): indexed on the scan, decoded again from the disc by ID, handed back byte for byte.
 * Their layout is the writer's: a lookup that names another schema is refused. */
static int read_record(const uint8_t *d, uint32_t size, const char *path, PeImpSink *sink, char *why, size_t n) {
    (void)path, (void)why, (void)n;
    PeImpRecord *r = pe_imp_record_new("test.room", 2, d, size);
    return r ? pe_imp_emit(sink, PE_IMP_RECORD, "room/r100", "Room 100", r) : -1;
}
static void test_records(void) {
    static PeImpReader rd = {.read = read_record, .format = "rooms"};
    const char *image = "pe-import-test/discs/records.iso", *store = "pe-import-test/record-store";
    static const uint8_t bytes[] = "a room as its game keeps it";
    char why[200] = "";
    size_t size;
    CHECK(pe_imp_record_schema_ok("re2.room-3_x") && !pe_imp_record_schema_ok("Re2") && !pe_imp_record_schema_ok("2re") &&
          !pe_imp_record_schema_ok("") && !pe_imp_record_schema_ok("a/b") && !pe_imp_record_schema_ok("abcdefghijklmnopqrstuvwxyz012345"));
    CHECK(!pe_imp_record_new("test.room", 1, bytes, PE_IMP_RECORD_MAX + 1) && !pe_imp_record_new("Test", 1, bytes, 1));
    uint8_t *iso = make_iso(bytes, sizeof bytes, &size);
    CHECK(!pe_imp_mkdirs("pe-import-test/discs"));
    write_file(image, iso, size);
    free(iso);
    remove("pe-import-test/record-store/test/catalog.json");
    remove("pe-import-test/record-store/test/sources.json");
    remove("pe-import-test/record-store/test/discs.json");
    rd.api = (PeImpApi){PE_IMP_API_VERSION, sizeof(PeImpReader)};
    rd.game = "test", rd.platform = "ps1", rd.version = 1, rd.produces = PE_IMP_RECORD, rd.match = "GAME/MDL/*.MDL", rd.tags = "room";
    pe_imp_registry_reset();
    CHECK(!pe_imp_add_reader(&rd));
    PeImpScan sc;
    CHECK(!pe_imp_scan(store, image, "test", &sc) && !sc.refused && sc.items == 1);
    PeImpAsset *a = NULL;
    CHECK(pe_imp_catalog_assets(store, "test", &a) == 1 && !strcmp(a[0].id, "test:room/r100") && !strcmp(a[0].type, "Record"));
    free(a);
    PeImpRecord *r = NULL;
    CHECK(!pe_imp_catalog_record(store, "test:room/r100", "test.room", &r, why, sizeof why) && r);
    CHECK(r && !strcmp(r->schema, "test.room") && r->version == 2 && r->size == sizeof bytes && !memcmp(r->bytes, bytes, sizeof bytes));
    free(r);
    CHECK(pe_imp_catalog_record(store, "test:room/r100", "test.door", &r, why, sizeof why) && !r && strstr(why, "test.room"));
    CHECK(!pe_imp_catalog_record(store, "test:room/r100", NULL, &r, why, sizeof why) && r);
    free(r);
    pe_imp_catalog_release();
}

static void test_sound(void) {
    W iso = {0};
    uint8_t header[3232] = {0}, vb[16] = {0};
    memcpy(header + 128, "pBAV", 4);
    header[128 + 18] = header[128 + 20] = header[128 + 22] = 1;
    header[2722] = 2;
    vb[2] = 0xf1;
    size_t base_size;
    uint8_t *base = make_iso(vb, sizeof vb, &base_size);
    put(&iso, base, 18 * 2048);
    free(base);
    dirrec(&iso, "COMMON", 19, 2048, 1), sector_pad(&iso);
    dirrec(&iso, "SOUND", 20, 2048, 1), sector_pad(&iso);
    dirrec(&iso, "ARMS01.EDH;1", 21, sizeof header, 0);
    dirrec(&iso, "ARMS01.VB;1", 23, sizeof vb, 0);
    dirrec(&iso, "ARMS02.EDH;1", 21, sizeof header, 0);
    dirrec(&iso, "ARMS02.VB;1", 23, sizeof vb, 0), sector_pad(&iso);
    put(&iso, header, sizeof header), sector_pad(&iso);
    put(&iso, vb, sizeof vb), sector_pad(&iso);

    const char *image = "pe-import-test/discs/sound.iso";
    const char *store = "pe-import-test/sound-store";
    CHECK(!pe_imp_mkdirs("pe-import-test/discs"));
    write_file(image, iso.b, iso.n);
    pe_imp_registry_reset();
    CHECK(!pe_imp_add_reader(&k_sound_reader));
    PeImpScan scan;
    PeImpSound *clip;
    const char *id = "test:sound/arms01/wave01";
    CHECK(!pe_imp_scan(store, image, NULL, &scan) && !scan.refused);
    CHECK(!pe_imp_catalog_sound(store, id, &clip, NULL, 0));
    CHECK(clip && clip->rate == 44100 && clip->frames == 28 && clip->pcm[0] == 4096 && clip->pcm[1] == -4096);
    free(clip);
    CHECK(!pe_imp_scan(store, image, NULL, &scan) && scan.skipped == 2);
    /* Byte-identical banks with distinct names must keep both catalog IDs on a warm scan. */
    CHECK(!pe_imp_catalog_sound(store, "test:sound/arms02/wave01", &clip, NULL, 0));
    CHECK(clip && clip->pcm[0] == 4096);
    free(clip);

    /* Only the companion changed. The cached PCM must be replaced. */
    iso.b[23 * 2048 + 2] = 0xe2;
    write_file(image, iso.b, iso.n);
    CHECK(!pe_imp_scan(store, image, NULL, &scan) && !scan.refused);
    CHECK(!pe_imp_catalog_sound(store, id, &clip, NULL, 0));
    CHECK(clip && clip->pcm[0] == 8192 && clip->pcm[1] == -8192);
    free(clip);

    iso.b[23 * 2048] = 0xf0;
    write_file(image, iso.b, iso.n);
    CHECK(!pe_imp_scan(store, image, NULL, &scan) && scan.refused == 2);
    CHECK(pe_imp_catalog_sound(store, id, &clip, NULL, 0) == -1 && !clip);
    free(iso.b);
}

static void test_scan(void) {
    const uint8_t *file = k_model_file;
    const uint32_t psize = sizeof k_model_file;
    size_t isize;
    uint8_t *iso = make_iso(file, psize, &isize);
    CHECK(!pe_imp_mkdirs("pe-import-test/discs"));
    write_file("pe-import-test/discs/made-up.iso", iso, isize);
    /* the same as a raw mode 2 .bin behind a .cue */
    W raw = {0};
    for (size_t s = 0; s < isize / 2048; s++) {
        static const uint8_t sync[12] = {0, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0};
        put(&raw, sync, 12);
        p8(&raw, 0), p8(&raw, 0), p8(&raw, 0), p8(&raw, 2);
        for (int i = 0; i < 8; i++) p8(&raw, 0);
        put(&raw, iso + s * 2048, 2048);
        for (int i = 0; i < 280; i++) p8(&raw, 0);
    }
    write_file("pe-import-test/discs/Made Up (Track 1).bin", raw.b, raw.n);
    const char *cue = "FILE \"Made Up (Track 1).bin\" BINARY\n  TRACK 01 MODE2/2352\n    INDEX 01 00:00:00\n";
    write_file("pe-import-test/discs/Made Up.cue", cue, strlen(cue));

    char why[200];
    PeImpDisc *d = pe_imp_disc_open("pe-import-test/discs/Made Up.cue", why, sizeof why);
    CHECK(d != NULL);
    if (d) {
        CHECK(pe_imp_disc_files(d) == 2);
        int i = pe_imp_disc_find(d, "game/mdl/one.mdl");
        CHECK(i >= 0 && pe_imp_disc_size(d, i) == psize);
        uint8_t *got;
        uint32_t gsize;
        CHECK(i >= 0 && !pe_imp_disc_read(d, i, &got, &gsize, why, sizeof why) && gsize == psize && !memcmp(got, file, psize));
        if (i >= 0) free(got);
        pe_imp_disc_close(d);
    }

    /* start from an empty store: without source.json the file is read again */
    char sha[65], p[256];
    pe_imp_sha256_hex(file, psize, sha);
    snprintf(p, sizeof p, "pe-import-test/store/test/%s/source.json", sha), remove(p);
    snprintf(p, sizeof p, "pe-import-test/store/test/%s/items.json", sha), remove(p);
    remove("pe-import-test/store/test/catalog.json");

    pe_imp_registry_reset();
    CHECK(!pe_imp_add_reader(&k_model_reader));
    CHECK(pe_imp_add_reader(&k_model_reader) == -1);          /* duplicate */
    CHECK(!pe_imp_set_naming("test", k_naming));
    PeImpScan sc;
    CHECK(!pe_imp_scan("pe-import-test/store", "pe-import-test/discs/made-up.iso", NULL, &sc));
    CHECK(!strcmp(sc.game, "test") && sc.files_read == 1 && sc.items == 1 && sc.refused == 0);
    if (sc.refused) fprintf(stderr, "scan: %s\n", sc.last_error);
    CHECK(!pe_imp_scan("pe-import-test/store", "pe-import-test/discs/Made Up.cue", NULL, &sc));
    CHECK(sc.skipped == 1 && sc.items == 0);                  /* same file: already in the store */
    PeImpModel m;
    CHECK(!pe_imp_catalog_model("pe-import-test/store", "test:player/one", &m, why, sizeof why));
    CHECK(m.bones == 3 && m.parts == 2);
    pe_imp_model_free(&m);
    CHECK(pe_imp_catalog_model("pe-import-test/store", "test:player/nobody", &m, why, sizeof why) == -1);
    PjNode *cat = pj_load("pe-import-test/store/test/catalog.json", why, sizeof why);
    const PjNode *e = pj_get(cat, "test:player/one");
    /* both images hold the same bytes: one store entry, one source (the store is keyed by hash) */
    CHECK(e && !strcmp(pj_str(pj_get(e, "name"), ""), "One") && pj_at(pj_get(e, "sources"), 0) &&
          !pj_at(pj_get(e, "sources"), 1));
    pj_free(cat);

    /* a new naming table: the next scan of the image files the model under its new ID, and the old
     * one is gone from the catalog (no stale entry beside it) */
    uint32_t before = pe_imp_naming_hash();
    CHECK(!pe_imp_set_naming("test", k_naming_b));
    CHECK(pe_imp_naming_hash() != before);
#ifdef _WIN32
    {   /* something (a virus scanner) holding the new catalog.json.tmp as it's swapped in: the old
         * remove-then-rename deleted catalog.json, then couldn't rename, leaving no catalog (an asset
         * "is not in the catalog"). The swap waits, then keeps the old catalog (the scan says it
         * couldn't save); the catalog must still be there */
        FILE *t = fopen("pe-import-test/store/test/catalog.json.tmp", "wb");
        if (t) fclose(t);
        HANDLE h = CreateFileA("pe-import-test/store/test/catalog.json.tmp", GENERIC_READ,
                               FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
        CHECK(h != INVALID_HANDLE_VALUE);
        (void)pe_imp_scan("pe-import-test/store", "pe-import-test/discs/Made Up.cue", NULL, &sc);
        if (h != INVALID_HANDLE_VALUE) CloseHandle(h);
        cat = pj_load("pe-import-test/store/test/catalog.json", why, sizeof why);
        CHECK(cat != NULL);
        pj_free(cat);
        CHECK(!pe_imp_set_naming("test", k_naming));          /* and again with nothing holding it */
        CHECK(!pe_imp_set_naming("test", k_naming_b));
    }
#endif
    CHECK(!pe_imp_scan("pe-import-test/store", "pe-import-test/discs/Made Up.cue", NULL, &sc));
    cat = pj_load("pe-import-test/store/test/catalog.json", why, sizeof why);
    CHECK(cat && !pj_get(cat, "test:player/one") && pj_get(cat, "test:player/one_b") &&
          !strcmp(pj_str(pj_get(pj_get(cat, "test:player/one_b"), "name"), ""), "One B"));
    pj_free(cat);
    CHECK(!pe_imp_set_naming("test", k_naming) && pe_imp_naming_hash() == before);

    /* disc IDs: a game that names one claims only a disc holding it (another game's disc can share
     * its file layout); the ID is part of the hash that makes old scans run again */
    CHECK(pe_imp_add_disc_id("test", "TEST_000.01") == -1);              /* the game isn't added yet */
    CHECK(!pe_imp_add_game("test", "Made-up Game", "Made-up") && !pe_imp_add_disc_id("test", "TEST_000.01"));
    CHECK(pe_imp_naming_hash() != before);
    CHECK(pe_imp_scan("pe-import-test/store", "pe-import-test/discs/Made Up.cue", NULL, &sc) == -1);
    CHECK(strstr(sc.last_error, "no reader recognises") != NULL);
    CHECK(!pe_imp_add_disc_id("test", "GAME/*/ONE.MDL") && pe_imp_disc_id_count("test") == 2);
    CHECK(!pe_imp_scan("pe-import-test/store", "pe-import-test/discs/Made Up.cue", NULL, &sc) && !strcmp(sc.game, "test"));

    /* a broken image: folder records pointing past the end are refused, not followed */
    iso[18 * 2048 + 2 * 34 + 2] = 0xff;                        /* GAME's LBA -> far away */
    write_file("pe-import-test/discs/broken.iso", iso, isize);
    d = pe_imp_disc_open("pe-import-test/discs/broken.iso", why, sizeof why);
    CHECK(d == NULL);
    pe_imp_disc_close(d);
    free(raw.b), free(iso);
}

/* to_yxz then rot_yxz gives the rotation back (to the 4096-step grid), gimbal lock included:
 * every pitch, the two quarter turns with every yaw and roll, and seeded random angles. */
static double rot_error(const int a[3]) {
    PeM3 m, back;
    int got[3];
    pe_imp_rot_yxz(a, m);
    pe_imp_to_yxz(m, got);
    pe_imp_rot_yxz(got, back);
    double e = 0;
    for (int i = 0; i < 3; i++) for (int j = 0; j < 3; j++) { double d = m[i][j] - back[i][j]; if (d < 0) d = -d; if (d > e) e = d; }
    return e;
}

static void test_to_yxz(void) {
    double worst = 0, e;
    for (int x = 0; x < 4096; x += 16) { int a[3] = {x, 512, 3000}; if ((e = rot_error(a)) > worst) worst = e; }
    for (int y = 0; y < 4096; y += 64)
        for (int z = 0; z < 4096; z += 64) {
            int a[3] = {1024, y, z}, b[3] = {3072, y, z};
            if ((e = rot_error(a)) > worst) worst = e;
            if ((e = rot_error(b)) > worst) worst = e;
        }
    uint32_t seed = 99;
    for (int i = 0; i < 20000; i++) {
        int a[3];
        for (int c = 0; c < 3; c++) seed = seed * 1103515245u + 12345u, a[c] = (int)((seed >> 8) & 4095);
        if ((e = rot_error(a)) > worst) worst = e;
    }
    printf("to_yxz round trip: largest matrix error %.5f\n", worst);
    CHECK(worst < 0.005);                              /* one grid step is 0.0015 rad */
}

/* Scan workers each open the disc's cue, all at once: every one must get the same files. */
enum { OPEN_JOBS = 4000 };
typedef struct { const char *cue; int files; uint8_t ok[OPEN_JOBS]; } OpenTest;
static void open_job(int worker, int job, void *wctx, void *shared) {
    (void)worker, (void)wctx;
    OpenTest *t = shared;
    PeImpDisc *d = pe_imp_disc_open(t->cue, NULL, 0);
    if (!d) return;
    t->ok[job] = pe_imp_disc_files(d) == t->files;
    pe_imp_disc_close(d);
}
static void test_open_together(void) {                       /* after test_scan, which writes the disc */
    static OpenTest t;
    t.cue = "pe-import-test/discs/Made Up.cue";
    PeImpDisc *d = pe_imp_disc_open(t.cue, NULL, 0);
    CHECK(d);
    if (!d) return;
    t.files = pe_imp_disc_files(d);
    pe_imp_disc_close(d);
    pe_imp_parallel_for(OPEN_JOBS, 8, NULL, open_job, NULL, &t);
    int bad = 0;
    for (int i = 0; i < OPEN_JOBS; i++) bad += !t.ok[i];
    if (bad) fprintf(stderr, "%d of %d opens at once failed\n", bad, OPEN_JOBS);
    CHECK(!bad);
}

static void test_disc_backed(void) {
    const uint8_t *file = k_model_file;
    const uint32_t psize = sizeof k_model_file;
    size_t isize;
    uint8_t *iso = make_iso(file, psize, &isize);
    const char *disc_path = "pe-import-test/discs/on-demand.iso";
    const char *store = "pe-import-test/disc-backed-store";
    char sha[65], path[256], why[200] = "";
    FILE *f;

    pe_imp_sha256_hex(file, psize, sha);
    CHECK(!pe_imp_mkdirs("pe-import-test/discs"));
    write_file(disc_path, iso, isize);
    remove("pe-import-test/disc-backed-store/test/catalog.json");
    remove("pe-import-test/disc-backed-store/test/discs.json");
    remove("pe-import-test/disc-backed-store/test/sources.json");
    snprintf(path, sizeof path, "%s/test/%s/0/model.bin", store, sha);
    remove(path);

    pe_imp_catalog_release();
    CHECK(pe_imp_disc_pool_count() == 0);
    pe_imp_registry_reset();
    CHECK(!pe_imp_add_reader(&k_model_reader));
    CHECK(!pe_imp_set_naming("test", k_naming));

    PeImpScan sc;
    CHECK(!pe_imp_scan(store, disc_path, NULL, &sc) && sc.items == 1 && !sc.refused);

    /* Zero bulk extraction: model.bin must NOT exist on disk; discs.json + sources.json MUST exist. */
    f = fopen(path, "rb");
    CHECK(f == NULL);
    if (f) fclose(f);
    f = fopen("pe-import-test/disc-backed-store/test/discs.json", "rb");
    CHECK(f != NULL);
    if (f) fclose(f);
    f = fopen("pe-import-test/disc-backed-store/test/sources.json", "rb");
    CHECK(f != NULL);
    if (f) fclose(f);

    /* On-demand load decodes directly from the pooled disc handle and reuses it across calls. */
    PeImpModel m;
    CHECK(!pe_imp_catalog_model(store, "test:player/one", &m, why, sizeof why));
    CHECK(m.bones == 3 && m.parts == 2 && pe_imp_disc_pool_count() == 1);
    pe_imp_model_free(&m);
    CHECK(!pe_imp_catalog_model(store, "test:player/one", &m, why, sizeof why));
    CHECK(m.bones == 3 && m.parts == 2 && pe_imp_disc_pool_count() == 1);
    pe_imp_model_free(&m);

    /* Releasing the catalog cache also closes all pooled disc handles. */
    pe_imp_catalog_release();
    CHECK(pe_imp_disc_pool_count() == 0);

    /* Legacy extracted-store fallback: if discs.json is gone but <sha>/0/model.bin exists, load succeeds. */
    made_up_model(&m);
    snprintf(path, sizeof path, "%s/test/%s/0", store, sha);
    CHECK(!pe_imp_mkdirs(path));
    CHECK(!pe_imp_model_save(&m, path, why, sizeof why));
    pe_imp_model_free(&m);
    remove("pe-import-test/disc-backed-store/test/discs.json");
    CHECK(!pe_imp_catalog_model(store, "test:player/one", &m, why, sizeof why));
    CHECK(m.bones == 3 && m.parts == 2 && pe_imp_disc_pool_count() == 0);
    pe_imp_model_free(&m);
    pe_imp_catalog_release();

    free(iso);
}

int main(void) {
    test_basics();
    test_model();
    test_scan();
    test_open_together();
    test_disc_backed();
    test_sound();
    test_shared_file();
    test_records();
    test_to_yxz();
    if (!s_fail) printf("importer core passed\n");
    return s_fail;
}
