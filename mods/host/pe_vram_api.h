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
 * a refused claim (0) only means the clash can't be told. Main thread only. */

#include <stdint.h>
#include "pe_tex_types.h"

const void *pe_service_get(const char *name, int version);   /* pe_mod_host.h; any host has it */

#define PE_VRAM_SERVICE "game_vram"
#define PE_VRAM_SERVICE_VERSION 1
typedef struct PeVramApi {
    uint32_t struct_size;
    /* A handle, or 0. x, y, w, h in the game's 1024 x 512 texture memory (16-bit units across). The
     * host releases it when its scope ends. */
    uint32_t (*claim)(const char *owner, const char *tag, int x, int y, int w, int h, PeTexScope scope);
    void (*release)(uint32_t handle);                       /* 0 or released: does nothing */
} PeVramApi;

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

#endif
