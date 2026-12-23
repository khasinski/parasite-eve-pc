#ifndef PE_MOD_HOST_H
#define PE_MOD_HOST_H

#include "pe_mod_api.h"
#include "pe_mod_core.h"
#include "pe_hooks.h"

/* Stop the running mods before releasing the platform or mounted discs.
 * The process-exit fallback can safely call this again. */
void pe_mods_shutdown_now(void);

/* host internals shared by its own files */
/* Explicit UI requests only; running mod set stays unchanged until restart. */
int pe_mod_master_active_now(void);
int pe_mod_master_requested(void);
void pe_mod_master_toggle_next_launch(void);
int pe_mod_request_assists_only(void);
void pe_panel_install(void);
/* The built-in mods, then the native plugins' (pe_plugin.h) when the player allows them: the list the
 * host starts. Once, before any mod's init. */
const PeMod *const *pe_plugins_mods(const PeMod *const *builtin);

#endif
