/* Scene objects for the host (pe_re_scene_object.h): which of the room's placed models show this
 * frame, where, and how, worked out by the rules of the game being played. Each source game brings
 * its own rules (a PeReObjectRules); the rest is shared: the list, its limits, the surface helper,
 * the cache of the surface models it reads. A game with no rules sends no objects. */
#ifndef PE_RE_OBJECTS_H
#define PE_RE_OBJECTS_H

#include "pe_re_scene_object.h"
#include "pe_re_session.h"

/* The frame's list: objects and the finer pieces some of their faces are drawn as. */
typedef struct PeReObjectFrame {
    PeReSceneObject object[PE_RE_SCENE_OBJECTS_MAX];
    int count;
    PeReSurfacePiece piece[PE_RE_SURFACE_PIECES_MAX];
    int pieces;
} PeReObjectFrame;

/* A surface model's cells: for each face (counted as pe_re_scene_object.h counts them), the cell of
 * `cell` units its middle stands in, on the model's own x and z (-1, -1 for a face that isn't a flat
 * quad, which a surface doesn't draw), and how many cells the surface spans each way. */
#define PE_RE_SURFACE_FACES PE_RE_SCENE_OBJECT_FACES
typedef struct PeReSurfaceCells {
    char asset[PE_IMP_ID_MAX];
    uint8_t read, ok;
    uint16_t faces;
    uint16_t cols, rows;                  /* cells along x, along z */
    int16_t col[PE_RE_SURFACE_FACES], row[PE_RE_SURFACE_FACES];
    uint8_t quad[PE_RE_SURFACE_FACES];    /* 1: the face is a quad */
} PeReSurfaceCells;

/* Cells of `model` for a grid of `cell` units from its own origin. 0, or -1 when it isn't one. */
int pe_re_surface_cells(const PeImpModel *model, int cell, PeReSurfaceCells *out);
/* The face standing on cell (col, row), or -1. */
int pe_re_surface_face(const PeReSurfaceCells *c, int col, int row);

/* A game's rules: fill `f` for this frame from the session (f comes in empty). */
typedef struct PeReObjectRules {
    const char *game;                     /* the PeReGame it serves ("re2") */
    void (*build)(PeReSession *s, PeReObjectFrame *f);
} PeReObjectRules;

const PeReObjectRules *pe_re_object_rules(const char *game);

/* This frame's objects for session `s` (cleared and filled). 0 when the game has no rules. */
int pe_re_objects_build(PeReSession *s, PeReObjectFrame *f);
/* Forget the surface models read (a new room, or the session's end). */
void pe_re_objects_reset(void);

/* For the rules: the surface model `asset`'s cells, read from the import store once and kept until
 * pe_re_objects_reset. NULL when it can't be read or isn't a surface. */
const PeReSurfaceCells *pe_re_objects_surface(const char *store, const char *asset, int cell);
/* For the rules: the palette rows (counted from the model's first, as a host counts them) of model
 * `asset`'s first triangle and first quad (-1: it has none), and where on its row each face's palette
 * starts, in blocks of 16 colours from VRAM x 0 (the PS1 word's low 6 bits; a host's row starts
 * there), read from the store once and kept until pe_re_objects_reset. 0, or -1 when it can't be read. */
typedef struct PeReModelRows {
    char asset[PE_IMP_ID_MAX];
    uint8_t read, ok;
    int16_t first_tri, first_quad;
    uint8_t first_tri_x, first_quad_x;
} PeReModelRows;
const PeReModelRows *pe_re_objects_model_rows(const char *store, const char *asset);
/* Keep `r` as if read from the store (a game or a test that knows them). */
void pe_re_objects_model_rows_keep(const PeReModelRows *r);
/* For the rules: a fingerprint of model `asset`'s picture (its texels and palettes), read from the store
 * once and kept until pe_re_objects_reset; 0 when it can't be read. Two models with the same one are
 * taken to be drawn from the same picture. */
uint64_t pe_re_objects_picture(const char *store, const char *asset);
/* Keep `print` as model `asset`'s picture fingerprint, as if read from the store (for a test). */
void pe_re_objects_picture_keep(const char *asset, uint64_t print);
/* Keep surface `c` (its asset named in it) as if read from the store: for a game or a test that makes a
 * surface's cells itself. */
void pe_re_objects_surface_keep(const PeReSurfaceCells *c);
/* A rotation matrix (4096 for 1.0, libgte's rows) from angles of 4096 to a turn, turned x, then y,
 * then z as libgte RotMatrix builds it. */
void pe_re_objects_rotation(int rx, int ry, int rz, int32_t m[3][3]);

extern const PeReObjectRules pe_re_objects_re2_rules;

#endif
