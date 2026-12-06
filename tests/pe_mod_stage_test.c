/* Model stage, with the model and the presenter stubbed: box and full-screen placement, the slow turn
 * that stops once turned by hand, pause, the same model keeping its turn, an empty box, hide, and the
 * animation index (wraps, restarts the animation, redraws, a new model starts at the idle). */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "pe_model_stage.h"
#include "pe_present.h"

static PeModel s_model;
static int s_loads, s_renders, s_last_anim, s_last_in_place, s_last_yaw, s_last_frame, s_shows, s_hides, s_sx, s_sy, s_sw, s_sh, s_silhouette;
static uint8_t s_first_alpha;

const PeModel *pe_model_load(const PeModelSource *src) { ++s_loads; return src && src->map ? &s_model : NULL; }
const PeModel *pe_model_cached(const PeModelSource *src) { return src && src->map ? &s_model : NULL; }   /* no load */
int pe_model_fit(const PeModel *m, PeViewFit *fit) { (void)m; memset(fit, 0, sizeof *fit); fit->radius = 1; fit->y1 = 1; return 1; }
int pe_model_anim_count(const PeModel *m) { (void)m; return 3; }
int pe_model_anim_id(const PeModel *m, int index) { (void)m; return index == 0 ? 2 : 10 + index; }
int pe_model_render(const PeModel *m, const PeViewFit *fit, const PeView *v, PeImage *out) {
    (void)m; (void)fit;
    ++s_renders; s_last_anim = v->anim; s_last_in_place = v->in_place;
    s_last_yaw = v->yaw; s_last_frame = v->frame; s_silhouette = v->silhouette;
    out->rgba[3] = 255;
    return 1;
}
int pe_present_show(int slot, int x, int y, const PeImage *img, PePresentMode mode, uint32_t rgb) {
    (void)slot; (void)mode; (void)rgb;
    ++s_shows; s_sx = x; s_sy = y; s_sw = img->w; s_sh = img->h; s_first_alpha = img->rgba[3];
    return 0;
}
void pe_present_hide(int slot) { (void)slot; ++s_hides; }

int main(void) {
    PeModelStage s;
    PeModelSource rat = {PE_MODEL_ROOM, 5, 12, NULL, NULL, NULL}, parrot = {PE_MODEL_ROOM, 7, 14, NULL, NULL, NULL};
    int i, yaw;
    pe_stage_init(&s, 2, 0x101828);
    pe_stage_place(&s, 160, 30, 120, 96);
    assert(pe_stage_show(&s, &rat, 0));
    pe_stage_draw(&s);
    assert(s_sx == 160 && s_sy == 30 && s_sw == 120 && s_sh == 96 && s_first_alpha == 255);
    for (i = 0; i < 9; ++i) pe_stage_draw(&s);
    assert(s_last_yaw > 0 && s_last_frame > 0);                    /* turns and animates by itself */

    pe_stage_fullscreen(&s, 1);                                    /* over the whole game screen */
    pe_stage_draw(&s);
    assert(s_sx == 0 && s_sy == 0 && s_sw == 320 && s_sh == 224);
    pe_stage_fullscreen_top(&s, 24);                               /* under a title bar */
    pe_stage_draw(&s);
    assert(s_sx == 0 && s_sy == 24 && s_sw == 320 && s_sh == 200);
    pe_stage_fullscreen_top(&s, 0);
    pe_stage_fullscreen(&s, 0);

    {                                                              /* the animation index */
        int count = 0, row = 0, renders;
        assert(pe_stage_anim(&s, &count, &row) == 0 && count == 3 && row == 2);
        pe_stage_draw(&s); assert(s_last_anim == 0 && s_last_in_place == 1);
        assert(pe_stage_set_anim(&s, 1) == 1);
        assert(s.ticks == 0);                                      /* starts from its first frame */
        renders = s_renders;
        pe_stage_draw(&s);
        assert(s_renders == renders + 1 && s_last_anim == 1 && s_last_frame == 0);
        assert(pe_stage_anim(&s, NULL, &row) == 1 && row == 11);
        assert(pe_stage_set_anim(&s, 3) == 0);                     /* wraps both ways */
        assert(pe_stage_set_anim(&s, -1) == 2);
        pe_stage_pause(&s, 1);                                     /* paused: the same index draws nothing new */
        pe_stage_draw(&s); renders = s_renders;
        assert(pe_stage_set_anim(&s, 2) == 2);
        pe_stage_draw(&s); assert(s_renders == renders);
        pe_stage_set_anim(&s, 1);                                  /* paused: a new index still redraws */
        pe_stage_draw(&s); assert(s_renders == renders + 1 && s_last_anim == 1);
        pe_stage_pause(&s, 0);
    }

    pe_stage_turn(&s, 512);                                        /* by hand: no more turning by itself */
    pe_stage_draw(&s); yaw = s_last_yaw;
    pe_stage_draw(&s);
    assert(s_last_yaw == yaw);

    pe_stage_pause(&s, 1);                                         /* paused: the frame holds */
    pe_stage_draw(&s); i = s_last_frame;
    pe_stage_draw(&s);
    assert(s_last_frame == i);
    pe_stage_pause(&s, 0);

    i = s_loads;
    assert(pe_stage_show(&s, &rat, 1));                            /* the same model: keeps its turn */
    pe_stage_draw(&s);
    assert(s_last_yaw == yaw && s_silhouette == 1);
    assert(pe_stage_show(&s, &parrot, 0));                         /* a new one: faces front again */
    pe_stage_draw(&s);
    assert(s_last_yaw == PE_STAGE_FRONT_YAW && s_last_anim == 0); /* and starts at the idle */
    (void)i;

    assert(pe_stage_show(&s, NULL, 0));                            /* nothing: an empty box */
    pe_stage_draw(&s);
    assert(s_first_alpha == 0 && s_sw == 120);

    pe_stage_hide(&s);
    assert(s_hides == 1 && !s.fullscreen && s.anim == 0);
    pe_stage_free(&s);
    puts("Stage checks passed: box and full screen, turning by itself and by hand, pause, same model, empty box, hide, animation index, top margin.");
    return 0;
}
