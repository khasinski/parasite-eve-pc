/* Aya's bodies, part by part. See pe1_bodies.h. "joint" parts are never drawn: they only turn what
 * hangs from them. */
#include "pe1_bodies.h"

#include <stddef.h>

/* the jacket (bank 12), the T-shirt (13) and every costume made for her */
static const char *const k_usual[29] = {
    "root", "chest",
    "left shoulder joint", "left shoulder", "left upper arm", "left forearm", "left hand",
    "left grip joint", "left grip", "left grip end",
    "neck", "head",
    "right shoulder joint", "right shoulder", "right upper arm", "right forearm", "right hand",
    "right grip joint", "right grip", "right grip end",
    "hips", "left hip joint", "left thigh", "left shin", "left foot",
    "right hip joint", "right thigh", "right shin", "right foot"};
/* the theatre's evening dress: the usual body and a skirt panel */
static const char *const k_evening[31] = {
    "root", "chest",
    "left shoulder joint", "left shoulder", "left upper arm", "left forearm", "left hand",
    "left grip joint", "left grip", "left grip end",
    "neck", "head",
    "right shoulder joint", "right shoulder", "right upper arm", "right forearm", "right hand",
    "right grip joint", "right grip", "right grip end",
    "hips", "left hip joint", "left thigh", "left shin", "left foot",
    "right hip joint", "right thigh", "right shin", "right foot",
    "skirt joint", "skirt panel"};
/* the opening's long dress and coat: no grips, so everything after the left hand moves up */
static const char *const k_long[23] = {
    "root", "chest",
    "left shoulder joint", "left shoulder", "left upper arm", "left forearm", "left hand",
    "neck", "head",
    "right shoulder joint", "right shoulder", "right upper arm", "right forearm", "right hand",
    "hips", "left hip joint", "left thigh", "left shin", "left foot",
    "right hip joint", "right thigh", "right shin", "right foot"};
/* transformed: no grips, a wing on each upper arm, two locks of hair */
static const char *const k_transformed[31] = {
    "root", "chest",
    "left shoulder joint", "left shoulder", "left upper arm", "left forearm", "left hand",
    "left wing joint", "left wing",
    "neck", "head", "left hair", "left hair end", "right hair", "right hair end",
    "right shoulder joint", "right shoulder", "right upper arm", "right forearm", "right hand",
    "right wing joint", "right wing",
    "hips", "left hip joint", "left thigh", "left shin", "left foot",
    "right hip joint", "right thigh", "right shin", "right foot"};

const Pe1Body g_pe1_body[PE1_BODIES] = {
    [PE1_BODY_USUAL] = {"usual", "12, 13", 20, 29, 6, 16, 24, 28, 11, PE1_PART_GRIP_R, k_usual},
    [PE1_BODY_EVENING] = {"evening dress", "10", 18, 31, 6, 16, 24, 28, 11, PE1_PART_GRIP_R, k_evening},
    [PE1_BODY_LONG] = {"long dress", "11", 19, 23, 6, 13, 18, 22, 8, -1, k_long},
    [PE1_BODY_TRANSFORMED] = {"transformed", "14", 22, 31, 6, 19, 26, 30, 10, -1, k_transformed},
};

const Pe1Body *pe1_body_of(int parts, int part18_points) {
    /* a grip is a joint: one point at most, where a limb has ten or more */
    if (parts > PE1_PART_GRIP_R && part18_points <= 2)
        return &g_pe1_body[parts == g_pe1_body[PE1_BODY_EVENING].parts ? PE1_BODY_EVENING : PE1_BODY_USUAL];
    for (int i = 0; i < PE1_BODIES; i++)
        if (g_pe1_body[i].grip_r < 0 && g_pe1_body[i].parts == parts) return &g_pe1_body[i];
    return NULL;
}

void pe1_body_grip_to_hand(int16_t p[3], double d[3]) {
    if (p) {
        const int16_t y = p[1];
        p[0] = (int16_t)(p[0] + 5), p[1] = p[2], p[2] = (int16_t)(-y - 26);
    }
    if (d) {
        const double y = d[1];
        d[1] = d[2], d[2] = -y;
    }
}
