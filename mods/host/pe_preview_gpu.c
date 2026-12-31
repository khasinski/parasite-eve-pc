/* Optional SDL3 GPU high-resolution preview backend for pe_model_stage.c.
 *
 * When built against a PsyZ revision that provides PSYZ_HAS_PREVIEW_GPU_HOOKS
 * (Psyz_BlitToScaledVram_SDL3GPU / Psyz_PreviewRender_SDL3GPU / Psyz_GetGameViewport_SDL3GPU),
 * this backend uploads high-resolution RGBA8 preview targets to a reusable SDL_GPUTexture
 * and blits them directly into PsyZ's active scaled VRAM draw buffer so PS1 menu cursors,
 * help text, and Yes/No confirmation dialogs naturally layer on top at full Picture Detail
 * sharpness.
 *
 * When built against an older PsyZ without PSYZ_HAS_PREVIEW_GPU_HOOKS (or on non-GPU
 * targets), pe_preview_gpu_install() is a clean no-op and pe_model_stage.c automatically
 * uses the 1x CPU presenter fallback. */
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "pe_preview_graphics.h"
#include "pe_present.h"

#if !defined(PE_PS5) || defined(PE_PS5_GPU_NATIVE)
#include <SDL3/SDL.h>
#include <psyz/overlay.h>
#include <psyz/overlay_sdl3_gpu.h>
#include <psyz/video.h>
#endif

#if defined(PSYZ_HAS_PREVIEW_GPU_HOOKS) && (!defined(PE_PS5) || defined(PE_PS5_GPU_NATIVE))
#include "pe1/draw_buffers.h"
#include "pe1/display_env.h"

typedef struct PeGpuPreviewSlot {
    SDL_GPUTexture *tex;
    SDL_GPUTransferBuffer *xfer;
    int tex_w, tex_h;
    size_t xfer_cap;
    int active;
} PeGpuPreviewSlot;

static SDL_GPUDevice *s_device;
static PeGpuPreviewSlot s_slots[PE_PRESENT_SLOTS];
static PsyzOverlayInitCB_SDL3GPU s_prev_init;
static PsyzOverlayDestroyCB s_prev_destroy;

static void release_slot(PeGpuPreviewSlot *sl) {
    if (s_device) {
        if (sl->tex) SDL_ReleaseGPUTexture(s_device, sl->tex);
        if (sl->xfer) SDL_ReleaseGPUTransferBuffer(s_device, sl->xfer);
    }
    memset(sl, 0, sizeof *sl);
}

static void on_gpu_init(SDL_Window *window, SDL_GPUDevice *device) {
    int i;
    if (s_prev_init) s_prev_init(window, device);
    if (s_device != device) {
        for (i = 0; i < PE_PRESENT_SLOTS; ++i) release_slot(&s_slots[i]);
        s_device = device;
    }
}

static void on_gpu_destroy(void) {
    int i;
    for (i = 0; i < PE_PRESENT_SLOTS; ++i) release_slot(&s_slots[i]);
    s_device = NULL;
    if (s_prev_destroy) s_prev_destroy();
}

static int gpu_available(void) {
    return s_device != NULL && !Psyz_GpuFailed();
}

static int ensure_slot_resources(PeGpuPreviewSlot *sl, int tw, int th) {
    size_t bytes = (size_t)tw * (size_t)th * 4u;
    if (!s_device || tw <= 0 || th <= 0) return 0;
    if (!sl->tex || sl->tex_w != tw || sl->tex_h != th) {
        SDL_GPUTextureCreateInfo ti;
        SDL_zero(ti);
        ti.type = SDL_GPU_TEXTURETYPE_2D;
        ti.format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
        ti.usage = SDL_GPU_TEXTUREUSAGE_SAMPLER;
        ti.width = (Uint32)tw;
        ti.height = (Uint32)th;
        ti.layer_count_or_depth = 1;
        ti.num_levels = 1;
        SDL_GPUTexture *nt = SDL_CreateGPUTexture(s_device, &ti);
        if (!nt) return 0;
        if (sl->tex) SDL_ReleaseGPUTexture(s_device, sl->tex);
        sl->tex = nt;
        sl->tex_w = tw;
        sl->tex_h = th;
    }
    if (!sl->xfer || sl->xfer_cap < bytes) {
        SDL_GPUTransferBufferCreateInfo bi;
        SDL_zero(bi);
        bi.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD;
        bi.size = (Uint32)bytes;
        SDL_GPUTransferBuffer *nb = SDL_CreateGPUTransferBuffer(s_device, &bi);
        if (!nb) return 0;
        if (sl->xfer) SDL_ReleaseGPUTransferBuffer(s_device, sl->xfer);
        sl->xfer = nb;
        sl->xfer_cap = bytes;
    }
    return 1;
}

/* Into the buffer the game is about to draw this frame, under its menus. */
static int blit_slot(const PeGpuPreviewSlot *sl, int x, int y, int w, int h, int linear_filter) {
    const int vram_y = g_RenderDrawEnvArray[g_ActiveDrawSlot].clip.y + y;   /* its band: 0 or 224 */
    const int frame_w = g_RenderDrawEnvArray[g_ActiveDrawSlot].clip.w, wide = Psyz_VideoGetWidescreen();
    const int left = pe_present_column(x, frame_w, wide), right = pe_present_column(x + w, frame_w, wide);
    if (wide && x <= 0 && x + w >= frame_w) {   /* the full view: its edges go on to the sides of the screen */
        if (!Psyz_BlitToScaledVram_SDL3GPU(sl->tex, 0, 0, 1, sl->tex_h, 0, vram_y, left, h, false) ||
            !Psyz_BlitToScaledVram_SDL3GPU(sl->tex, sl->tex_w - 1, 0, 1, sl->tex_h, right, vram_y, frame_w - right, h, false))
            return 0;
    }
    return Psyz_BlitToScaledVram_SDL3GPU(sl->tex, 0, 0, sl->tex_w, sl->tex_h, left, vram_y, right - left, h, linear_filter != 0);
}

static int gpu_present(int slot, int x, int y, int w, int h,
                       int tw, int th, const uint8_t *rgba, uint32_t box_rgb, int linear_filter) {
    PeGpuPreviewSlot *sl;
    uint8_t *dst;
    const unsigned br = (box_rgb >> 16) & 255u, bg = (box_rgb >> 8) & 255u, bb = box_rgb & 255u;
    size_t i, count;
    SDL_GPUCommandBuffer *cmd;
    SDL_GPUCopyPass *copy;
    SDL_GPUTextureTransferInfo src_info;
    SDL_GPUTextureRegion dst_reg;

    if (!gpu_available() || slot < 0 || slot >= PE_PRESENT_SLOTS || !rgba) return 0;
    sl = &s_slots[slot];
    if (!ensure_slot_resources(sl, tw, th)) return 0;

    dst = (uint8_t *)SDL_MapGPUTransferBuffer(s_device, sl->xfer, true);
    if (!dst) return 0;
    count = (size_t)tw * (size_t)th;
    for (i = 0; i < count; ++i) {
        const uint8_t *p = rgba + 4 * i;
        const unsigned a = p[3];
        dst[4 * i + 0] = (uint8_t)((p[0] * a + br * (255u - a)) / 255u);
        dst[4 * i + 1] = (uint8_t)((p[1] * a + bg * (255u - a)) / 255u);
        dst[4 * i + 2] = (uint8_t)((p[2] * a + bb * (255u - a)) / 255u);
        dst[4 * i + 3] = 255u;
    }
    SDL_UnmapGPUTransferBuffer(s_device, sl->xfer);

    cmd = SDL_AcquireGPUCommandBuffer(s_device);
    if (!cmd) return 0;
    copy = SDL_BeginGPUCopyPass(cmd);
    SDL_zero(src_info);
    src_info.transfer_buffer = sl->xfer;
    src_info.pixels_per_row = (Uint32)tw;
    src_info.rows_per_layer = (Uint32)th;
    SDL_zero(dst_reg);
    dst_reg.texture = sl->tex;
    dst_reg.w = (Uint32)tw;
    dst_reg.h = (Uint32)th;
    dst_reg.d = 1;
    SDL_UploadToGPUTexture(copy, &src_info, &dst_reg, true);
    SDL_EndGPUCopyPass(copy);
    if (!SDL_SubmitGPUCommandBuffer(cmd)) return 0;

    if (!blit_slot(sl, x, y, w, h, linear_filter)) return 0;
    sl->active = 1;
    return 1;
}

static int gpu_repeat(int slot, int x, int y, int w, int h, int linear_filter) {
    if (!gpu_available() || slot < 0 || slot >= PE_PRESENT_SLOTS) return 0;
    if (!s_slots[slot].active || !s_slots[slot].tex) return 0;   /* hidden, or the device was lost */
    return blit_slot(&s_slots[slot], x, y, w, h, linear_filter);
}

static void gpu_hide(int slot) {
    if (slot >= 0 && slot < PE_PRESENT_SLOTS) {
        s_slots[slot].active = 0;
    }
}

static const PePreviewBackend s_gpu_backend = {
    gpu_available,
    gpu_present,
    gpu_repeat,
    gpu_hide
};

void pe_preview_gpu_install(void) {
    s_prev_init = Psyz_OverlayInit_SDL3GPU(on_gpu_init);
    s_prev_destroy = Psyz_OverlayDestroyCB(on_gpu_destroy);
    pe_preview_backend_register(&s_gpu_backend);
}

#else

void pe_preview_gpu_install(void) {
    /* PsyZ preview GPU hooks not present in this build; CPU fallback remains active. */
}

#endif
