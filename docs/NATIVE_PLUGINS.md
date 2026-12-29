# Native plugins

A native plugin is a mod built as a library of its own, outside this repository. It is a `.dll` on
Windows, a `.so` on Linux and a `.dylib` on macOS, and it sits in the `mods` folder beside the
settings. Once loaded, it is a mod like the built-in ones:

- it has a row in Manage mods;
- it starts after the mods it requires;
- it is off when All mods is off;
- it uses the same hooks, services, menus and saves (see the [mod API](MOD_API.md)).

A plugin is for a mod that runs every frame or is too large for an [import add-on](IMPORT_ADDONS.md).
Most mods should be add-ons: an add-on runs sandboxed and can only hand over data.

## For players

A plugin is a program: it can do anything you can on your computer. The game loads plugins only when
**Manage mods > Allow native mods** is on. It is off by default and takes effect at the next start.
Turn it on only for mods you trust. `pe_mods.log` says which plugins loaded, or why one didn't.

Plugins load on Windows, Linux and macOS only. PS5, Android and iOS builds never load them, and have
no Allow native mods row.

## For mod authors

Include `mods/host/pe_plugin.h` and export one function:

```c
#include "pe_hooks.h"
#include "pe_plugin.h"

static const PeHostApi *s_host;

static int on_frame(void *ctx, void *user) { (void)ctx, (void)user; return 0; }
static int init(void) { return s_host->hook_add(PE_HOOK_FRAME, on_frame, NULL, PE_PRIORITY_NORMAL, "my_plugin"); }

static const PeMod k_mod = {"my_plugin", "My Plugin", "1.0", NULL, init, NULL};
static const PePluginService k_needs[] = {{"assets", 1}, {NULL, 0}};
static const PePlugin k_plugin = {sizeof(PePlugin), PE_HOST_API_VERSION, &k_mod, k_needs};

PE_PLUGIN_EXPORT const PePlugin *pe_plugin_entry(const PeHostApi *host) {
    if (host->version != PE_HOST_API_VERSION) return NULL;
    s_host = host;
    return &k_plugin;
}
```

- **Calling the game.** The game exports nothing else. Call it only through the `PeHostApi` table,
  never by function name. The table holds the functions of `pe_mod_api.h`, `pe_save.h` and the
  common ones of `pe_mod_menu.h`. Those headers are for their types and `pe_hooks.h` for the hook
  ids. On Linux, link with `-Wl,--no-undefined` to be sure nothing else slipped in.
- **The table's version.** `PE_HOST_API_VERSION` goes up when a change would break plugins built
  for the one before. The game doesn't load a plugin built for a newer version than its own. New
  functions go at the end of the table, so check `host->struct_size` before using one added later.
- **Services.** List the services the mod can't start without in `needs`, each at the version it
  was written for. They are checked when the mod's init would run, after the mods it requires. If
  one is missing, the mod stays off and `pe_mods.log` says which.
- **When it isn't loaded.** `pe_mods.log` gives the reason. A plugin isn't loaded if:
  - its id is already taken by a built-in mod or another plugin;
  - its id isn't 1 to 40 of `a-z 0-9 _`;
  - it has no `pe_plugin_entry`;
  - its entry returns NULL;
  - there are more than eight plugins.
- **After loading.** A loaded plugin stays loaded until the game exits.

`tests/plugin/test_plugin.c` is a complete small plugin, and `tests/pe_mod_plugin_test.c` loads it.
