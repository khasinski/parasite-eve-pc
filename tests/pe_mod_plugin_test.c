/* Native plugins (mods/host/pe_plugin_host.c) with the made-up tests/plugin/test_plugin.c, built five ways.
 *   off   Manage mods > Allow native mods off: none is loaded, and the log says how many were left
 *   on    the good one loads after the built-in mods, starts once the mod it requires has, runs on
 *         the game's hooks and offers its service; one whose service is missing stays off; one for a
 *         newer game, one with a built-in mod's id and one that turns the game down aren't loaded.
 * Usage: test-mod-plugin on|off <empty folder> <plugin files...> */
#include <SDL3/SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "pe_hooks.h"
#include "pe_mod_host.h"
#include "pe_mod_menu.h"
#include "pe_save.h"

static int s_allow;
static const int k_builtin_api = 1;
static int init_builtin(void) { return pe_service_publish("test_builtin", 1, &k_builtin_api, "test_builtin"); }
static const PeMod mod_builtin = {"test_builtin", "Built-in", "1", NULL, init_builtin, NULL};
const PeMod *const g_pe_mods[] = {&mod_builtin, NULL};

/* The host's menu and panel, not under test: mods on, and the native mods row as the test says */
void pe_debug_control_install(void) {}
void pe_main_menu_init(void) {}
void pe_equip_sync_init(void) {}
void pe_present_install(void) {}
void pe_preview_gpu_install(void) {}
void pe_tex_host_pe1_install(void) {}
void pe_tex_host_pe1_shutdown(void) {}
void pe_imported_saves_install(void) {}
void pe_main_menu_rows_install(void) {}
void pe_kit_pe1_publish(void) {}
void pe_menu_begin(const char *page) { (void)page; }
void pe_menu_load_settings(void) {}
void pe_menu_alias_setting(const char *key, const char *legacy) { (void)key, (void)legacy; }
int pe_menu_register_toggle(const char *sub, const char *label, const char *description, int *flag, PeMenuPerFrame per_frame) {
    (void)sub, (void)label, (void)description, (void)per_frame;
    *flag = 1;
    return 0;
}
static int s_native_row;
int pe_menu_register_toggle_key(const char *sub, const char *key, const char *label, const char *description, int *flag,
                                PeMenuPerFrame per_frame) {
    (void)sub, (void)label, (void)description, (void)per_frame;
    if (!strcmp(key, "mods.native")) s_native_row++, *flag = s_allow;
    return 0;
}
int pe_menu_register_action(const char *sub, const char *label, const char *description, PeMenuAction action) {
    (void)sub, (void)label, (void)description, (void)action;
    return 0;
}
int pe_menu_register_choice(const char *sub, const char *label, const char *description, int *index, const char *const *names, unsigned count) {
    (void)sub, (void)label, (void)description, (void)index, (void)names, (void)count;
    return 0;
}
int pe_menu_register_int(const char *sub, const char *label, const char *description, int *value, int minimum, int maximum, int step) {
    (void)sub, (void)label, (void)description, (void)value, (void)minimum, (void)maximum, (void)step;
    return 0;
}
int pe_menu_register_info(const char *sub, const char *label, const char *description, PeMenuText text) {
    (void)sub, (void)label, (void)description, (void)text;
    return 0;
}
int pe_menu_register_tick(PeMenuPerFrame fn) { (void)fn; return 0; }
int pe_menu_page(const char *sub, const char *description, int order) { (void)sub, (void)description, (void)order; return 0; }
int pe_menu_top_page(const char *page, const char *description, int order) { (void)page, (void)description, (void)order; return 0; }
PeMenuRow *pe_menu_row(int index) { (void)index; return NULL; }
int pe_menu_row_count(void) { return 0; }
void pe_panel_install(void) {}
void pe_toast(const char *text) { (void)text; }
int pe_free_field(void) { return 1; }
void pe_pages_describe(void) {}
void pe_chrysler_save_install(void) {}
int pe_chrysler_save_capture(void) { return 0; }
void pe_chrysler_save_restore(void) {}

static int failures;
#define CHECK(cond) \
    do { \
        if (!(cond)) { fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #cond); failures++; } \
    } while (0)

static char s_log[16384];
static int logged(const char *text) { return strstr(s_log, text) != NULL; }

typedef struct { int (*frames)(void); int (*option)(void); } TestPluginApi;

int main(int argc, char **argv) {
    if (argc < 3) { fprintf(stderr, "usage: %s on|off <folder> <plugins...>\n", argv[0]); return 2; }
    s_allow = !strcmp(argv[1], "on");
    char prefs[1200], mods[1200], to[1400];
    snprintf(prefs, sizeof prefs, "%s/pe_mods.ini", argv[2]);
    snprintf(mods, sizeof mods, "%s/mods", argv[2]);
    CHECK(SDL_CreateDirectory(mods));
    for (int i = 3; i < argc; i++) {
        const char *name = strrchr(argv[i], '/');
        snprintf(to, sizeof to, "%s/%s", mods, name ? name + 1 : argv[i]);
        CHECK(SDL_CopyFile(argv[i], to));
    }

    PeHookInit init = {0, prefs};
    CHECK(pe_host_init(&init) == 0);
    snprintf(to, sizeof to, "%s/pe_mods.log", argv[2]);
    /* fopen, not SDL_LoadFile: the host still has the log open for writing, and on Windows SDL opens
     * a file to read only if nobody may write it */
    FILE *log = fopen(to, "rb");
    if (log) {
        const size_t n = fread(s_log, 1, sizeof s_log - 1, log);
        s_log[n] = 0;
        fclose(log);
    }
    CHECK(s_native_row == 1);
    CHECK(pe_mod_active("test_builtin"));

    if (!s_allow) {
        CHECK(!pe_mod_is_running("test_plugin") && !pe_service_get("test_plugin", 1));
        CHECK(logged("native mods in the mods folder not loaded: Allow native mods is off"));
    } else {
        const TestPluginApi *api = pe_service_get("test_plugin", 1);
        CHECK(pe_mod_active("test_plugin") && api);
        CHECK(logged("Test Plugin 0.1 (test_plugin), runs as a program"));
        CHECK(logged("test_plugin: init: test_plugin"));             /* its init runs as its own mod */
        pe_hook_dispatch(PE_HOOK_FRAME, NULL);
        pe_hook_dispatch(PE_HOOK_FRAME, NULL);
        CHECK(api && api->frames() == 2 && api->option() == 1);       /* its row registered through the table */

        CHECK(!pe_mod_active("test_needs"));
        CHECK(logged("test_needs: needs the nobody_offers service, version 1, which isn't running"));
        CHECK(!pe_mod_is_running("test_new") && logged("it is for a newer version of the game"));
        CHECK(logged("another mod has its id"));
        CHECK(logged("it doesn't run with this version of the game"));
    }
    if (failures) { fputs(s_log, stderr); return 1; }
    printf("pe_mod_plugin %s: ok\n", argv[1]);
    return 0;
}
