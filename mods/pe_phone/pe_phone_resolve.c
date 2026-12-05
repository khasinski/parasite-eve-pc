/* Matching names across every call file read (pe_phone_store_resolve).
 *
 * Each call's settings are completed in this order, strongest first: the call's own, its file's
 * [defaults], its pack's [defaults] (in the pack folder's pack.txt), its pool's defaults (and the
 * pool's parents'), then the built-in defaults. A pool's scope (day, story, tone, needs, rooms,
 * phones, areas, game) is also a gate: the call's own settings can narrow it, never widen it.
 * Phones and areas become the rooms the call can play at. The result fills the PePhoneCall view
 * the rest of the mod uses. Pure: no game state. */
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pe_phone_core.h"

#define PE_PROGRESS_MAX 16

typedef struct PeProgressRule {
    char name[32];
    unsigned min_v, max_v;
    int kind;
} PeProgressRule;

static char s_default_game[16] = "pe1";
static PeProgressRule s_progress[PE_PROGRESS_MAX];
static int s_progress_count;

const char *pe_phone_default_game(void) { return s_default_game[0] ? s_default_game : "pe1"; }

void pe_phone_set_default_game(const char *id) {
    snprintf(s_default_game, sizeof s_default_game, "%s", id && *id ? id : "pe1");
}

void pe_phone_progress_clear(void) { s_progress_count = 0; }

void pe_phone_progress_register(const char *name, unsigned min_v, unsigned max_v, int kind) {
    int i;
    if (!name || !*name) return;
    for (i = 0; i < s_progress_count; ++i) {
        if (!strcmp(s_progress[i].name, name)) {
            s_progress[i].min_v = min_v;
            s_progress[i].max_v = max_v;
            s_progress[i].kind = kind;
            return;
        }
    }
    if (s_progress_count >= PE_PROGRESS_MAX) return;
    snprintf(s_progress[s_progress_count].name, sizeof s_progress[0].name, "%s", name);
    s_progress[s_progress_count].min_v = min_v;
    s_progress[s_progress_count].max_v = max_v;
    s_progress[s_progress_count].kind = kind;
    ++s_progress_count;
}

static const PeProgressRule *pe_progress_rule(const char *name) {
    static const PeProgressRule k_pe1_story = {"pe1.story", 0, 0xFFFFu, PE_PROGRESS_STORY};
    static const PeProgressRule k_pe1_day = {"pe1.day", 1, 6, PE_PROGRESS_DAY};
    int i;
    if (!name || !*name) return NULL;
    for (i = 0; i < s_progress_count; ++i)
        if (!strcmp(s_progress[i].name, name)) return &s_progress[i];
    if (!s_progress_count && !strcmp(pe_phone_default_game(), "pe1")) {
        if (!strcmp(name, "pe1.story")) return &k_pe1_story;
        if (!strcmp(name, "pe1.day")) return &k_pe1_day;
    }
    return NULL;
}

int pe_phone_progress_kind(const char *name) {
    const PeProgressRule *rule = pe_progress_rule(name);
    return rule ? rule->kind : PE_PROGRESS_GENERIC;
}

typedef struct PeResolve {
    PePhoneStore *store;
    PePhoneProblem problem;
    void *user;
    const PePhoneMsg *msg;
    int bad;
} PeResolve;

static void pe_report(PeResolve *r, const char *fmt, const char *arg) {
    char what[240];
    snprintf(what, sizeof what, fmt, arg ? arg : "");
    if (r->problem) r->problem(r->user, r->store->files[r->msg->file].name, r->msg->line, what);
    r->bad = 1;
}

static int pe_ieq(const char *a, const char *b) {
    for (; *a && *b; ++a, ++b) if (tolower((unsigned char)*a) != tolower((unsigned char)*b)) return 0;
    return !*a && !*b;
}

/* The next space-separated word of `*at` into `tok`; 0 at the end. Doesn't change the list, so
 * lists can be walked inside each other (strtok can't). */
static int pe_word(const char **at, char *tok, size_t cap) {
    size_t n = 0;
    const char *s = *at;
    if (!s) return 0;
    while (*s == ' ') ++s;
    if (!*s) { *at = s; return 0; }
    while (*s && *s != ' ') { if (n + 1 < cap) tok[n++] = *s; ++s; }
    tok[n] = 0;
    *at = s;
    return 1;
}

/* ---- lookups ---- */

const PePhonePoint *pe_phone_store_point(const PePhoneStore *st, const char *name) {
    int i;
    for (i = 0; name && i < st->point_count; ++i) if (!strcmp(st->points[i].name, name)) return &st->points[i];
    return NULL;
}
const PePhoneArea *pe_phone_store_area(const PePhoneStore *st, const char *name) {
    int i;
    for (i = 0; name && i < st->area_count; ++i) if (!strcmp(st->areas[i].name, name)) return &st->areas[i];
    return NULL;
}
static int pe_pool_index(const PePhoneStore *st, const char *name) {
    int i;
    for (i = 0; name && i < st->pool_count; ++i) if (!strcmp(st->pools[i].name, name)) return i;
    return -1;
}
const PePhonePool *pe_phone_store_pool(const PePhoneStore *st, const char *name) {
    const int i = pe_pool_index(st, name);
    return i >= 0 ? &st->pools[i] : NULL;
}
const PePhonePack *pe_phone_store_pack(const PePhoneStore *st, const char *name) {
    int i;
    for (i = 0; name && i < st->pack_count; ++i) if (!strcmp(st->packs[i].name, name)) return &st->packs[i];
    return NULL;
}
const PePhoneCaller *pe_phone_store_caller(const PePhoneStore *st, const char *name) {
    int i;
    for (i = 0; name && i < st->caller_count; ++i) if (pe_ieq(st->callers[i].name, name)) return &st->callers[i];
    return NULL;
}

int pe_phone_store_call_count(const PePhoneStore *st) { return st->call_count; }

const PePhoneCall *pe_phone_store_call(const PePhoneStore *st, int index) {
    if (index < 0 || index >= st->call_count) return NULL;
    return st->calls[index].resolved && !st->calls[index].dropped ? &st->calls[index].call : NULL;
}

/* ---- completing settings ---- */

/* Copies into `e` every setting `src` gives that `e` doesn't, among `mask`. */
static void pe_fill(PePhoneSettings *e, const PePhoneSettings *src, uint32_t mask) {
    const uint32_t add = src->set & ~e->set & mask;
    if (!add) return;
    if (add & PE_SET_BIT(PE_SET_CALLER)) e->caller = src->caller;
    if (add & PE_SET_BIT(PE_SET_TONE)) e->tone = src->tone;
    if (add & PE_SET_BIT(PE_SET_DAY)) { e->day_from = src->day_from; e->day_to = src->day_to; }
    if (add & PE_SET_BIT(PE_SET_STORY)) { e->story_from = src->story_from; e->story_to = src->story_to; }
    if (add & PE_SET_BIT(PE_SET_WEIGHT)) e->weight = src->weight;
    if (add & PE_SET_BIT(PE_SET_ONCE)) e->once = src->once;
    if (add & PE_SET_BIT(PE_SET_PRIORITY)) e->priority = src->priority;
    if (add & PE_SET_BIT(PE_SET_KIND)) e->kind = src->kind;
    if (add & PE_SET_BIT(PE_SET_AFTER)) e->after = src->after;
    if (add & PE_SET_BIT(PE_SET_UNTIL)) e->until = src->until;
    if (add & PE_SET_BIT(PE_SET_NEEDS)) e->needs = src->needs;
    if (add & PE_SET_BIT(PE_SET_ROOMS)) e->rooms = src->rooms;
    if (add & PE_SET_BIT(PE_SET_PHONES)) e->phones = src->phones;
    if (add & PE_SET_BIT(PE_SET_AREAS)) e->areas = src->areas;
    if (add & PE_SET_BIT(PE_SET_POOL)) e->pool = src->pool;
    if (add & PE_SET_BIT(PE_SET_MEDIUM)) e->medium = src->medium;
    if (add & PE_SET_BIT(PE_SET_GAME)) e->game = src->game;
    if (add & PE_SET_BIT(PE_SET_PROGRESS)) {
        e->progress_name = src->progress_name;
        e->progress_from = src->progress_from;
        e->progress_to = src->progress_to;
    }
    if (add & PE_SET_BIT(PE_SET_DOES)) e->does = src->does;
    if (add & PE_SET_BIT(PE_SET_ASK)) e->ask_no = src->ask_no;
    if (add & PE_SET_BIT(PE_SET_GROUP)) e->group = src->group;
    if (add & PE_SET_BIT(PE_SET_DISC)) e->disc = src->disc;
    e->set |= add;
}

/* The pack a call belongs to: its file's pack folder, else its key's prefix. */
static void pe_pack_of(const PePhoneMsg *m, const PePhoneStore *st, char *out, size_t cap) {
    const char *slash;
    if (st->files[m->file].pack) { snprintf(out, cap, "%s", st->files[m->file].pack); return; }
    slash = strchr(m->call.key, '/');
    snprintf(out, cap, "%.*s", slash ? (int)(slash - m->call.key) : 0, m->call.key);
}

static const PePhoneFile *pe_pack_defaults(const PePhoneStore *st, const char *pack) {
    int i;
    for (i = 0; i < st->file_count; ++i)
        if (st->files[i].is_pack_file && st->files[i].has_defaults && st->files[i].pack && !strcmp(st->files[i].pack, pack))
            return &st->files[i];
    return NULL;
}

/* ---- rooms ---- */

#define PE_ROOM_SET 256
typedef struct PeRooms { short id[PE_ROOM_SET]; int n, any; } PeRooms;

static void pe_rooms_add(PeRooms *s, int id) {
    int i;
    for (i = 0; i < s->n; ++i) if (s->id[i] == id) return;
    if (s->n < PE_ROOM_SET) s->id[s->n++] = (short)id;
}

static int pe_room_name_ok(const char *s) {
    int n = 0;
    for (; s[n]; ++n)
        if (!((s[n] >= 'a' && s[n] <= 'z') || (s[n] >= 'A' && s[n] <= 'Z') || (s[n] >= '0' && s[n] <= '9') ||
              s[n] == '-' || s[n] == '_' || s[n] == '.'))
            return 0;
    return n > 0;
}

int pe_phone_store_room_id(const PePhoneStore *st, const char *game, const char *room) {
    char key[PE_PHONE_ROOM_NAME];
    char *end;
    long v;
    int i;
    if (!room || !*room) return -1;
    if (!game || !strcmp(game, "pe1")) {
        v = strtol(room, &end, 0);
        return *end || v < 1 || v >= PE_PHONE_ROOM_NAMED ? -1 : (int)v;
    }
    if (snprintf(key, sizeof key, "%s:%s", game, room) >= (int)sizeof key) return -1;
    for (i = 0; st && i < st->room_name_count; ++i) if (!strcmp(st->room_names[i], key)) return PE_PHONE_ROOM_NAMED + i;
    return -1;
}

/* A room token as `game` names it. Parasite Eve's are map numbers 1-999; another game's are its
 * own names (letters, digits, - _ .), each given an id the first time a file names it. */
static int pe_room_token(PeResolve *r, const char *game, const char *tok, int *id) {
    char *end;
    long v;
    if (game && strcmp(game, "pe1")) {
        PePhoneStore *st = r->store;
        if (!pe_room_name_ok(tok) || strlen(game) + strlen(tok) + 2 > PE_PHONE_ROOM_NAME) {
            pe_report(r, "rooms: %s is not a room name", tok);
            return 0;
        }
        *id = pe_phone_store_room_id(st, game, tok);
        if (*id < 0) {
            if (st->room_name_count >= PE_PHONE_STORE_ROOM_NAMES) { pe_report(r, "rooms: too many named rooms (at %s)", tok); return 0; }
            snprintf(st->room_names[st->room_name_count], PE_PHONE_ROOM_NAME, "%s:%s", game, tok);
            *id = PE_PHONE_ROOM_NAMED + st->room_name_count++;
        }
        return 1;
    }
    v = strtol(tok, &end, 0);
    if (*end || v < 1 || v > 999) { pe_report(r, "rooms: %s is not a room number", tok); return 0; }
    *id = (int)v;
    return 1;
}

static int pe_rooms_from_tokens(PeResolve *r, const char *game, const char *list, PeRooms *out) {
    char tok[64];
    const char *at = list;
    while (pe_word(&at, tok, sizeof tok)) {
        int id;
        if (!pe_room_token(r, game, tok, &id)) return 0;
        if (id > 0) pe_rooms_add(out, id);
        out->any = 0;
    }
    return 1;
}

/* A point's game: the one it names, else the active default game. */
static const char *pe_point_game(const PePhonePoint *pt) { return pt->game ? pt->game : pe_phone_default_game(); }

static int pe_rooms_from_points(PeResolve *r, const char **game, const char *list, PeRooms *out) {
    char tok[64];
    const char *at = list;
    while (pe_word(&at, tok, sizeof tok)) {
        const PePhonePoint *pt = pe_phone_store_point(r->store, tok);
        if (!pt) { pe_report(r, "phones: no phone or point is named %s", tok); return 0; }
        if (*game && strcmp(*game, pe_point_game(pt))) {
            char what[160];
            snprintf(what, sizeof what, "%s is in game %s, the call is in %s", tok, pe_point_game(pt), *game);
            pe_report(r, "phones: %s", what);
            return 0;
        }
        *game = pe_point_game(pt);
        out->any = 0;
        if (!pe_rooms_from_tokens(r, *game, pt->rooms, out)) return 0;
    }
    return 1;
}

static int pe_rooms_from_areas(PeResolve *r, const char **game, const char *list, PeRooms *out, int depth) {
    char tok[64];
    const char *at = list;
    if (!list) return 1;
    if (depth > 8) { pe_report(r, "areas: areas inside each other more than 8 deep (a loop?)%s", ""); return 0; }
    while (pe_word(&at, tok, sizeof tok)) {
        const PePhoneArea *a = pe_phone_store_area(r->store, tok);
        if (!a) { pe_report(r, "areas: no area is named %s", tok); return 0; }
        out->any = 0;
        if (!pe_rooms_from_points(r, game, a->phones, out)) return 0;
        if (!pe_rooms_from_areas(r, game, a->areas, out, depth + 1)) return 0;
    }
    return 1;
}

/* The rooms `s` allows: any (out->any) or the set its rooms, phones and areas name. */
static int pe_rooms_of(PeResolve *r, const PePhoneSettings *s, const char **game, PeRooms *out) {
    memset(out, 0, sizeof *out);
    out->any = 1;
    if (!pe_rooms_from_tokens(r, *game, s->rooms, out)) return 0;
    if (!pe_rooms_from_points(r, game, s->phones, out)) return 0;
    return pe_rooms_from_areas(r, game, s->areas, out, 0);
}

/* ---- one call ---- */

/* Narrows a range (0 0 = any) by a pool's. 0: nothing left. */
static int pe_narrow(long *from, long *to, long gfrom, long gto) {
    if (!gfrom && !gto) return 1;
    if (!*from && !*to) { *from = gfrom; *to = gto; return 1; }
    if (*from < gfrom) *from = gfrom;
    if (*to > gto) *to = gto;
    return *from <= *to;
}

static const char *pe_keep(PePhoneStore *st, const char *s) {
    const int n = (int)strlen(s);
    char *out;
    if (st->text_used + n + 1 > PE_PHONE_STORE_TEXT) return NULL;
    out = st->text + st->text_used;
    memcpy(out, s, (size_t)n + 1);
    st->text_used += n + 1;
    return out;
}

/* "park_wall" in pack pe1 is "pe1/park_wall". */
static const char *pe_full_key(PeResolve *r, const char *pack, const char *key) {
    char buf[160];
    if (!key || strchr(key, '/')) return key;
    snprintf(buf, sizeof buf, "%s/%s", pack, key);
    return pe_keep(r->store, buf);
}

/* The narrowest place or time settings name (the design's 5.3 levels). */
static int pe_level_of(const PePhoneSettings *e) {
    if ((e->set & (PE_SET_BIT(PE_SET_PHONES) | PE_SET_BIT(PE_SET_ROOMS))) && (e->phones || e->rooms)) return PE_LEVEL_PHONE;
    if ((e->set & PE_SET_BIT(PE_SET_AREAS)) && e->areas) return PE_LEVEL_AREA;
    if ((e->set & PE_SET_BIT(PE_SET_DAY)) && e->day_from) return PE_LEVEL_DAY;
    if ((e->set & PE_SET_BIT(PE_SET_STORY)) && (e->story_from || e->story_to)) return PE_LEVEL_DAY;
    if ((e->set & PE_SET_BIT(PE_SET_PROGRESS)) && e->progress_name && (e->progress_from || e->progress_to)) return PE_LEVEL_DAY;
    if ((e->set & PE_SET_BIT(PE_SET_DISC)) && e->disc) return PE_LEVEL_DISC;
    return PE_LEVEL_EVERYWHERE;
}

static int pe_resolve_one(PeResolve *r, PePhoneMsg *m) {
    PePhoneStore *st = r->store;
    const PePhoneFile *f = &st->files[m->file];
    const PePhoneFile *pd;
    const PePhonePack *pack;
    PePhoneSettings e = m->own, gate;
    PeRooms rooms, groom;
    char pack_name[64], needs[1024];
    const char *game;
    long a, b;
    int chain[8], depth = 0, i;

    memset(&gate, 0, sizeof gate);
    pe_pack_of(m, st, pack_name, sizeof pack_name);
    pack = pe_phone_store_pack(st, pack_name);
    if (pack && !pack->enabled) { m->dropped = 1; return 0; }        /* the pack is switched off: quietly */
    if (pack && pack->retired) {                                       /* a retired key can't come back */
        char tok[160], full[200];
        const char *at = pack->retired;
        while (pe_word(&at, tok, sizeof tok)) {
            if (strchr(tok, '/')) snprintf(full, sizeof full, "%s", tok);
            else snprintf(full, sizeof full, "%s/%s", pack_name, tok);
            if (!strcmp(m->call.key, full)) {
                pe_report(r, "[%s] is a retired key: saves remember it, so a new call needs a new key", m->call.key);
                return 0;
            }
        }
    }

    /* defaults: the file's, the pack's, then the pool's (and its parents') */
    if (f->has_defaults && !f->is_pack_file) pe_fill(&e, &f->defaults, ~0u);
    if ((pd = pe_pack_defaults(st, pack_name)) != NULL) pe_fill(&e, &pd->defaults, ~0u);
    if (pack && pack->pool && !(e.set & PE_SET_BIT(PE_SET_POOL))) { e.pool = pack->pool; e.set |= PE_SET_BIT(PE_SET_POOL); }
    /* format 1's crossover set calls join the crossover pool (chatter stays in general, so the
     * random draw is the same as before) */
    if (f->format < 2 && !(e.set & PE_SET_BIT(PE_SET_POOL)) && e.priority > 0 && e.needs && strstr(e.needs, "phone.crossovers") &&
        pe_pool_index(st, "crossover") >= 0) {
        e.pool = "crossover";
        e.set |= PE_SET_BIT(PE_SET_POOL);
    }
    m->level = (uint8_t)pe_level_of(&e);
    m->pool = -1;
    if (e.pool && strcmp(e.pool, "general")) {
        int at = pe_pool_index(st, e.pool);
        if (at < 0) { pe_report(r, "pool: no pool is named %s", e.pool); return 0; }
        m->pool = at;
        while (at >= 0) {
            for (i = 0; i < depth; ++i) if (chain[i] == at) { pe_report(r, "pool %s: its parents make a loop", st->pools[at].name); return 0; }
            if (depth == 8) { pe_report(r, "pool %s: more than 8 pools deep", e.pool); return 0; }
            chain[depth++] = at;
            pe_fill(&e, &st->pools[at].s, ~PE_SET_SCOPE);
            pe_fill(&gate, &st->pools[at].s, PE_SET_SCOPE);
            if (!st->pools[at].parent || !strcmp(st->pools[at].parent, "general")) break;
            {
                const int up = pe_pool_index(st, st->pools[at].parent);
                if (up < 0) { pe_report(r, "pool: no pool is named %s", st->pools[at].parent); return 0; }
                at = up;
            }
        }
    }

    /* the caller: a [caller] name, or the name as written */
    if (!e.caller) { pe_report(r, "call %s has no caller = ...", m->call.key); return 0; }
    {
        const PePhoneCaller *c = pe_phone_store_caller(st, e.caller);
        if (!c && !pe_phone_text_ok(e.caller)) { pe_report(r, "caller = %s: no [caller] has that name", e.caller); return 0; }
        m->call.caller = c ? c->display : e.caller;
    }

    /* the pool's gate */
    if (gate.set & PE_SET_BIT(PE_SET_TONE)) {
        if ((e.set & PE_SET_BIT(PE_SET_TONE)) && e.tone != gate.tone) { pe_report(r, "tone: outside its pool's (%s)", st->pools[m->pool].name); return 0; }
        e.tone = gate.tone;
        e.set |= PE_SET_BIT(PE_SET_TONE);
    }
    if ((gate.set & PE_SET_BIT(PE_SET_DISC)) && gate.disc) {
        if ((e.set & PE_SET_BIT(PE_SET_DISC)) && e.disc && e.disc != gate.disc) { pe_report(r, "disc: outside its pool's (%s)", st->pools[m->pool].name); return 0; }
        e.disc = gate.disc;
        e.set |= PE_SET_BIT(PE_SET_DISC);
    }
    a = e.day_from; b = e.day_to;
    if (!pe_narrow(&a, &b, gate.day_from, gate.day_to)) { pe_report(r, "day: outside its pool's days (%s)", st->pools[m->pool].name); return 0; }
    e.day_from = (int)a; e.day_to = (int)b;
    a = (long)e.story_from; b = (long)e.story_to;
    if (!pe_narrow(&a, &b, (long)gate.story_from, (long)gate.story_to)) { pe_report(r, "story: outside its pool's range (%s)", st->pools[m->pool].name); return 0; }
    e.story_from = (unsigned)a; e.story_to = (unsigned)b;
    /* Named progress rules registered by the active game adapter (e.g. pe1.story / pe1.day / pe2.chapter). */
    if (e.progress_name) {
        const PeProgressRule *rule = pe_progress_rule(e.progress_name);
        if (rule) {
            if (e.progress_from < rule->min_v || e.progress_to > rule->max_v) {
                char msg[96];
                snprintf(msg, sizeof msg, "progress %s: %u to %u", rule->name, rule->min_v, rule->max_v);
                pe_report(r, "%s", msg);
                return 0;
            }
            if (rule->kind == PE_PROGRESS_STORY) {
                a = (long)e.story_from; b = (long)e.story_to;
                if (!pe_narrow(&a, &b, (long)e.progress_from, (long)e.progress_to)) { pe_report(r, "progress: outside story range%s", ""); return 0; }
                e.story_from = (unsigned)a; e.story_to = (unsigned)b;
                e.progress_name = NULL; e.progress_from = e.progress_to = 0;
            } else if (rule->kind == PE_PROGRESS_DAY) {
                a = e.day_from; b = e.day_to;
                if (!pe_narrow(&a, &b, (long)e.progress_from, (long)e.progress_to)) { pe_report(r, "progress: outside day range%s", ""); return 0; }
                e.day_from = (int)a; e.day_to = (int)b;
                e.progress_name = NULL; e.progress_from = e.progress_to = 0;
            }
        }
    }
    if (gate.progress_name) {
        const PeProgressRule *rule = pe_progress_rule(gate.progress_name);
        if (rule && rule->kind == PE_PROGRESS_STORY) {
            a = (long)e.story_from; b = (long)e.story_to;
            if (!pe_narrow(&a, &b, (long)gate.progress_from, (long)gate.progress_to)) { pe_report(r, "progress: outside its pool's range (%s)", st->pools[m->pool].name); return 0; }
            e.story_from = (unsigned)a; e.story_to = (unsigned)b;
        } else if (rule && rule->kind == PE_PROGRESS_DAY) {
            a = e.day_from; b = e.day_to;
            if (!pe_narrow(&a, &b, (long)gate.progress_from, (long)gate.progress_to)) { pe_report(r, "progress: outside its pool's days (%s)", st->pools[m->pool].name); return 0; }
            e.day_from = (int)a; e.day_to = (int)b;
        } else if (!e.progress_name) {
            e.progress_name = gate.progress_name;
            e.progress_from = gate.progress_from;
            e.progress_to = gate.progress_to;
        } else if (!strcmp(e.progress_name, gate.progress_name)) {
            a = (long)e.progress_from; b = (long)e.progress_to;
            if (!pe_narrow(&a, &b, (long)gate.progress_from, (long)gate.progress_to)) { pe_report(r, "progress: outside its pool's range (%s)", st->pools[m->pool].name); return 0; }
            e.progress_from = (unsigned)a; e.progress_to = (unsigned)b;
        } else {
            pe_report(r, "progress: different counter from its pool's (%s)", st->pools[m->pool].name);
            return 0;
        }
    }
    snprintf(needs, sizeof needs, "%s%s%s", e.needs ? e.needs : "", e.needs && gate.needs ? " " : "", gate.needs ? gate.needs : "");

    /* the game and the rooms */
    {
        const char *def_game = pe_phone_default_game();
        game = e.game;
        if (gate.game) {
            if (game && strcmp(game, gate.game)) { pe_report(r, "game: outside its pool's (%s)", st->pools[m->pool].name); return 0; }
            game = gate.game;
        }
        if (!pe_rooms_of(r, &e, &game, &rooms)) return 0;
        {
            const char *ggame = game;
            if (!pe_rooms_of(r, &gate, &ggame, &groom)) return 0;
            if (game && ggame && strcmp(game, ggame)) { pe_report(r, "game: its phones and its pool's are in different games%s", ""); return 0; }
            if (!game) game = ggame;
            if (!groom.any) {
                if (rooms.any) rooms = groom;
                else {
                    PeRooms both;
                    int k;
                    memset(&both, 0, sizeof both);
                    for (i = 0; i < rooms.n; ++i)
                        for (k = 0; k < groom.n; ++k) if (rooms.id[i] == groom.id[k]) pe_rooms_add(&both, rooms.id[i]);
                    if (!both.n && (!game || !strcmp(game, def_game))) { pe_report(r, "rooms: none of its phones are among its pool's%s", ""); return 0; }
                    rooms = both;
                }
            }
        }
        if (!game) game = def_game;

        /* the view the rest of the mod uses */
        m->call.tone = (e.set & PE_SET_BIT(PE_SET_TONE)) ? e.tone : PE_CALL_SERIOUS;
        m->call.weight = (e.set & PE_SET_BIT(PE_SET_WEIGHT)) ? e.weight : 1;
        m->call.once = e.once;
        m->call.day_from = e.day_from;
        m->call.day_to = e.day_to;
        m->call.story_from = e.story_from;
        m->call.story_to = e.story_to;
        m->call.priority = e.priority;
        m->call.after = pe_full_key(r, pack_name, e.after);
        m->call.until = pe_full_key(r, pack_name, e.until);
        m->call.needs = needs[0] ? pe_keep(st, needs) : NULL;
        m->call.game = strcmp(game, def_game) ? game : NULL;
        m->call.medium = e.medium && strcmp(e.medium, "call") ? e.medium : NULL;
        m->call.progress_name = e.progress_name;
        m->call.progress_from = e.progress_from;
        m->call.progress_to = e.progress_to;
        m->call.does = e.does;
        m->call.group = e.group;
        m->call.ask_no = (e.set & PE_SET_BIT(PE_SET_ASK)) ? e.ask_no : 0;
        m->call.disc = e.disc;
        m->call.kind = (e.set & PE_SET_BIT(PE_SET_KIND)) ? e.kind
                     : f->format >= 2 ? (e.priority > 0 ? PE_CALL_KIND_STORY : PE_CALL_KIND_CHATTER)
                     : PE_CALL_KIND_AUTO;
        m->call.rooms = NULL;
        m->call.room_count = 0;
        if (!rooms.any) {                                          /* a room list, even an empty one: only there */
            if (st->room_count + rooms.n > PE_PHONE_STORE_ROOMS) { pe_report(r, "too many rooms in all the calls%s", ""); return 0; }
            m->call.rooms = &st->rooms[st->room_count];
            for (i = 0; i < rooms.n; ++i) st->rooms[st->room_count++] = rooms.id[i];
            m->call.room_count = rooms.n;
            if (!rooms.n && !strcmp(game, def_game)) { pe_report(r, "rooms: its phones have no rooms%s", ""); return 0; }
        }
    }
    m->fingerprint = pe_phone_fingerprint(&m->call);
    return 1;
}

int pe_phone_store_resolve(PePhoneStore *store, PePhoneProblem problem, void *user) {
    PeResolve r;
    int i, n = 0;
    memset(&r, 0, sizeof r);
    r.store = store;
    r.problem = problem;
    r.user = user;
    for (i = 0; i < store->call_count; ++i) {
        PePhoneMsg *m = &store->calls[i];
        if (m->resolved) continue;
        m->resolved = 1;
        r.msg = m;
        r.bad = 0;
        if (pe_resolve_one(&r, m) && !r.bad) ++n;
        else if (!m->dropped) {
            m->dropped = 1;
            if (r.bad) pe_report(&r, "call %s left out (see the lines above)", m->call.key);
            if (store->broken_count < PE_PHONE_STORE_BROKEN) {         /* the game's version can take its place */
                snprintf(store->broken[store->broken_count].what, sizeof store->broken[0].what, "%s", m->call.key);
                store->broken[store->broken_count++].file = m->file;
            }
        }
    }
    return n;
}

int pe_phone_store_pick_pools(const PePhoneStore *st, PePhonePickPool *out, int cap, int *prefer, int *boost) {
    int i, k, n = st->pool_count < cap ? st->pool_count : cap;
    if (prefer) *prefer = PE_PREFER_MIXED;
    for (k = 0; boost && k < PE_LEVEL_COUNT; ++k) boost[k] = 1;
    for (i = 0; i < n; ++i) {
        const PePhonePool *p = &st->pools[i];
        PePhonePickPool *o = &out[i];
        int at = i, depth;
        memset(o, 0, sizeof *o);
        o->parent = p->parent && strcmp(p->parent, "general") ? pe_pool_index(st, p->parent) : -1;
        if (o->parent >= n || o->parent == i) o->parent = -1;
        o->share = p->share > 0 ? p->share : 1;
        o->fallback = p->fallback;
        o->limit_per = p->limit_per;
        o->limit_count = p->limit_count;
        o->cooldown = p->cooldown;
        o->on = 1;
        for (depth = 0; at >= 0 && depth < 8; ++depth) {       /* the narrowest it or a parent sets */
            const int lv = pe_level_of(&st->pools[at].s);
            if (lv > o->level) o->level = lv;
            at = st->pools[at].parent && strcmp(st->pools[at].parent, "general") ? pe_pool_index(st, st->pools[at].parent) : -1;
        }
        if (!strcmp(p->name, "general")) {
            if (prefer && (p->opts & PE_OPT_BIT(PE_OPT_PREFER))) *prefer = p->prefer;
            for (k = 0; boost && (p->opts & PE_OPT_BIT(PE_OPT_BOOST)) && k < PE_LEVEL_COUNT; ++k) boost[k] = p->boost[k];
        }
    }
    return n;
}

int pe_phone_store_room_sets(PePhoneStore *st, PePhoneRoomSet *out, int cap) {
    PeResolve r;
    int i, n = 0;
    memset(&r, 0, sizeof r);
    r.store = st;
    for (i = 0; i < st->point_count + st->area_count && n < cap; ++i) {
        const int is_area = i >= st->point_count;
        const char *name = is_area ? st->areas[i - st->point_count].name : st->points[i].name;
        const char *game = NULL;
        PePhoneSettings s;
        PeRooms rooms;
        int k;
        memset(&s, 0, sizeof s);
        if (is_area) s.areas = name; else s.phones = name;
        if (!pe_rooms_of(&r, &s, &game, &rooms) || rooms.any || (game && strcmp(game, pe_phone_default_game()))) continue;
        out[n].area = is_area;
        out[n].name = name;
        out[n].count = rooms.n < PE_PHONE_ROOM_SET ? rooms.n : PE_PHONE_ROOM_SET;
        for (k = 0; k < out[n].count; ++k) out[n].rooms[k] = rooms.id[k];
        ++n;
    }
    return n;
}
