#ifndef PE_HD_PICTURES_H
#define PE_HD_PICTURES_H
/* HD versions of the flat pictures a mod puts in texture memory (a room's background): the pe.hd service
 * (PeHdKit, pe_kit_host.h). A mod gives the original's texels and the HD picture; the game keeps them, puts
 * them on the GPU, and gives the command words that select one 16x16 tile for the polygon after them.
 * Display only: texture memory and saves are the original's, and a pixel shows the HD picture only where
 * the texel drawn has the original's colour. Main thread only. */
#include <stddef.h>
#include <stdint.h>
#include "pe_image.h"

typedef uint32_t PeHdHandle;                 /* 0: none */
#define PE_HD_SELECT_WORDS 5

typedef struct PeHdPictureRequest {
    uint32_t struct_size;
    const char *owner;                       /* the mod's id, for the log */
    const uint16_t *original;                /* w x h 15-bit texels as in texture memory, rows together */
    int w, h;                                /* whole 16x16 tiles, 1920 at most */
    const PeImage *hd;                       /* the same picture at any size, of the same shape */
} PeHdPictureRequest;

/* 1 when HD pictures can show now; 0 and why not (no GPU renderer, internal resolution 1x). */
int pe_hd_pictures_ready(char *why, size_t n);
/* PNG, BMP or WebP. 0, or -1. Free it with pe_hd_picture_image_free. */
int pe_hd_picture_decode(const uint8_t *data, size_t size, PeImage *out);
void pe_hd_picture_image_free(PeImage *image);
/* Keeps a picture (both are copied), or 0 and why not. */
PeHdHandle pe_hd_picture_add(const PeHdPictureRequest *request, char *why, size_t n);
/* Once a frame before drawing it: 1 when its HD pixels show this frame, 0: draw the original. Puts it on the
 * GPU again when the game has cleared that memory. */
int pe_hd_picture_show(PeHdHandle picture);
/* The words that go before a polygon cut from tile `tile` (counted along the rows), whose top left texel is at
 * (u0, v0) of the polygon's texture page. PE_HD_SELECT_WORDS, or 0. */
int pe_hd_picture_select(PeHdHandle picture, int tile, unsigned u0, unsigned v0, uint32_t *words);
void pe_hd_picture_release(PeHdHandle picture);

/* The game's own HD setting, which these pictures don't follow: what the GPU goes back to after them. */
void pe_hd_pictures_game_setting(int on);
#endif
