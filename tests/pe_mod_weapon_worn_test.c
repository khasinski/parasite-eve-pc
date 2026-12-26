/* A weapon look in Aya's hand (pe_wardrobe/adapters/pe1/pe1_weapon_worn.c): when it goes on, when the
 * game's own comes back, what is drawn in the field, and that nothing of the game stays changed. The
 * game, the imports and the texture manager are stand-ins; the packing is tested by weapon-hold. */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pe_game.h"
#include "pe_hooks.h"
#include "pe_mod_host.h"
#include "pe_mod_menu.h"
#include "pe_tex_api.h"
#include "pe1/field_effect_modules.h"
#include "pe1/game_state.h"
#include "pe1/player_entity.h"
#include "pe1/render_buffers.h"
#include "pe1/render_lighting.h"
#include "pe1/scene_assets.h"
#include "pe1/render_setup.h"
#include "adapters/pe1/pe1_bodies.h"
#include "adapters/pe1/pe1_wardrobe_adapter.h"
#include "pe_imp_weapon.h"

static int s_fail;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); s_fail = 1; } } while (0)

/* ---- the game ---- */
Pe1GameState g_GameState;
GameStateBlock g_GameStateBlock;
FieldActor *g_PlayerEntity;
RenderVec3s g_RenderNormalTable[240];
u32 g_EntityRenderScratch[9];
static FieldActor s_aya;
static ItemDataRecord s_weapon;
static int s_free_field = 1, s_drawn, s_setups;
static RenderObjectHeader *s_model;
static u8 *s_packets;

GteShortVector g_GlowEffectFlareOffsets[8] = {{0, 0, -150, 0}, {0, -15, -250, 0}}, g_GlowEffectHaloOffsets[8] = {{0, 0, -100, 0}, {0, -15, -200, 0}};
GteShortVector g_GlowEffectBFlareOffsets[8] = {{0, 0, -150, 0}}, g_GlowEffectCFlareOffsets[8] = {{0, 0, -150, 0}};
GteShortVector g_FourLayerGlowFlareOffsets[8] = {{0, 0, -150, 0}, {0}, {0}, {0}, {0}, {0, 0, 200, 0}}, g_FourLayerGlowHaloOffsets[8];
GteShortVector g_GlowEffectPointOffset = {0, 0, -150, 0}, g_GlowEffectBPointOffset = {0, 0, -200, 0}, g_FourLayerGlowPointOffsetA = {0, 0, -150, 0};

int pe_game_loaded(void) { return 1; }
int pe_free_field(void) { return s_free_field; }
ItemDataRecord *pe_equipped(int armor) { return armor ? NULL : &s_weapon; }
int Render_SetupEntityPrims(RenderObjectEntity *o, RenderObjectHeader *model, u8 *packets, s16 x, s16 y, s16 unused, s16 row, s16 init, s8 **tex, int setup) {
    (void)x, (void)y, (void)unused, (void)row, (void)init, (void)tex, (void)setup;
    memset(o, 0, sizeof *o);
    o->header = s_model = model, o->variant_visible = 1;
    s_packets = packets;
    s_setups++;
    return 1;
}
int Render_InitRoomPrimState(void *o) { (void)o; return 0; }
void Render_DrawEntity(RenderObjectEntity *o, void *view) { (void)o, (void)view; s_drawn++; }
int Render_SetGteScreenOffset(void) { return 0; }
int Render_ResetGteScreenOffset(void) { return 0; }
void Render_TransformVertices(RenderObjectEntity *o) { (void)o; }
void Render_TransformMorphVertices(RenderObjectEntity *o, u32 *view) { (void)o, (void)view; }
void Render_DrawWithAnim(RenderObjectEntity *o, void *a, s16 frame, union RenderLightingMatrix *l) { (void)o, (void)a, (void)frame, (void)l; }
RenderLightingState g_RenderLightingBlock;
int g_FieldMoveLock;

/* ---- the host ---- */
static struct { PeHookFn fn; void *user; } s_hook[PE_HOOK_COUNT];
int pe_hook_add(int id, PeHookFn fn, void *user, int priority, const char *mod) {
    (void)mod;
    if (id == PE_HOOK_FIELD_WEAPON_DRAW) CHECK(priority == PE_PRIORITY_EARLY);
    s_hook[id].fn = fn, s_hook[id].user = user;
    return 0;
}
static int run(int id, void *ctx) { return s_hook[id].fn(ctx, s_hook[id].user); }
/* the profile's worn slots, and the host */
static char s_slot[2][64], s_who[24];
const char *pe_ward_profile_worn_for(const char *who, const char *slot) { snprintf(s_who, sizeof s_who, "%s", who); return s_slot[!strcmp(slot, "melee_look")]; }
void pe_ward_profile_set_worn_for(const char *who, const char *slot, const char *key) {
    (void)who, snprintf(s_slot[!strcmp(slot, "melee_look")], 64, "%s", key ? key : "");
}
static const char *active(void) { return "aya"; }
static const PeWardrobeHost s_host = {.active_character = active};
const PeWardrobeHost *pe_wardrobe_host(void) { return &s_host; }
static int *s_walking;
int pe_menu_register_toggle(const char *page, const char *label, const char *help, int *value, PeMenuPerFrame changed) {
    (void)page, (void)label, (void)help, (void)changed;
    s_walking = value;
    return 0;
}
static char s_why[300];
void pe_mod_log(const char *mod, const char *fmt, ...) {
    va_list ap;
    (void)mod;
    va_start(ap, fmt), vsnprintf(s_why, sizeof s_why, fmt, ap), va_end(ap);
}
void pe_log(const char *tag, const char *fmt, ...) { (void)tag, (void)fmt; }
int pe_mod_path(char *out, size_t n, const char *name) { snprintf(out, n, "%s", name); return 0; }

/* ---- the texture manager ---- */
static int s_room = 1, s_live;
static PeTexRequest s_req;
static PeTexHandle s_next = 1;
static PeTexHandle t_alloc(const PeTexRequest *r, PeTexPlacement *out) {
    if (!s_room) return PE_TEX_INVALID;
    s_req = *r, s_live++;
    out->handle = s_next++, out->tpage = 0x283, out->clut_base = 0x4010;
    return out->handle;
}
static int t_get(PeTexHandle h, PeTexPlacement *out) { (void)h, (void)out; return s_live ? 0 : -1; }
static void t_stats(PeTexStats *out) { out->banks = 7; }
static void t_release(PeTexHandle h) { CHECK(h); if (s_live) s_live--; }   /* one taken back already: nothing */
static const PeTexApi s_tex = {.struct_size = sizeof s_tex, .alloc = t_alloc, .get = t_get, .release = t_release, .stats = t_stats};
const void *pe_service_get(const char *name, int version) { return !strcmp(name, PE_TEX_SERVICE) && version == 1 ? &s_tex : NULL; }

/* ---- the imports: "x:gun" (a gun), "x:blade" (both), "x:whip" (bends) ---- */
static unsigned s_changes;
static int s_reads;
unsigned pe_imp_catalog_changes(void) { return s_changes; }
int pe_imp_weapon_info(const char *id, PeImpWeaponInfo *out) {
    if (strncmp(id, "x:", 2)) return -1;
    *out = (PeImpWeaponInfo){strstr(id, "gun") ? PE_IMP_WEAPON_GUN : PE_IMP_WEAPON_GUN | PE_IMP_WEAPON_MELEE,
                             PE_IMP_WEAPON_GRIPPED | (strstr(id, "whip") ? PE_IMP_WEAPON_JOINTED : 0) |
                             (strstr(id, "long") ? PE_IMP_WEAPON_TWO_HANDED : 0), -1, 1, 555, {0, 0, 0}, 0};
    return 0;
}
int pe_imp_catalog_model(const char *root, const char *id, PeImpModel *m, char *why, size_t n) {
    static PeImpFace face;
    static PeImpPart part = {.tri = &face, .tris = 1};
    static uint8_t image[128 * 8];
    static uint16_t pal[1][256];
    (void)root;
    s_reads++;
    if (strstr(id, "gone")) { snprintf(why, n, "not in the store"); return -1; }
    face = (PeImpFace){.v = {{0, 0, -90}, {5, 0, 10}, {-5, 5, 10}}, .uv = {{0, 0}, {9, 0}, {0, 7}}};
    *m = (PeImpModel){.parts = 1, .part = &part, .pal_rows = 1, .pal = pal, .w = 128, .h = 8, .image = image};
    return 0;
}
void pe_imp_model_free(PeImpModel *m) { memset(m, 0, sizeof *m); }
int pe_imp_model_has_colour(const PeImpModel *m) { (void)m; return 0; }
int pe_imp_bake_colour(PeImpModel *m, uint32_t *baked, char *why, size_t n) { (void)m, (void)baked, (void)why, (void)n; return 0; }

/* Her own weapon: one triangle, its end 50 past the fist (20 the club's way). */
static _Alignas(8) u8 s_own[512], s_work[64];
static void own_make(void) {
    RenderObjectHeader *h = (void *)s_own;
    h->part_count = 2, h->vertex_count = 4, h->packet28_count = 1, h->matrix_command_bytes = 2;
    RenderObjectPart *p = (void *)(h + 1);
    p[0].vertex_count = 1, p[1].vertex_start = 1, p[1].vertex_count = 3, p[1].visible = 1;
    RenderVec3s *v = (void *)(p + 2);
    v[1].y = 50, v[2].y = -20, v[3].x = 9;
    RenderPrimitiveDescriptor *d = (void *)((u32 *)(v + 4) + 4);
    d->kind = 0x0f, d->lookup_indices[0] = 1, d->lookup_indices[1] = 2, d->lookup_indices[2] = 3;
    u8 *c = (u8 *)((RenderVec3s *)(d + 1) + 7);
    c[1] = 1;
}

/* Aya's body: `parts`, with a grip (one point) or a limb for part 18 */
static struct { RenderObjectHeader h; RenderObjectPart part[31]; } s_body;
static void body_make(int parts, int part18_points) {
    s_body.h.part_count = (u8)parts, s_body.part[18].vertex_count = (u16)part18_points;
    s_aya.render_object.header = &s_body.h;
}
/* where the looks' barrel end went, as the first point of the model in use */
static const RenderVec3s *first_point(void) { return (const RenderVec3s *)((const RenderObjectPart *)(s_model + 1) + 2) + 1; }

/* the game sets her weapon up */
static PeHookHeldWeapon set_up(int battle, int kind) {
    PeHookHeldWeapon held = {(RenderObjectHeader *)s_own, s_work, battle};
    s8 *t;
    g_GameStateFlags = battle ? 2 : 0;
    s_weapon.kind = (u8)kind;
    CHECK(run(PE_HOOK_HELD_WEAPON, &held) == 0);
    Render_SetupEntityPrims(&g_GameState.scene_object, held.model, held.packets, 0, 0, 0, 0, 0, &t, 1);
    g_GameState.scene_object.animation_source = &s_aya.render_object;
    g_GameState.scene_object.animation_state = 3, g_GameState.scene_object.animation_id = 0x12;
    g_GameState.scene_object.shade = 0x80, g_GameState.scene_object.flags_9C = 4;
    return held;
}
static int own_on(void) { return s_model == (RenderObjectHeader *)s_own && s_packets == s_work; }
static int flash_own(void) {
    return g_GlowEffectFlareOffsets[0].z == -150 && g_GlowEffectFlareOffsets[1].z == -250 && g_GlowEffectHaloOffsets[0].z == -100 &&
           g_GlowEffectPointOffset.z == -150 && g_GlowEffectBPointOffset.z == -200 && g_FourLayerGlowFlareOffsets[5].z == 200;
}

int main(void) {
    const uint32_t gun = PE_IMP_WEAPON_GUN, melee = PE_IMP_WEAPON_MELEE;
    g_PlayerEntity = &s_aya;
    own_make();
    body_make(29, 1);
    pe1_weapon_worn_register("pe_wardrobe");

    /* nothing chosen: the game's own, and whoever draws the field's weapon still does */
    set_up(1, 1);
    CHECK(own_on() && !pe1_weapon_worn_on() && flash_own() && !s_live && !s_reads);
    CHECK(run(PE_HOOK_FIELD_WEAPON_DRAW, &s_aya.render_object) == 0 && !s_drawn);

    /* a gun's look on a handgun, in a battle: our model and space, the flash as much further out as the barrel */
    CHECK(!pe_ward_weapon_look_set(gun, "x:gun") && !pe_ward_weapon_look_set(melee, "x:blade"));
    set_up(1, 1);
    CHECK(!own_on() && pe1_weapon_worn_on() && s_live == 1 && s_reads == 1);
    CHECK(s_model->vertex_count == 4 && s_model->packet28_count == 1);
    CHECK(s_req.scope == PE_TEX_SCOPE_SESSION && s_req.tex_w == 5 && s_req.tex_h == 8);
    CHECK(g_GlowEffectFlareOffsets[0].z == -190 && g_GlowEffectHaloOffsets[0].z == -140 && g_GlowEffectPointOffset.z == -190);
    CHECK(g_GlowEffectFlareOffsets[1].z == -250 && g_FourLayerGlowFlareOffsets[5].z == 200);       /* the other kinds' stay */
    const RenderObjectHeader *first = s_model;
    int setups = s_setups;
    CHECK(!run(PE_HOOK_BATTLE_UPDATE, NULL) && s_setups == setups);      /* nothing changed: left alone */

    /* taken off in the middle: the game's own again, its place and fade kept, the flash back */
    pe_ward_weapon_look_set(gun, "");
    run(PE_HOOK_BATTLE_UPDATE, NULL);
    CHECK(own_on() && flash_own() && s_setups == setups + 1 && !pe1_weapon_worn_on());
    CHECK(g_GameState.scene_object.animation_source == &s_aya.render_object && g_GameState.scene_object.animation_id == 0x12 &&
          g_GameState.scene_object.animation_state == 3 && g_GameState.scene_object.shade == 0x80 && g_GameState.scene_object.flags_9C == 4);

    /* on again: the other block, so the last frame's is whole; nothing read again */
    pe_ward_weapon_look_set(gun, "x:gun");
    run(PE_HOOK_BATTLE_UPDATE, NULL);
    CHECK(!own_on() && s_model != first && s_reads == 1 && g_GlowEffectFlareOffsets[0].z == -190);

    /* the manager takes the picture back (a load): placed again */
    s_live = 0;
    run(PE_HOOK_BATTLE_UPDATE, NULL);
    CHECK(!own_on() && s_live == 1);

    /* a club takes the melee look; the gun's picture gives up its place */
    set_up(1, 8);
    CHECK(!own_on() && s_live == 1 && flash_own());
    CHECK(((const RenderVec3s *)((const RenderObjectPart *)(s_model + 1) + 2))[1].y == -90);       /* where the club strikes */

    /* the field: her hand is posed for a gun there, whatever she has equipped */
    set_up(0, 8);
    CHECK(((const RenderVec3s *)((const RenderObjectPart *)(s_model + 1) + 2))[1].y == 90 && flash_own());
    CHECK(run(PE_HOOK_FIELD_WEAPON_DRAW, &s_aya.render_object) == PE_HANDLED_STOP && s_drawn == 1);
    g_GameState.scene_object.animation_source = NULL;                    /* as after a room change */
    CHECK(run(PE_HOOK_FIELD_WEAPON_DRAW, &s_aya.render_object) == PE_HANDLED_STOP && g_GameState.scene_object.animation_id == 0x12);

    /* where the game hides her gun, a look shows only as she walks about, and only when wanted */
    g_FieldMoveLock = 2, s_drawn = 0;
    CHECK(run(PE_HOOK_FIELD_WEAPON_DRAW, &s_aya.render_object) == PE_HANDLED_STOP && s_drawn == 1);
    s_free_field = 0;
    CHECK(run(PE_HOOK_FIELD_WEAPON_DRAW, &s_aya.render_object) == PE_HANDLED_STOP && s_drawn == 1);
    s_free_field = 1, *s_walking = 0;
    CHECK(run(PE_HOOK_FIELD_WEAPON_DRAW, &s_aya.render_object) == PE_HANDLED_STOP && s_drawn == 1);
    *s_walking = 1, g_FieldMoveLock = 0;

    /* she equips a handgun in the menu: the field's weapon follows at the next frame, but not mid-load */
    s_weapon.kind = 1, setups = s_setups;
    g_GameState.scene_init_subphase = 7;
    run(PE_HOOK_FRAME, NULL);
    CHECK(s_setups == setups);
    g_GameState.scene_init_subphase = 0;
    run(PE_HOOK_FRAME, NULL);
    CHECK(s_setups == setups + 1 && !own_on());

    /* The opening's long dress: part 18 is her left foot there, so the look goes by her right hand. */
    const int hand = g_pe1_body[PE1_BODY_LONG].hand_r, foot = g_pe1_body[PE1_BODY_LONG].foot_l;
    CHECK(foot == PE1_PART_GRIP_R && hand == 13);
    CHECK(g_GameState.scene_object.animation_id == PE1_PART_GRIP_R && first_point()->y == 90);
    body_make(23, 24), setups = s_setups, s_drawn = 0;
    CHECK(run(PE_HOOK_FIELD_WEAPON_DRAW, &s_aya.render_object) == PE_HANDLED_STOP && !s_drawn);    /* not on her foot meanwhile */
    run(PE_HOOK_FRAME, NULL);
    CHECK(s_setups == setups + 1 && !own_on() && g_GameState.scene_object.animation_id == hand);
    CHECK(first_point()->z == -90 - 26 && first_point()->x == 5);
    CHECK(run(PE_HOOK_FIELD_WEAPON_DRAW, &s_aya.render_object) == PE_HANDLED_STOP && s_drawn == 1);
    g_GameState.scene_object.animation_source = NULL;                    /* the game ties it to part 18 again */
    run(PE_HOOK_FIELD_WEAPON_DRAW, &s_aya.render_object);
    CHECK(g_GameState.scene_object.animation_id == hand);
    set_up(0, 1);                                                        /* a room change, in the same dress */
    run(PE_HOOK_FRAME, NULL);
    CHECK(g_GameState.scene_object.animation_id == hand && first_point()->z == -90 - 26);
    body_make(31, 11);                                                   /* transformed: her forearm */
    run(PE_HOOK_FRAME, NULL);
    CHECK(g_GameState.scene_object.animation_id == g_pe1_body[PE1_BODY_TRANSFORMED].hand_r);
    pe_ward_weapon_look_set(gun, "");                                    /* off: the game's own tie back */
    run(PE_HOOK_FRAME, NULL);
    CHECK(own_on() && g_GameState.scene_object.animation_id == PE1_PART_GRIP_R);
    pe_ward_weapon_look_set(gun, "x:gun");
    body_make(12, 0);                                                    /* nobody we know: no look */
    run(PE_HOOK_FRAME, NULL);
    setups = s_setups;
    run(PE_HOOK_FRAME, NULL);
    CHECK(own_on() && !pe1_weapon_worn_on() && s_setups == setups);
    body_make(31, 1);                                                    /* the evening dress has the grip */
    run(PE_HOOK_FRAME, NULL);
    CHECK(!own_on() && g_GameState.scene_object.animation_id == PE1_PART_GRIP_R && first_point()->y == 90);
    g_GameState.scene_object.animation_id = 5;                           /* a costume with a part of its own */
    run(PE_HOOK_FRAME, NULL);
    CHECK(g_GameState.scene_object.animation_id == 5);
    body_make(29, 1);

    /* what can't be done leaves the game's own, and says why once */
    static const struct { const char *id, *why; } k_no[] = {
        {"x:gone-gun", "not in the store"}, {"y:gun", "not a weapon"}, {"x:whip", "bends"}};
    for (int i = 0; i < 3; i++) {
        pe_ward_weapon_look_set(gun, k_no[i].id);
        s_why[0] = 0;
        set_up(1, 1);
        CHECK(own_on() && flash_own() && !pe1_weapon_worn_on() && strstr(s_why, k_no[i].why));
        setups = s_setups;
        run(PE_HOOK_BATTLE_UPDATE, NULL);
        CHECK(s_setups == setups);                                       /* not tried again every frame */
    }
    pe_ward_weapon_look_set(gun, "x:gun");
    s_room = 0;
    set_up(1, 1);
    CHECK(own_on() && flash_own() && strstr(s_why, "no room in the extra texture pages"));
    s_room = 1;
    set_up(1, 1);
    CHECK(!own_on() && s_live == 1);

    /* a two-handed gun's: on her rifle, her own handgun with a handgun, and on again with the rifle */
    pe_ward_weapon_look_set(gun, "x:long-gun");
    set_up(1, 4);
    CHECK(!own_on() && s_live == 1);
    s_why[0] = 0, set_up(1, 1);
    CHECK(own_on() && flash_own() && !s_live && strstr(s_why, "two hands"));
    set_up(1, 4);
    CHECK(!own_on() && s_live == 1);
    pe_ward_weapon_look_set(gun, "x:gun");

    /* picked in the menu: on as it closes; kept in the profile, under whoever is played */
    {
        pe_ward_weapon_look_set(gun, "");
        set_up(0, 1);
        const int before = s_setups;
        g_GameStateFlags |= 4, pe_ward_weapon_look_set(gun, "x:gun");
        run(PE_HOOK_FRAME, NULL);
        CHECK(s_setups == before && own_on());
        g_GameStateFlags &= ~4;
        run(PE_HOOK_FRAME, NULL);
        CHECK(s_setups == before + 1 && pe1_weapon_worn_on());
        CHECK(!strcmp(s_slot[0], "x:gun") && !strcmp(s_who, "aya"));
        char far_too_long[80];
        memset(far_too_long, 'x', sizeof far_too_long), far_too_long[79] = 0;
        CHECK(pe_ward_weapon_look_set(gun, far_too_long) == -1 && !strcmp(s_slot[0], "x:gun"));
    }
    CHECK(pe_ward_weapon_look_set(4, "x:gun") == -1 && !strcmp(pe_ward_weapon_look(gun), "x:gun"));

    /* what is being played holds its own weapon (weapon_look): it stands in for its uses' choices, in
     * the field too, and lets go; an ID that is no imported weapon holds nothing */
    CHECK(pe_ward_weapon_look_hold("y:gun") == -1 && !pe_ward_weapon_held());
    CHECK(!pe_ward_weapon_look_hold("x:blade") && !strcmp(pe_ward_weapon_held(), "x:blade"));
    CHECK(!strcmp(pe_ward_weapon_look(gun), "x:blade") && !strcmp(pe_ward_weapon_look(melee), "x:blade"));
    set_up(0, 1);
    CHECK(!own_on() && pe1_weapon_worn_on());
    CHECK(!pe_ward_weapon_look_hold(NULL) && !pe_ward_weapon_held() && !strcmp(pe_ward_weapon_look(gun), "x:gun"));
    /* her hand emptied in the field: nothing drawn there, then her weapon again */
    set_up(0, 1);
    s_drawn = 0;
    pe_ward_weapon_look_hide(1);
    CHECK(pe_ward_weapon_hidden() && run(PE_HOOK_FIELD_WEAPON_DRAW, &s_aya.render_object) == PE_HANDLED_STOP && !s_drawn);
    pe_ward_weapon_look_hide(0);
    CHECK(run(PE_HOOK_FIELD_WEAPON_DRAW, &s_aya.render_object) == PE_HANDLED_STOP && s_drawn == 1);
    if (!s_fail) printf("weapon worn: ok\n");
    return s_fail;
}
