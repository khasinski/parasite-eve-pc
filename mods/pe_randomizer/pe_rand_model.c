/* Battle randomizer, models: an enemy actor of one room shows up with another actor's model and animations.
 *
 * An actor of type E (its room-script entity, under 10) takes its model from the room's bank slot E
 * (g_GameState.bank_slots, Scene_LoadMap) and its animation rows from bank_rows[E]. Its textures sit in
 * the enemy area of VRAM: 64 x 128 blocks from x 512, column by column (block 0 = 512,0; 1 = 512,128;
 * 2 = 576,0 ...; 8 at most, up to x 768), one palette row per block, mostly 450 + the block (a few Museum
 * rooms put some at 508 and on, or blocks at y 256: those slots are left alone). The room's bank record
 * for slot E keeps where (its last word, as Scene_LoadMap hands it to Render_SetupEntityPrims): first block
 * (x, y), first palette row, and the block count (the "mode"; 0: not placed in blocks, left alone here).
 * A model's own pages and palettes count from block 0 and row 450, and Render_InitPrimBlock moves each
 * actor's copy of its faces to the record's place, so a model goes anywhere in the area as is. Two slots
 * of one creature may share blocks (Hospital M156, Chrysler M291 / M380, some rat rooms).
 *
 * So a swap, done when the room's banks are filled (PE_HOOK_PLAYER_ROWS, every room load, before the
 * actors spawn): read the source room from the disc (kept until the next room load) and point bank slot E at
 * its model and bank_rows[E] at its rows. The actor keeps its own AI for now, which asks for its own row ids:
 * one the new model doesn't have gets the new model's idle row (2), or its lowest.
 *
 * Its textures go to the host's texture manager ("texture_memory"), in the extra pages the game doesn't use.
 * The room's record can't name those, so the model itself does: the faces of our copy get the new pages and
 * palettes, and the record says "block 0, row 450", which moves them by nothing. Blocks and rows the faces use
 * past the model's own count (the Monkey's thrown prop) come along.
 *
 * Without extra pages (an older renderer) they go to the enemy area, as the game's own do: into the actor's own
 * blocks and rows when they fit and no other slot shares them, else into the free blocks after the room's last
 * one and the free rows after its last one from 450, and the record's word says where. A seed's plan
 * (pe_rand_foes_generate) only makes swaps that fit this way, so it is the same on every build.
 */
#include <stdlib.h>
#include <string.h>
#include "pe_mod_host.h"
#include "pe_game.h"
#include "pe_hooks.h"
#include "pe_disc_assets.h"
#include "pe_shared_services.h"
#include "pe1/game_state.h"
#include "pe1/psyq_gpu.h"
#include "pe1/render_setup.h"
#include "pe1/scene_room.h"
#include "pe_randomizer.h"

#define MOD_ID "pe_randomizer"
enum { PE_RAND_MODELS = 512, PE_RAND_TYPES = 10, PE_RAND_BLOCKS = 8, PE_RAND_ROWS = 48, PE_RAND_IDLE_ROW = 2, PE_RAND_PAL_ROW = 450 };

typedef struct PeRandModelMap {
    uint16_t room, from_room;
    uint8_t entity, from_entity;
} PeRandModelMap;
static PeRandModelMap s_map[PE_RAND_MODELS];
static unsigned s_map_count;
/* The source rooms of the swaps done at the last room load, and what each bank slot was given. */
static PeRoomBlobs s_rooms[PE_RAND_TYPES];
static unsigned s_room_count;
static void *s_given[PE_RAND_TYPES];
static PeTexHandle s_textures[PE_RAND_TYPES];   /* by bank slot; none: the swap is in the enemy area */

static uint32_t pe_word(const uint8_t *p, uint32_t at) { uint32_t v; memcpy(&v, p + at, 4); return v; }

/* A blob's records of one directory field: 12 bytes each (TIMs: 20). */
static const uint8_t *pe_records(const uint8_t *blob, uint32_t field, unsigned *count) {
    const uint32_t desc = pe_word(blob, pe_word(blob, 4) + field);
    *count = desc >> 22;
    return blob + (desc & 0x3FFFFF);
}

static int pe_block(unsigned x, unsigned y) { return x >= 512 && x < 768 && y < 256 ? (int)((x - 512) / 64 * 2 + y / 128) : -1; }

/* A bank record's place: first block, block count; -1 if it isn't placed in the enemy area. */
static int pe_place(uint32_t word, int *count) {
    *count = (word >> 8) & 0xF;
    return *count ? pe_block((word >> 6) & 0x3C0, (word >> 9) & 0x180) : -1;
}

static unsigned pe_pal(uint32_t word) { return ((word >> 18) & 0xFF) + 0x1C0; }

static uint32_t pe_placed(uint32_t word, int block, int count, unsigned row) {
    const unsigned x = 512 + block / 2 * 64, y = block % 2 * 128;
    word &= ~(0xFu << 8 | 0xFu << 12 | 3u << 16 | 0xFFu << 18);
    return word | (uint32_t)count << 8 | (x >> 6) << 12 | (y >> 7) << 16 | (row - 0x1C0) << 18;
}

static uint8_t *pe_bank_record(const uint8_t *data, unsigned slot) {
    unsigned n;
    const uint8_t *r = pe_records(data, 0x0C, &n);
    for (unsigned i = 0; i < n; ++i, r += 12) if (r[7] == slot) return (uint8_t *)r;
    return NULL;
}

/* A model's blocks and palette rows, as the source room loads them: block k at column k / 2, row k % 2 * 128. */
typedef struct PeRandPicture {
    uint16_t pixels[PE_RAND_BLOCKS / 2 * 64 * 256];
    uint16_t palettes[PE_RAND_BLOCKS * 256];
    uint8_t pixel_set[PE_RAND_BLOCKS / 2 * 64 * 256], palette_set[PE_RAND_BLOCKS * 256];   /* what its TIMs cover */
} PeRandPicture;
static PeRandPicture s_picture;

/* The parts of one rectangle of a TIM record in blocks [from, from + PE_RAND_BLOCKS) and in palette rows
 * [from_row, from_row + PE_RAND_BLOCKS), as blocks and rows from 0 on. */
static void pe_take_rect(const uint8_t *pixels, uint32_t rect, unsigned h, int from, unsigned from_row) {
    const unsigned x = (rect >> 10) & 0x7FF, y = rect >> 21, w = rect & 0x3FF;
    for (unsigned r = 0; r < h; ++r)
        for (unsigned c = 0; c < w; ++c) {
            const uint8_t *px = pixels + 2 * ((size_t)r * w + c);
            const int b = pe_block(x + c, y + r) - from;
            if (x + c >= 512) {
                if (b >= 0) {
                    const unsigned at = (unsigned)(b % 2 * 128 + (int)((y + r) % 128)) * (PE_RAND_BLOCKS / 2 * 64) + (unsigned)b / 2 * 64 + (x + c) % 64;
                    memcpy(&s_picture.pixels[at], px, 2);
                    s_picture.pixel_set[at] = 1;
                }
            } else if (x + c < 256 && y + r >= from_row && y + r < from_row + PE_RAND_BLOCKS) {
                memcpy(&s_picture.palettes[(y + r - from_row) * 256 + x + c], px, 2);
                s_picture.palette_set[(y + r - from_row) * 256 + x + c] = 1;
            }
        }
}

static void pe_take_tims(const uint8_t *blob, int from, unsigned from_row) {
    unsigned n;
    const uint8_t *r = pe_records(blob, 0x28, &n);
    for (unsigned i = 0; i < n; ++i, r += 20) {
        const uint32_t src = pe_word(r, 4), sec = pe_word(r, 12);
        const uint8_t *pixels = blob + (src & 0xFFFFFF);
        pe_take_rect(pixels, pe_word(r, 8), src >> 24 ? src >> 24 : 256, from, from_row);
        if (sec & 0xFFFFFF) pe_take_rect(pixels + (sec & 0xFFFFFF), pe_word(r, 16), sec >> 24, from, from_row);
    }
}

/* The picture's first `count` blocks and rows into the enemy area, over what its TIMs cover only: rooms keep
 * pieces of their own picture in the rest. */
static void pe_put_in_area(int block, int count, unsigned row) {
    static uint16_t piece[64 * 128];
    for (int b = 0; b < count; ++b) {
        RECT dst = {(s16)(512 + (block + b) / 2 * 64), (s16)((block + b) % 2 * 128), 64, 128};
        RECT pal = {0, (s16)(row + b), 256, 1};
        StoreImage(&dst, (void *)piece);
        DrawSync(0);
        for (unsigned i = 0; i < 64 * 128; ++i) {
            const unsigned at = ((unsigned)b % 2 * 128 + i / 64) * (PE_RAND_BLOCKS / 2 * 64) + (unsigned)b / 2 * 64 + i % 64;
            if (s_picture.pixel_set[at]) piece[i] = s_picture.pixels[at];
        }
        LoadImage(&dst, (void *)piece);
        DrawSync(0);
        StoreImage(&pal, (void *)piece);
        DrawSync(0);
        for (unsigned i = 0; i < 256; ++i)
            if (s_picture.palette_set[b * 256 + i]) piece[i] = s_picture.palettes[b * 256 + i];
        LoadImage(&pal, (void *)piece);
        DrawSync(0);
    }
}

/* ---- the extra pages ---- */

static const PeTexApi *pe_tex_api(void) { return pe_service_get(PE_TEX_SERVICE, PE_TEX_SERVICE_VERSION); }

/* Face i's UV record: the quads' (16 bytes), then the triangles' (12), after the matrix commands
 * (Render_SetupEntityPrims). Both start with u0 v0, palette, u1 v1, page. */
static uint8_t *pe_face(uint8_t *model, unsigned i) {
    const RenderObjectHeader *h = (const RenderObjectHeader *)model;
    const unsigned faces = h->packet34_count + h->packet28_count;
    uint8_t *uv = model + sizeof *h + h->part_count * sizeof(RenderObjectPart) +
                  h->vertex_count * (sizeof(RenderVec3s) + sizeof(u32)) +
                  (faces + h->packet24_count + h->packet1c_count) * sizeof(RenderPrimitiveDescriptor) +
                  (2 + 2 * h->part_count + 1) * sizeof(RenderVec3s) + (((unsigned)h->matrix_command_bytes + 3) & ~3u);
    return i < h->packet34_count ? uv + i * sizeof(RenderQuadTexture)
         : i < faces ? uv + h->packet34_count * sizeof(RenderQuadTexture) + (i - h->packet34_count) * sizeof(RenderTriTexture) : NULL;
}

static uint16_t pe_half(const uint8_t *p) { uint16_t v; memcpy(&v, p, 2); return v; }

static void pe_texture_gone(PeTexHandle handle, PeTexEvictReason reason, void *user) {
    PeTexHandle *held = user;
    (void)reason;
    if (*held == handle) *held = PE_TEX_INVALID;
}

/* The picture into the extra pages for bank slot `entity`, and the model's faces pointed at it. 0: no such
 * pages, no room there, or a face this can't move; the model is as it was. */
static int pe_put_in_extra(uint8_t *model, unsigned entity, int count) {
    const PeTexApi *api = pe_tex_api();
    int blocks = count, rows = count;
    uint8_t *f;
    if (!api) return 0;
    for (unsigned i = 0; (f = pe_face(model, i)); ++i) {
        const unsigned page = pe_half(f + 6), clut = pe_half(f + 2);
        const int block = (int)((page & 15) - 8) * 2 + f[1] / 128, row = (int)(clut >> 6) - PE_RAND_PAL_ROW;
        if ((page & 0xFE10) || block < 0 || block >= PE_RAND_BLOCKS || row < 0 || row >= PE_RAND_BLOCKS || (clut & 63) > 15)
            return 0;
        if (block >= blocks) blocks = block + 1;
        if (row >= rows) rows = row + 1;
    }
    /* 8 bits a texel: only so that a palette row is 256 wide, as these are; each face keeps its own depth. */
    static uint16_t pixels[sizeof s_picture.pixels / 2];
    const int w = (blocks + 1) / 2 * 64, h = blocks > 1 ? 256 : 128;
    for (int y = 0; y < h; ++y) memcpy(pixels + y * w, &s_picture.pixels[y * (PE_RAND_BLOCKS / 2 * 64)], 2 * (size_t)w);
    PeTexPlacement at = {.struct_size = sizeof at};
    /* for the session, not the room: the manager ends a room's textures after the new room has loaded, so
     * they would go at once. pe_rand_model_release lets go of them at the next load. */
    s_textures[entity] = api->alloc(&(PeTexRequest){.struct_size = sizeof(PeTexRequest), .owner = MOD_ID, .tag = "swapped enemy",
        .kind = PE_TEX_KIND_MODEL, .scope = PE_TEX_SCOPE_SESSION, .flags = PE_TEX_FLAG_EXTRA_ONLY, .bpp = PE_TEX_8BPP,
        .tex_w = w, .tex_h = h, .pixels = pixels, .clut_count = rows, .cluts = s_picture.palettes,
        .priority = PE_TEX_PRI_NORMAL, .on_evict = pe_texture_gone, .evict_user = &s_textures[entity]}, &at);
    if (!s_textures[entity]) return 0;
    for (unsigned i = 0; (f = pe_face(model, i)); ++i) {
        const unsigned page = pe_half(f + 6), clut = pe_half(f + 2);
        const uint16_t to_page = (uint16_t)((pe_tex_tpage_col(at.tpage, (int)(page & 15) - 8) & (PE_TEX_TPAGE_BANK_MASK | 0x1F)) | (page & 0x1E0));
        const uint16_t to_clut = (uint16_t)(pe_tex_clut_row(at.clut_base, (int)(clut >> 6) - PE_RAND_PAL_ROW) + (clut & 63));
        memcpy(f + 6, &to_page, 2);
        memcpy(f + 2, &to_clut, 2);
    }
    return 1;
}

int pe_rand_model_force(unsigned room, unsigned entity, unsigned from_room, unsigned from_entity) {
    if (s_map_count == PE_RAND_MODELS || entity >= 10 || from_entity >= 10) return 0;
    s_map[s_map_count++] = (PeRandModelMap){(uint16_t)room, (uint16_t)from_room, (uint8_t)entity, (uint8_t)from_entity};
    return 1;
}

void pe_rand_model_clear(void) { s_map_count = 0; }

static void pe_rand_model_release(void) {
    for (unsigned i = 0; i < s_room_count; ++i) pe_disc_room_free(&s_rooms[i]);
    s_room_count = 0;
    memset(s_given, 0, sizeof(s_given));
    const PeTexApi *api = pe_tex_api();
    for (unsigned e = 0; e < PE_RAND_TYPES; ++e) {
        const PeTexHandle handle = s_textures[e];
        s_textures[e] = PE_TEX_INVALID;
        if (handle && api) api->release(handle);
    }
}

int pe_rand_model_apply(int room) {
    uint8_t *assets = (uint8_t *)g_GameState.loaded_scene_assets;
    unsigned n, done = 0;
    int end = 0, rows_end = 0;   /* the first free block, and free palette row (from 450) */
    if (!assets) return 0;
    /* Still the same load: done already. A new load resets the slots its room has; a slot it doesn't
     * have keeps the old pointer, so the room must have that slot too. */
    for (unsigned e = 0; e < 10; ++e)
        if (s_given[e]) { if (g_GameState.bank_slots[e] == s_given[e] && pe_bank_record(assets, e)) return 0; break; }
    pe_rand_model_release();
    const uint8_t *r = pe_records(assets, 0x0C, &n);
    for (unsigned i = 0; i < n; ++i, r += 12) {               /* the room's blocks and palette rows in use */
        int count, block = pe_place(pe_word(r, 8), &count), row = (int)pe_pal(pe_word(r, 8)) - PE_RAND_PAL_ROW;
        if (block >= 0 && block + count > end) end = block + count;
        if (count && row >= 0 && row < PE_RAND_BLOCKS && row + count > rows_end) rows_end = row + count;
    }
    for (unsigned m = 0; m < s_map_count; ++m) {
        const PeRandModelMap *map = &s_map[m];
        uint8_t *mine = map->room == room ? pe_bank_record(assets, map->entity) : NULL;
        int count, block = mine ? pe_place(pe_word(mine, 8), &count) : -1, from_count;
        if (block < 0 || s_given[map->entity] || s_room_count == PE_RAND_TYPES) continue;
        PeRoomBlobs *src = &s_rooms[s_room_count];
        if (!pe_disc_room(map->from_room, src)) continue;
        const uint8_t *theirs = pe_bank_record(src->data, map->from_entity);
        const int from = theirs ? pe_place(pe_word(theirs, 8), &from_count) : -1;
        int extra = 0, own = from_count <= count;              /* its own blocks, unless another slot shares them */
        unsigned pal_row = pe_pal(pe_word(mine, 8));
        uint8_t *model = NULL;
        if (from >= 0) {
            memset(&s_picture, 0, sizeof s_picture);
            pe_take_tims(src->scratch, from, pe_pal(pe_word(theirs, 8)));
            pe_take_tims(src->texture, from, pe_pal(pe_word(theirs, 8)));
            model = src->data + (pe_word(theirs, 4) & 0xFFFFFF);
            extra = pe_put_in_extra(model, map->entity, from_count);
        }
        const uint8_t *other = pe_records(assets, 0x0C, &n);
        for (unsigned i = 0; i < n && own; ++i, other += 12) {
            int c, b = other == mine ? -1 : pe_place(pe_word(other, 8), &c);
            if (b >= 0 && b < block + count && block < b + c) own = 0;
        }
        if (from < 0 || (!extra && !own && (end + from_count > PE_RAND_BLOCKS || rows_end + from_count > PE_RAND_BLOCKS))) {
            pe_log("rand_model", "map=%d e%u: M%03u e%u doesn't fit", room, map->entity, map->from_room, map->from_entity);
            pe_disc_room_free(src);
            continue;
        }
        ++s_room_count;
        if (extra) { block = 0; pal_row = PE_RAND_PAL_ROW; }   /* the faces have the place: moved by nothing */
        else if (!own) { block = end; end += from_count; pal_row = PE_RAND_PAL_ROW + (unsigned)rows_end; rows_end += from_count; }
        if (!extra) pe_put_in_area(block, from_count, pal_row);
        const uint32_t word = pe_placed(pe_word(mine, 8), block, from_count, pal_row);
        memcpy(mine + 8, &word, 4);
        void *rows[PE_RAND_ROWS] = {0}, *idle = NULL;
        const uint8_t *row = pe_records(src->data, 0x10, &n);
        for (unsigned i = 0; i < n; ++i, row += 12)
            if (row[11] == map->from_entity && row[7] < PE_RAND_ROWS) rows[row[7]] = src->data + (pe_word(row, 4) & 0xFFFFFF);
        for (unsigned i = PE_RAND_ROWS; i-- > 0;) if (rows[i]) idle = rows[i];   /* the lowest */
        if (rows[PE_RAND_IDLE_ROW]) idle = rows[PE_RAND_IDLE_ROW];
        for (unsigned i = 0; i < PE_RAND_ROWS; ++i)
            g_GameState.bank_rows[map->entity][i] = rows[i] ? rows[i] : g_GameState.bank_rows[map->entity][i] ? idle : NULL;
        g_GameState.bank_slots[map->entity] = s_given[map->entity] = model;
        if (extra) pe_log("rand_model", "map=%d e%u model of M%03u e%u, extra pages", room, map->entity, map->from_room, map->from_entity);
        else pe_log("rand_model", "map=%d e%u model of M%03u e%u, blocks %d-%d", room, map->entity, map->from_room,
                    map->from_entity, block, block + from_count - 1);
        ++done;
    }
    return (int)done;
}

static int pe_rand_model_rows(void *ctx, void *user) {
    (void)ctx;
    (void)user;
    if (s_map_count || s_room_count) pe_rand_model_apply(pe_room_number());
    return 0;
}

void pe_rand_model_register(void) {
    pe_hook_add(PE_HOOK_PLAYER_ROWS, pe_rand_model_rows, NULL, PE_PRIORITY_NORMAL, MOD_ID);
}
