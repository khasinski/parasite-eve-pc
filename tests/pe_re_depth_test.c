/* The shared depth rule (mods/pe_re_play/pe_re_depth.h) against PE1's own: a room's foreground mask and
 * Aya's model, both at known camera depths, land on the right sides of each other in PE1's ordering
 * table, at every room scale, so she passes behind a foreground object and in front of it as the room
 * says. Smaller steps draw later (nearer). */
#include <assert.h>
#include <stdio.h>
#include "hosts/pe1/pe_re_depth_pe1.h"

/* Aya's face at camera depth z_re (RE units), as PE1 sees it: host units at each corner, a little apart. */
static int aya_quad_step(double z_re, double re_per_pe) {
    const int z = (int)(z_re / re_per_pe);
    return pe_re_pe1_quad_step(z - 3, z + 1, z + 2, z);
}
static int aya_tri_step(double z_re, double re_per_pe) {
    const int z = (int)(z_re / re_per_pe);
    return pe_re_pe1_tri_step(z - 2, z + 1, z + 1);
}

static void test_mask_against_aya(void) {
    static const double scales[] = {1, 1.5, 3, 7.25, 16, 40};
    for (unsigned s = 0; s < sizeof scales / sizeof *scales; s++) {
        const double k = scales[s];
        const PeReDepth d = pe_re_depth_pe1(k);
        for (unsigned stored = 40; stored < 4000; stored += 37) {
            const int mask = pe_re_depth_mask_step(&d, stored, PE_RE_MASK_UNIT_RE2);
            const double z = (double)stored * PE_RE_MASK_UNIT_RE2;      /* the mask's camera depth */
            if (mask < 0 || mask == d.first) continue;                  /* behind the backdrop, or clamped near */
            /* two steps' worth either side: well behind it, well in front of it */
            const double gap = 2.0 * PE_RE_PE1_Z_PER_STEP * k + 8 * k;
            if (z - gap > 0) {
                assert(aya_quad_step(z - gap, k) < mask);
                assert(aya_tri_step(z - gap, k) < mask);
            }
            if (pe_re_depth_at(&d, z + gap) < PE_RE_PE1_BACKDROP) {
                assert(aya_quad_step(z + gap, k) > mask);
                assert(aya_tri_step(z + gap, k) > mask);
            }
            /* at the same depth they share a step or sit next to each other, never further apart */
            const int same = aya_quad_step(z, k) - mask;
            assert(same >= -1 && same <= 1);
        }
    }
}

static void test_edges(void) {
    const PeReDepth d = pe_re_depth_pe1(3);
    assert(d.first == 8 && d.last == 4094);
    assert(pe_re_depth_mask_step(&d, 0, PE_RE_MASK_UNIT_RE2) == 8);              /* never in the field's top layers */
    assert(pe_re_depth_mask_step(&d, 1, PE_RE_MASK_UNIT_RE2) == 8);
    /* 4094 steps at scale 3: 4094 * 4 * 3 RE units = 1535.25 stored */
    assert(pe_re_depth_mask_step(&d, 1535, PE_RE_MASK_UNIT_RE2) == 4093);
    assert(pe_re_depth_mask_step(&d, 1536, PE_RE_MASK_UNIT_RE2) == -1);         /* the backdrop's step: not drawn */
    assert(pe_re_depth_at(&d, 12.0) == 1.0);
    /* the old rule: stored * 8 / scale */
    for (unsigned stored = 0; stored < 1536; stored++) {
        const int old = (int)(stored * 8 / 3.0);
        assert(pe_re_depth_mask_step(&d, stored, PE_RE_MASK_UNIT_RE2) == (old > 7 ? old : 8));
    }
}

int main(void) {
    test_edges();
    test_mask_against_aya();
    puts("re depth passed");
    return 0;
}
