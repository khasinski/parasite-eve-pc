/* The weapon look Aya wears: her weapon object keeps its place, moves, fades and hiding, and takes
 * our model and picture instead of the game's. Nothing else of the weapon changes.
 *
 * The game sets her weapon up in one place, for battles and the field (PE_HOOK_HELD_WEAPON): there
 * the look chosen for what she has equipped (pe_weapon_look.c) is read from the import store, held
 * (pe1_weapon_fit.h), packed (pe1_weapon_pack.h) and its picture put in video memory by the shared
 * manager, which says where. Anything that can't be done leaves the game's own weapon, with a line in
 * the log. Between setups a changed choice or weapon, or a picture the manager took back, sets her
 * weapon up again the same way.
 *
 * The game ties every weapon to part 18 of her, which is the grip in her right hand only on the bodies
 * that have one (pe1_bodies.h). On the others a look is made to follow her hand itself.
 *
 * In the field the game has one handgun model for every weapon, shown only in scenes where her gun is
 * out. A look is shown then, and, with "Weapon looks while walking" on, while she walks about. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pe_game.h"
#include "pe_hooks.h"
#include "pe_mod_host.h"
#include "pe_mod_menu.h"
#include "pe_model_hd.h"
#include "pe_pages.h"
#include "pe_tex_api.h"
#include "pe1/entity_frame_update.h"
#include "pe1/field_effect_modules.h"
#include "pe1/game_state.h"
#include "pe1/player_entity.h"
#include "pe1/render_buffers.h"
#include "pe1/render_object.h"
#include "pe1/render_setup.h"
#include "pe1/scene_assets.h"
#include "pe1_bodies.h"
#include "pe1_wardrobe_adapter.h"
#include "pe1_weapon_pack.h"

#define OWNER "pe_wardrobe"

/* A look read from the store: kept while it is worn, one for guns and one for melee weapons. */
typedef struct {
    char id[PE_IMP_ID_MAX];
    int state;                               /* 0 nothing, 1 read, -1 couldn't be (until the imports change) */
    unsigned changes;                        /* the catalog it was read from */
    PeImpModel m;
    PeImpWeaponInfo info;
    Pe1WeaponArt art;
    PeTexHold tex[PE1_WEAPON_PAGES];
    PeModelHd hd[PE1_WEAPON_PAGES];
} Look;
static Look s_look[2];

/* What her weapon is drawn from now. Two, used in turn: the last frame may still be on its way to
 * the screen when her weapon is set up again. */
static struct { void *model; unsigned char *packets; } s_block[2];
static int s_turn;

static struct {
    int known;                               /* the game's own weapon, as last set up */
    PeHookHeldWeapon own;
    Look *look;                              /* NULL: the game's own is on */
    int kind;                                /* the kind she held then */
    const Pe1Body *body;                     /* the body she had then */
    char asked[PE_IMP_ID_MAX];               /* the look asked for then, worn or not */
} s_on;
static int s_walking = 1;

int pe1_weapon_worn_on(void) { return s_on.look != NULL; }

/* ---- the picture ---- */
static void tex_release(Look *l) {
    for (int i = 0; i < PE1_WEAPON_PAGES; i++) pe_tex_drop(&l->tex[i]);
}

static int tex_ready(const Look *l) {
    for (int i = 0; i < l->art.pages; i++) if (!pe_tex_held(&l->tex[i])) return 0;
    return l->art.pages > 0;
}

/* Its HD pictures, when a mod has some. */
static void tex_hd(Look *l) {
    for (int i = 0; i < l->art.pages; i++) {
        const Pe1WeaponPage *p = &l->art.page[i];
        pe_model_hd(&l->hd[i], &l->tex[i], l->id, p->page, p->w * 2, p->h, p->palette, p->rows);
    }
}

static int tex_place(Look *l, Pe1WeaponSpot *spots, char *why, size_t n) {
    PeTexRequest req[PE1_WEAPON_PAGES];
    if (!tex_ready(l)) {
        for (int i = 0; i < l->art.pages; i++) {
            const Pe1WeaponPage *p = &l->art.page[i];
            req[i] = (PeTexRequest){.struct_size = sizeof req[i], .owner = OWNER, .tag = "weapon look", .scope = PE_TEX_SCOPE_SESSION,
                .bpp = PE_TEX_8BPP, .tex_w = p->w, .tex_h = p->h, .pixels = p->pixels, .clut_count = p->rows, .cluts = p->cluts};
        }
        if (!pe_tex_hold_all(l->tex, req, l->art.pages)) { snprintf(why, n, "its picture: %s", pe_tex_why_not()); return -1; }
        pe_log("weapon_look", "picture of %s: %d extra page(s)", l->id, l->art.pages);
    }
    for (int i = 0; i < l->art.pages; i++) spots[i] = (Pe1WeaponSpot){l->tex[i].at.tpage, l->tex[i].at.clut_base};
    return 0;
}

/* ---- the look ---- */
static void look_free(Look *l) {
    tex_release(l);
    pe1_weapon_art_free(&l->art);
    if (l->state == 1) pe_imp_model_free(&l->m);
    memset(l, 0, sizeof *l);
}

static Look *look_get(uint32_t use, const char *id) {
    Look *l = &s_look[use == PE_IMP_WEAPON_MELEE];
    char store[PE_IMP_PATH_MAX], why[200] = "";
    if (l->state && !strcmp(l->id, id) && (l->state == 1 || l->changes == pe_imp_catalog_changes())) return l->state == 1 ? l : NULL;
    look_free(l);
    snprintf(l->id, sizeof l->id, "%s", id);
    l->changes = pe_imp_catalog_changes();
    l->state = -1;
    if (pe_imp_weapon_info(id, &l->info)) { snprintf(why, sizeof why, "not a weapon of any game here"); goto no; }
    if (pe_mod_path(store, sizeof store, "import/store")) { snprintf(why, sizeof why, "no import store"); goto no; }
    if (pe_imp_catalog_model(store, id, &l->m, why, sizeof why)) goto no;
    if ((pe_imp_model_has_colour(&l->m) && pe_imp_bake_colour(&l->m, NULL, why, sizeof why)) ||
        pe1_weapon_art(&l->m, l->info.part, &l->art, why, sizeof why)) { pe_imp_model_free(&l->m); goto no; }
    l->state = 1;
    return l;
no:
    pe_mod_log(OWNER, "weapon look %s: %s", id, why);
    return NULL;
}

/* ---- the muzzle flash ----
 * The game draws it a set way ahead of her hand for each kind, a little past the barrel's end. A look
 * whose barrel ends elsewhere moves it by the difference; the game's own distances come back after. */
static GteShortVector *const k_flash[] = {g_GlowEffectFlareOffsets, g_GlowEffectHaloOffsets, g_GlowEffectBFlareOffsets,
    g_GlowEffectCFlareOffsets, g_FourLayerGlowFlareOffsets, g_FourLayerGlowHaloOffsets};
static GteShortVector *const k_glow[] = {&g_GlowEffectPointOffset, &g_GlowEffectBPointOffset, &g_FourLayerGlowPointOffsetA};
enum { FLASHES = sizeof k_flash / sizeof k_flash[0], GLOWS = sizeof k_glow / sizeof k_glow[0] };

static void flash_move(int kind, int by) {
    static s16 own[FLASHES][PE1_WEAPON_SPECIAL], glow[GLOWS];
    static int read;
    for (int i = 0; i < FLASHES; i++)
        for (int k = 0; k < PE1_WEAPON_SPECIAL; k++) {
            s16 *z = &k_flash[i][k].z;
            if (!read) own[i][k] = *z;
            *z = (s16)(own[i][k] - (k + 1 == kind && own[i][k] < 0 ? by : 0));   /* ahead is below zero */
        }
    for (int i = 0; i < GLOWS; i++) {
        if (!read) glow[i] = k_glow[i]->z;
        k_glow[i]->z = (s16)(glow[i] - (kind >= PE1_WEAPON_HANDGUN && kind <= PE1_WEAPON_SPECIAL ? by : 0));
    }
    read = 1;
}

/* ---- her weapon ---- */
static int held_kind(void) {
    const ItemDataRecord *w = pe_equipped(0);
    return w && pe1_weapon_kind(w->kind) ? w->kind : 0;
}

static const Pe1Body *her_body(void) {
    const RenderObjectEntity *o = g_PlayerEntity ? &g_PlayerEntity->render_object : NULL;
    if (!o || !o->header) return NULL;
    const int parts = o->header->part_count;
    const RenderObjectPart *part = (const RenderObjectPart *)(o->header + 1);
    return pe1_body_of(parts, parts > PE1_PART_GRIP_R ? part[PE1_PART_GRIP_R].vertex_count : 0);
}

/* Tie her weapon to the part it was made for, and back to the game's when the look is off. A costume
 * that names a part of its own (pe1_skin_loader.c) keeps it. */
static void tie(void) {
    static int written = PE1_PART_GRIP_R;
    s16 *id = &g_GameState.scene_object.animation_id;
    const int want = s_on.look && s_on.body->grip_r < 0 ? s_on.body->hand_r : PE1_PART_GRIP_R;
    if (*id == written || *id == PE1_PART_GRIP_R) *id = (s16)want;
    written = want;
}

/* A look held by what is being played shows in the field whatever kind she holds; in a battle, where
 * she strikes or fires with what she holds, only for its own use. */
static const char *wanted(int kind, int battle) {
    const char *held = battle ? NULL : pe_ward_weapon_held();
    const char *id = !kind ? NULL : held ? held : pe_ward_weapon_look(pe1_weapon_kind(kind)->use);
    return id ? id : "";
}

/* Put the look for what she holds into `held`; left as it is (the game's own) when there is none. */
static void dress(PeHookHeldWeapon *held) {
    const int kind = held_kind();
    /* The field's one model is a handgun and her hand is posed for one, whatever she has equipped. */
    const int as = !held->in_battle && kind == PE1_WEAPON_CLUB ? PE1_WEAPON_HANDGUN : kind;
    Pe1WeaponSpot spots[PE1_WEAPON_PAGES];
    Pe1WeaponHold hold;
    Pe1WeaponBlock b;
    char why[200] = "";
    Look *l;
    s_on.look = NULL, s_on.kind = kind, s_on.body = her_body();
    snprintf(s_on.asked, sizeof s_on.asked, "%s", wanted(kind, held->in_battle));
    if (!s_on.asked[0] || !(l = look_get(pe1_weapon_kind(kind)->use, s_on.asked))) { flash_move(0, 0); return; }
    if (!s_on.body) {
        pe_log("weapon_look", "%s: no right hand known on this body", l->id);
        flash_move(0, 0);
        return;
    }
    /* A look of another use (a held knife while she has a gun) is held as its own kind: a blade as her club. */
    const int fit = l->info.uses & pe1_weapon_kind(as)->use ? as
                  : l->info.uses & PE_IMP_WEAPON_MELEE ? PE1_WEAPON_CLUB : PE1_WEAPON_HANDGUN;
    if (pe1_weapon_hold(&l->m, &l->info, fit, &hold, why, sizeof why) || tex_place(l, spots, why, sizeof why) ||
        pe1_weapon_pack(&l->m, l->info.part, &hold, &l->art, spots, held->model, (const int16_t (*)[4])g_RenderNormalTable, fit,
                        s_on.body->grip_r < 0, &b,
                        why, sizeof why)) {
        pe_mod_log(OWNER, "weapon look %s as %s: %s", l->id, pe1_weapon_kind(kind)->name, why);
        tex_release(l);                                          /* a rifle's look, say, once she takes a handgun */
        flash_move(0, 0);
        return;
    }
    s_turn ^= 1;
    free(s_block[s_turn].model), free(s_block[s_turn].packets);
    s_block[s_turn].model = b.model;
    s_block[s_turn].packets = calloc(1, b.packets);
    if (!s_block[s_turn].packets) { free(b.model), s_block[s_turn].model = NULL; flash_move(0, 0); return; }
    held->model = b.model, held->packets = s_block[s_turn].packets;
    s_on.look = l;
    flash_move(held->in_battle && fit == as ? kind : 0, b.tip - b.own_tip);
    Look *other = &s_look[l == &s_look[0]];
    if (other->state == 1) tex_release(other);                   /* only the one in her hand takes memory */
    pe_log("weapon_look", "%s on %s in %s, %s body, at her %s: %d points, %d+%d faces, tip %d (own %d)", l->id,
           pe1_weapon_kind(kind)->name, held->in_battle ? "battle" : "the field", s_on.body->name,
           s_on.body->part[s_on.body->grip_r < 0 ? s_on.body->hand_r : s_on.body->grip_r], b.verts, b.quads, b.tris, b.tip, b.own_tip);
}

static int on_setup(void *ctx, void *user) {
    PeHookHeldWeapon *held = ctx;
    (void)user;
    s_on.own = *held, s_on.known = 1;
    dress(held);
    return 0;
}

/* The same setup outside the game's own moment for it; everything that was going on with her weapon goes on. */
static void set_up_again(void) {
    RenderObjectEntity *o = &g_GameState.scene_object;
    const RenderObjectEntity was = *o;
    PeHookHeldWeapon held = s_on.own;
    s8 *textures;
    dress(&held);
    Render_SetupEntityPrims(o, held.model, held.packets, 0x2C0, 0x80, 0, 0x1C2, 0, &textures, 1);
    o->animation_source = was.animation_source, o->animation_state = was.animation_state, o->animation_id = was.animation_id;
    o->shade = was.shade, o->lightNegativeY = was.lightNegativeY, o->lightPositiveY = was.lightPositiveY;
    o->flags_9C = was.flags_9C, o->variant_visible = was.variant_visible;
    tie();
    Render_InitRoomPrimState(o);
    Render_DrawWithAnim(o, 0, 0, &g_RenderLightingState);
}

static int on_frame(void *ctx, void *user) {
    const int battle = (g_GameStateFlags & 2) != 0;
    (void)ctx, (void)user;
    if (!s_on.known || !pe_game_loaded() || g_GameState.scene_init_subphase || !g_GameState.scene_object.header ||
        !g_GameState.scene_object.animation_source || battle != s_on.own.in_battle) return 0;
    if (g_GameStateFlags & 4) return 0;                          /* a look picked in the menu goes on as it closes */
    /* in a battle the game itself sets the new weapon up */
    const int kind = battle ? s_on.kind : held_kind();
    if (kind == s_on.kind && !strcmp(wanted(kind, battle), s_on.asked) &&
        (!s_on.asked[0] || her_body() == s_on.body) && (!s_on.look || tex_ready(s_on.look))) {
        if (s_on.look) tex_hd(s_on.look);
        tie();
        return 0;
    }
    set_up_again();
    return 0;
}

/* First on the moment the field's weapon is drawn: with a look on, it is what is drawn, whatever else
 * would show a weapon there. */
static int on_field_draw(void *ctx, void *user) {
    RenderObjectEntity *o = &g_GameState.scene_object;
    (void)user;
    if (pe_ward_weapon_hidden() && !(g_GameStateFlags & 2) && ctx == &g_PlayerEntity->render_object)
        return PE_HANDLED_STOP;                                   /* her hand emptied by what is played */
    if (!s_on.look || ctx != &g_PlayerEntity->render_object) return 0;
    if (!(g_GameStateFlags & 2) && (g_FieldMoveLock & 2) && !(s_walking && pe_free_field())) return PE_HANDLED_STOP;
    if (her_body() != s_on.body) return PE_HANDLED_STOP;          /* she has just changed: made again next frame */
    if (!o->animation_source) o->animation_source = ctx, o->animation_state = 3, o->animation_id = PE1_PART_GRIP_R;
    tie();
    Render_SetGteScreenOffset();
    Render_TransformVertices(o);
    Render_TransformMorphVertices(o, g_EntityRenderScratch);
    Render_DrawEntity(o, g_EntityRenderScratch);
    Render_ResetGteScreenOffset();
    return PE_HANDLED_STOP;
}

void pe1_weapon_worn_register(const char *mod_id) {
    pe_menu_register_toggle(PE_PAGE_WARDROBE, "Weapon looks while walking",
        "Show a weapon look in Aya's hand as she walks about, not only in scenes where her gun is out.", &s_walking, NULL);
    pe_hook_add(PE_HOOK_HELD_WEAPON, on_setup, NULL, PE_PRIORITY_NORMAL, mod_id);
    pe_hook_add(PE_HOOK_FIELD_WEAPON_DRAW, on_field_draw, NULL, PE_PRIORITY_EARLY, mod_id);
    pe_hook_add(PE_HOOK_FRAME, on_frame, NULL, PE_PRIORITY_LATE, mod_id);
    pe_hook_add(PE_HOOK_BATTLE_UPDATE, on_frame, NULL, PE_PRIORITY_LATE, mod_id);
}
