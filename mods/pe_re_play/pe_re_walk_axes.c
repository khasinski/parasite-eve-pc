#include "pe_re_walk_axes.h"

#include <math.h>

/* Six frames centred is a let go, not a stick swept through the middle or a pad's thumb rolled from one
 * button to the next; past 60 degrees from the stick at the cut the player is steering by the new
 * picture; the axes then turn a quarter turn in about a third of a second. */
static const PeReWalkAxesRule s_rule = {.release_frames = 6, .steer_cos = 0.5, .turn = 0.08};

const PeReWalkAxesRule *pe_re_walk_axes_rule(void) { return &s_rule; }

void pe_re_walk_axes_reset(PeReWalkAxes *a) {
    a->held = 0, a->centred = 0, a->cut = 0;
}

static void take_camera(PeReWalkAxes *a, double rx, double rz) {
    a->right_x = rx, a->right_z = rz, a->cut = 0;
}

void pe_re_walk_axes_step(PeReWalkAxes *a, const PeReWalkAxesRule *r, double sx, double sy, double rx, double rz) {
    if (!r) r = &s_rule;
    const double len = hypot(sx, sy);
    if (len <= 0) {
        if (++a->centred >= r->release_frames) a->held = 0, take_camera(a, rx, rz);
        return;
    }
    a->centred = 0;
    if (!a->held) {
        a->held = 1;
        take_camera(a, rx, rz);
        return;
    }
    /* how far the camera on screen is from the axes walked by (signed, radians) */
    const double cross = a->right_x * rz - a->right_z * rx, dot = a->right_x * rx + a->right_z * rz;
    const double off = atan2(cross, dot);
    if (fabs(off) < 1e-6) { a->cut = 0; return; }
    if (!a->cut) {                                         /* a cut under a held stick */
        a->cut = 1, a->cut_x = sx / len, a->cut_y = sy / len;
        return;
    }
    if ((sx * a->cut_x + sy * a->cut_y) / len > r->steer_cos) return;   /* still walking the old way */
    if (fabs(off) <= r->turn) { take_camera(a, rx, rz); return; }
    const double step = off > 0 ? r->turn : -r->turn, c = cos(step), s = sin(step);
    const double nx = a->right_x * c - a->right_z * s, nz = a->right_x * s + a->right_z * c;
    a->right_x = nx, a->right_z = nz;
}
