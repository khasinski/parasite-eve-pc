#ifndef PE_IMP_DISC_POOL_H
#define PE_IMP_DISC_POOL_H

/* Per-thread pool of open PeImpDisc* handles for disc-backed on-demand loading
 * (docs/CROSS_GAME_HOSTING.md, docs/RE_PLAY_ROADMAP.md item 8).
 *
 * Avoids reopening ISO / CUE / ROFS images on every room, model, or sound lookup
 * while keeping open file descriptors bounded (LRU eviction) and automatically
 * invalidating handles when the underlying file's size/mtime changes or the
 * store's catalog generation bumps. Plain C + stdio/stat only (PC and PS5). */

#include <stddef.h>
#include "pe_imp.h"

/* Borrow an open PeImpDisc* for `path` on the calling thread. Do not call
 * pe_imp_disc_close() on the returned pointer. Returns NULL on error (reason in `why`). */
PeImpDisc *pe_imp_disc_pool_get(const char *path, unsigned generation, char *why, size_t n);

/* Close and release all pooled disc handles on the calling thread. */
void pe_imp_disc_pool_release(void);

/* Diagnostics for tests: number of open handles currently held on the calling thread. */
int pe_imp_disc_pool_count(void);

#endif
