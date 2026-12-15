#ifndef PE_TEX_MGR_H
#define PE_TEX_MGR_H

/* Host-side API for the shared texture memory manager (docs/CROSS_GAME_HOSTING.md, layer 1).
 *
 * Mods do NOT include this header; they use the published "texture_memory" v1 service in
 * pe_shared_services.h (which includes pe_tex_types.h only). Each host adapter (e.g.
 * pe_tex_host_pe1.c) creates an opaque PeTexMgr with its PeTexBackend, registers its reserved
 * bank-0 VRAM map, and forwards room/battle/load lifecycle events.
 *
 * Host-neutral: no engine headers, globals, or game names. */

#include "pe_tex_types.h"

#define PE_TEX_MAX_EXTRA_BANKS 7

typedef enum PeTexEvent {
    PE_TEX_EVENT_BATTLE_START = 0,
    PE_TEX_EVENT_BATTLE_END = 1,
    PE_TEX_EVENT_ROOM_CHANGE = 2,
    PE_TEX_EVENT_LOAD_SAVE = 3,
    PE_TEX_EVENT_RESET = 4,
    PE_TEX_EVENT_GRAPHICS_RESET = 5
} PeTexEvent;

/* Host/renderer backend vtable supplied to pe_tex_mgr_create(). Any callback may be NULL when that
 * capability is absent:
 *   - NULL extra_bank_count / upload_extra => 0 extra banks (bank-0 fallback only)
 *   - NULL save_vram / upload_vram         => bank-0 fallback unavailable
 *   - NULL bank0_cost                      => deterministic first-fit in bank 0; when non-NULL,
 *                                             lower score wins (e.g. host prefers unread/black cells) */
typedef struct PeTexBackend {
    uint32_t struct_size;
    int (*extra_bank_count)(void *user);
    int (*upload_extra)(void *user, int bank, int x, int y, int w, int h, const uint16_t *pixels);
    int (*clear_extra_bank)(void *user, int bank);
    int (*save_vram)(void *user, int x, int y, int w, int h, uint16_t *out);
    int (*upload_vram)(void *user, int x, int y, int w, int h, const uint16_t *pixels);
    int64_t (*bank0_cost)(void *user, int x, int y, int w, int h);
    void *user;
} PeTexBackend;

/* Optional tuning configuration (pass NULL to pe_tex_mgr_create for defaults). */
typedef struct PeTexConfig {
    uint32_t struct_size;
    int max_allocs;        /* hard ceiling on concurrent allocations (0 = default 4096, max 65535) */
    int max_reserved;      /* hard ceiling on bank-0 reserved rects (0 = default 4096) */
    int max_extra_banks;   /* cap on extra banks used (0 = default PE_TEX_MAX_EXTRA_BANKS) */
} PeTexConfig;

/* Opaque manager instance: internal storage (bitgrids, dynamic slot/reservation tables) is hidden. */
typedef struct PeTexMgr PeTexMgr;

PeTexMgr *pe_tex_mgr_create(const PeTexBackend *backend, const PeTexConfig *config);
void pe_tex_mgr_destroy(PeTexMgr *m);

/* Host VRAM map for bank-0 fallback. Fixed reservations stay until destroy or clear(0); dynamic
 * reservations (e.g. per-room or per-battle TIM uploads) clear on clear(1) or room/load events. */
void pe_tex_mgr_clear_reserved(PeTexMgr *m, int dynamic_only);
int pe_tex_mgr_reserve(PeTexMgr *m, int x, int y, int w, int h, int dynamic);

/* Allocate space and upload pixels (and optional CLUTs). Returns PE_TEX_INVALID (0) if rejected or
 * out of space, leaving VRAM and existing allocations untouched. */
PeTexHandle pe_tex_mgr_alloc(PeTexMgr *m, const PeTexRequest *req, PeTexPlacement *out);

/* Atomic batch allocation: either all `count` requests succeed (filling out_placements[0..count-1]),
 * or all partial allocations are rolled back and -1 is returned. Returns 0 on success. */
int pe_tex_mgr_alloc_batch(PeTexMgr *m, const PeTexRequest *reqs, int count,
                           PeTexPlacement *out_placements);

/* Re-upload pixels and/or CLUTs into an existing allocation in place (NULL skips that part).
 * Returns 0 on success, -1 on invalid handle or upload error. */
int pe_tex_mgr_update(PeTexMgr *m, PeTexHandle h, const uint16_t *pixels, const uint16_t *cluts);

/* Query an active handle's placement. Returns 0 on success, -1 if handle is invalid/stale. */
int pe_tex_mgr_get(const PeTexMgr *m, PeTexHandle h, PeTexPlacement *out);

/* Release one handle, every handle belonging to `owner`, or every handle of `scope`. Bank-0
 * allocations restore original VRAM; extra banks that become empty are cleared via the backend. */
void pe_tex_mgr_release(PeTexMgr *m, PeTexHandle h);
void pe_tex_mgr_release_owner(PeTexMgr *m, const char *owner);
void pe_tex_mgr_release_scope(PeTexMgr *m, PeTexScope scope);

/* Host lifecycle transitions (battle start/end, room change, save load, reset, graphics reset). */
void pe_tex_mgr_on_event(PeTexMgr *m, PeTexEvent ev);

/* Temporarily restore original bank-0 VRAM (e.g. while an in-battle menu covers VRAM) and re-upload
 * active bank-0 allocations on resume. Extra-bank allocations are unaffected. */
void pe_tex_mgr_suspend_fallback(PeTexMgr *m);
void pe_tex_mgr_resume_fallback(PeTexMgr *m);

/* Diagnostics: aggregate stats and read-only enumeration of active allocations (no raw addresses). */
void pe_tex_mgr_stats(const PeTexMgr *m, PeTexStats *out);
int pe_tex_mgr_inspect(const PeTexMgr *m, PeTexVisitFn visit, void *user);

#endif
