/* A play session in an imported game. See pe_re_session.h. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pe_re_session.h"
#include "pe_re_map.h"
#include "pe_re_reach.h"
#include "pe_re_computer.h"
#include "pe_re2_room_names.h"
#include "pe_re_sce.h"
#include "pe_re_zone.h"
#include "pe_imp_rdt.h"
#include "pe_imp_pictures.h"
#include "re_encounter_rooms.h"
#include "re_host.h"
#include "pe_bytes.h"

/* First rooms: RE2 and RE3 open in the street (room 1-00); RE1 in the mansion's main hall (1-06).
 * Only RE2 has the cameras and collision the runtime uses so far (design doc, phase 4). */
static const PeReGame k_games[PE_RE_GAMES] = {
    {"re1", "Resident Evil", 0, 0x06, 0},
    {"re2", "Resident Evil 2", 0, 0x00, 1, 0, 0x04, -0x4600, -0x54DA, 400},   /* B: 1-04 (TITLE.C) */
    {"re3", "Resident Evil 3", 0, 0x00, 0},
};

const PeReGame *pe_re_game(int i) { return i >= 0 && i < PE_RE_GAMES ? &k_games[i] : NULL; }
const PeReGame *pe_re_game_named(const char *game) {
    for (int i = 0; game && i < PE_RE_GAMES; i++) if (!strcmp(k_games[i].game, game)) return &k_games[i];
    return NULL;
}

void pe_re_logic_id(const char *game, uint32_t stage, uint32_t room, uint32_t player, char *out, size_t n) {
    if (!strcmp(game, "re3")) snprintf(out, n, "re3:logic/%x%02x", (unsigned)stage + 1, (unsigned)room);
    else snprintf(out, n, "%s:logic/%x%02x-%u", game, (unsigned)stage + 1, (unsigned)room, (unsigned)player);
}

void pe_re_room_id(const char *game, uint32_t stage, uint32_t room, char *out, size_t n) {
    snprintf(out, n, "%s:room/%x%02x", game, (unsigned)stage + 1, (unsigned)room);
}

int pe_re_imported(const char *store, const PeReGame *g) {
    char logic[PE_IMP_ID_MAX], claire[PE_IMP_ID_MAX] = "", room[PE_IMP_ID_MAX];
    PeImpAsset *a = NULL;
    int found = 0;
    if (!store || !g) return 0;
    pe_re_logic_id(g->game, g->stage, g->room, 0, logic, sizeof logic);
    if (!strcmp(g->game, "re2")) pe_re_logic_id(g->game, g->stage, g->room, 1, claire, sizeof claire);
    pe_re_room_id(g->game, g->stage, g->room, room, sizeof room);
    const int n = pe_imp_catalog_assets(store, g->game, &a);
    for (int i = 0; i < n; i++) {
        if (!strcmp(a[i].id, logic) || (*claire && !strcmp(a[i].id, claire))) found |= 1;
        if (!strcmp(a[i].id, room)) found |= 2;
    }
    free(a);
    return found == 3;
}

/* ---- zones ---- */
int pe_re_in_quad(const int16_t x[4], const int16_t z[4], double px, double pz) {
    int inside = 0;
    for (int i = 0, j = 3; i < 4; j = i++)               /* even-odd: any four-sided zone */
        if ((z[i] > pz) != (z[j] > pz) && px < (double)(x[j] - x[i]) * (pz - z[i]) / (double)(z[j] - z[i]) + x[i])
            inside = !inside;
    return inside;
}

/* Switch zones come grouped by the camera they leave. Each group opens with that camera's own area,
 * not a switch: RE2 and RE3 store it as the group's first record ("from 1 to 0" in room 1-00, a
 * zone covering cameras 0 and 1, which taken as a switch flips 0 and 1 for ever); RE1 flags it 1. */
static int camera_switch_at(const PeImpRoomLogic *l, const PeReScdRun *run, int camera, int floor, double x, double z) {
    uint32_t n = 0;
    int group = -1;
    if (!l || !pe_imp_logic_section(l, PE_IMP_LOGIC_CAMZ, &n, NULL)) return camera;
    for (uint32_t i = 0; i < n; i++) {
        PeImpCameraZone c;
        if (pe_imp_logic_camera_zone(l, i, &c)) continue;
        const int own = l->game == PE_IMP_RE1 ? c.flag == 1 : c.from != group;
        group = c.from;
        if (own || c.from != camera || c.to == camera) continue;
        /* RE2 VCUT stores Be_flg in the low byte and nFloor in the high.
         * Opposite cuts can share a footprint when they serve different floors. */
        if (l->game == PE_IMP_RE2) {
            const int zone_floor = c.flag >> 8;
            const unsigned be = run && i < PE_RE_CUT_ZONES && run->cut_be[i] ? run->cut_be[i] & 0xff : c.flag & 0xff;
            if (!be || (zone_floor != 0xff && zone_floor != floor)) continue;   /* cut_be_set's Be_flg */
        }
        if (pe_re_in_quad(c.x, c.z, x, z)) return c.to;
    }
    return camera;
}

int pe_re_in_camera_area(const PeImpRoomLogic *l, const PeReScdRun *run, int camera, double x, double z) {
    uint32_t n = 0;
    if (!l || l->game != PE_IMP_RE2 || !pe_imp_logic_section(l, PE_IMP_LOGIC_CAMZ, &n, NULL)) return 1;
    const int from = run && run->cut_swapped && camera >= 0 && camera < 256 ? run->cut_from[camera] : camera;
    for (uint32_t i = 0; i < n; i++) {                     /* Ccut_search: the first zone leaving the camera */
        PeImpCameraZone c;
        if (pe_imp_logic_camera_zone(l, i, &c)) continue;
        if (c.from == from) return pe_re_in_quad(c.x, c.z, x, z);
    }
    return 1;
}

int pe_re_camera_at(const PeImpRoomLogic *l, int camera, int floor, double x, double z) {
    return pe_re_camera_at_run(l, NULL, camera, floor, x, z);
}

int pe_re_camera_at_run(const PeImpRoomLogic *l, const PeReScdRun *run, int camera, int floor, double x, double z) {
    const int next = camera_switch_at(l, run, camera, floor, x, z);
    /* Where both cuts apply, keep the view the player entered with until
     * they reach the part of the switch that only points one way. */
    if (next != camera && l->game == PE_IMP_RE2 && camera_switch_at(l, run, next, floor, x, z) == camera)
        return camera;
    return next;
}

int pe_re_door_at(const PeImpRoomLogic *l, const PeReScdRun *run, double x, double z, PeImpDoor *door) {
    uint32_t n = 0;
    if (!l || !pe_imp_logic_section(l, PE_IMP_LOGIC_DOOR, &n, NULL)) return -1;
    for (uint32_t i = 0; i < n; i++) {
        PeImpDoor d;
        if (pe_imp_logic_door(l, i, &d)) continue;
        if (run && (!pe_re_scd_live(run, d.at) || pe_re_zone_kind(run, d.zone.id, d.zone.sce, NULL) != d.zone.sce)) continue;
        if (pe_re_in_quad(d.zone.x, d.zone.z, x, z)) { if (door) *door = d; return (int)i; }
    }
    return -1;
}

int pe_re_free_spot(const PeRe2RoomCollision *c, int floor, double *x, double *z, int radius, int reach) {
    if (!pe_imp_re2_blocked_on(c, (unsigned)floor, *x, *z, radius)) return 1;
    for (int r = 50; r <= reach; r += 50)                  /* rings of 16 points, nearest ring first */
        for (int k = 0; k < 16; k++) {
            static const double dir[16][2] = {{1, 0}, {.924, .383}, {.707, .707}, {.383, .924}, {0, 1}, {-.383, .924},
                                              {-.707, .707}, {-.924, .383}, {-1, 0}, {-.924, -.383}, {-.707, -.707},
                                              {-.383, -.924}, {0, -1}, {.383, -.924}, {.707, -.707}, {.924, -.383}};
            const double nx = *x + r * dir[k][0], nz = *z + r * dir[k][1];
            if (!pe_imp_re2_blocked_on(c, (unsigned)floor, nx, nz, radius)) { *x = nx, *z = nz; return 1; }
        }
    return 0;
}

/* ---- the session ---- */
static int has_item(void *ctx, uint16_t item) { return pe_re_carries(&((PeReSession *)ctx)->progress, item); }
static int talking(void *ctx) { const PeReSession *s = ctx; return s->talking && s->talking(); }
static void lose_item(void *ctx, uint16_t item, uint16_t count) { pe_re_lose(&((PeReSession *)ctx)->progress, item, count); }
/* Sce_Item_get: a gun the host can carry goes to it, as a room's pickup does; anything else takes a
 * pocket slot of its own (pe_re_get) */
static void give_item(void *ctx, uint16_t item, uint16_t count) {
    PeReSession *s = ctx;
    if (s->pickup_weapon && s->game && s->pickup_weapon(s->game->game, item, count) > 0) return;
    pe_re_get(&s->progress, item, count);
}
/* Sce_Item_cmp's count: the host's, for whatever is in hand; else an RE gun's loaded rounds, and the
 * host's own gun (no source item) isn't known */
static int equipped_count(void *ctx) {
    PeReSession *s = ctx;
    if (s->held_rounds) return s->held_rounds();
    const PeReProgress *p = &s->progress;
    if (s->unheld_over) {                               /* RE2's Equip_item_no 0x80 or 0xFF: Num 0 */
        if (s->unheld_over == p->equipped_weapon + 1) return 0;
        s->unheld_over = 0;                             /* a weapon picked since */
    }
    if (!p->equipped_weapon) return -1;
    for (int i = 0; i < PE_RE_OWNED_WEAPONS; i++)
        if (p->weapons[i].item == p->equipped_weapon) return p->weapons[i].loaded;
    return -1;
}
static void equip(void *ctx, uint16_t item) {
    PeReSession *s = ctx;
    if (s->equip_weapon) { s->equip_weapon(item); return; }
    PeReProgress *p = &s->progress;
    s->unheld_over = 0;
    if (!item) { p->equipped_weapon = 0; s->unheld_over = 1; return; }
    for (int i = 0; i < PE_RE_OWNED_WEAPONS; i++)
        if (p->weapons[i].item == item) { p->equipped_weapon = item; return; }
    s->unheld_over = p->equipped_weapon + 1;            /* not carried: no pocket slot behind it */
}
static void heal(void *ctx) { PeReSession *s = ctx; if (s->heal) s->heal(); }
static int poisoned(void *ctx) { const PeReSession *s = ctx; return s->poisoned && s->poisoned(); }
static void cure_poison(void *ctx) { PeReSession *s = ctx; if (s->cure_poison) s->cure_poison(); }
static void lose_life(void *ctx) { PeReSession *s = ctx; if (s->lose_life) s->lose_life(); }
static const PeRe2RoomCollision *room_collision(void *ctx) {
    const PeReSession *s = ctx;
    return s->collision ? s->collision() : NULL;
}
int pe_re2_bgm_room_index(unsigned stage, unsigned room)
{
    /* RE2 SND.C's nroom[] gives each stage's first entry. */
    static const unsigned first[] = {0x00, 0x1f, 0x3d, 0x4d, 0x60, 0x6c, 0x86, PE_RE2_BGM_ROOMS};
    if (stage >= sizeof first / sizeof *first - 1 || room >= first[stage + 1] - first[stage]) return -1;
    return (int)(first[stage] + room);
}

static int set_room_bgm(void *ctx, unsigned stage, unsigned room, uint16_t cue)
{
    const int index = pe_re2_bgm_room_index(stage, room);
    if (index < 0) return -1;
    PeReSession *s = ctx;
    s->bgm_override[index] = cue;
    s->bgm_overridden[index] = 1;
    return 0;
}

static int core_effect(void *ctx, unsigned id, unsigned palette, PeImpRe2CoreEffect *out) {
    PeReSession *s = ctx;
    if (id >= 8 || !s->store) return -1;
    if (!s->core_effect_checked) {
        s->core_effect_checked = 1;
        pe_imp_catalog_pictures(s->store, "re2:effects/core-bank", &s->core_effect_bank, NULL, 0);
        pe_imp_catalog_pictures(s->store, "re2:effects/core-palette", &s->core_effect_palettes, NULL, 0);
    }
    if (!s->core_effect_bank || !s->core_effect_palettes) return -1;
    return pe_imp_re2_core_bank_effect(s->core_effect_bank, s->core_effect_palettes, id, palette, out);
}

/* SND.C Core_edh and Arms_edh: the COREnn file for core_type_no (Change_player in a game), the ARMSnn
 * file for arms_type_no (the weapon's number, G.Player.Type & 0xFFF) */
static const uint8_t k_core_file[24] = {0x00, 0x01, 0x00, 0x01, 0x00, 0x01, 0x00, 0x01, 0x00, 0x01, 0x00, 0x0B,
                                        0x0C, 0x0D, 0x0E, 0x0F, 0x10, 0x11, 0x12, 0x13, 0x14, 0x15, 0x00, 0x00};
static const uint8_t k_arms_file[20] = {0x01, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09,
                                        0x0A, 0x0B, 0x0C, 0x0D, 0x0E, 0x0F, 0x10, 0x11, 0x12, 0x13};

/* PeReScdHost.bank_waves: Snd bank 4 is the player's core bank, 1 the weapon in hand's (the first
 * weapon bank with none) */
static unsigned bank_waves(void *ctx, unsigned bank, unsigned se, uint8_t out[8], uint8_t *code) {
    PeReSession *s = ctx;
    if (!s->store || (bank != 1 && bank != 4)) return 0;
    const int k = bank == 4 ? 0 : 1;
    const unsigned weapon = s->progress.equipped_weapon;
    const uint8_t file = k == 0 ? k_core_file[s->player < 24 ? s->player : 0] : k_arms_file[weapon < 20 ? weapon : 0];
    if (!s->sound_table_read[k] || s->sound_table_no[k] != file) {
        char id[40], why[120];
        free(s->sound_table[k]);
        s->sound_table[k] = NULL;
        snprintf(id, sizeof id, "re2:soundtable/%s%02x", k == 0 ? "core" : "arms", file);
        if (pe_imp_catalog_roomlogic(s->store, id, &s->sound_table[k], why, sizeof why)) {
            free(s->sound_table[k]);
            s->sound_table[k] = NULL;
        }
        s->sound_table_read[k] = 1, s->sound_table_no[k] = file;
    }
    if (!s->sound_table[k]) return 0;
    uint32_t el = 0, vl = 0;
    const uint8_t *edt = pe_imp_logic_section(s->sound_table[k], PE_IMP_SOUND_EDT0, NULL, &el);
    const uint8_t *vh = pe_imp_logic_section(s->sound_table[k], PE_IMP_SOUND_VAB0, NULL, &vl);
    if (!edt || !vh) return 0;
    *code = (uint8_t)((k == 0 ? PE_RE_SOUND_CORE : PE_RE_SOUND_ARMS) | file);
    return pe_re_se_waves(edt, el, se, vh, vl, out);
}

unsigned pe_re_session_enemy_sound(PeReSession *s, unsigned bank, unsigned se, char out[8][48]) {
    if (!s || !s->store || !s->game || bank > 99) return 0;
    if (s->enemy_sound_no != (int)bank + 1) {
        char id[48], why[120];
        free(s->enemy_sound_table);
        s->enemy_sound_table = NULL;
        snprintf(id, sizeof id, "%s:soundtable/enemy%02u", s->game->game, bank);
        if (pe_imp_catalog_roomlogic(s->store, id, &s->enemy_sound_table, why, sizeof why)) {
            free(s->enemy_sound_table);
            s->enemy_sound_table = NULL;
        }
        s->enemy_sound_no = (int)bank + 1;
    }
    if (!s->enemy_sound_table) return 0;
    uint32_t el = 0, vl = 0;
    const uint8_t *edt = pe_imp_logic_section(s->enemy_sound_table, PE_IMP_SOUND_EDT0, NULL, &el);
    const uint8_t *vh = pe_imp_logic_section(s->enemy_sound_table, PE_IMP_SOUND_VAB0, NULL, &vl);
    uint8_t waves[8];
    const unsigned n = pe_re_se_waves(edt, el, se, vh, vl, waves);
    for (unsigned k = 0; k < n; k++)
        snprintf(out[k], 48, "%s:sound/enemy%02u/wave%02u", s->game->game, bank, waves[k]);
    return n;
}

static int session_first_visit(void *ctx) {
    const PeReSession *s = ctx;
    return s->first_visit;
}

static void session_map_hint(void *ctx, unsigned map) {
    PeReSession *s = ctx;
    if (s->map_hint) s->map_hint(map);
}

/* PeReScdHost.clip_frames: the move's frame count in its set's own catalog asset (pe_src_re2_emd.c's
 * "<enemy>/own", "/sub0", "/sub1", a sub bank from the model it's borrowed from; the room's moves for
 * that slot), each set read once. */
static int clip_asset(const PeReSession *s, unsigned slot, unsigned bank, char *asset, size_t size) {
    static const char *const k_set[] = {"", "own", "sub0", "sub1"};
    if (!s->store || slot >= 16) return -1;
    if (bank == PE_RE_CLIP_ROOM) return pe_re_session_enemy_room_move(s, slot, asset, size) ? -1 : 0;
    if (bank < PE_RE_CLIP_OWN || bank > PE_RE_CLIP_SUB1) return -1;
    snprintf(asset, size, "re2:enemy/em%02x/%s", pe_re_scd_clip_model(&s->run, slot, bank), k_set[bank]);
    return 0;
}

int pe_re_session_asset_frames(PeReSession *s, const char *asset, unsigned move) {
    if (!s || !s->store || !asset || !*asset || move >= 64) return 0;
    const size_t sets = sizeof s->clip_sets / sizeof *s->clip_sets;
    for (size_t i = 0; i < sets; i++)
        if (!strcmp(s->clip_sets[i].asset, asset))
            return move < s->clip_sets[i].moves ? s->clip_sets[i].frames[move] : 0;
    __typeof__(s->clip_sets[0]) *set = &s->clip_sets[s->clip_set_next++ % sets];
    memset(set, 0, sizeof *set);
    snprintf(set->asset, sizeof set->asset, "%s", asset);
    PeImpAnimation animation = {0};
    char why[160];
    if (!pe_imp_catalog_animation(s->store, asset, &animation, why, sizeof why)) {
        set->moves = (uint16_t)(animation.moves < 64 ? animation.moves : 64);
        for (unsigned m = 0; m < set->moves; m++) set->frames[m] = (uint16_t)animation.move[m].frames;
        pe_imp_animation_free(&animation);
    }
    return move < set->moves ? set->frames[move] : 0;
}

static int session_clip_frames(void *ctx, unsigned slot, unsigned bank, unsigned move) {
    PeReSession *s = ctx;
    char asset[PE_IMP_ID_MAX];
    if (move >= 64 || clip_asset(s, slot, bank, asset, sizeof asset)) return 0;
    return pe_re_session_asset_frames(s, asset, move);
}

/* PeReScdHost.clip_speed: the move's travel from the same asset (PeImpMove.speed), each move read once
 * while it's among the last two asked for. */
static int session_clip_speed(void *ctx, unsigned slot, unsigned bank, unsigned move, unsigned frame, int16_t out[3]) {
    PeReSession *s = ctx;
    char asset[PE_IMP_ID_MAX];
    if (clip_asset(s, slot, bank, asset, sizeof asset)) return 0;
    const size_t n = sizeof s->travel / sizeof *s->travel;
    __typeof__(s->travel[0]) *t = NULL;
    for (size_t i = 0; i < n && !t; i++)
        if (s->travel[i].move == move && !strcmp(s->travel[i].asset, asset)) t = &s->travel[i];
    if (!t) {
        t = &s->travel[s->travel_next++ % n];
        memset(t, 0, sizeof *t);
        snprintf(t->asset, sizeof t->asset, "%s", asset);
        t->move = (uint16_t)move;
        PeImpAnimation animation = {0};
        char why[160];
        if (!pe_imp_catalog_animation(s->store, asset, &animation, why, sizeof why)) {
            if (move < animation.moves && animation.move[move].speed) {
                const PeImpMove *m = &animation.move[move];
                t->frames = (uint16_t)(m->frames < PE_RE_TRAVEL_FRAMES ? m->frames : PE_RE_TRAVEL_FRAMES);
                for (unsigned f = 0; f < t->frames; f++)
                    for (int k = 0; k < 3; k++) t->speed[f][k] = m->speed[3 * f + (unsigned)k];
            }
            pe_imp_animation_free(&animation);
        }
    }
    if (frame >= t->frames) return 0;
    for (int k = 0; k < 3; k++) out[k] = t->speed[frame][k];
    return 1;
}

/* PeReScdHost.part_matrix: the host's last drawn pose of that part, rounded to libgte's units */
static int session_part_matrix(void *ctx, unsigned work, unsigned part, int16_t m[3][3], int32_t t[3]) {
    const PeReSession *s = ctx;
    double r[3][3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}}, place[3] = {0, 0, 0};
    const int known = s->part_matrix ? s->part_matrix(work, part, r, place) : 0;
    if (known != 1 && known != 2) return 0;
    for (int i = 0; i < 3; i++) {
        for (int j = 0; j < 3; j++) {
            const double v = r[i][j] * 4096.0;
            m[i][j] = (int16_t)lround(v > 32767.0 ? 32767.0 : v < -32768.0 ? -32768.0 : v);
        }
        t[i] = (int32_t)lround(place[i]);
    }
    return known;
}

/* PeReScdHost.exe_tables: RE2's PE_IMP_EXE_TABLES_ID, read once a session */
static const PeReExeTables *session_exe_tables(void *ctx) {
    PeReSession *s = ctx;
    if (!s->exe_tables_read) {
        s->exe_tables_read = 1;
        memset(&s->exe_tables, 0, sizeof s->exe_tables);
        PeImpRoomLogic *l = NULL;
        uint32_t m = 0;
        char why[120];
        if (s->store && !pe_imp_catalog_roomlogic(s->store, "re2:" PE_IMP_EXE_TABLES_ID, &l, why, sizeof why) && l) {
            uint32_t a = 0, b = 0, c = 0;
            const uint8_t *lrvt = pe_imp_logic_section(l, PE_IMP_EXE_LRVT, NULL, &a);
            const uint8_t *panv = pe_imp_logic_section(l, PE_IMP_EXE_PANV, NULL, &b);
            const uint8_t *divp = pe_imp_logic_section(l, PE_IMP_EXE_DIVP, NULL, &c);
            if (lrvt && panv && a >= sizeof s->exe_tables.lrvt && b >= sizeof s->exe_tables.panvt) {
                memcpy(s->exe_tables.lrvt, lrvt, sizeof s->exe_tables.lrvt);
                memcpy(s->exe_tables.panvt, panv, sizeof s->exe_tables.panvt);
                s->exe_tables.have_sound = 1;
            }
            if (divp && c >= sizeof s->exe_tables.div_coord) {
                memcpy(s->exe_tables.div_coord, divp, sizeof s->exe_tables.div_coord);
                s->exe_tables.have_div = 1;
            }
        }
        const uint8_t *map = l ? pe_imp_logic_section(l, PE_IMP_EXE_MAPR, NULL, &m) : NULL;
        if (map && m >= sizeof s->exe_tables.map) {
            memcpy(s->exe_tables.map, map, sizeof s->exe_tables.map);
            s->exe_tables.have_map = 1;
        }
        const uint8_t *locks = l ? pe_imp_logic_section(l, PE_IMP_EXE_MAPK, NULL, &m) : NULL;
        if (locks && m >= sizeof s->exe_tables.map_locks) {
            memcpy(s->exe_tables.map_locks, locks, sizeof s->exe_tables.map_locks);
            s->exe_tables.have_map_locks = 1;
        }
        free(l);
    }
    return s->exe_tables.have_sound || s->exe_tables.have_div || s->exe_tables.have_map ? &s->exe_tables : NULL;
}

const PeReExeTables *pe_re_session_exe_tables(PeReSession *s) {
    return s ? session_exe_tables(s) : NULL;
}

/* PeReScdHost.camera_view: the host's shown camera */
static int session_camera_view(void *ctx, int32_t eye[3], int32_t target[3]) {
    (void)ctx;
    const ReHost *h = re_host();
    double e[3], t[3];
    if (!RE_HOST_HAS(h, camera_view) || !h->camera_view(e, t)) return 0;
    for (int i = 0; i < 3; i++) eye[i] = (int32_t)lround(e[i]), target[i] = (int32_t)lround(t[i]);
    return 1;
}

static PeReScdHost host_of(PeReSession *s) {
    PeReScdHost h = {has_item, talking, s->key, s->key_trg, s, lose_item, give_item, set_room_bgm, core_effect,
                     equipped_count, room_collision, equip};
    h.heal = heal, h.poisoned = poisoned, h.cure_poison = cure_poison, h.lose_life = lose_life;
    h.first_visit = session_first_visit;
    h.map_hint = session_map_hint;
    h.clip_frames = session_clip_frames;
    h.clip_speed = session_clip_speed;
    h.bank_waves = bank_waves;
    h.part_matrix = session_part_matrix;
    h.exe_tables = session_exe_tables;
    h.camera_view = session_camera_view;
    return h;
}

int pe_re_session_walk_sound(PeReSession *s, double x, double z, int running) {
    if (!s || !s->game || !s->logic || strcmp(s->game->game, "re2")) return 0;
    const PeReScdHost host = host_of(s);
    const int32_t pos[3] = {(int32_t)lround(x), -1800 * s->floor, (int32_t)lround(z)};
    return pe_re_scd_walk_sound(s->logic, &s->progress.flags, &host, &s->run, pos, s->floor, running,
                                s->player_id == PE_RE2_PLAYER_TOFU);
}

/* the bit that says a room was visited: RE2's scripts and map share its own numbering */
static int map_bit_of(const PeReSession *s, uint32_t stage, uint32_t room) {
    return s->game && !strcmp(s->game->game, "re2") ? pe_re2_map_bit(stage, room) : pe_re_map_bit(stage, room);
}

int pe_re_session_room_visited(const PeReSession *s, uint32_t stage, uint32_t room) {
    if (!s) return 0;
    const int bit = map_bit_of(s, stage, room);
    return bit >= 0 && pe_re_flag(&s->progress.flags, PE_RE_FG_MAP, (unsigned)bit);
}

const char *pe_re2_stage_name(unsigned stage) {
    static const char *const k_names[] = {
        "Streets & R.P.D. 1F",
        "R.P.D. 2F / B1F",
        "R.P.D. Upper / Clock Tower",
        "Sewers",
        "Factory / Marshalling Yard",
        "Laboratory Upper",
        "Laboratory Lower",
    };
    return stage < sizeof k_names / sizeof *k_names ? k_names[stage] : "Area";
}

int pe_re_session_stage_visited_count(const PeReSession *s, uint32_t stage) {
    if (!s || stage >= 8) return 0;
    int count = 0;
    for (uint32_t r = 0; r < 32; r++)
        if (pe_re_session_room_visited(s, stage, r)) count++;
    return count;
}

int pe_re_session_stage_rooms(const PeReSession *s, uint32_t stage, uint8_t *rooms, int max) {
    if (!s || stage >= 8) return 0;
    int count = 0;
    for (uint32_t r = 0; r < 32; r++) {
        if (!pe_re_session_room_visited(s, stage, r)) continue;
        if (rooms && count < max) rooms[count] = (uint8_t)r;
        count++;
    }
    return count;
}

int pe_re_session_format_map(const PeReSession *s, uint32_t stage, char *out, size_t size) {
    if (!s || !out || !size) return 0;
    uint8_t rooms[32];
    const int n = pe_re_session_stage_rooms(s, stage, rooms, 32);
    size_t w = 0;
    int k = snprintf(out + w, size - w, "Stage %u (%s): ", (unsigned)stage + 1, pe_re2_stage_name(stage));
    if (k > 0) w += (size_t)k < size - w ? (size_t)k : size - w - 1;
    if (!n) {
        k = snprintf(out + w, size - w, "no rooms visited yet.");
        if (k > 0) w += (size_t)k < size - w ? (size_t)k : size - w - 1;
        return (int)w;
    }
    for (int i = 0; i < n && w + 1 < size; i++) {
        const int here = (stage == s->stage && rooms[i] == s->room);
        k = snprintf(out + w, size - w, "%s%x-%02X%s", i ? ", " : "",
                     (unsigned)stage + 1, (unsigned)rooms[i], here ? "*" : "");
        if (k > 0) w += (size_t)k < size - w ? (size_t)k : size - w - 1;
    }
    if (stage == s->stage && s->logic && w + 16 < size) {
        uint32_t ndoors = 0;
        if (pe_imp_logic_section(s->logic, PE_IMP_LOGIC_DOOR, &ndoors, NULL) && ndoors) {
            uint16_t seen[16];
            int nseen = 0;
            for (uint32_t i = 0; i < ndoors && nseen < 16; i++) {
                PeImpDoor d;
                if (pe_imp_logic_door(s->logic, i, &d)) continue;
                if (!pe_re_scd_live(&s->run, d.at) ||
                    pe_re_zone_kind(&s->run, d.zone.id, d.zone.sce, NULL) != d.zone.sce) continue;
                const uint16_t key = (uint16_t)((d.stage << 8) | d.room);
                int dup = 0;
                for (int j = 0; j < nseen; j++) if (seen[j] == key) { dup = 1; break; }
                if (dup) continue;
                seen[nseen++] = key;
                const int vis = pe_re_session_room_visited(s, d.stage, d.room);
                k = snprintf(out + w, size - w, "%s%x-%02X(%s)", nseen == 1 ? " | Exits: " : ", ",
                             (unsigned)d.stage + 1, (unsigned)d.room, vis ? "visited" : "new");
                if (k > 0) w += (size_t)k < size - w ? (size_t)k : size - w - 1;
            }
        }
    }
    return (int)w;
}

static int load(PeReSession *s, const char *store, uint32_t stage, uint32_t room, char *why, size_t n) {
    char id[PE_IMP_ID_MAX];
    PeImpRoomLogic *l = NULL;
    pe_re_logic_id(s->game->game, stage, room, s->player, id, sizeof id);
    if (pe_imp_catalog_roomlogic(store, id, &l, why, n)) {
        if (why && n && !*why) snprintf(why, n, "%s isn't imported", id);
        return -1;
    }
    free(s->logic);
    s->logic = l, s->stage = stage, s->room = room;
    /* Set_room loads the sound bank before it runs the new room's scripts. */
    const int bgm_index = pe_re2_bgm_room_index(stage, room);
    s->entry_bgm_overridden = bgm_index >= 0 && s->bgm_overridden[bgm_index];
    if (s->entry_bgm_overridden) s->entry_bgm = s->bgm_override[bgm_index];
    ++s->room_loads;
    s->progress.item_group = stage >= 4 ? PE_RE_FG_ITEM2 : PE_RE_FG_ITEM;   /* Item_flg2 from stage 5 on */
    /* The room she leaves takes its message, its question and every stop with it: Stop_flg is cleared on a
     * room swap (GAME.C ROOM_SWAP), after the message, whose closing puts back the stops from before it. A
     * resumed save starts its room afresh too, so stops saved mid-message can't hold its enemies for good. */
    pe_re_scd_message_closed(&s->progress.flags, &s->run);
    memset(s->progress.flags.bits[PE_RE_FG_STOP], 0, 4);
    memset(&s->question, 0, sizeof s->question);
    s->raised = s->put = 0;                        /* on the new room's own floor */
    s->entry = s->progress;
    const int map_bit = map_bit_of(s, stage, room);
    s->first_visit = map_bit >= 0 && !pe_re_flag(&s->progress.flags, PE_RE_FG_MAP, (unsigned)map_bit);
    const PeReScdHost host = host_of(s);
    memset(s->progress.flags.bits[PE_RE_FG_USE], 0, sizeof s->progress.flags.bits[PE_RE_FG_USE]);   /* Sce_work_clr */
    pe_re_scd_run(l, &s->progress.flags, &host, &s->run);   /* what its scripts set up */
    if (map_bit >= 0) pe_re_flag_set(&s->progress.flags, PE_RE_FG_MAP, (unsigned)map_bit, 1);
    s->first_visit = 0;
    s->auto_message = -1;
    s->at_zone = 255;
    return 0;
}

static int start(PeReSession *s, const char *store, const PeReGame *g, uint32_t player, int b, char *why, size_t n) {
    memset(s, 0, sizeof *s);
    if (!g) { snprintf(why, n, "no such game"); return -1; }
    if (b && !g->b_room) { snprintf(why, n, "%s has no second scenario", g->title); return -1; }
    s->game = g, s->player = player, s->store = store;
    pe_re_flag_set(&s->progress.flags, PE_RE_FG_STATUS, 0, player != 0);   /* who's playing (pe_re_scd.h) */
    pe_re_flag_set(&s->progress.flags, PE_RE_FG_STATUS, 1, b != 0);        /* STAT_SCENARIO_B (FLAG.H) */
    if (load(s, store, b ? g->b_stage : g->stage, b ? g->b_room : g->room, why, n)) { s->game = NULL; return -1; }
    if (b) pe_re_session_place(s, g->b_x, g->b_z, pe_re_facing_of(g->b_dir));
    char items[PE_IMP_ID_MAX];
    snprintf(items, sizeof items, "%s:items/all", g->game);
    if (pe_imp_catalog_itemtable(store, items, &s->items, NULL, 0)) s->items = NULL;   /* names fall back to numbers */
    return 0;
}

int pe_re_session_start(PeReSession *s, const char *store, const PeReGame *g, uint32_t player, char *why, size_t n) {
    return start(s, store, g, player, 0, why, n);
}

int pe_re_session_start_b(PeReSession *s, const char *store, const PeReGame *g, uint32_t player, char *why, size_t n) {
    return start(s, store, g, player, 1, why, n);
}

int pe_re_session_start_hunk(PeReSession *s, const char *store, const PeReGame *g, char *why, size_t n) {
    if (!g || strcmp(g->game, "re2")) { snprintf(why, n, "only RE2 has the 4th Survivor"); return -1; }
    if (start(s, store, g, 0, 0, why, n)) return -1;
    pe_re_flag_set(&s->progress.flags, 0, 0x1C, 1);        /* SYS_TIMER (System_flg 1 << 3: script bit 0x1C) */
    pe_re_flag_set(&s->progress.flags, PE_RE_FG_STATUS, 6, 1);   /* STAT_SPECIAL_RUN (1 << 25) */
    s->player_id = 12;                                     /* HUNK (To-fu: 13) */
    free(s->logic), s->logic = NULL;                       /* his first room instead: 3-04, as Title_game_init puts him */
    memset(s->progress.flags.bits[PE_RE_FG_MAP], 0, sizeof s->progress.flags.bits[PE_RE_FG_MAP]);
    int16_t *w = s->progress.flags.work;
    w[PE_RE_WORK_STAGE] = 2, w[PE_RE_WORK_ROOM] = 4, w[PE_RE_WORK_CUT] = 3;
    if (pe_re_session_enter(s, store, 2, 4, 3, -0x1CFF, -0x5FAC, pe_re_facing_of(0x800), why, n)) {
        pe_re_session_end(s);                              /* the item names start() took */
        return -1;
    }
    return 0;
}

static void box_add(PeReProgress *p, uint16_t item, uint16_t count) {
    if (p->boxed < PE_RE_BOX_MAX) p->box[p->boxed++] = (PeReHeld){item, count};
}

/* Easy's hint file, there from the start of scenario A (STATUS.C: File_tag_bk[0]). */
static void give_hints(PeReSession *s) {
    if (!pe_re_flag(&s->progress.flags, PE_RE_FG_STATUS, 1))
        pe_re_give(&s->progress, s->player ? PE_RE2_HINTS_CLAIRE : PE_RE2_HINTS_LEON, 1);
}

void pe_re_session_new_game_mode(PeReSession *s, unsigned mode) {
    if (!s || !s->game || !mode) return;
    PeReProgress *p = &s->progress;
    if (mode & PE_RE_MODE_ARRANGE) mode |= PE_RE_MODE_EASY;   /* TITLE.C sets SYS_ARRANGE | SYS_EASY_MODE */
    pe_re_flag_set(&p->flags, PE_RE_FG_SYSTEM, PE_RE_SYS_EASY_MODE, 1);
    pe_re_flag_set(&p->flags, PE_RE_FG_STATUS, PE_RE_STAT_EASY_MODE, 1);
    if (mode & PE_RE_MODE_ARRANGE) pe_re_flag_set(&p->flags, PE_RE_FG_SYSTEM, PE_RE_SYS_ARRANGE, 1);
    if (strcmp(s->game->game, "re2")) return;
    /* the kits below are RE2's item numbers */
    if (!(mode & PE_RE_MODE_ARRANGE)) {
        pe_re_give(p, 0x14, 120);                          /* Item_work[3]: handgun bullets */
        for (int i = 0; i < 3; i++) box_add(p, 0x23, 1);   /* Item_boxwork[1-3]: first aid sprays */
        give_hints(s);
        return;
    }
    /* Arrange (STATUS.C): Item_work[0-1] the SMG with 0xFF rounds, endless, in hand; the easy
     * bullets go */
    p->weapons[0] = (PeReOwnedWeapon){0x0F, 0xFF, 0x1B};
    p->equipped_weapon = 0x0F;
    box_add(p, 0x12, 0xFF);                                /* Item_boxwork[0]: the Gatling Gun, 0xFF */
    for (int i = 0; i < 3; i++) box_add(p, 0x23, 1);       /* [1-3]: Easy's first aid sprays */
    box_add(p, 0x11, 0xFF);                                /* [4]: the Rocket Launcher, 0xFF: endless */
    box_add(p, 0x01, 1);                                   /* knife */
    if (s->player) box_add(p, 0x03, 13);                   /* Claire's handgun */
    else box_add(p, 0x02, 18);                             /* Leon's */
    box_add(p, 0x14, 120);
    give_hints(s);
}

int pe_re_session_life_percent(const PeReSession *s, unsigned kind) {
    if (!s || !s->game || strcmp(s->game->game, "re2") ||
        !pe_re_flag(&s->progress.flags, PE_RE_FG_SYSTEM, PE_RE_SYS_EASY_MODE)) return 100;
    /* average easy / normal life of each EMxx Init's SYS_ALT_DATA_SET tables (the US game's) */
    if (kind >= 0x10 && kind <= 0x1F) return 72;           /* EM10: zombies */
    switch (kind) {
    case 0x20: return 74;                                  /* EM20: dog */
    case 0x22: return 84;                                  /* EM22: licker */
    case 0x24: return 118;                                 /* EM24: its US easy table is the higher one */
    case 0x25: return 70;                                  /* EM25: spider */
    case 0x28: return 75;                                  /* EM28: G adult, 450 of 600 */
    case 0x2A: return 78;                                  /* EM2A: Mr. X */
    case 0x2E: return 81;                                  /* EM2E: ivy */
    case 0x30: return 80;                                  /* EM30: G1, 400 of 500 */
    case 0x31: return 86;                                  /* EM31: G2, 600 of 700 */
    case 0x33: return 83;                                  /* EM33: G3, 750 of 900 */
    case 0x34: return 90;                                  /* EM34: 900 of 1000 */
    case 0x36: return 67;                                  /* EM36: G5, 400 of 600 */
    case 0x3A: return 67;                                  /* EM3A: moth, 100 of 150 */
    default: return 100;
    }
}

int pe_re_session_picture_camera(const PeReSession *s) {
    return s->picture_held > 0 ? s->picture_held - 1 : s->camera;
}

int pe_re_session_enter(PeReSession *s, const char *store, uint32_t stage, uint32_t room, int camera, double x,
                        double z, int facing, char *why, size_t n) {
    if (!s->game) { snprintf(why, n, "no session"); return -1; }
    int16_t *w = s->progress.flags.work;                   /* the game's room bookkeeping, as its scripts read it */
    if (s->logic) {                                        /* through a door (GAME.C); a resumed save keeps its own */
        w[PE_RE_WORK_ROOM_OLD] = (int16_t)(s->room + (s->stage + 1) * 256);
        w[PE_RE_WORK_STAGE] = (int16_t)stage, w[PE_RE_WORK_ROOM] = (int16_t)room;
        memset(s->progress.flags.bits[5], 0, 4);          /* Room_flg[0]: each room's own (SCE0.C Sce_work_clr_set) */
    }
    w[PE_RE_WORK_CUT] = (int16_t)camera;
    if (load(s, store, stage, room, why, n)) return -1;
    s->camera = s->run.ran ? s->run.camera : camera;
    s->run.picture_kept = s->picture_held = 0;             /* GAME.C draws the room's cut afresh (Bg_chg_flg 1) */
    pe_re_session_place(s, x, z, facing);
    return 0;
}

void pe_re_door_sound_id(const char *game, const PeImpDoor *d, unsigned wave, char *out, size_t n) {
    snprintf(out, n, "%s:sound/door%02x/wave%02u", game, d->texture < 55 ? (unsigned)d->texture : 0u, wave);
}

int pe_re_session_height(const PeReSession *s) {
    return s->raised && pe_re_floor_of(s->height) == s->floor ? s->height : -1800 * s->floor;
}

int pe_re_floor_of(int y) {
    const int f = (y - PE_RE2_FLOOR_HEIGHT / 2) / -PE_RE2_FLOOR_HEIGHT;
    return f < 0 ? 0 : f > 31 ? 31 : f;
}

int pe_re_facing_of(int game_dir) { return (game_dir - 1024) & 4095; }

int pe_re_session_controls_locked(const PeReSession *s) {
    return s->run.player_dest.moving || s->run.actor_stopped[0] || s->run.held_by ||   /* an arm has her */
           pe_re_flag(&s->progress.flags, PE_RE_FG_STOP, PE_RE_STOP_PAD_LOCK);
}

int pe_re_session_describe_scene(const PeReSession *s, char *out, size_t n) {
    uint32_t size = 0;
    const uint8_t *rdt = s->logic ? pe_imp_logic_section(s->logic, PE_IMP_LOGIC_RDT0, NULL, &size) : NULL;
    size_t used = 0;
    int running = 0;
    if (out && n) used = (size_t)snprintf(out, n, "%s %d-%02X camera %d:", s->game ? s->game->game : "?",
                                          s->stage + 1, (unsigned)s->room, s->camera);
    for (int k = 2; k < PE_RE_TASKS; k++) {                /* 0 and 1 run the room's init and main loop */
        const PeReScdTask *t = &s->run.task[k];
        if (!t->status) continue;
        running++;
        if (out && used < n) {
            const unsigned op = rdt && t->pc < size ? rdt[t->pc] : 0xFFu;
            const int w = snprintf(out + used, n - used, " task %d proc %d at %u (op %02X, work %d);", k, t->proc,
                                   (unsigned)t->pc, op, t->work);
            used = w < 0 ? n : used + (size_t)w;
        }
    }
    if (!running && out && used < n) snprintf(out + used, n - used, " no scene running");
    return running;
}

int pe_re_session_unstick(PeReSession *s, char *report, size_t n) {
    PeReScdRun *r = &s->run;
    int ended = 0;
    pe_re_session_describe_scene(s, report, n);
    for (int k = 2; k < PE_RE_TASKS; k++) {
        PeReScdTask *t = &r->task[k];
        if (!t->status) continue;
        t->status = 0;
        ended++;
    }
    pe_re_flag_set(&s->progress.flags, PE_RE_FG_STOP, PE_RE_STOP_PAD_LOCK, 0);
    pe_re_flag_set(&s->progress.flags, PE_RE_FG_STOP, PE_RE_STOP_EVENTS, 0);
    pe_re_flag_set(&s->progress.flags, PE_RE_FG_STATUS, PE_RE_STAT_CINESCO, 0);
    r->player_dest.moving = 0;
    r->actor_stopped[0] = 0;
    r->arrived[0] = 0;
    r->pl_motion[0] = (PeReSceneMotion){0};
    r->camera_lock = 0;
    return ended;
}

uint32_t pe_re_session_scene_mark(const PeReSession *s) {
    uint32_t mark = 2166136261u;                           /* FNV-1a over the event tasks' state */
    for (int k = 2; k < PE_RE_TASKS; k++) {
        const PeReScdTask *t = &s->run.task[k];
        const uint32_t words[3] = {t->status, (uint32_t)t->proc, t->pc};
        for (int i = 0; i < 3; i++) mark = (mark ^ words[i]) * 16777619u;
    }
    return mark;
}

void pe_re_session_place(PeReSession *s, double x, double z, int facing) {
    s->x = x, s->z = z, s->facing = facing & 4095;
}

/* The first door of room `from` that leads to `stage`, `room`; one that lands in camera 0 is better. */
static int door_into(const PeReSession *s, const char *store, uint32_t from_stage, uint32_t from_room, uint32_t stage,
                     uint32_t room, PeImpDoor *out) {
    char id[PE_IMP_ID_MAX];
    PeImpRoomLogic *l = NULL;
    uint32_t n = 0;
    int found = 0;
    pe_re_logic_id(s->game->game, from_stage, from_room, s->player, id, sizeof id);
    if (pe_imp_catalog_roomlogic(store, id, &l, NULL, 0) || !l) return 0;
    pe_imp_logic_section(l, PE_IMP_LOGIC_DOOR, &n, NULL);
    for (uint32_t i = 0; i < n && found < 2; i++) {
        PeImpDoor d;
        if (pe_imp_logic_door(l, i, &d) || d.room != room ||
            (d.stage == PE_RE_STAGE_HERE ? from_stage : d.stage) != stage) continue;
        if (found && d.camera) continue;
        *out = d, found = d.camera ? 1 : 2;
    }
    free(l);
    return found;
}

int pe_re_session_entrance(const PeReSession *s, const char *store, uint32_t stage, uint32_t room, PeImpDoor *out) {
    int best = 0;
    if (!s->game) return -1;
    for (uint32_t st = 0; st < 7 && best < 2; st++)
        for (uint32_t rm = 0; rm < 32 && best < 2; rm++) {
            PeImpDoor d;
            const int found = st == stage && rm == room ? 0 : door_into(s, store, st, rm, stage, room, &d);
            if (found > best) best = found, *out = d;
        }
    return best ? 0 : -1;
}

/* Through door `d`: locked says why; else the next room, placed as the door says. */
static PeReChange take_door(PeReSession *s, const char *store, const PeImpDoor *d, char *why, size_t n) {
    if (pe_re_door_try(&s->progress, d, s->items, s->said, sizeof s->said) == PE_RE_DOOR_LOCKED) {
        if (d->lock_type != PE_RE_LOCK_OTHER_SIDE) {
            pe_re_session_exe_tables(s);
            pe_re_map_learn_key(s, d->lock_id, d->lock_type);
        }
        return PE_RE_SAID;
    }
    const uint32_t stage = d->stage == PE_RE_STAGE_HERE ? s->stage : d->stage;
    if (!pe_re_session_enter(s, store, stage, d->room, d->camera, d->next_x, d->next_z, pe_re_facing_of(d->next_dir), why, n)) {
        s->floor = pe_re_floor_of(d->next_y);
        s->door = *d;
        s->doors_taken++;
        return PE_RE_ROOM;
    }
    return s->said[0] ? PE_RE_SAID : PE_RE_STAY;
}

static PeReChange say_message(PeReSession *s, const uint8_t data[6]) {
    const uint32_t m = (uint32_t)data[0] | (uint32_t)data[1] << 8;
    return pe_re_message(s->logic, m, s->said, sizeof s->said) ? PE_RE_STAY : PE_RE_SAID;
}

/* Sce_Event checks the event stop flag independently of the pad lock. */
static void start_event(PeReSession *s, const uint8_t data[6], int again) {
    if (pe_re_flag(&s->progress.flags, PE_RE_FG_STOP, PE_RE_STOP_EVENTS)) return;
    const unsigned level = (unsigned)data[0] | (unsigned)data[1] << 8, proc = data[3];
    if (!again && (level < PE_RE_TASKS ? s->run.task[level].status && s->run.task[level].proc == (int)proc
                                       : pe_re_scd_running(&s->run, proc)))
        return;
    pe_re_scd_exec(s->logic, &s->run, level, proc);
    s->events++;
}

static PeReChange take_pickup(PeReSession *s, const PeImpPickup *pk) {
    s->offered = 0;
    if (s->asking && !pe_re_pickup_gone(s->logic, &s->run, &s->progress, pk)) {
        char name[48];
        pe_re_item_name(s->items, pk->item, name, sizeof name);
        if (pk->count > 1 && pk->count < 255) snprintf(s->said, sizeof s->said, "Take the %s (%u)?", name, (unsigned)pk->count);
        else snprintf(s->said, sizeof s->said, "Take the %s?", name);
        s->offer = *pk, s->offered = 1, s->offer_room_loads = s->room_loads;
        return PE_RE_OFFER;
    }
    if (!pe_re_take_equipment_or_item(&s->progress, s->logic, pk, s->items, s->said, sizeof s->said,
                                      s->game->game, s->pickup_weapon, s->pickup_ammo))
        pe_re_scd_take_item(&s->run, pk->zone.id, pk->model);
    return PE_RE_SAID;
}

PeReChange pe_re_session_take_offered(PeReSession *s) {
    const PeImpPickup want = s->offer;
    PeReZoneHit hit;
    PeImpPickup pk;
    const int asked = s->offered && s->game && s->logic && s->offer_room_loads == s->room_loads;
    s->offered = 0;
    s->said[0] = 0;
    if (!asked || pe_re_zone_by_id(s->logic, &s->run, &s->progress, want.zone.id, &hit) || hit.from != PE_RE_FROM_PICKUP ||
        pe_imp_logic_pickup(s->logic, hit.index, &pk) || pk.item != want.item || pk.count != want.count || pk.flag != want.flag ||
        pe_re_pickup_gone(s->logic, &s->run, &s->progress, &pk)) return PE_RE_STAY;
    s->asking = 0;
    return take_pickup(s, &pk);
}

/* RE2 SCE_AT.C aotHikidashiCheck / sceAotHikidashi (kind 13: locked desk drawers in 1-0E, 1-13, 1-15, 2-01).
 * data[0..1] = Key_flg bit, data[2..3] = item AOT id inside the drawer, data[4..5] = closeup camera cut. */
#define RE2_SMALL_KEY 0x1Fu
static PeReChange take_drawer(PeReSession *s, const uint8_t data[6]) {
    const unsigned key_bit = ((unsigned)data[0] | (unsigned)data[1] << 8) & 0x3Fu;
    const uint8_t item_aot = (uint8_t)((unsigned)data[2] | (unsigned)data[3] << 8);
    if (!pe_re_flag(&s->progress.flags, PE_RE_FG_KEY, key_bit)) {
        const int has_lockpick = s->game && !strcmp(s->game->game, "re2") && s->player == 1;
        if (!has_lockpick && !pe_re_has(&s->progress, RE2_SMALL_KEY)) {
            snprintf(s->said, sizeof s->said, "The drawer is locked.");
            return PE_RE_SAID;
        }
        pe_re_flag_set(&s->progress.flags, PE_RE_FG_KEY, key_bit, 1);
        if (!has_lockpick) pe_re_lose(&s->progress, RE2_SMALL_KEY, 1);
    }
    PeReZoneHit item_hit;
    PeImpPickup pk;
    if (!pe_re_zone_by_id(s->logic, &s->run, &s->progress, item_aot, &item_hit) &&
        item_hit.from == PE_RE_FROM_PICKUP && !pe_imp_logic_pickup(s->logic, item_hit.index, &pk)) {
        return take_pickup(s, &pk);
    }
    snprintf(s->said, sizeof s->said, "There is nothing more inside.");
    return PE_RE_SAID;
}

/* ---- RE2 OM.C Om_move / Oma_ck_hit / Sca_ck_hit_om / Oma_on_om (pushable & solid room objects) ---- */
#define RE2_OM_ENABLED 0x0001u
#define RE2_OM_NO_COLLISION 0x0002u
#define RE2_OM_PLAYER_PUSH 0x0080u
#define RE2_OM_MO 0x0200u
#define RE2_OM_BOX 2
#define RE2_PL_AT_W 352
#define RE2_PL_AT_H 900
#define RE2_SCA_OM 0x4000u
#define RE2_SCA_HIT_SOLID 0x01u
#define RE2_SCA_HIT_DROP 0x04u

static int om_outside(int32_t ofs, int32_t half) {
    return (uint32_t)(ofs + half) > (uint32_t)(half * 2);
}

static void om_box(const int16_t *w, int32_t *cx, int32_t *cy, int32_t *cz,
                   int32_t *hw, int32_t *hh, int32_t *hd) {
    const int rot90 = ((uint16_t)w[PE_RE_MEMBER_CDIR_Y] & 0x400u) != 0;
    const int32_t ox = rot90 ? w[PE_RE2_MEMBER_OFS_Z] : w[PE_RE2_MEMBER_OFS_X];
    const int32_t oz = rot90 ? w[PE_RE2_MEMBER_OFS_X] : w[PE_RE2_MEMBER_OFS_Z];
    *hw = rot90 ? (uint16_t)w[PE_RE2_MEMBER_AT_D] : (uint16_t)w[PE_RE2_MEMBER_AT_W];
    *hd = rot90 ? (uint16_t)w[PE_RE2_MEMBER_AT_W] : (uint16_t)w[PE_RE2_MEMBER_AT_D];
    *hh = (uint16_t)w[PE_RE2_MEMBER_AT_H];
    *cx = w[PE_RE_MEMBER_POS_X] + ox;
    *cy = w[PE_RE_MEMBER_POS_Y] + w[PE_RE2_MEMBER_OFS_Y];
    *cz = w[PE_RE_MEMBER_POS_Z] + oz;
}

/* Sca_ck_hit_om: checks an object's XZ footprint against room SCA areas carrying SCA_OM (0x4000). */
static unsigned om_sca_hit(const PeRe2RoomCollision *walls, const int16_t *w) {
    if (!walls || ((uint16_t)w[0] & 0x0008u)) return 0;
    int32_t cx, cy, cz, hw, hh, hd;
    om_box(w, &cx, &cy, &cz, &hw, &hh, &hd);
    if (hw <= 0 && hd <= 0) return 0;
    const int floor = w[PE_RE_MEMBER_NFLOOR];
    const uint32_t fbit = (floor >= 0 && floor < 32) ? (1u << (unsigned)floor) : 0u;
    unsigned flags = 0;
    for (unsigned i = 0; i < walls->count; i++) {
        const PeRe2Collider *c = &walls->entries[i];
        if (!(c->id & RE2_SCA_OM)) continue;
        if (!(c->floors & fbit)) continue;
        if (cx + hw <= c->x0 || cx - hw >= c->x1) continue;
        if (cz + hd <= c->z0 || cz - hd >= c->z1) continue;
        if (c->shape == 10) flags |= RE2_SCA_HIT_DROP;
        else flags |= RE2_SCA_HIT_SOLID;
    }
    return flags;
}

static int om_overlap_om(const int16_t *a, const int16_t *b) {
    if ((((uint16_t)a[0] | (uint16_t)b[0]) & 0x0040u) != 0) return 0;
    if (((uint16_t)a[0] & RE2_OM_NO_COLLISION) || ((uint16_t)b[0] & RE2_OM_NO_COLLISION)) return 0;
    int32_t ax, ay, az, aw, ah, ad, bx, by, bz, bw, bh, bd;
    om_box(a, &ax, &ay, &az, &aw, &ah, &ad);
    om_box(b, &bx, &by, &bz, &bw, &bh, &bd);
    if ((aw <= 0 && ad <= 0) || (bw <= 0 && bd <= 0)) return 0;
    if (om_outside(bx - ax, aw + bw)) return 0;
    if (om_outside(bz - az, ad + bd)) return 0;
    if (om_outside(by - ay, ah + bh)) return 0;
    return 1;
}

/* Oma_ck_hit between actor (px, py, pz, prev_x, prev_z, actor_w, actor_h) and room object w.
 * mode: 0 = push actor out, 1 = push object out, 2 = hit test only. Returns 1 on overlap. */
static int om_actor_hit(double *px, int32_t py, double *pz, double old_x, double old_z,
                        int32_t actor_w, int32_t actor_h, int16_t *w, int mode) {
    if (((uint16_t)w[0] & RE2_OM_NO_COLLISION) != 0) return 0;
    int32_t ox, oy, oz, ow, oh, od;
    om_box(w, &ox, &oy, &oz, &ow, &oh, &od);
    if (ow <= 0 && od <= 0) return 0;
    const int32_t ex = (int32_t)lround(*px), ez = (int32_t)lround(*pz);
    const int32_t dx = ox - ex, dz = oz - ez, dy = oy - py;
    int32_t wx = actor_w + ow, wz = actor_w + od;
    const int32_t wy = actor_h + oh;
    if (om_outside(dx, wx) || om_outside(dz, wz)) return 0;
    if ((uint32_t)(dy + wy) >= (uint32_t)(wy * 2)) return 0;
    if (mode == 2) return 1;

    const int32_t oex = (int32_t)lround(old_x), oez = (int32_t)lround(old_z);
    if (om_outside(ox - oex, wx)) {
        wx++;
        const int32_t dd = ex - oex;
        if (mode == 1) {
            const int32_t push = ex + (dd < 0 ? -wx : wx) - ox;
            w[PE_RE_MEMBER_POS_X] = (int16_t)(w[PE_RE_MEMBER_POS_X] + push);
        } else {
            const int32_t push = ox + (dd < 0 ? wx : -wx) - ex;
            *px += push;
        }
    } else if (om_outside(oz - oez, wz)) {
        wz++;
        const int32_t dd = ez - oez;
        if (mode == 1) {
            const int32_t push = ez + (dd < 0 ? -wz : wz) - oz;
            w[PE_RE_MEMBER_POS_Z] = (int16_t)(w[PE_RE_MEMBER_POS_Z] + push);
        } else {
            const int32_t push = oz + (dd < 0 ? wz : -wz) - ez;
            *pz += push;
        }
    } else if (llabs((int64_t)dx * wz) > llabs((int64_t)dz * wx)) {
        wx++;
        if (mode == 1) {
            const int32_t push = ex + (dx < 0 ? -wx : wx) - ox;
            w[PE_RE_MEMBER_POS_X] = (int16_t)(w[PE_RE_MEMBER_POS_X] + push);
        } else {
            const int32_t push = ox + (dx < 0 ? wx : -wx) - ex;
            *px += push;
        }
    } else {
        wz++;
        if (mode == 1) {
            const int32_t push = ez + (dz < 0 ? -wz : wz) - oz;
            w[PE_RE_MEMBER_POS_Z] = (int16_t)(w[PE_RE_MEMBER_POS_Z] + push);
        } else {
            const int32_t push = oz + (dz < 0 ? wz : -wz) - ez;
            *pz += push;
        }
    }
    return 1;
}

/* Advance falling OM_BOX crates (3-06 sewer bridge / 6-03 lab) until they settle one floor below. */
static void step_falling_boxes(PeReSession *s) {
    if (pe_re_flag(&s->progress.flags, PE_RE_FG_STOP, PE_RE_STOP_OM)) return;
    for (int n = 0; n < 32; n++) {
        int16_t *w = s->run.works[18 + n];
        if (!((uint16_t)w[0] & RE2_OM_ENABLED) || w[PE_RE_MEMBER_ID] != RE2_OM_BOX) continue;
        int16_t r0 = w[PE_RE_MEMBER_ROUTINE0];
        if (r0 == 0) continue;
        if (r0 == 1) {
            s->run.om_fall_dir_sum[n] = 0;
            s->run.om_fall_spd[n] = 0;
            w[PE_RE_MEMBER_ROUTINE0] = 2;
            r0 = 2;
        }
        if (r0 == 2) {
            w[PE_RE_MEMBER_POS_X] = (int16_t)(w[PE_RE_MEMBER_POS_X] + 13 * s->run.om_fall_dx[n]);
            w[PE_RE_MEMBER_POS_Z] = (int16_t)(w[PE_RE_MEMBER_POS_Z] + 13 * s->run.om_fall_dz[n]);
            if (s->run.om_fall_dir_sum[n] < 1024) {
                s->run.om_fall_dir_sum[n] = (int16_t)(s->run.om_fall_dir_sum[n] + 64);
            } else {
                s->run.om_fall_spd[n] = (int16_t)(s->run.om_fall_spd[n] + 32);
                w[PE_RE_MEMBER_POS_Y] = (int16_t)(w[PE_RE_MEMBER_POS_Y] + s->run.om_fall_spd[n]);
                const int16_t target_y = (int16_t)(-1800 * (w[PE_RE_MEMBER_NFLOOR] - 1));
                if (w[PE_RE_MEMBER_POS_Y] >= target_y) {
                    w[PE_RE_MEMBER_POS_Y] = target_y;
                    w[PE_RE_MEMBER_NFLOOR] = (int16_t)(w[PE_RE_MEMBER_POS_Y] / -1800);
                    w[PE_RE_MEMBER_ROUTINE0] = 0;
                    w[0] = (int16_t)((uint16_t)w[0] & ~RE2_OM_PLAYER_PUSH);
                }
            }
        }
    }
}

/* OM.C Om_move: solid object collision + pushable statues/crates against walls & other objects. */
static void step_objects(PeReSession *s, double old_x, double old_z) {
    if (pe_re_session_controls_locked(s)) return;
    if (pe_re_flag(&s->progress.flags, PE_RE_FG_STOP, PE_RE_STOP_OM)) return;
    pe_re_flag_set(&s->progress.flags, PE_RE_FG_STATUS, PE_RE_STAT_OM_MOVE, 0);

    const PeRe2RoomCollision *walls = s->collision ? s->collision() : NULL;
    const int walking = (fabs(s->x - old_x) > 0.5 || fabs(s->z - old_z) > 0.5);
    const int32_t py = -1800 * s->floor - RE2_PL_AT_H;
    const double start_x = s->x, start_z = s->z;
    int hit_cnt = 0, hit_idx = -1;

    for (int n = 0; n < 32; n++) {
        int16_t *w = s->run.works[18 + n];
        const uint16_t be = (uint16_t)w[0];
        if (!(be & RE2_OM_ENABLED)) { s->run.om_push_cnt[n] = 0; continue; }
        w[PE_RE_MEMBER_NFLOOR] = (int16_t)(w[PE_RE_MEMBER_POS_Y] / -1800);
        if (!walking) s->run.om_push_cnt[n] = 0;

        if (be & RE2_OM_MO) {
            om_actor_hit(&s->x, py, &s->z, old_x, old_z, RE2_PL_AT_W, RE2_PL_AT_H, w, 1);
        } else if (om_actor_hit(&s->x, py, &s->z, old_x, old_z, RE2_PL_AT_W, RE2_PL_AT_H, w, 2)) {
            hit_cnt++;
            if (w[PE_RE_MEMBER_NFLOOR] == s->floor) hit_idx = n;
        } else {
            s->run.om_push_cnt[n] = 0;
        }

        if (w[PE_RE_MEMBER_ID] == RE2_OM_BOX && w[PE_RE_MEMBER_ROUTINE0] == 0 &&
            (om_sca_hit(walls, w) & RE2_SCA_HIT_DROP)) {
            const int32_t dx = w[PE_RE_MEMBER_POS_X] - (int32_t)lround(s->x);
            const int32_t dz = w[PE_RE_MEMBER_POS_Z] - (int32_t)lround(s->z);
            if (abs(dx) < 900) {
                s->run.om_fall_dx[n] = 0;
                s->run.om_fall_dz[n] = dz < 0 ? -1 : 1;
            } else {
                s->run.om_fall_dx[n] = dx < 0 ? -1 : 1;
                s->run.om_fall_dz[n] = 0;
            }
            w[PE_RE_MEMBER_ROUTINE0] = 1;
        }
    }

    if (hit_cnt == 1 && hit_idx >= 0 && walking) {
        int16_t *w = s->run.works[18 + hit_idx];
        const uint16_t be = (uint16_t)w[0];
        if (!(be & RE2_OM_NO_COLLISION) && (be & RE2_OM_PLAYER_PUSH)) {
            const int16_t bak_x = w[PE_RE_MEMBER_POS_X], bak_z = w[PE_RE_MEMBER_POS_Z];
            if (++s->run.om_push_cnt[hit_idx] > 5) {
                om_actor_hit(&s->x, py, &s->z, old_x, old_z, RE2_PL_AT_W, RE2_PL_AT_H, w, 1);
                int blocked = (om_sca_hit(walls, w) & RE2_SCA_HIT_SOLID) != 0;
                if (!blocked) {
                    for (int m = 0; m < 32 && !blocked; m++) {
                        if (m == hit_idx) continue;
                        const int16_t *w2 = s->run.works[18 + m];
                        if (((uint16_t)w2[0] & RE2_OM_ENABLED) && om_overlap_om(w2, w)) blocked = 1;
                    }
                }
                if (!blocked) {
                    for (int e = 2; e < 18 && !blocked; e++) {
                        const int16_t *em = s->run.works[e];
                        if (!em[0]) continue;
                        double ex = em[PE_RE_MEMBER_POS_X], ez = em[PE_RE_MEMBER_POS_Z];
                        const int32_t ey = em[PE_RE_MEMBER_POS_Y] - RE2_PL_AT_H;
                        if (om_actor_hit(&ex, ey, &ez, ex, ez, RE2_PL_AT_W, RE2_PL_AT_H, w, 2)) blocked = 1;
                    }
                }
                if (!blocked) {
                    pe_re_flag_set(&s->progress.flags, PE_RE_FG_STATUS, PE_RE_STAT_OM_MOVE, 1);
                    if (s->run.om_push_cnt[hit_idx] != 6) {
                        s->run.om_push_cnt[hit_idx] = 7;
                        goto resolve_solid;
                    }
                } else {
                    s->run.om_push_cnt[hit_idx] = 0;
                }
            }
            w[PE_RE_MEMBER_POS_X] = bak_x;
            w[PE_RE_MEMBER_POS_Z] = bak_z;
        }
    }

resolve_solid:
    for (int n = 0; n < 32; n++) {
        int16_t *w = s->run.works[18 + n];
        if (!((uint16_t)w[0] & RE2_OM_ENABLED)) continue;
        om_actor_hit(&s->x, py, &s->z, old_x, old_z, RE2_PL_AT_W, RE2_PL_AT_H, w, 0);
    }
    if (fabs(s->x - start_x) > 0.5 || fabs(s->z - start_z) > 0.5) s->moved = 1;
}

/* With no host to say how long a hurt lasts: about as long as RE2's own hit clips play. */
#define PE_RE_HURT_FRAMES 30

static int16_t zone_word(const uint8_t *d) { return (int16_t)(d[0] | d[1] << 8); }

/* Sce_Damage: once while she isn't hurt already, and not on the frame after a hurt ended; she loses the
 * zone's amount, the host plays its hit and pushes her away from the zone's middle. */
static void zone_hurt(PeReSession *s, const PeReZoneHit *h) {
    if (s->hurt_left > 0) return;
    if (s->hurt_skip) { s->hurt_skip = 0; return; }
    const int amount = (uint16_t)zone_word(h->data + 2), kind = (uint16_t)zone_word(h->data);
    const double dx = s->x - h->centre_x, dz = s->z - h->centre_z;
    const int heading = dx == 0.0 && dz == 0.0 ? s->facing
                        : (int)lround(atan2(-dx, -dz) * (2048.0 / acos(-1.0))) & 4095;
    int frames = s->zone_hurt ? s->zone_hurt(amount, kind, heading) : 0;
    if (frames <= 0) {
        for (int i = 0; i < amount && s->lose_life; i++) s->lose_life();
        frames = PE_RE_HURT_FRAMES;
    }
    s->hurt_left = frames, s->zone_hurts++;
    pe_re_scd_vibrate(&s->run, 0, 4, 1);                  /* Sce_Damage's two pad requests */
    pe_re_scd_vibrate(&s->run, 1, 10, 0x96);
}

/* What a zone does, by its kind (SCE_AT.C's handlers). */
static PeReChange zone_act(PeReSession *s, const char *store, const PeReZoneHit *h, int examine, char *why, size_t n) {
    s->zone = *h;
    switch (h->sce) {
    case PE_RE_ZONE_DOOR: {
        PeImpDoor d;
        if (h->from != PE_RE_FROM_DOOR || pe_imp_logic_door(s->logic, h->index, &d)) return PE_RE_STAY;
        return take_door(s, store, &d, why, n);
    }
    case PE_RE_ZONE_ITEM: {
        PeImpPickup pk;
        if (h->from != PE_RE_FROM_PICKUP || pe_imp_logic_pickup(s->logic, h->index, &pk)) return PE_RE_STAY;
        return take_pickup(s, &pk);
    }
    case PE_RE_ZONE_MESSAGE: return say_message(s, h->data);
    case PE_RE_ZONE_EVENT: start_event(s, h->data, examine); return PE_RE_STAY;
    case PE_RE_ZONE_FLAG:                                  /* Sce_Flg_chg: group, bit, on/off */
        pe_re_flag_set(&s->progress.flags, (unsigned)h->data[0] | (unsigned)h->data[1] << 8,
                       ((unsigned)h->data[2] | (unsigned)h->data[3] << 8) & 0xFF, h->data[4] | h->data[5]);
        return PE_RE_STAY;
    case PE_RE_ZONE_SAVE:                                  /* Sce_Save: Save_area from the zone's first byte */
        s->progress.save_area = h->data[0];
        return PE_RE_ZONE;
    case PE_RE_ZONE_ITEMBOX: case PE_RE_ZONE_STATUS: case PE_RE_ZONE_WINDOWS:
        /* for the mod: a typewriter, an item box, the pocket, a computer (pe_re_session_computer) */
        return PE_RE_ZONE;
    case PE_RE_ZONE_WATER:                                 /* Sce_Water: the player's water surface */
        s->run.player_water = (int16_t)(h->data[0] | h->data[1] << 8);
        return PE_RE_STAY;
    case PE_RE_ZONE_DRAWER:                                /* aotHikidashiCheck: locked desk drawers */
        return take_drawer(s, h->data);
    case PE_RE_ZONE_MOVE:                                  /* Sce_Move: carried by its x, y, z each frame */
        s->x += zone_word(h->data), s->z += zone_word(h->data + 4);
        s->moved = 1, s->zone_moves++;
        return PE_RE_STAY;
    case PE_RE_ZONE_DAMAGE:
        zone_hurt(s, h);
        return PE_RE_STAY;
    default: return PE_RE_STAY;                            /* kind 0 is looked on in the check; no others */
    }
}

PeReChange pe_re_session_step(PeReSession *s, const char *store, double x, double z, int action, char *why, size_t n) {
    PeImpDoor d;
    PeImpPickup pk;
    PeReZoneHit hits[16];
    if (!s->game || !s->logic) return PE_RE_STAY;
    if (s->hurt_left > 0 && --s->hurt_left == 0) s->hurt_skip = 1;   /* her hit clip ended (pl_dm*'s last step) */
    const double old_x = s->x, old_z = s->z;
    s->x = x, s->z = z;
    step_objects(s, old_x, old_z);
    x = s->x, z = s->z;
    if (!strcmp(s->game->game, "re2")) {                   /* Map_o_flg: this floor's map can be turned to (St_room_set) */
        const int bit = pe_re2_map_bit(s->stage, s->room);
        pe_re_flag_set(&s->progress.flags, PE_RE_FG_MAP_OPENED, (unsigned)pe_re_map_page(s), 1);
        if (bit >= 0) pe_re2_room_left_set(&s->progress.flags, (unsigned)bit, pe_re_pickups_left(s->logic, &s->run, &s->progress) > 0);
    }
    /* locked (a scene walks her, or holds the pad): no examine, but the zones that need no button still
     * count, as GAME.C runs Sce_at every frame whatever the scene (6-01's lift walks her into its door) */
    if (pe_re_session_controls_locked(s)) goto every_frame;
    if (action) {
        s->said[0] = 0;
        /* an examine: the game's own check (the point in front, or underfoot, by the zone's bits) */
        if (pe_re_zone_check(s->logic, &s->run, &s->progress, x, z, s->facing, s->floor, 1, s->progress.flags.work,
                             hits, 1) == 1) {
            s->at_zone = hits[0].id;                          /* At_sce_no: the zone she set off */
            s->asking = s->confirm_pickups;
            const PeReChange c = zone_act(s, store, &hits[0], 1, why, n);
            s->asking = 0;
            if (c != PE_RE_STAY || s->said[0]) return c;
            if (hits[0].sce == PE_RE_ZONE_EVENT || hits[0].sce == PE_RE_ZONE_FLAG) goto every_frame;   /* then the same */
        }                                                  /* frame's underfoot zones (Sce_at), before its event runs */
        /* else, more forgiving than the game: a door, pickup or message zone she stands in */
        if (pe_re_door_at(s->logic, &s->run, x, z, &d) >= 0) return take_door(s, store, &d, why, n);
        if (pe_re_pickup_at(s->logic, &s->run, &s->progress, x, z, &pk) >= 0) {
            s->asking = s->confirm_pickups;
            const PeReChange c = take_pickup(s, &pk);
            s->asking = 0;
            return c;
        }
        const int message = pe_re_message_at(s->logic, &s->run, x, z);
        if (message >= 0 && !pe_re_message(s->logic, (uint32_t)message, s->said, sizeof s->said)) return PE_RE_SAID;
    }
every_frame:;                                              /* every frame: the zones that don't wait for an examine */
    s->run.player_water = 0;                               /* Sce_at clears G.Player.Water before the check */
    const int nh = pe_re_zone_check(s->logic, &s->run, &s->progress, x, z, s->facing, s->floor, 0,
                                    s->progress.flags.work, hits, 16);
    if (nh > 0) s->at_zone = hits[nh - 1].id;              /* the last one handled, as Sce_at_check leaves it */
    int message_zone = -1;
    for (int i = 0; i < nh; i++) {
        if (hits[i].sce == PE_RE_ZONE_MESSAGE) {           /* once each time she walks into it */
            message_zone = hits[i].id;
            if (s->auto_message == hits[i].id || (s->talking && s->talking())) continue;
            s->auto_message = hits[i].id;
            if (say_message(s, hits[i].data) == PE_RE_SAID) return PE_RE_SAID;
            continue;
        }
        if (hits[i].sce == PE_RE_ZONE_ITEM || hits[i].sce == PE_RE_ZONE_SAVE || hits[i].sce == PE_RE_ZONE_ITEMBOX ||
            hits[i].sce == PE_RE_ZONE_STATUS || hits[i].sce == PE_RE_ZONE_WINDOWS)
            continue;                                      /* those only ever answer an examine */
        const PeReChange c = zone_act(s, store, &hits[i], 0, why, n);
        if (c != PE_RE_STAY) return c;
    }
    if (message_zone < 0) s->auto_message = -1;
camera:
    if (s->run.ran && s->run.camera_lock) return PE_RE_STAY;   /* the scripts hold the camera */
    if (pe_re_scd_cut_stale(&s->run, s->camera)) return PE_RE_STAY;   /* Cut_replace left it no switch zones */
    /* cut_replace swapped cameras in the switch zones: from the zones' own number for this camera, and
     * the camera their target now names (SCE1.C Cut_replace rewrites each zone's Fcut and Tcut) */
    const PeReScdRun *r = &s->run;
    const int from = r->cut_swapped && s->camera >= 0 && s->camera < 256 ? r->cut_from[s->camera] : s->camera;
    int camera = pe_re_camera_at_run(s->logic, s->run.ran ? &s->run : NULL, from, s->floor, x, z);
    if (camera == from) camera = s->camera;
    else if (r->cut_swapped && camera >= 0 && camera < 256) camera = r->cut_to[camera];
    if (camera == s->camera) return PE_RE_STAY;
    s->camera = camera;
    s->run.picture_kept = s->picture_held = 0;             /* Cut_check: Next_cut_no moves, Bg_draw follows */
    return PE_RE_CAMERA;
}

/* RE2's partner is enemy code, not room script: in scenario B Sherry collapses in 5-05 (its scene sets
 * Common 0x6D; "She's unconscious...") and lies there, placed as type 0x4F, until Claire comes back
 * for her (Common 0x78). No script clears STAT_SUB_PLAYER (status bit 3) for that, and the lab's lift
 * (6-01) won't run while it's set, so it's kept off here for that stretch. (Inferred from the scripts:
 * the 0x4F enemy's code isn't in the bio2-ds sources read.) */
#define RE2_COMMON 4                                       /* Common_flg's group */
static void re2_partner(PeReSession *s) {
    PeReFlags *f = &s->progress.flags;
    if (!s->game || strcmp(s->game->game, "re2") || !pe_re_flag(f, PE_RE_FG_STATUS, 1)) return;
    if (pe_re_flag(f, RE2_COMMON, 0x6D) && !pe_re_flag(f, RE2_COMMON, 0x78)) pe_re_flag_set(f, PE_RE_FG_STATUS, 3, 0);
}

/* SPL.C Spl_Init's Atd[0] width by Id - 0x40: how close the partner may come to a wall (Sca_ck_em) */
static const uint16_t k_spl_width[28] = {500, 350, 500, 350, 86, 250, 86, 350, 450, 350, 450, 350, 0, 0,
                                          0, 250, 450, 350, 450, 350, 450, 350, 450, 350, 450, 350, 450, 450};

/* The following partner's step (pe_re_scd_partner_follow), slid along the room's walls as the player is. */
static void partner_follow(PeReSession *s) {
    int16_t *w = s->run.works[1];
    if (!w[0]) return;
    const int water = s->logic ? pe_re_zone_water(s->logic, &s->run, w[PE_RE_MEMBER_POS_X], w[PE_RE_MEMBER_POS_Z]) : 0;
    double dx, dz;
    if (!pe_re_scd_partner_follow(s->logic, &s->run, &s->progress.flags, water, &dx, &dz) || (!dx && !dz)) return;
    double x = w[PE_RE_MEMBER_POS_X], z = w[PE_RE_MEMBER_POS_Z];
    const PeRe2RoomCollision *walls = s->collision ? s->collision() : NULL;
    const unsigned id = (uint16_t)w[PE_RE_MEMBER_ID];
    const double radius = id >= 0x40 && id < 0x40 + 28 && k_spl_width[id - 0x40] ? k_spl_width[id - 0x40] : 350;
    if (walls) pe_imp_re2_slide_on(walls, (unsigned)w[PE_RE_MEMBER_NFLOOR], &x, &z, dx, dz, radius);
    else x += dx, z += dz;
    if (x < INT16_MIN || x > INT16_MAX || z < INT16_MIN || z > INT16_MAX) return;
    w[PE_RE_MEMBER_POS_X] = (int16_t)lround(x), w[PE_RE_MEMBER_POS_Z] = (int16_t)lround(z);
}

/* Script coordinates are authoritative: these paths may cross room collision
 * that the scene is about to toggle. Keep fractional progress until arrival. */
static void step_player_destination(PeReSession *s) {
    PeReScdRun *r = &s->run;
    if (!r->player_dest.moving || r->actor_stopped[0]) return;
    int facing = s->cdir_y;
    r->player_dest.x = r->works[0][PE_RE_MEMBER_DEST_X];
    r->player_dest.z = r->works[0][PE_RE_MEMBER_DEST_Z];
    if (pe_re_actor_destination_step(&r->player_dest, &s->x, &s->z, &facing)) {
        r->player_dest.moving = 0;
        r->arrived[0] = r->player_dest.arrival;
    }
    s->cdir_y = (int16_t)facing;
    s->facing = pe_re_facing_of(facing);
    s->moved = 1;
}

int pe_re_session_effect_start(PeReSession *s, uint32_t bit, uint32_t dir, const int16_t pos[3]) {
    if (!s->game || !s->logic) return -1;
    const PeReScdHost host = host_of(s);
    return pe_re_scd_effect_start(s->logic, &s->progress.flags, &host, &s->run, bit, dir, pos) < 0 ? -1 : 0;
}

void pe_re_session_effects_step(PeReSession *s) {
    if (!s->game || !s->logic) return;
    const PeReScdHost host = host_of(s);
    pe_re_scd_effects_step(s->logic, &s->progress.flags, &host, &s->run);
}

PeReChange pe_re_session_tick(PeReSession *s) {
    if (!s->game || !s->logic) return PE_RE_STAY;
    re2_partner(s);
    const PeReScdHost host = host_of(s);
    if (s->run.camera != s->camera) s->run.cut_stale = 0;   /* moved on elsewhere: its zones are searched again */
    s->run.camera = s->camera;
    int height;                                   /* hers before the scripts run */
    s->progress.flags.work[PE_RE_WORK_CUT] = (int16_t)s->camera;   /* Cut_no: the camera now (the scripts test it) */
    {   /* the player's fields, as the scripts read them (RE2's facing: 0 faces +x) */
        int16_t *me = s->run.works[0];
        if (s->player_id) me[PE_RE_MEMBER_ID] = s->player_id;
        s->run.player_row = (uint8_t)((s->player_id ? s->player_id : s->player) + 0x10);   /* SPL_TBL.H rows: Id + 0x10 */
        const int16_t px = (int16_t)lround(s->x), pz = (int16_t)lround(s->z);
        s->run.player_walking = me[0] && (me[PE_RE_MEMBER_POS_X] != px || me[PE_RE_MEMBER_POS_Z] != pz);
        me[0] = 1, me[PE_RE_MEMBER_POS_X] = px, me[PE_RE_MEMBER_POS_Z] = pz;
        /* walked off by herself: the ground's height again (a script's own move can be nudged clear of a wall) */
        if (s->run.player_walking && !s->put) s->raised = 0;
        height = pe_re_session_height(s);
        me[PE_RE_MEMBER_POS_Y] = (int16_t)height, me[PE_RE_MEMBER_NFLOOR] = (int16_t)s->floor;
        if (pe_re_facing_of(s->cdir_y) != s->facing) s->cdir_y = (int16_t)((s->facing + 1024) & 4095);
        me[PE_RE_MEMBER_CDIR_Y] = s->cdir_y;              /* the game's Cdir_y isn't wrapped */
        me[PE_RE_MEMBER_AT_SCE_NO] = (int16_t)s->at_zone;   /* last frame's zone hit, then cleared (Sce_work_clr_at) */
        s->at_zone = 255;
        s->run.player_set = 0;
    }
    partner_follow(s);
    /* a message Message_on put up has been handed on (run.message back to -1) and is no longer showing */
    if (s->run.stop_held && s->run.message < 0 && !s->run.asking && !(s->talking && s->talking()))
        pe_re_scd_message_closed(&s->progress.flags, &s->run);
    pe_re_scd_tick(s->logic, &s->progress.flags, &host, &s->run);
    if (s->run.player_set) {                               /* a script put her somewhere */
        const int16_t *me = s->run.works[0];
        s->x = me[PE_RE_MEMBER_POS_X], s->z = me[PE_RE_MEMBER_POS_Z];
        s->floor = pe_re_floor_of(me[PE_RE_MEMBER_POS_Y]);   /* pos_set sets her height too: a lift's other floor */
        /* Add_speed carries her a little a frame (6-05's lift): kept, or she'd never leave her floor */
        if (me[PE_RE_MEMBER_POS_Y] != height) s->raised = 1, s->height = me[PE_RE_MEMBER_POS_Y];
        s->facing = pe_re_facing_of(me[PE_RE_MEMBER_CDIR_Y]);
        s->cdir_y = me[PE_RE_MEMBER_CDIR_Y];
        s->moved = 1;
    }
    step_player_destination(s);
    s->put = s->moved;
    step_falling_boxes(s);
    /* Sce_at (SCE_AT.C) after the moves: the enemies' zones (bit 0x02), then the partner's (0x08). Their
     * floors from their height; the partner's height isn't kept here, and she follows, so it's the player's. */
    for (int w = 1; w < 18; w++) {
        const int16_t *e = s->run.works[w];
        if (!e[0]) continue;
        pe_re_zone_check_actor(s->logic, &s->run, &s->progress, e[PE_RE_MEMBER_POS_X], e[PE_RE_MEMBER_POS_Z],
                               pe_re_facing_of(e[PE_RE_MEMBER_CDIR_Y]), w == 1 ? s->floor : pe_re_floor_of(e[PE_RE_MEMBER_POS_Y]),
                               w == 1 ? PE_RE_SAT_PARTNER : PE_RE_SAT_ENEMY, s->progress.flags.work);
    }
    /* Sce_at for active room objects (Ob_model[0..31], bit 0x04): updates At_sce_no and fires object-triggered
     * EVENT / FLAG zones (e.g. statue pressure plates in 1-0C and crate switches in 6-03). Their hits keep to
     * the object's own At_sce_no and leave the player's F_atari / U_atari alone: RE2's Sce_at_check writes
     * those for every entity, but here the objects are tested after the player's own zones each frame, and
     * 3-0A's two floats sit in its water zone (7) all the time, so the room's scripts only ever saw 7 there
     * and Claire's lift (zone 0, to 4-00) never went; both Claire routes ended in 3-0A. */
    for (int w = 18; w < 50; w++) {
        int16_t *om = s->run.works[w];
        if (!((uint16_t)om[0] & RE2_OM_ENABLED)) continue;
        PeReZoneHit ohits[8];
        const int noh = pe_re_zone_check_object(s->logic, &s->run, &s->progress,
                                                om[PE_RE_MEMBER_POS_X], om[PE_RE_MEMBER_POS_Z],
                                                pe_re_facing_of(om[PE_RE_MEMBER_CDIR_Y]),
                                                om[PE_RE_MEMBER_NFLOOR], NULL, ohits, 8);
        for (int i = 0; i < noh; i++) {
            om[PE_RE_MEMBER_AT_SCE_NO] = ohits[i].id;
            if (ohits[i].sce == PE_RE_ZONE_EVENT || ohits[i].sce == PE_RE_ZONE_FLAG) {
                char why[8];
                zone_act(s, s->store, &ohits[i], 0, why, sizeof why);
            }
        }
    }
    pe_re_scd_aot_stops_release(&s->progress.flags, &s->run);   /* the door or save below takes over */
    for (int i = 0; i < s->run.naot_on; i++) {             /* aot_on: a zone set off by its script */
        PeReZoneHit h;
        if (pe_re_zone_by_id(s->logic, &s->run, &s->progress, s->run.aot_on[i], &h)) continue;
        char why[8];
        const PeReChange c = zone_act(s, s->store, &h, 1, why, sizeof why);
        if (c == PE_RE_SAID || c == PE_RE_ZONE) { s->run.naot_on = 0; return c; }
    }
    s->run.naot_on = 0;
    if (s->run.ran && (s->run.camera != s->camera || (s->picture_held && !s->run.picture_kept))) {
        const int shown = pe_re_session_picture_camera(s);
        s->camera = s->run.camera;                         /* a script cut to another camera */
        s->picture_held = s->run.picture_kept ? shown + 1 : 0;   /* with 0x80 the picture and view stay (SCE1.C) */
        if (!s->picture_held) return PE_RE_CAMERA;
    }
    const int m = s->run.message;
    s->run.message = -1;
    if (m >= 0 && !pe_re_message(s->logic, (uint32_t)m, s->said, sizeof s->said)) {
        /* a question holds the scripts until the player answers (MOJIDISP.C Branch_disp) */
        if (pe_re_question_for(s->game ? s->game->game : NULL, pe_re_message_choice(s->logic, (uint32_t)m), &s->question))
            s->run.asking = 1;
        return PE_RE_SAID;
    }
    return PE_RE_STAY;
}

int pe_re_session_answer(PeReSession *s, int answer) {
    if (!s->run.asking || !s->question.asks || answer < 0 || answer >= s->question.count) return -1;
    pe_re_scd_message_answer(&s->progress.flags, &s->run, (unsigned)answer);
    memset(&s->question, 0, sizeof s->question);
    return 0;
}

/* A computer zone handed to the mod: the game's computer rules run it (pe_re_computer.c). */
static PeReComputer computer(PeReSession *s, int use, const char *typed) {
    const PeReComputerRules *r = pe_re_computer_rules(s->game ? s->game->game : NULL);
    s->said[0] = 0, s->type_max = 0;
    if (!r || s->zone.sce != PE_RE_ZONE_WINDOWS) {
        snprintf(s->said, sizeof s->said, "The computer doesn't respond.");
        return PE_RE_COMPUTER_SAID;
    }
    return r->run(s, s->zone.data, use, typed);
}

PeReComputer pe_re_session_computer(PeReSession *s, int use) { return computer(s, use, NULL); }

PeReComputer pe_re_session_computer_typed(PeReSession *s, const char *typed) {
    return computer(s, 0, typed ? typed : "");
}

/* RE2's key-item pairs (item numbers as in its ItemTable): the halves of the Jaguar Stone, and the C4
 * with its detonator. Weapon parts and herbs mix too in the game; nothing in the story waits on those. */
static const uint16_t RE2_MIX[][3] = { {0x38, 0x39, 0x37}, {0x40, 0x41, 0x42} };

uint16_t pe_re_combined(const PeReSession *s, uint16_t a, uint16_t b) {
    if (!s->game || strcmp(s->game->game, "re2")) return 0;
    for (size_t i = 0; i < sizeof RE2_MIX / sizeof *RE2_MIX; i++)
        if ((RE2_MIX[i][0] == a && RE2_MIX[i][1] == b) || (RE2_MIX[i][0] == b && RE2_MIX[i][1] == a)) return RE2_MIX[i][2];
    return 0;
}

uint16_t pe_re_session_combine(PeReSession *s, uint16_t a, uint16_t b) {
    char name[48];
    const uint16_t made = pe_re_combined(s, a, b);
    s->said[0] = 0;
    if (!made || !pe_re_has(&s->progress, a) || !pe_re_has(&s->progress, b)) return 0;
    pe_re_lose(&s->progress, a, 1), pe_re_lose(&s->progress, b, 1);   /* two slots freed: the result fits */
    pe_re_give(&s->progress, made, 1);
    pe_re_item_name(s->items, made, name, sizeof name);
    snprintf(s->said, sizeof s->said, "Made the %s.", name);
    return made;
}

PeReChange pe_re_session_use(PeReSession *s, uint16_t item) {
    char name[48];
    s->said[0] = 0;
    if (!s->game || !pe_re_has(&s->progress, item)) return PE_RE_STAY;
    if (!pe_re_flag(&s->progress.flags, PE_RE_FG_USE, item)) {   /* the status screen's "can't use it here" */
        pe_re_item_name(s->items, item, name, sizeof name);
        snprintf(s->said, sizeof s->said, "You can't use the %s here.", name);
        return PE_RE_SAID;
    }
    s->progress.flags.work[PE_RE_WORK_USE_ID] = (int16_t)item;  /* the room's script takes it from here */
    s->uses++;
    return PE_RE_STAY;
}

static unsigned enemy_group(const PeReSession *s) {        /* Sce_em_set's flag set */
    return s->stage >= 3 || pe_re_flag(&s->progress.flags, PE_RE_FG_STATUS, 6) ? PE_RE_FG_ENEMY + 1 : PE_RE_FG_ENEMY;
}

/* EM28.C: the first adult G begins dormant and wakes on Sce_free0. Its Type
 * 1 re-entry placement is already awake. Wait for the room's entrance to end. */
static int adult_g_dormant(const PeReSession *s, const int16_t *work) {
    if (s->stage != 2 || (s->room != 3 && s->room != 9) || work[PE_RE_MEMBER_TYPE] != 0) return 0;
    const unsigned entrance = s->room == 3 ? 16 : 10;
    return !(work[PE_RE_MEMBER_SCE_FREE0] & 1) || pe_re_scd_running(&s->run, entrance) ||
           pe_re_scd_running(&s->run, entrance + 1);
}

int pe_re_session_enemies(const PeReSession *s, PeReEnemyPlacement *out, int max) {
    uint32_t size = 0;
    int n = 0;
    if (!s->logic || !s->run.ran) return 0;
    const uint8_t *rdt = pe_imp_logic_section(s->logic, PE_IMP_LOGIC_RDT0, NULL, &size);
    for (int i = 0; rdt && i < s->run.nenemy && n < max; i++) {
        const uint32_t at = s->run.enemy[i];
        if (at + 22 > size) continue;
        const uint8_t *e = rdt + at;                        /* SCE_EM_SET_WORK, 22 bytes */
        if (e[9] != 0xFF && pe_re_flag(&s->progress.flags, enemy_group(s), e[9])) continue;   /* killed */
        if (e[2] < 16 && s->run.em_dead[e[2]]) continue;
        PeReEnemyPlacement *p = &out[n++];
        p->slot = e[2], p->kind = e[3], p->behaviour = (uint16_t)(e[4] | e[5] << 8);
        p->floor = e[6], p->sound = e[7], p->model = e[8], p->killed_flag = e[9];
        p->x = (int16_t)(e[10] | e[11] << 8), p->y = (int16_t)(e[12] | e[13] << 8);
        p->z = (int16_t)(e[14] | e[15] << 8), p->dir = (int16_t)(e[16] | e[17] << 8);
        p->motion = (int16_t)(e[18] | e[19] << 8), p->ctr = (int16_t)(e[20] | e[21] << 8);
        if (p->slot < 16 || p->slot == 0xFF) {             /* Em_no 0xFF: the partner's work (1) */
            const int16_t *work = s->run.works[p->slot == 0xFF ? 1 : 2 + p->slot];
            if (work[PE_RE_MEMBER_ID] == p->kind) {
                if (!work[0]) { n--; continue; }            /* Be_flg cleared: despawned/hidden by script */
                p->behaviour = (uint16_t)work[PE_RE_MEMBER_TYPE];
                p->x = work[PE_RE_MEMBER_POS_X], p->y = work[PE_RE_MEMBER_POS_Y], p->z = work[PE_RE_MEMBER_POS_Z];
                p->dir = work[PE_RE_MEMBER_CDIR_Y], p->floor = (uint8_t)work[PE_RE_MEMBER_NFLOOR];
                if (p->kind == 0x28 && adult_g_dormant(s, work)) p->behaviour |= 0x4000;
            }
        }
        if (pe_re2_g_attached_embryo(s->stage, s->room, p) &&
            (!s->run.works[2][0] || s->run.works[2][PE_RE_MEMBER_ID] != 0x28 || s->run.em_dead[0])) n--;
    }
    return n;
}

static double walk_speed(const PeReEnemyPlacement *e, PeReZombieMode mode) {
    if (!pe_re2_ground_pursuit_kind(e->kind)) return 0;
    return e->kind == 0x20 ? 62 : e->kind == 0x22 || e->kind == 0x24 ? 44 : e->kind == 0x25 ? 54 :
           pe_re2_ivy(e->kind) ? 26 : mode == PE_RE_ZOMBIE_CRAWL ? 12 : 22;
}

double pe_re_session_walk_speed(const PeReSession *s, const PeReEnemyPlacement *e) {
    if (!s || !e || !s->game || strcmp(s->game->game, "re2") || e->slot >= 16) return 0;
    const int16_t *work = s->run.works[2 + e->slot];
    return walk_speed(e, pe_re_zombie_mode(e->behaviour & 0x3f, work[PE_RE_MEMBER_ROUTINE0]));
}

/* Whether a body of this radius can walk the straight leg. Samples lie closer together than the
 * smallest body is wide by enough that a corner can't slip between two of them. The final movement
 * still goes through the ordinary swept slide, floor test and integer clearance checks. */
static int clear_leg(const PeRe2RoomCollision *room, int floor, double radius,
                     double x, double z, double tx, double tz) {
    const int steps = (int)ceil(hypot(tx - x, tz - z) / 60.0);
    for (int i = 1; i <= steps; ++i)
        if (pe_imp_re2_blocked_on(room, floor, x + (tx - x) * i / steps,
                                  z + (tz - z) * i / steps, radius)) return 0;
    return 1;
}

#define PE_RE_CHASE_REACH 4000   /* no way round is looked for beyond this */

static int heading_to(double x, double z, double tx, double tz) {
    return (int)lround(atan2(z - tz, tx - x) * (2048.0 / acos(-1.0))) & 4095;
}

static void route_add(PeReRoute *r, double x, double z) {
    r->x[r->count] = (int16_t)lround(fmin(INT16_MAX, fmax(INT16_MIN, x)));
    r->z[r->count++] = (int16_t)lround(fmin(INT16_MAX, fmax(INT16_MIN, z)));
}

/* A bounded local search for staggered obstacles that cannot be passed with a single sideways
 * detour: an 11 by 11 grid of 400-unit steps around the walker. Keeps the corners it must turn at.
 * A way with more corners than the route holds is taken as far as they go, then looked for again. */
static int route_corners(const PeRe2RoomCollision *room, int floor, double radius,
                         double x, double z, double tx, double tz, PeReRoute *r) {
    enum { WIDTH = 11, CELLS = WIDTH * WIDTH, STEP = 400, CENTER = CELLS / 2 };
    static const int dx[] = {1, 0, -1, 0}, dz[] = {0, 1, 0, -1};
    uint8_t seen[CELLS] = {0}, queue[CELLS], from[CELLS], path[CELLS];
    int tail = 1, goal = -1, n = 0;
    seen[CENTER] = 1;
    queue[0] = CENTER;
    for (int head = 0; head < tail && goal < 0; ++head) {
        const int at = queue[head], col = at % WIDTH, row = at / WIDTH;
        const double ax = x + (col - WIDTH / 2) * STEP, az = z + (row - WIDTH / 2) * STEP;
        if (head && clear_leg(room, floor, radius, ax, az, tx, tz)) { goal = at; break; }
        for (int k = 0; k < 4; ++k) {
            const int c = col + dx[k], w = row + dz[k];
            if (c < 0 || w < 0 || c >= WIDTH || w >= WIDTH) continue;
            const int next = w * WIDTH + c;
            /* a way that leaves the pursuit's own reach would be dropped half way */
            if (seen[next] || hypot(ax + dx[k] * STEP - tx, az + dz[k] * STEP - tz) > PE_RE_CHASE_REACH ||
                !clear_leg(room, floor, radius, ax, az, ax + dx[k] * STEP, az + dz[k] * STEP))
                continue;
            from[next] = (uint8_t)at;
            seen[next] = 1;
            queue[tail++] = (uint8_t)next;
        }
    }
    if (goal < 0) return 0;
    for (int at = goal; at != CENTER; at = from[at]) path[n++] = (uint8_t)at;   /* goal first */
    double px = x, pz = z;
    for (int left = n; left > 0 && r->count < PE_RE_ROUTE_MAX;) {
        int k = 0;                                          /* the furthest cell in a straight walk */
        double cx = 0, cz = 0;
        for (; k < left; ++k) {
            cx = x + (path[k] % WIDTH - WIDTH / 2) * STEP, cz = z + (path[k] / WIDTH - WIDTH / 2) * STEP;
            if (k == left - 1 || clear_leg(room, floor, radius, px, pz, cx, cz)) break;
        }
        route_add(r, cx, cz);
        px = cx, pz = cz, left = k;
    }
    return 1;
}

static int route_plan(const PeRe2RoomCollision *all, int floor, double radius,
                      double x, double z, double tx, double tz, PeReRoute *r) {
    const double dx = tx - x, dz = tz - z, d = hypot(dx, dz);
    /* A search tests thousands of spots: keep only the walls it can come near (its grid, and the
     * widest detour round either end). */
    const double reach = 2000 + radius;
    PeRe2RoomCollision near_walls, *room = &near_walls;
    room->count = 0;
    for (unsigned i = 0; i < all->count; ++i) {
        const PeRe2Collider *c = &all->entries[i];
        if (c->x1 >= fmin(x, tx) - reach && c->x0 <= fmax(x, tx) + reach &&
            c->z1 >= fmin(z, tz) - reach && c->z0 <= fmax(z, tz) + reach) room->entries[room->count++] = *c;
    }
    r->count = r->at = 0;
    /* Test both sides in increasing detour length. A solid wall that
     * extends beyond this budget never grants passage or starts combat. */
    for (int offset = 400; offset <= 1600; offset += 400) {
        for (int side = 1; side >= -1; side -= 2) {
            const double ox = -dz * side * offset / d, oz = dx * side * offset / d;
            const double ax = x + ox, az = z + oz;
            if (!clear_leg(room, floor, radius, x, z, ax, az) ||
                !clear_leg(room, floor, radius, ax, az, tx + ox, tz + oz) ||
                !clear_leg(room, floor, radius, tx + ox, tz + oz, tx, tz)) continue;
            /* Aim diagonally when possible, sideways at the near corner. */
            int step = 3;
            while (step && !clear_leg(room, floor, radius, x, z, ax + dx * step / 4, az + dz * step / 4)) --step;
            route_add(r, ax + dx * step / 4, az + dz * step / 4);
            route_add(r, tx + ox, tz + oz);
            return 1;
        }
    }
    return route_corners(room, floor, radius, x, z, tx, tz, r);
}

/* Where a walker heads: straight for its target when the way is clear, else along a way round that it
 * keeps until it has walked it. Choosing again from each new position made it swing between two ways
 * round the same desk. The kept way is held to the live collision every tick, so a script's door or
 * the target's move drops it. `direct` when there is no way. */
static int chase_heading(PeReSession *s, unsigned slot, const PeRe2RoomCollision *room, int floor, double radius,
                         double speed, double x, double z, double tx, double tz, int direct) {
    enum { RETRY = 15 };                                    /* ticks before a failed search runs again */
    PeReRoute *r = &s->route[slot];
    if (r->generation != s->run.em_generation[slot] || r->stage != s->stage || r->room != s->room ||
        r->floor != floor)
        *r = (PeReRoute){.generation = s->run.em_generation[slot], .stage = (uint8_t)s->stage,
                         .room = (uint8_t)s->room, .floor = (uint8_t)floor};
    const double d = hypot(tx - x, tz - z);
    if (!room->count || d < 1 || d > PE_RE_CHASE_REACH || clear_leg(room, floor, radius, x, z, tx, tz)) {
        r->count = r->at = r->retry = 0;
        return direct;
    }
    for (int planned = 0;; planned = 1) {
        if (r->at < r->count && (planned || r->partial ||
            clear_leg(room, floor, radius, r->x[r->count - 1], r->z[r->count - 1], tx, tz))) {
            while (r->at + 1 < r->count && clear_leg(room, floor, radius, x, z, r->x[r->at + 1], r->z[r->at + 1]))
                ++r->at;
            if (hypot(r->x[r->at] - x, r->z[r->at] - z) <= speed) ++r->at;
            if (r->at < r->count && (planned || clear_leg(room, floor, radius, x, z, r->x[r->at], r->z[r->at])))
                return heading_to(x, z, r->x[r->at], r->z[r->at]);
        }
        r->count = r->at = 0;
        if (planned) return direct;
        if (r->retry) { --r->retry; return direct; }
        if (!s->route_searches) return direct;              /* this tick's are spent: the next one's */
        --s->route_searches;
        if (!route_plan(room, floor, radius, x, z, tx, tz, r)) {
            r->retry = RETRY;
            return direct;
        }
        r->partial = !clear_leg(room, floor, radius, r->x[r->count - 1], r->z[r->count - 1], tx, tz);
    }
}

/* The script's word fields hold whole units: the nearest whole spot that still leaves clearance.
 * Plain rounding can put a body that grazes a corner inside it, and refusing that step froze the
 * walker there, since every later tick rounds the same way. */
static int whole_spot(const PeRe2RoomCollision *room, int level, double radius, double x, double z, int *ix, int *iz) {
    double best = 4;
    for (int k = 0; k < 4; ++k) {
        const double cx = k & 1 ? ceil(x) : floor(x), cz = k & 2 ? ceil(z) : floor(z);
        const double off = hypot(cx - x, cz - z);
        if (off >= best || pe_imp_re2_blocked_on(room, (unsigned)level, cx, cz, radius)) continue;
        best = off, *ix = (int)cx, *iz = (int)cz;
    }
    return best < 4;
}

int pe_re_session_chase(PeReSession *s, const PeRe2RoomCollision *collision,
                       PeReEnemyPlacement *enemies, int count, double x, double z, int floor) {
    return pe_re_session_chase_field(s, collision, enemies, count, x, z, floor, NULL, 0, 0, 0);
}

int pe_re_session_chase_field(PeReSession *s, const PeRe2RoomCollision *collision,
                              PeReEnemyPlacement *enemies, int count, double player_x, double player_z, int floor,
                              unsigned *investigating, double sound_x, double sound_z, double alert_radius) {
    memset(s->enemy_state, 0, sizeof s->enemy_state);
    s->route_searches = 2;                                  /* a full room doesn't search all in one tick */
    if (!s->game || strcmp(s->game->game, "re2") || !collision) return 0;
    const int street = pe_re2_opening_street(s->stage, s->room);
    unsigned scripted = 0;
    for (int i = 0; i < PE_RE_TASKS; i++) {
        const PeReScdTask *task = &s->run.task[i];
        if (task->status && task->work >= 2 && task->work < 18) scripted |= 1u << (task->work - 2);
    }
    int moved = 0;
    for (int i = 0; i < count; i++) {
        PeReEnemyPlacement *e = &enemies[i];
        if (e->slot >= 16 || s->run.em_dead[e->slot]) continue;
        double x = player_x, z = player_z;
        if (investigating && investigating[e->slot]) {
            --investigating[e->slot];
            if (hypot(player_x - e->x, player_z - e->z) > alert_radius) {
                x = sound_x;
                z = sound_z;
            }
        }
        PeReEnemyState *state = &s->enemy_state[e->slot];
        int16_t *work = s->run.works[2 + e->slot];
        const int dog = e->kind == 0x20;
        const int licker = e->kind == 0x22;
        const int enhanced_licker = e->kind == 0x24;
        const int spider = e->kind == 0x25;
        const int ivy = pe_re2_ivy(e->kind);
        const int zombie = e->kind >= 0x10 && e->kind < 0x20;
        const unsigned type = e->behaviour & 0x3f;
        const PeReZombieMode mode = pe_re_zombie_mode(type, work[PE_RE_MEMBER_ROUTINE0]);
        *state = PE_RE_ENEMY_FAMILY;
        if (!pe_re2_ground_pursuit_kind(e->kind)) continue;
        if (zombie) {
            if (mode == PE_RE_ZOMBIE_UNSUPPORTED ||
                (mode == PE_RE_ZOMBIE_SCRIPT && (work[PE_RE_MEMBER_ROUTINE1] < 0 || work[PE_RE_MEMBER_ROUTINE1] > 3))) {
                *state = PE_RE_ENEMY_VARIANT;
                continue;
            }
            if (mode == PE_RE_ZOMBIE_CORPSE || mode == PE_RE_ZOMBIE_FEEDING || mode == PE_RE_ZOMBIE_PRONE) {
                *state = mode == PE_RE_ZOMBIE_CORPSE ? PE_RE_ENEMY_CORPSE :
                         mode == PE_RE_ZOMBIE_FEEDING ? PE_RE_ENEMY_FEEDING : PE_RE_ENEMY_PRONE;
                continue;
            }
        }
        *state = PE_RE_ENEMY_SCRIPTED;
        if (s->run.camera_lock || (scripted & (1u << e->slot)) ||
            work[PE_RE_MEMBER_ROUTINE0] == 8 || s->run.scene[e->slot].active || s->run.em_reach[e->slot] ||
            s->run.enemy_dest[e->slot].owned || s->run.actor_stopped[2 + e->slot]) continue;
        /* The field does not require a persistent battle defeat flag. */
        const int mobile = dog ? type <= 2 || type == 4 || type == 6 || type == 9 :
                           licker ? type == 0 || type == 0x10 || type == 0x11 || type == 0x13 :
                           enhanced_licker ? (type & 0xf) == 0 :
                           spider ? (type & 0xf) == 0 :
                           ivy ? (type & 0xf) <= 3 :
                           mode == PE_RE_ZOMBIE_IDLE || mode == PE_RE_ZOMBIE_PURSUIT || mode == PE_RE_ZOMBIE_CRAWL;
        const unsigned held = zombie ? (street ? 0x8000 : 0xc000) : 0xe000;
        *state = PE_RE_ENEMY_DORMANT;
        if (!mobile || (e->behaviour & held) ||
            !work[0] || work[PE_RE_MEMBER_ID] != e->kind) continue;
        *state = PE_RE_ENEMY_FLOOR;
        if (e->floor != floor || pe_re_floor_of(e->y) != floor) continue;
        const double dx = x - e->x, dz = z - e->z;
        const double distance = hypot(dx, dz);
        const int target_dir = (int)lround(atan2(-dz, dx) * (2048.0 / acos(-1.0))) & 4095;
        const int turn = ((target_dir - e->dir + 2048) & 4095) - 2048;
        uint8_t *alerted = &s->run.em_alerted[e->slot];
        *state = PE_RE_ENEMY_RANGE;
        if (zombie) {
            /* EM10: type 6 starts in pursuit. Standing type 0 notices a
             * player in its forward arc or starts after its idle check. */
            uint16_t *idle = &s->run.em_idle_ticks[e->slot];
            if (*idle < UINT16_MAX) ++*idle;
            if (!*alerted && mode == PE_RE_ZOMBIE_IDLE && !(distance < 5000 && abs(turn) < 1024) &&
                !(*idle >= 300 && distance < 7500)) continue;
        } else {
            const double awareness = dog ? 5200 : spider ? 8000 : enhanced_licker ? 3000 : ivy ? 4200 : 3900;
            /* Standard ground variants acquire a target through presentation
             * cues. The field has no RE2 room sound flags, so use a close
             * forward arc for enhanced Lickers and Ivy. */
            if ((enhanced_licker || ivy || spider) && !*alerted && distance > 1600 && abs(turn) >= 1024) continue;
            if (distance > awareness + (*alerted ? 1200 : 0)) {
                *alerted = 0;
                continue;
            }
        }
        *alerted = 1;
        *state = PE_RE_ENEMY_CLOSE;
        const double radius = dog ? 210 : spider ? 420 : ivy ? 340 : licker || enhanced_licker ? 310 : 240;
        const double speed = walk_speed(e, mode);
        const int heading = chase_heading(s, e->slot, collision, floor, radius, speed, e->x, e->z, x, z, target_dir);
        if (heading == target_dir && distance <= (spider ? 1500 : 1200)) continue;
        const int steering = ((heading - e->dir + 2048) & 4095) - 2048;
        *state = PE_RE_ENEMY_BLOCKED;
        double next_x = e->x, next_z = e->z, ground = -(double)floor * PE_RE2_FLOOR_HEIGHT;
        /* Native walking turns toward a target over successive updates and
         * applies movement along the actor's forward axis. */
        const int gradual = zombie || enhanced_licker || ivy || spider;
        const int turn_step = spider ? 48 : ivy ? 6 : distance < 3000 ? 24 : 8;
        const int dir = gradual ? (e->dir + (steering < -turn_step ? -turn_step :
                                             steering > turn_step ? turn_step : steering)) & 4095 : heading;
        const int turned = gradual && dir != e->dir;
        if (turned) {
            work[PE_RE_MEMBER_CDIR_Y] = e->dir = (int16_t)dir;
            moved++;
        }
        /* On a way round, a slow turner faces its corner first: walking its wide arc took it off the way. */
        if (turned && s->route[e->slot].count && abs(((heading - dir + 2048) & 4095) - 2048) > 256) {
            *state = PE_RE_ENEMY_MOVING;
            continue;
        }
        if (street && pe_imp_re2_blocked_on(collision, (unsigned)floor, next_x, next_z, radius)) {
            /* The prone street placement can overlap a wall after standing up. */
            if (!pe_re_free_spot(collision, floor, &next_x, &next_z, (int)radius, 900)) continue;
        } else {
            const double yaw = dir * (acos(-1.0) / 2048);
            const double want_x = next_x + cos(yaw) * speed, want_z = next_z - sin(yaw) * speed;
            pe_imp_re2_slide_on(collision, (unsigned)floor, &next_x, &next_z,
                               cos(yaw) * speed, -sin(yaw) * speed, radius);
            /* EM10: walking into a wall (Sca_info bit 0) where the scene has it reach (Sce_free0 0xC000),
             * it reaches through (the stand-in's window reach, pe_re_reach.h) */
            const PeReWindowReachRule *reach = zombie ? pe_re_window_reach(pe_re_reach_rules(s->game->game), e->kind) : NULL;
            if (reach && ((uint16_t)work[PE_RE_MEMBER_SCE_FREE0] & reach->when) &&
                (fabs(next_x - want_x) > 0.5 || fabs(next_z - want_z) > 0.5)) {
                s->run.em_reach[e->slot] = 1;
                *state = PE_RE_ENEMY_SCRIPTED;
                continue;
            }
        }
        if (next_x < INT16_MIN || next_x > INT16_MAX || next_z < INT16_MIN || next_z > INT16_MAX) continue;
        int ix, iz;
        if (!whole_spot(collision, floor, radius, next_x, next_z, &ix, &iz)) continue;
        if (ix == e->x && iz == e->z) continue;
        if (pe_imp_re2_ground(collision, ix, iz, &ground) && pe_re_floor_of((int)lround(ground)) != floor) continue;
        const int move_dir = gradual ? dir :
            (int)lround(atan2(e->z - iz, ix - e->x) * (2048.0 / acos(-1.0))) & 4095;
        work[PE_RE_MEMBER_POS_X] = e->x = (int16_t)ix;
        work[PE_RE_MEMBER_POS_Y] = e->y = (int16_t)lround(ground);
        work[PE_RE_MEMBER_POS_Z] = e->z = (int16_t)iz;
        work[PE_RE_MEMBER_CDIR_Y] = e->dir = (int16_t)move_dir;
        *state = PE_RE_ENEMY_MOVING;
        if (!turned) moved++;
    }
    return moved;
}

int pe_re_session_alligator(const PeReSession *s, unsigned slot) {
    return s->game && !strcmp(s->game->game, "re2") && s->stage == 3 && s->room == 0x0a && slot == 0 &&
           s->run.works[2][0] && s->run.works[2][PE_RE_MEMBER_ID] == 0x23 && !s->run.em_dead[0];
}

int pe_re_session_final_tyrant(const PeReSession *s, unsigned slot) {
    return s->game && !strcmp(s->game->game, "re2") && s->stage == 6 && s->room == 2 && slot == 0 &&
           s->run.works[2][0] && s->run.works[2][PE_RE_MEMBER_ID] == 0x2b && !s->run.em_dead[0];
}

/* Room 4-0A's proc 10 releases the canister, then sets Room_flg bit 0. */
int pe_re_session_canister_ready(const PeReSession *s) {
    return pe_re_session_alligator(s, 0) && pe_re_flag(&s->progress.flags, 5, 0);
}

void pe_re_session_release_canister(PeReSession *s) {
    if (pe_re_session_alligator(s, 0) && !pe_re_session_canister_ready(s) && !pe_re_scd_running(&s->run, 10))
        pe_re_scd_exec(s->logic, &s->run, PE_RE_TASKS, 10);
}

int pe_re_session_canister_win(PeReSession *s, unsigned slot, uint8_t killed_flag) {
    if (slot != 0 || !pe_re_session_canister_ready(s)) return -1;
    if (pe_re_session_beaten(s, (uint8_t)slot, killed_flag)) return -1;
    /* EM23.C signals the canister grab and explosion separately. Room 4-0A
     * uses those signals to update the scene and the exit. */
    pe_re_flag_set(&s->progress.flags, 5, 0x1d, 1);
    pe_re_flag_set(&s->progress.flags, 5, 0x1e, 1);
    return 0;
}

/* The room scripts release these bosses from their parked state before the
 * battle starts. See the enemy stand-ins in pe_re_scd.c. */
int pe_re_session_ready_boss(const PeReSession *s) {
    if (!s->game || strcmp(s->game->game, "re2")) return -1;
    const int alligator = s->stage == 3 && s->room == 0x0a;
    const int sewer = s->stage == 4 && s->room == 9;
    const int lift = s->stage == 5 && s->room == 0x17;
    const int tyrant = s->stage == 6 && s->room == 2;
    const int train = s->stage == 6 && s->room == 4;
    if (!alligator && !sewer && !lift && !tyrant && !train) return -1;
    const int16_t *work = s->run.works[2];
    if (!work[0] || s->run.em_dead[0]) return -1;
    const unsigned kind = (unsigned)work[PE_RE_MEMBER_ID];
    const unsigned command = (uint16_t)work[PE_RE_MEMBER_SCE_FREE0];
    /* 4-0A calls proc 11 from proc 2 to set the entrance command. Let proc 2
     * finish releasing the player, and EM23's entrance play out, before the host
     * takes over for the battle. */
    if (alligator && kind == 0x23 && command && s->run.em_routine[0].routine == 0xFF &&
        !pe_re_scd_running(&s->run, 2) && !s->run.scene[0].active) return 0;
    if (sewer && kind == 0x31 && (command & 4)) return 0;
    if (sewer && kind == 0x33 && command == 3 && (work[PE_RE_MEMBER_SCE_FREE1] & 1)) return 0;
    if (lift && kind == 0x34 && s->run.em_ready[0]) return 0;
    /* EM2B.C: the platform entrance's last command hands the Tyrant over to combat. */
    if (tyrant && kind == 0x2b && command == 3 && !pe_re_scd_running(&s->run, 7)) return 0;
    if (train && kind == 0x36 && (command & 1) && !(command & 2) &&
        !(work[PE_RE_MEMBER_TYPE] & 0x8000)) return 0;
    return -1;
}

static int room_move(const PeReSession *s, unsigned bit, char *asset, size_t size) {
    uint32_t bytes, at, length;
    if (!s->game || strcmp(s->game->game, "re2") || !s->logic || bit >= 32) return -1;
    const uint8_t *rdt = pe_imp_logic_section(s->logic, PE_IMP_LOGIC_RDT0, NULL, &bytes);
    if (!rdt || pe_imp_rdt_section(rdt, bytes, 22, &at, &length) || length < 8) return -1;
    const uint8_t *rbj = rdt + at;
    const uint32_t table = pe_le32(rbj), count = pe_le32(rbj + 4);
    if (table > length || count > 64 || count > (length - table) / 8) return -1;
    /* Later records supersede earlier ones for the same actor. */
    for (uint32_t i = count; i > 0; i--) {
        const uint32_t record = pe_le32(rbj + table + 8 * (i - 1));
        if (!pe_re_scd_room_move_kept(&s->run, i - 1)) continue;   /* Rbj_reset dropped it */
        if (record <= length - 4 && (pe_le32(rbj + record) & (1u << bit))) {
            const int written = snprintf(asset, size, "re2:roomanim/%x%02x-%u-p%u",
                                         (unsigned)s->stage + 1, (unsigned)s->room, (unsigned)i - 1,
                                         (unsigned)s->player);
            return written >= 0 && (size_t)written < size ? 0 : -1;
        }
    }
    return -1;
}

int pe_re_session_enemy_room_move(const PeReSession *s, unsigned slot, char *asset, size_t size) {
    /* Rbj_set addresses the actor table: player, partner, then enemy slot 0. */
    return slot < 16 ? room_move(s, slot + 2, asset, size) : slot == 0xFF ? room_move(s, 1, asset, size) : -1;   /* 0xFF: the partner */
}

int pe_re_session_player_room_move(const PeReSession *s, char *asset, size_t size) {
    return room_move(s, 0, asset, size);
}

int pe_re_session_defeated(PeReSession *s, uint8_t killed_flag) {
    if (!s->game || killed_flag == 0xFF) return -1;
    pe_re_flag_set(&s->progress.flags, enemy_group(s), killed_flag, 1);
    return 0;
}

int pe_re_session_beaten(PeReSession *s, uint8_t slot, uint8_t killed_flag) {
    if (!s->game || slot >= 16) return -1;
    if (killed_flag != 0xFF) pe_re_flag_set(&s->progress.flags, enemy_group(s), killed_flag, 1);
    if (!s->run.em_dead[slot]) s->run.em_dead[slot] = 1;
    return 0;
}

int pe_re_enemy_lists_equal(const PeReEnemyPlacement *a, const PeReEnemyPlacement *b, int count) {
    for (int i = 0; i < count; i++, a++, b++) {
        if (a->slot != b->slot || a->kind != b->kind || a->behaviour != b->behaviour ||
            a->floor != b->floor || a->sound != b->sound || a->model != b->model ||
            a->killed_flag != b->killed_flag || a->x != b->x || a->y != b->y ||
            a->z != b->z || a->dir != b->dir || a->motion != b->motion || a->ctr != b->ctr)
            return 0;
    }
    return 1;
}

void pe_re_session_end(PeReSession *s) {
    free(s->logic);
    free(s->items);
    free(s->core_effect_bank);
    free(s->core_effect_palettes);
    free(s->sound_table[0]);
    free(s->sound_table[1]);
    free(s->enemy_sound_table);
    pe_re_sce_release();
    memset(s, 0, sizeof *s);
}

int pe_re_weapon_look_id(const char *game, unsigned player, uint16_t item, uint16_t ammo_item, char *out, size_t n) {
    if (n) out[0] = 0;
    if (!game || strcmp(game, "re2") || !item || item > 0x13) return -1;
    if (item == 0x09 && ammo_item == 0x19) item = 0x0A;          /* the launcher with flame rounds */
    else if (item == 0x09 && ammo_item == 0x1A) item = 0x0B;     /* ... with acid rounds */
    const unsigned pl = player < 11 ? (player & 1) : player;
    if (pl > 15) return -1;
    snprintf(out, n, "re2:weapon/pl%02xw%02x", pl, (unsigned)item);
    return 0;
}

int pe_re_weapon_melee(const char *game, uint16_t item) {
    return game && !strcmp(game, "re2") && item == 0x01;
}

static void fill_pickup_prompt(const PeReSession *s, const PeImpPickup *pk, PeReFieldPrompt *out) {
    char name[48] = "";
    pe_re_item_name(s->items, pk->item, name, sizeof name);
    out->active = 1;
    out->kind = PE_RE_PROMPT_PICKUP;
    out->item = pk->item;
    out->zone_id = pk->zone.id;
    if (pk->count > 1 && pk->count < 255)
        snprintf(out->label, sizeof out->label, "Take %s x%u", name, (unsigned)pk->count);
    else
        snprintf(out->label, sizeof out->label, "Take %s", name);
    snprintf(out->hint, sizeof out->hint, "[X] Pick up");
}

static void fill_door_prompt(const PeReSession *s, const PeImpDoor *d, PeReFieldPrompt *out) {
    out->active = 1;
    out->kind = PE_RE_PROMPT_DOOR;
    out->zone_id = d->zone.id;
    const uint32_t stage = d->stage == PE_RE_STAGE_HERE ? s->stage : d->stage;
    const int is_unlocked = ((s->progress.unlocked[d->lock_id >> 3] >> (d->lock_id & 7)) & 1) ||
                            pe_re_flag(&s->progress.flags, PE_RE_FG_KEY, d->lock_id & 0x3Fu);
    const int locked = (d->lock_id || d->lock_type) && !is_unlocked;
    if (locked && d->lock_type && d->lock_type != PE_RE_LOCK_BOLT && d->lock_type != PE_RE_LOCK_OTHER_SIDE) {
        char key_name[40] = "";
        pe_re_item_name(s->items, d->lock_type, key_name, sizeof key_name);
        snprintf(out->label, sizeof out->label, "Locked (%s)", key_name);
        snprintf(out->hint, sizeof out->hint, "[X] Check");
    } else if (locked) {
        snprintf(out->label, sizeof out->label, "Locked Door");
        snprintf(out->hint, sizeof out->hint, "[X] Check");
    } else {
        const char *rname = pe_re2_room_name(stage, d->room);
        if (rname && rname[0]) snprintf(out->label, sizeof out->label, "%s", rname);
        else snprintf(out->label, sizeof out->label, "Door (%x-%02X)", (unsigned)stage + 1, (unsigned)d->room);
        snprintf(out->hint, sizeof out->hint, "[X] Enter");
    }
}

int pe_re_session_items_prompt(const PeReSession *s, PeReFieldPrompt *out) {
    memset(out, 0, sizeof *out);
    if (!s || !s->game || !s->logic || pe_re_session_controls_locked(s)) return 0;
    const int left = pe_re_pickups_left(s->logic, &s->run, &s->progress);
    if (!left) return 0;
    out->active = 1;
    out->kind = PE_RE_PROMPT_ITEMS_LEFT;
    if (left == 1) snprintf(out->label, sizeof out->label, "1 item still here");
    else snprintf(out->label, sizeof out->label, "%d items still here", left);
    return 1;
}

int pe_re_session_peek_prompt(const PeReSession *s, double x, double z, PeReFieldPrompt *out) {
    if (!out) return 0;
    memset(out, 0, sizeof *out);
    if (!s || !s->game || !s->logic) return 0;
    if (pe_re_session_controls_locked(s)) return 0;

    int16_t work_copy[8];
    memcpy(work_copy, s->progress.flags.work, sizeof work_copy);
    PeReZoneHit hit;
    if (pe_re_zone_check(s->logic, &s->run, &s->progress, x, z, s->facing, s->floor, 1,
                         work_copy, &hit, 1) == 1) {
        switch (hit.sce) {
        case PE_RE_ZONE_DOOR: {
            PeImpDoor d;
            if (hit.from == PE_RE_FROM_DOOR && !pe_imp_logic_door(s->logic, hit.index, &d)) {
                fill_door_prompt(s, &d, out);
                return 1;
            }
            break;
        }
        case PE_RE_ZONE_ITEM: {
            PeImpPickup pk;
            if (hit.from == PE_RE_FROM_PICKUP && !pe_imp_logic_pickup(s->logic, hit.index, &pk)) {
                fill_pickup_prompt(s, &pk, out);
                return 1;
            }
            break;
        }
        case PE_RE_ZONE_ITEMBOX:
            out->active = 1;
            out->kind = PE_RE_PROMPT_ITEM_BOX;
            out->zone_id = hit.id;
            snprintf(out->label, sizeof out->label, "Item Box");
            snprintf(out->hint, sizeof out->hint, "[X] Open");
            return 1;
        case PE_RE_ZONE_SAVE:
            out->active = 1;
            out->kind = PE_RE_PROMPT_SAVE;
            out->zone_id = hit.id;
            snprintf(out->label, sizeof out->label, "Typewriter");
            snprintf(out->hint, sizeof out->hint, "[X] Save");
            return 1;
        case PE_RE_ZONE_STATUS:
            out->active = 1;
            out->kind = PE_RE_PROMPT_USE_ITEM;
            out->zone_id = hit.id;
            snprintf(out->label, sizeof out->label, "Use Item");
            snprintf(out->hint, sizeof out->hint, "[X] Inspect");
            return 1;
        case PE_RE_ZONE_WINDOWS:
            out->active = 1;
            out->kind = PE_RE_PROMPT_EXAMINE;
            out->zone_id = hit.id;
            snprintf(out->label, sizeof out->label, "Terminal");
            snprintf(out->hint, sizeof out->hint, "[X] Access");
            return 1;
        case PE_RE_ZONE_DRAWER: {
            const unsigned key_bit = ((unsigned)hit.data[0] | (unsigned)hit.data[1] << 8) & 0x3Fu;
            const int unlocked = pe_re_flag(&s->progress.flags, PE_RE_FG_KEY, key_bit);
            out->active = 1;
            out->kind = PE_RE_PROMPT_EXAMINE;
            out->zone_id = hit.id;
            snprintf(out->label, sizeof out->label, "%s", unlocked ? "Drawer" : "Locked Drawer");
            snprintf(out->hint, sizeof out->hint, "[X] %s", unlocked ? "Open" : "Check");
            return 1;
        }
        case PE_RE_ZONE_MESSAGE:
        case PE_RE_ZONE_EVENT:
        case PE_RE_ZONE_FLAG:
            out->active = 1;
            out->kind = PE_RE_PROMPT_EXAMINE;
            out->zone_id = hit.id;
            snprintf(out->label, sizeof out->label, "Examine");
            snprintf(out->hint, sizeof out->hint, "[X] Check");
            return 1;
        default: break;
        }
    }

    PeImpDoor d;
    if (pe_re_door_at(s->logic, &s->run, x, z, &d) >= 0) {
        fill_door_prompt(s, &d, out);
        return 1;
    }
    PeImpPickup pk;
    if (pe_re_pickup_at(s->logic, &s->run, &s->progress, x, z, &pk) >= 0) {
        fill_pickup_prompt(s, &pk, out);
        return 1;
    }
    if (pe_re_message_at(s->logic, &s->run, x, z) >= 0) {
        out->active = 1;
        out->kind = PE_RE_PROMPT_EXAMINE;
        snprintf(out->label, sizeof out->label, "Examine");
        snprintf(out->hint, sizeof out->hint, "[X] Read");
        return 1;
    }
    return 0;
}
