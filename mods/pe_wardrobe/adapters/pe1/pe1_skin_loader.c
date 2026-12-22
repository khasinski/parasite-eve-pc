/*
 * Skin loader: puts a character skin on Aya, natively (the psxrecomp build's pe_collection.c
 * costume code, on host pointers). A skin is a folder of the game's own asset formats, built from
 * the user's disc by the bridge's tools/pe_assets/build_skin.py, kept beside the preferences:
 *   pe_skins/<folder>/texture.bin   the player texture blob (the game's bank + 3 file: TIMs)
 *                     model.bin     the player bundle (bank + 8: model, root and rows)
 *                     day1-8.bin    the per-day row blobs
 *                     rooms.bin     optional: room animations retargeted ("PERR", fingerprint table)
 *                     meta.bin      optional: "PEMT", the part the weapon follows
 * Any pack can name a folder (PeCostume.bundle); the Wardrobe loads it here. A bundle starting
 * "@" is a character pack's ("@<pack id>/<folder>", pe_packs.c), read from its zip or folder. A game outfit
 * (PeCostume.bank >= 0) may name a room pack: a folder with rooms.bin alone (the bridge's
 * build_outfit_rooms.py), whose rows replace the room's animations for Aya's other skeletons.
 *
 * The native game resolves these files' offsets into pointers (SceneAsset_ResolveOffset) and keeps
 * them in g_GameState.bank_slots / bank_rows, so a skin goes in the same way, pointing at our copy
 * in host memory -- nothing in the game's own buffers is overwritten (the day blob's stream tables
 * feed the battle loader and stay the game's):
 *   - Aya's model load (PE_HOOK_PLAYER_BANK): at the texture upload (entity_texture_phase 3) a worn
 *     skin's texture goes to an extra page of the host's texture memory, beside Aya's own, and its
 *     model is pointed there (pe1_skin_texture.h). With no extra pages (an older renderer) its TIMs
 *     go to VRAM instead of Aya's, whose texture blob is kept to put back;
 *   - before her actor takes its model and rows (PE_HOOK_PLAYER_ROWS), and every frame (day changes
 *     and battles re-resolve the game's rows), bank_slots[0] and the rows point at the skin;
 *   - the weapon follows the skin's own hand part (meta.bin), room animations (door opening, room
 *     events: Aya's skeleton) are swapped for their retargeted copies, matched by a fingerprint of
 *     Aya's row (FNV-1a over the row's own length, as build_skin.py writes them).
 * Changing costume in free field is instant: textures, pointers, then her actor's model is set up
 * again the way the room load does it (Scene_InitEntityPlayer step 0x27). No room reload.
 * Nothing while Liberate runs (flags 0x20000) or outside the gameplay banks 10-13.
 */
#include "../../pe_skin_transaction.h"
#include "../../../host/pe_file_io.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pe1_wardrobe_adapter.h"
#include "../../pe_skin_collision.h"
#include "pe1_skin_gown.h"
#include "pe_game.h"
#include "pe_mod_host.h"
#include "pe_mod_menu.h"
#include "pe_pages.h"
#include "pe1/entity_animation.h"
#include "pe1/game_state.h"
#include "pe1/pe_image.h"
#include "pe1/player_entity.h"
#include "pe1/render_lighting.h"
#include "pe1/render_setup.h"
#include "pe1/entity_allocation.h"
#include "pe1/render_shadow.h"
#include "pe1/scene_assets.h"
#include "pe1/scene_room_load.h"
#include "pe1/field_actor.h"
#include "pe1_skin_rows.h"
#include "pe1_skin_texture.h"

#define PE_FILE_MAX      0x400000u   /* rooms.bin is ~800 KB */
#define PE_GUN_AYA       0x12        /* Aya's right hand, second finger segment */
#define PE_IDLE_MODE     0x15
#define PE_PLAYER_STEP   0x27        /* Scene_InitEntityPlayer's: her actor takes the model */
#define PE_LIBERATE      0x20000u
#define PE_NEW_BUNDLE    0x200000u
#define PE_SECTOR        2048u

static PeBlob s_game_tex;               /* the game's own player textures, kept at its upload */
static int s_game_tex_bank = -1;
static PeSkin *s_tex;                   /* whose textures are ready to draw with: NULL the game's */
static int s_tex_known;                 /* 0: a save was loaded, VRAM may hold anything */
static PeSkin *s_over;                  /* no extra pages: the skin whose TIMs are over Aya's in VRAM */
static PeSkin *s_pointed;               /* the skin bank_slots / rows point at, or NULL */
static int s_gun_written = -1;
static int s_instant = 1;               /* F1: swap in place, else with a room reload */
static uint32_t s_checkpoint_epoch=1;
static void pe_checkpoint_changed(void){if(s_checkpoint_epoch<UINT32_MAX)++s_checkpoint_epoch;}


int pe1_skin_instant(void) { return s_instant; }

int pe1_skin_appearance_ready(const PeCostume *c) {
    if (!c) return s_pointed == NULL;
    if (c->bank >= 0) return !s_pointed && g_GameState.loaded_entity_bank == c->bank;
    return !c->load && c->bundle && s_pointed && s_tex == s_pointed &&
           !strcmp(s_pointed->folder, c->bundle);
}

/* The worn skin's own copy of a weapon move: its "day" blobs are one for each weapon kind. */
const void *pe1_skin_weapon_move(int kind, unsigned row) {
    const PeBlob *b = s_pointed && kind >= 1 && kind <= 8 ? &s_pointed->day[kind] : NULL;
    const SceneAssetDirectory *dir = b ? pe_dir(b) : NULL;
    const SceneBankAssetRecord *rec;
    u32 i, n, at;
    if (!dir) return NULL;
    at = dir->bankRowEntries & 0x3FFFFFu, n = dir->bankRowEntries >> 22;
    if (at > b->size || n > (b->size - at) / sizeof *rec) return NULL;
    rec = (const SceneBankAssetRecord *)(b->data + at);
    for (i = 0; i < n; ++i) {
        at = rec[i].source.offsetAndId & 0xFFFFFFu;
        if (rec[i].source.bytes.id == row && at < b->size && pe_row_length(b->data + at, b->size - at) &&
            pe_fits(b->data + at)) return b->data + at;
    }
    return NULL;
}

/* ---- files ---- */
static int pe_read(const char *folder, const char *name, PeBlob *b) {
    char rel[160], path[1200];
    FILE *f;
    long n;
    if (folder[0] == '@') {                                  /* a character pack's */
        unsigned char *data;
        unsigned size;
        if (!pe_pack_read(folder, name, &data, &size, PE_FILE_MAX)) return 0;
        if (size < 8) { free(data); return 0; }
        b->data = data;
        b->size = (u32)size;
        return 1;
    }
    snprintf(rel, sizeof rel, "pe_skins/%s/%s", folder, name);
    if (pe_mod_path(path, sizeof path, rel) != 0 || !(f = pe_file_open(path, "rb"))) return 0;
    fseek(f, 0, SEEK_END);
    n = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (n < 8 || (u32)n > PE_FILE_MAX || !(b->data = malloc((size_t)n))) { fclose(f); return 0; }
    b->size = (u32)n;
    if (fread(b->data, 1, (size_t)n, f) != (size_t)n) { free(b->data); b->data = NULL; b->size = 0; fclose(f); return 0; }
    fclose(f);
    return 1;
}

static PeSkin *pe_find(const char *folder, int create) {
    int i;
    if (!folder || !*folder) return NULL;
    for (i = 0; i < s_skins; ++i) if (strcmp(s_skin[i].folder, folder) == 0) return &s_skin[i];
    if (!create || strlen(folder) >= sizeof s_skin[0].folder) return NULL;
    if (s_skins == PE_MAX_SKINS) {
        static int said;
        if (!said) pe_log("skin", "more than %d costumes: %s and any after it are not offered", PE_MAX_SKINS, folder);
        said = 1;
        return NULL;
    }
    snprintf(s_skin[s_skins].folder, sizeof s_skin[0].folder, "%s", folder);
    return &s_skin[s_skins++];
}

static PeSkin *pe_load_failed(const char *folder, const char *file) {
    pe_log("skin", "%s: %s missing or unreadable, skin not worn", folder, file);
    return NULL;
}

static void pe_read_rooms(PeSkin *k) {
    if (pe_read(k->folder, "rooms.bin", &k->rooms) && !memcmp(k->rooms.data, "PERR", 4)) {
        const u32 n = rd32(k->rooms.data, 4);
        if (n <= (k->rooms.size - 8u) / 12u) k->nrooms = n;
    }
}

/* A room pack: rooms.bin alone, for one of the game's own outfits (PeCostume.bank >= 0). */
static PeSkin *pe_load_rooms_unlocked(const char *folder) {
    PeSkin *k = pe_find(folder, 1);
    if (!k) return NULL;
    if (!k->loaded) {
        k->loaded = 1;
        k->gun_part = -1;
        pe_read_rooms(k);
        k->ok = k->nrooms != 0;
        if (k->ok) pe_log("skin", "%s room pack loaded: rooms %u", folder, k->nrooms);
        else pe_log("skin", "%s: rooms.bin missing or unreadable (room animations stay the game's)", folder);
    }
    return k->ok ? k : NULL;
}

/* Whether the game can give a model its packets: a bigger one would leave the player without a body. The blob's
 * directory and first model are checked by pe_skin_normalize_movement. */
static int pe_model_allocates(const PeBlob *b) {
    const u32 records = rd32(b->data, rd32(b->data, 4) + 12u) & 0x3FFFFFu;
    return Entity_ModelAllocationSize((const RenderObjectHeader *)(b->data + (rd32(b->data, records + 4u) & 0xFFFFFFu)), 1) <=
           ENTITY_ALLOCATION_LARGEST;
}

static PeSkin *pe_load_unlocked(const char *folder) {
    PeSkin *k = pe_find(folder, 1);
    PeBlob meta = { 0, 0 };
    char name[16];
    int d;
    if (!k) return NULL;
    if (k->loaded) return k->ok ? k : NULL;
    k->loaded = 1;
    if (!pe_read(folder, "model.bin", &k->model) || !pe_dir(&k->model)) return pe_load_failed(folder, "model.bin");
    /* Costumes must not change movement clearance. Applies to loose skins and
     * character packs without rewriting installed assets or combat hit bounds. */
    if (!pe_skin_normalize_movement(k->model.data, k->model.size)) return pe_load_failed(folder, "model.bin collision bounds");
    if (!pe_model_allocates(&k->model)) {
        pe_log("skin", "%s: more faces than the game can draw on one model, skin not worn", folder);
        return NULL;
    }
    if (!pe_read(folder, "texture.bin", &k->tex) || !pe_dir(&k->tex)) return pe_load_failed(folder, "texture.bin");
    if (!(k->pages = pe_skin_pages(k->tex.data, k->tex.size))) return pe_load_failed(folder, "texture.bin pages");
    for (d = 1; d <= 8; ++d) {
        snprintf(name, sizeof name, "day%d.bin", d);
        if (!pe_read(folder, name, &k->day[d]) || !pe_dir(&k->day[d])) return pe_load_failed(folder, name);
    }
    pe_read_rooms(k);
    if (!k->nrooms) pe_log("skin", "%s: rooms.bin missing or unreadable (room animations stay Aya's)", folder);
    k->gun_part = -1;
    if (pe_read(folder, "meta.bin", &meta) && !memcmp(meta.data, "PEMT", 4) && meta.data[4] < 64) k->gun_part = meta.data[4];
    /* PEMT + gun part (u32), optionally GWN1: builder already repaired legs.
     * Only the two built-in folders use this legacy repair; unrelated packs
     * and Aya's own outfits retain their authored animations. The loaded
     * cache above makes this a once-per-skin operation. */
    if (pg_legacy(folder) && !pg_prepared(meta.data, meta.size)) {
        unsigned rest[29][3];
        int repaired = pg_rest(k->model.data, k->model.size, rest);
        if (repaired) repaired = pg_blob(&k->model.data, &k->model.size, 0, rest);
        for (d = 1; repaired && d <= 8; ++d) repaired = pg_blob(&k->day[d].data, &k->day[d].size, 0, rest);
        if (repaired && k->nrooms) repaired = pg_blob(&k->rooms.data, &k->rooms.size, 1, rest);
        if (!repaired) { free(meta.data); return pe_load_failed(folder, "gown animations invalid"); }
        pe_log("skin", "%s: legacy gown leg animations repaired", folder);
    }
    free(meta.data);
    pe_log("skin", "%s loaded: model %u, textures %u on %d page(s), rooms %u", folder, k->model.size, k->tex.size, k->pages, k->nrooms);
    k->ok = 1;
    return k;
}

#define PE_MAX_BUILDERS 8
static const PeSkinAutoBuilder *s_builders[PE_MAX_BUILDERS];
static int s_nbuilders;

int pe1_skin_register_builder(const PeSkinAutoBuilder *builder) {
    if (!builder || s_nbuilders >= PE_MAX_BUILDERS) return 0;
    s_builders[s_nbuilders++] = builder;
    return 1;
}

static const PeSkinAutoBuilder *find_builder(const char *folder) {
    int i;
    if (!folder || !*folder) return NULL;
    for (i = 0; i < s_nbuilders; ++i) {
        if (s_builders[i]->can_build && s_builders[i]->can_build(folder)) return s_builders[i];
    }
    return NULL;
}

static PeSkin *pe_skin_locked_load(const char *folder, int rooms_only) {
    FILE *lock = NULL;
    if (folder && folder[0] != '@') {
        char rel[240], path[PE_SKIN_PATH_MAX];
        if (snprintf(rel, sizeof rel, "pe_skins/%s", folder) >= (int)sizeof rel ||
            pe_mod_path(path, sizeof path, rel) || !(lock = pe_skin_read_begin(path))) return NULL;
    }
    PeSkin *skin = rooms_only ? pe_load_rooms_unlocked(folder) : pe_load_unlocked(folder);
    if (lock) fclose(lock);
    return skin;
}
static PeSkin *pe_load(const char *folder) { return pe_skin_locked_load(folder, 0); }
static PeSkin *pe_load_rooms(const char *folder) { return pe_skin_locked_load(folder, 1); }

int pe1_skin_on_disk(const char *folder) {
    char rel[160], path[1200];
    FILE *f;
    PeSkin *k = pe_find(folder, 1);
    if (!k) return 0;
    if (k->loaded) return k->ok;
    if (!k->checked) {
        k->checked = 1;
        if (folder[0] == '@') return k->present = pe_pack_has(folder, "model.bin");
        snprintf(rel, sizeof rel, "pe_skins/%s/model.bin", folder);
        if (pe_mod_path(path, sizeof path, rel) == 0 && (f = pe_file_open(path, "rb"))) { fclose(f); k->present = 1; }
    }
    return k->present;
}

int pe1_skin_available(const char *folder) {
    if (pe1_skin_on_disk(folder)) return 1;
    return find_builder(folder) != NULL;
}

/* Game model/animation pointers can borrow a loaded skin's buffers. */
int pe1_skin_rebuild_ready(const char *folder) {
    PeSkin *k = pe_find(folder, 0);
    return !k || !k->loaded;
}

void pe1_skin_invalidate_cache(const char *folder) {
    int i;
    for (i = 0; i < s_skins; ++i) {
        PeSkin *k = &s_skin[i];
        if (folder && strcmp(k->folder, folder) != 0) continue;
        if (s_pointed == k) s_pointed = NULL;
        if (s_tex == k) { s_tex = NULL; s_tex_known = 0; }
        if (s_over == k) { s_over = NULL; s_tex_known = 0; }
        pe_skin_texture_forget(k);
        free(k->tex.data);   k->tex.data = NULL;   k->tex.size = 0;
        free(k->model.data); k->model.data = NULL; k->model.size = 0;
        free(k->rooms.data); k->rooms.data = NULL; k->rooms.size = 0;
        for (int d = 0; d <= 8; ++d) { free(k->day[d].data); k->day[d].data = NULL; k->day[d].size = 0; }
        k->nrooms = 0;
        k->checked = 0;
        k->present = 0;
        k->loaded = 0;
        k->ok = 0;
        k->no_place = 0;
    }
}

int pe1_skin_ensure(const char *folder, char *why, size_t size) {
    const PeSkinAutoBuilder *b;
    if (!folder || !*folder) return 1;
    if (pe1_skin_on_disk(folder)) return 1;
    b = find_builder(folder);
    if (!b || !b->build) {
        if (why && size) snprintf(why, size, "Skin files missing for %s", folder);
        return 0;
    }
    if (!b->build(folder, why, size)) return 0;
    pe1_skin_invalidate_cache(folder);
    return pe1_skin_on_disk(folder);
}

int pe1_skin_preview_source(const char *folder, PeModelSource *out) {
    const PeSkinAutoBuilder *b;
    if (!folder || !*folder || !out) return 0;
    memset(out, 0, sizeof *out);
    if (pe1_skin_on_disk(folder)) {
        out->kind = PE_MODEL_SKIN;
        out->folder = folder;
        return 1;
    }
    b = find_builder(folder);
    if (b && b->preview && b->preview(folder, out)) return 1;
    return 0;
}

/* ---- what should be worn ---- */
static int pe_gameplay_bank(void) { return g_SceneAreaType >= 10 && g_SceneAreaType <= 13; }
/* pe_save_loaded, not pe_game_loaded: during a room load the player actor is rebuilt. */
static int pe_can_apply(void) { return pe_save_loaded() && pe_gameplay_bank() && !(g_GameState.flags & PE_LIBERATE); }

/* A texture of several pages can't go over Aya's, so it is worn only with a place in the extra pages:
 * without one she keeps her own clothes, and each room load tries again. */
static PeSkin *pe_wanted(void) {
    const PeCostume *c = pe_wardrobe_worn();
    PeSkin *k = c && c->bank < 0 && c->bundle ? pe_load(c->bundle) : NULL;
    if (!k || k->pages < 2) return k;
    if (!k->no_place && !pe_skin_texture_take(k)) {
        k->no_place = 1;
        pe_log("skin", "%s not worn: no room for its %d texture pages", k->folder, k->pages);
    }
    return k->no_place ? NULL : k;
}

static void pe_try_places_again(void) {
    for (int i = 0; i < s_skins; ++i) s_skin[i].no_place = 0;
}

/* The worn game outfit, while it is the loaded player bundle. */
static const PeCostume *pe_worn_outfit(void) {
    const PeCostume *c = pe_wardrobe_worn();
    return c && c->bank >= 0 && c->bank == g_GameState.loaded_entity_bank ? c : NULL;
}

/* That outfit's room pack. */
static PeSkin *pe_wanted_rooms(void) {
    const PeCostume *c = pe_worn_outfit();
    return c && c->bundle ? pe_load_rooms(c->bundle) : NULL;
}

/* ---- textures ---- */
static void pe_upload(const PeBlob *b) {
    const SceneAssetDirectory *dir = pe_dir(b);
    TimUploadRecord *tim;
    u32 i, n;
    if (!dir) return;
    tim = SceneAsset_ResolveOffset(b->data, dir->timEntries & 0x3FFFFFu);
    n = dir->timEntries >> 22;
    for (i = 0; i < n; ++i) Draw_LoadTimAsset(&tim[i], b->data);
}

/* The game's own texture blob, just read for the upload it is about to do. */
static void pe_keep_game_textures(void) {
    const int index = g_SceneAreaType + 3;
    const u32 size = (u32)(g_PeImageSectorBoundsNext[index] - g_PeImageSectorTable[index]) * PE_SECTOR;
    u8 *copy;
    if (!size || size > PE_FILE_MAX || !(copy = realloc(s_game_tex.data, size))) return;
    memcpy(copy, g_GameState.scene_load_scratch, size);
    pe_checkpoint_changed();
    s_game_tex.data = copy;
    s_game_tex.size = size;
    s_game_tex_bank = g_SceneAreaType;
}

/* Have `k`'s textures (NULL: the game's) ready to draw with; 0 if the game's aren't at hand. */
static int pe_textures(PeSkin *k) {
    if (!k || !pe_skin_texture_take(k)) {
        if (!s_tex_known || s_over != k) {
            if (k) pe_upload(&k->tex);
            else if (s_game_tex.data && s_game_tex_bank == g_GameState.loaded_entity_bank) pe_upload(&s_game_tex);
            else return 0;
        }
        s_over = k;
        s_tex_known = 1;
    }
    s_tex = k;
    return 1;
}

/* Places of skins no longer worn, given back once nothing drawn with them is on the screen. */
static void pe_release_unworn(const PeSkin *wanted) {
    int i;
    for (i = 0; i < s_skins; ++i) {
        PeSkin *k = &s_skin[i];
        if (!pe_tex_held(&k->texture) || k == wanted || k == s_tex || k == s_pointed) k->idle = 0;
        else if (++k->idle > 4) pe_skin_texture_release(k);
    }
}

/* The weapon model follows the player's part animation_id (0x12, Aya's hand). */
static void pe_gun_part(const PeSkin *k) {
    s16 *id = &g_GameState.scene_object.animation_id;
    const int want = k && k->gun_part >= 0 ? k->gun_part : -1;
    if (want >= 0) {
        if (*id != want && (*id == PE_GUN_AYA || *id == s_gun_written)) { *id = (s16)want; s_gun_written = want; }
    } else if (s_gun_written >= 0) {
        if (*id == s_gun_written) *id = PE_GUN_AYA;
        s_gun_written = -1;
    }
}

/* Keep the pointers on `k` (NULL: the game's own, from its buffers). */
static void pe_keep(PeSkin *k) {
    if (k) {
        if (s_pointed != k) pe_restore_rows();
        pe_point_bundle(k->model.data);
        pe_point_day(k->day[pe_day()].data, 1);
        pe_room_rows(k);
        pe_guard_rows(k);
        pe_running_row(k);
    } else if (s_pointed) {
        pe_restore_rows();
        pe_point_bundle(g_GameState.voice_bank_base_1400);
        pe_point_day((u8 *)g_GameState.entity_texture_blob, 0);
        pe_log("skin", "the game's own model and rows back");
    }
    pe_gun_part(k);
    s_pointed = k;
}

/* A game outfit worn where the story has another: the room's animations for that other skeleton
 * are swapped for the pack's copies, retargeted to the outfit's (the model stays the game's). Rows
 * with no copy (no pack, or none for that row) are fitted to the outfit's parts (pe_fit_rows). */
static void pe_keep_rooms(void) {
    PeSkin *r;
    int outfit;
    if (s_pointed) return;
    outfit = pe_can_apply() && pe_worn_outfit();
    r = outfit ? pe_wanted_rooms() : NULL;
    if ((s_room_pack && s_room_pack != r) || (s_fitting && !outfit)) pe_restore_rows();   /* that outfit came off */
    if (!outfit) return;
    s_room_pack = r;
    if (r) {
        pe_room_rows(r);
        pe_running_row(r);
    }
    s_fitting |= pe_fit_rows();
}

/* Her actor takes the model and idle row again, as the room load does (step 0x27). 0: no memory for
 * the model's packets, and the actor is as it was. */
static int pe_rebind_player(void) {
    FieldActor *player = g_PlayerEntity;
    if (!player || !g_GameState.bank_slots[0]) return 0;
    if (!Entity_FitModelAllocation(player, g_GameState.bank_slots[0])) return 0;
    player->model_state.model_header = g_GameState.bank_slots[0];
    player->action_data = g_GameState.bank_rows[0][PE_IDLE_MODE];
    Entity_SetActionMode((BattleEntity *)player, PE_IDLE_MODE);
    Render_SetupPlayerModel(&player->render_object, player->model_state.model_header,
                           (u8 *)player->allocation_block + 2 * sizeof(RenderShadowQuad), 1);
    Render_InitRoomPrimState(&player->render_object);
    Render_DrawWithAnim(&player->render_object, player->action_data, 0, &g_RenderLightingState);
    player->render_object.header->shadow_radius = player->render_object.hit_cylinder.radius * 2;
    return 1;
}

/* ---- mirror ---- */
/* Seven rooms (mirror_model.c) reflect the player with an actor of their own: it copies her pose
 * but draws the room's copy of Aya's mesh. While a skin is worn that actor draws the skin's model
 * from a buffer of ours; its own model fields go back when the skin comes off. */
static FieldActor *s_mirror;                 /* the actor we gave the skin's model, or NULL */
static RenderObjectEntity s_mirror_own;      /* its own model fields, from before */
static u8 *s_mirror_buf;
static size_t s_mirror_cap;

static void pe_mirror_fields(RenderObjectEntity *to, const RenderObjectEntity *from) {
    to->header = from->header;
    to->parts = from->parts;
    to->vertices = from->vertices;
    to->vertex_colours = from->vertex_colours;
    to->primitive_descriptors = from->primitive_descriptors;
    to->model_section14 = from->model_section14;
    to->bounds_vertices = from->bounds_vertices;
    to->projection_origin = from->projection_origin;
    to->matrix_commands = from->matrix_commands;
    to->primitive_buffer = from->primitive_buffer;
    to->hit_cylinder = from->hit_cylinder;
    to->animation_entries = from->animation_entries;
    to->matrices = from->matrices;
    to->active_matrix = NULL;
    to->draw_count = from->draw_count;
}

static FieldActor *pe_mirror_actor(void) {
    FieldActor *a;
    for (a = g_FieldActorListHead; a; a = a->next)
        if (a != g_PlayerEntity && (a->render_object.flags_9C & 0x1000) && a->render_object.animation_state == 5 &&
            a->render_object.reflection_owner == g_PlayerEntity)
            return a;
    return NULL;
}

static void pe_mirror(void) {
    FieldActor *m = g_PlayerEntity ? pe_mirror_actor() : NULL;
    RenderObjectHeader *want = s_pointed && g_PlayerEntity ? g_PlayerEntity->render_object.header : NULL;
    RenderObjectEntity tmp;
    size_t size;
    s8 *setup;
    u16 shadow;
    if (s_mirror && s_mirror != m) s_mirror = NULL;             /* a room change freed it */
    if (!m) return;
    if (!want) {
        if (s_mirror) {
            pe_mirror_fields(&m->render_object, &s_mirror_own);
            s_mirror = NULL;
            pe_log("skin", "mirror: the room's own model back");
        }
        return;
    }
    if (s_mirror && m->render_object.header == want) return;
    size = 2 * (want->packet34_count * sizeof(RenderPacket34) + want->packet28_count * sizeof(RenderPacket28) +
                want->packet24_count * sizeof(RenderPacket24) + want->packet1c_count * sizeof(RenderPacket1C)) +
           want->animation_entry_count * sizeof(RenderAnimationLookupEntry) + want->part_count * sizeof(RenderMatrix);
    if (size > s_mirror_cap) {
        u8 *b = realloc(s_mirror_buf, size);
        if (!b) return;
        s_mirror_buf = b;
        s_mirror_cap = size;
    }
    if (!s_mirror) s_mirror_own = m->render_object;
    tmp = m->render_object;
    shadow = want->shadow_radius;                               /* the setup clears it in the shared header */
    Render_SetupEntityPrims(&tmp, want, s_mirror_buf, 0x3C0, 0x100, 0, 0x1C0, 0, &setup, 1);   /* 0: its faces name their place */
    want->shadow_radius = shadow;
    pe_mirror_fields(&m->render_object, &tmp);
    s_mirror = m;
    pe_log("skin", "mirror: wearing the skin's model");
}

/* ---- hooks ---- */
static int pe_on_mirror_model(void *owner, void *user) {
    (void)user;
    return owner && owner == g_PlayerEntity && (s_pointed || pe_worn_outfit());
}

static int pe_on_player_bank(void *ctx, void *user) {
    PeSkin *k;
    (void)ctx;
    (void)user;
    if (!pe_save_loaded()) return 0;
    if (g_GameState.entity_texture_phase == 0) pe_try_places_again();
    k = pe_can_apply() ? pe_wanted() : NULL;
    if (g_GameState.entity_texture_phase == 0)
        pe_log("skin", "model load: bank %d (loaded %d) new=%d wanted=%s vram=%s", g_SceneAreaType,
               g_GameState.loaded_entity_bank, (g_GameState.flags & PE_NEW_BUNDLE) != 0, k ? k->folder : "own",
               !s_tex_known ? "unknown" : s_tex ? s_tex->folder : "game");
    if (g_GameState.entity_texture_phase == 0 && !(g_GameState.flags & PE_NEW_BUNDLE)) {
        /* Unknown after a load (VRAM may hold anything), or the game's not at hand: let the game
         * load its bundle again, through the upload above. */
        if (!s_tex_known || !pe_textures(k)) {
            g_GameState.flags |= PE_NEW_BUNDLE;
            g_GameState.story_day_flags |= 1u;               /* a new bundle needs its own rows */
        }
    }
    return 0;
}

/* The game just read Aya's texture blob. A worn skin's goes beside it, or (no extra pages) in its place. */
static int pe_on_player_textures(void *ctx, void *user) {
    PeSkin *k;
    (void)user;
    if (!pe_save_loaded() || ctx != g_GameState.scene_load_scratch) return 0;
    pe_keep_game_textures();
    k = pe_can_apply() ? pe_wanted() : NULL;
    s_tex = k;
    s_tex_known = 1;
    s_over = NULL;
    if (!k) return 0;
    if (pe_skin_texture_take(k)) {
        pe_log("skin", "%s textures in, extra page", k->folder);
        return 0;                                             /* the game puts Aya's in their place */
    }
    pe_upload(&k->tex);
    s_over = k;
    pe_log("skin", "%s textures in, over Aya's", k->folder);
    return 1;                                                 /* the game skips Aya's */
}

/* Not pe_can_apply: the room load's player steps (Scene_InitEntityPlayer 0x20) set flags 0x20000
 * until the end of step 0x27, so here it would always say no and her actor would take the game's
 * model under the skin's textures. Liberate's own model is bank 14, outside the gameplay banks. */
static int pe_on_player_rows(void *ctx, void *user) {
    PeSkin *k;
    (void)ctx;
    (void)user;
    if (!pe_save_loaded()) return 0;
    k = pe_gameplay_bank() && s_tex_known ? s_tex : NULL;
    pe_log("skin", "player rows: bank %d flags %X vram=%s -> %s", g_SceneAreaType, (unsigned)g_GameState.flags,
           !s_tex_known ? "unknown" : s_tex ? s_tex->folder : "game", k ? k->folder : "game's model");
    pe_keep(k);
    /* Step 0x27 sets her actor up with this model next, and is asked again every frame until it can:
     * a scene or a battle would wait for ever for memory that may never come free. The game's own
     * model fits the block she has. */
    if (k && g_GameState.scene_init_phase == PE_PLAYER_STEP && g_PlayerEntity &&
        !Entity_FitModelAllocation(g_PlayerEntity, g_GameState.bank_slots[0])) {
        pe_log("skin", "%s not worn: no memory for its model now", k->folder);
        if (!pe_textures(NULL)) s_tex = NULL;
        pe_keep(NULL);
    }
    pe_keep_rooms();
    return 0;
}

/* Every frame: keep the pointers; a costume changed in free field goes in at once. */
static int pe_on_frame(void *ctx, void *user) {
    PeSkin *k, *const worn = s_pointed;
    (void)ctx;
    (void)user;
    if (!pe_game_loaded()) return 0;
    k = pe_can_apply() ? pe_wanted() : NULL;
    pe_release_unworn(k);
    pe_keep_rooms();
    if (!s_tex_known && !k) return 0;                   /* nothing to put on; the next load tells us */
    if (s_instant && (k != s_tex || !s_tex_known) && !pe_in_battle() && pe_free_field() && g_PlayerEntity && pe_textures(k)) {
        pe_keep(k);
        if (pe_rebind_player()) {
            pe_log("skin", "wearing %s (instant)", k ? k->folder : "Aya's own");
        } else {                                        /* what she has on stays until there is memory */
            pe_keep(worn);
            pe_textures(worn);
        }
    } else if (s_pointed || k) {
        pe_keep(s_tex == k ? k : s_pointed);
    }
    pe_mirror();
    return 0;
}

static int pe_on_battle(void *ctx, void *user) {
    (void)ctx;
    (void)user;
    if (s_pointed && pe_can_apply()) pe_keep(s_pointed);
    pe_keep_rooms();
    return 0;
}

/* A loaded save or a new room load brings the game's own buffers back. */
static int pe_on_load(void *ctx, void *user) {
    (void)ctx;
    (void)user;
    s_tex_known = 0;
    pe_try_places_again();
    s_tex = s_over = s_pointed = s_room_pack = NULL;
    s_fitting = 0;
    s_mirror = NULL;
    s_gun_written = -1;
    memset(s_replaced, 0, sizeof s_replaced);
    return 0;
}

void pe1_skin_register(const char *mod_id) {
    pe_hook_add(PE_HOOK_MIRROR_MODEL, pe_on_mirror_model, NULL, PE_PRIORITY_NORMAL, mod_id);
    pe_hook_add(PE_HOOK_PLAYER_BANK, pe_on_player_bank, NULL, PE_PRIORITY_LATE, mod_id);   /* after the Wardrobe's bank */
    pe_hook_add(PE_HOOK_PLAYER_TEXTURES, pe_on_player_textures, NULL, PE_PRIORITY_NORMAL, mod_id);
    pe_hook_add(PE_HOOK_PLAYER_ROWS, pe_on_player_rows, NULL, PE_PRIORITY_NORMAL, mod_id);
    pe_menu_register_toggle(PE_PAGE_WARDROBE, "Instant swap",
        "Change into and out of character costumes in place. Off: the room reloads, as the recomp did.", &s_instant, NULL);
    pe_hook_add(PE_HOOK_FRAME, pe_on_frame, NULL, PE_PRIORITY_LATE, mod_id);
    pe_hook_add(PE_HOOK_BATTLE_UPDATE, pe_on_battle, NULL, PE_PRIORITY_LATE, mod_id);
    pe_hook_add(PE_HOOK_SAVE_READ, pe_on_load, NULL, PE_PRIORITY_NORMAL, mod_id);
}

#if PE_NATIVE_STATE_CPU_COMPONENTS
#include "pe_checkpoint_collection.h"
int pe_skin_checkpoint_walk(const unsigned char*in,unsigned char*out,int apply){
if(s_checkpoint_epoch==UINT32_MAX||s_tex||s_pointed||s_room_pack||s_fitting)return 0;for(int i=0;i<s_skins;i++)if(s_skin[i].loaded)return 0;for(int i=0;i<PE_ROWS_PER_BANK;i++)if(s_replaced[i])return 0;
if((s_game_tex.size&&!s_game_tex.data)||s_game_tex.size>PE_FILE_MAX)return 0;
if(apply&&(!in||!pe_skin_checkpoint_walk(in,0,0)))return 0;PeCheckpointWire w={in,out,0,apply,1};PE_CK_U(w,s_checkpoint_epoch,1,UINT32_MAX-1,1);PE_CK_S(w,s_game_tex_bank,-1,255,1);PE_CK_U(w,s_game_tex.size,0,PE_FILE_MAX,1);PE_CK_S(w,s_instant,0,1,1);PE_CK_S(w,s_tex_known,0,1,0);PE_CK_S(w,s_gun_written,-1,INT_MAX,0);return w.ok&&w.at==24;}
#endif
