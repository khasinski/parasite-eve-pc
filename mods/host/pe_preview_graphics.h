#ifndef PE_PREVIEW_GRAPHICS_H
#define PE_PREVIEW_GRAPHICS_H

/* Read-only snapshot of effective host graphics settings for 3D model previews
 * (Wardrobe, Bestiary, Workshop). Published by the boot host whenever graphics
 * settings are applied or the GPU device rebuilds.
 *
 * Viewers consume this through pe_model_stage.c so menu code stays independent
 * of graphics backend internals. Classic presentation clamps effective scale to
 * 1x and disables modern filtering/AA enhancements in previews. */

#include <stdint.h>

/* Bitmask of model-relevant graphics flags (PePreviewGraphicsState.model_flags). */
#define PE_PREVIEW_GFX_FILTERING      (1u << 0)
#define PE_PREVIEW_GFX_ANTIALIASING   (1u << 1)
#define PE_PREVIEW_GFX_GEOM_CORRECT   (1u << 2)
#define PE_PREVIEW_GFX_DYNAMIC_LIGHT  (1u << 3)
#define PE_PREVIEW_GFX_HD_TEXTURES    (1u << 4)
#define PE_PREVIEW_GFX_CLASSIC        (1u << 5)

/* Bitmask of preview renderer capabilities (PePreviewGraphicsState.supported_features). */
#define PE_PREVIEW_CAP_CPU_FALLBACK   (1u << 0)
#define PE_PREVIEW_CAP_CUTOUT_FILTER  (1u << 1)
#define PE_PREVIEW_CAP_GPU_STAGE      (1u << 2)

typedef struct PePreviewGraphicsState {
    uint32_t revision;           /* bumps only when effective preview settings change */
    uint32_t device_generation;  /* bumps when the GPU device/context rebuilds */
    uint32_t requested_scale;    /* requested Picture Detail (1..8) */
    uint32_t effective_scale;    /* active backend scale after Classic/device clamping (1..8) */
    uint32_t model_flags;        /* PE_PREVIEW_GFX_* */
    uint32_t supported_features; /* PE_PREVIEW_CAP_* */
    const char *fallback_reason; /* static diagnostic string, or NULL when nominal */
} PePreviewGraphicsState;

/* Maximum pixel budget for a single high-resolution preview target (4x fullscreen / 8x panel). */
#define PE_PREVIEW_MAX_PIXELS (1280u * 896u)

typedef struct PePreviewBackend {
    int (*available)(void);
    /* Present a high-res RGBA8 preview (tw x th) into logical game rect (x, y, w, h).
     * Returns 1 if presented by the GPU backend, 0 to fall back to the 1x CPU presenter. */
    int (*present)(int slot, int x, int y, int w, int h,
                   int tw, int th, const uint8_t *rgba, uint32_t box_rgb, int linear_filter);
    /* Put the slot's last presented picture into this frame too, unchanged: the game draws two
     * buffers in turn and clears each, so a picture lasts one frame. 1 done, 0 present it again. */
    int (*repeat)(int slot, int x, int y, int w, int h, int linear_filter);
    void (*hide)(int slot);
} PePreviewBackend;

/* Publish new settings from the host. Bumps revision only if effective state changed. */
void pe_preview_graphics_update(const PePreviewGraphicsState *next);

/* Read the current effective snapshot (never fails; defaults to 1x CPU fallback). */
void pe_preview_graphics_get(PePreviewGraphicsState *out);

/* Fast revision check for stage cache invalidation. */
uint32_t pe_preview_graphics_revision(void);

/* Register/query the optional GPU preview backend (NULL = CPU fallback only). */
void pe_preview_backend_register(const PePreviewBackend *backend);
const PePreviewBackend *pe_preview_backend_get(void);

/* Compute bounded high-res render target size (tw, th) for logical (w, h) at effective_scale. */
void pe_preview_target_size(int w, int h, uint32_t effective_scale, int *tw, int *th);

/* User-adjustable preview quality cap (persisted via F1 -> Wardrobe -> Preview quality). */
enum {
    PE_PREVIEW_QUALITY_AUTO   = 0, /* follow game's effective Picture Detail */
    PE_PREVIEW_QUALITY_1X_CPU = 1, /* force 1x CPU presenter (lowest cost) */
    PE_PREVIEW_QUALITY_2X_MAX = 2, /* cap GPU preview at 2x */
    PE_PREVIEW_QUALITY_4X_MAX = 3  /* cap GPU preview at 4x */
};

/* Set/get the user's preview quality preference. Bumps revision when changed. */
void pe_preview_graphics_set_quality_mode(int mode);
int pe_preview_graphics_get_quality_mode(void);

/* Reset to default 1x state and clear backend (for unit tests). */
void pe_preview_graphics_reset(void);

/* Desktop SDL3 GPU backend init (no-op when PsyZ preview GPU hooks are absent). */
void pe_preview_gpu_install(void);

#endif
