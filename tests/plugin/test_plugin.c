/* A made-up native plugin for tests/pe_mod_plugin_test.c (pe_plugin.h). It calls the game only through
 * the PeHostApi table: it is linked with nothing of the game's, so a call by name wouldn't build.
 * Built several ways (mods/CMakeLists.txt):
 *   (none)                   "test_plugin": needs the builtin's service; counts frames; offers "test_plugin" v1
 *   PLUGIN_NEEDS_MISSING     "test_needs": needs a service no mod offers, so its mod stays off
 *   PLUGIN_TOO_NEW           built for a newer table: not loaded
 *   PLUGIN_CLASH             has the built-in test mod's id: not loaded
 *   PLUGIN_REFUSES           its entry turns this game down: not loaded */
#include "pe_hooks.h"
#include "pe_plugin.h"

static const PeHostApi *s_host;
static int s_frames, s_option;

typedef struct { int (*frames)(void); int (*option)(void); } TestPluginApi;
static int frames(void) { return s_frames; }
static int option(void) { return s_option; }
static const TestPluginApi k_api = {frames, option};

static int count(void *ctx, void *user) { (void)ctx, (void)user; s_frames++; return 0; }

#if defined(PLUGIN_NEEDS_MISSING)
#define ID "test_needs"
static const PePluginService k_needs[] = {{"nobody_offers", 1}, {NULL, 0}};
#elif defined(PLUGIN_CLASH)
#define ID "test_builtin"
static const PePluginService k_needs[] = {{NULL, 0}};
#elif defined(PLUGIN_TOO_NEW)
#define ID "test_new"
static const PePluginService k_needs[] = {{NULL, 0}};
#else
#define ID "test_plugin"
static const PePluginService k_needs[] = {{"test_builtin", 1}, {NULL, 0}};
#endif

static int init(void) {
    s_host->menu_begin("Test Plugin");
    if (s_host->menu_register_toggle(0, "Option", "A row of the plugin's own", &s_option, NULL)) return -1;
    s_host->menu_begin(0);
    s_host->mod_log(ID, "init: %s", s_host->mod_current());
    return s_host->hook_add(PE_HOOK_FRAME, count, NULL, PE_PRIORITY_NORMAL, ID) ||
           s_host->service_publish(ID, 1, &k_api, ID);
}

static const char *const k_requires[] = {"test_builtin", NULL};
static const PeMod k_mod = {ID, "Test Plugin", "0.1", k_requires, init, NULL};
#ifdef PLUGIN_TOO_NEW
static const PePlugin k_plugin = {sizeof(PePlugin), PE_HOST_API_VERSION + 1, &k_mod, k_needs};
#else
static const PePlugin k_plugin = {sizeof(PePlugin), PE_HOST_API_VERSION, &k_mod, k_needs};
#endif

PE_PLUGIN_EXPORT const PePlugin *pe_plugin_entry(const PeHostApi *host) {
#ifdef PLUGIN_REFUSES
    (void)host;
    return NULL;
#else
    if (host->version != PE_HOST_API_VERSION || host->struct_size < sizeof(PeHostApi)) return NULL;
    s_host = host;
    return &k_plugin;
#endif
}
