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

#if defined(_WIN32)
#define PLUGIN "example.dll"
#elif defined(__APPLE__)
#define PLUGIN "example.dylib"
#else
#define PLUGIN "example.so"
#endif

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
    assert(mz_zip_writer_add_mem(&z, "Example/" PLUGIN, contents, strlen(contents), 0));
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

int main(int argc, char **argv) {
    assert(argc == 2);
    snprintf(root, sizeof root, "%s/updater-%llu", argv[1], (unsigned long long)SDL_GetTicksNS());
    assert(SDL_CreateDirectory(root));
    int allow = 0;
    char label[128];
    pe_plugin_updater_register_menu(&allow);
    assert(source_text && installed_text);
    source_text(label, sizeof label);
    assert(!strcmp(label, "No source selected"));
    pe_plugin_updater_shutdown();
    assert(stage("v1", "first", 1) == -1);

    assert(!stage("v1", "first", 0));
    check_file("mods/.pending/" PLUGIN, "first");
    pe_plugin_updater_apply_pending();
    check_file("mods/" PLUGIN, "first");
    check_file("mods/example.pemod", "first");
    check_file("mods/.installed/author__example.ver", "v1\n" PLUGIN "\nexample.pemod\n");

    char source[1200];
    assert(!pe_mod_path(source, sizeof source, "mods/mod_source.txt"));
    const char url[] = "https://github.com/author/example";
    assert(SDL_SaveFile(source, url, strlen(url)));
    pe_plugin_updater_register_menu(&allow);
    source_text(label, sizeof label);
    assert(!strcmp(label, url));
    installed_text(label, sizeof label);
    assert(!strcmp(label, "v1"));
    pe_plugin_updater_shutdown();
    assert(SDL_RemovePath(source));
    assert(!stage("v2", "second", 0));
    check_file("mods/" PLUGIN, "first");
    char dir[1200], saved[1200];
    assert(!pe_mod_path(dir, sizeof dir, "mods/.installed"));
    assert(!pe_mod_path(saved, sizeof saved, "mods/saved"));
    assert(SDL_RenamePath(dir, saved));
    assert(SDL_SaveFile(dir, "blocked", 7));
    pe_plugin_updater_apply_pending();
    check_file("mods/" PLUGIN, "first");
    check_file("mods/example.pemod", "first");
    assert(SDL_RemovePath(dir) && SDL_RenamePath(saved, dir));
    pe_plugin_updater_apply_pending();
    check_file("mods/" PLUGIN, "second");
    check_file("mods/example.pemod", "second");
    check_file("mods/.installed/author__example.ver", "v2\n" PLUGIN "\nexample.pemod\n");
    assert(!pe_plugin_updater_stage_uninstall("author", "example"));
    assert(pe_plugin_updater_stage_uninstall("author", "example"));
    check_file("mods/" PLUGIN, "second");
    assert(!pe_mod_path(dir, sizeof dir, "mods/example.pemod"));
    assert(!pe_mod_path(saved, sizeof saved, "mods/saved.pemod"));
    assert(SDL_RenamePath(dir, saved) && SDL_CreateDirectory(dir));
    pe_plugin_updater_apply_pending();
    check_file("mods/" PLUGIN, "second");
    assert(SDL_RemovePath(dir) && SDL_RenamePath(saved, dir));
    assert(!pe_mod_path(dir, sizeof dir, "mods/other.pemod"));
    assert(SDL_SaveFile(dir, "other", 5));
    pe_plugin_updater_apply_pending();
    assert(pe_plugin_updater_stage_uninstall("author", "example"));
    check_file("mods/other.pemod", "other");
    const char *removed[] = {"mods/" PLUGIN, "mods/example.pemod", "mods/.installed/author__example.ver"};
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
    const char *files[] = {"mods/other.pemod", "mods/.installed", "mods"};
    for (unsigned i = 0; i < SDL_arraysize(files); i++) {
        assert(!pe_mod_path(dir, sizeof dir, files[i]));
        assert(SDL_RemovePath(dir));
    }
    assert(SDL_RemovePath(root));
    return 0;
}
