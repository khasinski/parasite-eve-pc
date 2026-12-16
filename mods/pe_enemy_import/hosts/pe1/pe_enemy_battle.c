/* Enemy import: an imported enemy joins a picked fight as an enemy of its own.
 *
 * Nothing of the room is replaced. The imported enemy is a new actor taken from the game's actor
 * pool and given an enemy record of its own in the battle's table (Entity_AllocSlot), so the
 * battle sees one more enemy:
 *   - Aya can target it, her shots hit it through the game's own rules (evasion, damage numbers,
 *     the impact effect), its time bar fills like any enemy's, and when its HP reaches 0 the
 *     game's own death steps count it down, fade it, give its EXP and free the actor; the battle
 *     is won when every enemy, the room's and the imported ones, is beaten;
 *   - it has no PE model: the actor is drawn by this mod (PE_HOOK_ACTOR_RENDER), posed with the
 *     pack's bones (every vertex on its bone, joint vertices half and half on two);
 *   - it fights by itself (pe_foe_think, every battle frame): it turns to Aya and walks to her
 *     (the game's floor and wall checks still apply to the move), and when its time bar is full
 *     and Aya is in reach it plays one of its attacks; at the attack's blow frame, if Aya is still
 *     in reach and in front, the blow lands through the game's own enemy-hit path (the flags an
 *     enemy's hit sphere sets): the game takes the HP (attack power less Aya's defense and armor,
 *     a chance of a critical), plays her hit reaction and shows the number. Shots stop it for its
 *     hurt anim (not mid-attack); at 0 HP it plays its death anim before the game fades it;
 *   - while the game stops enemies (Aya's command menu) it stands still.
 * The room's own enemies fight too, unless Fights > Room's enemies is "Sent away": they are taken
 * out of the battle as it opens (no EXP for them), and the imported enemy stands where the first
 * one was. When the opening outlasts PE_OPEN_LIMIT (a story line the player has not pressed
 * through yet, as M118's), the imported enemy joins then but the room's enemies stay until the
 * clock runs (Aya's time bar moves): the opening's scene uses them (M118's Giant Dogman), and
 * sent away mid-scene it never ends, nor the battle.
 * The texture and palettes are held by the host's texture manager ("texture_memory") in extra
 * pages the game never reads or writes, so nothing of the room's has to be saved or put back. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <SDL3/SDL.h>

#include "pe_enemy_battle.h"
#include "re_play_api.h"
#include "../../pe_enemy_build.h"
#include "../../pe_enemy_pack.h"
#include "pe_imp_enemy.h"
#include "pe_imp_json.h"
#include "pe_game.h"
#include "pe_mod_host.h"
#include "pe_services.h"
#include "pe_tex_api.h"
#include "pe1/battle.h"
#include "pe1/battle_entity_anim.h"
#include "pe1/battle_runtime.h"
#include "pe1/battle_start.h"
#include "pe1/battle_turn.h"
#include "pe1/memcard.h"
#include "pe1/menu_inventory.h"
#include "pe1/draw_buffers.h"
#include "pe1/entity_allocation.h"
#include "pe1/entity_frame_update.h"
#include "pe1/field_actor.h"
#include "pe1/field_collision.h"
#include "pe1/game_state.h"
#include "pe1/game_state_types.h"
#include "pe1/gte_types.h"
#include "pe1/player_entity.h"
#include "pe1/psyq_gpu.h"
#include "pe1/render_camera.h"
#include "pe1/render_object.h"
#include "pe1/render_packets.h"

#define MOD_ID "pe_enemy_import"
#define PE_FOES_MAX PE_RE_BATTLE_MAX_FOES
_Static_assert(PE_FOES_MAX <= sizeof g_BattleEnemySlots / sizeof *g_BattleEnemySlots, "Imported foes must fit native enemy slots");
_Static_assert(PE_FOES_MAX <= BATTLE_TARGET_CAPACITY, "All imported foes must fit the native target list");
#define PE_FORMS_MAX 5
#define PE_TEX_W 256          /* 16-bit words: 512 8-bit texels, the pack builder's limit */
#define PE_TEX_H 256
#define PE_CLUTS_MAX 12
#define PE_PI 3.14159265358979323846
#define PE_FOE_TYPE 0xEE      /* actor type no room uses: no PE model, voice or script tables */
#define PE_CHARGE_FULL 0x2328 /* the battle's full time bar */
#define PE_OPEN_FRAMES 10     /* battle frames after the opening before joining */
#define PE_OPEN_LIMIT 900     /* an opening that never ends: join anyway, and start the clock */
#define PE_TURN_STEP 0x60     /* turning per frame, 4096 = a full turn */
#define PE_BATTLE_SQUARE 0x2000u /* Square after Boot_BuildRenderFlagTable maps the pad */

typedef struct {
    RenderNativeTag tag;
    u32 color, xy0, uv0, xy1, uv1, xy2, uv2;
} PeFt3;

enum { ROLE_ATTACK = PE_ANIM_ROLES, ROLE_ENTRANCE, ROLE_WAKE, ROLE_SUMMON };

typedef struct PeBattlePack {
    PeEnemyPack pack;
    struct PeBattlePack *next;
    char path[1200];
    PeTexHold texture;
    int height;
    int refused;                     /* no room for it: not asked for again until a foe joins with it */
} PeBattlePack;

typedef struct {
    FieldActor *actor;
    PeBattlePack *resource;
    unsigned serial;                 /* the actor's field_sfx_id: a reused actor has another */
    int anim, role, attack;          /* attack: index + 1 while attacking */
    double frame;
    int blow_done, stagger, last_hp, dead;
    int entrance_frames, entrance_loop, wake_anim, forms, lift;
    int drawn_frames, tris, hits, damage_done, attacks_started;
    int event_frame, sounds;         /* last frame whose events ran; sounds played */
    unsigned seen;                   /* bit per role: idle walk hurt die, attack = 1 << 4 */
    int room_slot;                   /* the imported room's enemy slot it stands for; -1: a summon */
    const struct PeHabit *habit;     /* RE-Play's own habits for its kind (zombie, dog, licker), or NULL */
    int hold, bites, knock;          /* frames left holding Aya, bites still to come, knock-back frames */
    int retreat;                     /* frames left backing off after a blow */
} PeFoe;

/* RE-Play's own habits per kind of enemy (written for RE-Play, not taken from the original game's code). */
typedef struct PeHabit {
    const char *name;
    double lunge;                    /* starts an attack from this many times its reach and closes the rest */
    double close;                    /* how near the lunge takes it, in body radii */
    int hold;                        /* a landed blow holds Aya (and bites again) */
    int retreat;                     /* frames it backs off after its blow */
    double retreat_step, knock_step; /* body radii per frame */
    double push;                     /* a landed blow shoves Aya back this many body radii */
    int bleed;                       /* flecks per hit */
    uint8_t rgb[3];                  /* the flecks' colour at full strength */
} PeHabit;
static const PeHabit k_zombie = {"zombie", 1.4, 1.6, 1, 0, 0.0, 0.12, 0.0, 10, {0xC0, 0x10, 0x08}};
/* dogs: a long, quick leap from well out, a bite, and a few quick steps back before the next run */
static const PeHabit k_dog = {"dog", 2.4, 1.3, 0, 14, 0.25, 0.18, 0.0, 8, {0xC0, 0x10, 0x08}};
/* lickers: a pounce from further out than a zombie's lunge, a heavy slash that shoves Aya away; they
 * barely flinch */
static const PeHabit k_licker = {"licker", 1.9, 1.5, 0, 6, 0.15, 0.04, 2.5, 12, {0xC0, 0x10, 0x08}};
/* crows: a swoop from far off, a peck, and a long climb away before the next */
static const PeHabit k_crow = {"crow", 3.0, 1.2, 0, 22, 0.3, 0.2, 0.0, 4, {0xA0, 0x10, 0x10}};
/* spiders: a short scuttle in, a bite, a scuttle back; they bleed pale green */
static const PeHabit k_spider = {"spider", 1.6, 1.4, 0, 10, 0.2, 0.1, 0.0, 8, {0x70, 0xA0, 0x30}};
/* plants: rooted, so no lunge or backing off; a lash that shoves Aya away; green sap */
static const PeHabit k_ivy = {"plant", 1.0, 1.6, 0, 0, 0.0, 0.0, 1.5, 8, {0x30, 0x90, 0x20}};
/* moths: a short dive and a flutter back */
static const PeHabit k_moth = {"moth", 1.5, 1.3, 0, 12, 0.2, 0.15, 0.0, 4, {0x90, 0x90, 0x40}};
/* G's young: a quick lunge and they latch on and bite like a zombie's hold */
static const PeHabit k_embryo = {"G young", 1.6, 1.3, 1, 0, 0.0, 0.15, 0.0, 6, {0xB0, 0x20, 0x20}};
/* G and its forms, and the Super Tyrant: slow, heavy, a blow that throws Aya back, hardly moved by shots */
static const PeHabit k_heavy = {"heavy", 1.3, 1.4, 0, 0, 0.0, 0.03, 2.0, 14, {0xC0, 0x10, 0x08}};
/* Mr. X: a steady walk that doesn't stop for shots, and a punch that sends Aya well back */
static const PeHabit k_mr_x = {"Mr. X", 1.2, 1.5, 0, 0, 0.0, 0.0, 3.0, 4, {0x70, 0x10, 0x10}};
/* the Alligator: no lunge to speak of, but jaws that close on Aya and hold her */
static const PeHabit k_alligator = {"Alligator", 1.0, 1.5, 1, 0, 0.0, 0.0, 0.0, 10, {0xC0, 0x10, 0x08}};

/* Blood from a hit: small red flecks thrown from the wound that fall and fade (RE-Play's own effect). */
enum { PE_BLOOD_MAX = 48, PE_BLOOD_LIFE = 18 };
typedef struct {
    RenderNativeTag tag;
    u32 color, xy0, xy1, xy2;
} PeF3;
typedef struct { double x, y, z, vx, vy, vz; int life; } PeFleck;

static struct { char folder[64], name[32]; } s_list[PE_ENEMY_PACKS_MAX];
static int s_listed;
static char s_dir[1024];

static PeBattlePack s_resources[PE_FOES_MAX * PE_FORMS_MAX];
static int s_resource_count;
static PeBattlePack *s_roster[PE_FOES_MAX];
static struct { int pose, wake, loop; } s_entrance[PE_FOES_MAX];
static struct {
    PeBattlePack *offspring;
    int parent, anim;
} s_summon;
static int s_armed, s_canister_armed, s_launcher_armed;
static int s_send_away, s_count = 1;
enum { LAUNCHER_NONE, LAUNCHER_WAITING, LAUNCHER_DROPPED, LAUNCHER_HELD, LAUNCHER_FIRED };

static struct {
    int active, frames, open_frames, joined, sent_away, room_enemies;
    int direct;                      /* started in place: no room enemies, the imported ones join at once */
    int away_later;                  /* joined during the opening: send the room's enemies away
                                      * once the clock runs */
    int stay;                        /* no imported enemy could join: the room's enemies stay */
    PeFoe foe[PE_FOES_MAX];
    int foes, placed_foes;
    PeFoe *last_blow;                /* the foe whose blow the game is taking now */
    int last_blow_frames;
    int canister_exposed, canister_detonated;
    int launcher;
    char result[96];
} s;

static int16_t s_posed[PE_ENEMY_MAX_VERTICES][3];
static PeFt3 s_prims[PE_FOES_MAX][2][PE_ENEMY_MAX_TRIANGLES];
static PeFleck s_flecks[PE_FOES_MAX][PE_BLOOD_MAX];       /* offsets from the foe's feet, PE field units */
static PeF3 s_fleck_prims[PE_FOES_MAX][2][PE_BLOOD_MAX];
static unsigned s_fleck_seed = 0x2545F491u;

static const char *const k_role_names[] = {"idle", "walk", "hurt", "die", "attack", "entrance", "wake", "summon"};

/* ---- the list of packs ---- */

static int pe_cmp(const void *a, const void *b) { return strcmp(*(char *const *)a, *(char *const *)b); }

static void pe_scan(void) {
    char **list;
    int count, i;
    s_listed = 0;
    if (pe_mod_path(s_dir, sizeof s_dir, "pe_enemies") != 0) return;
    if (!(list = SDL_GlobDirectory(s_dir, "*", 0, &count))) return;
    qsort(list, (size_t)count, sizeof *list, pe_cmp);
    for (i = 0; i < count && s_listed < PE_ENEMY_PACKS_MAX; ++i) {
        char path[1300];
        SDL_PathInfo info;
        if (list[i][0] == '.' || strlen(list[i]) >= sizeof s_list[0].folder) continue;
        snprintf(path, sizeof path, "%s/%s/enemy.json", s_dir, list[i]);
        if (!SDL_GetPathInfo(path, &info) || info.type != SDL_PATHTYPE_FILE) continue;
        snprintf(s_list[s_listed].folder, sizeof s_list[0].folder, "%s", list[i]);
        snprintf(s_list[s_listed].name, sizeof s_list[0].name, "%s", list[i]);
        PjNode *manifest = pj_load(path, NULL, 0);
        if (manifest) {
            const char *source = pj_str(pj_get(manifest, "source"), NULL);
            const char *name = pj_str(pj_get(manifest, "name"), NULL);
            const int scene = pe_imp_enemy_body(source) == PE_IMP_ENEMY_SCENE;
            if (name && *name && strlen(name) < sizeof s_list[0].name)
                snprintf(s_list[s_listed].name, sizeof s_list[0].name, "%s", name);
            pj_free(manifest);
            if (scene) continue;
        }
        pe_mod_log(MOD_ID, "enemy pack %s (%s) found", s_list[s_listed].folder, s_list[s_listed].name);
        s_listed++;
    }
    SDL_free(list);
}

unsigned pe_enemy_choice_count(void) { return 1u + (unsigned)s_listed; }

const char *pe_enemy_choice_name(unsigned i) {
    if (i == 0) return "None";
    return i <= (unsigned)s_listed ? s_list[i - 1].name : "";
}

int pe_enemy_battle_pack_path(int choice, char *out, size_t size) {
    if (choice <= 0 || choice > s_listed) return -1;
    const int written = snprintf(out, size, "%s/%s", s_dir, s_list[choice - 1].folder);
    return written < 0 || (size_t)written >= size ? -1 : 0;
}

static int pe_pack_height(const PeEnemyPack *pack) {
    int top = 0;
    for (int i = 0; i < pack->vertices; i++)
        if (-pack->vertex[i].y > top) top = -pack->vertex[i].y;
    return top > 50 ? top : 500;
}

/* ---- its texture ----
 * One 8-bit picture and its palettes per pack, shared by every foe made from it. The manager lets go
 * of it when the battle ends, the room changes or a save loads; a foe still drawn then asks again. */

static void pe_texture_release(PeBattlePack *resource) {
    pe_tex_drop(&resource->texture);
    resource->refused = 0;
}

/* 1 when the pack's texture is loaded. */
static int pe_texture_load(PeBattlePack *resource) {
    const PeEnemyPack *pack = &resource->pack;
    const PeTexRequest req = {.struct_size = sizeof req, .owner = MOD_ID, .tag = pack->name, .scope = PE_TEX_SCOPE_BATTLE,
        .bpp = PE_TEX_8BPP, .tex_w = pack->tex_w / 2, .tex_h = pack->tex_h,
        .pixels = (const uint16_t *)(const void *)pack->pixels, .clut_count = pack->palettes, .cluts = pack->palette};
    if (pe_tex_held(&resource->texture)) return 1;
    resource->refused = !pe_tex_hold(&resource->texture, &req);
    if (resource->refused)
        pe_mod_log(MOD_ID, "battle: no texture memory for %s: %s", pack->name, pe_tex_why_not());
    else
        pe_mod_log(MOD_ID, "battle: %s texture loaded (%dx%d, %d palettes)", pack->name, pack->tex_w, pack->tex_h, pack->palettes);
    return !resource->refused;
}

static void pe_free_resources(void) {
    for (int i = 0; i < s_resource_count; i++) {
        pe_texture_release(&s_resources[i]);
        pe_enemy_pack_free(&s_resources[i].pack);
    }
    s_resource_count = 0;
    s_summon.offspring = NULL;
}

static PeBattlePack *pe_load(const char *dir) {
    char err[200];
    for (int i = 0; i < s_resource_count; i++)
        if (!strcmp(s_resources[i].path, dir)) return &s_resources[i];
    if (s_resource_count == PE_FOES_MAX * PE_FORMS_MAX) return NULL;
    PeBattlePack *resource = &s_resources[s_resource_count];
    PeEnemyPack *pack = &resource->pack;
    if (pe_enemy_pack_load(pack, dir, err, sizeof err)) {
        pe_mod_log(MOD_ID, "enemy pack %s refused: %s", dir, err);
        pe_toast("Fights: that enemy pack can't be used (see pe_mods.log)");
        return NULL;
    }
    if (pack->tex_w > 2 * PE_TEX_W || (pack->tex_w & 1) || pack->tex_h > PE_TEX_H ||
        pack->palettes > PE_CLUTS_MAX) {
        pe_mod_log(MOD_ID, "enemy pack %s refused: texture must fit %dx%d with even width and up to %d palettes",
                   dir, 2 * PE_TEX_W, PE_TEX_H, PE_CLUTS_MAX);
        pe_enemy_pack_free(pack);
        return NULL;
    }
    snprintf(resource->path, sizeof resource->path, "%s", dir);
    resource->height = pe_pack_height(pack);
    resource->next = NULL;
    resource->texture = (PeTexHold){0};
    resource->refused = 0;
    s_resource_count++;
    pe_mod_log(MOD_ID, "enemy pack %s loaded: %s, %d bones, %d vertices, %d triangles, %d anims, %d attacks, hp %d",
               pack->folder, pack->name, pack->bones, pack->vertices, pack->triangles, pack->anims,
               pack->attacks, pack->hp);
    return resource;
}

int pe_enemy_battle_preview(PeEnemyPack *pack) {
    if (s.active || s_armed || pack->tex_w > 2 * PE_TEX_W || (pack->tex_w & 1) ||
        pack->tex_h > PE_TEX_H || pack->palettes > PE_CLUTS_MAX) return -1;
    pe_free_resources();
    PeBattlePack *resource = &s_resources[s_resource_count++];
    resource->pack = *pack;
    resource->path[0] = 0;
    resource->height = pe_pack_height(pack);
    resource->next = NULL;
    resource->texture = (PeTexHold){0};
    resource->refused = 0;
    s_roster[0] = resource;
    s_entrance[0].pose = s_entrance[0].wake = -1;
    s_entrance[0].loop = 0;
    s_send_away = s_count = s_armed = 1;
    return 0;
}

static PeBattlePack *pe_load_form(const char *asset) {
    char folder[64], dir[1200], manifest[1240], why[160];
    if (pe_enemy_pack_name(asset, folder, sizeof folder)) return NULL;
    snprintf(dir, sizeof dir, "%s/%s", s_dir, folder);
    const PeEnemyBuildApi *api = pe_service_get(PE_ENEMY_BUILD_SERVICE, PE_ENEMY_BUILD_SERVICE_VERSION);
    if (api && api->struct_size >= sizeof *api) api->ensure(asset, why, sizeof why);
    snprintf(manifest, sizeof manifest, "%s/enemy.json", dir);
    SDL_PathInfo info;
    return SDL_GetPathInfo(manifest, &info) && info.type == SDL_PATHTYPE_FILE ? pe_load(dir) : NULL;
}

/* Resolve successors before combat. A missing form ends the chain at the last available model. */
static void pe_load_forms(PeBattlePack *first) {
    PeBattlePack *seen[PE_FORMS_MAX] = {first};
    PeBattlePack *current = first;
    for (int i = 1; i < PE_FORMS_MAX && current->pack.next_form[0]; i++) {
        PeBattlePack *next = current->next;
        if (!next) {
            const char *asset = current->pack.next_form;
            const char *source = current->pack.source;
            const char *archive = strstr(source, "-cdemd");
            const char *colon = strchr(source, ':');
            char variant[sizeof current->pack.next_form];
            if (archive && colon && !strstr(asset, "-cdemd") &&
                !strncmp(source, asset, (size_t)(colon - source + 1)) &&
                snprintf(variant, sizeof variant, "%s%s", asset, archive) < (int)sizeof variant)
                next = pe_load_form(variant);
            if (!next) next = pe_load_form(asset);
        }
        if (!next) {
            pe_mod_log(MOD_ID, "next form %s unavailable for %s", current->pack.next_form, current->pack.name);
            break;
        }
        for (int j = 0; j < i; j++)
            if (seen[j] == next) {
                current->next = NULL;
                pe_mod_log(MOD_ID, "next form cycle for %s", current->pack.name);
                return;
            }
        current->next = next;
        seen[i] = current = next;
    }
}

void pe_enemy_battle_arm(int choice, int count, int send_away) {
    if (s.active) return;
    s_armed = 0;
    pe_free_resources();
    if (choice <= 0 || choice > s_listed) return;
    s_count = count < 1 ? 1 : count > PE_FOES_MAX ? PE_FOES_MAX : count;
    s_send_away = send_away;
    char dir[1200];
    if (pe_enemy_battle_pack_path(choice, dir, sizeof dir)) return;
    PeBattlePack *resource = pe_load(dir);
    if (!resource) return;
    pe_load_forms(resource);
    for (int i = 0; i < s_count; ++i) {
        s_roster[i] = resource;
        s_entrance[i].pose = s_entrance[i].wake = -1;
        s_entrance[i].loop = 0;
    }
    s_armed = 1;
}

/* Where each roster enemy stood beside Aya in the imported room (PE field units from her), so
 * the battle opens with them there instead of in a row ahead of her. */
static struct { int set; double dx, dz; int slot, has_slot; } s_start[PE_FOES_MAX];

void pe_enemy_battle_set_start(int i, double dx, double dz) {
    if (i < 0 || i >= PE_FOES_MAX) return;
    s_start[i].set = 1, s_start[i].dx = dx, s_start[i].dz = dz;
}

/* A room slot's own walking pace in field units a frame (0: its pack's speed). Kept across battles
 * (a slot's pace is its kind's); a new room's enemies set theirs. */
static double s_slot_speed[32];

void pe_enemy_battle_set_slot_speed(int slot, double speed) {
    if ((unsigned)slot < 32) s_slot_speed[slot] = speed;
}

void pe_enemy_battle_set_room_slot(int i, int slot) {
    if (i < 0 || i >= PE_FOES_MAX) return;
    s_start[i].slot = slot, s_start[i].has_slot = 1;
}

void pe_enemy_battle_begin_roster(void) {
    if (s.active) return;
    memset(s_start, 0, sizeof s_start);
    s_armed = 0;
    s_count = 0;
    s.foes = s.placed_foes = 0;
    s_send_away = 1;
    pe_free_resources();
}

int pe_enemy_battle_add_pack(const char *pack, const char *entrance, const char *room_move, int follow_forms) {
    if (s.active || s_count >= PE_FOES_MAX) return 0;
    char dir[1200];
    const int written = snprintf(dir, sizeof dir, "%s/%s", s_dir, pack);
    if (written < 0 || (size_t)written >= sizeof dir) return 0;
    PeBattlePack *resource = pe_load(dir);
    if (!resource) return 0;
    if (follow_forms) pe_load_forms(resource);
    s_entrance[s_count].pose = entrance ? pe_enemy_pack_anim(&resource->pack, entrance) : -1;
    s_entrance[s_count].wake = -1;
    s_entrance[s_count].loop = 0;
    if (s_entrance[s_count].pose >= 0) {
        char wake[sizeof resource->pack.anim[0].name];
        const int written = snprintf(wake, sizeof wake, "%s" PE_IMP_ENEMY_WAKE_SUFFIX, entrance);
        if (written >= 0 && (size_t)written < sizeof wake)
            s_entrance[s_count].wake = pe_enemy_pack_anim(&resource->pack, wake);
    }
    const char *move_name = room_move ? strrchr(room_move, '/') : NULL;
    if (move_name) {
        char store[1100], why[160], name[24];
        snprintf(name, sizeof name, "feeding_%s", move_name + 1);
        int pose = pe_enemy_pack_anim(&resource->pack, name);
        PeImpAnimation moves;
        if (pose < 0 && !pe_mod_path(store, sizeof store, "import/store") &&
            !pe_imp_catalog_animation(store, room_move, &moves, why, sizeof why)) {
            pose = pe_enemy_add_room_move(&resource->pack, &moves, 0, name);
            pe_imp_animation_free(&moves);
        }
        if (pose >= 0) {
            s_entrance[s_count].pose = pose;
            s_entrance[s_count].wake = -1;
            s_entrance[s_count].loop = 1;
        }
    }
    s_roster[s_count++] = resource;
    s_armed = 1;
    return 1;
}

void pe_enemy_battle_arm_summon(int parent, const char *offspring, unsigned move) {
    if (!s_armed || s.active || parent < 0 || parent >= s_count || s_count >= PE_FOES_MAX) return;
    PeEnemyPack *pack = &s_roster[parent]->pack;
    char store[1100], asset[sizeof pack->source + sizeof "/moves"], why[160];
    PeImpAnimation moves;
    snprintf(asset, sizeof asset, "%s/moves", pack->source);
    if (pe_mod_path(store, sizeof store, "import/store") ||
        pe_imp_catalog_animation(store, asset, &moves, why, sizeof why)) return;
    const int anim = pe_enemy_add_room_move(pack, &moves, move, "summon");
    pe_imp_animation_free(&moves);
    if (anim < 0) return;
    const size_t length = strlen(offspring);
    for (int i = 0; i < s_count; ++i) {
        const char *source = s_roster[i]->pack.source;
        if (!strncmp(source, offspring, length) && (source[length] == '\0' || source[length] == '-')) {
            s_summon.offspring = s_roster[i];
            break;
        }
    }
    if (!s_summon.offspring) s_summon.offspring = pe_load_form(offspring);
    s_summon.parent = parent;
    s_summon.anim = anim;
}

unsigned pe_enemy_battle_defeated_mask(void) {
    unsigned defeated = 0;
    for (int i = 0; i < s.placed_foes; i++)
        if (s.foe[i].dead) defeated |= 1u << i;
    return defeated;
}

void pe_enemy_battle_arm_canister(void) { s_canister_armed = 1; }
void pe_enemy_battle_arm_launcher(void) { s_launcher_armed = 1; }
int pe_enemy_battle_canister_detonated(void) { return s.canister_detonated; }
int pe_enemy_battle_joined(void) { return s.active && s.joined; }

/* A battle started where Aya is, without a room battle (no spot, no room enemies): the steps of
 * the game's battle-entry opcode 85 (Boot_MemCardStepInit, phases 0 and 0x37..0x3B), here instead
 * of in a room script, which the opcode rewinds to run again. The room script before it only
 * plays its sounds and wakes its own enemies, which a battle of imported enemies doesn't want. */
static int s_here_phase = -1, s_here_mode, s_here_direct;
/* The room's own actors when the battle started here (its people): not in the battle, so not drawn
 * in front of the imported room's picture. Aya, the battle's own and the imported enemies are. */
#define PE_HERE_HIDDEN_MAX 64
static const FieldActor *s_here_hidden[PE_HERE_HIDDEN_MAX];
static int s_here_hidden_n, s_here_seen;

int pe_enemy_battle_start_here(int mode) {
    if (s_here_phase >= 0 || s.active) return -1;
    if (s_armed && !pe_texture_load(s_roster[0])) return -1;     /* no room enemies to fall back on */
    s_here_phase = 0, s_here_mode = mode;
    s_here_direct = 1;
    s_here_hidden_n = s_here_seen = 0;
    for (const FieldActor *a = g_FieldActorListHead; a && s_here_hidden_n < PE_HERE_HIDDEN_MAX; a = a->next)
        if (a != g_PlayerEntity) s_here_hidden[s_here_hidden_n++] = a;
    return 0;
}

int pe_enemy_battle_here_step(void) {
    Pe1GameState *base = &g_GameState;
    int status;
    for (;;) switch (s_here_phase) {
    case 0:
        base->flags |= 0x800000;
        if (base->story_day_flags & 3) return 0;             /* the game is still busy: next frame */
        s_here_phase = 0x37;
        break;
    case 0x37:
        if (!(base->flags & 0x400000)) MemCard_InitSlotState();
        s_here_phase = 0x38;
        break;
    case 0x38:
        if ((status = CdRom_StepReadState(1)) < 0) goto failed;
        if (status == 1) return 0;                            /* still reading the battle's data */
        if (!(base->flags & 0x400000)) Menu_SaveBgStartFadeOut();
        s_here_phase = 0x39;
        break;
    case 0x39:
        if ((status = Asset_LoadTimTextures(1)) < 0) goto failed;
        if (status == 1) return 0;
        s_here_phase = 0x3A;
        break;
    case 0x3A:
        g_GameStateFlags |= 2;
        Battle_StartEncounter(s_here_mode);
        s_here_phase = 0x3B;
        return 0;
    case 0x3B:
        if (base->story_day_flags & 3) return 0;
        base->flags &= ~0x800000u;
        s_here_phase = -1;
        return 1;
    default:
        return -1;
    }
failed:
    base->flags &= ~0x800000u;
    s_here_phase = -1;
    s_here_direct = 0;
    return -1;
}
void pe_enemy_battle_disarm(void) { s_armed = s_canister_armed = s_launcher_armed = 0; }

/* ---- actors ---- */

static int pe_actor_live(const PeFoe *f) {
    FieldActor *a;
    if (!f->actor) return 0;
    for (a = g_FieldActorListHead; a; a = a->next)
        if (a == f->actor) return a->type_id == PE_FOE_TYPE && a->field_sfx_id == f->serial;
    return 0;
}

static EnemyCombatant *pe_core(const PeFoe *f) {
    return pe_actor_live(f) ? (EnemyCombatant *)f->actor->state : NULL;
}

static PeFoe *pe_foe_of(const void *actor) {
    for (int i = 0; i < s.foes; ++i)
        if (s.foe[i].actor == actor && pe_actor_live(&s.foe[i])) return &s.foe[i];
    return NULL;
}

static int pe_is_room_enemy(FieldActor *a) {
    if (a == g_PlayerEntity || !a->state || a->type_id == PE_FOE_TYPE) return 0;
    for (int i = 0; i < 7; ++i)
        if (g_BattleEnemySlots[i].active && a->state == (void *)&g_BattleEnemySlots[i].combatant) return 1;
    return 0;
}

/* A new actor at the end of the list, like Scene_LoadMap's but with no model, script or callbacks. */
static FieldActor *pe_new_actor(void) {
    FieldActor *a = g_EntityFreeListHead, *t;
    if (!a) return NULL;
    g_EntityFreeListHead = a->next;
    memset(a, 0, sizeof *a);
    for (t = g_FieldActorListHead; t && t->next; t = t->next) {}
    a->prev = t;
    if (t) t->next = a;
    else g_FieldActorListHead = a;
    g_EntityFreePoolCount++;
    a->type_id = PE_FOE_TYPE;
    a->flags = 0x10000000 | 0x20;   /* 0x20: no hit-sphere pairs (it has no model parts) */
    a->move_factor = 0x50000;
    a->move_speed = 0x1000;
    a->pad_010 = 0xC8;
    a->field_sfx_id = (unsigned short)g_EntitySerialCounter++;
    a->shadow_intensity = 0x80;
    return a;
}

static void pe_set_anim(PeFoe *f, int role, int anim) {
    if (anim < 0) anim = f->resource->pack.role[PE_ANIM_IDLE];
    if (f->role == role && f->anim == anim) return;
    f->role = role;
    f->anim = anim;
    f->frame = 0;
    f->event_frame = -1;
    f->seen |= 1u << role;
}

/* The anim's sound events from the last frame run up to `to` (wrapping when it loops), on the
 * audio service's effect voices (pe_assets): footsteps, swings. Silent without the service. */
static int pe_play_sound(PeFoe *f, unsigned sound) {
    const PeEnemyPack *pack = &f->resource->pack;
    if (!sound || sound >= (unsigned)pack->sounds || !pack->sound[sound].pcm || pack->sound[sound].frames <= 1) return 0;
    static const PeAudioApi *audio;
    if (!audio) {
        const PeAudioApi *a = pe_service_get("audio", 1);
        if (a && a->struct_size >= sizeof *a && a->play_effect) audio = a;
    }
    f->sounds++;
    if (audio) audio->play_effect(pack->sound[sound].pcm, (uint32_t)pack->sound[sound].frames,
                                  (uint32_t)pack->sound[sound].rate, 1.0f);
    return 1;
}

static void pe_play_events(PeFoe *f, int to) {
    const PeEnemyPack *pack = &f->resource->pack;
    const PeEnemyAnim *an = &pack->anim[f->anim];
    if (!an->event || to == f->event_frame) return;
    for (int guard = 0, k = f->event_frame; guard < an->frames && k != to; guard++) {
        k = k + 1 >= an->frames ? 0 : k + 1;
        if (pe_play_sound(f, an->event[k] & PE_ENEMY_EVENT_SOUND) && f->anim == pack->role[PE_ANIM_DIE])
            pe_mod_log(MOD_ID, "battle: %s played its death cue", pack->name);
    }
    f->event_frame = to;
}

static int pe_angle_to(const FieldActor *from, const FieldActor *to) {
    double dx = (to->pos_x - from->pos_x) / 65536.0, dz = (to->pos_z - from->pos_z) / 65536.0;
    if (dx == 0 && dz == 0) return from->rot_y & 0xFFF;
    return (int)lrint(atan2(dx, dz) * 4096.0 / (2 * PE_PI)) & 0xFFF;
}

static double pe_dist(const FieldActor *a, const FieldActor *b) {
    double dx = (b->pos_x - a->pos_x) / 65536.0, dz = (b->pos_z - a->pos_z) / 65536.0;
    return sqrt(dx * dx + dz * dz);
}

static int pe_turn_diff(int from, int to) { return ((to - from + 0x800) & 0xFFF) - 0x800; }

static int pe_reach(const PeEnemyPack *pack, int attack) {
    return pack->attack[attack].range ? pack->attack[attack].range : pack->radius * 4;
}

/* Where Aya aims and where hits and numbers show: its middle, at its body size. */
static void pe_place_targets(PeFoe *f) {
    FieldActor *a = f->actor;
    const int height = f->resource->height, radius = f->resource->pack.radius;
    RenderObjectEntity *o = &a->render_object;
    const int x = a->pos_x >> 16, y = (a->pos_y >> 16) - f->lift, z = a->pos_z >> 16;
    o->target_x = (s16)x;
    o->target_y = (s16)(y - height * 6 / 10);
    o->target_z = (s16)z;
    o->hit_cylinder.value0 = (s16)x;
    o->hit_cylinder.value1 = (s16)y;
    o->hit_cylinder.value2 = (s16)z;
    o->hit_cylinder.radius = (s16)radius;
    o->hit_body.value0 = (s16)x;
    o->hit_body.value1 = (s16)(y - height / 2);
    o->hit_body.value2 = (s16)z;
    o->hit_body.radius = (s16)radius;
}

static void pe_set_combat_stats(EnemyCombatant *core, const PeEnemyPack *pack) {
    core->hpAlive = core->hpAliveCap = core->previousHP = pack->hp;
    core->defense = (u16)(pack->defense >= 0 ? pack->defense : 0);
    core->chargeStep = (u16)pack->charge;
    core->hpMirror = (u16)(pack->exp > 0xFFFF ? 0xFFFF : pack->exp);
}

/* RE play's Easy: the foe from a room slot starts with the share of its life the game gives it. */
static void pe_scale_life(PeFoe *f) {
    const PeRePlayApi *api = pe_service_get(RE_PLAY_SERVICE, RE_PLAY_SERVICE_VERSION);
    EnemyCombatant *core = pe_core(f);
    if (f->room_slot < 0 || !core || !api ||
        api->struct_size < offsetof(PeRePlayApi, battle_foe_life_percent) + sizeof api->battle_foe_life_percent ||
        !api->battle_foe_life_percent) return;
    const int pct = api->battle_foe_life_percent((uint8_t)f->room_slot);
    if (pct == 100 || pct <= 0) return;
    int hp = (int)(((long long)core->hpAlive * pct + 50) / 100);
    if (hp < 1) hp = 1;
    core->hpAlive = core->hpAliveCap = core->previousHP = hp;
    f->last_hp = hp;
}

static int pe_foe_slot_free(const PeFoe *f) {
    return f->dead && (!f->actor || !pe_core(f) || (f->actor->flags & 0x10));
}

static int pe_alloc_foe_slot(void) {
    if (s.foes < PE_FOES_MAX) return s.foes;
    for (int i = 0; i < s.foes; i++)
        if (pe_foe_slot_free(&s.foe[i])) return i;
    return -1;
}

static int pe_spawn(PeBattlePack *resource, int entrance, int wake, int loop, int x, int y, int z) {
    const PeEnemyPack *pack = &resource->pack;
    const int idx = pe_alloc_foe_slot();
    FieldActor *a, *aya = g_PlayerEntity;
    EnemyCombatant *core;
    if (idx < 0 || !(a = pe_new_actor())) return 0;
    PeFoe *f = &s.foe[idx];
    a->pos_x = a->base_x = x;
    a->pos_y = a->base_y = y;
    a->pos_z = a->base_z = z;
    a->rot_y = (short)(aya ? pe_angle_to(a, aya) : 0);
    /* the floor under it, for the game's wall and floor checks when it moves; none found
     * (off the room's floor): it keeps out of those checks */
    Entity_FindFloor((BattleEntity *)a);
    if (!a->collision_face) a->flags |= 0x80;
    Entity_AllocSlot((BattleEntity *)a);
    if (!(core = (EnemyCombatant *)a->state)) {   /* all 7 enemy places taken */
        a->flags |= 0x10;
        return 0;
    }
    pe_set_combat_stats(core, pack);
    core->deathAssetEnabled = 0;
    core->deathAnimFrame = 0;
    core->effect = &core->records[0];
    core->effect->state = 0;
    memset(f, 0, sizeof *f);
    memset(s_flecks[f - s.foe], 0, sizeof s_flecks[0]);
    f->room_slot = -1;
    f->actor = a;
    f->resource = resource;
    f->serial = a->field_sfx_id;
    f->role = -1;
    f->last_hp = pack->hp;
    f->wake_anim = wake;
    f->entrance_loop = loop;
    if (entrance >= 0) {
        pe_set_anim(f, ROLE_ENTRANCE, entrance);
        f->entrance_frames = loop ? 90 : 24;
        pe_mod_log(MOD_ID, "battle: %s starts with %s", pack->name, pack->anim[entrance].name);
    } else {
        pe_set_anim(f, PE_ANIM_IDLE, pack->role[PE_ANIM_IDLE]);
    }
    pe_place_targets(f);
    if (idx == s.foes) s.foes++;
    pe_mod_log(MOD_ID, "battle: %s joins at %d,%d (slot %d, enemy place bit %d, hp %d%s)", pack->name, x >> 16, z >> 16,
               idx, core->slotBit, pack->hp, a->collision_face ? "" : ", no floor found");
    return idx + 1;
}

/* A room enemy out of the battle, as if never there: no EXP, no death steps. One already at 0 HP
 * (beaten before the room's enemies went, as by Cheats > Win this battle during an opening) is
 * left to the game's death steps: the last of those checks for the victory. */
static void pe_send_away(FieldActor *a) {
    EnemyCombatant *core = (EnemyCombatant *)a->state;
    FieldActor *c;
    if ((int)core->hpAlive <= 0) return;
    if (!(a->flags & 0x2000)) g_BattleLiveEnemyCount--;
    core->hpAlive = 0;
    a->flags |= 0x10;   /* freed at the end of the frame, with its scripts and parts */
    for (c = g_FieldActorListHead; c; c = c->next)
        if (c->parent == a) c->flags |= 0x10;
    Battle_SlotFree((BattleEntity *)a);
    s.sent_away++;
}

/* Let go of any pack whose foes have all finished dying and been freed by PE, so a long battle's
 * later enemies find room. */
static void pe_release_dead_packs(void) {
    for (int i = 0; i < s_resource_count; ++i) {
        PeBattlePack *r = &s_resources[i];
        int live = 0;
        if (!pe_tex_held(&r->texture)) continue;
        for (int f = 0; f < s.foes && !live; ++f) live = s.foe[f].resource == r && pe_actor_live(&s.foe[f]);
        if (live) continue;
        pe_texture_release(r);
        pe_mod_log(MOD_ID, "battle: %s texture released", r->pack.name);
    }
}

/* ---- the battle ---- */

static void pe_join(int early) {
    FieldActor *a, *first = NULL, *aya = g_PlayerEntity;
    int x, y, z, i, count = 0;
    s.joined = 1;
    if (!aya) return;
    while (count < s_count && pe_texture_load(s_roster[count])) ++count;
    if (!count) {   /* nobody can come: the room's enemies stay and fight */
        pe_mod_log(MOD_ID, "battle: no foe joined for %s", s_roster[0]->pack.name);
        s.stay = 1;
        pe_toast("No texture memory for the imported enemy: the room's own fight.");
        return;
    }
    s.away_later = s_send_away && early;
    for (a = g_FieldActorListHead; a; a = a->next)
        if (pe_is_room_enemy(a) && !(a->flags & 0x4000) && ((EnemyCombatant *)a->state)->hpAlive > 0) {
            if (!first) first = a;
            s.room_enemies++;
        }
    if (first) { x = first->pos_x; y = first->pos_y; z = first->pos_z; }
    else {   /* no room enemy to stand by: in front of Aya */
        x = aya->pos_x + (int)(sin(aya->rot_y * 2 * PE_PI / 4096.0) * 2000.0 * 65536.0);
        y = aya->pos_y;
        z = aya->pos_z + (int)(cos(aya->rot_y * 2 * PE_PI / 4096.0) * 2000.0 * 65536.0);
    }
    if (s_send_away && !s.away_later)
        for (a = g_FieldActorListHead; a; a = a->next)
            if (pe_is_room_enemy(a)) pe_send_away(a);
    int radius = 0;
    for (i = 0; i < count; ++i)
        if (s_roster[i]->pack.radius > radius) radius = s_roster[i]->pack.radius;
    for (i = 0; i < count; ++i) {
        PeBattlePack *resource = s_roster[i];
        /* more than one: side by side across Aya's view of the spot; beside the room's enemy
         * when it stays */
        const double ang = atan2((x - aya->pos_x) / 65536.0, (z - aya->pos_z) / 65536.0) + PE_PI / 2;
        double side = (i - (count - 1) / 2.0) * (radius * 3.0);
        if ((!s_send_away || s.away_later) && first) side += radius * 3.0;
        int fx = x + (int)(sin(ang) * side * 65536.0), fz = z + (int)(cos(ang) * side * 65536.0);
        if (s_start[i].set)
            fx = aya->pos_x + (int)(s_start[i].dx * 65536.0), fz = aya->pos_z + (int)(s_start[i].dz * 65536.0);
        if (!pe_spawn(resource, s_entrance[i].pose, s_entrance[i].wake, s_entrance[i].loop, fx, y, fz)) break;
        if (s_start[i].has_slot) {
            s.foe[s.foes - 1].room_slot = s_start[i].slot;
            pe_scale_life(&s.foe[s.foes - 1]);
        }
    }
    s.placed_foes = s.foes;
    if (!s.foes) {
        pe_mod_log(MOD_ID, "battle: no foe joined for %s", s_roster[0]->pack.name);
    } else if (s.canister_exposed) {
        pe_toast("The Alligator has the canister. Shoot it.");
    }
}

static void pe_begin(void) {
    memset(&s, 0, sizeof s);
    s.active = 1;
    s.canister_exposed = s_canister_armed;
    if (s_here_direct) {        /* no room enemies to take their places and start the clock: now */
        s_here_direct = 0;
        s.direct = 1;
        g_BattleEnemyEscapeFlag = 1;
    }
    s.launcher = s_launcher_armed ? LAUNCHER_WAITING : LAUNCHER_NONE;
    s_canister_armed = s_launcher_armed = 0;
}

static void pe_end(const char *why) {
    int beaten = 0, i;
    if (!s.active) return;
    for (i = 0; i < s.foes; ++i) {
        PeFoe *f = &s.foe[i];
        if (pe_actor_live(f)) {   /* still standing (Aya ran, or lost): out with the battle */
            f->actor->flags |= 0x10;
            if (f->actor->state) Battle_SlotFree((BattleEntity *)f->actor);
        }
        beaten += f->dead;
    }
    for (i = 0; i < s_resource_count; ++i) pe_texture_release(&s_resources[i]);
    snprintf(s.result, sizeof s.result, "%s %s (beaten %d of %d)",
             s_resource_count == 1 ? s_roster[0]->pack.name : "Room enemies", why, beaten, s.foes);
    pe_mod_log(MOD_ID, "battle over: %s", s.result);
    s.active = 0;
}

static int pe_transform(PeFoe *f, EnemyCombatant *core) {
    PeBattlePack *old = f->resource, *next = old->next;
    if (!next || f->forms >= PE_FORMS_MAX - 1) return 0;
    if (!pe_texture_load(next)) return 0;    /* (the old form's goes with pe_release_dead_packs) */
    ++f->forms;
    f->resource = next;
    f->attack = f->stagger = f->entrance_frames = 0;
    f->wake_anim = -1;
    f->last_hp = next->pack.hp;
    pe_set_combat_stats(core, &next->pack);
    pe_scale_life(f);
    core->coreFlags &= 0x7FFFFFFFu;
    core->atbCharge = 0;
    pe_set_anim(f, PE_ANIM_IDLE, next->pack.role[PE_ANIM_IDLE]);
    pe_place_targets(f);
    pe_mod_log(MOD_ID, "battle: %s transforms into %s (form %d, hp %d)", old->pack.name, next->pack.name,
               f->forms + 1, core->hpAlive);
    return 1;
}

/* Keep the actor's floor anchor for the native wall checks. Rendering and targeting
 * use the same height, including the approach to a strike and the fall on death. */
static void pe_step_lift(PeFoe *f, const FieldActor *aya, int hp) {
    const int cruise = f->resource->pack.altitude;
    int target = cruise;
    int step = 12;
    if (hp <= 0) {
        target = 0;
        step = 30;
    } else if (f->attack && cruise) {
        const int floor_delta = aya ? (f->actor->pos_y >> 16) - (aya->pos_y >> 16) : 0;
        target = floor_delta + 300 - f->resource->height / 2;
        target = target < 0 ? 0 : target > cruise ? cruise : target;
        step = 24;
    }
    const int delta = target - f->lift;
    f->lift += delta < -step ? -step : delta > step ? step : delta;
}

static void pe_summon(PeFoe *parent) {
    PeBattlePack *offspring = s_summon.offspring;
    s_summon.offspring = NULL;
    if (!pe_texture_load(offspring)) return;
    const FieldActor *a = parent->actor;
    const double angle = (a->rot_y + 768) * 2 * PE_PI / 4096.0;
    const double offset = (parent->resource->pack.radius + offspring->pack.radius) * 65536.0;
    if (pe_spawn(offspring, -1, -1, 0, a->pos_x + (int)(sin(angle) * offset), a->pos_y,
                 a->pos_z + (int)(cos(angle) * offset))) {
        pe_mod_log(MOD_ID, "battle: %s summoned %s", parent->resource->pack.name, offspring->pack.name);
    }
}


/* ---- RE-Play's own zombie habits (written for RE-Play, not taken from the original game's code) ----
 * Lunge: once it starts an attack it closes the last of the gap before the blow lands.
 * Hold: a blow that lands keeps hold of Aya a moment (she can't walk off) and bites again, then it lets
 * go and staggers back a step. Bleed: every hit throws a few flecks of blood from its body. */
enum { PE_HOLD_FRAMES = 48, PE_HOLD_BITES = 2, PE_KNOCK_FRAMES = 8 };

static double pe_fleck_rand(void) {             /* 0..1, a private sequence: the game's own isn't touched */
    s_fleck_seed = s_fleck_seed * 1664525u + 1013904223u;
    return (s_fleck_seed >> 8) / 16777216.0;
}

static void pe_bleed(PeFoe *f, int count) {
    PeFleck *fl = s_flecks[f - s.foe];
    const double mid = -f->resource->height * 0.6 + f->lift * 0.0, r = f->resource->pack.radius * 0.4;
    const FieldActor *aya = g_PlayerEntity;
    /* thrown away from Aya, the way the shot went */
    const double away = aya ? atan2((f->actor->pos_x - aya->pos_x) / 65536.0, (f->actor->pos_z - aya->pos_z) / 65536.0) : 0;
    for (int i = 0, made = 0; i < PE_BLOOD_MAX && made < count; i++) {
        if (fl[i].life > 0) continue;
        const double a = away + (pe_fleck_rand() - 0.5) * 2.0, speed = 6.0 + pe_fleck_rand() * 10.0;
        fl[i] = (PeFleck){(pe_fleck_rand() - 0.5) * r, mid - f->lift + (pe_fleck_rand() - 0.5) * r, (pe_fleck_rand() - 0.5) * r,
                          sin(a) * speed, -6.0 - pe_fleck_rand() * 8.0, cos(a) * speed, PE_BLOOD_LIFE};
        made++;
    }
}

static void pe_step_flecks(PeFoe *f) {
    PeFleck *fl = s_flecks[f - s.foe];
    for (int i = 0; i < PE_BLOOD_MAX; i++) {
        if (fl[i].life <= 0) continue;
        fl[i].x += fl[i].vx, fl[i].y += fl[i].vy, fl[i].z += fl[i].vz;
        fl[i].vy += 1.6;                             /* falls (PE's y grows downward) */
        fl[i].vx *= 0.9, fl[i].vz *= 0.9;
        if (fl[i].y > 0) fl[i].y = 0, fl[i].vy = 0, fl[i].vx = fl[i].vz = 0;   /* settles on the floor */
        fl[i].life--;
    }
}

/* The flecks, drawn with the foe: `view` places world points, (x, y, z) is the foe's feet. */
static void pe_draw_flecks(PeFoe *f, const GteMatrix *view, double x, double y, double z) {
    PeFleck *fl = s_flecks[f - s.foe];
    PeF3 *prims = s_fleck_prims[f - s.foe][g_ActiveDrawSlot & 1];
    GteMatrix at;
    for (int r = 0; r < 3; ++r) {
        const double t[3] = {x, y, z};
        double tr = view->t[r];
        for (int c = 0; c < 3; ++c) at.m[r][c] = view->m[r][c], tr += view->m[r][c] * t[c] / 4096.0;
        at.t[r] = (s32)lrint(tr);
    }
    SetRotMatrix(&at);
    SetTransMatrix(&at);
    for (int i = 0, n = 0; i < PE_BLOOD_MAX; i++) {
        if (fl[i].life <= 0) continue;
        const int size = 10, p = (int)fl[i].x, q = (int)fl[i].y, w = (int)fl[i].z;
        const GteShortVector v[3] = {{(s16)(p - size), (s16)q, (s16)w, 0}, {(s16)(p + size), (s16)q, (s16)w, 0},
                                     {(s16)p, (s16)(q - size * 2), (s16)w, 0}};
        int sxy[3], zz = 0, pp, flag, k;
        for (k = 0; k < 3; k++) {
            int d = (int)RotTransPers(&v[k], &sxy[k], &pp, &flag);
            if (d <= 0) break;
            zz += d;
        }
        if (k < 3) continue;
        const int otz = zz / 3 - 2;                  /* just in front of the body it comes from */
        if (otz <= 0 || otz >= 0x1000) continue;
        const int fade = 0x30 + 0x50 * fl[i].life / PE_BLOOD_LIFE;
        PeF3 *prim = &prims[n++];
        RenderNativeTag *entry = &D_800B0E38.ordering[g_ActiveDrawSlot][otz];
        prim->tag.length = 4;
        const uint8_t *rgb = f->habit->rgb;
        prim->color = (u32)(fade * rgb[0] >> 7) | (u32)(fade * rgb[1] >> 7) << 8 | (u32)(fade * rgb[2] >> 7) << 16 |
                      0x20u << 24;                 /* flat, the kind's colour */
        prim->xy0 = (u32)sxy[0], prim->xy1 = (u32)sxy[1], prim->xy2 = (u32)sxy[2];
        prim->tag.address = entry->address;
        entry->address = (uintptr_t)&prim->tag;
    }
}

/* A held bite: the same blow through the game's enemy-hit path. */
static void pe_land_blow(PeFoe *f, int power) {
    FieldActor *aya = g_PlayerEntity;
    EnemyCombatant *core = pe_core(f);
    if (!aya || !aya->state || !core) return;
    Combatant *ayc = (Combatant *)aya->state;
    core->effect = &core->records[0];
    core->effect->state = 1;
    core->effect->effectType = 0;
    core->effect->category = 0;
    core->effect->power = (u16)power;
    core->coreFlags = (core->coreFlags & ~(7u << 21)) | 0x80000000u;
    ayc->stateFlags |= 0x4000;
    f->hits++;
    s.last_blow = f;
    s.last_blow_frames = 3;
}

/* Holding Aya: she stays at arm's length in front of it; it bites, then lets go. 1 while it holds. */
static int pe_step_hold(PeFoe *f, const PeEnemyPack *pack) {
    FieldActor *a = f->actor, *aya = g_PlayerEntity;
    if (!f->hold) return 0;
    if (!aya || !aya->state || !((Combatant *)aya->state)->curHP) { f->hold = 0; return 0; }
    const double ang = a->rot_y * 2 * PE_PI / 4096.0, arm = pack->radius * 1.6;
    aya->pos_x = a->pos_x + (int)(sin(ang) * arm * 65536.0);
    aya->pos_z = a->pos_z + (int)(cos(ang) * arm * 65536.0);
    f->hold--;
    if (f->bites && f->hold == f->bites * PE_HOLD_FRAMES / (PE_HOLD_BITES + 1)) {
        f->bites--;
        const int power = f->attack ? pack->attack[f->attack - 1].power : pack->attack[0].power;
        pe_land_blow(f, power / 2 > 0 ? power / 2 : 1);
    }
    if (!f->hold) {
        f->knock = PE_KNOCK_FRAMES;
        if (pack->role[PE_ANIM_HURT] >= 0) pe_set_anim(f, PE_ANIM_HURT, pack->role[PE_ANIM_HURT]);
        f->stagger = 1;
    }
    return 1;
}

/* A step back from Aya, over a few frames: after a hit, or as it lets go. */
static void pe_step_knock(PeFoe *f, const PeEnemyPack *pack) {
    FieldActor *a = f->actor, *aya = g_PlayerEntity;
    if (!f->knock) return;
    f->knock--;
    if (!aya) return;
    const double ang = pe_angle_to(aya, a) * 2 * PE_PI / 4096.0, step = pack->radius * (f->habit ? f->habit->knock_step : 0.12);
    a->pos_x += (int)(sin(ang) * step * 65536.0);
    a->pos_z += (int)(cos(ang) * step * 65536.0);
}

/* After its blow: a few steps straight back from Aya, facing her. */
static void pe_step_retreat(PeFoe *f, const PeEnemyPack *pack) {
    FieldActor *a = f->actor, *aya = g_PlayerEntity;
    if (!f->retreat) return;
    f->retreat--;
    if (!aya || !f->habit) return;
    const double ang = pe_angle_to(aya, a) * 2 * PE_PI / 4096.0, step = pack->radius * f->habit->retreat_step;
    a->pos_x += (int)(sin(ang) * step * 65536.0);
    a->pos_z += (int)(cos(ang) * step * 65536.0);
}

/* A heavy blow: Aya is pushed straight away from it. */
static void pe_shove(PeFoe *f, const PeEnemyPack *pack, double radii) {
    FieldActor *a = f->actor, *aya = g_PlayerEntity;
    if (!aya) return;
    const double ang = pe_angle_to(a, aya) * 2 * PE_PI / 4096.0, d = pack->radius * radii;
    aya->pos_x += (int)(sin(ang) * d * 65536.0);
    aya->pos_z += (int)(cos(ang) * d * 65536.0);
}

static void pe_foe_think(PeFoe *f) {
    FieldActor *a = f->actor, *aya = g_PlayerEntity;
    EnemyCombatant *core = pe_core(f);
    const PeEnemyPack *pack = &f->resource->pack;
    const PeEnemyAnim *cur = &pack->anim[f->anim];
    int hp, loop, done, want, diff;
    double dist;

    a->flags |= 0x800000;   /* the game's anim step leaves it alone (it has no game anim) */
    a->anim_step = 0;
    if (!core) return;
    hp = core->hpAlive;
    if (hp <= 0 && !f->dead && pe_transform(f, core)) return;
    /* time stopped, as for the game's own enemies: they move only while the battle runs (mode 0);
     * Aya's command menu (mode 1, flag 4), her action and its aftermath, or an enemies-stop (0x100) */
    /* (a dying one plays on: the game's death steps run outside mode 0 and wait for its anim) */
    if ((g_GameStateFlags & 0x100) || (hp > 0 && ((g_GameStateFlags & 4) || g_BattleModeState != 0))) {
        pe_place_targets(f);
        return;
    }
    pe_step_lift(f, aya, hp);
    if (f->entrance_frames && hp > 0) {
        /* Hold the source pose through the battle opening or until a hit. */
        if (hp < f->last_hp || !--f->entrance_frames) {
            f->entrance_frames = 0;
            if (f->wake_anim >= 0) {
                pe_set_anim(f, ROLE_WAKE, f->wake_anim);
                pe_mod_log(MOD_ID, "battle: %s wakes with %s", pack->name, pack->anim[f->wake_anim].name);
            } else {
                pe_set_anim(f, PE_ANIM_IDLE, pack->role[PE_ANIM_IDLE]);
            }
        } else if (f->entrance_loop) {
            f->frame = fmod(f->frame + pack->fps / 30.0, cur->frames);
        }
        f->last_hp = hp;
        pe_place_targets(f);
        return;
    }

    /* the frame: idle and walk loop, the rest hold their last frame */
    loop = f->role == PE_ANIM_IDLE || f->role == PE_ANIM_WALK;
    f->frame += pack->fps / 30.0;
    if (f->frame >= cur->frames) f->frame = loop ? fmod(f->frame, cur->frames) : cur->frames - 1;
    done = f->frame >= cur->frames - 1;
    pe_play_events(f, (int)f->frame);

    if (hp <= 0) {   /* death: its anim plays, then the game fades and frees it */
        if (!f->dead) {
            const int die = pack->role[PE_ANIM_DIE];
            if (die < 0 && pe_play_sound(f, (unsigned)pack->death_sound))
                pe_mod_log(MOD_ID, "battle: %s played its death cue", pack->name);
            const int frames = die >= 0 ? (int)(pack->anim[die].frames * 30.0 / pack->fps) : 1;
            f->dead = 1;
            f->attack = 0;
            core->coreFlags &= 0x7FFFFFFFu;
            pe_set_anim(f, PE_ANIM_DIE, die);
            /* the game's death steps wait while the actor's frame is below deathAnimFrame */
            core->deathAnimFrame = (u8)(frames > 250 ? 250 : frames < 1 ? 1 : frames);
            core->deathPersist = 1;
            f->frame = 0;
            done = 0;
        }
        int elapsed = (int)(f->frame * 30.0 / pack->fps);
        if (f->lift && elapsed >= core->deathAnimFrame) elapsed = core->deathAnimFrame - 1;
        a->anim.fixed = (done && !f->lift ? core->deathAnimFrame : elapsed) << 16;
        pe_place_targets(f);
        return;
    }

    if (f->role == ROLE_WAKE || f->role == ROLE_SUMMON) {
        if (f->role == ROLE_SUMMON && s_summon.offspring && f->frame >= (cur->frames - 1) / 2.0)
            pe_summon(f);
        if (done) pe_set_anim(f, PE_ANIM_IDLE, pack->role[PE_ANIM_IDLE]);
        f->last_hp = hp;
        pe_place_targets(f);
        return;
    }

    if (f->habit) {
        pe_step_flecks(f);
        if (hp < f->last_hp) {
            pe_bleed(f, f->habit->bleed);
            if (!f->hold && !f->attack) f->knock = PE_KNOCK_FRAMES;
        }
        pe_step_knock(f, pack);
        if (!f->attack) pe_step_retreat(f, pack);
        if (pe_step_hold(f, pack)) {
            f->last_hp = hp;
            pe_place_targets(f);
            return;
        }
    }
    /* hurt: a shot stops it for its hurt anim, unless it is mid-attack */
    if (hp < f->last_hp && !f->attack && pack->stagger && pack->role[PE_ANIM_HURT] >= 0) {
        f->role = -1;
        pe_set_anim(f, PE_ANIM_HURT, pack->role[PE_ANIM_HURT]);
        f->stagger = 1;
        done = 0;
    }
    if (hp < f->last_hp && pack->role[PE_ANIM_HURT] < 0) pe_play_sound(f, (unsigned)pack->hurt_sound);
    f->last_hp = hp;
    if (f->stagger) {
        if (!done) { pe_place_targets(f); return; }
        f->stagger = 0;
    }

    dist = aya ? pe_dist(a, aya) : 1e9;
    want = aya ? pe_angle_to(a, aya) : a->rot_y;

    if (f->attack) {
        const PeEnemyAttack *atk = &pack->attack[f->attack - 1];
        if (f->habit && !f->blow_done && aya && f->frame < atk->hit) {   /* the lunge: close in before the blow */
            const double gap = dist - pack->radius * f->habit->close, left = (atk->hit - f->frame) * 30.0 / pack->fps;
            if (gap > 0 && left > 0) {
                const double step = gap / (left < 1 ? 1 : left), ang = want * 2 * PE_PI / 4096.0;
                a->pos_x += (int)(sin(ang) * step * 65536.0);
                a->pos_z += (int)(cos(ang) * step * 65536.0);
                a->rot_y = (short)want;
            }
        }
        if (!f->blow_done && f->frame >= atk->hit) {
            f->blow_done = 1;
            diff = pe_turn_diff(a->rot_y, want);
            const int aim_y = aya ? (aya->pos_y >> 16) - 300 : 0;
            const int body_y = (a->pos_y >> 16) - f->lift - f->resource->height / 2;
            if (aya && aya->state && dist <= pe_reach(pack, f->attack - 1) * 1.15 && abs(diff) < 0x300 &&
                (!pack->altitude || abs(aim_y - body_y) <= 180)) {
                /* the enemy-hit path: the attack record (power, ready), the hit bits on the
                 * enemy and on Aya; Menu_MainUpdate takes the HP with her defense and armor */
                Combatant *ayc = (Combatant *)aya->state;
                core->effect = &core->records[0];
                core->effect->state = 1;
                core->effect->effectType = 0;
                core->effect->category = 0;
                core->effect->power = (u16)atk->power;
                core->coreFlags = (core->coreFlags & ~(7u << 21)) | 0x80000000u;
                ayc->stateFlags |= 0x4000;
                f->hits++;
                s.last_blow = f;
                s.last_blow_frames = 3;
                if (f->habit && f->habit->hold) f->hold = PE_HOLD_FRAMES, f->bites = PE_HOLD_BITES;
                if (f->habit && f->habit->push > 0) pe_shove(f, pack, f->habit->push);
                if (f->habit) f->retreat = f->habit->retreat;
            }
        }
        if (!done) { pe_place_targets(f); return; }
        f->attack = 0;
        core->coreFlags &= 0x7FFFFFFFu;   /* a blow the game did not take is over */
    }

    if (f->retreat) {                                      /* backing off: faces her, no attack or walk */
        diff = pe_turn_diff(a->rot_y, want);
        a->rot_y = (short)((a->rot_y + (diff > PE_TURN_STEP ? PE_TURN_STEP : diff < -PE_TURN_STEP ? -PE_TURN_STEP : diff)) & 0xFFF);
        pe_set_anim(f, PE_ANIM_WALK, pack->role[PE_ANIM_WALK] >= 0 ? pack->role[PE_ANIM_WALK] : pack->role[PE_ANIM_IDLE]);
        pe_place_targets(f);
        return;
    }
    /* turn toward Aya */
    diff = pe_turn_diff(a->rot_y, want);
    a->rot_y = (short)((a->rot_y + (diff > PE_TURN_STEP ? PE_TURN_STEP : diff < -PE_TURN_STEP ? -PE_TURN_STEP : diff)) & 0xFFF);

    if (s_summon.offspring && s_summon.parent < s.placed_foes && f == &s.foe[s_summon.parent] &&
        core->curHP >= PE_CHARGE_FULL) {
        core->curHP = 0;
        pe_set_anim(f, ROLE_SUMMON, s_summon.anim);
        pe_place_targets(f);
        return;
    }

    /* attack when its time bar is full and Aya is in reach of one of its attacks */
    if (pack->attacks && core->curHP >= PE_CHARGE_FULL && abs(diff) < 0x200) {
        for (int k = 0; k < pack->attacks; ++k) {
            const int c = (f->attacks_started + k) % pack->attacks;
            if (dist <= pe_reach(pack, c) * (f->habit ? f->habit->lunge : 1.0)) {
                f->attack = c + 1;
                f->blow_done = 0;
                f->attacks_started++;
                core->curHP = 0;   /* its turn spent */
                f->role = -1;
                pe_set_anim(f, ROLE_ATTACK, pack->attack[c].anim);
                pe_place_targets(f);
                return;
            }
        }
    }

    {   /* walk to Aya, stopping a little inside its shortest reach */
        int reach = 0;
        for (int k = 0; k < pack->attacks; ++k)
            if (!reach || pe_reach(pack, k) < reach) reach = pe_reach(pack, k);
        if (!reach) reach = pack->radius * 3;
        const int moving = f->role == PE_ANIM_WALK;   /* starts a little further out than it stops */
        /* (at least a unit to go: steps shrink as it closes in, and would never quite end) */
        if (aya && dist > reach * (moving ? 0.8 : 0.9) && dist - reach * 0.8 >= 1.0 && pack->speed > 0 &&
            abs(diff) < 0x400) {
            const double left = dist - reach * 0.8;
            const double own = (unsigned)f->room_slot < 32 ? s_slot_speed[f->room_slot] : 0;
            const double speed = own > 0 ? own : pack->speed;
            const double step = speed < left ? speed : left;
            const double ang = a->rot_y * 2 * PE_PI / 4096.0;
            a->base_x = a->pos_x;
            a->base_y = a->pos_y;
            a->base_z = a->pos_z;
            a->pos_x += (int)(sin(ang) * step * 65536.0);
            a->pos_z += (int)(cos(ang) * step * 65536.0);
            pe_set_anim(f, PE_ANIM_WALK, pack->role[PE_ANIM_WALK]);
        } else {
            pe_set_anim(f, PE_ANIM_IDLE, pack->role[PE_ANIM_IDLE]);
        }
    }
    pe_place_targets(f);
}

/* EM2B.C: damage opens the launcher sequence, and the Tyrant stays alive
 * until the finisher. Here the pickup and shot use a temporary battle action. */
static void pe_step_launcher(void) {
    if (s.launcher < LAUNCHER_WAITING || s.launcher >= LAUNCHER_FIRED || !s.foes || !g_PlayerEntity) return;
    EnemyCombatant *enemy = pe_core(&s.foe[0]);
    Combatant *aya = (Combatant *)g_PlayerEntity->state;
    if (!enemy || enemy->hpAlive <= 0 || !aya || !aya->curHP) return;
    if (s.launcher == LAUNCHER_WAITING && enemy->hpAlive <= enemy->maxHp / 2) {
        s.launcher = LAUNCHER_DROPPED;
        pe_toast("Rocket launcher dropped. Square to pick it up.");
        pe_mod_log(MOD_ID, "battle: Tyrant rocket launcher dropped");
        return;
    }
    if (s.launcher == LAUNCHER_WAITING || g_BattleModeState != 0 || !g_BattleEnemyEscapeFlag ||
        (g_GameStateFlags & 0x100) || !(g_FieldPadPressed & PE_BATTLE_SQUARE)) return;
    g_FieldPadPressed &= ~PE_BATTLE_SQUARE;
    if (s.launcher == LAUNCHER_DROPPED) {
        s.launcher = LAUNCHER_HELD;
        pe_toast("Rocket launcher ready. At full ATB, press Square to fire.");
        pe_mod_log(MOD_ID, "battle: Aya picked up the Tyrant rocket launcher");
    } else if (aya->atb >= PE_CHARGE_FULL) {
        s.launcher = LAUNCHER_FIRED;
        aya->atb = 0;
        enemy->hpAlive = 0;
        pe_toast("Rocket hit the Tyrant.");
        pe_mod_log(MOD_ID, "battle: Aya fired the Tyrant rocket launcher");
    } else {
        pe_toast("Wait for full ATB, then press Square to fire.");
    }
}

static int pe_on_battle(void *ctx, void *user) {
    (void)ctx; (void)user;
    if (s_here_phase == 0x3B) pe_enemy_battle_here_step();   /* the entry's last step, in the battle */
    if (!s.active && s_armed) {
        pe_begin();
        s_armed = 0;
    }
    if (!s.active) return 0;
    if (!s.joined && s.direct) {
        /* a battle started in place has no room enemies to wait for: the imported ones take over
         * from the room's on the battle's first frame (waiting the opening out, they vanished from
         * the picture for a third of a second, then came back) */
        pe_join(0);
        return 0;
    }
    if (!s.joined) {
        /* Join once the opening is over: the room's battle script starts the clock
         * (Script_SignalExit) when its enemies are in place. Sent away before that, they never
         * would, and no time bar would fill. */
        ++s.frames;
        if (g_BattleEnemyEscapeFlag) s.open_frames++;
        if (s.open_frames >= PE_OPEN_FRAMES) pe_join(0);
        else if (s.frames >= PE_OPEN_LIMIT) {
            pe_mod_log(MOD_ID, "battle: the opening is still on; %s joins%s", s_roster[0]->pack.name,
                       s_send_away ? ", the room's enemies go when the clock runs" : "");
            g_BattleEnemyEscapeFlag = 1;
            pe_join(1);
        }
        return 0;
    }
    if (s.away_later && g_PlayerEntity && g_PlayerEntity->state && ((Combatant *)g_PlayerEntity->state)->atb > 0) {
        pe_mod_log(MOD_ID, "battle: the clock runs; the room's enemies go");
        s.away_later = 0;
    }
    if (s_send_away && !s.away_later && !s.stay) {   /* a room enemy that turns up later goes too */
        for (FieldActor *a = g_FieldActorListHead; a; a = a->next)
            if (pe_is_room_enemy(a) && !(a->flags & 0x10)) pe_send_away(a);
    }
    pe_step_launcher();
    for (int i = 0; i < s.foes; ++i)
        if (pe_actor_live(&s.foe[i])) pe_foe_think(&s.foe[i]);
    if (s.last_blow_frames && !--s.last_blow_frames) s.last_blow = NULL;
    return 0;
}

/* A pack was built (the importer's enemies target, maybe on its worker): list them again on the
 * main thread, between fights. */
static SDL_AtomicInt s_rescan;
void pe_enemy_packs_changed(void) { SDL_SetAtomicInt(&s_rescan, 1); }

static int pe_on_frame(void *ctx, void *user) {
    (void)ctx; (void)user;
    if (s_here_phase == 0x3B && !pe_in_battle()) {
        /* the battle is over and its entry's last step still waits: the field again, so that step
         * (clearing the entry's flag 0x800000, which keeps Aya from moving) can't wait any longer */
        pe_mod_log(MOD_ID, "battle: its entry hadn't finished (story flags %X); finished now",
                   (unsigned)g_GameState.story_day_flags);
        g_GameState.flags &= ~0x800000u;
        s_here_phase = -1;
    }
    if (!s.active && !s_armed && SDL_GetAtomicInt(&s_rescan)) {
        SDL_SetAtomicInt(&s_rescan, 0);
        pe_free_resources();
        pe_scan();
    }
    if (s.active && pe_in_battle()) pe_release_dead_packs();
    if (s.active && !pe_in_battle()) {
        int beaten = 0;
        for (int i = 0; i < s.foes; ++i) beaten += s.foe[i].dead;
        pe_end(s.foes && beaten == s.foes ? "beaten" : "left behind");
    }
    return 0;
}

/* ---- drawing ---- */

static void pe_draw(PeFoe *f, const u32 *view_words) {
    FieldActor *a = f->actor;
    PeBattlePack *resource = f->resource;
    const PeEnemyPack *pack = &resource->pack;
    EnemyCombatant *core = (EnemyCombatant *)a->state;
    const GteMatrix *view = (const GteMatrix *)view_words;
    PeFt3 *prims = s_prims[f - s.foe][g_ActiveDrawSlot & 1];
    GteMatrix eye;
    int i, r, c, n = 0, yaw, shade = 0x80;
    double cy, sy;

    pe_enemy_pose(pack, f->anim, (int)f->frame, s_posed);
    yaw = (a->rot_y + pack->yaw) & 0xFFF;
    cy = cos(yaw * 2 * PE_PI / 4096.0);
    sy = sin(yaw * 2 * PE_PI / 4096.0);
    {
        const double m[3][3] = {{cy, 0, sy}, {0, 1, 0}, {-sy, 0, cy}};
        const double t[3] = {a->pos_x / 65536.0, a->pos_y / 65536.0 - f->lift, a->pos_z / 65536.0};
        for (r = 0; r < 3; ++r) {   /* eye = view * world, in doubles (no GTE clamping) */
            double tr = view->t[r];
            for (c = 0; c < 3; ++c) {
                double e = 0;
                for (int k = 0; k < 3; ++k) e += view->m[r][k] * m[k][c];
                eye.m[r][c] = (s16)lrint(e);
                tr += view->m[r][c] * t[c] / 4096.0;
            }
            eye.t[r] = (s32)lrint(tr);
        }
    }
    SetRotMatrix(&eye);
    SetTransMatrix(&eye);
    SetGeomScreen((long)view_words[8]);
    if (!core) shade = 0;   /* freed: the game's fade is over */
    else if (core->deathAnimPhase >= 2) shade = 0x80 - core->deathFadeStep * 16;
    if (shade <= 0 || (!pe_tex_held(&resource->texture) && (resource->refused || !pe_texture_load(resource)))) { f->tris = 0; return; }

    {   /* screen points for the game's panels: feet, and the middle for damage numbers */
        GteShortVector feet = {0, 0, 0, 0}, mid = {0, (s16)(-resource->height * 6 / 10), 0, 0};
        int sxy = 0, p, flag;
        RotTransPers(&feet, &sxy, &p, &flag);
        a->render_object.projected_x = (s16)(sxy & 0xFFFF);
        a->render_object.projected_y = (s16)((unsigned)sxy >> 16);
        RotTransPers(&mid, &sxy, &p, &flag);
        a->render_object.projected_target_x = (s16)(sxy & 0xFFFF);
        a->render_object.projected_target_y = (s16)((unsigned)sxy >> 16);
    }

    for (i = 0; i < pack->triangles; ++i) {
        const PeEnemyTriangle *t = &pack->triangle[i];
        int sxy[3], z[3], p, flag, k, otz, base, umin, light;
        double e1[3], e2[3], nx, ny, nz, len;
        for (k = 0; k < 3; ++k) {
            const int16_t *v = s_posed[t->v[k]];
            GteShortVector sv = {v[0], v[1], v[2], 0};
            z[k] = (int)RotTransPers(&sv, &sxy[k], &p, &flag);
            if (z[k] <= 0) break;
        }
        if (k < 3) continue;
        otz = (z[0] + z[1] + z[2]) / 3;
        if (otz <= 0 || otz >= 0x1000) continue;
        for (k = 0; k < 3; ++k) {   /* light from above, turned with the yaw: a plain world light */
            e1[k] = s_posed[t->v[1]][k] - s_posed[t->v[0]][k];
            e2[k] = s_posed[t->v[2]][k] - s_posed[t->v[0]][k];
        }
        nx = e1[1] * e2[2] - e1[2] * e2[1];
        ny = e1[2] * e2[0] - e1[0] * e2[2];
        nz = e1[0] * e2[1] - e1[1] * e2[0];
        len = sqrt(nx * nx + ny * ny + nz * nz);
        light = len > 0 ? (int)(0.62 * shade + 0.38 * shade * fabs(-ny * 0.8 + (nx * sy + nz * cy) * 0.6) / len) : shade;
        if (light > 0xFF) light = 0xFF;
        umin = t->u[0] < t->u[1] ? t->u[0] : t->u[1];
        if (t->u[2] < umin) umin = t->u[2];
        base = umin / 128 * 128;
        {
            PeFt3 *q = &prims[n++];
            const u32 tpage = pe_tex_tpage_col(resource->texture.at.tpage, base / 128);   /* 128 texels: one page column */
            const u32 clut = pe_tex_clut_row(resource->texture.at.clut_base, t->palette);
            RenderNativeTag *entry = &D_800B0E38.ordering[g_ActiveDrawSlot][otz];
            q->tag.length = 7;
            q->color = (u32)light | (u32)light << 8 | (u32)light << 16 | 0x24u << 24;
            q->xy0 = (u32)sxy[0]; q->xy1 = (u32)sxy[1]; q->xy2 = (u32)sxy[2];
            q->uv0 = (u32)(t->u[0] - base) | (u32)t->t[0] << 8 | clut << 16;
            q->uv1 = (u32)(t->u[1] - base) | (u32)t->t[1] << 8 | tpage << 16;
            q->uv2 = (u32)(t->u[2] - base) | (u32)t->t[2] << 8;
            q->tag.address = entry->address;
            entry->address = (uintptr_t)&q->tag;
        }
    }
    f->tris = n;
    f->drawn_frames++;
    if (f->habit) pe_draw_flecks(f, view, a->pos_x / 65536.0, a->pos_y / 65536.0, a->pos_z / 65536.0);
}

static int pe_on_render(void *ctx, void *user) {
    PeHookActorDraw *d = (PeHookActorDraw *)ctx;
    FieldActor *a = (FieldActor *)d->actor;
    PeFoe *f;
    (void)user;
    if (a && s_here_hidden_n && a != g_PlayerEntity) {
        if (pe_in_battle()) s_here_seen = 1;
        else if (s_here_seen) s_here_hidden_n = 0;         /* the battle is over: the room's own again */
        if (s_here_hidden_n && pe_in_battle()) for (int i = 0; i < s_here_hidden_n; ++i) if (s_here_hidden[i] == a) return 1;
    }
    if (!a || a->type_id != PE_FOE_TYPE) return 0;
    if (s.active && (f = pe_foe_of(a))) pe_draw(f, (const u32 *)d->view);
    return 1;   /* an imported enemy's actor never goes through the game's model draw */
}

/* The HP Aya loses to an imported enemy's blow, for the status line (before cheats change it). */
static int pe_on_hp_loss(void *ctx, void *user) {
    PeHookHpLoss *h = (PeHookHpLoss *)ctx;
    (void)user;
    if (s.active && s.last_blow && h->loss && h->source == 1) {
        s.last_blow->damage_done += *h->loss;
        s.last_blow = NULL;
    }
    return 0;
}

static int room_zombie(const PeRePlayApi *api, const PeFoe *foe) {
    if (foe->room_slot < 0) return 0;
    const int kind = api->battle_foe_kind((uint8_t)foe->room_slot);
    return kind >= 0x10 && kind <= 0x1f;
}

/* Built-in area damage of an imported weapon (PE_RE_WEAPON_*), applied on the hit Aya aimed. The extra
 * targets ride on that one native hit (PeHookEnemyDamage.spread): no extra ammo, no extra hit hooks.
 * Distances are in the imported game's units. RE2 values; other games can add their own rows. */
typedef struct {
    int role;
    const char *name;
    double range;          /* the aimed foe: at most this far from Aya (0: any distance) */
    double reach;          /* extra foes: at most this far from Aya (cone) or from the aimed foe (blast) */
    int cone;              /* 1: extras inside a half-cone from Aya (cos^2 of its half-angle below); 0: a blast around the aimed foe */
    double cone_cos2;
    int zombies_only;      /* only zombie kinds take part (aimed and extra) */
    int kill;              /* 1: the aimed and extra foes take their remaining HP */
    int share_pct;         /* otherwise extras take this share of the aimed hit's damage */
} AreaRule;
static const AreaRule k_area_rules[] = {
    /* RE2: a close shell can kill up to three zombies (retail reference, "Shotgun"). */
    {PE_RE_WEAPON_CLOSE_SHOTGUN, "close shotgun spread", 1800.0, 1800.0, 1, 0.5, 1, 1, 0},
    /* RE2 explosive rounds: full damage to the aimed foe, half to up to two neighbours. The radius and
     * share are provisional (the simulation's assumption), pending a retail measurement. */
    {PE_RE_WEAPON_GRENADE_SPLASH, "grenade splash", 0.0, 1500.0, 0, 0.0, 0, 0, 50},
    /* RE2's Sparkshot: a short electric beam; the aimed foe within reach and up to two more in a
     * narrow 20-degree half-cone take the full hit (provisional, pending bio2-ds's own range). */
    {PE_RE_WEAPON_SPARK_BEAM, "sparkshot beam", 2600.0, 2600.0, 1, 0.883, 0, 0, 100},
};

/* One shell is one shot: PE's shotguns already hit several foes per command, natively, within a few
 * frames. The command's first hit is the aimed one and alone decides the area; its other native
 * hits keep their own damage. A new command needs the gauge to refill, far more than this window. */
enum { SHOT_FRAMES = 10 };
static const void *s_shot_action;
static int s_shot_frame = -1000;

static void area_hit(PeHookEnemyDamage *hit) {
    if (!hit->ordinary || !g_PlayerEntity || hit->source != g_PlayerEntity->state) return;
    const Combatant *aya = hit->source;
    const ItemDataRecord *gun = pe_equipped(0);
    /* a shot from the gun in hand: Aya's action id is the fired weapon's kind (2 shotgun, 5 launcher) */
    if (!gun || !aya->action || aya->action->actionCode.actionId != gun->kind) return;
    const PeRePlayApi *api = pe_service_get(RE_PLAY_SERVICE, RE_PLAY_SERVICE_VERSION);
    if (!api || api->struct_size < offsetof(PeRePlayApi, battle_foe_kind) + sizeof api->battle_foe_kind ||
        !api->weapon_role || !api->battle_foe_kind || !api->units_per_pe_unit) return;
    const int role = api->weapon_role(gun);
    const AreaRule *rule = NULL;
    for (unsigned i = 0; i < sizeof k_area_rules / sizeof *k_area_rules; i++)
        if (k_area_rules[i].role == role) rule = &k_area_rules[i];
    if (!rule) return;
    const int since = g_BattleFrameCounter - s_shot_frame;
    if (aya->action == s_shot_action && since >= 0 && since < SHOT_FRAMES) return;
    s_shot_action = aya->action;
    s_shot_frame = g_BattleFrameCounter;
    const PeFoe *primary = pe_foe_of(hit->target);
    const EnemyCombatant *core = primary ? pe_core(primary) : NULL;
    if (!core || core->hpAlive <= 0 || (rule->zombies_only && !room_zombie(api, primary))) return;
    const double scale = api->units_per_pe_unit() / 65536.0;
    if (scale <= 0) return;
    const double dx = ((double)primary->actor->pos_x - g_PlayerEntity->pos_x) * scale;
    const double dz = ((double)primary->actor->pos_z - g_PlayerEntity->pos_z) * scale;
    const double distance2 = dx * dx + dz * dz;
    /* the Sparkshot's arc to the aimed foe, also when the beam can't reach it */
    const int bolts = rule->role == PE_RE_WEAPON_SPARK_BEAM &&
                      api->struct_size >= offsetof(PeRePlayApi, battle_bolt) + sizeof api->battle_bolt && api->battle_bolt;
    if (bolts)
        api->battle_bolt(g_PlayerEntity->pos_x / 65536.0, g_PlayerEntity->pos_z / 65536.0,
                         primary->actor->pos_x / 65536.0, primary->actor->pos_z / 65536.0, 18);
    if (rule->range > 0 && distance2 > rule->range * rule->range) {
        pe_mod_log(MOD_ID, "battle: %s: foe %d at %.0f, out of range", rule->name, (int)(primary - s.foe), sqrt(distance2));
        return;
    }
    if (rule->kill) *hit->damage = core->hpAlive;
    const int share = rule->kill ? 0 : (*hit->damage * rule->share_pct + 99) / 100;
    const double reach2 = rule->reach * rule->reach;
    double nearest[2] = {reach2, reach2};
    for (int i = 0; i < s.foes; i++) {
        const PeFoe *foe = &s.foe[i];
        const EnemyCombatant *enemy = pe_core(foe);
        if (foe == primary || !enemy || enemy->hpAlive <= 0 || (rule->zombies_only && !room_zombie(api, foe))) continue;
        const double x = ((double)foe->actor->pos_x - g_PlayerEntity->pos_x) * scale;
        const double z = ((double)foe->actor->pos_z - g_PlayerEntity->pos_z) * scale;
        double d2;
        if (rule->cone) {
            /* from Aya, inside a 45-degree half-cone around the aimed foe */
            const double dot = dx * x + dz * z;
            d2 = x * x + z * z;
            if (distance2 <= 0 || dot <= 0 || dot * dot < rule->cone_cos2 * distance2 * d2) continue;
        } else {
            d2 = (x - dx) * (x - dx) + (z - dz) * (z - dz);   /* from the aimed foe */
        }
        if (d2 > nearest[1]) continue;
        const int at = d2 < nearest[0] ? 0 : 1;
        if (!at) {
            hit->spread[1] = hit->spread[0];
            nearest[1] = nearest[0];
        }
        hit->spread[at].target = foe->actor;
        hit->spread[at].damage = rule->kill ? enemy->hpAlive : (share > 0 ? share : 1);
        nearest[at] = d2;
    }
    int extra[2] = {-1, -1};
    for (int i = 0; i < s.foes; i++)
        for (int k = 0; k < 2; k++)
            if (hit->spread[k].target && hit->spread[k].target == s.foe[i].actor) extra[k] = i;
    for (int k = 0; bolts && k < 2; k++)      /* the beam's arcs to the extra foes */
        if (extra[k] >= 0)
            api->battle_bolt(g_PlayerEntity->pos_x / 65536.0, g_PlayerEntity->pos_z / 65536.0,
                             s.foe[extra[k]].actor->pos_x / 65536.0, s.foe[extra[k]].actor->pos_z / 65536.0, 18);
    pe_mod_log(MOD_ID, "battle: %s hit %d foes (foe %d at %.0f, hp %d, damage %d; extra foes %d, %d for %d, %d)",
               rule->name, 1 + (hit->spread[0].target != NULL) + (hit->spread[1].target != NULL),
               (int)(primary - s.foe), sqrt(distance2), core->hpAlive, *hit->damage, extra[0], extra[1],
               hit->spread[0].damage, hit->spread[1].damage);
}

static int pe_on_enemy_damage(void *ctx, void *user) {
    PeHookEnemyDamage *hit = ctx;
    (void)user;
    if (!s.active || !s.foes || *hit->damage <= 0) return 0;
    area_hit(hit);
    if (hit->target != s.foe[0].actor) return 0;
    const EnemyCombatant *enemy = pe_core(&s.foe[0]);
    if (!enemy || enemy->hpAlive <= 0) return 0;
    if (s.launcher >= LAUNCHER_WAITING && s.launcher < LAUNCHER_FIRED && *hit->damage >= enemy->hpAlive)
        *hit->damage = enemy->hpAlive - 1;
    if (!s.canister_exposed || !g_PlayerEntity || hit->source != g_PlayerEntity->state || !hit->ordinary) return 0;
    const Combatant *aya = hit->source;
    const ItemDataRecord *weapon = pe_equipped(0);
    if (!weapon || weapon->kind < 1 || weapon->kind >= 8 || !aya->action ||
        aya->action->actionCode.actionId == 8) return 0;
    if (*hit->damage < enemy->hpAlive) *hit->damage = enemy->hpAlive;
    s.canister_exposed = 0;
    s.canister_detonated = 1;
    pe_toast("The gas canister exploded.");
    pe_mod_log(MOD_ID, "battle: Aya shot the Alligator's gas canister");
    return 0;
}

void pe_enemy_status_text(char *out, unsigned size) {
    const PeFoe *f = &s.foe[0];
    char seen[64] = "";
    EnemyCombatant *core;
    int i, dist = -1;
    if (!s.active) { snprintf(out, size, "%s", s.result[0] ? s.result : s_armed ? "ready for the next fight" : "none"); return; }
    if (!s.foes) { snprintf(out, size, "%s joining", s_roster[0]->pack.name); return; }
    const PeBattlePack *resource = f->resource;
    for (i = 0; i <= ROLE_SUMMON; ++i)
        if (f->seen & (1u << i)) snprintf(seen + strlen(seen), sizeof seen - strlen(seen), "%s%s", seen[0] ? "+" : "", k_role_names[i]);
    core = pe_core(f);
    if (core && g_PlayerEntity) dist = (int)pe_dist(f->actor, g_PlayerEntity);
    snprintf(out, size, "%s hp=%d/%d anim=%s lift=%d frames=%d tris=%d seen=%s hits=%d damage=%d dist=%d charge=%d foes=%d room=%d sent=%d sounds=%d texture=%s rot=%d to_aya=%d",
             resource->pack.name, core ? core->hpAlive : 0, resource->pack.hp, f->role >= 0 ? k_role_names[f->role] : "-",
             f->lift, f->drawn_frames, f->tris, seen, f->hits, f->damage_done, dist, core ? (int)core->curHP : 0, s.foes,
             s.room_enemies, s.sent_away, f->sounds, pe_tex_held(&resource->texture) ? "loaded" : "none", f->actor ? f->actor->rot_y & 0xFFF : -1,
             f->actor && g_PlayerEntity ? pe_angle_to(f->actor, g_PlayerEntity) : -1);
}

void pe_enemy_battle_init(void) {
    pe_scan();
    pe_hook_add(PE_HOOK_BATTLE_UPDATE, pe_on_battle, NULL, PE_PRIORITY_EARLY, MOD_ID);
    pe_hook_add(PE_HOOK_FRAME, pe_on_frame, NULL, PE_PRIORITY_NORMAL, MOD_ID);
    pe_hook_add(PE_HOOK_ACTOR_RENDER, pe_on_render, NULL, PE_PRIORITY_NORMAL, MOD_ID);
    pe_hook_add(PE_HOOK_HP_LOSS, pe_on_hp_loss, NULL, PE_PRIORITY_EARLY, MOD_ID);
    pe_hook_add(PE_HOOK_ENEMY_DAMAGE, pe_on_enemy_damage, NULL, PE_PRIORITY_LATE + 50, MOD_ID);
}

/* An imported room's enemy joins the running battle (docs/RE_PLAY_BATTLES.md, D6, D19): its pack
 * (shared with any of the same kind already in it), its texture, and an actor at x, z (16.16)
 * walking in from where it stood, its attack clock empty. The foe's index, or -1. */
int pe_enemy_battle_join(const char *pack, int room_slot, int x, int z) {
    char dir[1200];
    FieldActor *aya = g_PlayerEntity;
    if (!s.active || !s.joined || !aya || pe_alloc_foe_slot() < 0) return -1;
    const int written = snprintf(dir, sizeof dir, "%s/%s", s_dir, pack);
    if (written < 0 || (size_t)written >= sizeof dir) return -1;
    PeBattlePack *resource = pe_load(dir);
    if (!resource) return -1;
    if (!pe_texture_load(resource)) return -1;
    const int spawned = pe_spawn(resource, -1, -1, 0, x, aya->pos_y, z);
    if (!spawned) return -1;
    const int idx = spawned - 1;
    PeFoe *f = &s.foe[idx];
    f->room_slot = room_slot;
    {
        const PeRePlayApi *api = pe_service_get(RE_PLAY_SERVICE, RE_PLAY_SERVICE_VERSION);
        const int kind = api && api->battle_foe_kind ? api->battle_foe_kind((uint8_t)room_slot) : -1;
        f->habit = kind >= 0x10 && kind <= 0x1F ? &k_zombie : kind == 0x20 ? &k_dog
                 : kind == 0x22 || kind == 0x24 ? &k_licker : kind == 0x21 ? &k_crow : kind == 0x25 ? &k_spider
                 : kind == 0x2E || kind == 0x39 ? &k_ivy : kind == 0x3A ? &k_moth : kind == 0x27 ? &k_embryo
                 : kind == 0x28 || kind == 0x2B || (kind >= 0x30 && kind <= 0x36) ? &k_heavy
                 : kind == 0x2A ? &k_mr_x : kind == 0x23 ? &k_alligator : NULL;
        if (f->habit) pe_mod_log(MOD_ID, "battle: room slot %d fights with %s habits", room_slot, f->habit->name);
    }
    pe_scale_life(f);
    pe_mod_log(MOD_ID, "battle: room slot %d (%s) joins in slot %d at %d,%d", room_slot, resource->pack.name, idx,
               x >> 16, z >> 16);
    return idx;
}

int pe_enemy_battle_foe_slots(PeEnemyBattleFoe *out, int max) {
    int n = 0;
    for (int i = 0; i < s.foes && n < max; i++) {
        const PeFoe *f = &s.foe[i];
        if (f->room_slot < 0 || !f->actor) continue;
        const EnemyCombatant *core = pe_core(f);
        out[n].room_slot = f->room_slot;
        out[n].x = core ? f->actor->pos_x / 65536.0 : 0;
        out[n].z = core ? f->actor->pos_z / 65536.0 : 0;
        out[n].alive = pe_foe_slot_free(f) ? 0 : f->dead ? -2 : core ? core->hpAlive > 0 : -1;
        n++;
    }
    return n;
}

/* D10: the battle's targets in the director's order (on screen first, nearest first; `order` holds room
 * slots), the rest after them as PE sorted them. A list PE has just built starts on the first; one already
 * shown keeps the target the player has chosen. */
void pe_enemy_battle_order_targets(const uint8_t *order, int n) {
    static BattleEntity *s_written[BATTLE_TARGET_CAPACITY];
    static int s_written_n;
    const int count = g_BattleTargetCount;
    if (!s.active || count < 2 || count > BATTLE_TARGET_CAPACITY) return;
    int fresh = count != s_written_n;
    for (int i = 0; i < count && !fresh; i++) fresh = g_BattleTargetList[i].actor != s_written[i];
    BattleEntity *const chosen = g_BattleTargetList[g_BattleTargetIndex].actor;
    int rank[BATTLE_TARGET_CAPACITY];
    for (int i = 0; i < count; i++) {
        rank[i] = n + i;
        for (int f = 0; f < s.foes; f++) {
            if ((BattleEntity *)s.foe[f].actor != g_BattleTargetList[i].actor || s.foe[f].room_slot < 0) continue;
            for (int k = 0; k < n; k++)
                if (order[k] == s.foe[f].room_slot) { rank[i] = k; break; }
            break;
        }
    }
    for (int i = 1; i < count; i++)                    /* stable: ties keep PE's nearest-first */
        for (int j = i; j > 0 && rank[j] < rank[j - 1]; j--) {
            const BattleTarget t = g_BattleTargetList[j];
            const int r = rank[j];
            g_BattleTargetList[j] = g_BattleTargetList[j - 1], rank[j] = rank[j - 1];
            g_BattleTargetList[j - 1] = t, rank[j - 1] = r;
        }
    if (fresh) {
        char line[96];
        int at = 0;
        g_BattleTargetIndex = 0;
        for (int i = 0; i < count && at < (int)sizeof line - 8; i++)
            at += snprintf(line + at, sizeof line - at, " %d", rank[i] < n ? order[rank[i]] : -1);
        static char s_last[96];
        if (strcmp(line, s_last)) pe_mod_log(MOD_ID, "battle: targets in order (room slots):%s", line);
        snprintf(s_last, sizeof s_last, "%s", line);
    }
    else
        for (int i = 0; i < count; i++)
            if (g_BattleTargetList[i].actor == chosen) { g_BattleTargetIndex = (s8)i; break; }
    for (int i = 0; i < count; i++) s_written[i] = g_BattleTargetList[i].actor;
    s_written_n = count;
}

/* The chosen target's position (16.16), for its marker: 0, or -1 with no target shown. */
int pe_enemy_battle_chosen_target(int *x, int *z) {
    if (!s.active || g_BattleModeState == 0 || g_BattleTargetCount <= 0 ||
        g_BattleTargetIndex < 0 || g_BattleTargetIndex >= g_BattleTargetCount) return -1;
    const BattleEntity *a = g_BattleTargetList[g_BattleTargetIndex].actor;
    if (!a) return -1;
    *x = ((const FieldActor *)a)->pos_x, *z = ((const FieldActor *)a)->pos_z;
    return 0;
}
