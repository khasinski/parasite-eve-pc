#ifndef PE_TEX_MGR_H
#define PE_TEX_MGR_H

/* The texture manager behind the "texture_memory" service (pe_tex_api.h): who has which part of the
 * renderer's extra texture banks. Host-neutral: a host gives it a renderer (PeTexBackend), publishes
 * the service, and tells it when a battle, a room or a session ends. pe_tex_host_pe1.c is PE1's.
 * Mods don't include this. */

#include "pe_tex_types.h"

typedef struct PeTexMgr PeTexMgr;

/* The renderer. `upload` copies the pixels and returns 0, or not 0 when it couldn't; `clear` empties
 * a bank. Banks are numbered from 1. */
typedef struct PeTexBackend {
    int (*bank_count)(void *user);
    int (*upload)(void *user, int bank, int x, int y, int w, int h, const uint16_t *pixels);
    void (*clear)(void *user, int bank);
    void *user;
} PeTexBackend;

/* One texture held, for the host's log or a panel. The strings last until it is released. */
typedef struct PeTexEntry {
    const char *owner, *tag;
    uint32_t scope;
    int bank, tex_w, tex_h, clut_count;
} PeTexEntry;

PeTexMgr *pe_tex_mgr_create(const PeTexBackend *backend);
void pe_tex_mgr_destroy(PeTexMgr *m);

/* As the service's (pe_tex_api.h). */
PeTexHandle pe_tex_mgr_alloc(PeTexMgr *m, const PeTexRequest *req, PeTexPlacement *out);
int pe_tex_mgr_get(const PeTexMgr *m, PeTexHandle handle, PeTexPlacement *out);
void pe_tex_mgr_release(PeTexMgr *m, PeTexHandle handle);
/* The held texture's size and owner: 0, or -1. */
int pe_tex_mgr_entry(const PeTexMgr *m, PeTexHandle handle, PeTexEntry *out);
void pe_tex_mgr_stats(const PeTexMgr *m, PeTexStats *out);

/* A scope ended: releases its textures and those of the shorter scopes. */
void pe_tex_mgr_end(PeTexMgr *m, PeTexScope scope);

/* Ends every handle now but leaves the pixels where they are: a frame already built still draws them.
 * pe_tex_mgr_sweep, or an alloc that finds no room, takes them away. */
void pe_tex_mgr_retire(PeTexMgr *m);
void pe_tex_mgr_sweep(PeTexMgr *m);

/* What is wrong with a request, or NULL: it is only a matter of room. */
const char *pe_tex_mgr_fault(const PeTexRequest *req, const PeTexPlacement *out);

/* Every texture held, in turn. */
void pe_tex_mgr_each(const PeTexMgr *m, void (*visit)(const PeTexEntry *entry, void *user), void *user);

#endif
