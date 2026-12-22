#ifndef PE1_ANIM_CHECK_H
#define PE1_ANIM_CHECK_H
/* Do a built costume's animations do what Aya's do? Every animation the game can play on the player
 * (her bundle's, each day's, every room's: doors, telephones, ladders, scenes; and the two dress
 * bundles') is followed to the row the costume would play in its place, found as the loader finds it
 * (pe1_skin_rows.h), and both are posed frame by frame, each on its own skeleton.
 *
 * Written apart from the packer's own maths on purpose: it reads only the finished files, and knows
 * the three skeletons' hands and feet from its own table.
 *
 * A fault is an animation that can't play as the game expects: no row for it (the loader holds her
 * idle pose), another number of bones, or another length or hit window (scripts wait on those). The
 * rest is measured, as shares of Aya's height:
 *   hand   a wrist off where the original's is: the door's handle, the telephone, the gun
 *          (against her root, in a dress row: it is lowered by her heels, hands and all)
 *   turn   a hand turned from the original's (degrees): what it holds points elsewhere
 *   foot   an ankle off the original's (her own 29-part rows; a dress row's root is moved on purpose)
 *   jump   a wrist, elbow, ankle or knee moving further between two frames than the original's: a pop */
#include "../../pe_skin_build.h"

enum { PE1_ANIM_AYA, PE1_ANIM_DAY, PE1_ANIM_ROOM, PE1_ANIM_DRESS, PE1_ANIM_KINDS };

typedef struct {
    int kind, index;            /* PE1_ANIM_...; the day (1-8), or the dress bundle's image */
    int slot;                   /* its row id in its bundle; -1 for a room's */
    uint32_t fp;                /* its fingerprint, as rooms.bin is keyed */
    int parts, frames;          /* the original's */
    const char *fault;          /* NULL, or why it can't play as the game expects */
    double hand, turn, foot, jump;   /* the worst frame's */
    int hand_frame, jump_frame;
} Pe1AnimRow;

typedef struct {
    int rows[PE1_ANIM_KINDS], frames, faults;
    Pe1AnimRow hand, turn, foot, jump;   /* the row with the worst of each */
    Pe1AnimRow fault;                    /* the first fault */
    char why[200];                       /* the first fault, readable; empty with none */
} Pe1AnimCheck;

/* 0 (faults or not), or -1 with the reason in err when the files can't be read. each (may be NULL)
 * hears every animation. */
int pe1_anim_check(PeImpPe *pe, const PeSkinOut *built, void (*each)(void *user, const Pe1AnimRow *row), void *user,
                   Pe1AnimCheck *out, char *err, size_t n);

#endif
