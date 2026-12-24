/* See pe_hd_pictures.h. */
#include "pe_hd_pictures.h"

#include <SDL3/SDL.h>
#include <psyz.h>
#include <libgpu.h>
#include <psyz/gpu.h>
#include <psyz/video.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#if defined(__has_include)
#if __has_include(<webp/decode.h>)
#include <webp/decode.h>
#define HAVE_WEBP 1
#endif
#endif

#include "pe_hd_tiles.h"
#include "pe_mod_api.h"

void Render_RefreshHdBackgrounds(void);      /* mesh_entry.c: the game's own HD art, loaded again */

#define SIDE_MAX 8192
#define PICTURES 8
#define RETRY_FRAMES 120

typedef struct Picture {
    PeHdHandle handle;
    PeHdTiles tiles;
    int wait;                                /* frames until it is tried again */
} Picture;

static struct {
    Picture picture[PICTURES];
    PeHdHandle last;
    unsigned opcode;                         /* the GP0 command that selects a tile */
    int setting, forced;                     /* the game's HD setting; on because of a picture here */
    unsigned added;                          /* uploads since the storage was cleared here */
    int said_full;
} s;

static Picture *find(PeHdHandle handle) {
    for (int i = 0; handle && i < PICTURES; i++) if (s.picture[i].handle == handle) return &s.picture[i];
    return NULL;
}

static int no(char *why, size_t n, const char *text) {
    if (why && n) snprintf(why, n, "%s", text);
    return 0;
}

static int select_command(const u_long *words, int available, void *user) {
    (void)user;
    if (available < 4) return -1;
    Psyz_GpuSelectSpriteAtlasTile((uint64_t)(uint32_t)words[1] | (uint64_t)(uint32_t)words[2] << 32,
                                  (uint32_t)words[0] & 0x3FFFFFu, (uint32_t)words[3] & 255u, (uint32_t)words[3] >> 8 & 255u);
    return 4;
}

static int have_opcode(void) {
    static const unsigned char k_try[] = {0xF7, 0xF6, 0xF5, 0xF4, 0xF3};
    for (size_t i = 0; !s.opcode && i < sizeof k_try; i++)
        if (Psyz_GpuRegisterCommandHandlerIfVacant(k_try[i], select_command, NULL) >= 0) s.opcode = k_try[i];
    return s.opcode != 0;
}

/* Whether the renderer has a picture: it looks its key up before it looks at the pixels. */
static int on_gpu(uint64_t key) {
    static const uint32_t none;
    return Psyz_GpuLoadSpriteAtlasPixels(key, &none, 0, 0, 0) == 1;
}

/* A renderer with no HD storage answers 0 to anything; one that has it, -1 to a picture with no size. */
static int has_storage(void) {
    static const uint32_t none;
    return Psyz_GpuLoadSpriteAtlasPixels(1, &none, 0, 0, 0) != 0;
}

int pe_hd_pictures_ready(char *why, size_t n) {
    if (!has_storage()) return no(why, n, "the GPU renderer isn't in use");
    if (Psyz_VideoGetInternalResolution() < 2) return no(why, n, "internal resolution is 1x: choose 2x or more in Graphics");
    if (!have_opcode()) return no(why, n, "no GPU command is free");
    return 1;
}

static int from_surface(SDL_Surface *in, PeImage *out) {
    SDL_Surface *rgba = in && in->w > 0 && in->h > 0 && in->w <= SIDE_MAX && in->h <= SIDE_MAX
                            ? SDL_ConvertSurface(in, SDL_PIXELFORMAT_RGBA32) : NULL;
    SDL_DestroySurface(in);
    if (rgba && (out->rgba = malloc((size_t)rgba->w * rgba->h * 4))) {
        out->w = rgba->w, out->h = rgba->h;
        for (int y = 0; y < rgba->h; y++)
            memcpy(out->rgba + (size_t)y * rgba->w * 4, (const uint8_t *)rgba->pixels + (size_t)y * rgba->pitch, (size_t)rgba->w * 4);
    }
    SDL_DestroySurface(rgba);
    return out->rgba ? 0 : -1;
}

int pe_hd_picture_decode(const uint8_t *data, size_t size, PeImage *out) {
    if (!out) return -1;
    memset(out, 0, sizeof *out);
    if (!data || size < 12) return -1;
    if (!memcmp(data, "\x89PNG", 4)) return from_surface(SDL_LoadPNG_IO(SDL_IOFromConstMem(data, size), true), out);
    if (!memcmp(data, "BM", 2)) return from_surface(SDL_LoadBMP_IO(SDL_IOFromConstMem(data, size), true), out);
#ifdef HAVE_WEBP
    int w, h;
    if (!memcmp(data, "RIFF", 4) && !memcmp(data + 8, "WEBP", 4) && WebPGetInfo(data, size, &w, &h) && w > 0 && h > 0 &&
        w <= SIDE_MAX && h <= SIDE_MAX && (out->rgba = malloc((size_t)w * h * 4))) {
        if (WebPDecodeRGBAInto(data, size, out->rgba, (size_t)w * h * 4, w * 4)) {
            out->w = w, out->h = h;
            return 0;
        }
        pe_hd_picture_image_free(out);
    }
#endif
    return -1;
}

void pe_hd_picture_image_free(PeImage *image) {
    if (!image) return;
    free(image->rgba);
    memset(image, 0, sizeof *image);
}

PeHdHandle pe_hd_picture_add(const PeHdPictureRequest *r, char *why, size_t n) {
    Picture *p = NULL;
    if (!r || r->struct_size < sizeof *r || !r->original || !r->hd || !r->hd->rgba || r->hd->w <= 0 || r->hd->w > SIDE_MAX ||
        r->hd->h <= 0 || r->hd->h > SIDE_MAX)
        return no(why, n, "not a usable picture");
    for (int i = 0; !p && i < PICTURES; i++) if (!s.picture[i].handle) p = &s.picture[i];
    if (!p) return no(why, n, "too many HD pictures are held");
    if (pe_hd_tiles_build(&p->tiles, r->original, r->w, r->h, r->w, r->hd->rgba, r->hd->w, r->hd->h, r->hd->w * 4, why, n)) return 0;
    if (!++s.last) ++s.last;
    p->wait = 0;
    return p->handle = s.last;
}

/* The storage is only emptied all at once: at the game's room changes, or here, when a mod that stays in one
 * of them has filled it with pictures it has let go. The game's own art is loaded again; pictures held here
 * go back up when they are next shown. */
static void clear_storage(void) {
    DrawSync(0);
    Psyz_GpuResetSpriteAtlases();
    Render_RefreshHdBackgrounds();
    s.added = 0;
}

static int upload(const PeHdTiles *t) {
    if (on_gpu(t->key)) return 1;
    int rc = Psyz_GpuLoadSpriteAtlasPixels(t->key, t->rgba, t->width, t->height, t->pitch);
    if (rc < 0 && s.added) {
        clear_storage();
        rc = Psyz_GpuLoadSpriteAtlasPixels(t->key, t->rgba, t->width, t->height, t->pitch);
    }
    if (rc == 1) s.added++;
    return rc == 1;
}

int pe_hd_picture_show(PeHdHandle picture) {
    Picture *p = find(picture);
    if (!p || !pe_hd_pictures_ready(NULL, 0)) return 0;
    if (p->wait > 0) return p->wait--, 0;
    if (!upload(&p->tiles)) {
        p->wait = RETRY_FRAMES;
        if (!s.said_full++) pe_mod_log(NULL, "hd pictures: no room on the GPU for one; the original shows");
        return 0;
    }
    if (!Psyz_GpuGetSpriteAtlasesEnabled()) Psyz_GpuSetSpriteAtlasesEnabled(1), s.forced = 1;
    return Psyz_GpuGetSpriteAtlasesEnabled() != 0;
}

int pe_hd_picture_select(PeHdHandle picture, int tile, unsigned u0, unsigned v0, uint32_t *words) {
    const Picture *p = find(picture);
    if (!p || !words || !s.opcode || tile < 0 || (unsigned)tile >= p->tiles.cells) return 0;
    words[0] = s.opcode << 24 | (uint32_t)tile;
    words[1] = (uint32_t)p->tiles.key;
    words[2] = (uint32_t)(p->tiles.key >> 32);
    words[3] = (u0 & 255u) | (v0 & 255u) << 8;
    words[4] = PSYZ_MERGED_PRIM_NOP;         /* more commands follow in this packet */
    return PE_HD_SELECT_WORDS;
}

void pe_hd_picture_release(PeHdHandle picture) {
    Picture *p = find(picture);
    if (!p) return;
    pe_hd_tiles_free(&p->tiles);
    p->handle = 0;
    for (int i = 0; i < PICTURES; i++) if (s.picture[i].handle) return;
    if (s.forced && !s.setting) Psyz_GpuSetSpriteAtlasesEnabled(0);
    s.forced = 0;
}

void pe_hd_pictures_game_setting(int on) { s.setting = on != 0; }
