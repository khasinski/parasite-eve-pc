#ifndef PE_TEX_API_H
#define PE_TEX_API_H

/* The "texture_memory" service: room for a mod's model textures, beside the game's own.
 * docs/MOD_API.md has a walk-through. Most mods only need a PeTexHold and the functions on it:
 *
 *     static PeTexHold s_skin;
 *
 *     if (!pe_tex_held(&s_skin) && !pe_tex_hold(&s_skin, &request)) {
 *         ...keep the game's own art; pe_tex_why_not() says why, for the log
 *     }
 *     page = pe_tex_face_page(&s_skin.at, page, 0);       point each face at it
 *
 * The host takes the texture back at the end of its scope. Nothing is called when it does: ask
 * pe_tex_held() before drawing with it, and hold it again if it is gone. Main thread only. */

#include <stddef.h>
#include "pe_tex_types.h"

const void *pe_service_get(const char *name, int version);   /* pe_mod_host.h; any host has it */

#define PE_TEX_SERVICE "texture_memory"
#define PE_TEX_SERVICE_VERSION 1
typedef struct PeTexApi {
    uint32_t struct_size;
    /* The handle, or PE_TEX_INVALID: nothing was taken and nobody else's texture was touched. `out`
     * gets the place (may be NULL: ask `get`). */
    PeTexHandle (*alloc)(const PeTexRequest *req, PeTexPlacement *out);
    int (*get)(PeTexHandle handle, PeTexPlacement *out);    /* 0; -1: it has been released (`out` may be NULL) */
    void (*release)(PeTexHandle handle);                    /* released already, or PE_TEX_INVALID: does nothing */
    void (*stats)(PeTexStats *out);
    /* An HD picture for part of a held texture: 1 kept, 0 not now (no room, or a renderer without them),
     * -1 a mistake in the request. It goes with the texture. Faces wholly inside the part show it when
     * the internal resolution is above 1x; else, and where a texel is transparent, the
     * texture itself. A NULL `hd` lets go of all the texture's pictures: 1, or 0 when there never are any. */
    int (*hd)(PeTexHandle handle, const PeTexHd *hd);
    /* How many of a texture's HD pictures are there. Fewer than were kept: the renderer started again. */
    int (*hd_count)(PeTexHandle handle);
} PeTexApi;

static inline const PeTexApi *pe_tex_api(void) {
    return (const PeTexApi *)pe_service_get(PE_TEX_SERVICE, PE_TEX_SERVICE_VERSION);
}

/* A texture a mod holds, or doesn't. All zeroes: none. */
typedef struct PeTexHold {
    PeTexHandle handle;                                     /* may be one that has been released */
    PeTexPlacement at;                                      /* where it is, while held */
} PeTexHold;

/* 1 while the texture is there. */
static inline int pe_tex_held(const PeTexHold *hold) {
    const PeTexApi *api = hold->handle ? pe_tex_api() : NULL;
    return api && api->get(hold->handle, NULL) == 0;
}

static inline void pe_tex_drop(PeTexHold *hold) {
    const PeTexApi *api = hold->handle ? pe_tex_api() : NULL;
    if (api) api->release(hold->handle);
    hold->handle = PE_TEX_INVALID;
}

/* 1 with the texture loaded and hold->at its place. What it held before is released first. */
static inline int pe_tex_hold(PeTexHold *hold, const PeTexRequest *req) {
    const PeTexApi *api = pe_tex_api();
    pe_tex_drop(hold);
    hold->at = (PeTexPlacement){.struct_size = sizeof hold->at};
    if (api) hold->handle = api->alloc(req, &hold->at);
    return hold->handle != PE_TEX_INVALID;
}

/* Several that are only any use together: all of them, or 0 and none. */
static inline int pe_tex_hold_all(PeTexHold *holds, const PeTexRequest *reqs, int count) {
    for (int i = 0; i < count; ++i) pe_tex_drop(&holds[i]);
    for (int i = 0; i < count; ++i)
        if (!pe_tex_hold(&holds[i], &reqs[i])) {
            while (i-- > 0) pe_tex_drop(&holds[i]);
            return 0;
        }
    return 1;
}

/* The service's hd and hd_count for a hold; an older host has none, and answers 0. */
static inline int pe_tex_hd(const PeTexHold *hold, const PeTexHd *hd) {
    const PeTexApi *api = hold->handle ? pe_tex_api() : NULL;
    return api && api->struct_size >= offsetof(PeTexApi, hd) + sizeof api->hd && api->hd ? api->hd(hold->handle, hd) : 0;
}
static inline int pe_tex_hd_count(const PeTexHold *hold) {
    const PeTexApi *api = hold->handle ? pe_tex_api() : NULL;
    return api && api->struct_size >= offsetof(PeTexApi, hd_count) + sizeof api->hd_count && api->hd_count
               ? api->hd_count(hold->handle) : 0;
}

/* Why a request was refused, in a few words for the mod's own log. The host logs the details. */
static inline const char *pe_tex_why_not(void) {
    const PeTexApi *api = pe_tex_api();
    PeTexStats st = {.struct_size = sizeof st};
    if (!api) return "no texture manager";
    api->stats(&st);
    return st.banks ? "no room in the extra texture pages" : "this build has no extra texture pages";
}

#endif
