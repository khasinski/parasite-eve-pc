/* Room rules from the imported records. See pe_re_rules.h. */
#include <stdio.h>
#include <string.h>

#include "pe_re_rules.h"
#include "pe_re_session.h"

int pe_re_has(const PeReProgress *p, uint16_t item) {
    for (int i = 0; i < p->held; i++) if (p->pocket[i].item == item && p->pocket[i].count) return 1;
    return 0;
}

int pe_re_carries(const PeReProgress *p, uint16_t item) {
    for (int i = 0; i < p->held; i++) if (p->pocket[i].item == item) return 1;
    for (int i = 0; i < PE_RE_OWNED_WEAPONS; i++)
        if (item && p->weapons[i].item == item && !p->weapons[i].stored) return 1;
    return 0;
}

int pe_re_weapons_stored_count(const PeReProgress *p) {
    int n = 0;
    if (!p) return 0;
    for (int i = 0; i < PE_RE_OWNED_WEAPONS; i++)
        if (p->weapons[i].item && p->weapons[i].stored) n++;
    return n;
}

int pe_re_box_total_used(const PeReProgress *p) {
    return p ? p->boxed + pe_re_weapons_stored_count(p) : 0;
}

static int width_of(const PeReProgress *p, uint16_t item) {
    return p->slot_width ? p->slot_width(item) : 1;
}

int pe_re_slots_used(const PeReProgress *p) {
    int n = 0;
    for (int i = 0; i < p->held; i++) n += width_of(p, p->pocket[i].item);
    return n;
}

int pe_re_pocket_capacity(const PeReProgress *p) {
    const int cap = p && p->pocket_slots ? p->pocket_slots(p, p->player) : PE_RE_POCKET_SLOTS;
    return cap > 0 && cap <= PE_RE_POCKET_MAX ? cap : PE_RE_POCKET_SLOTS;
}

/* Two of an item share a slot when either comes in a count (ammo, ribbons); what comes one at a time
 * (keys, jewels, herbs) takes a slot each, so a script's item_lost takes one of them, not both. */
static int stacks(uint16_t held, uint16_t count) { return held > 1 || count > 1; }

int pe_re_give(PeReProgress *p, uint16_t item, uint16_t count) {
    for (int i = 0; i < p->held; i++)
        if (p->pocket[i].item == item && stacks(p->pocket[i].count, count)) { p->pocket[i].count = (uint16_t)(p->pocket[i].count + (count ? count : 1)); return 0; }
    if (pe_re_slots_used(p) + width_of(p, item) > pe_re_pocket_capacity(p) || p->held >= PE_RE_POCKET_MAX) return -1;
    p->pocket[p->held].item = item, p->pocket[p->held++].count = count ? count : 1;
    return 0;
}

int pe_re_get(PeReProgress *p, uint16_t item, uint16_t count) {
    if (pe_re_slots_used(p) + width_of(p, item) > pe_re_pocket_capacity(p) || p->held >= PE_RE_POCKET_MAX) return -1;
    const int at = width_of(p, item) == 2 ? 0 : p->held;          /* Shift_item(1): the rest move down two */
    memmove(&p->pocket[at + 1], &p->pocket[at], sizeof *p->pocket * (size_t)(p->held - at));
    p->pocket[at] = (PeReHeld){item, (uint8_t)count};
    p->held++;
    return 0;
}

static void drop_slot(PeReHeld *list, int *n, int i) {           /* Sort_item: the rest move up */
    memmove(&list[i], &list[i + 1], sizeof *list * (size_t)(*n - i - 1));
    (*n)--;
}

int pe_re_lose(PeReProgress *p, uint16_t item, uint16_t count) {
    for (int i = 0; i < p->held; i++)
        if (p->pocket[i].item == item) {
            /* SCE2.C Sce_Item_lost2: the count is a UCHAR, so taking more than held wraps it, and the
             * slot goes only at 0 (Sce_Item_lost, a count of 0 here, takes the whole slot) */
            uint16_t left = 0;
            if (count) left = p->pocket[i].count > count ? (uint16_t)(p->pocket[i].count - count)
                                                         : (uint8_t)(p->pocket[i].count - count);
            if (left) p->pocket[i].count = left;
            else drop_slot(p->pocket, &p->held, i);
            return 0;
        }
    return -1;
}

int pe_re_move_ammo(PeReProgress *p, const char *game, int (*credit)(const char *, uint16_t, unsigned)) {
    int moved = 0;
    if (!credit) return 0;
    for (int i = p->held - 1; i >= 0; i--) {
        const PeReHeld h = p->pocket[i];
        if (h.count && credit(game, h.item, h.count) == 1 && !pe_re_lose(p, h.item, h.count)) moved++;
    }
    return moved;
}

int pe_re_box_put(PeReProgress *p, int i) {
    if (i < 0 || i >= p->held) return -1;
    const PeReHeld h = p->pocket[i];
    int k = 0;
    while (k < p->boxed && !(p->box[k].item == h.item && stacks(p->box[k].count, h.count))) k++;
    if (k == p->boxed) {
        if (pe_re_box_total_used(p) >= PE_RE_BOX_MAX || p->boxed >= PE_RE_BOX_MAX) return -1;
        p->box[p->boxed++] = h;
    } else {
        p->box[k].count = (uint16_t)(p->box[k].count + h.count);
    }
    drop_slot(p->pocket, &p->held, i);
    return 0;
}

int pe_re_box_take(PeReProgress *p, int i) {
    if (i < 0 || i >= p->boxed || pe_re_give(p, p->box[i].item, p->box[i].count)) return -1;
    drop_slot(p->box, &p->boxed, i);
    return 0;
}

int pe_re_box_take_routed(PeReProgress *p, int i, const char *game, int (*weapon)(const char *, uint16_t, unsigned)) {
    if (i < 0 || i >= p->boxed) return -1;
    const int routed = weapon ? weapon(game, p->box[i].item, p->box[i].count) : 0;
    if (routed < 0) return -1;
    if (!routed) return pe_re_box_take(p, i);
    drop_slot(p->box, &p->boxed, i);
    return 0;
}

static int (*s_renamer)(uint16_t item, char *out, size_t n);
void pe_re_item_renamer(int (*fn)(uint16_t item, char *out, size_t n)) { s_renamer = fn; }

void pe_re_item_name(const PeImpRoomLogic *items, uint16_t item, char *out, size_t n) {
    if (!s_renamer || s_renamer(item, out, n)) pe_re_item_own_name(items, item, out, n);
}

void pe_re_item_own_name(const PeImpRoomLogic *items, uint16_t item, char *out, size_t n) {
    uint32_t count = 0;
    if (items && pe_imp_logic_section(items, PE_IMP_ITEM_NAME, &count, NULL))
        for (uint32_t i = 0; i < count; i++) {
            PeImpItemName name;
            if (!pe_imp_item_name(items, i, &name) && name.item == item && name.name[0]) {
                snprintf(out, n, "%.*s", (int)sizeof name.name, name.name);
                return;
            }
        }
    snprintf(out, n, "item %u", (unsigned)item);
}

/* Message `index` of the room's text (NUL-separated, in order), or NULL */
static const uint8_t *message_text(const PeImpRoomLogic *room, uint32_t index, uint32_t *left) {
    uint32_t records = 0, bytes = 0;
    const uint8_t *text = room ? pe_imp_logic_section(room, PE_IMP_LOGIC_TEXT, &records, &bytes) : NULL;
    if (!text || index >= records) return NULL;
    uint32_t at = 0;
    for (uint32_t k = 0; k < index && at < bytes; k++) {
        while (at < bytes && text[at]) at++;
        at++;
    }
    if (at >= bytes) return NULL;
    *left = bytes - at;
    return text + at;
}

static int hex_digit(uint8_t c) {
    return c >= '0' && c <= '9' ? c - '0' : c >= 'A' && c <= 'F' ? c - 'A' + 10 : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
}
/* The importer's choice marker: '@' and the code's two hex digits (RE2's FB p, pe_imp_rdt.c add_text).
 * No character of the games' tables is '@', so the marker can't be text. Its code, or -1. */
static int choice_marker(const uint8_t *t, uint32_t left) {
    if (left < 3 || t[0] != '@') return -1;
    const int hi = hex_digit(t[1]), lo = hex_digit(t[2]);
    return hi < 0 || lo < 0 ? -1 : hi << 4 | lo;
}

int pe_re_message(const PeImpRoomLogic *room, uint32_t index, char *out, size_t n) {
    uint32_t left = 0;
    const uint8_t *t = message_text(room, index, &left);
    if (!t || !n) return -1;
    size_t w = 0;
    int space = 1;                                         /* drop leading breaks, fold runs */
    for (uint32_t at = 0; at < left && t[at] && w + 1 < n; at++) {
        if (choice_marker(t + at, left - at) >= 0) { at += 2; continue; }   /* the question's choices aren't text */
        const char c = (char)t[at];
        if (c == '\n' || c == '#' || c == ' ') {
            if (!space) out[w++] = ' ', space = 1;
        } else {
            out[w++] = c, space = 0;
        }
    }
    while (w && out[w - 1] == ' ') w--;
    out[w] = 0;
    return w ? 0 : -1;
}

int pe_re_message_choice(const PeImpRoomLogic *room, uint32_t index) {
    uint32_t left = 0;
    const uint8_t *t = message_text(room, index, &left);
    for (uint32_t at = 0; t && at < left && t[at]; at++) {
        const int code = choice_marker(t + at, left - at);
        if (code >= 0) return code;
    }
    return -1;
}

/* A lock's state is the game's own door-lock flag (RE2: Key_flg, flag group 31, bit lock id & 0x3F,
 * which Sce_Door sets and room scripts read: SCE_AT.C), kept also in the progress list older saves
 * hold. Either one open means open. */
static int unlocked(const PeReProgress *p, uint8_t id) {
    return ((p->unlocked[id >> 3] >> (id & 7)) & 1) || pe_re_flag(&p->flags, PE_RE_FG_KEY, id & 0x3Fu);
}
static void unlock(PeReProgress *p, uint8_t id) {
    p->unlocked[id >> 3] |= (uint8_t)(1u << (id & 7));
    pe_re_flag_set(&p->flags, PE_RE_FG_KEY, id & 0x3Fu, 1);
}

PeReDoorAnswer pe_re_door_try(PeReProgress *p, const PeImpDoor *d, const PeImpRoomLogic *items, char *say, size_t n) {
    char key[48];
    if (n) *say = 0;
    if ((!d->lock_id && !d->lock_type) || unlocked(p, d->lock_id)) return PE_RE_DOOR_OPEN;
    if (d->lock_type == PE_RE_LOCK_BOLT) {
        unlock(p, d->lock_id);
        snprintf(say, n, "Unlocked the door.");
        return PE_RE_DOOR_UNLOCKED;
    }
    if (d->lock_type == PE_RE_LOCK_OTHER_SIDE) {
        snprintf(say, n, "It's locked from the other side.");
        return PE_RE_DOOR_LOCKED;
    }
    pe_re_item_name(items, d->lock_type, key, sizeof key);
    if (pe_re_has(p, d->lock_type)) {
        unlock(p, d->lock_id);
        snprintf(say, n, "Used the %s.", key);
        return PE_RE_DOOR_UNLOCKED;
    }
    snprintf(say, n, "It's locked. It needs the %s.", key);
    return PE_RE_DOOR_LOCKED;
}

static uint32_t taken_key(const PeImpRoomLogic *room, uint16_t flag) {
    return room->stage << 24 | (room->room & 0xFF) << 16 | flag;
}
static int was_taken(const PeReProgress *p, uint32_t key) {
    for (int i = 0; i < p->ntaken; i++) if (p->taken[i] == key) return 1;
    return 0;
}

int pe_re_zone_kind(const PeReScdRun *run, uint8_t id, int sce, uint8_t data[6]) {
    for (int i = run && run->ran ? run->nreset - 1 : -1; i >= 0; i--)
        if (run->reset[i].id == id) {
            if (data) memcpy(data, run->reset[i].data, 6);
            return run->reset[i].sce;
        }
    return sce;
}

static int live(const PeReScdRun *run, uint32_t at) { return !run || pe_re_scd_live(run, at); }

/* Gone once the player took it, or when the scripts ran and Item_aot_set found it taken then (SCE1.C sets
 * the zone's Id to Nothing at that moment; a flag set or cleared later doesn't change the zone) */
int pe_re_pickup_gone(const PeImpRoomLogic *room, const PeReScdRun *run, const PeReProgress *p, const PeImpPickup *pk) {
    return !pk->item || was_taken(p, taken_key(room, pk->flag)) || pe_re_scd_zone_nothing(run, pk->zone.id);
}

/* Pickup i of the room, there to be taken now? */
static int pickup_there(const PeImpRoomLogic *room, const PeReScdRun *run, const PeReProgress *p, uint32_t i, PeImpPickup *pk) {
    /* item_aot_set isn't guarded in RE2's scripts: the engine skips an item whose flag is set */
    return !pe_imp_logic_pickup(room, i, pk) && live(run, pk->at) && !pe_re_pickup_gone(room, run, p, pk) &&
           pe_re_zone_kind(run, pk->zone.id, pk->zone.sce, NULL) == pk->zone.sce;
}

int pe_re_pickups_left(const PeImpRoomLogic *room, const PeReScdRun *run, const PeReProgress *p) {
    uint32_t n = 0, flags[8] = {0};
    int left = 0;
    if (!room || !pe_imp_logic_section(room, PE_IMP_LOGIC_PICK, &n, NULL)) return 0;
    for (uint32_t i = 0; i < n; i++) {
        PeImpPickup pk;
        if (!pickup_there(room, run, p, i, &pk)) continue;
        const unsigned flag = pk.flag & 255;
        left += !(flags[flag >> 5] >> (flag & 31) & 1);
        flags[flag >> 5] |= 1u << (flag & 31);
    }
    return left;
}

int pe_re_pickup_at(const PeImpRoomLogic *room, const PeReScdRun *run, const PeReProgress *p, double x, double z,
                    PeImpPickup *out) {
    uint32_t n = 0;
    if (!room || !pe_imp_logic_section(room, PE_IMP_LOGIC_PICK, &n, NULL)) return -1;
    for (uint32_t i = 0; i < n; i++) {
        PeImpPickup pk;
        if (!pickup_there(room, run, p, i, &pk)) continue;
        if (pe_re_in_quad(pk.zone.x, pk.zone.z, x, z)) { if (out) *out = pk; return (int)i; }
    }
    return -1;
}

int pe_re_take_equipment_or_item(PeReProgress *p, const PeImpRoomLogic *room, const PeImpPickup *pk,
                                 const PeImpRoomLogic *items, char *say, size_t n, const char *game,
                                 PeRePickupRoute weapon, PeRePickupRoute ammo) {
    char name[48];
    pe_re_item_name(items, pk->item, name, sizeof name);
    if (pe_re_pickup_gone(room, NULL, p, pk)) return -1;
    int routed = -1;
    int weapon_granted = 0;
    if (p->ntaken < PE_RE_TAKEN_MAX) {
        routed = weapon ? weapon(game, pk->item, pk->count) : 0;
        weapon_granted = routed > 0;
        if (!routed && ammo) routed = ammo(game, pk->item, pk->count ? pk->count : 1);
    }
    if (routed == PE_RE_ROUTE_CAPPED) {                    /* the ammo carry cap: it waits here, whole */
        snprintf(say, n, "Can't carry any more %s.", name);
        return -1;
    }
    if (routed < 0 || (!routed && pe_re_give(p, pk->item, pk->count))) {
        snprintf(say, n, "No room for the %s.", name);
        return -1;
    }
    p->taken[p->ntaken++] = taken_key(room, pk->flag);
    pe_re_flag_set(&p->flags, p->item_group ? p->item_group : PE_RE_FG_ITEM, pk->flag, 1);
    if (pk->count > 1 && !weapon_granted) snprintf(say, n, "Picked up %u %s.", (unsigned)pk->count, name);
    else snprintf(say, n, "Picked up the %s.", name);
    return 0;
}

int pe_re_take_routed(PeReProgress *p, const PeImpRoomLogic *room, const PeImpPickup *pk,
                      const PeImpRoomLogic *items, char *say, size_t n, const char *game,
                      PeRePickupRoute credit) {
    return pe_re_take_equipment_or_item(p, room, pk, items, say, n, game, NULL, credit);
}

int pe_re_take(PeReProgress *p, const PeImpRoomLogic *room, const PeImpPickup *pk, const PeImpRoomLogic *items,
               char *say, size_t n) {
    return pe_re_take_routed(p, room, pk, items, say, n, NULL, NULL);
}

/* A message zone: a trigger of kind 4, or any live zone an aot_reset turned into one (a door that
 * now only says it's locked). */
int pe_re_message_at(const PeImpRoomLogic *room, const PeReScdRun *run, double x, double z) {
    uint32_t n = 0;
    if (!room) return -1;
    pe_imp_logic_section(room, PE_IMP_LOGIC_TRIG, &n, NULL);
    for (uint32_t i = 0; i < n; i++) {
        PeImpTrigger t;
        uint8_t data[6];
        if (pe_imp_logic_trigger(room, i, &t) || !live(run, t.at) || !(t.zone.sat & PE_RE_SAT_CHECK)) continue;
        memcpy(data, t.data, sizeof data);
        if (pe_re_zone_kind(run, t.zone.id, t.zone.sce, data) != PE_RE_SCE_MESSAGE) continue;
        if (pe_re_in_quad(t.zone.x, t.zone.z, x, z)) return data[0] | data[1] << 8;
    }
    pe_imp_logic_section(room, PE_IMP_LOGIC_DOOR, &n, NULL);
    for (uint32_t i = 0; i < n; i++) {
        PeImpDoor d;
        uint8_t data[6];
        if (pe_imp_logic_door(room, i, &d) || !live(run, d.at)) continue;
        if (pe_re_zone_kind(run, d.zone.id, d.zone.sce, data) != PE_RE_SCE_MESSAGE) continue;
        if (pe_re_in_quad(d.zone.x, d.zone.z, x, z)) return data[0] | data[1] << 8;
    }
    return -1;
}
