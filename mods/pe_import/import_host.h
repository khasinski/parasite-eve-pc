#ifndef IMPORT_HOST_H
#define IMPORT_HOST_H
/* What the import mod (F1 > Import) needs from the game it runs in, as re_host.h is for the RE play
 * mod. The menu and the automatic import (pe_import.c, pe_import_job.c) are game-neutral; each game
 * supplies one adapter (PE1: hosts/pe1/import_host_pe1.c). Append new callbacks at the end. Every
 * callback may be NULL; the shared code calls them through the helpers below, which check. */
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

typedef struct ImportHost {
    uint32_t struct_size;
    /* Once, at the mod's start: hand the importer the game's own tables (PE1: its MDEC table). */
    void (*init)(void);
    /* The game's data its builder targets read, opened only when something is built: passed to
     * each build as PeImpBuild.host (PE1: a PeImpPe1Build, Aya's data and the rooms from the open
     * discs). NULL with the reason in why. */
    const void *(*open_targets)(char *why, size_t n);
    void (*close_targets)(const void *targets);
    /* Run `frame` once a frame, late (the menu polls its worker; PE1: PE_HOOK_FRAME). */
    void (*bind_frame)(const char *mod_id, int (*frame)(void *event, void *user));
    /* Packs were built into the store: load what's new now, if the game can (PE1: the Wardrobe's
     * "wardrobe_packs"). Returns how many were added, their names comma-separated in `names` (may be
     * NULL). NULL, or 0: they show when the game next loads its packs. Main thread. */
    int (*packs_built)(char *names, size_t size);
    /* Whether the host plays previews this start (the "assets" and "audio" services,
     * pe_shared_services.h; PE1: pe_assets is on). Asked at the mod's start, before every mod has
     * published its services. NULL: no previews, so no Sounds or Music pages. */
    int (*previews)(void);
} ImportHost;

/* The running game's adapter. */
const ImportHost *import_host(void);

/* Whether the adapter has `field` (it may be older than this header) and fills it. */
#define IMPORT_HOST_HAS(h, field) \
    ((h) && (h)->struct_size >= offsetof(ImportHost, field) + sizeof (h)->field && (h)->field)

static inline void import_host_init(const ImportHost *h) {
    if (IMPORT_HOST_HAS(h, init)) h->init();
}
static inline const void *import_host_open_targets(const ImportHost *h, char *why, size_t n) {
    if (IMPORT_HOST_HAS(h, open_targets)) return h->open_targets(why, n);
    snprintf(why, n, "this game has nothing to build into");
    return NULL;
}
static inline void import_host_close_targets(const ImportHost *h, const void *targets) {
    if (targets && IMPORT_HOST_HAS(h, close_targets)) h->close_targets(targets);
}
static inline void import_host_bind_frame(const ImportHost *h, const char *mod_id,
                                          int (*frame)(void *event, void *user)) {
    if (IMPORT_HOST_HAS(h, bind_frame)) h->bind_frame(mod_id, frame);
}

#endif
