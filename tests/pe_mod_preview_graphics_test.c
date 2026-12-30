/* Unit tests for PePreviewGraphicsState, stage stationary-pause caching,
 * pause-stops-auto-turn, reset-to-front, and Classic presentation clamping. */
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "pe_model_stage.h"
#include "pe_present.h"
#include "pe_preview_graphics.h"

/* ---- Minimal stubs for standalone stage testing ---- */
static PeModel s_dummy_model;
static int s_render_calls;
static int s_present_calls;
static int s_last_filtering;

const PeModel *pe_model_load(const PeModelSource *src) {
    return src && src->kind ? &s_dummy_model : NULL;
}

const PeModel *pe_model_cached(const PeModelSource *src) { return src && src->kind ? &s_dummy_model : NULL; }
int pe_model_fit(const PeModel *m, PeViewFit *fit) {
    (void)m;
    fit->cx = 0; fit->cz = 0; fit->radius = 10; fit->y0 = -10; fit->y1 = 10;
    return 1;
}

int pe_model_anim_count(const PeModel *m) { (void)m; return 1; }
int pe_model_anim_id(const PeModel *m, int index) { (void)m; (void)index; return 2; }

int pe_model_render(const PeModel *m, const PeViewFit *fit, const PeView *v, PeImage *out) {
    (void)m; (void)fit; (void)out;
    ++s_render_calls;
    s_last_filtering = v->filtering;
    return 1;
}

int pe_present_show(int slot, int x, int y, const PeImage *image, PePresentMode mode, uint32_t box_rgb) {
    (void)slot; (void)x; (void)y; (void)image; (void)mode; (void)box_rgb;
    ++s_present_calls;
    return 0;
}

void pe_present_hide(int slot) { (void)slot; }

static void test_graphics_snapshot_revision_and_classic(void) {
    PePreviewGraphicsState in, out;
    pe_preview_graphics_reset();
    pe_preview_graphics_get(&out);
    assert(out.revision == 1u);
    assert(out.effective_scale == 1u);

    /* Identical update must NOT bump revision */
    in = out;
    pe_preview_graphics_update(&in);
    assert(pe_preview_graphics_revision() == 1u);

    /* Real change bumps revision */
    in.requested_scale = 4u;
    in.effective_scale = 4u;
    in.model_flags = PE_PREVIEW_GFX_FILTERING | PE_PREVIEW_GFX_ANTIALIASING;
    pe_preview_graphics_update(&in);
    pe_preview_graphics_get(&out);
    assert(out.revision == 2u);
    assert(out.effective_scale == 4u);
    assert((out.model_flags & PE_PREVIEW_GFX_FILTERING) != 0);

    /* Classic presentation forces 1x and clears modern filtering/AA/geom flags */
    in.model_flags |= PE_PREVIEW_GFX_CLASSIC;
    pe_preview_graphics_update(&in);
    pe_preview_graphics_get(&out);
    assert(out.revision == 3u);
    assert(out.effective_scale == 1u);
    assert((out.model_flags & PE_PREVIEW_GFX_FILTERING) == 0);
    assert((out.model_flags & PE_PREVIEW_GFX_ANTIALIASING) == 0);
    assert((out.model_flags & PE_PREVIEW_GFX_CLASSIC) != 0);
}

static void test_stage_pause_cache_and_invalidation(void) {
    PeModelStage stage;
    PeModelSource src = {0};
    PePreviewGraphicsState gfx;

    pe_preview_graphics_reset();
    s_render_calls = 0;
    s_present_calls = 0;
    s_last_filtering = -1;

    pe_stage_init(&stage, 0, 0x101828u);
    pe_stage_place(&stage, 160, 20, 128, 128);
    src.kind = PE_MODEL_SKIN;
    src.map = 1;
    assert(pe_stage_show(&stage, &src, 0) == 1);

    /* Pause BEFORE drawing: yaw and ticks must stay completely frozen */
    pe_stage_pause(&stage, 1);
    pe_stage_draw(&stage);
    assert(s_render_calls == 1 && s_present_calls == 1);
    assert(stage.yaw == PE_STAGE_FRONT_YAW);
    assert(stage.ticks == 0);
    assert(s_last_filtering == 0);

    /* Subsequent paused frames with unchanged inputs do ZERO render/present work */
    pe_stage_draw(&stage);
    pe_stage_draw(&stage);
    assert(s_render_calls == 1 && s_present_calls == 1);
    assert(stage.cache_hits == 2u);
    assert(stage.yaw == PE_STAGE_FRONT_YAW);

    /* Manual turn invalidates cache and redraws once */
    pe_stage_turn(&stage, 96);
    pe_stage_draw(&stage);
    assert(s_render_calls == 2 && s_present_calls == 2);
    assert(stage.yaw == ((PE_STAGE_FRONT_YAW + 96) & 4095));

    /* Reset-to-front restores PE_STAGE_FRONT_YAW and invalidates cache */
    pe_stage_reset_yaw(&stage);
    assert(stage.yaw == PE_STAGE_FRONT_YAW && stage.manual == 0);
    pe_stage_draw(&stage);
    assert(s_render_calls == 3 && s_present_calls == 3);

    /* Graphics settings change invalidates cache and passes filtering flag */
    pe_preview_graphics_get(&gfx);
    gfx.requested_scale = 2u;
    gfx.effective_scale = 2u;
    gfx.model_flags = PE_PREVIEW_GFX_FILTERING;
    pe_preview_graphics_update(&gfx);
    pe_stage_draw(&stage);
    assert(s_render_calls == 4 && s_present_calls == 4);
    assert(s_last_filtering == 1);

    /* Unpaused resumes auto-turn and ticks */
    pe_stage_pause(&stage, 0);
    pe_stage_draw(&stage); /* cache hit on current frame, advances yaw/ticks */
    assert(stage.yaw != PE_STAGE_FRONT_YAW);
    assert(stage.ticks == 1);

    pe_stage_free(&stage);
}

static int s_gpu_avail = 1;
static int s_gpu_succeed = 1;
static int s_gpu_present_calls = 0;
static int s_gpu_hide_calls = 0;
static int s_gpu_last_tw = 0, s_gpu_last_th = 0;

static int mock_gpu_available(void) { return s_gpu_avail; }
static int mock_gpu_present(int slot, int x, int y, int w, int h,
                            int tw, int th, const uint8_t *rgba, uint32_t box_rgb, int linear_filter) {
    (void)slot; (void)x; (void)y; (void)w; (void)h; (void)rgba; (void)box_rgb; (void)linear_filter;
    ++s_gpu_present_calls;
    s_gpu_last_tw = tw;
    s_gpu_last_th = th;
    return s_gpu_succeed;
}
static int s_gpu_repeat_calls = 0;
static int mock_gpu_repeat(int slot, int x, int y, int w, int h, int linear_filter) {
    (void)slot; (void)x; (void)y; (void)w; (void)h; (void)linear_filter;
    ++s_gpu_repeat_calls;
    return s_gpu_succeed;
}
static void mock_gpu_hide(int slot) { (void)slot; ++s_gpu_hide_calls; }

static const PePreviewBackend s_mock_gpu = {
    mock_gpu_available, mock_gpu_present, mock_gpu_repeat, mock_gpu_hide
};

static void test_gpu_backend_sizing_and_fallback(void) {
    PeModelStage stage;
    PeModelSource src = {0};
    PePreviewGraphicsState gfx;
    int tw = 0, th = 0;

    /* Target sizing: panel 128x128 @ 4x = 512x512; fullscreen 320x224 @ 8x capped within budget */
    pe_preview_target_size(128, 128, 4u, &tw, &th);
    assert(tw == 512 && th == 512);
    pe_preview_target_size(320, 224, 8u, &tw, &th);
    assert((uint64_t)tw * (uint64_t)th <= PE_PREVIEW_MAX_PIXELS);
    assert(tw == 1280 && th == 896); /* 4x fullscreen exact */

    pe_preview_graphics_reset();
    s_render_calls = 0;
    s_present_calls = 0;
    s_gpu_present_calls = 0;
    s_gpu_hide_calls = 0;
    s_gpu_avail = 1;
    s_gpu_succeed = 1;
    pe_preview_backend_register(&s_mock_gpu);

    pe_preview_graphics_get(&gfx);
    assert((gfx.supported_features & PE_PREVIEW_CAP_GPU_STAGE) != 0);
    gfx.requested_scale = 4u;
    gfx.effective_scale = 4u;
    gfx.model_flags = PE_PREVIEW_GFX_FILTERING;
    pe_preview_graphics_update(&gfx);

    pe_stage_init(&stage, 0, 0x101828u);
    pe_stage_place(&stage, 160, 20, 128, 128);
    src.kind = PE_MODEL_SKIN;
    src.map = 1;
    assert(pe_stage_show(&stage, &src, 0) == 1);
    pe_stage_pause(&stage, 1);

    /* Draws at 512x512 via GPU backend (CPU presenter untouched) */
    pe_stage_draw(&stage);
    assert(s_gpu_present_calls == 1 && s_present_calls == 0);
    assert(s_gpu_last_tw == 512 && s_gpu_last_th == 512);
    assert(stage.gpu_shown == 1 && stage.shown == 0);

    /* A stationary paused frame skips the render and upload, but still puts the picture into
     * its frame: the game's two buffers would otherwise show it every other frame, or never. */
    pe_stage_draw(&stage);
    assert(s_gpu_present_calls == 1 && stage.cache_hits == 1u && s_gpu_repeat_calls == 1);
    pe_stage_draw(&stage);
    assert(s_gpu_present_calls == 1 && stage.cache_hits == 2u && s_gpu_repeat_calls == 2);

    /* Simulated GPU allocation failure falls back cleanly to 1x CPU presenter */
    s_gpu_succeed = 0;
    pe_stage_turn(&stage, 64);
    pe_stage_draw(&stage);
    assert(s_gpu_present_calls == 2);
    assert(s_gpu_hide_calls == 1);
    assert(s_present_calls == 1);
    assert(stage.gpu_shown == 0 && stage.shown == 1);

    /* Restore GPU, draw, then hide must notify GPU hide */
    s_gpu_succeed = 1;
    pe_stage_turn(&stage, 64);
    pe_stage_draw(&stage);
    assert(stage.gpu_shown == 1);

    /* User caps Preview quality to 2x max -> target drops to 256x256 */
    pe_preview_graphics_set_quality_mode(PE_PREVIEW_QUALITY_2X_MAX);
    pe_stage_draw(&stage);
    assert(s_gpu_last_tw == 256 && s_gpu_last_th == 256);

    /* User switches Preview quality to 1x CPU -> cleanly hides GPU & uses CPU presenter */
    pe_preview_graphics_set_quality_mode(PE_PREVIEW_QUALITY_1X_CPU);
    pe_stage_draw(&stage);
    assert(stage.gpu_shown == 0 && stage.shown == 1);
    assert(s_gpu_hide_calls == 2);

    pe_stage_hide(&stage);
    pe_stage_free(&stage);
}

int main(void) {
    test_graphics_snapshot_revision_and_classic();
    test_stage_pause_cache_and_invalidation();
    test_gpu_backend_sizing_and_fallback();
    printf("pe_mod_preview_graphics_test: all tests passed!\n");
    return 0;
}
