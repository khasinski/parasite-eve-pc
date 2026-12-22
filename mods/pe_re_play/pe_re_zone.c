/* RE2's zone check. See pe_re_zone.h. Follows bio2-ds SCE_AT.C's Sce_at_check in what it does
 * (read for behaviour, written here independently). */
#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "pe_re_zone.h"
#include "pe_re_session.h"

static const char *const k_kind_names[] = {
    "nothing", "door", "item", "normal", "message", "event", "flag", "water",
    "move", "save", "item box", "damage", "status", "drawer", "computer",
};
#define ZONE_KINDS (sizeof k_kind_names / sizeof *k_kind_names)

const char *pe_re_zone_kind_name(unsigned sce) { return sce < ZONE_KINDS ? k_kind_names[sce] : NULL; }
/* every kind RE2 has is handled: zone_act in pe_re_session.c, the mod for the handed ones */
int pe_re_zone_kind_handled(unsigned sce) { return sce < ZONE_KINDS; }

void pe_re_front(double x, double z, int facing, double *fx, double *fz) {
    const double a = (facing & 4095) * (acos(-1.0) / 2048.0);
    *fx = x - PE_RE_FRONT_REACH * sin(a);
    *fz = z - PE_RE_FRONT_REACH * cos(a);
}

int pe_re_zone_placed(const PeReScdRun *run, const PeImpZone *z, PeImpZone *out) {
    *out = *z;
    if (!(z->super & 0x80)) return 0;
    /* SCE_AT.C: 0x40, G.pEnemy[n] (0 the player, 1 the partner, 2 on the enemies); else Ob_model[n] */
    const int n = z->super & 0x3F, slot = z->super & 0x40 ? (n < 18 ? n : -1) : (n < 32 ? 18 + n : -1);
    /* SCE_AT.C reads an object's position whether or not it's enabled (one never placed is at 0, 0);
     * an enemy that isn't there has no work to read here */
    if (!run || slot < 0 || (slot < 18 && !run->works[slot][0])) return -1;
    for (int c = 0; c < 4; c++) {                          /* its points are from the object's position */
        out->x[c] = (int16_t)(z->x[c] + run->works[slot][PE_RE_MEMBER_POS_X]);
        out->z[c] = (int16_t)(z->z[c] + run->works[slot][PE_RE_MEMBER_POS_Z]);
    }
    return 0;
}

typedef struct {
    PeImpZone zone;
    PeReZoneHit hit;
} Candidate;

static int by_id(const void *a, const void *b) {
    const Candidate *x = a, *y = b;
    if (x->hit.id != y->hit.id) return x->hit.id < y->hit.id ? -1 : 1;
    if (x->hit.from != y->hit.from) return x->hit.from < y->hit.from ? -1 : 1;
    return x->hit.index < y->hit.index ? -1 : x->hit.index > y->hit.index;
}

/* the zone as the scripts left it: an aot_reset of its id gives its kind, check bits and data */
static void as_left(const PeReScdRun *run, const PeImpZone *z, const uint8_t data[6], uint32_t index,
                    PeReZoneFrom from, Candidate *c) {
    memset(c, 0, sizeof *c);
    c->zone = *z;
    c->hit.id = z->id, c->hit.sce = z->sce, c->hit.sat = z->sat, c->hit.from = from, c->hit.index = index;
    if (data) memcpy(c->hit.data, data, 6);
    for (int i = run && run->ran ? run->nreset - 1 : -1; i >= 0; i--)
        if (run->reset[i].id == z->id) {
            c->hit.sce = run->reset[i].sce, c->hit.sat = run->reset[i].sat;
            memcpy(c->hit.data, run->reset[i].data, 6);
            break;
        }
}

static int counts(const PeReScdRun *run, uint32_t at) { return !run || pe_re_scd_live(run, at); }

static int gather(const PeImpRoomLogic *room, const PeReScdRun *run, const PeReProgress *p, Candidate **out) {
    uint32_t nt = 0, nd = 0, np = 0;
    pe_imp_logic_section(room, PE_IMP_LOGIC_TRIG, &nt, NULL);
    pe_imp_logic_section(room, PE_IMP_LOGIC_DOOR, &nd, NULL);
    pe_imp_logic_section(room, PE_IMP_LOGIC_PICK, &np, NULL);
    Candidate *c = malloc(sizeof *c * (nt + nd + np + 1));
    int n = 0;
    if (!c) return 0;
    for (uint32_t i = 0; i < nt; i++) {
        PeImpTrigger t;
        if (!pe_imp_logic_trigger(room, i, &t) && counts(run, t.at)) as_left(run, &t.zone, t.data, i, PE_RE_FROM_TRIGGER, &c[n++]);
    }
    for (uint32_t i = 0; i < nd; i++) {
        PeImpDoor d;
        if (!pe_imp_logic_door(room, i, &d) && counts(run, d.at)) as_left(run, &d.zone, NULL, i, PE_RE_FROM_DOOR, &c[n++]);
    }
    for (uint32_t i = 0; p && i < np; i++) {               /* (no progress: no pickups, as Aot_on asks) */
        PeImpPickup pk;
        if (!pe_imp_logic_pickup(room, i, &pk) && counts(run, pk.at) && !pe_re_pickup_gone(room, run, p, &pk))
            as_left(run, &pk.zone, NULL, i, PE_RE_FROM_PICKUP, &c[n++]);
    }
    qsort(c, (size_t)n, sizeof *c, by_id);
    *out = c;
    return n;
}

int pe_re_zone_by_id(const PeImpRoomLogic *room, const PeReScdRun *run, const PeReProgress *p, uint8_t id,
                     PeReZoneHit *out) {
    Candidate *c = NULL;
    int found = -1;
    if (!room) return -1;
    const int n = gather(room, run, p, &c);
    for (int i = 0; i < n && found < 0; i++) if (c[i].hit.id == id) *out = c[i].hit, found = 0;
    free(c);
    return found;
}

static int zone_check_as(const PeImpRoomLogic *room, const PeReScdRun *run, const PeReProgress *p, double x, double z,
                         int facing, int floor, unsigned attribute, int manual, int16_t *work, PeReZoneHit *hits, int max) {
    Candidate *c = NULL;
    double fx, fz;
    int found = 0;
    if (!room) return 0;
    const int n = gather(room, run, p, &c);
    pe_re_front(x, z, facing, &fx, &fz);
    const unsigned want = manual ? PE_RE_SAT_MANUAL : 0;
    for (int i = 0; i < n; i++) {
        const PeReZoneHit *h = &c[i].hit;
        PeImpZone placed;
        if (pe_re_zone_placed(run, &c[i].zone, &placed)) continue;   /* on an object or enemy not there */
        const PeImpZone *zn = &placed;
        const int16_t old_f = work ? work[PE_RE_WORK_F_ATARI] : 0, old_u = work ? work[PE_RE_WORK_U_ATARI] : 0;
        if (!(h->sat & attribute) || (h->sat & PE_RE_SAT_MANUAL) != want) continue;
        if (!(zn->floor & 0x80) && zn->floor != floor) continue;
        if ((h->sat & PE_RE_SAT_UNDER) && pe_re_in_quad(zn->x, zn->z, x, z)) {
            if (work) work[PE_RE_WORK_U_ATARI] = h->id;
        } else if ((h->sat & PE_RE_SAT_FRONT) && pe_re_in_quad(zn->x, zn->z, fx, fz)) {
            if (work) work[PE_RE_WORK_F_ATARI] = h->id;
        } else {
            continue;
        }
        if (!h->sce) {                                     /* kind 0: an examine looks on; Nothing restores */
            if (!manual && work) work[PE_RE_WORK_F_ATARI] = old_f, work[PE_RE_WORK_U_ATARI] = old_u;
            continue;
        }
        if (found < max) {
            hits[found] = *h;
            hits[found].centre_x = (int16_t)(((int)zn->x[0] + zn->x[1] + zn->x[2] + zn->x[3]) / 4);
            hits[found].centre_z = (int16_t)(((int)zn->z[0] + zn->z[1] + zn->z[2] + zn->z[3]) / 4);
        }
        found++;
        if (manual) break;
    }
    free(c);
    return found < max ? found : max;
}

int16_t pe_re_zone_water(const PeImpRoomLogic *room, const PeReScdRun *run, double x, double z) {
    uint32_t nt = 0;
    if (!room) return 0;
    pe_imp_logic_section(room, PE_IMP_LOGIC_TRIG, &nt, NULL);
    for (uint32_t i = 0; i < nt; i++) {                    /* the zones in the order the game holds them */
        PeImpTrigger t;
        Candidate c;
        PeImpZone placed;
        if (pe_imp_logic_trigger(room, i, &t) || !counts(run, t.at)) continue;
        as_left(run, &t.zone, t.data, i, PE_RE_FROM_TRIGGER, &c);
        if (c.hit.sce != PE_RE_ZONE_WATER || pe_re_zone_placed(run, &c.zone, &placed)) continue;
        if (pe_re_in_quad(placed.x, placed.z, x, z)) return (int16_t)(c.hit.data[0] | c.hit.data[1] << 8);
    }
    return 0;
}

int pe_re_zone_check(const PeImpRoomLogic *room, const PeReScdRun *run, const PeReProgress *p, double x, double z,
                     int facing, int floor, int manual, int16_t *work, PeReZoneHit *hits, int max) {
    return zone_check_as(room, run, p, x, z, facing, floor, PE_RE_SAT_PLAYER, manual, work, hits, max);
}

int pe_re_zone_check_actor(const PeImpRoomLogic *room, const PeReScdRun *run, const PeReProgress *p, double x, double z,
                           int facing, int floor, unsigned attribute, int16_t *work) {
    return zone_check_as(room, run, p, x, z, facing, floor, attribute, 0, work, NULL, 0);
}

int pe_re_zone_check_object(const PeImpRoomLogic *room, const PeReScdRun *run, const PeReProgress *p, double x, double z,
                            int facing, int floor, int16_t *work, PeReZoneHit *hits, int max) {
    return zone_check_as(room, run, p, x, z, facing, floor, PE_RE_SAT_OBJECT, 0, work, hits, max);
}
