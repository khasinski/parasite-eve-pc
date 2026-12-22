#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "pe_game.h"
#include "pe_mod_host.h"
#include "pe_mod_menu.h"
#include "pe_services.h"
#include "pe_tex_api.h"
#include "pe1/battle.h"
#include "pe1/cdrom.h"
#include "pe1/entity_frame_update.h"
#include "pe1/game_state.h"
#include "pe1/item_ids.h"
#include "pe1/pe_image.h"
#include "pe1/player_entity.h"
#include "pe1/render_buffers.h"
#include "pe1/render_lighting.h"
#include "pe1/render_setup.h"
#include "pe1/scene_assets.h"
#include "pe1/scene_dispatch.h"

/* Stubs for game/host state referenced by pe_field_weapon.c. */
u8 g_GameRegion = PE_REGION_USA;
int g_FieldMoveLock;
GameStateBlock g_GameStateBlock;
Pe1GameState g_GameState;
FieldActor *g_PlayerEntity;
s32 g_SceneDispatchToken;
u32 g_EntityRenderScratch[16];

static int s_loaded = 1;
static int s_free_field = 1;
static int s_costume_worn;
static ItemDataRecord s_weapon;
static int s_pose_calls;
static int s_last_pose_frame = -1;
static int s_draw_calls;
static int *s_registered_mode;
static unsigned s_registered_mode_count;
static u16 s_vram[1024 * 512];
static u8 s_vram_known[1024 * 512];

static const PeCostume *test_costume_worn(void) {
    static const int dummy_costume = 1;
    return s_costume_worn ? (const PeCostume *)&dummy_costume : NULL;
}
/* A character costume's own copy of her aim, when it has one. */
static RenderAnimationDataHeader *s_costume_aim;
static int s_costume_aim_kind;
static const void *test_weapon_move(int kind, unsigned row) {
    assert(row == 8);
    s_costume_aim_kind = kind;
    return s_costume_aim;
}
static const PeCostumesApi s_costumes_api = { .worn = test_costume_worn, .weapon_move = test_weapon_move };

/* One texture's worth of the host's texture manager: extra bank 2, page 5, a quarter down the page. */
static PeTexRequest s_asked;
static PeTexHandle s_tex_live;
static int s_tex_full, s_tex_made;
static PeTexHandle test_tex_alloc(const PeTexRequest *req, PeTexPlacement *out) {
    if (s_tex_full) return PE_TEX_INVALID;
    assert(!s_tex_live);
    s_asked = *req;
    s_tex_live = (PeTexHandle)++s_tex_made;
    out->tpage = 5 | 2 << 9;
    out->clut_base = (u16)(400 << 6 | 48);
    out->u_offset = 64;
    out->v_offset = 32;
    return s_tex_live;
}
static int test_tex_get(PeTexHandle h, PeTexPlacement *out) { (void)out; return h && h == s_tex_live ? 0 : -1; }
static void test_tex_release(PeTexHandle h) { if (h == s_tex_live) s_tex_live = PE_TEX_INVALID; }
static const PeTexApi s_tex_api = { .alloc = test_tex_alloc, .get = test_tex_get, .release = test_tex_release };
static const RenderObjectEntity *s_opera_entity;
static u16 s_opera_face_clut;
static RenderObjectHeader s_opera_header;
static _Alignas(16) u8 s_opera_prims[2 * (sizeof(RenderPacket34) + sizeof(RenderPacket28))];

int pe_game_loaded(void) { return s_loaded; }
int pe_free_field(void) { return s_free_field; }
ItemDataRecord *pe_equipped(int armor) { return armor ? NULL : &s_weapon; }
const void *pe_service_get(const char *name, int version) {
    (void)version;
    return !strcmp(name, "costumes") ? (const void *)&s_costumes_api :
        !strcmp(name, PE_TEX_SERVICE) ? (const void *)&s_tex_api : NULL;
}
void pe_log(const char *tag, const char *fmt, ...) { (void)tag; (void)fmt; }
int pe_hook_add(int id, PeHookFn fn, void *user, int prio, const char *mod) {
    (void)id; (void)fn; (void)user; (void)prio; (void)mod;
    return 0;
}
int pe_menu_register_choice(const char *sub, const char *label, const char *desc,
                            int *value, const char *const *names, unsigned count) {
    (void)sub; (void)label; (void)desc; (void)names;
    s_registered_mode = value;
    s_registered_mode_count = count;
    return 0;
}

int CdRom_CopyArchiveSectors(u32 sector, void *dst, u32 count) {
    (void)sector; (void)dst; (void)count;
    return 0;
}
static const u16 *test_Psyz_GpuGetVramCopy(const u8 **known_out) {
    *known_out = s_vram_known;
    return s_vram;
}
void Anim_ApplyAyaArmPose(RenderObjectEntity *object, RenderAnimationDataHeader *data, int frame) {
    (void)object; (void)data;
    ++s_pose_calls;
    s_last_pose_frame = frame;
}
static const RenderAnimationDataHeader *s_aimed;
static int s_aim_calls, s_aim_frame;
void Anim_ApplyAyaUpperBodyPose(RenderObjectEntity *object, RenderAnimationDataHeader *data, int frame) {
    (void)object;
    ++s_aim_calls;
    s_aimed = data;
    s_aim_frame = frame;
}
int Render_SetupEntityPrims(RenderObjectEntity *e, RenderObjectHeader *h, u8 *w,
                            s16 a, s16 b, s16 c, s16 d, s16 f, s8 **out, int g) {
    (void)e; (void)h; (void)w; (void)a; (void)b; (void)c; (void)d; (void)f; (void)g;
    if (out) *out = NULL;
    return 0;
}
/* The Opera rifle's faces as the game sets them up: page 11, the second record's palette. */
int Render_InitRoomPrimState(void *object) {
    RenderObjectEntity *e = object;
    if (e != s_opera_entity) return 0;
    e->header = &s_opera_header;
    e->primitive_buffer = (void *)s_opera_prims;
    RenderPacket34 *quad = (RenderPacket34 *)s_opera_prims;
    for (int i = 0; i < 2; ++i, ++quad) {
        quad->u0 = quad->u2 = 56; quad->u1 = quad->u3 = 131;
        quad->v0 = quad->v1 = 138; quad->v2 = quad->v3 = 255;
        quad->clut = s_opera_face_clut; quad->page_bits = 11 | 0x20;
    }
    RenderPacket28 *tri = (RenderPacket28 *)quad;
    for (int i = 0; i < 2; ++i, ++tri) {
        tri->u0 = tri->u1 = 60; tri->u2 = 100; tri->v0 = 140; tri->v1 = tri->v2 = 200;
        tri->clut = s_opera_face_clut; tri->page_bits = 11;
    }
    return 0;
}
RenderLightingState g_RenderLightingBlock;
static int s_lit;
static RenderObjectEntity s_opera_rifle;
void Render_DrawWithAnim(RenderObjectEntity *e, void *animation, s16 frame, union RenderLightingMatrix *light) {
    assert(e == &s_opera_rifle && e->animation_source && e->header && !animation && !frame && light == &g_RenderLightingState);
    ++s_lit;
}
int Render_SetGteScreenOffset(void) { return 0; }
void Render_TransformVertices(RenderObjectEntity *e) { (void)e; }
void Render_TransformMorphVertices(RenderObjectEntity *e, u32 *scratch) { (void)e; (void)scratch; }
void Render_DrawEntity(RenderObjectEntity *e, void *scratch) { (void)e; (void)scratch; ++s_draw_calls; }
int Render_ResetGteScreenOffset(void) { return 0; }

#define Psyz_GpuGetVramCopy test_Psyz_GpuGetVramCopy
#include "../mods/pe_qol/pe_field_weapon.c"
#undef Psyz_GpuGetVramCopy

/* The Opera scene's weapon: its texture comes from the manager for the length of the room, nothing is copied into
 * the game's own video memory (LoadImage and StoreImage aren't even linked), and without a place for it the
 * game's own prop and pose stay. She holds each gun as she aims it in battle, on the body she has on. */
static void test_opera_scene_weapon(void) {
    enum { LEFT = 12, W = 20, H = 119, RIGHT_AT = 2 * LEFT * H };
    static FieldActor aya;
    static RenderObjectHeader hdr, native_model, look_model;
    static TimUploadRecord records[TEXTURE_RECORDS];
    static RenderAnimationDataHeader dress_aim, usual_aim, costume_aim;
    u16 *image = (u16 *)s_texture;
    RenderObjectEntity *body = &aya.render_object;

    /* Where each gun's own raise is, when the scene's is at a given frame. */
    assert(pe_opera_aim_frame(OPERA_RAISE, 0, 15) == 0 && pe_opera_aim_frame(OPERA_RAISE, 7, 15) == 7);
    assert(pe_opera_aim_frame(OPERA_RAISE, 14, 15) == 14 && pe_opera_aim_frame(OPERA_RAISE, 15, 15) == 14);
    assert(pe_opera_aim_frame(OPERA_RAISE, 14, 1) == 0 && pe_opera_aim_frame(OPERA_RAISE, 14, 8) == 7);
    assert(pe_opera_aim_frame(OPERA_FLINCH, 0, 15) == 14 && pe_opera_aim_frame(OPERA_FLINCH, 8, 15) == 0);
    assert(pe_opera_aim_frame(OPERA_FLINCH, 21, 15) == 14 && pe_opera_aim_frame(21, 0, 15) == -1);
    for (int f = 0; f < 60; ++f)
        for (unsigned row = OPERA_RAISE; row <= OPERA_FLINCH; ++row)
            assert(pe_opera_aim_frame(row, f, 15) >= 0 && pe_opera_aim_frame(row, f, 15) < 15);

    /* Two pieces side by side, as the disc has them; every palette has its own place. */
    memset(s_texture, 0, sizeof s_texture);
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x)
            *(x < LEFT ? &image[y * LEFT + x] : &image[RIGHT_AT / 2 + y * (W - LEFT) + x - LEFT]) = (u16)(y * W + x + 1);
    for (int i = 0; i < TEXTURE_RECORDS; ++i) {
        const int at = i == 1 ? RIGHT_AT : 0;
        records[i].image_rectangle = (u32)137 << 21 | (u32)(717 + (i == 1 ? LEFT : 0)) << 10 |
            (u32)(i == 0 ? LEFT : i == 1 ? W - LEFT : 0);
        records[i].image_source.offsetAndHeight = (u32)at;
        records[i].image_source.bytes.height = i < 2 ? H : 0;
        records[i].secondary_rectangle = (u32)(480 + i) << 21 | (u32)320 << 10 | 16;
        records[i].secondary_source.offsetAndHeight = (u32)(5000 - at + i * 32);
        for (int c = 0; c < 16; ++c) ((u16 *)(s_texture + 5000))[i * 16 + c] = (u16)(0x100 * i + c);
    }
    s_records = records;
    s_opera_header.packet34_count = s_opera_header.packet28_count = 1;
    s_opera_entity = &s_opera_rifle;
    s_opera_face_clut = GetClut(320, 481);

    dress_aim.last_bone_index = 30;
    usual_aim.last_bone_index = costume_aim.last_bone_index = 28;
    dress_aim.frame_count = usual_aim.frame_count = costume_aim.frame_count = 15;
    hdr.part_count = 31;
    body->header = &hdr;
    body->variant_visible = 1;
    g_PlayerEntity = &aya;
    g_SceneDispatchToken = (s32)OPERA_MAP;
    s_weapon.kind = 4;
    s_bank = pe_opera_bank(&s_weapon);
    s_prepared = 1;
    s_aim_animation = &dress_aim;

    /* Off and Unarmed keep the game's own prop: no texture is asked for. */
    assert(s_mode == PE_FIELD_WEAPON_EQUIPPED);
    for (int mode = 0; mode < PE_FIELD_WEAPON_MODES; ++mode) {
        if (mode == PE_FIELD_WEAPON_EQUIPPED) continue;
        s_mode = mode;
        pe_prepare_rifle(NULL, NULL);
        assert(!s_tex_made && !s_opera_ready && !pe_opera_context());
    }

    /* Every two-handed gun, in the dress, the T-shirt and a character costume with poses of its own. */
    s_mode = PE_FIELD_WEAPON_EQUIPPED;
    int made = 0;
    for (int kind = 2; kind <= 6; ++kind)
        for (int look = 0; look < 3; ++look) {
            hdr.part_count = look ? 29 : 31;
            s_costume_worn = look != 0;
            s_costume_aim = look == 2 ? &costume_aim : NULL;
            s_aim_animation = look ? &usual_aim : &dress_aim;
            s_weapon.kind = (u8)kind;
            s_bank = pe_opera_bank(&s_weapon);
            s_prepared = 1;                    /* its files are read */
            assert(s_bank == (look ? &s_weapon_banks[kind - 1] : &s_opera_banks[kind - 2]));
            aya.mode = 21;
            pe_prepare_rifle(NULL, NULL);
            pe_prepare_rifle(NULL, NULL);
            assert(s_opera_ready == 1 && s_tex_made == ++made && s_lit == made);
            assert(s_asked.scope == PE_TEX_SCOPE_ROOM && s_asked.flags == PE_TEX_FLAG_ALLOW_SUBPAGE);
            assert(s_asked.tex_w == W && s_asked.tex_h == H && s_asked.clut_count == (int)s_bank->texture_records);
            for (int i = 0; i < W * H; ++i) assert(s_asked.pixels[i] == i + 1);
            assert(s_asked.cluts[16 * 6 + 3] == 0x603);
            const RenderPacket34 *quad = (const RenderPacket34 *)s_opera_prims;
            const RenderPacket28 *tri = (const RenderPacket28 *)(quad + 2);
            for (int i = 0; i < 2; ++i) {
                assert(quad[i].u0 == 68 && quad[i].u1 == 143 && quad[i].v0 == 33 && quad[i].v3 == 150);
                assert(quad[i].page_bits == (5 | 0x20 | 2 << 9) && quad[i].clut == (401 << 6 | 48));
                assert(tri[i].u0 == 72 && tri[i].v0 == 35 && tri[i].page_bits == (5 | 2 << 9));
            }
            /* Nothing of it before the scene takes over. */
            assert(pe_opera_pose(body, NULL) == 0 && pe_draw_rifle(body, NULL) == 0);
            aya.mode = OPERA_RAISE;
            g_FieldMoveLock = 1;
            aya.anim.parts.integer = 14;
            g_GameState.scene_object.animation_id = look == 2 ? 13 : 0;
            pe_prepare_rifle(NULL, NULL);
            s_draw_calls = s_aim_calls = 0;
            assert(pe_opera_pose(body, NULL) == 1 && pe_draw_rifle(body, NULL) == 1);
            assert(s_draw_calls == 1 && s_aim_calls == 1 && s_aim_frame == 14);
            assert(s_aimed == (look == 2 ? &costume_aim : look ? &usual_aim : &dress_aim));
            assert(look != 2 || s_costume_aim_kind == kind);
            assert(s_opera_rifle.animation_id == (look == 2 ? 13 : 0x12));
            /* A weapon look in her hand: posed, and the look draws itself. */
            g_GameState.scene_object_model = &native_model;
            g_GameState.scene_object.header = &look_model;
            assert(pe_draw_rifle(body, NULL) == 0 && s_draw_calls == 1);
            g_GameState.scene_object_model = g_GameState.scene_object.header = NULL;
            /* A pose for another body is never put on this one. */
            s_aim_animation = look ? &dress_aim : &usual_aim;
            s_costume_aim = look == 2 ? &dress_aim : NULL;
            pe_prepare_rifle(NULL, NULL);
            assert(pe_opera_pose(body, NULL) == 0 && pe_draw_rifle(body, NULL) == 0);
            s_tex_live = PE_TEX_INVALID;       /* the room ended: the manager let go of it */
            pe_retry_rifle(NULL, NULL);
            assert(!s_opera_ready && !s_opera_texture.handle);
            g_FieldMoveLock = 0;
        }

    /* Handguns: the scene was made for them. Bodies without her skeleton are left alone too. */
    s_weapon.kind = 1;
    assert(!pe_opera_context());
    s_weapon.kind = 7;
    assert(!pe_opera_context());
    s_weapon.kind = 4;
    hdr.part_count = 23;
    assert(!pe_opera_context());
    hdr.part_count = 31;
    s_costume_worn = 0;
    s_costume_aim = NULL;
    s_aim_animation = &dress_aim;
    s_bank = pe_opera_bank(&s_weapon);

    /* No place for it: neither the pose nor the rifle, and it isn't asked for again in this room. */
    s_tex_full = 1;
    aya.mode = 21;
    pe_prepare_rifle(NULL, NULL);
    assert(s_opera_ready == -1);
    s_tex_full = 0;
    aya.mode = OPERA_RAISE;
    g_FieldMoveLock = 1;
    pe_prepare_rifle(NULL, NULL);
    assert(s_tex_made == made && pe_opera_pose(body, NULL) == 0);
    g_FieldMoveLock = 0;
    pe_retry_rifle(NULL, NULL);

    /* A face that isn't in the weapon's part of the page: refused, and the texture is given back. */
    s_opera_face_clut = GetClut(0, 0);
    pe_prepare_rifle(NULL, NULL);
    assert(s_opera_ready == -1 && s_tex_made == made + 1 && !s_tex_live);
    pe_retry_rifle(NULL, NULL);
    g_SceneDispatchToken = 0;
    s_aim_animation = NULL;
}

int main(void) {
    test_opera_scene_weapon();
    pe_field_weapon_register("pe_qol");
    assert(s_registered_mode == &s_mode && s_registered_mode_count == PE_FIELD_WEAPON_MODES);
    assert(s_mode == PE_FIELD_WEAPON_EQUIPPED);

    /* Pure carry-frame mapping: idle=0, walk/run proportional, non-locomotion=-1. */
    assert(pe_field_carry_frame(21, 9, 12, 18) == 0);
    assert(pe_field_carry_frame(21, 0, 0, 18) == 0);
    assert(pe_field_carry_frame(22, 6, 12, 18) == 9);
    assert(pe_field_carry_frame(23, 3, 9, 18) == 6);
    assert(pe_field_carry_frame(22, 3, 0, 18) == -1);
    assert(pe_field_carry_frame(31, 0, 12, 18) == -1);

    /* Set up Aya with a Shotgun (kind 3 -> s_weapon_banks[2]) and matching mock VRAM textures. */
    FieldActor aya;
    RenderObjectHeader hdr;
    RenderAnimationDataHeader move_clip, carry_clip;
    TimUploadRecord mock_records[11];
    memset(&aya, 0, sizeof aya);
    memset(&hdr, 0, sizeof hdr);
    memset(&move_clip, 0, sizeof move_clip);
    memset(&carry_clip, 0, sizeof carry_clip);
    memset(mock_records, 0, sizeof mock_records);
    memset(s_vram, 0, sizeof s_vram);
    memset(s_vram_known, 1, sizeof s_vram_known);
    memset(s_texture, 0, sizeof s_texture);

    hdr.part_count = 29;
    move_clip.frame_count = 12;
    carry_clip.frame_count = 18;
    carry_clip.last_bone_index = 28;
    aya.render_object.header = &hdr;
    aya.render_object.variant_visible = 1;
    aya.action_data = &move_clip;
    g_PlayerEntity = &aya;

    s_weapon.kind = 3; /* Shotgun (two-handed) */
    s_bank = pe_field_bank(&s_weapon);
    s_prepared = 1;
    s_carry_animation = &carry_clip;
    s_records = mock_records;

    /* 1. Standing idle (mode 21) applies frame 0 of carry clip instead of resetting to pistol stance. */
    aya.mode = 21;
    aya.anim.parts.integer = 7;
    s_pose_calls = 0; s_last_pose_frame = -1;
    assert(pe_field_carry_pose(&aya.render_object, NULL) == 1);
    assert(s_pose_calls == 1 && s_last_pose_frame == 0);

    /* 2. Walk (mode 22) and run (mode 23) map frames proportionally. */
    aya.mode = 22; aya.anim.parts.integer = 6;
    assert(pe_field_carry_pose(&aya.render_object, NULL) == 1 && s_last_pose_frame == 9);
    aya.mode = 23; aya.anim.parts.integer = 4;
    assert(pe_field_carry_pose(&aya.render_object, NULL) == 1 && s_last_pose_frame == 6);

    /* 3. Issue #366: talking, opening things, the menu and room changes take control away while Aya
     *    keeps her idle: pose and prop hold through them (the stock pistol, or an empty hand in
     *    safe areas where move lock bit 1 is set, showed instead). */
    aya.mode = 21;
    for (int safe = 0; safe <= 2; safe += 2) {
        g_FieldMoveLock = safe | 1; /* interacting: a script locks her */
        for (int free_field = 1; free_field >= 0; --free_field) {
            s_free_field = free_field; /* 0: dialogue, the menu, a room change */
            s_draw_calls = 0;
            assert(pe_field_carry_pose(&aya.render_object, NULL) == 1 && s_last_pose_frame == 0);
            assert(pe_draw_rifle(&aya.render_object, NULL) == 1 && s_draw_calls == 1);
        }
    }
    /* A pose a script gives her (a cutscene, mode 31) keeps the game's own prop. */
    aya.mode = 31;
    assert(pe_field_carry_pose(&aya.render_object, NULL) == 0);
    assert(pe_draw_rifle(&aya.render_object, NULL) == 0);
    aya.mode = 21;
    g_FieldMoveLock = 0;
    s_free_field = 1;
    /* Battle entry streams over the field: no carry pose there. */
    g_GameState.memcard_init_phase = 0x37;
    s_free_field = 0;
    assert(pe_field_carry_pose(&aya.render_object, NULL) == 0);
    g_GameState.memcard_init_phase = 0;
    s_free_field = 1;

    pe_retry_rifle(NULL, NULL); /* room transition */
    assert(pe_field_carry_pose(&aya.render_object, NULL) == 1 && s_last_pose_frame == 0);

    /* 4. Handgun (kind 1) keeps vanilla one-handed stance (never applies two-handed carry clip). */
    s_weapon.kind = 1;
    s_bank = pe_field_bank(&s_weapon);
    assert(pe_field_carry_pose(&aya.render_object, NULL) == 0);

    /* Restore Shotgun for draw/unarmed tests. */
    s_weapon.kind = 3;
    s_bank = pe_field_bank(&s_weapon);
    s_draw_calls = 0;
    assert(pe_draw_rifle(&aya.render_object, NULL) == 1 && s_draw_calls == 1);

    /* 5. Unarmed mode: suppresses field weapon draw (returns 1 without Render_DrawEntity)
     *    and skips carry pose, across USA/Japan and even with costumes worn, while leaving
     *    battle and cutscenes untouched. */
    s_mode = PE_FIELD_WEAPON_UNARMED;
    s_draw_calls = 0;
    assert(pe_field_carry_pose(&aya.render_object, NULL) == 0);
    assert(pe_draw_rifle(&aya.render_object, NULL) == 1 && s_draw_calls == 0);
    g_GameRegion = PE_REGION_JAPAN;
    s_costume_worn = 1;
    assert(pe_draw_rifle(&aya.render_object, NULL) == 1 && s_draw_calls == 0);
    g_GameRegion = PE_REGION_USA;
    s_costume_worn = 0;
    /* In battle or cutscene, unarmed mode must NOT suppress the weapon. */
    g_GameStateFlags = 2;
    assert(pe_draw_rifle(&aya.render_object, NULL) == 0);
    g_GameStateFlags = 0;
    s_free_field = 0;
    g_FieldMoveLock = 1;
    aya.mode = 31;
    assert(pe_draw_rifle(&aya.render_object, NULL) == 0);
    /* Interactions, the menu and room changes keep her unarmed. */
    aya.mode = 21;
    s_draw_calls = 0;
    assert(pe_draw_rifle(&aya.render_object, NULL) == 1 && s_draw_calls == 0);

    /* 6. Off (vanilla) mode: neither pose nor draw hooks intervene. */
    s_mode = PE_FIELD_WEAPON_VANILLA;
    assert(pe_field_carry_pose(&aya.render_object, NULL) == 0);
    assert(pe_draw_rifle(&aya.render_object, NULL) == 0);
    s_free_field = 1;
    g_FieldMoveLock = 0;
    assert(pe_field_carry_pose(&aya.render_object, NULL) == 0);
    assert(pe_draw_rifle(&aya.render_object, NULL) == 0);

    puts("Passed field weapon tests: idle/walk/run carry pose persistence, interact/menu/room recovery, unarmed mode suppression, battle/cutscene safety, and vanilla fallback.");
    return 0;
}
