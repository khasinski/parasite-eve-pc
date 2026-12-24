#ifndef PE_IMP_ADDON_H
#define PE_IMP_ADDON_H
/* Readers for other games that come in a file of their own (.pemod), not in this repository. The file is
 * a WebAssembly module: it is given the bytes of a file from the player's disc and hands back Models and
 * Animations. It can't reach the game's memory, files or network, and everything it hands over is checked
 * here. The format is in docs/IMPORT_ADDONS.md. */
#include <stddef.h>

typedef struct { char name[48], version[16]; int readers; } PeImpAddonInfo;

/* Load the add-on and register its games and readers with the importer, as a source mod's init does. It
 * stays loaded for the rest of the run. 0, or -1 with the reason. Main thread. */
int pe_imp_addon_load(const char *path, PeImpAddonInfo *info, char *why, size_t n);

#endif
