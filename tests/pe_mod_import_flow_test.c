/* The automatic import end to end, without the page: the job the worker runs at start-up
 * (mods/pe_import/pe_import_job.c), then the Wardrobe adding the result while the game runs.
 *   start-up   pe_src_re1, pe_src_re2, pe_src_re3 and pe_src_dc1's own inits (games, readers,
 *              naming, rigs; Chris, Jill, Wesker, Forrest, Claire, Leon, Jill, Carlos and
 *              Regina automatic); the skins target as the Wardrobe registers it; packs/ empty
 *   run        the folder holds RE2 disc 2: it is read, Claire built into
 *              <prefs>/packs/re2-local/characters/claire.re2, Leon reported as needing disc 1
 *   folder     the folder of all the games: RE1, RE2 disc 1, RE3 and Dino Crisis read; Chris, Jill
 *              (RE1), Leon, Jill (RE3), Carlos and Regina built
 *   Wardrobe   pe_packs_add_new: Claire is a costume at once (key re2-local/claire.re2), no restart
 *   run again  nothing rebuilt (same source file, same builder), nothing new for the Wardrobe
 * Needs PE_TEST_DISC (Parasite Eve disc 1 .cue) and PE_TEST_RE2_DISC (RE2 disc 2 .cue); else 77.
 * The shape check (host pe_model_check_skin) needs the game: model.bin is byte for byte
 * tools/re2-skin's (mod-skin-build), which passes it in the game. */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <SDL3/SDL.h>

#include "pe_imp.h"
#include "pe_imp_internal.h"
#include "pe_imp_pe.h"
#include "pe_mod_host.h"
#include "pe_mod_menu.h"
#include "pe_model.h"
#include "pe_skin_build.h"
#include "pe_src_re1.h"
#include "pe_src_re2.h"
#include "pe_src_re3.h"
#include "pe_src_dc1.h"
#include "pe_wardrobe.h"
#include "pe_import.h"
#include "pe_enemy_build.h"

extern const PeMod pe_mod_pe_src_re1, pe_mod_pe_src_re2, pe_mod_pe_src_re3, pe_mod_pe_src_dc1;

#ifndef PE_SOURCE_DIR
#define PE_SOURCE_DIR "."
#endif

static char s_dir[600];
int pe_mod_path(char *out, size_t size, const char *file) { snprintf(out, size, "%s/%s", s_dir, file); return 0; }
void pe_mod_log(const char *m, const char *f, ...) { (void)m; (void)f; }
int pe_model_check_skin(const PeSkinFiles *f, char *why, size_t size) {
    (void)why, (void)size;
    for (int i = 0; i < 8; ++i) assert(f->day[i] && f->day_size[i]);
    assert(f->texture && f->model);
    return 1;
}
static const PeCostume *s_added[64];
static int s_nadded;
static int add(const PeCostume *c) { s_added[s_nadded] = c; return s_nadded++; }
const PeCostumesApi g_pe_costumes_api = {add, NULL, NULL};
int pe_menu_register_dynamic_choice(const char *s, const char *l, const char *d, int *i, unsigned m, PeMenuChoiceCount c, PeMenuChoiceName n) {
    (void)s, (void)l, (void)d, (void)i, (void)m, (void)c, (void)n;
    return 0;
}
int pe_menu_register_info(const char *s, const char *l, const char *d, PeMenuText t) { (void)s, (void)l, (void)d, (void)t; return 0; }

static int normal_table(int16_t out[240][4]) {
    FILE *f = fopen(PE_SOURCE_DIR "/src/main/render/object.c", "rb");
    if (!f) return -1;
    static char text[1 << 21];
    size_t n = fread(text, 1, sizeof text - 1, f);
    fclose(f);
    text[n] = 0;
    char *p = strstr(text, "g_RenderNormalTable[240] = {");
    if (!p) return -1;
    p = strchr(p, '{') + 1;
    for (int i = 0; i < 240; i++) {
        int x, y, z, w;
        if (!(p = strchr(p, '{')) || sscanf(p, "{%d,%d,%d,%d}", &x, &y, &z, &w) != 4) return -1;
        out[i][0] = (int16_t)x, out[i][1] = (int16_t)y, out[i][2] = (int16_t)z, out[i][3] = (int16_t)w;
        p++;
    }
    return 0;
}

/* The job's host for this test (import_host.h): Aya's data from the PE disc images, the game's 450
 * rooms (the game uses its open discs), and the normals read from the game's source. */
static char s_pe1[1200];
static int16_t s_normals[240][4];
static PeImpPe1Build s_targets;
static void test_init(void) {}
static const void *test_open(char *why, size_t n) {
    char pe2[1200];
    snprintf(pe2, sizeof pe2, "%s", s_pe1);
    char *d1 = strstr(pe2, "Disc 1");
    if (d1) d1[5] = '2';
    PeImpPe *pe = pe_imp_pe_open(s_pe1, d1 ? pe2 : NULL, why, n);
    if (!pe) return NULL;
    pe_imp_pe_set_rooms(pe, 450);
    s_targets.pe = pe, s_targets.normals = (const int16_t (*)[4])s_normals;
    return &s_targets;
}
static void test_close(const void *targets) {
    if (targets == &s_targets) pe_imp_pe_close(s_targets.pe), s_targets.pe = NULL;
}
static void test_bind_frame(const char *mod_id, int (*frame)(void *event, void *user)) { (void)mod_id, (void)frame; }
static const ImportHost k_test_host = {sizeof k_test_host, test_init, test_open, test_close, test_bind_frame};

/* what the page would show: every job and step report */
static int s_reading, s_building, s_rooms, s_steps;
static void on_job(void *u, const char *what, int done, int total) {
    (void)u;
    assert(done >= 1 && done <= total);
    if (!strncmp(what, "reading ", 8)) s_reading++;
    if (!strncmp(what, "building ", 9)) s_building++, printf("  progress: %s, %d of %d\n", what, done, total);
}
static void on_step(void *u, const char *what, int done, int total) {
    (void)u;
    assert(done >= 1 && done <= total);
    if (!strcmp(what, "room animations")) s_rooms++;
    else s_steps++;
}
static const PeImpProgress k_job = {on_job, NULL}, k_step = {on_step, NULL};

static void remove_tree(const char *path) {
    SDL_PathInfo info;
    if (!SDL_GetPathInfo(path, &info)) return;
    if (info.type == SDL_PATHTYPE_DIRECTORY) {
        int count = 0;
        char **list = SDL_GlobDirectory(path, NULL, 0, &count);
        for (int i = 0; list && i < count; ++i) {
            char child[900];
            snprintf(child, sizeof child, "%s/%s", path, list[i]);
            remove_tree(child);
        }
        SDL_free(list);
    }
    SDL_RemovePath(path);
}

static void test_enemy_preparation(PeImportJob *j) {
    char enemy_dir[900], profile[950], why[200] = "";
    snprintf(enemy_dir, sizeof enemy_dir, "%s/pe_enemies", s_dir);
    remove_tree(enemy_dir);
    pe_imp_registry_reset();
    assert(!pe_mod_pe_src_re2.init() && !pe_enemy_target_register());
    const PeImpTarget *target = pe_imp_target(0);
    assert(target->accepts("re2:enemy/em10-cdemd2"));
    j->nextra = 0;
    j->prepare_enemies = 1;
    pe_import_job_run(j);
    printf("enemy preparation: %d built, %d current, %d failed\n", j->enemies_built, j->enemies_current, j->enemies_failed);
    assert(j->enemies_built > 30 && !j->enemies_failed && !j->enemies_current && !j->enemies_partial);
    const int enemies = j->enemies_built;
    SDL_PathInfo info;
    snprintf(profile, sizeof profile, "%s/re2-em40/enemy.json", enemy_dir);
    assert(!SDL_GetPathInfo(profile, &info));

    snprintf(enemy_dir, sizeof enemy_dir, "%s/pe_enemies/re2-em10", s_dir);
    snprintf(profile, sizeof profile, "%s/profile.json", enemy_dir);
    FILE *f = fopen(profile, "wb");
    assert(f);
    fputs("{\"format\":1,\"name\":\"Edited\",\"moves\":\"enemy/em10/moves\",\"hp\":123,\"height\":500,\"anims\":{\"idle\":0}}", f);
    assert(!fclose(f));
    pe_import_job_run(j);
    assert(j->enemies_built == 1 && j->enemies_current == enemies - 1 && !j->enemies_failed);
    PeEnemyPack edited;
    assert(!pe_enemy_pack_load(&edited, enemy_dir, why, sizeof why));
    assert(edited.hp == 123 && !strcmp(edited.name, "Edited"));
    pe_enemy_pack_free(&edited);
    pe_import_job_run(j);
    assert(!j->enemies_built && j->enemies_current == enemies && !j->enemies_failed);
    assert(j->enemy_report_saved && j->enemies_complete > 0 && j->enemies_partial > 0);
    snprintf(profile, sizeof profile, "%s/enemy-report.tsv", j->store);
    FILE *report = fopen(profile, "rb");
    assert(report);
    int edited_reported = 0, complete_reported = 0, scene_reported = 0;
    while (fgets(why, sizeof why, report)) {
        edited_reported |= !strcmp(why, "re2:enemy/em10\tIncomplete\tMissing walk, hurt, death, attack\thurt, death\n");
        complete_reported |= !strcmp(why, "re2:enemy/em20\tComplete\tAll animation roles covered\tattack, hurt, death\n");
        scene_reported |= !strcmp(why, "re2:enemy/em2c\tScene only\tScripted scene actor\tNone\n");
    }
    fclose(report);
    assert(edited_reported && complete_reported && scene_reported && j->enemies_partial == 1);
}

static int file_has(const char *folder, const char *file, const char *text) {
    char path[1300], buf[2048];
    snprintf(path, sizeof path, "%s/%s", folder, file);
    FILE *f = fopen(path, "rb");
    if (!f) return 0;
    buf[fread(buf, 1, sizeof buf - 1, f)] = 0;
    fclose(f);
    return !text || strstr(buf, text) != NULL;
}

/* A costume built by hand, as `module` builds them, is built again when its builder changes, and
 * only then; one that was never built isn't made; a failed rebuild is tried again. */
static void test_hand_rebuild(PeImportJob *j, const char *module, const char *asset, const char *name) {
    const PeImpTarget *own = NULL;
    for (int t = 0; t < pe_imp_targets(); t++) if (!strcmp(pe_imp_target(t)->module, module)) own = pe_imp_target(t);
    PeImpAsset *a, found_asset;
    int found = 0;
    const int n = pe_imp_catalog_assets(j->store, "re2", &a);
    for (int i = 0; i < n; i++) if (!strcmp(a[i].id, asset)) found_asset = a[i], found = 1;
    free(a);
    assert(own && found);
    char folder[1100], why[200], now[64], old[64];
    assert(!pe_imp_pack_folder(j->packs, &found_asset, own->variant_tag, folder, sizeof folder));
    assert(!file_has(folder, "character.json", NULL));              /* the runs so far made none */
    snprintf(now, sizeof now, "\"pe_import 1, %s %u\"", module, own->version);
    snprintf(old, sizeof old, "pe_import 1, %s 1", module);
    assert(!pe_imp_target_place(own, j->packs, &found_asset, old, folder, sizeof folder, why, sizeof why));

    if (own->variant_tag) {
        SDL_setenv_unsafe("PE_COSTUME_WIDTH", "nonsense", 1);          /* the build refuses */
        pe_import_job_run(j);
        assert(j->failed == 1 && j->built == 0 && file_has(folder, "character.json", old));
        SDL_unsetenv_unsafe("PE_COSTUME_WIDTH");
    }

    pe_import_job_run(j);
    assert(!j->failed && j->built == 1 && strstr(j->built_names, name));
    assert(file_has(folder, "character.json", now) && file_has(folder, "model.bin", NULL));
    pe_import_job_run(j);
    assert(!j->failed && j->built == 0 && j->current == 1);
    printf("%s from an older builder: built again, once\n", name);
    remove_tree(folder);
}

int main(int argc, char **argv) {
    setvbuf(stdout, NULL, _IONBF, 0);
    const char *test_dir = getenv("PE_TEST_DIR") ? getenv("PE_TEST_DIR") : ".";
    /* Repeat the enemy regression using a populated test catalog without rescanning the discs. */
    if (argc == 3 && !strcmp(argv[1], "--enemy-store")) {
        PeImportJob j = {.host = &k_test_host};
        snprintf(s_dir, sizeof s_dir, "%s/pe-import-flow-enemies", test_dir);
        snprintf(j.discs, sizeof j.discs, "%s/no-discs", s_dir);
        snprintf(j.store, sizeof j.store, "%s", argv[2]);
        test_enemy_preparation(&j);
        return 0;
    }
    const char *pe1 = getenv("PE_TEST_DISC"), *re2 = getenv("PE_TEST_RE2_DISC");
    if (!pe1 || !*pe1 || !re2 || !*re2) { printf("PE_TEST_DISC and PE_TEST_RE2_DISC not set: skipped\n"); return 77; }
    char store[700], packs[700];
    snprintf(s_dir, sizeof s_dir, "%s/pe-import-flow", test_dir);
    snprintf(store, sizeof store, "%s/import/store", s_dir);
    snprintf(packs, sizeof packs, "%s/packs", s_dir);
    remove_tree(packs);
    remove_tree(store);                                  /* the first run expects an empty store */

    /* start-up: RE1, RE2, RE3 and Dino Crisis's own mods register themselves, the Wardrobe its skins target, packs/ is empty */
    pe_imp_registry_reset();
    assert(pe_mod_pe_src_re1.init() == 0 && pe_mod_pe_src_re2.init() == 0 && pe_mod_pe_src_re3.init() == 0 && pe_mod_pe_src_dc1.init() == 0);
    extern void pe1_skin_packer_register(void);
    pe1_skin_packer_register();
    assert(!pe_skin_target_register() && pe_imp_targets() == 2 && pe_imp_autos() == 10);   /* skins + skins_own; 9 costumes, and RE3 PC's Nemesis (an enemy) */
    pe_packs_scan();
    pe_packs_register();
    assert(s_nadded == 0);

    /* the automatic import, as the worker runs it: the folder holds RE2 disc 2 only */
    snprintf(s_pe1, sizeof s_pe1, "%s", pe1);
    PeImportJob j;
    memset(&j, 0, sizeof j);
    snprintf(j.discs, sizeof j.discs, "%s", re2);
    char *slash = strrchr(j.discs, '/'), *back = strrchr(j.discs, '\\');
    if (!slash || (back && back > slash)) slash = back;
    assert(slash);
    *slash = 0;                                                     /* the disc's folder */
    snprintf(j.store, sizeof j.store, "%s", store);
    snprintf(j.packs, sizeof j.packs, "%s", packs);
    assert(!normal_table(s_normals));
    j.host = &k_test_host;
    j.progress = &k_job, j.step = &k_step;
    pe_import_job_run(&j);
    printf("  progress: %d discs read reported, %d builds, %d build steps, %d room-scan reports\n", s_reading, s_building, s_steps, s_rooms);
    assert(s_reading >= 1 && s_building == 1 && s_steps == 3 && s_rooms >= 90);   /* 900 rooms, every 10th */
    printf("first run: %d disc(s) (%s), %d catalog items, built %d (%s), current %d, missing %d (%s)%s%s\n", j.discs_read, j.games,
           j.items, j.built, j.built_names, j.current, j.missing, j.missing_discs, j.failed ? ", problem: " : "", j.problem);
    assert(j.discs_read == 1 && !j.failed && j.built == 1 && j.current == 0 && j.missing == 8);
    assert(strstr(j.built_names, "Claire") && strstr(j.missing_discs, "disc 1"));

    /* the main thread then tells the Wardrobe: Claire is a costume at once, no restart */
    char added[200];
    assert(pe_packs_add_new(added, sizeof added) == 1 && !strcmp(added, "Claire (RE2)"));
    const PeCostume *c = NULL;
    for (int i = 0; i < s_nadded; i++) if (!strcmp(s_added[i]->key, "re2-local/claire.re2")) c = s_added[i];
    assert(c && !strcmp(c->name, "Claire (RE2)") && !strcmp(c->group, "Resident Evil") && c->bank == -1 &&
           !strcmp(c->bundle, "@re2-local/claire.re2"));
    unsigned char *data;
    unsigned size;
    assert(pe_pack_read("@re2-local/claire.re2", "model.bin", &data, &size, 4u << 20) && size > 1000);
    free(data);
    assert(pe_pack_has("@re2-local/claire.re2", "rooms.bin") && pe_pack_has("@re2-local/claire.re2", "meta.bin"));
    printf("the Wardrobe added %s, \"%s\" in %s, while running\n", c->key, c->name, c->group);

    /* the next start: nothing to read or build again, nothing new for the Wardrobe */
    pe_import_job_run(&j);
    printf("second run: %d discs read, %d unchanged, built %d, current %d, missing %d\n", j.discs_read, j.unchanged,
           j.built, j.current, j.missing);
    assert(j.discs_read == 0 && j.unchanged == 1 && j.built == 0 && j.current == 1 && j.missing == 8 && !j.failed);
    assert(pe_packs_add_new(added, sizeof added) == 0);

    test_hand_rebuild(&j, "skins_own", "re2:player/claire", "Claire (Resident Evil 2), own proportions");

    /* an added folder: the folder of games the disc came from (one game per subfolder, other
     * games' discs beside it). RE1, RE2 disc 1, RE3 and Dino Crisis are there, so Chris, Jill, Leon,
     * Jill, Carlos and Regina are built;
     * the rest are read or reported as not supported; nothing fails. */
    snprintf(j.extra[0], sizeof j.extra[0], "%s", j.discs);
    slash = strrchr(j.extra[0], '/'), back = strrchr(j.extra[0], '\\');
    if (!slash || (back && back > slash)) slash = back;
    assert(slash);
    *slash = 0;
    j.nextra = 1;
    pe_import_job_run(&j);
    printf("with %s: %d disc(s) (%s), %d not supported, built %d (%s), current %d, missing %d%s%s\n", j.extra[0],
           j.discs_read, j.games, j.unknown, j.built, j.built_names, j.current, j.missing, j.failed ? ", problem: " : "", j.problem);
    printf("  (%d unchanged)%s%s\n", j.unchanged, j.missing ? "; missing: " : "", j.missing ? j.missing_discs : "");
    fflush(stdout);
    assert(!j.failed && j.missing == 0 && j.current == 1 && j.built == 8 && strstr(j.built_names, "Leon") && strstr(j.built_names, "Regina") &&
           strstr(j.built_names, "Wesker") && strstr(j.built_names, "Forrest"));
    assert(strstr(j.built_names, "Jill") && strstr(j.built_names, "Carlos") && strstr(j.built_names, "Chris"));
    assert(j.discs_read >= 5 && j.unknown >= 4);   /* at least the five discs it was written against; a folder may hold more */
    assert(!strncmp(j.games, "Resident Evil, ", 15) || strstr(j.games, ", Resident Evil,") || strstr(j.games, "Resident Evil 3, Resident Evil"));     /* RE1, RE2 disc 1, the Dual Shock disc 1, RE3, DC1 */
    assert(strstr(j.games, "Dino Crisis"));
    assert(pe_packs_add_new(added, sizeof added) == 8 && strstr(added, "Forrest (RE1)") && strstr(added, "Regina (DC1)") && strstr(added, "Chris (RE1)") && strstr(added, "Jill (RE1)") &&
           strstr(added, "Leon (RE2)") && strstr(added, "Jill (RE3)") &&
           strstr(added, "Carlos (RE3)"));
    for (int i = 0; i < s_nadded; i++)
        if (!strcmp(s_added[i]->key, "re3-local/jill.re3"))
            assert(!strcmp(s_added[i]->group, "Resident Evil") && pe_pack_has("@re3-local/jill.re3", "rooms.bin"));
    printf("the Wardrobe added \"%s\" while running\n", added);

    /* and again: every image unchanged, none opened, nothing built */
    pe_import_job_run(&j);
    printf("last run: %d read, %d not supported, %d unchanged, built %d, current %d\n", j.discs_read, j.unknown,
           j.unchanged, j.built, j.current);
    assert(j.discs_read == 0 && j.unknown == 0 && j.unchanged >= 11 && j.built == 0 && j.current == 9 && !j.failed);

    /* Prepare RE2's catalogued enemies through the real target, then check the incremental run. */
    test_enemy_preparation(&j);
    printf("import flow passed\n");
    return 0;
}
