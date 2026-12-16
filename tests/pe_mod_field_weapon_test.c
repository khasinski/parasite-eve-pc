#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "pe_game.h"
#include "pe_mod_host.h"
#include "pe_mod_menu.h"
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
static const PeCostumesApi s_costumes_api = { .worn = test_costume_worn };

/* One texture's worth of the host's texture manager: extra bank 2, page 5, a quarter down the page. */
static PeTexRequest s_asked;
static PeTexHandle s_tex_live;
static int s_tex_full, s_tex_made;
static PeTexHandle test_tex_alloc(const PeTexRequest *req, PeTexPlacement *out) {
    if (s_tex_full) return PE_TEX_INVALID;
    assert(!s_tex_live);
    s_asked = *req;
    s_tex_live = (PeTexHandle)++s_tex_made;
    out->tpage = 5 | PE_TEX_TPAGE_BANK(2);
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
int Render_SetGteScreenOffset(void) { return 0; }
void Render_TransformVertices(RenderObjectEntity *e) { (void)e; }
void Render_TransformMorphVertices(RenderObjectEntity *e, u32 *scratch) { (void)e; (void)scratch; }
void Render_DrawEntity(RenderObjectEntity *e, void *scratch) { (void)e; (void)scratch; ++s_draw_calls; }
int Render_ResetGteScreenOffset(void) { return 0; }

#define Psyz_GpuGetVramCopy test_Psyz_GpuGetVramCopy
#include "../mods/pe_qol/pe_field_weapon.c"
#undef Psyz_GpuGetVramCopy

/* The Opera scene's rifle: its texture comes from the manager for the length of the room, nothing is copied into
 * the game's own video memory (LoadImage and StoreImage aren't even linked), and without a place for it the
 * game's own prop stays. */
static void test_opera_scene_weapon(void) {
    static FieldActor aya;
    static RenderObjectHeader hdr;
    static TimUploadRecord records[TEXTURE_RECORDS];
    u16 *image = (u16 *)s_texture;
    RenderObjectEntity *body = &aya.render_object;
    memset(s_texture, 0, sizeof s_texture);
    /* Record 0 is the whole page part, one column and one row wider than the rifle's; every palette follows it. */
    for (int i = 0; i < 20 * 119; ++i) image[i] = (u16)(i + 1);
    for (int i = 0; i < TEXTURE_RECORDS; ++i) {
        records[i].image_rectangle = i ? 0 : (u32)137 << 21 | (u32)717 << 10 | 20;
        records[i].image_source.offsetAndHeight = 0;
        records[i].image_source.bytes.height = i ? 0 : 119;
        records[i].secondary_rectangle = (u32)(480 + i) << 21 | (u32)320 << 10 | 16;
        records[i].secondary_source.offsetAndHeight = 5000 + i * 32;
        for (int c = 0; c < 16; ++c) ((u16 *)(s_texture + 5000))[i * 16 + c] = (u16)(0x100 * i + c);
    }
    s_records = records;
    s_opera_header.packet34_count = s_opera_header.packet28_count = 1;
    s_opera_entity = &s_opera_rifle;
    s_opera_face_clut = GetClut(320, 481);

    hdr.part_count = 31;
    body->header = &hdr;
    body->variant_visible = 1;
    g_PlayerEntity = &aya;
    g_SceneDispatchToken = (s32)OPERA_MAP;
    g_GameState.current_story_day = 1;
    s_weapon.kind = 4;
    s_weapon.itemId = ITEM_M16A1;
    s_bank = pe_field_bank(&s_weapon);
    s_prepared = 1;

    /* Switched off, as shipped: no texture is asked for. */
    assert(!s_cutscene_enabled);
    aya.mode = 21;
    pe_prepare_rifle(NULL, NULL);
    assert(!s_tex_made && !s_opera_ready);

    s_cutscene_enabled = 1;
    for (int room = 0; room < 2; ++room) {
        aya.mode = 21;
        pe_prepare_rifle(NULL, NULL);
        pe_prepare_rifle(NULL, NULL);
        assert(s_opera_ready == 1 && s_tex_made == room + 1);
        assert(s_asked.scope == PE_TEX_SCOPE_ROOM && (s_asked.flags & PE_TEX_FLAG_EXTRA_ONLY));
        assert(s_asked.tex_w == 19 && s_asked.tex_h == 118 && s_asked.clut_count == 10);
        assert(s_asked.pixels[0] == 22 && s_asked.pixels[18] == 40 && s_asked.pixels[19 * 117] == 20 * 118 + 2);
        assert(s_asked.cluts[16 * 9 + 3] == 0x903);
        const RenderPacket34 *quad = (const RenderPacket34 *)s_opera_prims;
        const RenderPacket28 *tri = (const RenderPacket28 *)(quad + 2);
        for (int i = 0; i < 2; ++i) {
            assert(quad[i].u0 == 64 && quad[i].u1 == 139 && quad[i].v0 == 32 && quad[i].v3 == 149);
            assert(quad[i].page_bits == (5 | 0x20 | PE_TEX_TPAGE_BANK(2)) && quad[i].clut == (401 << 6 | 48));
            assert(tri[i].u0 == 68 && tri[i].v0 == 34 && tri[i].page_bits == (5 | PE_TEX_TPAGE_BANK(2)));
        }
        aya.mode = 31;
        g_FieldMoveLock = 1;
        aya.anim.parts.integer = 0;
        pe_prepare_rifle(NULL, NULL);
        s_draw_calls = 0;
        assert(pe_opera_pose(body, NULL) == 1 && pe_draw_rifle(body, NULL) == 1 && s_draw_calls == 1);
        body->rotation_overrides[0].matrix_index = 0;
        s_tex_live = PE_TEX_INVALID;       /* the room ended: the manager let go of it */
        pe_retry_rifle(NULL, NULL);
        assert(!s_opera_active && !s_opera_ready && !s_opera_texture);
        g_FieldMoveLock = 0;
    }

    /* No place for it: neither the pose nor the rifle, and it isn't asked for again in this room. */
    s_tex_full = 1;
    aya.mode = 21;
    pe_prepare_rifle(NULL, NULL);
    assert(s_opera_ready == -1);
    s_tex_full = 0;
    pe_prepare_rifle(NULL, NULL);
    aya.mode = 31;
    g_FieldMoveLock = 1;
    pe_prepare_rifle(NULL, NULL);
    assert(s_tex_made == 2 && pe_opera_pose(body, NULL) == 0);
    g_FieldMoveLock = 0;
    pe_retry_rifle(NULL, NULL);

    /* A face that isn't in the rifle's part of the page: refused, and the texture is given back. */
    s_opera_face_clut = GetClut(0, 0);
    aya.mode = 21;
    pe_prepare_rifle(NULL, NULL);
    assert(s_opera_ready == -1 && s_tex_made == 3 && !s_tex_live);
    pe_retry_rifle(NULL, NULL);
    s_cutscene_enabled = 0;
    g_SceneDispatchToken = 0;
    g_GameState.current_story_day = 0;
    s_weapon.itemId = 0;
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

    /* 3. Interact / Pause menu / Room change -> returning to idle (mode 21) restores carry pose immediately. */
    aya.mode = 21;
    g_FieldMoveLock = 1; /* interacting */
    assert(pe_field_carry_pose(&aya.render_object, NULL) == 0);
    g_FieldMoveLock = 0;
    assert(pe_field_carry_pose(&aya.render_object, NULL) == 1 && s_last_pose_frame == 0);

    s_free_field = 0; /* Pause menu open */
    assert(pe_field_carry_pose(&aya.render_object, NULL) == 0);
    s_free_field = 1;
    assert(pe_field_carry_pose(&aya.render_object, NULL) == 1 && s_last_pose_frame == 0);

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
    assert(pe_draw_rifle(&aya.render_object, NULL) == 0);
    s_free_field = 1;

    /* 6. Off (vanilla) mode: neither pose nor draw hooks intervene. */
    s_mode = PE_FIELD_WEAPON_VANILLA;
    assert(pe_field_carry_pose(&aya.render_object, NULL) == 0);
    assert(pe_draw_rifle(&aya.render_object, NULL) == 0);

    puts("Passed field weapon tests: idle/walk/run carry pose persistence, interact/menu/room recovery, unarmed mode suppression, battle/cutscene safety, and vanilla fallback.");
    return 0;
}
