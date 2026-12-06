#ifndef PE_MODEL_STAGE_H
#define PE_MODEL_STAGE_H

/* A model on show: what a screen uses to put a turning 3D model somewhere on the game screen (the
 * Bestiary, the Wardrobe, test pages). It loads the model (pe_model.h), fits it once, turns it
 * (slowly by itself until turned by hand), plays its idle animation (pausable), draws it
 * (pe_model_view.h) and hands the picture to the image presenter (pe_present.h), each frame.
 * Full screen draws it over the whole game screen instead of its box. One stage per presenter slot. */

/* Authored models face the viewer at this yaw (4096 units per turn). */
#define PE_STAGE_FRONT_YAW 3072

#include <stdint.h>
#include "pe_model_view.h"
#include "pe_services.h"

typedef struct PeModelStage {
    int slot;                     /* presenter slot (0 .. PE_PRESENT_SLOTS - 1) */
    uint32_t box_rgb;             /* the background */
    int x, y, w, h;               /* its box on the game screen */
    int fullscreen, paused, manual, silhouette;
    int yaw, ticks;
    int anim;                     /* which of the model's animations plays (0 = the idle) */
    int fullscreen_top;           /* full screen starts this many lines down (0: the whole screen) */
    int has_source, shown;
    PeModelSource source;
    const PeModel *model;
    PeViewFit fit;
    uint8_t *rgba;                /* the picture (reusable, grown on demand for high-res GPU targets) */
    size_t rgba_cap;              /* allocated bytes in rgba */
    int gpu_shown;                /* nonzero while the optional GPU preview backend owns this slot */
    int cache_valid;              /* last rendered frame matches current inputs */
    int cache_x, cache_y, cache_w, cache_h;
    int cache_yaw, cache_frame, cache_silhouette, cache_fullscreen, cache_has_model, cache_anim;
    uint32_t cache_gfx_rev;       /* PePreviewGraphicsState.revision when last drawn */
    uint32_t renders, cache_hits; /* lightweight diagnostics */
} PeModelStage;

void pe_stage_init(PeModelStage *s, int slot, uint32_t box_rgb);
void pe_stage_place(PeModelStage *s, int x, int y, int w, int h);       /* game coordinates */
/* What to show: a model source (NULL: an empty box), drawn as a silhouette or not. A new model starts
 * facing front, turning by itself; showing the same one again keeps its turn. 0 if it didn't load
 * (the box shows empty). */
int pe_stage_show(PeModelStage *s, const PeModelSource *src, int silhouette);
void pe_stage_fullscreen(PeModelStage *s, int on);
void pe_stage_turn(PeModelStage *s, int delta);                         /* by hand: 4096 a turn */
void pe_stage_reset_yaw(PeModelStage *s);                               /* back to front & auto-turn */
void pe_stage_pause(PeModelStage *s, int paused);
/* The animation to play: an index into the model's animations (pe_model_anim_count), wrapping at
 * both ends; it starts again from its first frame. A new model starts on 0, the idle. Returns the
 * index now playing. pe_stage_anim says which it is, of how many, and its game row id (-1: none). */
int pe_stage_set_anim(PeModelStage *s, int index);
int pe_stage_anim(const PeModelStage *s, int *count, int *row_id);
/* Full screen below the top `lines` of the game screen (a title bar stays visible); 0 = all of it. */
void pe_stage_fullscreen_top(PeModelStage *s, int lines);
void pe_stage_draw(PeModelStage *s);                                    /* once a frame */
void pe_stage_hide(PeModelStage *s);                                    /* and forget the model */
void pe_stage_free(PeModelStage *s);

#endif
