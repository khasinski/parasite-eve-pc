#ifndef PE1_FIT_CHECK_H
#define PE1_FIT_CHECK_H
/* The costume check (docs/design: the quality gate): a built costume posed in Aya's own animations
 * beside Aya, measured, and given a verdict before anyone wears it. It needs no game running, only
 * the two bundles (Aya's, PE.IMG entry 20, and the costume's model.bin).
 *
 * Aya is the baseline: her own mesh already opens a little at the joints and keeps her soles on
 * her floor, so each measure is how much worse the costume does than Aya in the same frame.
 *   gap    a joint opening: the costume's parts near a joint drifting apart as she bends, beyond
 *          what Aya's own parts do (the farthest band vertex from the parent part, growth since idle)
 *   feet   the costume's soles above or below Aya's in the same frame
 *   hands  the distance between the hands, against Aya's, in frames where her hands meet (a
 *          two-handed aim, a hand-over): the costume's hands should meet too
 * All are shares of Aya's idle height. Clipping is not measured yet. */
#include <stddef.h>

#include "pe_imp_pe.h"

enum { PE1_FIT_PASS, PE1_FIT_WARN, PE1_FIT_REFUSE };

typedef struct {
    double gap_warn, gap_refuse;      /* defaults 0.02, 0.05 */
    double feet_warn, feet_refuse;    /* defaults 0.015, 0.04 */
    double hands_warn, hands_refuse;  /* defaults 0.03, 0.08 */
} Pe1FitLimits;
extern const Pe1FitLimits g_pe1_fit_limits;

/* One measured frame: the same animation frame in Aya's bundle and in the costume's. */
typedef struct {
    const PeImpFrame *aya, *skin;
    int row, frame;                   /* for the report */
} Pe1FitPose;

typedef struct {
    int poses;                        /* frames measured */
    double height;                    /* Aya's idle height, model units */
    double gap;                       /* the worst joint opening beyond Aya's, share of height */
    int gap_part, gap_row, gap_frame; /* where it was (the part below the joint) */
    double feet;                      /* the worst sole off Aya's, share of height */
    int feet_row, feet_frame;
    double hands;                     /* the worst hands-apart where Aya's meet, share of height */
    int hands_row, hands_frame;
    double width;                     /* the most a body or limb part is wider than Aya's on a side, share of height
                                         (listed, not graded: a part wider than hers is what an arm clips into) */
    int width_part;
    int verdict;                      /* PE1_FIT_PASS, _WARN, _REFUSE */
    char why[240];                    /* what set the verdict, readable */
} Pe1FitCheck;

/* Measure `skin` against `aya` in `poses` (poses[0] is the idle frame both are compared from). The
 * two models must have the same parts (a costume is built on Aya's skeleton). 0, or -1 with the
 * reason in err. limits may be NULL (the defaults). */
int pe1_fit_measure(const PeImpMd *aya, const PeImpMd *skin, const Pe1FitPose *poses, int nposes,
                    const Pe1FitLimits *limits, Pe1FitCheck *out, char *err, size_t n);

/* The same on the two bundles: every animation row they share, sampled every `step` frames
 * (0: every 8th). 0, or -1 with the reason in err. */
int pe1_fit_check(const PeImpBuf *aya_bundle, const PeImpBuf *skin_bundle, int step, const Pe1FitLimits *limits,
                  Pe1FitCheck *out, char *err, size_t n);

#endif
