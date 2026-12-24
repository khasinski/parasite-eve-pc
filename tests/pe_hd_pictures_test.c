/* The pe.hd service (mods/host/pe_hd_pictures.c) on a renderer that only keeps count: reading pictures, the
 * words that select a tile, storage that fills up or is cleared, and the game's own HD setting left as it was. */
#include <SDL3/SDL.h>
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <psyz.h>
#include <libgpu.h>
#include <psyz/gpu.h>
#include <psyz/video.h>
#include "pe_hd_pictures.h"

#define ROOM 2                               /* pictures the storage takes */
static uint64_t s_key[ROOM];
static int s_count, s_software, s_scale = 2, s_enabled, s_resets, s_refreshes, s_uploads, s_taken;
static PsyzGpuCommandHandler s_handler;
static uint64_t s_selected;
static unsigned s_cell, s_u, s_v;

int Psyz_GpuLoadSpriteAtlasPixels(uint64_t key, const void *rgba, int w, int h, int pitch) {
    if (s_software || !rgba) return 0;
    for (int i = 0; i < s_count; i++) if (s_key[i] == key) return 1;
    if (w <= 0 || h <= 0 || pitch < w * 4 || s_count == ROOM) return -1;
    s_key[s_count++] = key, s_uploads++;
    return 1;
}
void Psyz_GpuResetSpriteAtlases(void) { s_count = 0, s_resets++; }
void Render_RefreshHdBackgrounds(void) { s_refreshes++; }
void Psyz_GpuSetSpriteAtlasesEnabled(int on) { s_enabled = on; }
int Psyz_GpuGetSpriteAtlasesEnabled(void) { return s_enabled; }
unsigned Psyz_VideoGetInternalResolution(void) { return (unsigned)s_scale; }
void Psyz_GpuSelectSpriteAtlasTile(uint64_t key, unsigned cell, unsigned u, unsigned v) { s_selected = key, s_cell = cell, s_u = u, s_v = v; }
int Psyz_GpuRegisterCommandHandlerIfVacant(unsigned op, PsyzGpuCommandHandler handler, void *user) {
    (void)user;
    if (op == 0xF7) { s_taken++; return -1; }    /* another's */
    s_handler = handler;
    return 0;
}
int DrawSync(int mode) { return mode; }
void pe_mod_log(const char *mod, const char *fmt, ...) { (void)mod, (void)fmt; }

static PeHdHandle add(uint16_t colour) {
    static uint16_t native[32 * 16];
    static uint8_t rgba[64 * 32 * 4];
    for (int i = 0; i < 32 * 16; i++) native[i] = colour;
    PeImage hd = {64, 32, rgba};
    PeHdPictureRequest r = {sizeof r, "test", native, 32, 16, &hd};
    return pe_hd_picture_add(&r, NULL, 0);
}

static void reading(void) {
    PeImage im;
    SDL_Surface *surface = SDL_CreateSurface(3, 2, SDL_PIXELFORMAT_RGBA32);
    SDL_FillSurfaceRect(surface, NULL, SDL_MapSurfaceRGBA(surface, 9, 8, 7, 255));
    static uint8_t file[4096];
    for (int png = 0; png < 2; png++) {
        SDL_IOStream *io = SDL_IOFromMem(file, sizeof file);
        assert(png ? SDL_SavePNG_IO(surface, io, false) : SDL_SaveBMP_IO(surface, io, false));
        const size_t size = (size_t)SDL_TellIO(io);
        SDL_CloseIO(io);
        assert(!pe_hd_picture_decode(file, size, &im) && im.w == 3 && im.h == 2 && im.rgba[20] == 9 && im.rgba[22] == 7);
        pe_hd_picture_image_free(&im);
        assert(!im.rgba && pe_hd_picture_decode(file, 20, &im) == -1 && !im.rgba);   /* cut short */
    }
    SDL_DestroySurface(surface);
    /* one red pixel, lossless */
    static const uint8_t webp[] = {0x52,0x49,0x46,0x46,0x1C,0x00,0x00,0x00,0x57,0x45,0x42,0x50,0x56,0x50,0x38,0x4C,0x0F,0x00,0x00,0x00,0x2F,0x00,0x00,0x00,0x00,0x07,0x10,0xFD,0x8F,0xFE,0x07,0x22,0xA2,0xFF,0x01,0x00};
#ifdef TEST_WEBP
    assert(!pe_hd_picture_decode(webp, sizeof webp, &im) && im.w == 1 && im.h == 1 && !memcmp(im.rgba, "\xFF\0\0\xFF", 4));
#else
    assert(pe_hd_picture_decode(webp, sizeof webp, &im) == -1);
#endif
    pe_hd_picture_image_free(&im);
    assert(pe_hd_picture_decode(webp, 16, &im) == -1 && pe_hd_picture_decode((const uint8_t *)"not a picture", 13, &im) == -1);
}

int main(void) {
    char why[128];
    reading();
    s_software = 1;
    assert(!pe_hd_pictures_ready(why, sizeof why) && strstr(why, "GPU"));
    s_software = 0, s_scale = 1;
    assert(!pe_hd_pictures_ready(why, sizeof why) && strstr(why, "2x"));
    PeHdHandle a = add(1);
    assert(a && !pe_hd_picture_show(a) && !s_enabled && !s_uploads);
    s_scale = 2;
    assert(pe_hd_pictures_ready(why, sizeof why) && s_taken == 1);

    /* shown: on the GPU once, its words reach the renderer as they were given */
    uint32_t words[PE_HD_SELECT_WORDS];
    assert(pe_hd_picture_show(a) && pe_hd_picture_show(a) && s_uploads == 1 && s_enabled);
    assert(pe_hd_picture_select(a, 1, 208, 16, words) == PE_HD_SELECT_WORDS && words[0] >> 24 == 0xF6 && words[4] == PSYZ_MERGED_PRIM_NOP);
    u_long sent[4];
    for (int i = 0; i < 4; i++) sent[i] = words[i];
    assert(s_handler(sent, 4, NULL) == 4 && s_handler(sent, 3, NULL) == -1);
    assert(s_selected == s_key[0] && s_cell == 1 && s_u == 208 && s_v == 16);
    assert(!pe_hd_picture_select(a, 2, 0, 0, words) && !pe_hd_picture_select(a, -1, 0, 0, words));

    /* the game clears the storage at a room change: it goes up again */
    Psyz_GpuResetSpriteAtlases();
    assert(pe_hd_picture_show(a) && s_uploads == 2 && s_resets == 1);

    /* a mod that shows one after another without the game's room changing: room is made */
    for (uint16_t i = 2; i < 40; i++) {
        PeHdHandle next = add(i);
        pe_hd_picture_release(a);
        assert(next != a && !pe_hd_picture_show(a) && !pe_hd_picture_select(a, 0, 0, 0, words));
        assert(pe_hd_picture_show(next));
        a = next;
    }
    assert(s_resets > 1 && s_refreshes == s_resets - 1);
    /* full of the game's own: nothing of ours to throw out, so it isn't cleared again and again */
    Psyz_GpuResetSpriteAtlases();
    pe_hd_picture_show(a);
    pe_hd_picture_release(a);
    a = add(50);
    assert(!s_enabled && pe_hd_picture_show(a) && s_enabled);

    /* the game's setting is what it goes back to, changed meanwhile or not */
    pe_hd_picture_release(a);
    assert(!s_enabled);
    a = add(51);
    pe_hd_picture_show(a);
    Psyz_GpuSetSpriteAtlasesEnabled(1), pe_hd_pictures_game_setting(1);
    pe_hd_picture_release(a);
    assert(s_enabled);
    a = add(52);
    pe_hd_picture_show(a);
    Psyz_GpuSetSpriteAtlasesEnabled(0), pe_hd_pictures_game_setting(0);
    assert(pe_hd_picture_show(a) && s_enabled);
    pe_hd_picture_release(a);
    assert(!s_enabled);

    /* refused, and a limit on how many are held */
    PeHdPictureRequest r = {sizeof r, "test", NULL, 32, 16, NULL};
    assert(!pe_hd_picture_add(&r, why, sizeof why) && why[0] && !pe_hd_picture_add(NULL, NULL, 0));
    PeHdHandle many[9];
    for (int i = 0; i < 9; i++) many[i] = add((uint16_t)i);
    assert(many[7] && !many[8]);
    for (int i = 0; i < 9; i++) pe_hd_picture_release(many[i]);
    puts("pe_hd_pictures: ok");
    return 0;
}
