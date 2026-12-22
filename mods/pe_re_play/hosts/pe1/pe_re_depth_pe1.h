#ifndef PE_RE_DEPTH_PE1_H
#define PE_RE_DEPTH_PE1_H

/* PE1's side of the shared depth rule (pe_re_depth.h): how PE1's renderer sorts its own models, so
 * RE-Play's masks, props and effects sort among them the same way in the field and in battle. */

#include "../../pe_re_depth.h"

#define PE_RE_PE1_Z_PER_STEP 4        /* a model's face: camera Z / 4 (Render object faces) */
#define PE_RE_PE1_UI_LAST 7           /* steps 0..7: the field's own top layers */
#define PE_RE_PE1_BACKDROP 4095       /* the farthest step: the room picture */

static inline PeReDepth pe_re_depth_pe1(double re_per_pe) {
    return (PeReDepth){re_per_pe, PE_RE_PE1_Z_PER_STEP, PE_RE_PE1_UI_LAST + 1, PE_RE_PE1_BACKDROP - 1};
}

/* PE1's own step for a model face from its corners' camera Z (host units), as its renderer works it
 * out: four corners summed and shifted by 4, three summed, divided by 3 and shifted by 2. */
static inline int pe_re_pe1_quad_step(int z0, int z1, int z2, int z3) { return (z0 + z1 + z2 + z3) >> 4; }
static inline int pe_re_pe1_tri_step(int z0, int z1, int z2) { return (z0 + z1 + z2) / 3 >> 2; }

#endif
