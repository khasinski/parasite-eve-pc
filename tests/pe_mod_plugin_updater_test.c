/* Local release fixtures. The updater never contacts GitHub or loads these dummy files. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <SDL3/SDL.h>
#include <miniz.h>

#include "pe_mod_core.h"
#include "pe_mod_menu.h"
#include "pe_plugin_updater.h"

static char root[1024];
int pe_mod_path(char *out, size_t size, const char *file) {
    return snprintf(out, size, "%s/%s", root, file) >= (int)size ? -1 : 0;
}
void pe_mod_log(const char *mod, const char *format, ...) { (void)mod; (void)format; }
void pe_toast(const char *text) { (void)text; }
void pe_menu_begin(const char *page) { (void)page; }
void pe_menu_save_settings(void) {}
void pe_mod_manage_refresh(void) {}
int pe_mod_core_all(int at_start) { return 0; }
int pe_mod_core_request_all(int on) { return 0; }
int pe_menu_confirm(const char *title, const char *help) { return 0; }
int pe_menu_page(const char *sub, const char *description, int order) { return 0; }
static PeMenuText source_text, installed_text;
int pe_menu_register_info(const char *sub, const char *label, const char *description, PeMenuText text) {
    if (!strcmp(label, "Source")) source_text = text;
    if (!strcmp(label, "Installed")) installed_text = text;
    return 0;
}
int pe_menu_register_action(const char *sub, const char *label, const char *description, PeMenuAction action) { return 0; }
int pe_menu_register_toggle_key(const char *sub, const char *key, const char *label, const char *description,
                                int *flag, PeMenuPerFrame tick) { return 0; }
int pe_menu_register_tick(PeMenuPerFrame tick) { return 0; }

#define EXTRA "extra.pemod"

static void check_file(const char *name, const char *expected) {
    char path[1200];
    assert(!pe_mod_path(path, sizeof path, name));
    char *data = SDL_LoadFile(path, NULL);
    assert(data && !strcmp(data, expected));
    SDL_free(data);
}

static int stage(const char *tag, const char *contents, int mismatch) {
    char zip[1200], hash[65], sums[200];
    assert(!pe_mod_path(zip, sizeof zip, "release.zip"));
    mz_zip_archive z = {0};
    assert(mz_zip_writer_init_file(&z, zip, 0));
    assert(mz_zip_writer_add_mem(&z, "Example/" EXTRA, contents, strlen(contents), 0));
    assert(mz_zip_writer_add_mem(&z, "Example/example.pemod", contents, strlen(contents), 0));
    assert(mz_zip_writer_add_mem(&z, "Example/install.sh", "unused", 6, 0));
    assert(mz_zip_writer_finalize_archive(&z));
    assert(mz_zip_writer_end(&z));
    assert(!pe_plugin_updater_sha256_file(zip, hash));
    if (mismatch) hash[0] = hash[0] == 'a' ? 'b' : 'a';
    snprintf(sums, sizeof sums, "%s *release.zip\r\n", hash);
    int result = pe_plugin_updater_stage(zip, sums, "release.zip", "author", "example", tag);
    assert(SDL_RemovePath(zip));
    return result;
}

/* A one-file package under any name, tag and repository. */
static int stage_file(const char *repo, const char *tag, const char *file, const char *contents) {
    char zip[1200], hash[65], sums[200];
    assert(!pe_mod_path(zip, sizeof zip, "release.zip"));
    mz_zip_archive z = {0};
    assert(mz_zip_writer_init_file(&z, zip, 0));
    assert(mz_zip_writer_add_mem(&z, file, contents, strlen(contents), 0));
    assert(mz_zip_writer_add_mem(&z, "kept.pemod", contents, strlen(contents), 0));
    assert(mz_zip_writer_finalize_archive(&z));
    assert(mz_zip_writer_end(&z));
    assert(!pe_plugin_updater_sha256_file(zip, hash));
    snprintf(sums, sizeof sums, "%s *release.zip\n", hash);
    int result = pe_plugin_updater_stage(zip, sums, "release.zip", "author", repo, tag);
    assert(SDL_RemovePath(zip));
    return result;
}

static int exists(const char *name) {
    char path[1200];
    SDL_PathInfo info;
    assert(!pe_mod_path(path, sizeof path, name));
    return SDL_GetPathInfo(path, &info);
}

static void save(const char *name, const char *contents) {
    char path[1200];
    assert(!pe_mod_path(path, sizeof path, name));
    assert(SDL_SaveFile(path, contents, strlen(contents)));
}

static void make_dir(const char *name) {
    char path[1200];
    assert(!pe_mod_path(path, sizeof path, name));
    assert(SDL_CreateDirectory(path));
}

static void remove_path(const char *name) {
    char path[1200];
    assert(!pe_mod_path(path, sizeof path, name));
    assert(SDL_RemovePath(path));
}

static void move(const char *from, const char *to) {
    char src[1200], dst[1200];
    assert(!pe_mod_path(src, sizeof src, from) && !pe_mod_path(dst, sizeof dst, to));
    assert(SDL_RenamePath(src, dst));
}

/* A file the new release no longer has goes with the update, and only then. */
static void test_dropped_file(void) {
    assert(!stage_file("rename", "v1", "old.pemod", "one"));
    pe_plugin_updater_apply_pending();
    assert(!stage_file("rename", "v2", "new.pemod", "two"));
    check_file("mods/old.pemod", "one");

    /* The version record can't be written: everything stays as v1 left it. */
    move("mods/.installed/author__rename.ver", "mods/saved");
    make_dir("mods/.installed/author__rename.ver");
    pe_plugin_updater_apply_pending();
    assert(!exists("mods/new.pemod"));
    remove_path("mods/.installed/author__rename.ver");
    move("mods/saved", "mods/.installed/author__rename.ver");
    check_file("mods/old.pemod", "one");
    check_file("mods/kept.pemod", "one");

    pe_plugin_updater_apply_pending();
    check_file("mods/new.pemod", "two");
    check_file("mods/kept.pemod", "two");
    assert(!exists("mods/old.pemod") && !exists("mods/.pending"));

    /* PE closed after the record was written but before the update was finished. */
    assert(!stage_file("rename", "v3", "newer.pemod", "three"));
    move("mods/new.pemod", "mods/.pending/new.pemod.old");
    move("mods/kept.pemod", "mods/.pending/kept.pemod.old");
    move("mods/.pending/kept.pemod", "mods/kept.pemod");
    save("mods/.pending/newer.pemod.new", "");
    move("mods/.pending/newer.pemod", "mods/newer.pemod");
    move("mods/.installed/author__rename.ver", "mods/.pending/previous");
    save("mods/.installed/author__rename.ver", "v3\nnewer.pemod\nkept.pemod\n");
    pe_plugin_updater_apply_pending();
    check_file("mods/newer.pemod", "three");
    check_file("mods/kept.pemod", "three");
    assert(!exists("mods/new.pemod") && !exists("mods/.pending"));

    /* A dropped file that another package has since installed is that package's. */
    save("mods/.installed/author__other.ver", "v1\nnewer.pemod\n");
    assert(!stage_file("rename", "v4", "last.pemod", "four"));
    pe_plugin_updater_apply_pending();
    check_file("mods/newer.pemod", "three");
    remove_path("mods/newer.pemod");
    remove_path("mods/.installed/author__other.ver");
    assert(!pe_plugin_updater_stage_uninstall("author", "rename"));
    pe_plugin_updater_apply_pending();
    assert(!exists("mods/last.pemod") && !exists("mods/kept.pemod") && !exists("mods/.pending"));
}

/* What an interrupted operation leaves behind never blocks the next one. */
static void test_leftovers(void) {
    /* Installed, then closed while the backups were being removed. */
    make_dir("mods/.pending");
    save("mods/.pending/file.pemod.old", "old");
    pe_plugin_updater_apply_pending();
    assert(!exists("mods/.pending"));

    /* The same, met by the next install or removal before a restart. */
    make_dir("mods/.pending");
    save("mods/.pending/file.pemod.old", "old");
    assert(!stage_file("left", "v1", "file.pemod", "one"));
    assert(stage_file("left", "v2", "file.pemod", "two") == -2);   /* a waiting install is not a leftover */
    pe_plugin_updater_apply_pending();
    check_file("mods/file.pemod", "one");
    make_dir("mods/.pending");
    assert(!pe_plugin_updater_stage_uninstall("author", "left"));
    pe_plugin_updater_apply_pending();
    assert(!exists("mods/file.pemod"));

    /* Closed while unpacking. */
    make_dir("mods/.pending-123");
    save("mods/.pending-123/half.pemod", "ha");
    pe_plugin_updater_apply_pending();
    assert(!exists("mods/.pending-123"));

    /* A staged file is gone for good (deleted, or taken by an antivirus): the installed version stays, and the
     * update can be downloaded again. */
    assert(!stage_file("left", "v1", "file.pemod", "one"));
    pe_plugin_updater_apply_pending();
    assert(!stage_file("left", "v2", "file.pemod", "two"));
    remove_path("mods/.pending/file.pemod");
    pe_plugin_updater_apply_pending();
    check_file("mods/file.pemod", "one");
    check_file("mods/kept.pemod", "one");
    assert(!stage_file("left", "v2", "file.pemod", "two"));
    pe_plugin_updater_apply_pending();
    check_file("mods/file.pemod", "two");
    assert(!pe_plugin_updater_stage_uninstall("author", "left"));
    pe_plugin_updater_apply_pending();
    assert(!exists("mods/file.pemod") && !exists("mods/.pending"));
}

/* A file that is not this package's is never replaced or removed. */
static void test_other_files(void) {
    /* Copied in by hand, before the download and between the download and the restart. */
    save("mods/mine.pemod", "mine");
    assert(stage_file("own", "v1", "mine.pemod", "one") == -3);
    check_file("mods/mine.pemod", "mine");
    assert(!exists("mods/.pending") && !exists("mods/kept.pemod"));
    move("mods/mine.pemod", "mods/aside");
    assert(!stage_file("own", "v1", "mine.pemod", "one"));
    move("mods/aside", "mods/mine.pemod");
    pe_plugin_updater_apply_pending();
    check_file("mods/mine.pemod", "mine");
    assert(!exists("mods/.pending") && !exists("mods/kept.pemod") && !exists("mods/.installed/author__own.ver"));
    remove_path("mods/mine.pemod");

    /* Another package's: not replaced by an install, not removed with a package that also lists it. */
    assert(!stage_file("own", "v1", "a.pemod", "one"));
    pe_plugin_updater_apply_pending();
    assert(stage_file("second", "v1", "b.pemod", "two") == -3);   /* both have kept.pemod */
    check_file("mods/kept.pemod", "one");
    save("mods/.installed/author__second.ver", "v1\nkept.pemod\n");
    assert(!pe_plugin_updater_stage_uninstall("author", "own"));
    pe_plugin_updater_apply_pending();
    assert(!exists("mods/a.pemod") && !exists("mods/.installed/author__own.ver"));
    check_file("mods/kept.pemod", "one");
    assert(!pe_plugin_updater_stage_uninstall("author", "second"));
    pe_plugin_updater_apply_pending();
    assert(!exists("mods/kept.pemod") && !exists("mods/.pending"));
}

/* Native code is refused with all that comes with it, whatever platform it is for. */
static void test_native(void) {
    static const char *const names[] = {"mod.dll", "mod.so", "mod.dylib", "MOD.DLL", "deep/er/libmod.so.1.2", "../mod.so"};
    save("mods/byhand.so", "mine");
    assert(!stage_file("mixed", "v1", "a.pemod", "one"));
    pe_plugin_updater_apply_pending();
    for (unsigned i = 0; i < SDL_arraysize(names); i++) {
        assert(pe_plugin_updater_is_native(names[i]) && !pe_plugin_updater_safe_mod_name(names[i]));
        assert(stage_file("mixed", "v2", names[i], "two") == -4);
        assert(!exists("mods/.pending"));
    }
    assert(!pe_plugin_updater_is_native("mod.pemod") && !pe_plugin_updater_is_native("notes.so.txt"));
    pe_plugin_updater_apply_pending();
    check_file("mods/kept.pemod", "one");
    check_file("mods/.installed/author__mixed.ver", "v1\na.pemod\nkept.pemod\n");

    char file[1200], hash[65], sums[200];
    save("single.so", "native");   /* a link to the file itself */
    assert(!pe_mod_path(file, sizeof file, "single.so") && !pe_plugin_updater_sha256_file(file, hash));
    snprintf(sums, sizeof sums, "%s  single.so\n", hash);
    assert(pe_plugin_updater_stage(file, sums, "single.so", "web", "single", "v1") == -4);
    assert(!exists("mods/single.so") && !exists("mods/.pending"));
    remove_path("single.so");

    assert(!pe_plugin_updater_stage_uninstall("author", "mixed"));
    pe_plugin_updater_apply_pending();
    assert(!exists("mods/a.pemod") && !exists("mods/kept.pemod"));
    check_file("mods/byhand.so", "mine");
    remove_path("mods/byhand.so");
}

int main(int argc, char **argv) {
    assert(argc == 2);
    snprintf(root, sizeof root, "%s/updater-%llu", argv[1], (unsigned long long)SDL_GetTicksNS());
    assert(SDL_CreateDirectory(root));
    char label[128];
    pe_plugin_updater_register_menu();
    assert(source_text && installed_text);
    source_text(label, sizeof label);
    assert(!strcmp(label, "No source selected"));
    pe_plugin_updater_shutdown();
    assert(stage("v1", "first", 1) == -1);

    assert(!stage("v1", "first", 0));
    check_file("mods/.pending/" EXTRA, "first");
    pe_plugin_updater_apply_pending();
    check_file("mods/" EXTRA, "first");
    check_file("mods/example.pemod", "first");
    check_file("mods/.installed/author__example.ver", "v1\n" EXTRA "\nexample.pemod\n");

    char source[1200];
    assert(!pe_mod_path(source, sizeof source, "mods/mod_source.txt"));
    const char url[] = "https://github.com/author/example";
    assert(SDL_SaveFile(source, url, strlen(url)));
    pe_plugin_updater_register_menu();
    source_text(label, sizeof label);
    assert(!strcmp(label, url));
    installed_text(label, sizeof label);
    assert(!strcmp(label, "v1"));
    pe_plugin_updater_shutdown();
    assert(SDL_RemovePath(source));
    assert(!stage("v2", "second", 0));
    check_file("mods/" EXTRA, "first");
    char dir[1200], saved[1200];
    assert(!pe_mod_path(dir, sizeof dir, "mods/.installed"));
    assert(!pe_mod_path(saved, sizeof saved, "mods/saved"));
    assert(SDL_RenamePath(dir, saved));
    assert(SDL_SaveFile(dir, "blocked", 7));
    pe_plugin_updater_apply_pending();
    check_file("mods/" EXTRA, "first");
    check_file("mods/example.pemod", "first");
    assert(SDL_RemovePath(dir) && SDL_RenamePath(saved, dir));
    pe_plugin_updater_apply_pending();
    check_file("mods/" EXTRA, "second");
    check_file("mods/example.pemod", "second");
    check_file("mods/.installed/author__example.ver", "v2\n" EXTRA "\nexample.pemod\n");
    assert(!pe_plugin_updater_stage_uninstall("author", "example"));
    assert(pe_plugin_updater_stage_uninstall("author", "example"));
    check_file("mods/" EXTRA, "second");
    assert(!pe_mod_path(dir, sizeof dir, "mods/example.pemod"));
    assert(!pe_mod_path(saved, sizeof saved, "mods/saved.pemod"));
    assert(SDL_RenamePath(dir, saved) && SDL_CreateDirectory(dir));
    pe_plugin_updater_apply_pending();
    check_file("mods/" EXTRA, "second");
    assert(SDL_RemovePath(dir) && SDL_RenamePath(saved, dir));
    assert(!pe_mod_path(dir, sizeof dir, "mods/other.pemod"));
    assert(SDL_SaveFile(dir, "other", 5));
    pe_plugin_updater_apply_pending();
    assert(pe_plugin_updater_stage_uninstall("author", "example"));
    check_file("mods/other.pemod", "other");
    const char *removed[] = {"mods/" EXTRA, "mods/example.pemod", "mods/.installed/author__example.ver"};
    SDL_PathInfo info;
    for (unsigned i = 0; i < SDL_arraysize(removed); i++) {
        assert(!pe_mod_path(dir, sizeof dir, removed[i]));
        assert(!SDL_GetPathInfo(dir, &info));
    }
    char download[1200], hash[65], sums[200];
    assert(!pe_mod_path(download, sizeof download, "single.pemod"));
    assert(SDL_SaveFile(download, "single", 6));
    assert(!pe_plugin_updater_sha256_file(download, hash));
    snprintf(sums, sizeof sums, "%s  single.pemod\n", hash);
    assert(!pe_plugin_updater_stage(download, sums, "single.pemod", "another", "mod", "v3"));
    pe_plugin_updater_apply_pending();
    check_file("mods/single.pemod", "single");
    assert(!pe_plugin_updater_stage_uninstall("another", "mod"));
    pe_plugin_updater_apply_pending();
    assert(!pe_mod_path(dir, sizeof dir, "mods/single.pemod"));
    assert(!SDL_GetPathInfo(dir, &info));
    assert(SDL_RemovePath(download));
    test_dropped_file();
    test_leftovers();
    test_other_files();
    test_native();
    const char *files[] = {"mods/other.pemod", "mods/.installed", "mods"};
    for (unsigned i = 0; i < SDL_arraysize(files); i++) {
        assert(!pe_mod_path(dir, sizeof dir, files[i]));
        assert(SDL_RemovePath(dir));
    }
    assert(SDL_RemovePath(root));
    return 0;
}
