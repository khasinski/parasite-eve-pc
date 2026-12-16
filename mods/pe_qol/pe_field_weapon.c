#include <string.h>
#include <libgpu.h>
#include "pe1/scene_dispatch.h"
#include <psyz/gpu.h>

#include "pe_game.h"
#include "pe_mod_host.h"
#include "pe_mod_menu.h"
#include "pe_pages.h"
#include "pe_services.h"
#include "pe_shared_services.h"
#include "pe1/battle.h"
#include "pe1/cdrom.h"
#include "pe1/entity_frame_update.h"
#include "pe1/game_state.h"
#include "pe1/item_ids.h"
#include "pe1/pe_image.h"
#include "pe1/player_entity.h"
#include "pe1/render_buffers.h"
#include "pe1/render_setup.h"
#include "pe1/scene_assets.h"

enum { MODEL_SECTORS = 9, MODEL_OFFSET = 8, TEXTURE_SECTORS = 3, TEXTURE_RECORDS = 11 };

typedef struct PeFieldWeaponBank {
    unsigned model_sector, model_sectors, texture_sector, texture_sectors, texture_records;
    uint64_t model_hash, texture_hash;
} PeFieldWeaponBank;

/* Native 29-part USA battle banks for firearm kinds 1–6. The room renderer
 * normally uploads the corresponding texture bank on story days 2?6. */
static const PeFieldWeaponBank s_weapon_banks[] = {
    {483, 6, 537, 2, 7, UINT64_C(0xedfea82fb1090b62), UINT64_C(0x7bff210bb5a251f4)},
    {489, 8, 539, 2, 7, UINT64_C(0x5eeac8b8a4501434), UINT64_C(0x9372720fc7e6d467)},
    {497, 6, 541, 3, 10, UINT64_C(0x7d74c13d9f980f85), UINT64_C(0xcca2a0da10a917df)},
    {503, 7, 544, 3, 10, UINT64_C(0xd1da63863bb758eb), UINT64_C(0xede0135c000519ef)},
    {510, 9, 547, 3, 11, UINT64_C(0xa85a3697ef0fbf19), UINT64_C(0xfc17e4a2618d8029)},
    {519, 7, 550, 3, 7, UINT64_C(0xc3aec2d2d2080d06), UINT64_C(0xe43df39fcca5e86f)},
};

/* The same for her evening dress (31 parts), her own clothes in the Opera scene. The textures are shared. No row
 * for handguns: the scene's own pose is the handgun's. */
static const PeFieldWeaponBank s_opera_banks[] = {
    {434, 8, 539, 2, 7, UINT64_C(0x414479226f795bf1), UINT64_C(0x9372720fc7e6d467)},
    {442, 6, 541, 3, 10, UINT64_C(0x0e5d64c0a0879e9c), UINT64_C(0xcca2a0da10a917df)},
    {448, 8, 544, 3, 10, UINT64_C(0x963ddaecb2b271f5), UINT64_C(0xede0135c000519ef)},
    {456, 8, 547, 3, 11, UINT64_C(0x81fc430d5d9dd7cd), UINT64_C(0xfc17e4a2618d8029)},
    {464, 8, 550, 3, 7, UINT64_C(0x2b0ff029828ba9fa), UINT64_C(0xe43df39fcca5e86f)},
};

static const PeFieldWeaponBank *pe_field_bank(const ItemDataRecord *weapon) {
    return weapon && weapon->kind >= 1 && weapon->kind <= 7 ?
        &s_weapon_banks[weapon->kind == 7 ? 0 : weapon->kind - 1] : NULL;
}

/* The bank for the body she has on: her usual one, which every costume but the dress is built on, or the dress. */
static const PeFieldWeaponBank *pe_opera_bank(const ItemDataRecord *weapon) {
    const RenderObjectHeader *body = g_PlayerEntity ? g_PlayerEntity->render_object.header : NULL;
    if (!body || !weapon || weapon->kind < 2 || weapon->kind > 6) return NULL;
    return body->part_count == 31 ? &s_opera_banks[weapon->kind - 2] : body->part_count == 29 ? pe_field_bank(weapon) : NULL;
}

enum {
    PE_FIELD_WEAPON_VANILLA = 0,
    PE_FIELD_WEAPON_EQUIPPED = 1,
    PE_FIELD_WEAPON_UNARMED = 2,
    PE_FIELD_WEAPON_MODES = 3,
};
static const char *const s_mode_names[PE_FIELD_WEAPON_MODES] = {
    "Off", "Equipped", "Unarmed",
};
/* Stored under the existing "Visible field weapons" label so 0=Off and 1=Equipped stay compatible. */
static int s_mode = PE_FIELD_WEAPON_EQUIPPED;
/* Keep the Opera prototype off until the cutscene option is ready to expose. */
static int s_cutscene_enabled;
static int s_opera_ready;          /* this room's weapon: 0 not tried, 1 ready, -1 the game's own stays */
static int s_opera_pose_applied;   /* this frame */
static int s_opera_logged;
static RenderObjectEntity s_opera_rifle;
static _Alignas(RenderPrimHead) u8 s_opera_work[64 * 1024];
enum { OPERA_MAP = 0xA80002C8u, OPERA_RAISE = 31, OPERA_FLINCH = 32, PAGE_W = 64, PAGE_H = 256 };
/* The weapon's pieces of its battle texture page, put together, and where on that page they were. */
static u16 s_opera_image[PAGE_W * PAGE_H];
static RECT s_opera_box;
static u16 s_opera_palette[TEXTURE_RECORDS][16];
static u16 s_opera_clut[TEXTURE_RECORDS];
static PeTexHandle s_opera_texture;    /* held by the host's texture manager for the length of the room */
static PeTexPlacement s_opera_place;

static int s_prepared;
static const PeFieldWeaponBank *s_bank;
static const PeFieldWeaponBank *s_field_rifle_bank;
static RenderAnimationDataHeader *s_carry_animation;
static RenderAnimationDataHeader *s_aim_animation;
static int s_drew_rifle;
static const RenderObjectEntity *s_field_rifle_owner;
static int s_field_handoff_logged;
static const PeFieldWeaponBank *s_reported_draw;
static RenderObjectEntity s_rifle;
static _Alignas(u32) u8 s_model[MODEL_SECTORS * 2048];
static _Alignas(RenderPrimHead) u8 s_work[64 * 1024];
static _Alignas(u32) u8 s_texture[TEXTURE_SECTORS * 2048];
static const TimUploadRecord *s_records;

static void pe_opera_texture_release(void);

static int pe_retry_rifle(void *ctx, void *user) {
    (void)ctx;
    (void)user;
    /* The texture went with the last room. */
    pe_opera_texture_release();
    s_opera_ready = 0;
    s_opera_logged = 0;
    s_field_rifle_owner = NULL;
    s_field_handoff_logged = 0;
    if (!s_prepared) s_bank = NULL;
    return 0;
}

static uint64_t pe_asset_hash(const u8 *data, size_t size) {
    uint64_t hash = UINT64_C(14695981039346656037);
    for (size_t i = 0; i < size; i++) {
        hash ^= data[i];
        hash *= UINT64_C(1099511628211);
    }
    return hash;
}

static int pe_field_base_context(void) {
    /* Bit 1 hides the stock prop. Bit 3 can be set during native locomotion. */
    return pe_game_loaded() && pe_free_field() &&
        !(g_FieldMoveLock & ~0xau) && !g_GameState.scene_init_subphase;
}

static int pe_field_unarmed_context(void) {
    return s_mode == PE_FIELD_WEAPON_UNARMED && pe_field_base_context();
}

static int pe_field_context(void) {
    const PeCostumesApi *costumes = pe_service_get("costumes", 1);
    const ItemDataRecord *weapon = pe_equipped(0);
    return s_mode == PE_FIELD_WEAPON_EQUIPPED && g_GameRegion == PE_REGION_USA &&
        pe_field_base_context() && (!costumes || !costumes->worn()) && pe_field_bank(weapon);
}

static int pe_opera_context(void) {
    return s_cutscene_enabled && g_GameRegion == PE_REGION_USA &&
        (unsigned)g_SceneDispatchToken == OPERA_MAP &&
        pe_game_loaded() && !(g_GameStateFlags & 2) && !g_GameState.scene_init_subphase &&
        pe_opera_bank(pe_equipped(0));
}

/* Her aim with this weapon (bank row 8): the worn costume's own, or the game's for her body. */
static RenderAnimationDataHeader *pe_opera_aim(void) {
    const PeCostumesApi *costumes = pe_service_get("costumes", 1);
    const int parts = g_PlayerEntity->render_object.header->part_count;
    RenderAnimationDataHeader *own = costumes && costumes->worn() && costumes->weapon_move ?
        (RenderAnimationDataHeader *)costumes->weapon_move(pe_equipped(0)->kind, 8) : NULL;
    RenderAnimationDataHeader *aim = own ? own : s_aim_animation;
    return aim && aim->last_bone_index + 1 == parts && aim->frame_count ? aim : NULL;
}

static const PeTexApi *pe_tex_api(void) { return pe_service_get(PE_TEX_SERVICE, PE_TEX_SERVICE_VERSION); }

static void pe_opera_texture_release(void) {
    const PeTexApi *tex = pe_tex_api();
    if (s_opera_texture && tex) tex->release(s_opera_texture);
    s_opera_texture = PE_TEX_INVALID;
}

static int pe_opera_texture_held(void) {
    const PeTexApi *tex = pe_tex_api();
    PeTexPlacement at = {.struct_size = sizeof at};
    return s_opera_texture && tex && tex->get(s_opera_texture, &at) == 0;
}

/* Extra pages only: without them, or with no room there, the scene keeps the game's own prop. */
static int pe_opera_texture_load(void) {
    const PeTexApi *tex = pe_tex_api();
    pe_opera_texture_release();
    if (!tex) return 0;
    s_opera_place = (PeTexPlacement){.struct_size = sizeof s_opera_place};
    s_opera_texture = tex->alloc(&(PeTexRequest){
        .struct_size = sizeof(PeTexRequest), .owner = "pe_qol", .tag = "opera scene weapon",
        .kind = PE_TEX_KIND_MODEL, .scope = PE_TEX_SCOPE_ROOM,
        .flags = PE_TEX_FLAG_EXTRA_ONLY | PE_TEX_FLAG_ALLOW_SUBPAGE, .bpp = PE_TEX_4BPP,
        .tex_w = s_opera_box.w, .tex_h = s_opera_box.h, .pixels = s_opera_image,
        .clut_count = (int)s_bank->texture_records, .cluts = s_opera_palette[0], .priority = PE_TEX_PRI_NORMAL,
    }, &s_opera_place);
    pe_log("cutscene_weapon", s_opera_texture ? "Opera scene weapon texture loaded" :
        "no texture memory for the Opera scene weapon; the game's own stays");
    return s_opera_texture != PE_TEX_INVALID;
}

static int pe_opera_palette_slot(u16 clut) {
    /* The last of two with one place: its upload is the one that stays there. */
    for (int i = (int)s_bank->texture_records - 1; i >= 0; i--)
        if (s_opera_clut[i] == clut) return i;
    return -1;
}

/* Point one face of the weapon at its texture's place; its blend mode (page bits 5 and 6) stays. */
static int pe_opera_remap(u16 *clut, u16 *page, u8 *u, u8 *v, int vertices) {
    const int slot = pe_opera_palette_slot(*clut);
    const int left = (s_opera_box.x - (*page & 15) * PAGE_W) * 4, top = s_opera_box.y - (*page >> 4 & 1) * PAGE_H;
    if (slot < 0 || *page & 0x180) return 0;                     /* 4-bit textures only */
    for (int i = 0; i < vertices; i++) {
        const int x = u[i] - left, y = v[i] - top;
        if (x < 0 || x >= s_opera_box.w * 4 || y < 0 || y >= s_opera_box.h) return 0;
        u[i] = (u8)(x + s_opera_place.u_offset);
        v[i] = (u8)(y + s_opera_place.v_offset);
    }
    *page = (u16)(s_opera_place.tpage | (*page & 0x60));
    *clut = pe_tex_clut_row(s_opera_place.clut_base, slot);
    return 1;
}

static RECT pe_opera_piece(const TimUploadRecord *tim) {
    const u32 packed = tim->image_rectangle;
    return (RECT){(short)((packed >> 10) & 0x7ff), (short)(packed >> 21), (short)(packed & 0x3ff),
                  (short)tim->image_source.bytes.height};
}

static int pe_opera_prepare(void) {
    const int count = (int)s_bank->texture_records;
    int right = 0, bottom = 0;
    s_opera_box = pe_opera_piece(s_records);
    for (int i = 0; i < count; i++) {
        const RECT at = pe_opera_piece(&s_records[i]);
        if (at.x < s_opera_box.x) s_opera_box.x = at.x;
        if (at.y < s_opera_box.y) s_opera_box.y = at.y;
        if (at.x + at.w > right) right = at.x + at.w;
        if (at.y + at.h > bottom) bottom = at.y + at.h;
    }
    s_opera_box.w = (short)(right - s_opera_box.x);
    s_opera_box.h = (short)(bottom - s_opera_box.y);
    if (s_opera_box.w > PAGE_W || s_opera_box.h > PAGE_H) return 0;
    memset(s_opera_image, 0, sizeof s_opera_image);
    for (int i = 0; i < count; i++) {
        const TimUploadRecord *tim = &s_records[i];
        const RECT at = pe_opera_piece(tim);
        const u8 *image = s_texture + (tim->image_source.offsetAndHeight & 0xffffff);
        for (int row = 0; row < at.h; row++)
            memcpy(&s_opera_image[(at.y - s_opera_box.y + row) * s_opera_box.w + at.x - s_opera_box.x],
                   image + 2 * row * at.w, 2u * (unsigned)at.w);
        const u32 palette = tim->secondary_rectangle;
        s_opera_clut[i] = GetClut((palette >> 10) & 0x7ff, palette >> 21);
        memcpy(s_opera_palette[i], image + (tim->secondary_source.offsetAndHeight & 0xffffff), 32);
    }
    if (!pe_opera_texture_load()) return 0;

    s8 *texture_setup;
    Render_SetupEntityPrims(&s_opera_rifle, (RenderObjectHeader *)(s_model + MODEL_OFFSET),
                            s_opera_work, 0x2c0, 0x80, 0, 0x1c2, 0, &texture_setup, 1);
    s_opera_rifle.shade = 0x80;
    s_opera_rifle.lightNegativeY = 0xc;
    s_opera_rifle.lightPositiveY = 0x18;
    s_opera_rifle.animation_source = &g_PlayerEntity->render_object;
    s_opera_rifle.animation_state = 3;
    s_opera_rifle.animation_id = 0x12;
    Render_InitRoomPrimState(&s_opera_rifle);
    Render_DrawWithAnim(&s_opera_rifle, NULL, 0, &g_RenderLightingState);   /* lights it, as the game lights its prop */
    RenderPacket34 *quad = (RenderPacket34 *)s_opera_rifle.primitive_buffer;
    for (int i = 0; i < 2 * s_opera_rifle.header->packet34_count; i++, quad++) {
        u8 u[] = {quad->u0, quad->u1, quad->u2, quad->u3};
        u8 v[] = {quad->v0, quad->v1, quad->v2, quad->v3};
        if (!pe_opera_remap(&quad->clut, &quad->page_bits, u, v, 4)) return 0;
        quad->u0 = u[0]; quad->u1 = u[1]; quad->u2 = u[2]; quad->u3 = u[3];
        quad->v0 = v[0]; quad->v1 = v[1]; quad->v2 = v[2]; quad->v3 = v[3];
    }
    RenderPacket28 *tri = (RenderPacket28 *)quad;
    for (int i = 0; i < 2 * s_opera_rifle.header->packet28_count; i++, tri++) {
        u8 u[] = {tri->u0, tri->u1, tri->u2};
        u8 v[] = {tri->v0, tri->v1, tri->v2};
        if (!pe_opera_remap(&tri->clut, &tri->page_bits, u, v, 3)) return 0;
        tri->u0 = u[0]; tri->u1 = u[1]; tri->u2 = u[2];
        tri->v0 = v[0]; tri->v1 = v[1]; tri->v2 = v[2];
    }
    return 1;
}

static void pe_opera_setup(void) {
    s_opera_ready = pe_opera_prepare() ? 1 : -1;
    if (s_opera_ready < 0) pe_opera_texture_release();
}

static int pe_prepare_rifle(void *ctx, void *user) {
    (void)ctx;
    (void)user;
    if (s_drew_rifle && s_reported_draw != s_field_rifle_bank) {
        pe_log("field_weapon", "USA battle attachment drawn with resident textures (kind %u)",
               (unsigned)(s_field_rifle_bank - s_weapon_banks) + 1);
        s_reported_draw = s_field_rifle_bank;
    }
    s_opera_pose_applied = 0;
    const int opera = pe_opera_context();
    const PeFieldWeaponBank *bank = opera ? pe_opera_bank(pe_equipped(0)) :
        pe_field_context() ? pe_field_bank(pe_equipped(0)) : NULL;
    if (!bank) return 0;
    if (s_bank == bank) {
        if (s_prepared && opera && !s_opera_ready) pe_opera_setup();
        return 0;
    }
    s_bank = bank;
    s_prepared = 0;
    s_opera_ready = 0;
    s_carry_animation = s_aim_animation = NULL;
    const size_t model_bytes = bank->model_sectors * 2048u;
    const size_t texture_bytes = bank->texture_sectors * 2048u;
    if (!CdRom_CopyArchiveSectors(bank->model_sector, s_model, bank->model_sectors) ||
        pe_asset_hash(s_model, model_bytes) != bank->model_hash ||
        !CdRom_CopyArchiveSectors(bank->texture_sector, s_texture, bank->texture_sectors) ||
        pe_asset_hash(s_texture, texture_bytes) != bank->texture_hash)
        return 0;

    const SceneAssetView *view = (const SceneAssetView *)s_texture;
    const SceneAssetDirectory *directory = SCENE_ASSET_AT(view, view->header.directoryOffset);
    s_records = SCENE_ASSET_AT(view, directory->timEntries & 0x3fffff);
    view = (const SceneAssetView *)s_model;
    directory = SCENE_ASSET_AT(view, view->header.directoryOffset);
    const SceneBankAssetRecord *rows = SCENE_ASSET_AT(view, directory->bankRowEntries & 0x3fffff);
    for (unsigned i = 0; i < directory->bankRowEntries >> 22; i++) {
        RenderAnimationDataHeader *clip = SCENE_ASSET_AT(view, rows[i].source.offsetAndId & 0xffffff);
        if (rows[i].source.bytes.id == 5) s_carry_animation = clip;
        if (rows[i].source.bytes.id == 8) s_aim_animation = clip;
    }
    s8 *texture_setup;
    Render_SetupEntityPrims(&s_rifle, (RenderObjectHeader *)(s_model + MODEL_OFFSET),
                            s_work, 0x2c0, 0x80, 0, 0x1c2, 0, &texture_setup, 1);
    s_rifle.shade = 0x80;
    s_rifle.lightNegativeY = 0xc;
    s_rifle.lightPositiveY = 0x18;
    Render_InitRoomPrimState(&s_rifle);
    s_prepared = 1;
    if (opera) pe_opera_setup();
    return 0;
}

static int pe_rectangle_matches(const u16 *vram, const u8 *known, u32 rectangle,
                                unsigned height, const u8 *expected) {
    const unsigned x = (rectangle >> 10) & 0x7ff;
    const unsigned y = rectangle >> 21;
    const unsigned width = rectangle & 0x3ff;
    for (unsigned row = 0; row < height; row++) {
        const size_t start = (y + row) * 1024u + x;
        for (unsigned column = 0; column < width; column++)
            if (!known[start + column]) return 0;
        if (memcmp(vram + start, expected + 2 * row * width, 2 * width)) return 0;
    }
    return 1;
}

static int pe_rifle_textures_ready(void) {
    const u8 *known;
    const u16 *vram = Psyz_GpuGetVramCopy(&known);
    if (!vram || !known) return 0;
    for (unsigned i = 0; i < s_bank->texture_records; i++) {
        const TimUploadRecord *tim = &s_records[i];
        const u8 *image = s_texture + (tim->image_source.offsetAndHeight & 0xffffff);
        const u8 *palette = image + (tim->secondary_source.offsetAndHeight & 0xffffff);
        u32 image_rectangle = tim->image_rectangle;
        unsigned image_height = tim->image_source.bytes.height;
        /* Rocket upload 3 overwrites the first eight rows of upload 2.
         * Its final pixels are checked by upload 3's own rectangle. */
        if (s_bank == &s_weapon_banks[5] && i == 2) {
            image_rectangle += 8u << 21;
            image_height -= 8;
            image += 8 * 2 * (image_rectangle & 0x3ff);
        }
        int palette_replaced = 0;
        for (unsigned later = i + 1; later < s_bank->texture_records; later++) {
            const TimUploadRecord *next = &s_records[later];
            if (next->secondary_rectangle == tim->secondary_rectangle &&
                next->secondary_source.bytes.height == tim->secondary_source.bytes.height)
                palette_replaced = 1;
        }
        if (!pe_rectangle_matches(vram, known, image_rectangle, image_height, image) ||
            (!palette_replaced && !pe_rectangle_matches(vram, known, tim->secondary_rectangle,
                tim->secondary_source.bytes.height, palette))) return 0;
    }
    return 1;
}

/* Frame of the 18-frame carry clip to sample for field locomotion modes (21=idle, 22=walk, 23=run). */
static int pe_field_carry_frame(unsigned row, unsigned anim_frame, unsigned move_frames, unsigned carry_frames) {
    if (row == 21) return 0;
    if ((row == 22 || row == 23) && move_frames > 0)
        return (int)((anim_frame % move_frames) * carry_frames / move_frames);
    return -1;
}

static int pe_field_carry_pose(void *ctx, void *user) {
    (void)user;
    RenderObjectEntity *actor = ctx;
    if (!s_prepared || s_bank != pe_field_bank(pe_equipped(0)) || !pe_field_context() || !actor->variant_visible ||
        !actor->header || actor->header->part_count != 29 ||
        (g_PlayerEntity->flags & 0x20000040) || (g_GameState.flags & 0xc0000) ||
        actor->rotation_overrides[0].matrix_index || actor->rotation_overrides[1].matrix_index)
        return 0;
    const unsigned row = g_PlayerEntity->mode;
    if (s_bank == &s_weapon_banks[0] || row < 21 || row > 23) return 0;
    RenderAnimationDataHeader *carry = s_carry_animation;
    const RenderAnimationDataHeader *move = g_PlayerEntity->action_data;
    if (!carry || !move || carry->frame_count != 18 ||
        carry->last_bone_index != 28 ||
        !pe_rifle_textures_ready()) return 0;
    const int carry_frame = pe_field_carry_frame(row, g_PlayerEntity->anim.parts.integer,
                                                 move->frame_count, carry->frame_count);
    if (carry_frame < 0) return 0;
    Anim_ApplyAyaArmPose(actor, carry, carry_frame);
    static unsigned reported;
    const unsigned bit = 1u << (row - 21);
    if (!(reported & bit)) {
        static const char *const k_pose_names[3] = {"idle", "walk", "run"};
        pe_log("field_weapon", "native carry pose applied to field %s", k_pose_names[row - 21]);
        reported |= bit;
    }
    return 1;
}

/* The scene's clips are the handgun's battle aim (bank row 8): she raises it by frame 14 of the first and holds
 * it, and dips and raises it again in the second. The frame of another weapon's own aim that goes with each. */
static int pe_opera_aim_frame(unsigned row, int frame, int aim_frames) {
    int up;                     /* how far it is raised, of 14 */
    if (row == OPERA_RAISE) up = frame <= 15 ? frame : 29 - frame;
    else if (row == OPERA_FLINCH) up = frame <= 5 ? 14 - frame * 14 / 5 : (frame - 12) * 2;
    else return -1;
    up = up < 0 ? 0 : up > 14 ? 14 : up;
    return (up * (aim_frames - 1) + 7) / 14;
}

static int pe_opera_pose(void *ctx, void *user) {
    (void)user;
    RenderObjectEntity *actor = ctx;
    if (s_opera_ready != 1 || !pe_opera_context() || s_bank != pe_opera_bank(pe_equipped(0)) ||
        actor != &g_PlayerEntity->render_object || g_FieldMoveLock != 1 ||
        !actor->variant_visible || (g_PlayerEntity->flags & 0x20000040) ||
        (g_GameState.flags & 0xc0000) || actor->rotation_overrides[0].matrix_index ||
        actor->rotation_overrides[1].matrix_index || !pe_opera_texture_held()) return 0;
    RenderAnimationDataHeader *aim = pe_opera_aim();
    const int frame = aim ? pe_opera_aim_frame(g_PlayerEntity->mode, g_PlayerEntity->anim.parts.integer,
                                               aim->frame_count) : -1;
    if (frame < 0) return 0;
    Anim_ApplyAyaUpperBodyPose(actor, aim, frame);
    s_opera_pose_applied = 1;
    return 1;
}

static int pe_draw_rifle(void *ctx, void *user) {
    (void)user;
    RenderObjectEntity *actor = ctx;
    const int opera = s_opera_pose_applied && pe_opera_context();
    /* Native battle-entry opcode 85 starts streaming while the field flag
     * is still active. The draw hook only sees the field prop in battle. */
    const unsigned entry_phase = g_GameState.memcard_init_phase;
    const int battle_handoff = (g_GameStateFlags & 2) != 0 ||
        (entry_phase >= 0x37 && entry_phase <= 0x3b);
    if (battle_handoff && !opera) {
        const ItemDataRecord *weapon = pe_equipped(0);
        if (s_mode != PE_FIELD_WEAPON_EQUIPPED || actor != s_field_rifle_owner ||
            !s_field_rifle_bank || pe_field_bank(weapon) != s_field_rifle_bank) return 0;
        if (!s_field_handoff_logged) {
            pe_log("field_weapon", "suppressed stale field prop during battle entry");
            s_field_handoff_logged = 1;
        }
        /* Borrowed textures may be overwritten as battle assets stream in.
         * Leave the prop hidden until the native battle attachment is ready. */
        return 1;
    }
    /* Another mod put its own weapon in her hand (a weapon look): the pose is enough. */
    if (opera && g_GameState.scene_object_model && g_GameState.scene_object.header &&
        g_GameState.scene_object.header != g_GameState.scene_object_model) return 0;
    /* Unarmed mode hides the field weapon prop while keeping battle and cutscene props untouched. */
    if (!opera && pe_field_unarmed_context()) return 1;
    if (!opera && (!s_prepared || s_bank != pe_field_bank(pe_equipped(0)) || !pe_field_context() || !actor->header ||
        actor->header->part_count <= 0x12 || !pe_rifle_textures_ready())) return 0;
    RenderObjectEntity *rifle = opera ? &s_opera_rifle : &s_rifle;
    rifle->animation_source = actor;
    rifle->animation_state = 3;
    rifle->animation_id = opera && g_GameState.scene_object.animation_id > 0 ?
        g_GameState.scene_object.animation_id : 0x12;             /* a costume may name another part */
    Render_SetGteScreenOffset();
    Render_TransformVertices(rifle);
    Render_TransformMorphVertices(rifle, g_EntityRenderScratch);
    Render_DrawEntity(rifle, g_EntityRenderScratch);
    Render_ResetGteScreenOffset();
    if (opera && !s_opera_logged) {
        pe_log("cutscene_weapon", "Opera scene weapon and pose drawn (kind %u)", (unsigned)pe_equipped(0)->kind);
        s_opera_logged = 1;
    }
    if (!opera) {
        s_drew_rifle = 1;
        s_field_rifle_owner = actor;
        s_field_rifle_bank = s_bank;
        s_field_handoff_logged = 0;
    }
    return 1;
}

void pe_field_weapon_register(const char *mod_id) {
    pe_menu_register_choice(PE_PAGE_MOVEMENT, "Visible field weapons",
        "Off uses the stock prop, Equipped shows your weapon, Unarmed hides field weapons.",
        &s_mode, s_mode_names, PE_FIELD_WEAPON_MODES);
    pe_hook_add(PE_HOOK_FIELD_WEAPON_POSE, pe_field_carry_pose, NULL, PE_PRIORITY_NORMAL, mod_id);
    pe_hook_add(PE_HOOK_FIELD_WEAPON_POSE, pe_opera_pose, NULL, PE_PRIORITY_NORMAL, mod_id);
    pe_hook_add(PE_HOOK_FRAME, pe_prepare_rifle, NULL, PE_PRIORITY_NORMAL, mod_id);
    pe_hook_add(PE_HOOK_SCENE_START, pe_retry_rifle, NULL, PE_PRIORITY_NORMAL, mod_id);
    pe_hook_add(PE_HOOK_FIELD_WEAPON_DRAW, pe_draw_rifle, NULL, PE_PRIORITY_NORMAL, mod_id);
}
