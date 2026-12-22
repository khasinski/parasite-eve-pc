/* HD pack front door (mods/host/pe_hd_pack.c): manifests, layouts, lookup order, fallback, path
 * safety, packs made for other programs. Runs on an in-memory folder tree, no SDL. */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pe_hd_pack.h"

typedef struct File { const char *path, *text; } File;
static File s_files[128];
static int s_file_count;
static int s_reads;

static void put(const char *path, const char *text) { s_files[s_file_count++] = (File){path, text}; }

static int fake_list(void *user, const char *dir, void (*each)(void *, const char *, int), void *ctx) {
    (void)user;
    size_t dl = strlen(dir);
    char seen[128][128];
    int seen_n = 0, any = 0;
    for (int i = 0; i < s_file_count; i++) {
        const char *p = s_files[i].path;
        if (strncmp(p, dir, dl) || p[dl] != '/') continue;
        any = 1;
        const char *rest = p + dl + 1;
        const char *slash = strchr(rest, '/');
        char name[128];
        size_t n = slash ? (size_t)(slash - rest) : strlen(rest);
        memcpy(name, rest, n);
        name[n] = 0;
        int dup = 0;
        for (int k = 0; k < seen_n; k++) dup |= !strcmp(seen[k], name);
        if (dup) continue;
        strcpy(seen[seen_n++], name);
        each(ctx, name, slash != NULL);
    }
    return any ? 0 : -1;
}

static char *fake_read(void *user, const char *path, size_t max, size_t *len) {
    (void)user;
    for (int i = 0; i < s_file_count; i++)
        if (!strcmp(s_files[i].path, path)) {
            size_t n = strlen(s_files[i].text);
            if (n > max) return NULL;
            s_reads++;
            char *c = malloc(n + 1);
            memcpy(c, s_files[i].text, n + 1);
            *len = n;
            return c;
        }
    return NULL;
}

static const PeHdFs fs = {NULL, fake_list, fake_read};

static const char *found(const char *game, PeHdKind kind, const char *key) {
    static PeHdHit hit;
    return pe_hd_find(game, kind, key, &hit) ? hit.path : NULL;
}

static int custom_index(const PeHdPackInfo *pack, const PeHdFs *f, PeHdAdd add, void *ctx, char *why, size_t n) {
    (void)pack, (void)f, (void)why, (void)n;
    return add(ctx, PE_HD_ICON, "item/handgun", "icons/hg.png");
}

int main(void) {
    /* keys */
    assert(pe_hd_key_ok("room/room1000/camera-03"));
    assert(pe_hd_key_ok("font/main.big"));
    assert(!pe_hd_key_ok("Room/x"));         /* lowercase only */
    assert(!pe_hd_key_ok("../x"));
    assert(!pe_hd_key_ok("a/../b"));
    assert(!pe_hd_key_ok("/a"));
    assert(!pe_hd_key_ok("a//b"));
    assert(!pe_hd_key_ok("a/"));
    assert(!pe_hd_key_ok("a\\b"));
    assert(!pe_hd_key_ok(""));
    char key[64];
    assert(pe_hd_key_room_camera(key, sizeof key, "ROOM1000", 3) == 0 && !strcmp(key, "room/room1000/camera-03"));
    assert(pe_hd_key_room_camera(key, sizeof key, "../", 3) == -1);
    assert(pe_hd_key_room_camera(key, 8, "room1000", 3) == -1);
    char dump[256];
    assert(pe_hd_dump_path(dump, sizeof dump, "/d/", "re2", PE_HD_BACKGROUND, "room/r100/camera-00", "png") == 0);
    assert(!strcmp(dump, "/d/re2/background/room/r100/camera-00.png"));
    assert(pe_hd_dump_path(dump, sizeof dump, "/d", "../x", PE_HD_BACKGROUND, "a", "png") == -1);
    assert(pe_hd_dump_path(dump, sizeof dump, "/d", "re2", PE_HD_BACKGROUND, "a", "exe") == -1);
    assert(pe_hd_kind_from_name("model_texture") == PE_HD_MODEL_TEXTURE && pe_hd_kind_from_name("x") == -1);
    assert(!strcmp(pe_hd_kind_extensions(PE_HD_MOVIE)[0], "mp4"));

    /* A folder of packs: two for re2 by different authors, one for pe1, one broken, one emulator dump. */
    put("/packs/a-low/hd-pack.json",
        "{\"format\":1,\"id\":\"low\",\"name\":\"Low\",\"author\":\"A\",\"games\":[\"re2\"],\"priority\":0}");
    put("/packs/a-low/background/room/r100/camera-00.png", "x");
    put("/packs/a-low/background/room/r100/camera-00.bmp", "x");   /* png beats bmp */
    put("/packs/a-low/background/room/r100/camera-01.png", "x");
    put("/packs/a-low/background/room/r100/camera-01.ref.png", "x"); /* a reference, not a replacement */
    put("/packs/a-low/background/Room/R100/Camera-02.PNG", "x");     /* keys are lowercased */
    put("/packs/a-low/icon/item/knife.txt", "x");                    /* not a picture */
    put("/packs/b-high/hd-pack.json",
        "{\"format\":1,\"id\":\"high\",\"games\":\"RE2\",\"priority\":10}");
    put("/packs/b-high/background/room/r100/camera-00.webp", "x");
    put("/packs/b-high/movie/intro.mp4", "x");
    put("/packs/c-pe1/hd-pack.json", "{\"format\":1,\"id\":\"pe1hd\",\"games\":[\"pe1\"]}");
    put("/packs/c-pe1/background/room/r100/camera-00.png", "x");
    put("/packs/d-broken/hd-pack.json", "{\"format\":2,\"games\":[\"re2\"]}");
    put("/packs/d-broken/background/a.png", "x");
    put("/packs/e-duck/replacements/vram-write-0123456789abcdef0123456789abcdef.png", "x");
    put("/packs/e-duck/config.yaml", "x");
    /* A map pack that uses another program's folder in place: base is absolute. */
    put("/mine/overlay/hd-pack.json",
        "{\"format\":1,\"id\":\"overlay\",\"games\":[\"re2\"],\"layout\":\"map\",\"base\":\"/elsewhere/ReEnhance\","
        "\"priority\":5}");
    put("/mine/overlay/map.tsv",
        "# kind\tkey\tpath\n"
        "background\troom/r100/camera-01\tdata/pl0/bg/r100_01.png\r\n"
        "background\troom/r100/camera-01\tdata/second.png\n"   /* a later line for the same key loses */
        "background\troom/r101/camera-00\t../../etc/passwd\n"  /* path escapes base: skipped */
        "background\troom/r101/camera-01\t/etc/passwd\n"       /* absolute: skipped */
        "sound\troom/r101/camera-02\tx.png\n"                  /* unknown kind: skipped */
        "picture\tFILE/x\tx.png\n"                             /* bad key: skipped */
        "picture\tfile/memo\tdocs/memo.png\n");
    put("/mine/custom/hd-pack.json", "{\"format\":1,\"id\":\"custom\",\"games\":[\"re2\"],\"layout\":\"icons-v1\"}");

    const char *roots[] = {"/packs", "/mine/overlay", "/mine/custom", "/missing"};
    int serving = pe_hd_open(&fs, roots, 4);
    /* custom layout isn't registered yet: listed with a problem */
    assert(serving == 4);
    assert(pe_hd_pack_count() == 6);
    /* best first: high (10), overlay (5), then priority 0 in discovery order */
    assert(!strcmp(pe_hd_pack_at(0)->id, "high"));
    assert(!strcmp(pe_hd_pack_at(1)->id, "overlay"));
    assert(!strcmp(pe_hd_pack_at(2)->id, "low"));
    assert(!strcmp(pe_hd_pack_at(3)->id, "pe1hd"));
    assert(!strcmp(pe_hd_pack_at(4)->id, "d-broken") && strstr(pe_hd_pack_at(4)->problem, "format"));
    assert(!strcmp(pe_hd_pack_at(5)->id, "custom") && strstr(pe_hd_pack_at(5)->problem, "unknown layout"));
    assert(!strcmp(pe_hd_pack_at(2)->games[0], "re2") && !strcmp(pe_hd_pack_at(0)->games[0], "re2"));
    assert(pe_hd_pack_at(2)->entries == 3);
    assert(pe_hd_pack_at(1)->entries == 2);
    assert(pe_hd_problem_count() == 1 && strstr(pe_hd_problem_at(0), "/packs/e-duck") &&
           strstr(pe_hd_problem_at(0), "hd_pack_map"));

    /* first match by priority; per asset */
    assert(!strcmp(found("re2", PE_HD_BACKGROUND, "room/r100/camera-00"),
                   "/packs/b-high/background/room/r100/camera-00.webp"));
    assert(!strcmp(found("re2", PE_HD_BACKGROUND, "room/r100/camera-01"),
                   "/elsewhere/ReEnhance/data/pl0/bg/r100_01.png"));
    assert(!strcmp(found("re2", PE_HD_BACKGROUND, "room/r100/camera-02"),
                   "/packs/a-low/background/Room/R100/Camera-02.PNG"));
    assert(!strcmp(found("RE2", PE_HD_PICTURE, "file/memo"), "/elsewhere/ReEnhance/docs/memo.png"));
    assert(!strcmp(found("re2", PE_HD_MOVIE, "intro"), "/packs/b-high/movie/intro.mp4"));
    /* misses keep the original */
    assert(!found("re2", PE_HD_BACKGROUND, "room/r101/camera-00"));
    assert(!found("re2", PE_HD_BACKGROUND, "room/r101/camera-01"));
    assert(!found("re2", PE_HD_BACKGROUND, "room/r100/camera-01.ref"));
    assert(!found("re2", PE_HD_ICON, "item/knife"));
    assert(!found("re2", PE_HD_TEXTURE, "room/r100/camera-00"));   /* kinds are separate */
    assert(!found("re2", PE_HD_BACKGROUND, "../x"));
    /* games are separate */
    assert(!strcmp(found("pe1", PE_HD_BACKGROUND, "room/r100/camera-00"),
                   "/packs/c-pe1/background/room/r100/camera-00.png"));
    assert(!found("re3", PE_HD_BACKGROUND, "room/r100/camera-00"));
    assert(pe_hd_serves("re2") && pe_hd_serves("pe1") && !pe_hd_serves("re3"));

    /* switching a pack off falls through to the next */
    assert(pe_hd_set_pack_enabled("high", 0) == 0);
    assert(!strcmp(found("re2", PE_HD_BACKGROUND, "room/r100/camera-00"),
                   "/packs/a-low/background/room/r100/camera-00.png"));
    assert(!found("re2", PE_HD_MOVIE, "intro"));
    assert(pe_hd_set_pack_enabled("nope", 0) == -1);
    assert(pe_hd_set_pack_enabled("high", 1) == 0);

    /* lookups read no files */
    int reads = s_reads;
    for (int i = 0; i < 1000; i++) (void)found("re2", PE_HD_BACKGROUND, "room/r100/camera-00");
    assert(s_reads == reads);

    /* a layout added from outside */
    PeHdLayout lay = {"icons-v1", custom_index};
    assert(pe_hd_layout_register(&lay) == 0);
    assert(pe_hd_layout_register(&lay) == -1);
    PeHdLayout bad = {"folders", custom_index};
    assert(pe_hd_layout_register(&bad) == -1);
    serving = pe_hd_open(&fs, roots, 4);
    assert(serving == 5);
    assert(!strcmp(found("re2", PE_HD_ICON, "item/handgun"), "/mine/custom/icons/hg.png"));

    /* the same roots twice: the first copy wins on equal priority */
    const char *twice[] = {"/mine/overlay", "/mine/overlay"};
    assert(pe_hd_open(&fs, twice, 2) == 2);

    /* nothing open: everything is the original */
    pe_hd_close();
    assert(pe_hd_pack_count() == 0 && !found("re2", PE_HD_BACKGROUND, "room/r100/camera-00"));
    assert(pe_hd_open(&fs, NULL, 0) == 0);

    printf("pe_hd_pack: ok\n");
    return 0;
}
