/* A model on show. See pe_model_stage.h. */
#include <stdlib.h>
#include <string.h>

#include "pe_model_stage.h"
#include "pe_present.h"
#include "pe_preview_graphics.h"

#define PE_SCREEN_W   320
#define PE_SCREEN_H   224
#define PE_TURN_AUTO  10                  /* 4096 a turn: a slow turn by itself */

void pe_stage_init(PeModelStage *s, int slot, uint32_t box_rgb) {
    memset(s, 0, sizeof *s);
    s->slot = slot;
    s->box_rgb = box_rgb;
}

void pe_stage_place(PeModelStage *s, int x, int y, int w, int h) {
    s->x = x;
    s->y = y;
    s->w = w;
    s->h = h;
}

static int pe_same_source(const PeModelSource *a, const PeModelSource *b) {
    return a->kind == b->kind && a->map == b->map && a->actor == b->actor && a->load == b->load && a->user == b->user &&
           (a->folder == b->folder || (a->folder && b->folder && strcmp(a->folder, b->folder) == 0));
}

int pe_stage_show(PeModelStage *s, const PeModelSource *src, int silhouette) {
    const int prev_sil = s->silhouette;
    s->silhouette = silhouette;
    if (!src) {
        if (s->has_source || s->model || prev_sil != silhouette) s->cache_valid = 0;
        s->has_source = 0;
        s->model = NULL;
        return 1;
    }
    if (s->has_source && s->model && pe_same_source(&s->source, src)) {
        if (prev_sil != silhouette) s->cache_valid = 0;
        return 1;
    }
    s->source = *src;
    s->has_source = 1;
    s->yaw = PE_STAGE_FRONT_YAW;
    s->manual = 0;
    s->ticks = 0;
    s->anim = 0;
    s->cache_valid = 0;
    s->model = pe_model_load(src);
    if (s->model && !pe_model_fit(s->model, &s->fit)) s->model = NULL;
    return s->model != NULL;
}

void pe_stage_fullscreen(PeModelStage *s, int on) {
    int next = on != 0;
    if (s->fullscreen != next) { s->fullscreen = next; s->cache_valid = 0; }
}
void pe_stage_turn(PeModelStage *s, int delta) {
    s->manual = 1;
    s->yaw = (s->yaw + delta) & 4095;
    s->cache_valid = 0;
}
void pe_stage_reset_yaw(PeModelStage *s) {
    s->manual = 0;
    s->yaw = PE_STAGE_FRONT_YAW;
    s->cache_valid = 0;
}
void pe_stage_pause(PeModelStage *s, int paused) { s->paused = paused != 0; }

/* The model as the cache holds it now (s->model is only trusted while drawing, which reloads it). */
static const PeModel *pe_stage_model(const PeModelStage *s) {
    return s->model && s->has_source ? pe_model_cached(&s->source) : NULL;
}

int pe_stage_set_anim(PeModelStage *s, int index) {
    const PeModel *m = pe_stage_model(s);
    const int count = m ? pe_model_anim_count(m) : 1;
    const int next = ((index % count) + count) % count;
    if (next != s->anim) {
        s->anim = next;
        s->ticks = 0;
        s->cache_valid = 0;
    }
    return s->anim;
}

int pe_stage_anim(const PeModelStage *s, int *count, int *row_id) {
    const PeModel *m = pe_stage_model(s);
    if (count) *count = m ? pe_model_anim_count(m) : 1;
    if (row_id) *row_id = m ? pe_model_anim_id(m, s->anim) : -1;
    return s->anim;
}

void pe_stage_fullscreen_top(PeModelStage *s, int lines) {
    const int next = lines < 0 ? 0 : lines > PE_SCREEN_H / 2 ? PE_SCREEN_H / 2 : lines;
    if (s->fullscreen_top != next) { s->fullscreen_top = next; s->cache_valid = 0; }
}

static int ensure_rgba(PeModelStage *s, size_t bytes) {
    if (bytes <= s->rgba_cap) return 1;
    {
        uint8_t *nb = realloc(s->rgba, bytes);
        if (!nb) return 0;
        s->rgba = nb;
        s->rgba_cap = bytes;
    }
    return 1;
}

void pe_stage_draw(PeModelStage *s) {
    const int x = s->fullscreen ? 0 : s->x, y = s->fullscreen ? s->fullscreen_top : s->y;
    const int w = s->fullscreen ? PE_SCREEN_W : s->w, h = s->fullscreen ? PE_SCREEN_H - s->fullscreen_top : s->h;
    const int frame = s->ticks / 2;              /* the game animates at 30 frames a second */
    const PePreviewBackend *gpu = pe_preview_backend_get();
    PePreviewGraphicsState gfx;
    PeImage img;
    PeView view;
    int has_model, use_gpu, tw = w, th = h;
    if (w <= 0 || h <= 0 || w > PE_SCREEN_W || h > PE_SCREEN_H) return;
    pe_preview_graphics_get(&gfx);
    if (s->model) s->model = pe_model_load(&s->source);   /* the cache may have moved it; a hit is cheap */
    has_model = s->model != NULL;

    /* Stationary-frame cache: skip render and presenter upload when nothing changed. The CPU
     * presenter pastes its picture every frame by itself; the GPU one is told to. */
    if (s->cache_valid && (s->shown || s->gpu_shown) &&
        s->cache_x == x && s->cache_y == y && s->cache_w == w && s->cache_h == h &&
        s->cache_yaw == s->yaw && s->cache_frame == frame && s->cache_anim == s->anim &&
        s->cache_silhouette == s->silhouette && s->cache_fullscreen == s->fullscreen &&
        s->cache_has_model == has_model && s->cache_gfx_rev == gfx.revision &&
        (!s->gpu_shown || (gpu && gpu->repeat &&
                           gpu->repeat(s->slot, x, y, w, h, (gfx.model_flags & PE_PREVIEW_GFX_FILTERING) != 0)))) {
        ++s->cache_hits;
        if (has_model && !s->paused) {
            if (!s->manual) s->yaw = (s->yaw + PE_TURN_AUTO) & 4095;
            ++s->ticks;
        }
        return;
    }

    use_gpu = gpu && gpu->available && gpu->present && gpu->available() && gfx.effective_scale > 1u;
    if (use_gpu) {
        pe_preview_target_size(w, h, gfx.effective_scale, &tw, &th);
        if (ensure_rgba(s, (size_t)tw * (size_t)th * 4u)) {
            img.w = tw;
            img.h = th;
            img.rgba = s->rgba;
            if (!has_model) {
                memset(s->rgba, 0, (size_t)tw * (size_t)th * 4u);
            } else {
                memset(&view, 0, sizeof view);
                view.w = tw;
                view.h = th;
                view.yaw = s->yaw;
                view.frame = frame;
                view.silhouette = s->silhouette;
                view.silhouette_rgb = 0x080810u;
                view.filtering = (gfx.model_flags & PE_PREVIEW_GFX_FILTERING) != 0;
                view.anim = s->anim;
                view.in_place = 1;
                if (!pe_model_render(s->model, &s->fit, &view, &img)) use_gpu = 0;
            }
            if (use_gpu && gpu->present(s->slot, x, y, w, h, tw, th, s->rgba, s->box_rgb,
                                        (gfx.model_flags & PE_PREVIEW_GFX_FILTERING) != 0)) {
                if (s->shown) { pe_present_hide(s->slot); s->shown = 0; }
                s->gpu_shown = 1;
                s->cache_valid = 1;
                s->cache_x = x; s->cache_y = y; s->cache_w = w; s->cache_h = h;
                s->cache_yaw = s->yaw; s->cache_frame = frame; s->cache_anim = s->anim;
                s->cache_silhouette = s->silhouette; s->cache_fullscreen = s->fullscreen;
                s->cache_has_model = has_model; s->cache_gfx_rev = gfx.revision;
                ++s->renders;
                if (has_model && !s->paused) {
                    if (!s->manual) s->yaw = (s->yaw + PE_TURN_AUTO) & 4095;
                    ++s->ticks;
                }
                return;
            }
        }
        /* GPU path unavailable or failed: fall through cleanly to 1x CPU presenter. */
        if (s->gpu_shown && gpu->hide) { gpu->hide(s->slot); s->gpu_shown = 0; }
    } else if (s->gpu_shown && gpu && gpu->hide) {
        gpu->hide(s->slot);
        s->gpu_shown = 0;
    }

    if (!ensure_rgba(s, (size_t)PE_SCREEN_W * PE_SCREEN_H * 4u)) return;
    img.w = w;
    img.h = h;
    img.rgba = s->rgba;
    if (!has_model) {
        memset(s->rgba, 0, (size_t)w * h * 4);    /* an empty box */
    } else {
        memset(&view, 0, sizeof view);
        view.w = w;
        view.h = h;
        view.yaw = s->yaw;
        view.frame = frame;
        view.silhouette = s->silhouette;
        view.silhouette_rgb = 0x080810u;
        view.filtering = (gfx.model_flags & PE_PREVIEW_GFX_FILTERING) != 0;
        view.anim = s->anim;
        view.in_place = 1;
        if (!pe_model_render(s->model, &s->fit, &view, &img)) return;
    }
    s->shown = pe_present_show(s->slot, x, y, &img, PE_PRESENT_BOX, s->box_rgb) == 0;
    s->cache_valid = s->shown;
    s->cache_x = x; s->cache_y = y; s->cache_w = w; s->cache_h = h;
    s->cache_yaw = s->yaw; s->cache_frame = frame; s->cache_anim = s->anim;
    s->cache_silhouette = s->silhouette; s->cache_fullscreen = s->fullscreen;
    s->cache_has_model = has_model; s->cache_gfx_rev = gfx.revision;
    ++s->renders;
    if (has_model && !s->paused) {
        if (!s->manual) s->yaw = (s->yaw + PE_TURN_AUTO) & 4095;
        ++s->ticks;
    }
}

void pe_stage_hide(PeModelStage *s) {
    const PePreviewBackend *gpu = pe_preview_backend_get();
    if (s->shown) pe_present_hide(s->slot);
    if (s->gpu_shown && gpu && gpu->hide) gpu->hide(s->slot);
    s->shown = 0;
    s->gpu_shown = 0;
    s->has_source = 0;
    s->model = NULL;
    s->anim = 0;
    s->fullscreen = 0;
    s->cache_valid = 0;
}

void pe_stage_free(PeModelStage *s) {
    pe_stage_hide(s);
    free(s->rgba);
    s->rgba = NULL;
    s->rgba_cap = 0;
}
