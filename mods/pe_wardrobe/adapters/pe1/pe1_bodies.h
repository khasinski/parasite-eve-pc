#ifndef PE_PE1_BODIES_H
#define PE_PE1_BODIES_H
/* Aya's bodies, part by part. The game has a different skeleton for some of her outfits, and a part
 * number means nothing without the body: 0x12 (18), which every weapon follows, is the grip in her
 * right hand on most of them, her left FOOT in the opening's long dress, and her right forearm when
 * transformed. Go by these names, never by a bare number. Left and right are hers.
 *
 * Measured on the disc's models; tests/pe_mod_aya_bodies_test.c checks every name against them, and
 * docs/AYA_BODIES.md has the same lists side by side. */
#include <stdint.h>

enum { PE1_BODY_USUAL, PE1_BODY_EVENING, PE1_BODY_LONG, PE1_BODY_TRANSFORMED, PE1_BODIES };

/* What a weapon follows on the bodies with a grip, and what the game asks for on all of them. */
#define PE1_PART_GRIP_R 18

typedef struct {
    const char *name, *banks;                /* the outfit banks (g_SceneAreaType) it comes in */
    int image, parts;                        /* PE.IMG entry of its model; how many parts */
    int hand_l, hand_r, foot_l, foot_r, head;
    int grip_r;                              /* -1: no such part, a weapon goes by hand_r */
    const char *const *part;                 /* the name of each */
} Pe1Body;

extern const Pe1Body g_pe1_body[PE1_BODIES];

/* The body a model is: its part count, and how many points part 18 has (0 when there is none).
 * Costumes are built on her usual body, so any other model with a grip there counts as that one.
 * NULL: no right hand known. */
const Pe1Body *pe1_body_of(int parts, int part18_points);

/* A point, and a direction (either may be NULL), from the grip's frame to the right hand's. The grip
 * sits still in her hand in all her moves, so a weapon can follow the hand where there is no grip. */
void pe1_body_grip_to_hand(int16_t point[3], double direction[3]);

#endif
