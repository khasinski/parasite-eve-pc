#ifndef PE_SKIP_H
#define PE_SKIP_H

/* The button of Hold to skip dialogue, shared by what it does: turning pages (pe_dialogue_skip.c)
 * and fast-forwarding the scene around them (pe_scene_forward.c). */
int pe_skip_held(void);   /* the player chose a button and holds it */

#endif
