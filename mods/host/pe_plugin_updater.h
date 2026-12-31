#ifndef PE_PLUGIN_UPDATER_H
#define PE_PLUGIN_UPDATER_H

#include <stddef.h>

/* Apply any staged mod updates in <userdata>/mods/.pending/ before plugins are loaded. */
int pe_plugin_updater_stage_uninstall(const char *owner, const char *repo);
void pe_plugin_updater_apply_pending(void);

/* Register the "Install & update" subpage under F1 > Manage mods, and optionally start
 * a background update check when "Check at startup" is enabled. */
void pe_plugin_updater_register_menu(void);
void pe_plugin_updater_shutdown(void);

/* Check a release archive against SHA256SUMS and stage it, leaving the current install intact.
 * Returns -1 for invalid metadata or a checksum that doesn't match, -2 for staging failure, -3 when a file of the
 * archive is already in mods and is not this package's and -4 when the archive has native code. */
int pe_plugin_updater_stage(const char *zip, const char *sums, const char *archive,
                            const char *owner, const char *repo, const char *tag);

/* Release and archive helpers. */
int pe_plugin_updater_parse_repo(const char *input, char *owner, size_t on, char *repo, size_t rn);
const char *pe_plugin_updater_platform_suffix(void);
const char *pe_plugin_updater_safe_mod_name(const char *entry_name);
int pe_plugin_updater_is_native(const char *name);
int pe_plugin_updater_find_sha256(const char *sums_text, const char *filename, char hex[65]);
int pe_plugin_updater_sha256_file(const char *path, char hex[65]);

#endif
