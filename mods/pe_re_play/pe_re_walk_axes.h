#ifndef PE_RE_WALK_AXES_H
#define PE_RE_WALK_AXES_H

/* Which camera's axes the player's stick walks by, through the room's camera cuts. Game-neutral: any
 * host that turns a stick on screen into a walk in the room gives it the stick and the camera on screen
 * each frame, and walks by the axes it hands back.
 *
 * Fixed cameras make a screen-relative stick turn round at a cut: "up" was into the old picture and is
 * now another way, so the player walks back through the cut and the camera cuts back. So a held stick
 * keeps the axes it walked by before the cut, also while it is steered a little; only once it is let go
 * (centred for `release_frames`) does the camera on screen apply. A stick turned far from where it was
 * at the cut (past `steer_cos`) means the player is now steering by the new picture: the held axes turn
 * to the new camera's, `turn` radians a frame, so the walk bends there and never flips. */

typedef struct {
    int release_frames;     /* frames centred that count as letting go */
    double steer_cos;       /* cos of the turn from the stick at the cut that hands over to the new camera */
    double turn;            /* radians a frame the held axes turn toward the camera on screen */
} PeReWalkAxesRule;

typedef struct {
    int held;               /* a stick held since the axes were taken */
    int centred;            /* frames centred so far */
    int cut;                /* the camera on screen isn't the one walked by */
    double cut_x, cut_y;    /* the stick at the cut, unit, screen axes (y down) */
    double right_x, right_z;/* the camera axes walked by: its right on the floor, unit */
} PeReWalkAxes;

const PeReWalkAxesRule *pe_re_walk_axes_rule(void);

/* One frame: the stick on screen (x right, y down; 0, 0 centred) and the camera on screen's right on the
 * floor (unit). Leaves the axes to walk by in a->right_x, a->right_z. */
void pe_re_walk_axes_step(PeReWalkAxes *a, const PeReWalkAxesRule *r, double stick_x, double stick_y,
                          double cam_right_x, double cam_right_z);

/* Forget the stick (a scene took the player, a door, a battle's start): the next walk takes the camera
 * on screen. */
void pe_re_walk_axes_reset(PeReWalkAxes *a);

#endif
