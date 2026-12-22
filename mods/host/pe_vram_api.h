#ifndef PE_VRAM_API_H
#define PE_VRAM_API_H

/* The "game_vram" service: say which part of the game's own texture memory a mod writes over.
 *
 * A mod's model textures belong in the "texture_memory" service (pe_tex_api.h), beside the game's,
 * where nothing clashes. Some mods still have to write into the game's own memory, such as a room
 * picture the game's renderer draws from. Such a mod claims the part first and releases it when it
 * puts the game's pixels back. The host then tells the log once when the game loads an image onto
 * that part, or when the claim covers an image the game loaded during the current battle, and
 * keeps a map of what the game loaded in each battle. Claiming moves nothing and refuses nothing:
 * a refused claim (0) only means the clash can't be told. Main thread only.
 *
 * Every mod upload into game texture memory goes through a claim (mod-vram-writes checks the
 * sources): a hold for the mod's own pixels, a patch where the mod edits the game's own image in
 * place each time the game loads it (a font page), so the game loading there is no clash. Two mods'
 * claims that meet are told too. The PeVramHold helpers below claim once and again after the scope
 * ended, so a writer calls pe_vram_hold before each upload. A write to the frame being shown is not
 * texture memory: it carries a "vram: frame" note instead. */

#include <stddef.h>
#include <stdint.h>
#include "pe_tex_types.h"

const void *pe_service_get(const char *name, int version);   /* pe_mod_host.h; any host has it */

#define PE_VRAM_SERVICE "game_vram"
#define PE_VRAM_SERVICE_VERSION 1

#define PE_VRAM_HOLD 0    /* the mod's own pixels: the game loading there is a clash */
#define PE_VRAM_PATCH 1   /* the mod edits the game's image there in place: the game loading it is not */
typedef struct PeVramApi {
    uint32_t struct_size;
    /* A handle, or 0. x, y, w, h in the game's 1024 x 512 texture memory (16-bit units across). The
     * host releases it when its scope ends. */
    uint32_t (*claim)(const char *owner, const char *tag, int x, int y, int w, int h, PeTexScope scope);
    void (*release)(uint32_t handle);                       /* 0 or released: does nothing */
    /* Added later (check struct_size): a claim of a kind, and whether a claim still lives. */
    uint32_t (*claim_as)(const char *owner, const char *tag, int x, int y, int w, int h, PeTexScope scope, int kind);
    int (*live)(uint32_t handle);
} PeVramApi;

#define PE_VRAM_API_HAS(api, field) ((api) && (api)->struct_size >= offsetof(PeVramApi, field) + sizeof((api)->field) && (api)->field)

static inline const PeVramApi *pe_vram_api(void) {
    return (const PeVramApi *)pe_service_get(PE_VRAM_SERVICE, PE_VRAM_SERVICE_VERSION);
}

/* Claim with no service: 0. */
static inline uint32_t pe_vram_claim(const char *owner, const char *tag, int x, int y, int w, int h, PeTexScope scope) {
    const PeVramApi *api = pe_vram_api();
    return api && api->struct_size >= sizeof *api ? api->claim(owner, tag, x, y, w, h, scope) : 0;
}
static inline void pe_vram_release(uint32_t *handle) {
    const PeVramApi *api = pe_vram_api();
    if (*handle && api && api->struct_size >= sizeof *api) api->release(*handle);
    *handle = 0;
}

/* A part a mod writes over, held across its uploads. Zero it to start. */
typedef struct PeVramHold { uint32_t handle; int x, y, w, h; } PeVramHold;

/* Before an upload at x, y, w, h: claims it unless this hold already has that part and it lives.
 * With an older host: a plain claim (a hold). */
static inline void pe_vram_hold(PeVramHold *h, const char *owner, const char *tag, int x, int y, int w, int h_,
                                PeTexScope scope, int kind) {
    const PeVramApi *api = pe_vram_api();
    if (!api || api->struct_size < offsetof(PeVramApi, release) + sizeof api->release) return;
    if (h->handle && h->x == x && h->y == y && h->w == w && h->h == h_ &&
        (!PE_VRAM_API_HAS(api, live) || api->live(h->handle)))
        return;
    if (h->handle) api->release(h->handle);
    h->handle = PE_VRAM_API_HAS(api, claim_as) ? api->claim_as(owner, tag, x, y, w, h_, scope, kind)
                                               : api->claim(owner, tag, x, y, w, h_, scope);
    h->x = x, h->y = y, h->w = w, h->h = h_;
}
/* The game's own pixels are back, or the mod stopped writing there. */
static inline void pe_vram_unhold(PeVramHold *h) {
    pe_vram_release(&h->handle);
    h->x = h->y = h->w = h->h = 0;
}

#endif
