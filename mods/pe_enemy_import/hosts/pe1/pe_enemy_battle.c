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
 * pages the game never reads or writes, so nothing of the room's has to be saved or put back.
 * A mod can fight an imported enemy its own way instead ("enemy_control", pe_enemy_control.h): its
 * controller's think runs in place of pe_foe_think's choices, and acts through the service's actions. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <SDL3/SDL.h>

#include "pe_enemy_battle.h"
#include "../../pe_enemy_battle_api.h"
#include "../../pe_enemy_control.h"
#include "../../pe_enemy_build.h"
#include "../../pe_enemy_pack.h"
#include "pe_imp_enemy.h"
#include "pe_imp_json.h"
#include "pe_game.h"
#include "pe_mod_host.h"
#include "pe_model_hd.h"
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
#define PE_FOES_MAX 7
_Static_assert(PE_FOES_MAX <= sizeof g_BattleEnemySlots / sizeof *g_BattleEnemySlots, "Imported foes must fit native enemy slots");
_Static_assert(PE_FOES_MAX <= BATTLE_TARGET_CAPACITY, "All imported foes must fit the native target list");
_Static_assert(PE_FOES_MAX == PE_ENEMY_BATTLE_FOES, "enemy_battle tells mods how many foes fit");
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

typedef struct {
    RenderNativeTag tag;
    u32 color, xy0, uv0, xy1, uv1, xy2, uv2;
} PeFt3;

enum { ROLE_ATTACK = PE_ANIM_ROLES, ROLE_CONTROL };   /* ROLE_CONTROL: a clip a controller plays */

typedef struct PeBattlePack {
    PeEnemyPack pack;
    struct PeBattlePack *next;
    char path[1200];
    PeTexHold texture;
    PeModelHd hd;                    /* its HD pictures, when a mod has some */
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
    int forms, lift;
    int drawn_frames, tris, hits, damage_done, attacks_started;
    int event_frame, sounds;         /* last frame whose events ran; sounds played */
    unsigned seen;                   /* bit per role: idle walk hurt die, attack = 1 << 4 */
    /* a mod's control (pe_enemy_control.h) */
    int ctl;                         /* its controller's index + 1, 0: PE's own rules */
    int ctl_loop;                    /* the controller's clip loops */
    int lift_owned;                  /* the controller set its lift: PE's altitude rule leaves it */
    int think_hp;                    /* its HP at the last think */
    unsigned ctl_frames;             /* thinks so far */
    int strike_loss, strike_floor;   /* the blow on its way: exact HP (-1: the game's), and the floor */
    double hold_dist;                /* > 0 while it holds Aya this far in front of it */
    int death_anim;                  /* set_death's clip + 1, 0: its pack's die clip */
    int death_hold;                  /* set_death_pose: its death holds its pose this many frames, 0: a clip */
    int death_held;                  /* and the frames held so far */
    int after_aya;                   /* think_after_aya: its think goes on once Aya is down */
    int left;                        /* it left the battle unbeaten (leave) */
    int defeat_asked;                /* defeat, during its think: beaten once the think returns */
    /* a mod's battle (pe_enemy_battle_api.h) */
    int slot;                        /* the mod's slot for it, -1: none */
    int roster;                      /* its place in the roster, -1: it joined later */
} PeFoe;

static struct { char folder[64], name[32]; } s_list[PE_ENEMY_PACKS_MAX];
static int s_listed;
static char s_dir[1024];

static PeBattlePack s_resources[PE_FOES_MAX * PE_FORMS_MAX];
static int s_resource_count;
static PeBattlePack *s_roster[PE_FOES_MAX];
static int s_armed;
static int s_send_away, s_count = 1;

/* A mod's roster (enemy_battle): where each starts, its slot, and its slot's pace */
typedef struct { int placed; double dx, dz; int slot; } PeStart;
static PeStart s_start[PE_FOES_MAX];
static double s_slot_speed[PE_ENEMY_BATTLE_SLOTS];
/* A battle started where Aya stands (start_here): its step, the opcode's mode, and the room's own
 * actors, which aren't in it and aren't drawn while it lasts */
#define PE_HERE_HIDDEN_MAX 64
static int s_here_phase = -1, s_here_mode, s_here_direct, s_here_lock;
static const FieldActor *s_here_hidden[PE_HERE_HIDDEN_MAX];
static int s_here_hidden_n;
static int s_mod_roster;             /* the next battle's roster is a mod's (begin_roster), not the page's */

static void pe_clear_starts(void) {
    for (int i = 0; i < PE_FOES_MAX; i++) s_start[i] = (PeStart){0, 0, 0, -1};
}

static struct {
    int active, frames, open_frames, joined, sent_away, room_enemies;
    int away_later;                  /* joined during the opening: send the room's enemies away
                                      * once the clock runs */
    int stay;                        /* no imported enemy could join: the room's enemies stay */
    int here;                        /* started by start_here: its move lock goes back at the end */
    unsigned defeated;               /* bit per roster enemy beaten */
    PeFoe foe[PE_FOES_MAX];
    int foes;
    PeFoe *last_blow;                /* the foe whose blow the game is taking now */
    int last_blow_frames;
    char result[96];
} s;

static int16_t s_posed[PE_ENEMY_MAX_VERTICES][3];
static PeFt3 s_prims[PE_FOES_MAX][2][PE_ENEMY_MAX_TRIANGLES];

static const char *const k_role_names[] = {"idle", "walk", "hurt", "die", "attack", "control"};
static void pe_claim(PeFoe *f);     /* a mod's control: below */
static void pe_unclaim(PeFoe *f);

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
    s_send_away = s_count = s_armed = 1;
    s_mod_roster = 0;
    pe_clear_starts();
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
    s_mod_roster = 0;
    pe_clear_starts();
    char dir[1200];
    if (pe_enemy_battle_pack_path(choice, dir, sizeof dir)) return;
    PeBattlePack *resource = pe_load(dir);
    if (!resource) return;
    pe_load_forms(resource);
    for (int i = 0; i < s_count; ++i) s_roster[i] = resource;
    s_armed = 1;
}

void pe_enemy_battle_disarm(void) { s_armed = 0; }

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

static int pe_foe_slot_free(const PeFoe *f) {
    return (f->dead || f->left) && (!f->actor || !pe_core(f) || (f->actor->flags & 0x10));
}

static int pe_alloc_foe_slot(void) {
    if (s.foes < PE_FOES_MAX) return s.foes;
    for (int i = 0; i < s.foes; i++)
        if (pe_foe_slot_free(&s.foe[i])) return i;
    return -1;
}

static int pe_spawn(PeBattlePack *resource, int slot, int roster, int x, int y, int z) {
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
    f->actor = a;
    f->resource = resource;
    f->serial = a->field_sfx_id;
    f->role = -1;
    f->slot = slot;
    f->roster = roster;
    f->last_hp = pack->hp;
    pe_set_anim(f, PE_ANIM_IDLE, pack->role[PE_ANIM_IDLE]);
    pe_place_targets(f);
    if (idx == s.foes) s.foes++;
    pe_mod_log(MOD_ID, "battle: %s joins at %d,%d (slot %d, enemy place bit %d, hp %d%s)", pack->name, x >> 16, z >> 16,
               idx, core->slotBit, pack->hp, a->collision_face ? "" : ", no floor found");
    pe_claim(f);
    return idx + 1;
}

/* A room enemy out of the battle, as if never there: no EXP, no death steps. One already at 0 HP
 * (beaten before the room's enemies went, as by Cheats > Win this battle during an opening) is
 * left to the game's death steps: the last of those checks for the victory. */
static int pe_take_out(FieldActor *a) {
    EnemyCombatant *core = (EnemyCombatant *)a->state;
    FieldActor *c;
    if ((int)core->hpAlive <= 0) return 0;
    if (!(a->flags & 0x2000)) g_BattleLiveEnemyCount--;
    core->hpAlive = 0;
    a->flags |= 0x10;   /* freed at the end of the frame, with its scripts and parts */
    for (c = g_FieldActorListHead; c; c = c->next)
        if (c->parent == a) c->flags |= 0x10;
    Battle_SlotFree((BattleEntity *)a);
    return 1;
}

static void pe_send_away(FieldActor *a) {
    if (pe_take_out(a)) s.sent_away++;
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
        if (s_start[i].placed)   /* where the mod said: from Aya */
            fx = aya->pos_x + (int)lround(s_start[i].dx * 65536.0), fz = aya->pos_z + (int)lround(s_start[i].dz * 65536.0);
        if (!pe_spawn(resource, s_start[i].slot, i, fx, y, fz)) break;
    }
    if (!s.foes) {
        pe_mod_log(MOD_ID, "battle: no foe joined for %s", s_roster[0]->pack.name);
    }
}

static void pe_begin(void) {
    memset(&s, 0, sizeof s);
    s.active = 1;
    if (s_here_direct) {   /* no room script to start the clock when its enemies are in place: now */
        s_here_direct = 0;
        s.here = 1;
        g_BattleEnemyEscapeFlag = 1;
    }
}

static void pe_end(const char *why) {
    int beaten = 0, i;
    if (!s.active) return;
    for (i = 0; i < s.foes; ++i) {
        PeFoe *f = &s.foe[i];
        pe_unclaim(f);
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
    /* a room battle's script locks Aya's field moves around it and unlocks them after; one started
     * here has no script to */
    if (s.here) g_FieldMoveLock = (g_FieldMoveLock & ~1) | s_here_lock;
    s.active = 0;
}

/* ---- a mod's control (pe_enemy_control.h) ---- */

static const PeEnemyController *s_controllers[PE_ENEMY_CONTROLLERS_MAX];
static int s_controller_count;
static PeFoe *s_thinking;            /* the foe whose controller's think runs now: the only one acted on */

static void pe_claim(PeFoe *f) {
    const PeEnemyPack *pack = &f->resource->pack;
    const EnemyCombatant *core = pe_core(f);
    f->ctl = 0;
    for (int i = 0; i < s_controller_count; i++) {
        const PeEnemyController *c = s_controllers[i];
        if (c->claim(c->user, (int)(f - s.foe), pack) != 1) continue;
        f->ctl = i + 1;
        f->think_hp = core ? core->hpAlive : pack->hp;
        pe_mod_log(MOD_ID, "battle: %s fights by %s", pack->name, c->name ? c->name : "a mod's rules");
        return;
    }
}

static void pe_unclaim(PeFoe *f) {
    const int ctl = f->ctl;
    f->ctl = 0;
    f->hold_dist = 0;
    f->after_aya = 0;
    if (ctl && s_controllers[ctl - 1]->release) s_controllers[ctl - 1]->release(s_controllers[ctl - 1]->user, (int)(f - s.foe));
}

static PeFoe *pe_acting(int foe) {
    return s_thinking && foe >= 0 && foe < s.foes && s_thinking == &s.foe[foe] ? s_thinking : NULL;
}

/* The game's enemy-hit path: the attack record (power, ready), the hit bits on the enemy and on Aya;
 * Menu_MainUpdate takes the HP with her defense and armor (entity/combat.c). */
static void pe_land(PeFoe *f, EnemyCombatant *core, Combatant *ayc, int power, int loss, int floor) {
    core->effect = &core->records[0];
    core->effect->state = 1;
    core->effect->effectType = 0;
    core->effect->category = 0;
    core->effect->power = (u16)power;
    core->coreFlags = (core->coreFlags & ~(7u << 21)) | 0x80000000u;
    ayc->stateFlags |= 0x4000;
    f->hits++;
    f->strike_loss = loss;
    f->strike_floor = floor;
    s.last_blow = f;
    s.last_blow_frames = 3;
}

/* Aya held `hold_dist` in front of it: let go once she is down, unless it thinks on after that */
static void pe_keep_held(PeFoe *f) {
    FieldActor *a = f->actor, *aya = g_PlayerEntity;
    if (!aya || !aya->state || (!((Combatant *)aya->state)->curHP && !f->after_aya)) { f->hold_dist = 0; return; }
    const double ang = a->rot_y * 2 * PE_PI / 4096.0;
    aya->pos_x = a->pos_x + (int)(sin(ang) * f->hold_dist * 65536.0);
    aya->pos_z = a->pos_z + (int)(cos(ang) * f->hold_dist * 65536.0);
}

enum { PE_CONTROL_DEFEATED = PE_CONTROL_OWN + 1 };   /* (pe_control_think: it called defeat) */

/* The controller's think for this frame: PE_CONTROL_DONE, PE_CONTROL_OWN (PE's rules go on), or
 * PE_CONTROL_DEFEATED (its HP is now 0) */
static int pe_control_think(PeFoe *f, EnemyCombatant *core, int hp) {
    const PeEnemyController *c = s_controllers[f->ctl - 1];
    FieldActor *a = f->actor, *aya = g_PlayerEntity;
    const Combatant *ayc = aya ? (const Combatant *)aya->state : NULL;
    const PeEnemyPack *pack = &f->resource->pack;
    const int loop = f->role == ROLE_CONTROL ? f->ctl_loop : f->role == PE_ANIM_IDLE || f->role == PE_ANIM_WALK;
    PeEnemyFoeView v;
    memset(&v, 0, sizeof v);
    v.struct_size = sizeof v;
    v.pack = pack;
    v.form = f->forms;
    v.x = a->pos_x / 65536.0, v.z = a->pos_z / 65536.0;
    v.lift = f->lift;
    v.facing = a->rot_y & 0xFFF;
    v.anim = f->anim;
    v.frame = f->frame;
    v.clip_done = f->anim >= 0 && !loop && f->frame >= pack->anim[f->anim].frames - 1;
    v.hp = hp, v.hp_max = core->hpAliveCap;
    v.hurt = f->think_hp > hp ? f->think_hp - hp : 0;
    v.ready = core->curHP >= PE_CHARGE_FULL;
    v.frames = f->ctl_frames++;
    if (aya) {
        v.aya_x = aya->pos_x / 65536.0, v.aya_z = aya->pos_z / 65536.0;
        v.aya_dist = pe_dist(a, aya);
        v.aya_bearing = pe_turn_diff(a->rot_y, pe_angle_to(a, aya));
    }
    if (ayc) v.aya_hp = ayc->curHP, v.aya_hp_max = ayc->maxHP;
    v.holding = f->hold_dist > 0;
    v.slot = f->slot;
    f->think_hp = f->last_hp = hp;
    s_thinking = f;
    const int r = c->think(c->user, (int)(f - s.foe), &v);
    s_thinking = NULL;
    if (f->left) {                   /* gone: nothing more of it runs */
        pe_unclaim(f);
        return PE_CONTROL_DONE;
    }
    if (f->defeat_asked) {
        f->defeat_asked = 0;
        core->hpAlive = core->previousHP = 0;   /* (previousHP too: no number shown for it) */
        return PE_CONTROL_DEFEATED;
    }
    if (f->hold_dist > 0) pe_keep_held(f);
    if (r != PE_CONTROL_DONE) return PE_CONTROL_OWN;
    f->attack = f->stagger = 0;      /* PE's own attack or flinch, if one was under way, is over */
    return PE_CONTROL_DONE;
}

static int ctl_add(const PeEnemyController *c) {
    if (!c || !c->claim || !c->think || s_controller_count == PE_ENEMY_CONTROLLERS_MAX) return -1;
    s_controllers[s_controller_count++] = c;
    return 0;
}

static int ctl_play(int foe, int anim, int loop) {
    PeFoe *f = pe_acting(foe);
    if (!f || anim < 0 || anim >= f->resource->pack.anims) return -1;
    f->role = -1;                    /* from frame 0, even when it is the clip playing */
    pe_set_anim(f, ROLE_CONTROL, anim);
    f->ctl_loop = loop != 0;
    return 0;
}

static int ctl_set_frame(int foe, double frame) {
    PeFoe *f = pe_acting(foe);
    if (!f || f->anim < 0 || !(frame >= 0)) return -1;
    const int last = f->resource->pack.anim[f->anim].frames - 1;
    f->frame = frame > last ? last : frame;
    f->event_frame = (int)f->frame;  /* the frames skipped play no sounds */
    return 0;
}

static int ctl_move(int foe, double dx, double dz) {
    PeFoe *f = pe_acting(foe);
    if (!f || !isfinite(dx) || !isfinite(dz) || fabs(dx) > 30000 || fabs(dz) > 30000) return -1;
    FieldActor *a = f->actor;
    a->base_x = a->pos_x, a->base_y = a->pos_y, a->base_z = a->pos_z;   /* the game checks the move from here */
    a->pos_x += (int)(dx * 65536.0);
    a->pos_z += (int)(dz * 65536.0);
    return 0;
}

static int ctl_face(int foe, int facing) {
    PeFoe *f = pe_acting(foe);
    if (!f) return -1;
    f->actor->rot_y = (short)(facing & 0xFFF);
    return 0;
}

static int ctl_set_lift(int foe, int lift) {
    PeFoe *f = pe_acting(foe);
    if (!f) return -1;
    f->lift = lift < 0 ? 0 : lift > 30000 ? 30000 : lift;
    f->lift_owned = 1;
    return 0;
}

static int ctl_bone_point(int foe, int bone, const double local[3], double out[3]) {
    PeFoe *f = pe_acting(foe);
    double m[3];
    if (!f || !out || pe_enemy_bone_point(&f->resource->pack, f->anim, (int)f->frame, bone, local, m)) return -1;
    const FieldActor *a = f->actor;   /* model to field as pe_draw turns and places it */
    const double yaw = ((a->rot_y + f->resource->pack.yaw) & 0xFFF) * 2 * PE_PI / 4096.0;
    const double cy = cos(yaw), sy = sin(yaw);
    out[0] = a->pos_x / 65536.0 + cy * m[0] + sy * m[2];
    out[1] = a->pos_y / 65536.0 - f->lift + m[1];
    out[2] = a->pos_z / 65536.0 - sy * m[0] + cy * m[2];
    return 0;
}

static int ctl_strike(int foe, int power, int loss, int floor) {
    PeFoe *f = pe_acting(foe);
    if (!f) return -1;
    FieldActor *aya = g_PlayerEntity;
    EnemyCombatant *core = pe_core(f);
    Combatant *ayc = aya ? (Combatant *)aya->state : NULL;
    if (!ayc || !core || !ayc->curHP || (core->coreFlags & 0x80000000u)) return 0;
    if (power < 0) power = 0;
    if (power > 0xFFFF) power = 0xFFFF;
    /* An exact loss is set by the HP hook, which runs only when the game's own damage comes out above 0
     * (power less her stat20 / 5 and her armor, halved while her time bar runs): raise the power enough */
    if (loss > 0 && ayc->attributes) {
        const int minimum = (u16)ayc->stat20 / 5 + ayc->attributes->parameterWord.fields.first + 4;
        if (power < minimum) power = minimum;
    }
    pe_land(f, core, ayc, power, loss < 0 ? -1 : loss, floor > 0 ? floor : 0);
    return 1;
}

static int ctl_spend_turn(int foe) {
    PeFoe *f = pe_acting(foe);
    EnemyCombatant *core = f ? pe_core(f) : NULL;
    if (!core) return -1;
    core->curHP = 0;
    return 0;
}

static int ctl_hold(int foe, double distance) {
    PeFoe *f = pe_acting(foe);
    if (!f || !(distance >= 0) || distance > 30000) return -1;
    for (int i = 0; distance > 0 && i < s.foes; i++)
        if (&s.foe[i] != f && s.foe[i].hold_dist > 0) return -1;
    f->hold_dist = distance;
    if (distance > 0) pe_keep_held(f);
    return 0;
}

static int ctl_sound(int foe, int sound) {
    PeFoe *f = pe_acting(foe);
    return f && sound > 0 && pe_play_sound(f, (unsigned)sound) ? 0 : -1;
}

static int ctl_leave(int foe) {
    PeFoe *f = pe_acting(foe);
    if (!f || !pe_core(f) || !pe_take_out(f->actor)) return -1;
    f->left = 1;
    f->attack = 0;
    pe_mod_log(MOD_ID, "battle: %s leaves the battle", f->resource->pack.name);
    return 0;
}

static int ctl_defeat(int foe) {
    PeFoe *f = pe_acting(foe);
    if (!f || f->left || !pe_core(f)) return -1;
    f->defeat_asked = 1;
    return 0;
}

static int ctl_set_death(int foe, int anim) {
    PeFoe *f = foe >= 0 && foe < s.foes ? &s.foe[foe] : NULL;
    if (!f || f->dead || f->left || !pe_actor_live(f) || anim < -1 || anim >= f->resource->pack.anims) return -1;
    f->death_anim = anim + 1;
    f->death_hold = 0;
    return 0;
}

static int ctl_set_death_pose(int foe, int frames) {
    PeFoe *f = foe >= 0 && foe < s.foes ? &s.foe[foe] : NULL;
    if (!f || f->dead || f->left || !pe_actor_live(f) || f->anim < 0 || frames < 1 || frames > 250) return -1;
    f->death_hold = frames;
    return 0;
}

static int ctl_think_after_aya(int foe, int on) {
    PeFoe *f = pe_acting(foe);
    if (!f) return -1;
    f->after_aya = on != 0;
    return 0;
}

static const PeEnemyControlApi k_control = {
    sizeof(PeEnemyControlApi), ctl_add, ctl_play, ctl_set_frame, ctl_move, ctl_face, ctl_set_lift,
    ctl_bone_point, ctl_strike, ctl_spend_turn, ctl_hold, ctl_sound, ctl_leave, ctl_defeat, ctl_set_death,
    ctl_think_after_aya, ctl_set_death_pose,
};

static int pe_transform(PeFoe *f, EnemyCombatant *core) {
    PeBattlePack *old = f->resource, *next = old->next;
    if (!next || f->forms >= PE_FORMS_MAX - 1) return 0;
    if (!pe_texture_load(next)) return 0;    /* (the old form's goes with pe_release_dead_packs) */
    pe_unclaim(f);
    ++f->forms;
    f->resource = next;
    f->death_anim = f->death_hold = 0;       /* a clip, or a pose, of the old form's pack */
    f->attack = f->stagger = 0;
    f->last_hp = next->pack.hp;
    pe_set_combat_stats(core, &next->pack);
    core->coreFlags &= 0x7FFFFFFFu;
    core->atbCharge = 0;
    pe_set_anim(f, PE_ANIM_IDLE, next->pack.role[PE_ANIM_IDLE]);
    pe_place_targets(f);
    pe_mod_log(MOD_ID, "battle: %s transforms into %s (form %d, hp %d)", old->pack.name, next->pack.name,
               f->forms + 1, core->hpAlive);
    pe_claim(f);                             /* the new form is asked again */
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

static void pe_foe_think(PeFoe *f) {
    FieldActor *a = f->actor, *aya = g_PlayerEntity;
    EnemyCombatant *core = pe_core(f);
    const PeEnemyPack *pack = &f->resource->pack;
    const PeEnemyAnim *cur = &pack->anim[f->anim];
    int hp, loop, done, want, diff, r;
    double dist;

    a->flags |= 0x800000;   /* the game's anim step leaves it alone (it has no game anim) */
    a->anim_step = 0;
    if (!core) return;
    hp = core->hpAlive;
    if (hp <= 0 && !f->dead && pe_transform(f, core)) return;
    /* time stopped, as for the game's own enemies: they move only while the battle runs (mode 0);
     * Aya's command menu (mode 1, flag 4), her action and its aftermath, or an enemies-stop (0x100) */
    /* (a dying one plays on: the game's death steps run outside mode 0 and wait for its anim) */
    /* (one whose controller asked to think on once Aya is down runs whatever the battle's time does) */
    const int finishing = f->ctl && f->after_aya && hp > 0 && aya && aya->state && !((Combatant *)aya->state)->curHP;
    if (!finishing &&
        ((g_GameStateFlags & 0x100) || (hp > 0 && ((g_GameStateFlags & 4) || g_BattleModeState != 0)))) {
        pe_place_targets(f);
        return;
    }
    if (!f->lift_owned) pe_step_lift(f, aya, hp);

    /* the frame: idle and walk loop, the rest hold their last frame */
    loop = f->role == ROLE_CONTROL ? f->ctl_loop : f->role == PE_ANIM_IDLE || f->role == PE_ANIM_WALK;
    if (!(f->dead && f->death_hold)) {
        f->frame += pack->fps / 30.0;
        if (f->frame >= cur->frames) f->frame = loop ? fmod(f->frame, cur->frames) : cur->frames - 1;
        pe_play_events(f, (int)f->frame);
    }
    done = f->frame >= cur->frames - 1;

    if (hp <= 0) {   /* death: its anim plays, then the game fades and frees it */
dying:
        if (!f->dead) {
            /* set_death_pose: the clip it plays, held at the frame it was beaten on */
            const int die = f->death_hold ? f->anim : f->death_anim ? f->death_anim - 1 : pack->role[PE_ANIM_DIE];
            if (die < 0 && pe_play_sound(f, (unsigned)pack->death_sound))
                pe_mod_log(MOD_ID, "battle: %s played its death cue", pack->name);
            const int frames = f->death_hold ? f->death_hold : die >= 0 ? (int)(pack->anim[die].frames * 30.0 / pack->fps) : 1;
            const double beaten_frame = f->frame;   /* this battle frame's, for set_death_pose */
            f->dead = 1;
            f->attack = 0;
            if (f->roster >= 0) s.defeated |= 1u << f->roster;
            pe_unclaim(f);
            core->coreFlags &= 0x7FFFFFFFu;
            pe_set_anim(f, PE_ANIM_DIE, die);
            /* the game's death steps wait while the actor's frame is below deathAnimFrame */
            core->deathAnimFrame = (u8)(frames > 250 ? 250 : frames < 1 ? 1 : frames);
            core->deathPersist = 1;
            f->frame = f->death_hold ? beaten_frame : 0;
            f->death_held = 0;
            done = 0;
        }
        if (f->death_hold) {   /* the pose holds while the game's death steps count its frames */
            if (f->death_held < f->death_hold) ++f->death_held;
            a->anim.fixed = f->death_held << 16;
            pe_place_targets(f);
            return;
        }
        int elapsed = (int)(f->frame * 30.0 / pack->fps);
        if (f->lift && elapsed >= core->deathAnimFrame) elapsed = core->deathAnimFrame - 1;
        a->anim.fixed = (done && !f->lift ? core->deathAnimFrame : elapsed) << 16;
        pe_place_targets(f);
        return;
    }

    /* a mod's controller decides, while it has something to do */
    if (f->ctl && (r = pe_control_think(f, core, hp)) != PE_CONTROL_OWN) {
        if (r == PE_CONTROL_DEFEATED) {   /* beaten by its controller: its next form, or its death now */
            if (pe_transform(f, core)) return;
            hp = 0;
            goto dying;
        }
        pe_place_targets(f);
        return;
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
        if (!f->blow_done && f->frame >= atk->hit) {
            f->blow_done = 1;
            diff = pe_turn_diff(a->rot_y, want);
            const int aim_y = aya ? (aya->pos_y >> 16) - 300 : 0;
            const int body_y = (a->pos_y >> 16) - f->lift - f->resource->height / 2;
            if (aya && aya->state && dist <= pe_reach(pack, f->attack - 1) * 1.15 && abs(diff) < 0x300 &&
                (!pack->altitude || abs(aim_y - body_y) <= 180)) {
                /* the enemy-hit path: the attack record (power, ready), the hit bits on the
                 * enemy and on Aya; Menu_MainUpdate takes the HP with her defense and armor */
                pe_land(f, core, (Combatant *)aya->state, atk->power, -1, 0);
            }
        }
        if (!done) { pe_place_targets(f); return; }
        f->attack = 0;
        core->coreFlags &= 0x7FFFFFFFu;   /* a blow the game did not take is over */
    }

    /* turn toward Aya */
    diff = pe_turn_diff(a->rot_y, want);
    a->rot_y = (short)((a->rot_y + (diff > PE_TURN_STEP ? PE_TURN_STEP : diff < -PE_TURN_STEP ? -PE_TURN_STEP : diff)) & 0xFFF);

    /* attack when its time bar is full and Aya is in reach of one of its attacks */
    if (pack->attacks && core->curHP >= PE_CHARGE_FULL && abs(diff) < 0x200) {
        for (int k = 0; k < pack->attacks; ++k) {
            const int c = (f->attacks_started + k) % pack->attacks;
            if (dist <= pe_reach(pack, c)) {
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
        const double own = (unsigned)f->slot < PE_ENEMY_BATTLE_SLOTS ? s_slot_speed[f->slot] : 0;
        const double speed = own > 0 ? own : pack->speed;   /* its slot's pace (set_pace), else its pack's */
        if (aya && dist > reach * (moving ? 0.8 : 0.9) && dist - reach * 0.8 >= 1.0 && speed > 0 &&
            abs(diff) < 0x400) {
            const double left = dist - reach * 0.8;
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

static int pe_on_battle(void *ctx, void *user) {
    (void)ctx; (void)user;
    if (!s.active && s_armed) {
        pe_begin();
        s_armed = s_mod_roster = 0;
    }
    if (!s.active) return 0;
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
    if (!s.active && !s_armed && SDL_GetAtomicInt(&s_rescan)) {
        SDL_SetAtomicInt(&s_rescan, 0);
        pe_free_resources();
        pe_scan();
    }
    if (s.active && pe_in_battle()) pe_release_dead_packs();
    if (s.active && !pe_in_battle()) {
        int beaten = 0;
        for (int i = 0; i < s.foes; ++i) beaten += s.foe[i].dead || s.foe[i].left;   /* (one that left counts as done) */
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
    pe_model_hd(&resource->hd, &resource->texture, resource->pack.source, 0, resource->pack.tex_w, resource->pack.tex_h,
                NULL, resource->pack.palettes);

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
}

static int pe_on_render(void *ctx, void *user) {
    PeHookActorDraw *d = (PeHookActorDraw *)ctx;
    FieldActor *a = (FieldActor *)d->actor;
    PeFoe *f;
    (void)user;
    if (a && s_here_hidden_n && a != g_PlayerEntity && s.active && s.here && pe_in_battle())
        for (int i = 0; i < s_here_hidden_n; ++i)
            if (s_here_hidden[i] == a) return 1;   /* the room's own, not in a battle started here */
    if (!a || a->type_id != PE_FOE_TYPE) return 0;
    if (s.active && (f = pe_foe_of(a))) pe_draw(f, (const u32 *)d->view);
    return 1;   /* an imported enemy's actor never goes through the game's model draw */
}

/* The HP Aya loses to an imported enemy's blow, for the status line (before cheats change it). */
static int pe_on_hp_loss(void *ctx, void *user) {
    PeHookHpLoss *h = (PeHookHpLoss *)ctx;
    (void)user;
    if (s.active && s.last_blow && h->loss && h->source == 1) {
        const PeFoe *f = s.last_blow;
        if (f->strike_loss >= 0) *h->loss = f->strike_loss;   /* a controller's exact blow */
        /* a blow she lives through leaves her at least its floor */
        const int left = h->current_hp - *h->loss;
        if (f->strike_floor && h->current_hp > f->strike_floor && left > 0 && left < f->strike_floor)
            *h->loss = h->current_hp - f->strike_floor;
        s.last_blow->damage_done += *h->loss;
        s.last_blow = NULL;
    }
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
    for (i = 0; i <= ROLE_CONTROL; ++i)
        if (f->seen & (1u << i)) snprintf(seen + strlen(seen), sizeof seen - strlen(seen), "%s%s", seen[0] ? "+" : "", k_role_names[i]);
    core = pe_core(f);
    if (core && g_PlayerEntity) dist = (int)pe_dist(f->actor, g_PlayerEntity);
    snprintf(out, size, "%s hp=%d/%d anim=%s lift=%d frames=%d tris=%d seen=%s hits=%d damage=%d dist=%d charge=%d foes=%d room=%d sent=%d sounds=%d texture=%s rot=%d to_aya=%d",
             resource->pack.name, core ? core->hpAlive : 0, resource->pack.hp, f->role >= 0 ? k_role_names[f->role] : "-",
             f->lift, f->drawn_frames, f->tris, seen, f->hits, f->damage_done, dist, core ? (int)core->curHP : 0, s.foes,
             s.room_enemies, s.sent_away, f->sounds, pe_tex_held(&resource->texture) ? "loaded" : "none", f->actor ? f->actor->rot_y & 0xFFF : -1,
             f->actor && g_PlayerEntity ? pe_angle_to(f->actor, g_PlayerEntity) : -1);
}

/* ---- a mod's battle (pe_enemy_battle_api.h) ---- */

/* A pack folder under the enemy packs: a plain name, no way out of the folder */
static PeBattlePack *pe_named_pack(const char *pack) {
    char dir[1200];
    if (!pack || !*pack || strchr(pack, '/') || strchr(pack, '\\') || !strcmp(pack, "..") || !strcmp(pack, ".")) return NULL;
    const int written = snprintf(dir, sizeof dir, "%s/%s", s_dir, pack);
    return written > 0 && (size_t)written < sizeof dir ? pe_load(dir) : NULL;
}

static int bt_begin_roster(int send_away) {
    if (s.active || s_here_phase >= 0) return -1;
    s_armed = 0;
    s_count = 0;
    s_send_away = send_away != 0;
    s_mod_roster = 1;
    pe_clear_starts();
    pe_free_resources();
    return 0;
}

static int bt_add(const char *pack, int slot, int placed, double dx, double dz, int forms) {
    if (s.active || s_here_phase >= 0 || s_count >= PE_FOES_MAX) return -1;
    if (!s_mod_roster) return -1;              /* begin_roster first */
    PeBattlePack *resource = pe_named_pack(pack);
    if (!resource) return -1;
    if (forms) pe_load_forms(resource);
    s_start[s_count] = (PeStart){placed != 0, dx, dz, (unsigned)slot < PE_ENEMY_BATTLE_SLOTS ? slot : -1};
    s_roster[s_count] = resource;
    s_armed = 1;
    return s_count++;
}

static int bt_add_clip(int n, const char *asset, unsigned move, const char *name) {
    char store[1100], why[200] = "";
    PeImpAnimation moves;
    if (s.active || s_here_phase >= 0 || !s_mod_roster || n < 0 || n >= s_count || !asset || !*asset || !name ||
        !*name || strlen(name) >= sizeof s_roster[n]->pack.anim[0].name) return -1;
    PeEnemyPack *pack = &s_roster[n]->pack;
    int anim = pe_enemy_pack_anim(pack, name);
    if (anim >= 0) return anim;                /* (a pack two of the roster share: added once) */
    if (pe_mod_path(store, sizeof store, "import/store") ||
        pe_imp_catalog_animation(store, asset, &moves, why, sizeof why)) {
        pe_mod_log(MOD_ID, "battle: no clip %s for %s: %s", asset, pack->name, why[0] ? why : "no import store");
        return -1;
    }
    anim = pe_enemy_add_clip(pack, &moves, move, name, why, sizeof why);
    pe_imp_animation_free(&moves);
    if (anim < 0) pe_mod_log(MOD_ID, "battle: clip %u of %s refused for %s: %s", move, asset, pack->name, why);
    else pe_mod_log(MOD_ID, "battle: %s gets clip \"%s\" (%s move %u)", pack->name, name, asset, move);
    return anim;
}

static int bt_set_pace(int slot, double speed) {
    if ((unsigned)slot >= PE_ENEMY_BATTLE_SLOTS || !(speed >= 0) || speed > 1e6) return -1;
    s_slot_speed[slot] = speed;
    return 0;
}

static int bt_start_here(int mode) {
    if (s_here_phase >= 0 || s.active || !s_armed || !s_count || pe_in_battle() || !g_PlayerEntity) return -1;
    if (!pe_texture_load(s_roster[0])) return -1;   /* no room enemies to fall back on */
    s_here_phase = 0, s_here_mode = mode;
    s_here_direct = 1;
    s_here_lock = g_FieldMoveLock & 1;
    s_here_hidden_n = 0;
    for (const FieldActor *a = g_FieldActorListHead; a && s_here_hidden_n < PE_HERE_HIDDEN_MAX; a = a->next)
        if (a != g_PlayerEntity) s_here_hidden[s_here_hidden_n++] = a;
    pe_mod_log(MOD_ID, "battle: starts where Aya stands (mode %d, %d of the room's actors out of it)", mode,
               s_here_hidden_n);
    return 0;
}

/* The steps of the game's battle-entry opcode (Boot_MemCardStepInit: phase 0, then 0x37..0x3B), here
 * instead of in a room script. */
static int bt_here_step(void) {
    Pe1GameState *base = &g_GameState;
    int status;
    for (;;) switch (s_here_phase) {
    case 0:
        base->flags |= 0x800000;
        if (base->story_day_flags & 3) return 0;              /* the game is still busy: next frame */
        s_here_phase = 0x37;
        break;
    case 0x37:
        if (!(base->flags & 0x400000)) MemCard_InitSlotState();
        s_here_phase = 0x38;
        break;
    case 0x38:
        if ((status = CdRom_StepReadState(1)) < 0) goto failed;
        if (status == 1) return 0;                             /* still reading the battle's data */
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
    s_here_direct = s_here_hidden_n = 0;
    pe_mod_log(MOD_ID, "battle: the battle here couldn't start");
    return -1;
}

static int bt_active(void) { return s.active && s.joined; }

static int bt_join(const char *pack, int slot, double x, double z) {
    FieldActor *aya = g_PlayerEntity;
    if (!s.active || !s.joined || !aya || pe_alloc_foe_slot() < 0 || !(fabs(x) < 32000) || !(fabs(z) < 32000)) return -1;
    PeBattlePack *resource = pe_named_pack(pack);
    if (!resource || !pe_texture_load(resource)) return -1;
    const int spawned = pe_spawn(resource, (unsigned)slot < PE_ENEMY_BATTLE_SLOTS ? slot : -1, -1,
                                 (int)lround(x * 65536.0), aya->pos_y, (int)lround(z * 65536.0));
    return spawned ? spawned - 1 : -1;
}

static int bt_foes(PeEnemyBattleFoe *out, int max) {
    int n = 0;
    if (!s.active || !out) return 0;
    for (int i = 0; i < s.foes && n < max; i++) {
        const PeFoe *f = &s.foe[i];
        if (!f->actor) continue;
        const EnemyCombatant *core = pe_core(f);
        PeEnemyBattleFoe *o = &out[n++];
        o->foe = i;
        o->slot = f->slot;
        o->x = core ? f->actor->pos_x / 65536.0 : 0;
        o->z = core ? f->actor->pos_z / 65536.0 : 0;
        o->alive = f->left ? -1 : pe_foe_slot_free(f) ? 0 : f->dead || (core && core->hpAlive <= 0) ? -2 : core ? 1 : -1;
        o->winding_up = f->attack && !f->blow_done;
    }
    return n;
}

static int bt_set_stats(int foe, int hp, int exp) {
    if (!s.active || foe < 0 || foe >= s.foes || hp <= 0) return -1;
    PeFoe *f = &s.foe[foe];
    EnemyCombatant *core = pe_core(f);
    if (!core || f->dead || core->hpAlive <= 0) return -1;
    core->hpAlive = core->hpAliveCap = core->previousHP = hp;
    core->hpMirror = (u16)(exp < 0 ? 0 : exp > 0xFFFF ? 0xFFFF : exp);
    f->last_hp = f->think_hp = hp;
    return 0;
}

static void bt_order_targets(const int *slots, int n) {
    static BattleEntity *s_written[BATTLE_TARGET_CAPACITY];
    static int s_written_n;
    const int count = g_BattleTargetCount;
    if (!s.active || count < 2 || count > BATTLE_TARGET_CAPACITY || n < 0 || (n && !slots)) return;
    int fresh = count != s_written_n;
    for (int i = 0; i < count && !fresh; i++) fresh = g_BattleTargetList[i].actor != s_written[i];
    BattleEntity *const chosen = g_BattleTargetIndex >= 0 && g_BattleTargetIndex < count ?
                                 g_BattleTargetList[g_BattleTargetIndex].actor : NULL;
    int rank[BATTLE_TARGET_CAPACITY];
    for (int i = 0; i < count; i++) {
        rank[i] = n + i;                                   /* not named: after the named, as the game had them */
        for (int f = 0; f < s.foes; f++) {
            if ((BattleEntity *)s.foe[f].actor != g_BattleTargetList[i].actor || s.foe[f].slot < 0) continue;
            for (int k = 0; k < n; k++)
                if (slots[k] == s.foe[f].slot) { rank[i] = k; break; }
            break;
        }
    }
    for (int i = 1; i < count; i++)                        /* stable: ties keep the game's order */
        for (int j = i; j > 0 && rank[j] < rank[j - 1]; j--) {
            const BattleTarget t = g_BattleTargetList[j];
            const int r = rank[j];
            g_BattleTargetList[j] = g_BattleTargetList[j - 1], rank[j] = rank[j - 1];
            g_BattleTargetList[j - 1] = t, rank[j - 1] = r;
        }
    if (fresh) g_BattleTargetIndex = 0;                    /* a new list starts on the first */
    else
        for (int i = 0; i < count; i++)
            if (g_BattleTargetList[i].actor == chosen) { g_BattleTargetIndex = (s8)i; break; }
    for (int i = 0; i < count; i++) s_written[i] = g_BattleTargetList[i].actor;
    s_written_n = count;
}

static int bt_chosen_target(double *x, double *z) {
    if (!s.active || g_BattleModeState == 0 || g_BattleTargetCount <= 0 || g_BattleTargetIndex < 0 ||
        g_BattleTargetIndex >= g_BattleTargetCount || !x || !z) return -1;
    const FieldActor *a = (const FieldActor *)g_BattleTargetList[g_BattleTargetIndex].actor;
    if (!a) return -1;
    *x = a->pos_x / 65536.0, *z = a->pos_z / 65536.0;
    return 0;
}

static unsigned bt_defeated(void) { return s.defeated; }

static const PeEnemyBattleApi k_battle = {
    sizeof k_battle, bt_begin_roster, bt_add, bt_set_pace, bt_start_here, bt_here_step, bt_active, bt_join,
    bt_foes, bt_set_stats, bt_order_targets, bt_chosen_target, bt_defeated, bt_add_clip,
};

void pe_enemy_battle_init(void) {
    s_controller_count = 0;
    pe_service_publish(PE_ENEMY_CONTROL, PE_ENEMY_CONTROL_VERSION, &k_control, MOD_ID);
    pe_service_publish(PE_ENEMY_BATTLE, PE_ENEMY_BATTLE_VERSION, &k_battle, MOD_ID);
    pe_clear_starts();
    memset(s_slot_speed, 0, sizeof s_slot_speed);
    s_here_phase = -1, s_here_direct = s_here_hidden_n = 0;
    pe_scan();
    pe_hook_add(PE_HOOK_BATTLE_UPDATE, pe_on_battle, NULL, PE_PRIORITY_EARLY, MOD_ID);
    pe_hook_add(PE_HOOK_FRAME, pe_on_frame, NULL, PE_PRIORITY_NORMAL, MOD_ID);
    pe_hook_add(PE_HOOK_ACTOR_RENDER, pe_on_render, NULL, PE_PRIORITY_NORMAL, MOD_ID);
    pe_hook_add(PE_HOOK_HP_LOSS, pe_on_hp_loss, NULL, PE_PRIORITY_EARLY, MOD_ID);
}

