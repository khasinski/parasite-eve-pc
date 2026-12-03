/* Effective graphics settings snapshot for 3D model previews. See pe_preview_graphics.h. */
#include <string.h>

#include "pe_preview_graphics.h"

static PePreviewGraphicsState s_state = {
    1u,                                                 /* revision */
    0u,                                                 /* device_generation */
    1u,                                                 /* requested_scale */
    1u,                                                 /* effective_scale */
    0u,                                                 /* model_flags */
    PE_PREVIEW_CAP_CPU_FALLBACK | PE_PREVIEW_CAP_CUTOUT_FILTER,
    NULL
};
static const PePreviewBackend *s_backend;
static int s_quality_mode = PE_PREVIEW_QUALITY_AUTO;

static uint32_t clamp_scale(uint32_t s) {
    if (s < 1u) return 1u;
    if (s > 8u) return 8u;
    return s;
}

static int same_reason(const char *a, const char *b) {
    if (a == b) return 1;
    if (!a || !b) return 0;
    return strcmp(a, b) == 0;
}

void pe_preview_graphics_update(const PePreviewGraphicsState *next) {
    PePreviewGraphicsState norm;
    if (!next) return;
    norm = *next;
    norm.requested_scale = clamp_scale(norm.requested_scale);
    norm.effective_scale = clamp_scale(norm.effective_scale);
    if (norm.supported_features == 0u) {
        norm.supported_features = PE_PREVIEW_CAP_CPU_FALLBACK | PE_PREVIEW_CAP_CUTOUT_FILTER;
    }
    /* Classic presentation keeps original 1x sampling and color character. */
    if (norm.model_flags & PE_PREVIEW_GFX_CLASSIC) {
        norm.effective_scale = 1u;
        norm.model_flags &= ~(PE_PREVIEW_GFX_FILTERING | PE_PREVIEW_GFX_ANTIALIASING |
                              PE_PREVIEW_GFX_GEOM_CORRECT);
    }
    if (norm.device_generation == s_state.device_generation &&
        norm.requested_scale == s_state.requested_scale &&
        norm.effective_scale == s_state.effective_scale &&
        norm.model_flags == s_state.model_flags &&
        norm.supported_features == s_state.supported_features &&
        same_reason(norm.fallback_reason, s_state.fallback_reason)) {
        return;
    }
    norm.revision = s_state.revision + 1u;
    if (norm.revision == 0u) norm.revision = 1u;
    s_state = norm;
}

void pe_preview_graphics_get(PePreviewGraphicsState *out) {
    if (!out) return;
    *out = s_state;
    if (s_quality_mode == PE_PREVIEW_QUALITY_1X_CPU) {
        out->effective_scale = 1u;
        out->supported_features &= ~PE_PREVIEW_CAP_GPU_STAGE;
    } else if (s_quality_mode == PE_PREVIEW_QUALITY_2X_MAX && out->effective_scale > 2u) {
        out->effective_scale = 2u;
    } else if (s_quality_mode == PE_PREVIEW_QUALITY_4X_MAX && out->effective_scale > 4u) {
        out->effective_scale = 4u;
    }
}

uint32_t pe_preview_graphics_revision(void) {
    return s_state.revision;
}

void pe_preview_graphics_set_quality_mode(int mode) {
    if (mode < PE_PREVIEW_QUALITY_AUTO || mode > PE_PREVIEW_QUALITY_4X_MAX) {
        mode = PE_PREVIEW_QUALITY_AUTO;
    }
    if (s_quality_mode == mode) return;
    s_quality_mode = mode;
    ++s_state.revision;
    if (s_state.revision == 0u) s_state.revision = 1u;
}

int pe_preview_graphics_get_quality_mode(void) {
    return s_quality_mode;
}

void pe_preview_backend_register(const PePreviewBackend *backend) {
    s_backend = backend;
    if (backend && backend->available && backend->available()) {
        s_state.supported_features |= PE_PREVIEW_CAP_GPU_STAGE;
    } else {
        s_state.supported_features &= ~PE_PREVIEW_CAP_GPU_STAGE;
    }
    ++s_state.revision;
    if (s_state.revision == 0u) s_state.revision = 1u;
}

const PePreviewBackend *pe_preview_backend_get(void) {
    return s_backend;
}

void pe_preview_target_size(int w, int h, uint32_t effective_scale, int *tw, int *th) {
    uint32_t scale = clamp_scale(effective_scale);
    int out_w = w > 0 ? w : 1;
    int out_h = h > 0 ? h : 1;
    while (scale > 1u &&
           (uint64_t)(out_w * (int)scale) * (uint64_t)(out_h * (int)scale) > PE_PREVIEW_MAX_PIXELS) {
        --scale;
    }
    if (tw) *tw = out_w * (int)scale;
    if (th) *th = out_h * (int)scale;
}

void pe_preview_graphics_reset(void) {
    s_state.revision = 1u;
    s_state.device_generation = 0u;
    s_state.requested_scale = 1u;
    s_state.effective_scale = 1u;
    s_state.model_flags = 0u;
    s_state.supported_features = PE_PREVIEW_CAP_CPU_FALLBACK | PE_PREVIEW_CAP_CUTOUT_FILTER;
    s_state.fallback_reason = NULL;
    s_backend = NULL;
    s_quality_mode = PE_PREVIEW_QUALITY_AUTO;
}
