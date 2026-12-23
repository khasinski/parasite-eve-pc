/* Registration: source-game mods add their readers and naming tables at init. Nothing here
 * knows a game by name; a new game is a new mod. */
#include <ctype.h>
#include <stdio.h>
#include <string.h>

#include "pe_imp.h"
#include "pe_imp_internal.h"
#include "pe_imp_enemy.h"
#include "pe_imp_weapon.h"

#define MAX_READERS 256
#define MAX_NAMING 64

static const PeImpReader *s_reader[MAX_READERS];
static int s_readers;
static struct { char game[16]; const char *json; PjNode *root; } s_naming[MAX_NAMING];
static int s_namings;

const char *pe_imp_type_name(uint32_t type) {
    switch (type) {
    case PE_IMP_MODEL: return "Model";
    case PE_IMP_ANIMATION: return "Animation";
    case PE_IMP_IMAGESET: return "ImageSet";
    case PE_IMP_SOUND: return "Sound";
    case PE_IMP_SONG: return "Song";
    case PE_IMP_TEXTSET: return "TextSet";
    case PE_IMP_ROOMLOGIC: return "RoomLogic";
    case PE_IMP_DOORSCENE: return "DoorScene";
    case PE_IMP_ITEMTABLE: return "ItemTable";
    case PE_IMP_MOVIE: return "Movie";
    case PE_IMP_PICTURES: return "Pictures";
    case PE_IMP_RECORD: return "Record";
    default: return "?";
    }
}

static int word_ok(const char *s, size_t max) {
    if (!s || !*s || strlen(s) > max) return 0;
    for (; *s; s++)
        if (!(islower((unsigned char)*s) || isdigit((unsigned char)*s) || *s == '-' || *s == '_')) return 0;
    return 1;
}

int pe_imp_add_reader(const PeImpReader *r) {
    if (!r) return -1;
    int paired = r->companion || r->find_companion || r->xa == PE_IMP_XA_BOTH;   /* a movie pairs with its own XA */
    if (r->api.version != PE_IMP_API_VERSION || r->api.size != sizeof *r || !r->match ||
        (r->companion && r->find_companion) || (r->read ? (paired || r->read_pair) : (!paired || !r->read_pair)) ||
        !word_ok(r->game, 15) || !word_ok(r->platform, 15) || !word_ok(r->format, 15) || !r->produces)
        return -1;
    for (int i = 0; i < s_readers; i++)
        if (s_reader[i] == r || (!strcmp(s_reader[i]->game, r->game) && !strcmp(s_reader[i]->platform, r->platform) &&
                                 !strcmp(s_reader[i]->format, r->format)))
            return -1;
    if (s_readers == MAX_READERS) return -1;
    s_reader[s_readers++] = r;
    return 0;
}

int pe_imp_readers(void) { return s_readers; }
const PeImpReader *pe_imp_reader(int i) { return i >= 0 && i < s_readers ? s_reader[i] : NULL; }

/* '?' one character, '*' any run within one folder; case-insensitive. */
int pe_imp_match(const char *p, const char *s) {
    for (; *p; p++, s++) {
        if (*p == '*') {
            for (const char *t = s;; t++) {
                if (pe_imp_match(p + 1, t)) return 1;
                if (!*t || *t == '/') return 0;
            }
        }
        if (!*s || (*p == '?' ? *s == '/' : toupper((unsigned char)*p) != toupper((unsigned char)*s))) return 0;
    }
    return !*s;
}

int pe_imp_set_naming(const char *game, const char *json) {
    if (!word_ok(game, 15) || !json || s_namings == MAX_NAMING) return -1;
    char why[160];
    PjNode *root = pj_parse(json, strlen(json), why, sizeof why);
    if (!root || root->kind != PJ_OBJECT) { pj_free(root); return -1; }
    for (int i = 0; i < s_namings; i++)
        if (!strcmp(s_naming[i].game, game)) { pj_free(s_naming[i].root); s_naming[i].root = root; s_naming[i].json = json; return 0; }
    snprintf(s_naming[s_namings].game, sizeof s_naming[0].game, "%s", game);
    s_naming[s_namings].json = json, s_naming[s_namings].root = root;
    s_namings++;
    return 0;
}

static uint32_t disc_id_hash(uint32_t h);

uint32_t pe_imp_naming_hash(void) {
    uint32_t h = 2166136261u;
    for (int i = 0; i < s_namings; i++)
        for (int part = 0; part < 2; part++) {
            for (const char *c = part ? s_naming[i].json : s_naming[i].game; *c; c++) h = (h ^ (uint8_t)*c) * 16777619u;
            h = (h ^ 0xffu) * 16777619u;
        }
    return disc_id_hash(h);
}

/* The naming table's {id, name} for a proposed ID, if any. */
void pe_imp_rename(const char *game, const char *proposed, const char **id, const char **name) {
    *id = proposed;
    for (int i = 0; i < s_namings; i++) {
        if (strcmp(s_naming[i].game, game)) continue;
        const PjNode *e = pj_get(s_naming[i].root, proposed);
        if (e) {
            *id = pj_str(pj_get(e, "id"), proposed);
            const char *nm = pj_str(pj_get(e, "name"), NULL);
            if (nm) *name = nm;
        }
    }
}

/* ---- source games, rigs, builder targets ---- */
#define MAX_GAMES 32
#define MAX_RIGS 64
#define MAX_TARGETS 32
#define MAX_DISC_IDS 8
static struct { char game[16], title[48], group[48]; const char *disc_id[MAX_DISC_IDS]; int disc_ids; const char *license; } s_game[MAX_GAMES];
static struct { char game[16], prefix[48]; const struct PeImpRig *rig; } s_rig[MAX_RIGS];
static const PeImpTarget *s_target[MAX_TARGETS];
static int s_games, s_rigs, s_targets;

int pe_imp_add_game(const char *game, const char *title, const char *group) {
    if (!word_ok(game, 15) || !title || !group || s_games == MAX_GAMES) return -1;
    for (int i = 0; i < s_games; i++) if (!strcmp(s_game[i].game, game)) return -1;
    snprintf(s_game[s_games].game, sizeof s_game[0].game, "%s", game);
    snprintf(s_game[s_games].title, sizeof s_game[0].title, "%s", title);
    snprintf(s_game[s_games].group, sizeof s_game[0].group, "%s", group);
    s_game[s_games].disc_ids = 0, s_game[s_games].license = NULL;
    s_games++;
    return 0;
}

int pe_imp_game_added(const char *game) {
    for (int i = 0; i < s_games; i++) if (!strcmp(s_game[i].game, game)) return 1;
    return 0;
}
int pe_imp_add_disc_id(const char *game, const char *pattern) {
    for (int i = 0; i < s_games; i++)
        if (!strcmp(s_game[i].game, game)) {
            if (!pattern || !*pattern || s_game[i].disc_ids == MAX_DISC_IDS) return -1;
            s_game[i].disc_id[s_game[i].disc_ids++] = pattern;
            return 0;
        }
    return -1;                                       /* add the game first */
}

static uint32_t disc_id_hash(uint32_t h) {
    for (int g = 0; g < s_games; g++)
        for (int i = 0; i < s_game[g].disc_ids; i++) {
            for (const char *c = s_game[g].disc_id[i]; *c; c++) h = (h ^ (uint8_t)*c) * 16777619u;
            h = (h ^ 0xfeu) * 16777619u;
        }
    return h;
}

int pe_imp_disc_id_count(const char *game) {
    for (int i = 0; i < s_games; i++) if (!strcmp(s_game[i].game, game)) return s_game[i].disc_ids;
    return 0;
}

const char *pe_imp_disc_id(const char *game, int k) {
    for (int i = 0; i < s_games; i++)
        if (!strcmp(s_game[i].game, game)) return k >= 0 && k < s_game[i].disc_ids ? s_game[i].disc_id[k] : NULL;
    return NULL;
}

const char *pe_imp_game_title(const char *game) {
    for (int i = 0; i < s_games; i++) if (!strcmp(s_game[i].game, game)) return s_game[i].title;
    return game;
}

const char *pe_imp_game_group(const char *game) {
    for (int i = 0; i < s_games; i++) if (!strcmp(s_game[i].game, game)) return s_game[i].group;
    return "Imported";
}

int pe_imp_set_license(const char *game, const char *text) {
    for (int i = 0; i < s_games; i++) if (!strcmp(s_game[i].game, game)) { s_game[i].license = text; return 0; }
    return -1;                                       /* add the game first */
}

const char *pe_imp_game_license(const char *game) {
    for (int i = 0; i < s_games; i++) if (!strcmp(s_game[i].game, game)) return s_game[i].license;
    return NULL;
}

#define MAX_LOOSE 16
static const char *s_loose[MAX_LOOSE];
static int s_looses;

int pe_imp_add_loose(const char *pattern) {
    if (!pattern || !*pattern || strchr(pattern, '/')) return -1;
    for (int i = 0; i < s_looses; i++) if (!strcmp(s_loose[i], pattern)) return 0;
    if (s_looses == MAX_LOOSE) return -1;
    s_loose[s_looses++] = pattern;
    return 0;
}

int pe_imp_is_loose(const char *path) {
    const char *name = path;
    for (const char *c = path; *c; c++) if (*c == '/' || *c == '\\') name = c + 1;
    for (int i = 0; i < s_looses; i++) if (pe_imp_match(s_loose[i], name)) return 1;
    return 0;
}

int pe_imp_add_rig(const char *game, const char *id_prefix, const struct PeImpRig *rig) {
    if (!word_ok(game, 15) || !id_prefix || strlen(id_prefix) >= sizeof s_rig[0].prefix || !rig || s_rigs == MAX_RIGS) return -1;
    snprintf(s_rig[s_rigs].game, sizeof s_rig[0].game, "%s", game);
    snprintf(s_rig[s_rigs].prefix, sizeof s_rig[0].prefix, "%s", id_prefix);
    s_rig[s_rigs++].rig = rig;
    return 0;
}

const struct PeImpRig *pe_imp_rig_for(const char *asset_id) {
    const char *colon = strchr(asset_id, ':');
    if (!colon) return NULL;
    size_t gl = (size_t)(colon - asset_id);
    for (int i = 0; i < s_rigs; i++)
        if (strlen(s_rig[i].game) == gl && !strncmp(s_rig[i].game, asset_id, gl) &&
            !strncmp(colon + 1, s_rig[i].prefix, strlen(s_rig[i].prefix)))
            return s_rig[i].rig;
    return NULL;
}

/* the game's first rig (its human): for a model the fit layer finds is a person outside the rig's
 * id prefix (RE2's people among its enemies) */
const struct PeImpRig *pe_imp_rig_for_game(const char *game) {
    for (int i = 0; game && i < s_rigs; i++)
        if (!strcmp(s_rig[i].game, game)) return s_rig[i].rig;
    return NULL;
}

#define MAX_ENEMIES 64
static struct { char id[PE_IMP_ID_MAX]; const PeImpEnemyProfile *p; } s_enemy[MAX_ENEMIES];
static int s_enemies;

int pe_imp_add_enemy(const char *game, const char *local_id, const PeImpEnemyProfile *p) {
    char id[PE_IMP_ID_MAX];
    if (!word_ok(game, 15) || !local_id || !p || !p->moves || s_enemies == MAX_ENEMIES ||
        snprintf(id, sizeof id, "%s:%s", game, local_id) >= (int)sizeof id)
        return -1;
    for (int i = 0; i < s_enemies; i++) if (!strcmp(s_enemy[i].id, id)) return -1;
    snprintf(s_enemy[s_enemies].id, sizeof s_enemy[0].id, "%s", id);
    s_enemy[s_enemies++].p = p;
    return 0;
}

const PeImpEnemyProfile *pe_imp_enemy_for(const char *asset_id) {
    for (int i = 0; i < s_enemies; i++) if (!strcmp(s_enemy[i].id, asset_id)) return s_enemy[i].p;
    return NULL;
}

#define MAX_ENEMY_GAMES 16
static struct { char game[16]; int yaw, person; } s_enemy_game[MAX_ENEMY_GAMES];
static int s_enemy_games;

int pe_imp_set_enemy_frame(const char *game, int yaw, int person) {
    if (!word_ok(game, 15) || person <= 0) return -1;
    int i = 0;
    while (i < s_enemy_games && strcmp(s_enemy_game[i].game, game)) i++;
    if (i == MAX_ENEMY_GAMES) return -1;
    if (i == s_enemy_games) s_enemy_games++;
    snprintf(s_enemy_game[i].game, sizeof s_enemy_game[i].game, "%s", game);
    s_enemy_game[i].yaw = yaw & 4095, s_enemy_game[i].person = person;
    return 0;
}

int pe_imp_enemy_defaults(const char *game, int host_person, int *yaw, int *scale) {
    for (int i = 0; game && i < s_enemy_games; i++)
        if (!strcmp(s_enemy_game[i].game, game)) {
            const long long p = s_enemy_game[i].person;
            if (yaw) *yaw = s_enemy_game[i].yaw;
            if (scale) *scale = host_person > 0 ? (int)((host_person * 1000LL + p / 2) / p) : 0;
            return 0;
        }
    return -1;
}

#define MAX_STRENGTHS 128
static struct { char id[PE_IMP_ID_MAX]; int life, power; } s_strength[MAX_STRENGTHS];
static int s_strengths;
static struct { char id[PE_IMP_ID_MAX]; const PeImpEnemyCues *cues; } s_cue[MAX_STRENGTHS];
static int s_cues;

int pe_imp_add_enemy_cues(const char *asset_id, const PeImpEnemyCues *cues) {
    if (!asset_id || !cues || !strchr(asset_id, ':') || strlen(asset_id) >= PE_IMP_ID_MAX) return -1;
    int i = 0;
    while (i < s_cues && strcmp(asset_id, s_cue[i].id)) i++;
    if (i == MAX_STRENGTHS) return -1;
    if (i == s_cues) s_cues++;
    snprintf(s_cue[i].id, sizeof s_cue[i].id, "%s", asset_id);
    s_cue[i].cues = cues;
    return 0;
}

const PeImpEnemyCues *pe_imp_enemy_cues(const char *asset_id) {
    if (!asset_id) return NULL;
    const PeImpEnemyCues *base = NULL;
    for (int i = 0; i < s_cues; i++) {
        const size_t len = strlen(s_cue[i].id);
        if (strncmp(asset_id, s_cue[i].id, len)) continue;
        if (!asset_id[len]) return s_cue[i].cues;
        if (asset_id[len] == '-') base = s_cue[i].cues;
    }
    return base;
}

int pe_imp_add_enemy_strength(const char *asset_id, int life, int power) {
    if (!asset_id || !strchr(asset_id, ':') || strlen(asset_id) >= PE_IMP_ID_MAX || life <= 0 || power < 0) return -1;
    int i = 0;
    while (i < s_strengths && strcmp(s_strength[i].id, asset_id)) i++;
    if (i == MAX_STRENGTHS) return -1;
    if (i == s_strengths) s_strengths++;
    snprintf(s_strength[i].id, sizeof s_strength[i].id, "%s", asset_id);
    s_strength[i].life = life, s_strength[i].power = power;
    return 0;
}

int pe_imp_enemy_strength(const char *asset_id, int *life, int *power) {
    char base[PE_IMP_ID_MAX];
    if (!asset_id) return -1;
    snprintf(base, sizeof base, "%s", asset_id);
    for (int pass = 0; pass < 2; pass++) {
        for (int i = 0; i < s_strengths; i++)
            if (!strcmp(s_strength[i].id, base)) {
                if (life) *life = s_strength[i].life;
                if (power) *power = s_strength[i].power;
                return 0;
            }
        char *last = strrchr(base, '/'), *dash = last ? strrchr(last, '-') : NULL;   /* a variant: its base model */
        if (!dash) break;
        *dash = 0;
    }
    return -1;
}

#define MAX_KINDS 256
static struct {
    char game[16];
    unsigned kind;
    char id[PE_IMP_ID_MAX];
    const PeImpEnemyStart *starts;
    PeImpEnemyBody body;
    unsigned next;
    PeImpEnemyMoveHints moves;
} s_kind[MAX_KINDS];
static int s_kinds;

int pe_imp_add_enemy_kind(const char *game, unsigned kind, const char *local_id) {
    if (!word_ok(game, 15) || !local_id || !*local_id || strlen(local_id) + strlen(game) + 1 >= PE_IMP_ID_MAX) return -1;
    int i = 0;
    while (i < s_kinds && !(s_kind[i].kind == kind && !strcmp(s_kind[i].game, game))) i++;
    if (i == MAX_KINDS) return -1;
    if (i == s_kinds) {
        s_kind[i].starts = NULL;
        s_kind[i].body = PE_IMP_ENEMY_UPRIGHT;
        s_kind[i].next = 0;
        s_kind[i].moves = (PeImpEnemyMoveHints){.attack = -1, .hurt = -1, .walk = -1, .die = -1};
        s_kinds++;
    }
    snprintf(s_kind[i].game, sizeof s_kind[i].game, "%s", game);
    snprintf(s_kind[i].id, sizeof s_kind[i].id, "%s", local_id);
    s_kind[i].kind = kind;
    return 0;
}

int pe_imp_enemy_kind_asset(const char *game, unsigned kind, char *asset_id, size_t n) {
    for (int i = 0; game && i < s_kinds; i++)
        if (s_kind[i].kind == kind && !strcmp(s_kind[i].game, game)) {
            if (asset_id && n) snprintf(asset_id, n, "%s:%s", game, s_kind[i].id);
            return 0;
        }
    return -1;
}

int pe_imp_set_enemy_starts(const char *game, unsigned kind, const PeImpEnemyStart *starts) {
    for (int i = 0; game && i < s_kinds; i++)
        if (s_kind[i].kind == kind && !strcmp(s_kind[i].game, game)) {
            s_kind[i].starts = starts;
            return 0;
        }
    return -1;
}

static int enemy_asset_kind(const char *asset_id) {
    const char *colon = asset_id ? strchr(asset_id, ':') : NULL;
    if (!colon) return -1;
    const size_t prefix = (size_t)(colon - asset_id);
    const char *dash = strrchr(colon + 1, '-');
    for (int i = 0; i < s_kinds; i++)
        if (strlen(s_kind[i].game) == prefix &&
            !strncmp(s_kind[i].game, asset_id, prefix) &&
            (!strcmp(s_kind[i].id, colon + 1) ||
             (dash && strlen(s_kind[i].id) == (size_t)(dash - colon - 1) &&
              !strncmp(s_kind[i].id, colon + 1, (size_t)(dash - colon - 1)))))
            return i;
    return -1;
}

const PeImpEnemyStart *pe_imp_enemy_starts(const char *asset_id) {
    const int i = enemy_asset_kind(asset_id);
    return i >= 0 ? s_kind[i].starts : NULL;
}

int pe_imp_enemy_model_allowed(const char *asset_id) {
    const char *colon = asset_id ? strchr(asset_id, ':') : NULL;
    if (!colon) return 0;
    const size_t prefix = (size_t)(colon - asset_id);
    for (int i = 0; i < s_kinds; i++)
        if (strlen(s_kind[i].game) == prefix && !strncmp(s_kind[i].game, asset_id, prefix))
            return enemy_asset_kind(asset_id) >= 0;
    return 1;
}

int pe_imp_set_enemy_next_form(const char *game, unsigned kind, unsigned next) {
    if (!game || kind == next) return -1;
    for (int i = 0; i < s_kinds; i++)
        if (s_kind[i].kind == kind && !strcmp(s_kind[i].game, game)) {
            s_kind[i].next = next;
            return 0;
        }
    return -1;
}

int pe_imp_enemy_next_form(const char *asset_id, char *out, size_t size) {
    const int i = enemy_asset_kind(asset_id);
    if (i < 0 || !s_kind[i].next) return -1;
    return pe_imp_enemy_kind_asset(s_kind[i].game, s_kind[i].next, out, size);
}

int pe_imp_set_enemy_move_hints(const char *game, unsigned kind, PeImpEnemyMoveHints hints) {
    for (int i = 0; game && i < s_kinds; i++)
        if (s_kind[i].kind == kind && !strcmp(s_kind[i].game, game)) {
            s_kind[i].moves = hints;
            return 0;
        }
    return -1;
}

PeImpEnemyMoveHints pe_imp_enemy_move_hints(const char *asset_id) {
    const int i = enemy_asset_kind(asset_id);
    return i < 0 ? (PeImpEnemyMoveHints){.attack = -1, .hurt = -1, .walk = -1, .die = -1} : s_kind[i].moves;
}

int pe_imp_enemy_moves_id(const char *asset_id, char *out, size_t size) {
    if (!asset_id || !out || !size) return -1;
    const PeImpEnemyMoveHints hints = pe_imp_enemy_move_hints(asset_id);
    const int written = snprintf(out, size, "%s/%s", asset_id, hints.bank ? hints.bank : "moves");
    return written < 0 || (size_t)written >= size ? -1 : 0;
}

int pe_imp_set_enemy_body(const char *game, unsigned kind, PeImpEnemyBody body) {
    if (body < PE_IMP_ENEMY_UPRIGHT || body > PE_IMP_ENEMY_SCENE) return -1;
    for (int i = 0; game && i < s_kinds; i++)
        if (s_kind[i].kind == kind && !strcmp(s_kind[i].game, game)) {
            s_kind[i].body = body;
            return 0;
        }
    return -1;
}

PeImpEnemyBody pe_imp_enemy_body(const char *asset_id) {
    const int i = enemy_asset_kind(asset_id);
    return i >= 0 ? s_kind[i].body : PE_IMP_ENEMY_UPRIGHT;
}

int pe_imp_add_target(const PeImpTarget *t) {
    if (!t || t->api.version != PE_IMP_API_VERSION || t->api.size != sizeof *t || !t->build || !t->module ||
        !t->verb || s_targets == MAX_TARGETS)
        return -1;
    for (int i = 0; i < s_targets; i++) if (s_target[i] == t || !strcmp(s_target[i]->module, t->module)) return -1;
    s_target[s_targets++] = t;
    return 0;
}

#define MAX_AUTOS 128
static const PeImpAuto *s_auto[MAX_AUTOS];
static int s_autos;

int pe_imp_add_auto(const PeImpAuto *a) {
    if (!a || !a->asset_id || !strchr(a->asset_id, ':') || !a->module || !a->disc || s_autos == MAX_AUTOS) return -1;
    for (int i = 0; i < s_autos; i++) if (!strcmp(s_auto[i]->asset_id, a->asset_id) && !strcmp(s_auto[i]->module, a->module)) return -1;
    s_auto[s_autos++] = a;
    return 0;
}
int pe_imp_autos(void) { return s_autos; }
const PeImpAuto *pe_imp_auto(int i) { return i >= 0 && i < s_autos ? s_auto[i] : NULL; }

int pe_imp_targets(void) { return s_targets; }
const PeImpTarget *pe_imp_target(int i) { return i >= 0 && i < s_targets ? s_target[i] : NULL; }

void pe_imp_registry_reset(void) {
    for (int i = 0; i < s_namings; i++) pj_free(s_naming[i].root);
    s_readers = s_namings = s_games = s_rigs = s_targets = s_autos = s_enemies = s_enemy_games = 0;
    s_strengths = s_kinds = s_cues = s_looses = 0;
    pe_imp_weapons_reset();
}
