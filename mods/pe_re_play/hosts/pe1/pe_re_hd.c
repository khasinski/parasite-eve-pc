/* See pe_re_hd.h. */
#include "pe_re_hd.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <psyz/gpu.h>
#include <psyz/video.h>

#include "pe_hd_host.h"
#include "pe_hd_pack.h"
#include "pe_hd_tiles.h"
#include "pe_mod_api.h"

#ifndef PSYZ_MERGED_PRIM_NOP
#define PSYZ_MERGED_PRIM_NOP 0x005A4D50u   /* psyz libgpu.h's packed-stream marker (that header clashes here) */
#endif

/* One piece: the GPU command that selects the tile, then the native quad's words (POLY_FT4). The NOP
 * marker makes the packet a packed command stream on 64-bit builds (libgpu.c). */
typedef struct HdPiecePacket {
    RenderNativeTag tag;
    uint32_t select, key_lo, key_hi, tile_uv, marker;
    uint32_t quad[9];
} HdPiecePacket;
#define QUAD_WORDS 9
#define PIECE_WORDS (5 + QUAD_WORDS)

/* Pieces come from blocks that are never moved, so packets already linked stay put when more are needed. */
#define BLOCK_PIECES 512
#define BLOCKS_MAX 32
typedef struct Block {
    HdPiecePacket piece[BLOCK_PIECES];
} Block;

static struct {
    PeHdTiles tiles;
    int ready;                       /* tiles built for the picture shown */
    int vram_x, vram_y, w, h;
    unsigned opcode;                 /* the GP0 command byte that selects a tile; 0 none yet */
    int no_opcode;
    int load_wait;                   /* frames until another upload try after a refusal */
    int forced_atlases;              /* we turned the GPU's HD tiles on */
    int warned_scale, warned_full;
    Block *blocks[2][BLOCKS_MAX];
    int used[2];                     /* pieces used this frame, per slot */
    int active[2];
} s_hd;

static int select_command(const u_long *words, int available, void *user) {
    (void)user;
    if (available < 4) return -1;
    Psyz_GpuSelectSpriteAtlasTile((uint64_t)(uint32_t)words[1] | ((uint64_t)(uint32_t)words[2] << 32),
                                  (uint32_t)words[0] & 0x7FFFFFu, (uint32_t)words[3] & 255u,
                                  ((uint32_t)words[3] >> 8) & 255u);
    return 4;
}

static int ensure_opcode(void) {
    static const unsigned k_candidates[] = {0xF7, 0xF6, 0xF5, 0xF4, 0xF3};
    if (s_hd.opcode) return 1;
    if (s_hd.no_opcode) return 0;
    for (size_t i = 0; i < sizeof k_candidates / sizeof *k_candidates; i++)
        if (Psyz_GpuRegisterCommandHandlerIfVacant(k_candidates[i], select_command, NULL) >= 0) {
            s_hd.opcode = k_candidates[i];
            return 1;
        }
    s_hd.no_opcode = 1;
    pe_mod_log(NULL, "hd packs: no free GPU command for HD tiles; room pictures stay native");
    return 0;
}

void pe_re_hd_clear(void) {
    pe_hd_tiles_free(&s_hd.tiles);
    s_hd.ready = 0;
    s_hd.active[0] = s_hd.active[1] = 0;
    if (s_hd.forced_atlases) {
        Psyz_GpuSetSpriteAtlasesEnabled(0);
        s_hd.forced_atlases = 0;
    }
}

int pe_re_hd_ready(void) { return s_hd.ready; }

/* "<game>:room/<name>": the game and the room's name. */
static int split_room_id(const char *room_id, char *game, size_t gn, char *room, size_t rn) {
    const char *colon = room_id ? strchr(room_id, ':') : NULL;
    const char *slash = colon ? strrchr(colon, '/') : NULL;
    if (!colon || !slash || colon == room_id || (size_t)(colon - room_id) >= gn || !slash[1]) return -1;
    memcpy(game, room_id, (size_t)(colon - room_id));
    game[colon - room_id] = 0;
    snprintf(room, rn, "%s", slash + 1);
    return 0;
}

static void dump_original(const char *game, const char *key, const uint16_t *pix, int w, int h) {
    if (!pe_hd_host_dump_dir()) return;
    uint8_t *rgba = malloc((size_t)w * (size_t)h * 4);
    if (!rgba) return;
    for (int i = 0; i < w * h; i++) {
        pe_hd_tiles_reference(pix[i], rgba + (size_t)i * 4);
        rgba[i * 4 + 3] = 255;
    }
    pe_hd_host_dump(game, PE_HD_BACKGROUND, key, rgba, w, h);
    free(rgba);
}

void pe_re_hd_picture(const char *room_id, int camera, const uint16_t *pix, int w, int h, int vram_x, int vram_y) {
    pe_re_hd_clear();
    char game[32], room[64], key[PE_HD_KEY_MAX];
    if (!pix || split_room_id(room_id, game, sizeof game, room, sizeof room) ||
        pe_hd_key_room_camera(key, sizeof key, room, camera))
        return;
    dump_original(game, key, pix, w, h);
    pe_hd_host_ensure();
    PeHdHit hit;
    if (!pe_hd_find(game, PE_HD_BACKGROUND, key, &hit)) return;
    PeImage img;
    char why[160] = "";
    if (pe_hd_host_load(hit.path, &img, why, sizeof why) ||
        pe_hd_tiles_build(&s_hd.tiles, pix, w, h, w, img.rgba, img.w, img.h, img.w * 4, why, sizeof why)) {
        pe_mod_log(NULL, "hd packs: %s %s from %s: %s; the original shows", game, key, hit.pack->id, why);
        free(img.rgba);
        return;
    }
    free(img.rgba);
    s_hd.vram_x = vram_x, s_hd.vram_y = vram_y, s_hd.w = w, s_hd.h = h;
    s_hd.ready = 1;
    s_hd.load_wait = 0;
    pe_mod_log(NULL, "hd packs: %s %s from %s", game, key, hit.pack->id);
}

int pe_re_hd_begin(int slot, int allowed) {
    if (slot < 0 || slot > 1) return 0;
    s_hd.used[slot] = 0;
    s_hd.active[slot] = 0;
    if (!allowed || !s_hd.ready || !ensure_opcode()) return 0;
    if (Psyz_VideoGetInternalResolution() < 2) {
        if (!s_hd.warned_scale++) pe_mod_log(NULL, "hd packs: HD pictures need internal resolution 2x or higher; the originals show");
        return 0;
    }
    if (!Psyz_GpuGetSpriteAtlasesEnabled()) {
        Psyz_GpuSetSpriteAtlasesEnabled(1);
        if (!Psyz_GpuGetSpriteAtlasesEnabled()) return 0;
        s_hd.forced_atlases = 1;
        pe_mod_log(NULL, "hd packs: GPU HD tiles turned on while an HD room picture shows");
    }
    if (s_hd.load_wait > 0) {
        s_hd.load_wait--;
        return 0;
    }
    /* present already: returns at once; gone (PE's room changed and the tiles were reset): uploads again */
    int rc = Psyz_GpuLoadSpriteAtlasPixels(s_hd.tiles.key, s_hd.tiles.rgba, s_hd.tiles.width, s_hd.tiles.height,
                                           s_hd.tiles.pitch);
    if (rc != 1) {
        s_hd.load_wait = 120;
        if (!s_hd.warned_full++)
            pe_mod_log(NULL, "hd packs: the GPU took no HD tiles for this picture (%s); the original shows",
                       rc < 0 ? "no room left for tiles" : "no GPU renderer");
        return 0;
    }
    s_hd.active[slot] = 1;
    return 1;
}

static HdPiecePacket *new_piece(int slot) {
    int i = s_hd.used[slot];
    int b = i / BLOCK_PIECES;
    if (b >= BLOCKS_MAX) return NULL;
    if (!s_hd.blocks[slot][b] && !(s_hd.blocks[slot][b] = malloc(sizeof(Block)))) return NULL;
    s_hd.used[slot]++;
    return &s_hd.blocks[slot][b]->piece[i % BLOCK_PIECES];
}

static void link(RenderNativeTag *entry, RenderNativeTag *packet) {
    packet->address = entry->address;
    entry->address = (uintptr_t)packet;
}

void pe_re_hd_link(RenderNativeTag *entry, int slot, RenderTexturedQuad *quad) {
    if (slot < 0 || slot > 1 || !s_hd.active[slot] || !s_hd.ready) {
        link(entry, &quad->tag);
        return;
    }
    /* only an upright, unscaled piece of the picture: corners in order, one screen pixel a texel */
    const int page_x = (quad->tpage & 15) * 64, page_y = ((quad->tpage >> 4) & 1) * 256;
    const int w = (int)quad->u1 - (int)quad->u0, h = (int)quad->v2 - (int)quad->v0;
    const int px = page_x + quad->u0 - s_hd.vram_x, py = page_y + quad->v0 - s_hd.vram_y;
    const int sx = (int16_t)quad->x0, sy = (int16_t)quad->y0;
    if (w <= 0 || h <= 0 || quad->u2 != quad->u0 || quad->u3 != quad->u1 || quad->v1 != quad->v0 ||
        quad->v3 != quad->v2 || quad->x2 != quad->x0 || quad->x3 != quad->x1 || quad->y1 != quad->y0 ||
        quad->y3 != quad->y2 || (int16_t)quad->x1 - sx != w || (int16_t)quad->y2 - sy != h ||
        (quad->tpage >> 7 & 3) != 2) {
        link(entry, &quad->tag);
        return;
    }
    static PeHdPiece pieces[PE_HD_TILES_MAX_CELLS];   /* one frame at a time, on the drawing thread */
    int n = pe_hd_tiles_cut(&s_hd.tiles, px, py, w, h, pieces, PE_HD_TILES_MAX_CELLS);
    if (n <= 0 || s_hd.used[slot] + n > BLOCKS_MAX * BLOCK_PIECES) {
        link(entry, &quad->tag);
        return;
    }
    for (int i = 0; i < n; i++) {
        HdPiecePacket *p = new_piece(slot);
        if (!p) {
            /* no memory for the rest: the native quad covers the whole rectangle under what was linked */
            link(entry, &quad->tag);
            return;
        }
        const PeHdPiece *c = &pieces[i];
        RenderTexturedQuad q = *quad;
        const int x0 = sx + (c->px - px), y0 = sy + (c->py - py);
        const int u0 = quad->u0 + (c->px - px), v0 = quad->v0 + (c->py - py);
        q.x0 = q.x2 = (u16)x0, q.x1 = q.x3 = (u16)(x0 + c->w);
        q.y0 = q.y1 = (u16)y0, q.y2 = q.y3 = (u16)(y0 + c->h);
        q.u0 = q.u2 = (u8)u0, q.u1 = q.u3 = (u8)(u0 + c->w);
        q.v0 = q.v1 = (u8)v0, q.v2 = q.v3 = (u8)(v0 + c->h);
        p->tag.length = PIECE_WORDS;
        p->select = (s_hd.opcode << 24) | ((uint32_t)c->cell & 0x7FFFFFu);
        p->key_lo = (uint32_t)s_hd.tiles.key;
        p->key_hi = (uint32_t)(s_hd.tiles.key >> 32);
        const unsigned tile_u = (unsigned)(c->tile_px + s_hd.vram_x - page_x) & 255u;
        const unsigned tile_v = (unsigned)(c->tile_py + s_hd.vram_y - page_y) & 255u;
        p->tile_uv = tile_u | tile_v << 8;
        p->marker = PSYZ_MERGED_PRIM_NOP;
        memcpy(p->quad, (const uint8_t *)&q + sizeof q.tag, sizeof p->quad);
        link(entry, &p->tag);
    }
}
