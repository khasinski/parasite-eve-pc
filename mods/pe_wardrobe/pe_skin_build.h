#ifndef PE_SKIN_BUILD_H
#define PE_SKIN_BUILD_H
/* The skins module's builder target: a source model fitted onto Aya's skeleton, written as the
 * skin loader's files. Import mode only. Ported from tools/re2-skin/build_re2_skin.py (PR #4);
 * every file but texture.bin comes out byte for byte the same (texture.bin differs only in the
 * colour reduction: ours replaces Pillow's median cut). */
#include <stdlib.h>
#include <string.h>

#include "pe_imp.h"
#include "pe_imp_pe.h"
#include "pe_imp_rig.h"

typedef struct {
    PeImpBuf model, texture, day[8], rooms, meta;
    int vertices, quads, tris, groups, room_rows;
    int pages;               /* texture pages (host/pe_skin_pages.h) */
    double stretch;          /* the most a limb part was stretched along its bone to fit, |log k| (0: none) */
    int bound;               /* vertices bound across a joint to the bone beyond it (PeSkinFitOptions.bind) */
    double narrowest;        /* the smallest width a part was narrowed to, share of its own (1: none) */
    int anims;               /* animations checked against the game's (pe1_anim_check), */
    double anim_hand;        /* and the farthest a hand comes from where the game's has it, share of Aya's height */
    char log[512];
} PeSkinOut;

/* Aya's skeleton by joint, g_pe1_skeleton, is declared in pe_imp_pe.h. */

/* rig: a guest's (joints), resolved onto g_pe1_skeleton here. normals: Aya's 240-entry normal table (g_RenderNormalTable: x, y, z, pad). prog may be NULL:
 * it hears each step and the room scan, the slow part. */
/* Either way the result is checked against every animation the game has for her (pe1_anim_check.h):
 * one that couldn't play as the game expects fails the build. */
int pe_skin_build(PeImpPe *pe, const PeImpModel *src, const PeImpRig *rig, const int16_t (*normals)[4],
                  const PeImpProgress *prog, PeSkinOut *out, char *why, size_t n);
/* How the fit is made (pe_skin_build_with). Zeroed (or NULL): as pe_skin_build, the rigid fit
 * tools/re2-skin makes, every part stretched to Aya's bone lengths. */
typedef struct {
    /* 1: the costume keeps its own proportions. Its upper arms, forearms, thighs and shins get their
     * lengths from the model (at the fit's scale), written into model.bin, and the parts
     * are fitted onto that skeleton. Each limb's two lengths share hers, so her hip height and
     * reach are kept, and the arms and legs in every animation are solved again for them: the
     * ankles stay where Aya's are, and the hands on the door, the telephone and the gun. */
    int proportions;
    double min, max;      /* each length within these shares of Aya's (0: 0.7 and 1.4) */
    /* 1: vertices are bound across joints (stage 5). A part's vertices past a joint go to the bone
     * beyond it, so the faces between them stretch as Aya bends instead of the parts opening:
     * elbows and knees both ways, a forearm's or shin's end onto the hand or foot, and the top of an
     * upper arm or thigh onto the body. The renderer draws a face from vertices on any bones. */
    int bind;
    /* 1: the body and limb parts are sized across to Aya's (stage 6): a part wider than her mesh for
     * its bone by more than `clearance` (0: PE_SKIN_WIDTH_LOOSE) is narrowed on that axis to it,
     * toward her mesh's middle, never below 0.6 of its own width. A loose piece worn on the
     * body far past it (a halo) keeps its size. Wider parts are what her arms
     * clip into; narrower ones are left as they are. The head, hands and feet keep their size. */
    int width;
    double clearance;
} PeSkinFitOptions;

/* How wide a costume may stay (pe_skin_width_setting): its parts at most this much wider than Aya's.
 * Tight keeps her arms clear of a wide body but takes a heavy character's bulk away; loose keeps
 * the bulk and trims only the extremes. Loose is the default until costumes are seen in game. */
#define PE_SKIN_WIDTH_TIGHT 1.15
#define PE_SKIN_WIDTH_LOOSE 1.40
#define PE_SKIN_WIDTH_ENV "PE_COSTUME_WIDTH"

/* The width setting from text, as PE_COSTUME_WIDTH takes it: "tight", "loose", "off", or how much
 * wider than Aya's in percent ("25"). NULL or empty: loose. Sets *width (0: off) and *clearance;
 * returns -1 (and loose) for text it doesn't know. */
static inline int pe_skin_width_setting(const char *s, int *width, double *clearance) {
    *width = 1, *clearance = PE_SKIN_WIDTH_LOOSE;
    if (!s || !*s || !strcmp(s, "loose")) return 0;
    if (!strcmp(s, "tight")) { *clearance = PE_SKIN_WIDTH_TIGHT; return 0; }
    if (!strcmp(s, "off")) { *width = 0, *clearance = 0; return 0; }
    char *end;
    const double pct = strtod(s, &end);
    if (end == s || *end || pct < 0 || pct > 400) return -1;
    *clearance = 1.0 + pct / 100.0;
    return 0;
}
int pe_skin_build_with(PeImpPe *pe, const PeImpModel *src, const PeImpRig *rig, const int16_t (*normals)[4],
                       const PeSkinFitOptions *opt, const PeImpProgress *prog, PeSkinOut *out, char *why, size_t n);
void pe_skin_files_free(PeSkinOut *f);
/* The files in a folder (model.bin, texture.bin, day1-8.bin, rooms.bin, meta.bin). */
int pe_skin_write(const PeSkinOut *f, const char *folder, char *why, size_t n);
/* Register the skins builder target with the importer (the Wardrobe's init). */
int pe_skin_target_register(void);

#endif
