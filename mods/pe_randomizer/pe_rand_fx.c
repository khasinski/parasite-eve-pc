/* Battle randomizer, attack pictures: a moved foe's attack effects find their picture in its new room.
 *
 * An effect program that runs in script slot T (a script's op 106) draws with the picture of type T in the room's
 * file (keys 0x73DECD80 on, Asset_SearchByKeyType): 64 x 96 pixels and 4 palette rows at 832,256 and row 471, or
 * at 832,352 and row 475. The effect asks which of the two places has it. A room has the pictures of its own foes
 * only, so a moved foe drew its attack from whatever was there (a Mole in the Museum hall: garbled squares).
 *
 * So pe_rand_ai_apply hands this file the types a room's scripts use after its swaps (pe_rand_fx_own) and the
 * blobs the moved ones come from (pe_rand_fx_take); each time the game has put the room's pictures in place
 * (PE_HOOK_EFFECT_PICTURE, before every fight), the moved ones go into a place no script left there needs, and the
 * effect gets that place. A seed's plan never needs more than the two (pe_rand_foes_generate). The Dogman's
 * effect also draws a small model of its room's file (0xCB8704), kept here too. */
#include <stdlib.h>
#include <string.h>
#include "pe_mod_host.h"
#include "pe_game.h"
#include "pe_hooks.h"
#include "pe1/psyq_gpu.h"
#include "pe1/room_paired_glow.h"
#include "pe_randomizer.h"

#define MOD_ID "pe_randomizer"
enum { PE_FX_PLACES = 2, PE_FX_X = 832, PE_FX_Y = 256, PE_FX_W = 64, PE_FX_H = 96, PE_FX_ROW = 471, PE_FX_ROWS = 4 };
enum { PE_FX_GLOW_TYPE = 0x23 };
#define PE_FX_KEY 0x73DECD80u
#define PE_FX_GLOW_KEY 0xCB8704u

typedef struct PeFxPicture {
    int type;   /* 0: none here */
    uint16_t pixels[PE_FX_W * PE_FX_H], palettes[256 * PE_FX_ROWS];
} PeFxPicture;
static PeFxPicture s_picture[PE_FX_PLACES];   /* by the place it goes to */
static int s_used[PE_FX_PLACES];              /* places the room's own scripts still need */
static void *s_glow;
static unsigned s_missing;

static uint32_t pe_word(const uint8_t *p, uint32_t at) { uint32_t v; memcpy(&v, p + at, 4); return v; }

/* The record of `key` in a room file's directory (its field 0x08: size, offset, key); its bytes, or NULL. */
static const uint8_t *pe_keyed(const uint8_t *blob, uint32_t key, uint32_t *bytes) {
    const uint32_t desc = pe_word(blob, pe_word(blob, 4) + 8);
    const uint8_t *r = blob + (desc & 0x3FFFFF);
    for (unsigned i = 0; i < desc >> 22; ++i, r += 12)
        if (pe_word(r, 8) == key) { *bytes = pe_word(r, 0) & 0xFFFFFF; return blob + (pe_word(r, 4) & 0xFFFFFF); }
    return NULL;
}

/* One rectangle of an effect picture: type, x, y, w, h and its pixels; 0 when there are no more. */
typedef struct PeFxRect { int type; unsigned x, y, w, h; const uint8_t *pixels; } PeFxRect;
static int pe_rect(const uint8_t *blob, unsigned i, PeFxRect *out) {
    uint32_t bytes;
    const uint8_t *r = pe_keyed(blob, PE_FX_KEY + 4 * i, &bytes);
    if (!r) return 0;
    const uint32_t src = pe_word(r, 4), at = pe_word(r, 8);
    *out = (PeFxRect){r[3], at >> 10 & 0x7FF, at >> 21, at & 0x3FF, src >> 24 ? src >> 24 : 256, r + (src & 0xFFFFFF)};
    return 1;
}

int pe_rand_fx_has(const uint8_t *blob, unsigned type) {
    PeFxRect r;
    for (unsigned i = 0; pe_rect(blob, i, &r); ++i) if (r.type == (int)type) return 1;
    return 0;
}

void pe_rand_fx_clear(void) {
    memset(s_picture, 0, sizeof s_picture);
    memset(s_used, 0, sizeof s_used);
    if (s_glow && g_RoomPairedGlowPacket__paired == s_glow) g_RoomPairedGlowPacket__paired = NULL;
    free(s_glow);
    s_glow = NULL;
    s_missing = 0;
}

unsigned pe_rand_fx_missing(void) { return s_missing; }

void pe_rand_fx_own(const uint8_t *room, unsigned type) {
    PeFxRect r;
    for (unsigned i = 0; pe_rect(room, i, &r); ++i)
        if (r.type == (int)type && r.x == PE_FX_X)
            for (unsigned p = 0; p < PE_FX_PLACES; ++p)
                if (r.y < PE_FX_Y + (p + 1) * PE_FX_H && r.y + r.h > PE_FX_Y + p * PE_FX_H) s_used[p] = 1;
}

int pe_rand_fx_take(const uint8_t *blob, unsigned type) {
    PeFxPicture *to = NULL;
    PeFxRect r;
    unsigned got = 0;
    for (unsigned p = 0; p < PE_FX_PLACES; ++p) if (s_picture[p].type == (int)type) return 1;
    for (unsigned p = PE_FX_PLACES; p-- > 0;) if (!s_used[p] && !s_picture[p].type) to = &s_picture[p];
    ++s_missing;   /* until it is here */
    if (!to) return 0;
    for (unsigned i = 0; pe_rect(blob, i, &r); ++i) {
        if (r.type != (int)type) continue;
        if (r.x == PE_FX_X && r.w == PE_FX_W && r.h == PE_FX_H) { memcpy(to->pixels, r.pixels, sizeof to->pixels); got |= 1; }
        else if (r.x == 0 && r.w == 256 && r.h == PE_FX_ROWS) { memcpy(to->palettes, r.pixels, sizeof to->palettes); got |= 2; }
    }
    if (got != 3) return 0;
    to->type = (int)type;
    --s_missing;
    if (type == PE_FX_GLOW_TYPE && !s_glow) {
        uint32_t bytes;
        const uint8_t *model = pe_keyed(blob, PE_FX_GLOW_KEY, &bytes);
        if (model && (s_glow = malloc(bytes))) memcpy(s_glow, model, bytes);
    }
    return 1;
}

static int pe_fx_hook(void *ctx, void *user) {
    PeHookEffectPicture *h = ctx;
    (void)user;
    for (unsigned p = 0; p < PE_FX_PLACES; ++p) {
        PeFxPicture *pic = &s_picture[p];
        if (!pic->type) continue;
        if (h->type < 0) {   /* the room's own are in place: ours over the ones no script here needs */
            RECT px = {PE_FX_X, (s16)(PE_FX_Y + p * PE_FX_H), PE_FX_W, PE_FX_H}, pal = {0, (s16)(PE_FX_ROW + p * PE_FX_ROWS), 256, PE_FX_ROWS};
            LoadImage(&px, (void *)pic->pixels);
            LoadImage(&pal, (void *)pic->palettes);
            DrawSync(0);
        } else if (h->type == pic->type) h->place = (int)p;
    }
    return 0;
}

/* The glow effect looks its model up in the room's file as it starts, and finds none here. */
static int pe_fx_frame(void *ctx, void *user) {
    (void)ctx;
    (void)user;
    if (s_glow && !g_RoomPairedGlowPacket__paired) g_RoomPairedGlowPacket__paired = s_glow;
    return 0;
}

void pe_rand_fx_register(void) {
    pe_hook_add(PE_HOOK_EFFECT_PICTURE, pe_fx_hook, NULL, PE_PRIORITY_NORMAL, MOD_ID);
    pe_hook_add(PE_HOOK_FRAME, pe_fx_frame, NULL, PE_PRIORITY_NORMAL, MOD_ID);
    pe_hook_add(PE_HOOK_BATTLE_UPDATE, pe_fx_frame, NULL, PE_PRIORITY_NORMAL, MOD_ID);
}
