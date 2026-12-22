/* RE2's map screen (pe_re_map.h), from ST_SUB00.C and STATUS.C. */
#include "pe_re_map.h"
#include "pe_re_game_re2.h"

#include <stdlib.h>
#include <string.h>

#include "pe_bytes.h"
#include "pe_imp_pictures.h"
#include "pe_re_game_pack.h"

#define PAGES_ID "re2:maps/all"
#define MARKS_ID "re2:maps/marks"

enum { FG_COMMON = 4, FG_CHANGED = 32, FG_OWNED = 33, FG_OPENED = PE_RE_FG_MAP_OPENED };   /* Common_flg, Map_c_flg[1], Map_i_flg */
enum { LEFT_FILL = 24 | 12 << 5 | 2 << 10 };                            /* amber: items left (not RE2's) */
enum { ROW0 = 0x1EA };                                                  /* ST0.TIM's first palette row (CLUT y) */
enum { MAP_ENTRY = 16, INFO_ENTRY = 8, ENTRIES = PE_IMP_EXE_MAP_ROOMS };

typedef struct { uint8_t u, v, w, h, seen, change, hide[2]; int16_t x, y, bx, by; } Room;
typedef struct { unsigned first, count, owned, picture; } Page;

static int common(const PeReSession *s, unsigned bit) { return pe_re_flag(&s->progress.flags, FG_COMMON, bit); }
static int scenario_b(const PeReSession *s) { return pe_re_flag(&s->progress.flags, PE_RE_FG_STATUS, 1); }
static int special_run(const PeReSession *s) { return pe_re_flag(&s->progress.flags, PE_RE_FG_STATUS, 6); }

int pe_re_map_page(const PeReSession *s) {
    const unsigned room = s->room;
    const int floor = s->floor;
    switch (s->stage) {
    case 0:
        if (room == 0x11 || room == 0x17 || (room == 0x12 && floor == 3)) return 4;
        if (room < 4) return 0;
        if (room < 8) return 1;
        if (room < 0x16) return 3;
        if (room == 0x16) return floor == 4 ? 3 : 2;
        return 0;
    case 1:
        return room == 0x1B ? 3 : room >= 0x11 ? 5 : 2;
    case 2:
        return room < 2 || room == 8 ? 5 : 6;
    case 3:
        if ((room == 0 || room == 1 || room == 3) && floor > 3) return 7;
        return room == 0xB || room == 2 || room == 9 ? 7 : 8;
    case 4:
        if (room < 3 || room == 8) return 9;
        if (scenario_b(s) && room == 3) return common(s, 0x62) ? 10 : 11;
        if (room == 5) {
            if (common(s, 0xBE)) return scenario_b(s) ? 13 : 16;
            if (common(s, 0x63)) return 12;
        }
        if (room > 5) return room == 9 ? 12 : 11;
        return 10;
    case 5:
        if (room == 1) return s->progress.flags.work[PE_RE_WORK_ROOM_OLD] == 0x602 ? 13 : 16;
        if (room == 3 && floor < 3) return 14;
        if (room == 0xE && s->camera == 1) return 17;
        if (room > 4) return room == 5 ? 15 : room < 0x12 ? 16 : 17;
        return 13;
    case 6:
        return common(s, 0x89) ? 19 : 18;
    default:
        return 0;
    }
}

unsigned pe_re_map_room(unsigned page, unsigned room) {
    switch (page) {
    case 0:  return room > 0x17 ? room - 0x14 : room;
    case 1:  return room - 4;
    case 2:  return room == 0x16 ? 0x11 : room;
    case 3:  return room == 0x1B ? 0xE : room > 0x11 ? room - 9 : room - 8;
    case 4:  return room == 0x17 ? 0 : room - 0x10;
    case 5:  return room == 8 ? 2 : room > 0x18 ? room - 0x10 : room < 0x11 ? room : room - 0xE;
    case 6:  return room > 8 ? room - 3 : room - 2;
    case 7:  return room == 9 ? 4 : room == 0xB ? 5 : room;
    case 8:
        if (room < 2 || room > 0x10) return room;
        return room < 6 ? room - 1 : room < 9 ? room - 2 : room < 0xB ? room - 3 : room - 4;
    case 9:  return room == 8 ? 3 : room;
    case 10: return room - 3;
    case 11: return room == 3 ? 0 : room - 5;
    case 12: return room != 9;
    case 13: case 18: return room;
    case 16: return room == 5 ? 0xC : room == 1 ? 0xB : room == 0x11 ? 2 : room - 6;
    case 17: return room == 0xE ? 6 : room - 0x12;
    case 19: return room != 3;
    default: return 0;
    }
}

/* Map_info[page]: its pointer as a place in the room table, which starts with page 0's rooms */
static int page_of(const uint8_t *t, unsigned page, Page *out) {
    const uint8_t *info = t + ENTRIES * MAP_ENTRY, *e = info + INFO_ENTRY * page;
    const uint32_t off = pe_le32(e) - pe_le32(info);
    *out = (Page){off / MAP_ENTRY, e[4], e[5], pe_le16(e + 6)};
    return off % MAP_ENTRY || out->first + out->count > ENTRIES || !out->count ? -1 : 0;
}

/* Room i of the page, with what STATUS.C's Status_init_m changes for who plays. Two of the sewer's rooms are
 * cut from other places on Claire's disc; the import holds whichever disc's table came last, so both are set. */
static Room room_of(const PeReSession *s, const uint8_t *t, unsigned page, const Page *p, unsigned i) {
    const uint8_t *e = t + MAP_ENTRY * (p->first + i);
    Room r = {e[0], e[1], e[2], e[3], e[12], e[13], {e[14], e[15]},
              (int16_t)pe_le16(e + 4), (int16_t)pe_le16(e + 6), (int16_t)pe_le16(e + 8), (int16_t)pe_le16(e + 10)};
    const int claire = s->player == 1;
    if (page == 6 && i == 5) {
        r.u = claire ? 0xD0 : 0x68, r.v = claire ? 0x10 : 0x78, r.change = claire ? 3 : 0;
    } else if (page == 6 && i == 8) {
        const int whole = !claire || scenario_b(s) || special_run(s);
        r.u = whole ? 48 : 40, r.v = whole ? 72 : 120, r.w = whole ? 40 : 20, r.h = whole ? 33 : 18;
        r.x = whole ? 103 : 123, r.y = whole ? 103 : 102;
    } else if (page == 17 && i == 4) {
        r.w = scenario_b(s) ? 44 : 95;
    }
    if (special_run(s) && ((page == 6 && (i < 3 || i == 9)) || (page == 5 && (i == 1 || i == 9 || i == 10)))) r.hide[1] = 0;
    return r;
}

static int changed(const PeReSession *s, unsigned bit) {
    if (bit == 4 && (special_run(s) || (s->player == 1 && scenario_b(s)))) return 1;   /* Status_init_m sets it */
    return pe_re_flag(&s->progress.flags, FG_CHANGED, bit);
}

static int seen(const PeReSession *s, unsigned bit) { return pe_re_flag(&s->progress.flags, PE_RE_FG_MAP, bit); }

/* Page 2's room 14 is drawn by which way its two halves stand (Map_c_flg 8, 9, 11, 12), not as the others.
 * The palette row, or 0 to leave it out. */
static unsigned turned_room(const PeReSession *s, int owned, Room *r) {
    const int left = changed(s, 0xC), right = changed(s, 0xB);
    unsigned row = 0;
    if (s->room == 14) {
        if (changed(s, 8)) row = left ? 0x1FA : 0x1FE, r->v = left ? 0x50 : 0x98;
        if (changed(s, 9)) row = right ? 0x1FA : 0x1FE, r->v = right ? 0x98 : 0x50;
        return row ? row : 0x1F6;
    }
    if (!seen(s, 0x2C) && !owned) return 0;
    r->v = right ? 0x98 : 0x50;
    return right ? (left ? 0x1F5 : 0x1FD) : (left ? 0x1FD : 0x1F2);
}

static void add(PeReMapView *v, const Room *r, unsigned row, int now, int left) {
    if (v->count >= PE_RE_MAP_PIECES || !r->w || !r->h) return;
    v->piece[v->count++] = (PeReMapPiece){r->u, r->v, r->w, r->h, (uint8_t)(row - ROW0), (uint8_t)now, (uint8_t)left, 0, r->x, r->y};
}

enum { KEYS_AT = 64 };     /* the keys' marks: 4 bits each, holding the key's place in the pack's list + 1 */

/* The first mark of a lock (a wide door has two), or -1. */
static int mark_of(const PeReSession *s, unsigned lock) {
    for (int i = 0; s->exe_tables.have_map_locks && i < PE_IMP_EXE_MAP_LOCKS; i++)
        if (s->exe_tables.map_locks[i][0] == lock) return i;
    return -1;
}

void pe_re_map_learn_key(PeReSession *s, unsigned lock_id, unsigned item) {
    const PeReGamePack *pack = pe_re_session_pack(s);
    /* RE2's door keys are items 0x58 to 0x63; 4 bits hold up to 0x66 */
    if (!pack || !pack->map_keys || item < pack->map_key_first || item >= pack->map_key_first + pack->map_keys) return;
    const unsigned first = pack->map_key_first;
    const int mark = mark_of(s, lock_id & 0x3F);
    for (unsigned k = 0; mark >= 0 && k < 4; k++)
        pe_re_flag_set(&s->progress.flags, PE_RE_FG_KEY, KEYS_AT + 4 * (unsigned)mark + k, (item - first + 1) >> k & 1);
}

static uint8_t learned_key(const PeReSession *s, unsigned mark) {
    const PeReGamePack *pack = pe_re_session_pack(s);
    unsigned n = 0;
    for (unsigned k = 0; k < 4; k++) n |= (unsigned)pe_re_flag(&s->progress.flags, PE_RE_FG_KEY, KEYS_AT + 4 * mark + k) << k;
    return (uint8_t)(n && pack && pack->map_keys ? pack->map_key_first + n - 1 : 0);
}

/* St_init_map_floor and St_disp_map_floor: a small bar over each locked door the game marks, once the page's
 * map is found and until the door is unlocked. It's cut from the page's own bottom line, in its key's colour.
 * The game blinks them; here they're steady. */
static void add_locks(const PeReSession *s, unsigned page, PeReMapView *v) {
    enum { NOT_FIRST = 0x40, NOT_B = 0x80, ROW = 0x1FC };
    const PeReFlags *f = &s->progress.flags;
    if (!s->exe_tables.have_map_locks || special_run(s) || !pe_re_flag(f, FG_OWNED, page)) return;
    for (unsigned i = 0; i < PE_IMP_EXE_MAP_LOCKS; i++) {
        const uint8_t *e = s->exe_tables.map_locks[i];
        if (e[1] != page || pe_re_flag(f, PE_RE_FG_KEY, e[0])) continue;
        if (scenario_b(s) ? e[2] & NOT_B || (e[2] & NOT_FIRST && s->player == 1) : e[2] & NOT_FIRST) continue;
        const Room r = {.u = (uint8_t)((e[2] & 3) * 8 + (e[3] ? 0 : 0x20)), .v = 0xF8, .w = 8, .h = 8,
                        .x = (int16_t)pe_le16(e + 4), .y = (int16_t)pe_le16(e + 6)};
        const unsigned before = v->count;
        add(v, &r, ROW, 0, 0);
        if (v->count == before) continue;
        v->locks++;
        if (mark_of(s, e[0]) == (int)i) v->piece[before].key = learned_key(s, i);
    }
}

int pe_re_map_view(const PeReSession *s, int page, PeReMapView *v) {
    /* map_up_floor and map_down_floor (ST_SUB00.C) */
    static const uint8_t k_up[PE_RE_MAP_PAGES] = {0, 0, 3, 4, 0, 2, 0, 0, 7, 0, 0, 0, 0, 0, 13, 14, 15, 16, 0, 0};
    static const uint8_t k_down[PE_RE_MAP_PAGES] = {0, 0, 5, 2, 3, 0, 0, 8, 0, 0, 0, 0, 0, 14, 15, 16, 17, 0, 0, 0};
    memset(v, 0, sizeof *v);
    if (!s || !s->game || !s->exe_tables.have_map) return -1;   /* the map's layout, read from the game's program */
    const uint8_t *t = s->exe_tables.map;
    const int here = pe_re_map_page(s), no = page < 0 ? here : page;
    Page p;
    if (no >= PE_RE_MAP_PAGES || page_of(t, (unsigned)no, &p)) return -1;
    const PeReFlags *f = &s->progress.flags;
    const int owned = pe_re_flag(f, FG_OWNED, p.owned);
    const unsigned now = no == here ? pe_re_map_room((unsigned)no, s->room) : ~0u;
    const unsigned id = s->player_id ? (unsigned)s->player_id : s->player;
    v->on = 1, v->page = (uint8_t)no, v->picture = (uint8_t)p.picture;
    if (k_up[no] && pe_re_flag(f, FG_OPENED, k_up[no])) v->up = k_up[no];
    if (k_down[no] && pe_re_flag(f, FG_OPENED, k_down[no])) v->down = k_down[no];
    for (unsigned i = 0; i < p.count; i++) {
        Room r = room_of(s, t, (unsigned)no, &p, i);
        const int turned = changed(s, r.change);
        unsigned row = (turned ? 0x1FA : 0x1F5) + (i == now);
        if (no == 2 && i == 14) {
            row = turned_room(s, owned, &r);
        } else if (i != now && !seen(s, r.seen)) {      /* the player's own room is always there */
            const uint8_t hide = r.hide[id & 1];
            if (!owned || (hide & 1 && !scenario_b(s)) || (hide & 2 && scenario_b(s))) continue;
            row = turned ? 0x1F7 : 0x1F2;
        }
        /* only a room been to has been looked at: its outline alone says nothing of items */
        if (row) add(v, &r, row, i == now, seen(s, r.seen) && pe_re2_room_left(f, r.seen));
        if (i == now) {
            v->arrow = 1;
            v->heading = (uint8_t)((((s->facing + 1024) & 4095) + 0x100) >> 9 & 7);   /* pe_re_facing_of undone */
            v->arrow_x = (int16_t)((((int32_t)s->x) + 28000) / 450 + r.bx);
            v->arrow_y = (int16_t)(-((((int32_t)s->z) + 28000) / 450) + r.by);
        }
    }
    static const Room k_label[2] = {{.w = 0x60, .h = 0x20, .x = 10, .y = 16},          /* the page's name and floor */
                                    {.u = 0x60, .w = 0x20, .h = 0x30, .x = 250, .y = 21}};
    add(v, &k_label[0], 0x1F1, 0, 0), add(v, &k_label[1], 0x1F1, 0, 0);
    add_locks(s, (unsigned)no, v);
    return 0;
}

int pe_re_map_art_there(const char *store) {
    PeImpRoomLogic *l = NULL;
    const int there = store && store[0] && !pe_imp_catalog_pictures(store, MARKS_ID, &l, NULL, 0) && l;
    free(l);
    return there;
}

void pe_re_map_art_clear(PeReMapArt *a) {
    free(a->pages), free(a->marks), free(a->rgba);
    memset(a, 0, sizeof *a);
}

static void plot(uint8_t *o, unsigned colour) {
    for (int k = 0; k < 3; k++) {
        const unsigned c = colour >> (5 * k) & 31;
        o[k] = (uint8_t)(c << 3 | c >> 2);
    }
    o[3] = 255;
}

static int compose(PeReMapArt *a, const PeReMapView *v) {
    enum { HEAD = 8 + 44 + 12, STRIDE = 128 };           /* a page's TIM (emit_pages4): 4 bits, 256 x 256 */
    uint32_t size = 0, npal = 0, pal_bytes = 0;
    const uint8_t *tim = pe_imp_picture_tim(a->pages, v->picture, &size);
    const uint8_t *pals = pe_imp_logic_section(a->pages, PE_IMP_PICTURE_PALS, &npal, &pal_bytes);
    if (!tim || size < HEAD + STRIDE * 256 || !pals || pal_bytes < 32 * npal) return -1;
    uint8_t *full = calloc(PE_RE_MAP_WIDE * PE_RE_MAP_TALL, 4);
    if (!full) return -1;
    int x0 = PE_RE_MAP_WIDE, y0 = PE_RE_MAP_TALL, x1 = 0, y1 = 0;
    for (unsigned i = 0; i < v->count && i < PE_RE_MAP_PIECES; i++) {
        const PeReMapPiece *p = &v->piece[i];
        if (p->pal >= npal) continue;
        for (int y = 0; y < p->h; y++)
            for (int x = 0; x < p->w; x++) {
                const int ox = p->x + x, oy = p->y + y;
                const unsigned u = (p->u + (unsigned)x) & 255, w = (p->v + (unsigned)y) & 255;
                const uint8_t two = tim[HEAD + STRIDE * w + u / 2];
                unsigned c = pe_le16(pals + 32 * p->pal + 2 * (u & 1 ? two >> 4 : two & 15));
                if (!c || ox < 0 || oy < 0 || ox >= PE_RE_MAP_WIDE || oy >= PE_RE_MAP_TALL) continue;   /* 0: see-through */
                if (p->left && !p->now && c & 0x8000) c = LEFT_FILL;   /* a room's floor: its colours' translucent one */
                plot(full + 4 * (oy * PE_RE_MAP_WIDE + ox), c);
                if (ox < x0) x0 = ox;
                if (oy < y0) y0 = oy;
                if (ox >= x1) x1 = ox + 1;
                if (oy >= y1) y1 = oy + 1;
            }
    }
    if (v->arrow && a->marks)
        for (int y = 0; y < 12 && y < (int)a->marks_h; y++)
            for (int x = 0; x < 12; x++) {
                const int ox = v->arrow_x + x, oy = v->arrow_y + y, sx = 12 * v->heading + x;
                if (sx >= (int)a->marks_w || ox < x0 || oy < y0 || ox >= x1 || oy >= y1) continue;
                const uint8_t *from = a->marks + 4 * ((size_t)y * a->marks_w + (size_t)sx);
                if (from[3]) memcpy(full + 4 * (oy * PE_RE_MAP_WIDE + ox), from, 4);
            }
    if (x1 <= x0) { free(full); return -1; }
    a->w = x1 - x0, a->h = y1 - y0, a->x0 = x0, a->y0 = y0;
    a->rgba = malloc((size_t)a->w * (size_t)a->h * 4);
    for (int y = 0; a->rgba && y < a->h; y++)
        memcpy(a->rgba + 4 * (size_t)y * (size_t)a->w, full + 4 * ((y0 + y) * PE_RE_MAP_WIDE + x0), 4 * (size_t)a->w);
    free(full);
    return a->rgba ? 0 : -1;
}

const uint8_t *pe_re_map_art(PeReMapArt *a, const char *store, const PeReMapView *v, int *w, int *h) {
    if (!v->on || !store || !store[0]) return NULL;
    if (!a->looked) {
        a->looked = 1;
        PeImpRoomLogic *marks = NULL;
        if (pe_imp_catalog_pictures(store, PAGES_ID, &a->pages, NULL, 0)) a->pages = NULL;
        if (!pe_imp_catalog_pictures(store, MARKS_ID, &marks, NULL, 0) && marks) {
            uint32_t size = 0;
            const uint8_t *tim = pe_imp_picture_tim(marks, 0, &size);
            if (tim) a->marks = pe_imp_tim_decode(tim, size, &a->marks_w, &a->marks_h);
        }
        free(marks);
    }
    if (!a->pages) return NULL;
    if (!a->rgba || memcmp(&a->view, v, sizeof *v)) {
        free(a->rgba), a->rgba = NULL;
        a->view = *v;
        if (compose(a, v)) return NULL;
    }
    *w = a->w, *h = a->h;
    return a->rgba;
}
