/* The "phonecalls" v2 service (the design's 10.1): v1's functions, plus call files from mods
 * (add_file), actions (add_action, run from phase 2), the phones the files define, and spots
 * offered by other games or mods (offer_spot). See pe_services.h. */
#include <stdio.h>
#include <string.h>

#include "pe_mod_host.h"
#include "pe_phone.h"

#define PE_PHONE_MAX_ACTIONS 32

static struct { char name[PE_PHONE_CONDITION_NAME]; int (*run)(const char *arg); } s_action[PE_PHONE_MAX_ACTIONS];
static int s_action_count;

static const char *pe_who(void) { return pe_mod_current() ? pe_mod_current() : PE_PHONE_MOD_ID; }

static int v2_add(const PePhoneCall *call) { return pe_phone_calls()->add(call); }
static const PePhoneCall *v2_find(const char *key) { return pe_phone_calls()->find(key); }
static const PePhoneCall *v2_pick(const PePhoneContext *x) { return pe_phone_calls()->pick(x); }
static int v2_heard(const char *key) { return pe_phone_calls()->heard(key); }
static void v2_reset(void) { pe_phone_calls()->reset(); }
static int v2_add_condition(const char *name, int (*holds)(void)) { return pe_phone_calls()->add_condition(name, holds); }

static int v2_add_file(const char *pack, const char *file, const char *text) {
    return pe_phone_packs_add_file(pack, file, text, pe_who());
}

static int v2_add_action(const char *name, int (*run)(const char *arg)) {
    int i;
    if (!pe_phone_condition_name_ok(name) || !run) { pe_mod_log(pe_who(), "phone action refused: bad name or no function"); return -1; }
    for (i = 0; i < s_action_count; ++i)
        if (!strcmp(s_action[i].name, name)) { pe_mod_log(pe_who(), "phone action %s refused: name taken", name); return -1; }
    if (s_action_count >= PE_PHONE_MAX_ACTIONS) { pe_mod_log(pe_who(), "phone action %s refused: full", name); return -1; }
    snprintf(s_action[s_action_count].name, sizeof s_action[0].name, "%s", name);
    s_action[s_action_count++].run = run;
    pe_mod_log(pe_who(), "phone action %s offered", name);
    return 0;
}

int pe_phone_action_known(const char *name) {
    int i;
    for (i = 0; name && i < s_action_count; ++i) if (!strcmp(s_action[i].name, name)) return 1;
    return 0;
}

void pe_phone_actions_run(const char *does) {
    char buf[512], *at, *comma;
    if (!does || !*does) return;
    snprintf(buf, sizeof buf, "%s", does);
    at = buf;
    while (*at) {
        char *item, *end, *sp, *arg = "";
        int i;
        while (*at == ' ' || *at == '\t' || *at == ',') ++at;
        if (!*at) break;
        comma = strchr(at, ',');
        if (comma) *comma = 0;
        item = at;
        end = item + strlen(item);
        while (end > item && (end[-1] == ' ' || end[-1] == '\t')) *--end = 0;
        sp = item;
        while (*sp && *sp != ' ' && *sp != '\t') ++sp;
        if (*sp) {
            *sp++ = 0;
            while (*sp == ' ' || *sp == '\t') ++sp;
            arg = sp;
        }
        for (i = 0; i < s_action_count; ++i)
            if (!strcmp(s_action[i].name, item)) {
                const int rc = s_action[i].run(arg);
                pe_mod_log(PE_PHONE_MOD_ID, "phone action %s(%s) -> %d", item, arg, rc);
                break;
            }
        if (!comma) break;
        at = comma + 1;
    }
}

static void pe_place_of(const PePhonePoint *pt, PePhonePlace *out) {
    const uint32_t size = out->struct_size;
    PePhonePlace p;
    memset(&p, 0, sizeof p);
    p.struct_size = (uint32_t)sizeof p;
    p.name = pt->name;
    p.place = pt->place;
    p.game = pt->game ? pt->game : pe_phone_default_game();
    p.rooms = pt->rooms;
    memcpy(out, &p, size < sizeof p ? size : sizeof p);  /* a caller built against a shorter struct */
    out->struct_size = size;
}

static int v2_find_phone(const char *name, PePhonePlace *out) {
    const PePhonePoint *pt = pe_phone_store_point(pe_phone_packs_store(), name);
    if (!pt || !out || out->struct_size < sizeof(uint32_t) + sizeof(const char *)) return -1;
    pe_place_of(pt, out);
    return 0;
}

static int v2_phone_at(const char *game, const char *room, PePhonePlace *out) {
    const PePhoneStore *st = pe_phone_packs_store();
    const char *def = pe_phone_default_game();
    const char *g = game && *game ? game : def;
    const int want = pe_phone_store_room_id(st, g, room);
    int i;
    if (want < 0 || !out || out->struct_size < sizeof(uint32_t) + sizeof(const char *)) return -1;
    for (i = 0; i < st->point_count; ++i) {
        const PePhonePoint *pt = &st->points[i];
        const char *at = pt->rooms;
        char tok[32];
        if (strcmp(pt->game ? pt->game : def, g) || !at) continue;
        while (*at) {
            int n = 0;
            while (*at == ' ' || *at == ',') ++at;
            while (at[n] && at[n] != ' ' && at[n] != ',') ++n;
            if (!n) break;
            snprintf(tok, sizeof tok, "%.*s", n, at);
            at += n;
            if (pe_phone_store_room_id(st, g, tok) == want) { pe_place_of(pt, out); return 0; }
        }
    }
    return -1;
}

static int v2_offer_spot(const PePhoneSpotOffer *o) {
    PePhoneSpot spot;
    const char *g;
    if (!o || o->struct_size < sizeof(uint32_t) + 2 * sizeof(const char *) || !o->room) return -1;
    g = o->game && *o->game ? o->game : pe_phone_default_game();
    memset(&spot, 0, sizeof spot);
    snprintf(spot.game, sizeof spot.game, "%s", g);
    snprintf(spot.room_name, sizeof spot.room_name, "%s", o->room);
    spot.room = pe_phone_store_room_id(pe_phone_packs_store(), g, o->room);
    if (o->struct_size >= sizeof *o) {
        spot.story = o->story;
        spot.day = o->day;
    }
    return pe_phone_flow_offer(&spot);
}

static const PePhoneCallsApiV2 s_api = {
    sizeof(PePhoneCallsApiV2), v2_add, v2_find, v2_pick, v2_heard, v2_reset, v2_add_condition,
    v2_add_file, v2_add_action, v2_find_phone, v2_phone_at, v2_offer_spot,
};

void pe_phone_v2_publish(const char *mod_id) { pe_service_publish("phonecalls", 2, &s_api, mod_id); }
