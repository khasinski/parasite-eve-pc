/* Scene objects: the models a room's own scripts place and move (props, shelves, lids, water), as
 * RE-Play hands them to a host to draw. The shared code works out, for whichever source game is
 * playing, which objects show this frame, where each stands and how it is drawn; a host only draws
 * what it is given. Nothing here belongs to one game: a game's rules fill it in pe_re_objects.c, and
 * a host draws it with the catalog models it already reads.
 *
 * Model faces are counted as a host walks a catalog model: part by part, each part's triangles, then
 * its quads (PeImpPart tri, then quad). A quad's corners are in the PS1 order (0, 1, 2) + (1, 3, 2). */
#ifndef PE_RE_SCENE_OBJECT_H
#define PE_RE_SCENE_OBJECT_H

#include <stdint.h>

#include "pe_imp.h"

#define PE_RE_SCENE_OBJECTS_MAX 32
/* Faces of one object a host can be told to leave out (face_hidden); faces past this always show. */
#define PE_RE_SCENE_OBJECT_FACES 512
/* Finer pieces in one frame, all objects together. */
#define PE_RE_SURFACE_PIECES_MAX 256

/* How an object is drawn */
enum {
    PE_RE_SOBJ_UNLIT = 1u << 0,   /* the room's lights don't fall on it: its faces at their own colour, times rgb */
    PE_RE_SOBJ_BLEND = 1u << 1,   /* drawn half see-through, in the blend its texture page names */
    PE_RE_SOBJ_SURFACE = 1u << 2  /* a flat surface of cells (water): some cells may be out of view or replaced */
};

/* One finer quad drawn in place of a face, so what stands on that face sorts against it piece by
 * piece (an actor wading shows in front of the water behind it and behind the water in front). */
typedef struct PeReSurfacePiece {
    uint16_t object;              /* its object's index in the list sent */
    uint16_t face;                /* the face it stands in for (counted as above) */
    int16_t v[4][3];              /* corners in the object's own space, quad order */
    uint8_t uv[4][2];             /* texels in that face's texture page and colours (its clut) */
    uint8_t rgb[3];               /* its colour, 128 as made; never lit */
    uint8_t blend;                /* 1: half see-through in the face's page's blend */
} PeReSurfacePiece;

typedef struct PeReSceneObject {
    uint16_t key;                 /* the game's own number for it, the same while the room runs */
    uint16_t flags;               /* PE_RE_SOBJ_* */
    char asset[PE_IMP_ID_MAX];    /* its catalog model */
    /* Its place in the room: a corner v of the model goes to rot * v + pos. rot is 4096 for 1.0, rows
     * as libgte keeps a matrix (rot[row][column]); pos in room units. */
    int32_t rot[3][3];
    int32_t pos[3];
    int32_t light_at[3];          /* where the room's light is taken for it */
    uint8_t rgb[3];               /* its colour, 128 as made */
    /* A colour or texture change the scripts run on it (pe_re_scd.h PE_RE_CC_*): which block shows */
    uint8_t cc_mode;
    uint16_t cc_frame;
    /* Faces not drawn this frame (bit f % 32 of face_hidden[f / 32]): cells out of the shown camera's
     * view, or cells drawn as pieces instead */
    uint32_t face_hidden[PE_RE_SCENE_OBJECT_FACES / 32];
} PeReSceneObject;

static inline int pe_re_scene_face_hidden(const PeReSceneObject *o, uint32_t face) {
    return face < PE_RE_SCENE_OBJECT_FACES && (o->face_hidden[face / 32] >> (face % 32) & 1u);
}

#endif
