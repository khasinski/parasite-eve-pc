#ifndef PE_PE1_WEAPON_PACK_H
#define PE_PE1_WEAPON_PACK_H
/* A weapon from another game as the model block Aya's own weapons are stored in, and its pictures
 * as blocks for the texture manager. Works from the Model and the hold (pe1_weapon_fit.h), names no
 * game and no address: where the pictures went comes in from outside. No game state is touched.
 * Her own weapon lends everything that isn't looks (hit spheres, reach, draw order), so a look
 * changes nothing but what is seen. Tested by pe_mod_weapon_hold_test.c. */
#include <stddef.h>
#include <stdint.h>

#include "pe1_weapon_fit.h"

#define PE1_WEAPON_PAGES 4                   /* texture pages one weapon may use */
#define PE1_WEAPON_ROWS 64                   /* palettes on one of them (the manager's limit) */

/* One texture page's worth of the weapon's picture: 8 bits a texel, two texels a halfword. */
typedef struct {
    int page;                                /* which of the Model's pages, from its first */
    int w, h;                                /* halfwords, rows: only as far as its faces reach */
    uint16_t *pixels;
    int rows, row[PE1_WEAPON_ROWS];          /* the Model's palettes it uses, as its faces name them */
    int palette[PE1_WEAPON_ROWS];            /* and which of the Model's stored palettes each is */
    uint16_t *cluts;                         /* rows * 256 */
} Pe1WeaponPage;
typedef struct { int pages; Pe1WeaponPage page[PE1_WEAPON_PAGES]; } Pe1WeaponArt;

/* Where a page went: the GPU's texture page and first palette words, as the manager gives them. */
typedef struct { uint16_t tpage, clut; } Pe1WeaponSpot;

typedef struct {
    void *model;                             /* the block (malloc'd), starting with its header */
    size_t size, packets;                    /* its size; the working space its setup needs */
    int verts, quads, tris;
    int tip, own_tip;                        /* how far it, and her own, go past the fist */
} Pe1WeaponBlock;

/* 0, or -1 with the reason. Colour faces must have been baked (pe_imp_bake_colour). */
int pe1_weapon_art(const PeImpModel *m, int part, Pe1WeaponArt *out, char *why, size_t n);
void pe1_weapon_art_free(Pe1WeaponArt *art);
/* by_hand: it will follow her hand, not the grip in it: for a body without one (pe1_bodies.h).
 * own: the model of hers it replaces. normals: the game's 240-entry table (x, y, z, pad). */
int pe1_weapon_pack(const PeImpModel *m, int part, const Pe1WeaponHold *hold, const Pe1WeaponArt *art,
                    const Pe1WeaponSpot *spots, const void *own, const int16_t (*normals)[4], int kind, int by_hand,
                    Pe1WeaponBlock *out, char *why, size_t n);

#endif
