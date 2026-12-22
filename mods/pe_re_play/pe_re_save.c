/* The imported game's progress in the save. See pe_re_save.h. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pe_re_save.h"
#include "pe_bytes.h"
#include "pe_re_game_pack.h"

#define LOW_GROUPS 10                      /* stored whole */
#define ALL_GROUPS 36
#define HIGH_BYTES 16                      /* the first 128 bits of the others */
#define BOX_AT 1040                        /* v2 */
#define WORK_AT 1296
#define EQUIPPED_AT PE_RE_SAVE_SIZE_V2
#define WEAPONS_AT (EQUIPPED_AT + 2)
#define SAVES_AT PE_RE_SAVE_SIZE_V3        /* v4 */
#define BGM_AT PE_RE_SAVE_SIZE_V4          /* v5 */

static void put16(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v, p[1] = (uint8_t)(v >> 8); }
static void put32(uint8_t *p, uint32_t v) { put16(p, v & 0xFFFF), put16(p + 2, v >> 16); }

static int game_number(const PeReGame *g) {
    for (int i = 0; i < PE_RE_GAMES; i++) if (pe_re_game(i) == g) return i + 1;
    return 0;
}

static void encode(const PeReSession *s, const PeReProgress *p, int playing, uint8_t out[PE_RE_SAVE_SIZE]) {
    memset(out, 0, PE_RE_SAVE_SIZE);
    if (!s->game) return;
    out[0] = (uint8_t)game_number(s->game), out[1] = (uint8_t)((playing != 0) | PE_RE_SAVE_OWN_MAP), out[2] = (uint8_t)s->player;
    out[3] = (uint8_t)s->stage, out[4] = (uint8_t)s->room, out[5] = (uint8_t)s->camera;
    put16(out + 6, (uint32_t)(s->facing & 4095) | (uint32_t)(s->floor & 15) << 12);
    put32(out + 8, (uint32_t)(int32_t)lround(s->x)), put32(out + 12, (uint32_t)(int32_t)lround(s->z));
    memcpy(out + 16, p->unlocked, 32);
    for (int i = 0; i < p->held && i < PE_RE_POCKET_MAX; i++)
        put16(out + 48 + 4 * i, p->pocket[i].item), put16(out + 50 + 4 * i, p->pocket[i].count);
    for (int g = 0; g < LOW_GROUPS; g++) memcpy(out + 304 + 32 * g, p->flags.bits[g], 32);
    for (int g = LOW_GROUPS; g < ALL_GROUPS && g < PE_RE_FLAG_GROUPS; g++)
        memcpy(out + 624 + HIGH_BYTES * (g - LOW_GROUPS), p->flags.bits[g], HIGH_BYTES);
    for (int i = 0; i < p->boxed && i < PE_RE_BOX_MAX; i++)
        put16(out + BOX_AT + 4 * i, p->box[i].item), put16(out + BOX_AT + 2 + 4 * i, p->box[i].count);
    for (int i = 0; i < PE_RE_WORK; i++) put16(out + WORK_AT + 2 * i, (uint16_t)p->flags.work[i]);
    put16(out + EQUIPPED_AT, p->equipped_weapon);
    for (int i = 0; i < PE_RE_OWNED_WEAPONS; i++) {
        const PeReOwnedWeapon *weapon = &p->weapons[i];
        uint8_t *record = out + WEAPONS_AT + 6 * i;
        const uint16_t raw_ammo = weapon->item
            ? (uint16_t)((weapon->ammo_item & 0x7FFFu) | (weapon->stored ? PE_RE_SAVE_WEP_STORED : 0u))
            : 0u;
        put16(record, weapon->item);
        put16(record + 2, weapon->loaded);
        put16(record + 4, raw_ammo);
    }
    put16(out + SAVES_AT, p->save_count);
    out[SAVES_AT + 2] = p->save_area;
    out[SAVES_AT + 3] = (uint8_t)(pe_re_flag(&p->flags, PE_RE_FG_STATUS, 1) != 0);   /* STAT_SCENARIO_B */
    uint8_t bgm_count = 0;
    for (int i = 0; i < PE_RE2_BGM_ROOMS && bgm_count < PE_RE_SAVE_BGM_MAX; i++) {
        if (!s->bgm_overridden[i]) continue;
        uint8_t *slot = out + BGM_AT + 1 + 3 * bgm_count++;
        slot[0] = (uint8_t)i;
        put16(slot + 1, s->bgm_override[i]);
    }
    out[BGM_AT] = bgm_count;
}

void pe_re_save_encode(const PeReSession *s, int playing, uint8_t out[PE_RE_SAVE_SIZE]) {
    encode(s, &s->progress, playing, out);
}

void pe_re_save_encode_entry(const PeReSession *s, int playing, uint8_t out[PE_RE_SAVE_SIZE]) {
    encode(s, &s->entry, playing, out);
}

/* RE2's visited rooms as saved before v7 into its own numbering. The bits its scripts set themselves, 0x80 to
 * 0x8A, can't be told from stage 5's first rooms there, so they count as both. */
static void renumber_rooms(PeReFlags *f) {
    PeReFlags old = *f;
    memset(f->bits[PE_RE_FG_MAP], 0, 0xE0 / 8);            /* stages 1 to 7; what's past them is kept */
    for (unsigned bit = 0; bit < 0xE0; bit++) {
        if (!pe_re_flag(&old, PE_RE_FG_MAP, bit)) continue;
        const int own = pe_re2_map_bit(bit >> 5, bit & 31);
        if (own >= 0) pe_re_flag_set(f, PE_RE_FG_MAP, (unsigned)own, 1);
        if (bit >= 0x80 && bit <= 0x8A) pe_re_flag_set(f, PE_RE_FG_MAP, bit, 1);
    }
}

int pe_re_save_decode(const uint8_t in[PE_RE_SAVE_SIZE], PeReSaved *out) {
    memset(out, 0, sizeof *out);
    if (!in[0]) return 0;                                  /* no game */
    out->game = pe_re_game(in[0] - 1);
    if (!out->game || in[2] > 1) return -1;
    out->playing = in[1] & 1, out->player = in[2], out->stage = in[3], out->room = in[4], out->camera = in[5];
    out->facing = (int)pe_le16(in + 6) & 4095, out->floor = (int)(pe_le16(in + 6) >> 12);
    out->x = (int32_t)pe_le32(in + 8), out->z = (int32_t)pe_le32(in + 12);
    PeReProgress *p = &out->progress;
    memcpy(p->unlocked, in + 16, 32);
    for (int i = 0; i < PE_RE_POCKET_MAX; i++) {
        const uint16_t item = (uint16_t)pe_le16(in + 48 + 4 * i), count = (uint16_t)pe_le16(in + 50 + 4 * i);
        if (!item) break;
        p->pocket[p->held].item = item, p->pocket[p->held++].count = count;
    }
    for (int g = 0; g < LOW_GROUPS; g++) memcpy(p->flags.bits[g], in + 304 + 32 * g, 32);
    for (int g = LOW_GROUPS; g < ALL_GROUPS && g < PE_RE_FLAG_GROUPS; g++)
        memcpy(p->flags.bits[g], in + 624 + HIGH_BYTES * (g - LOW_GROUPS), HIGH_BYTES);
    const PeReGamePack *pack = pe_re_game_pack(out->game->game);
    if (!(in[1] & PE_RE_SAVE_OWN_MAP) && pack && pack->renumber_old_saves) renumber_rooms(&p->flags);
    for (int i = 0; i < PE_RE_BOX_MAX; i++) {
        const uint16_t item = (uint16_t)pe_le16(in + BOX_AT + 4 * i), count = (uint16_t)pe_le16(in + BOX_AT + 2 + 4 * i);
        if (!item) break;
        p->box[p->boxed].item = item, p->box[p->boxed++].count = count;
    }
    for (int i = 0; i < PE_RE_WORK; i++) p->flags.work[i] = (int16_t)pe_le16(in + WORK_AT + 2 * i);
    p->equipped_weapon = (uint16_t)pe_le16(in + EQUIPPED_AT);
    int equipped_found = !p->equipped_weapon;
    for (int i = 0; i < PE_RE_OWNED_WEAPONS; i++) {
        const uint8_t *record = in + WEAPONS_AT + 6 * i;
        PeReOwnedWeapon *weapon = &p->weapons[i];
        const uint16_t raw_ammo = (uint16_t)pe_le16(record + 4);
        weapon->item = (uint16_t)pe_le16(record);
        weapon->loaded = (uint16_t)pe_le16(record + 2);
        weapon->stored = (raw_ammo & PE_RE_SAVE_WEP_STORED) ? 1 : 0;
        weapon->ammo_item = (uint16_t)(raw_ammo & 0x7FFFu);
        if (!weapon->item) {
            if (weapon->loaded || raw_ammo) return -1;
            continue;
        }
        if (weapon->loaded > 999) return -1;
        for (int j = 0; j < i; j++) if (p->weapons[j].item == weapon->item) return -1;
        if (weapon->item == p->equipped_weapon) {
            if (weapon->stored) return -1; /* a stored weapon cannot be equipped */
            equipped_found = 1;
        }
    }
    if (!equipped_found) return -1;
    p->save_count = (uint16_t)pe_le16(in + SAVES_AT), p->save_area = in[SAVES_AT + 2];
    const unsigned bgm_count = in[BGM_AT];
    if (bgm_count > PE_RE_SAVE_BGM_MAX) return -1;
    for (unsigned i = 0; i < bgm_count; i++) {
        const uint8_t *slot = in + BGM_AT + 1 + 3 * i;
        if (slot[0] >= PE_RE2_BGM_ROOMS) return -1;
        out->bgm_overridden[slot[0]] = 1;
        out->bgm_override[slot[0]] = (uint16_t)pe_le16(slot + 1);
    }
    return 0;
}

int pe_re_save_decode_checkpoint(uint8_t bytes[PE_RE_SAVE_SIZE], size_t size, PeReSaved *out) {
    if (size != PE_RE_SAVE_SIZE && size != PE_RE_SAVE_SIZE_V4 && size != PE_RE_SAVE_SIZE_V3 &&
        size != PE_RE_SAVE_SIZE_V2 && size != PE_RE_SAVE_SIZE_V1) return -1;
    memset(bytes + size, 0, PE_RE_SAVE_SIZE - size);
    return pe_re_save_decode(bytes, out);
}

int pe_re_save_upgrade(void *candidate, const void *old, unsigned size, unsigned version) {
    if (!((version == 1 && size == PE_RE_SAVE_SIZE_V1) ||
          (version == 2 && size == PE_RE_SAVE_SIZE_V2) ||
          (version == 3 && size == PE_RE_SAVE_SIZE_V3) ||
          (version == 4 && size == PE_RE_SAVE_SIZE_V4) ||
          (version == 5 && size == PE_RE_SAVE_SIZE_V5) ||
          (version == 6 && size == PE_RE_SAVE_SIZE_V6))) return -1;
    memset(candidate, 0, PE_RE_SAVE_SIZE);
    memcpy(candidate, old, size);
    return 0;
}

int pe_re_session_resume(PeReSession *s, const char *store, const PeReSaved *saved, char *why, size_t n) {
    if (!saved->game) { snprintf(why, n, "no game in this save"); return -1; }
    if (pe_re_session_start(s, store, saved->game, saved->player, why, n)) return -1;
    s->progress = saved->progress;                        /* before the room's scripts run */
    memcpy(s->bgm_override, saved->bgm_override, sizeof s->bgm_override);
    memcpy(s->bgm_overridden, saved->bgm_overridden, sizeof s->bgm_overridden);
    free(s->logic), s->logic = NULL;                       /* no room before: not a door (the saved bookkeeping stays) */
    s->floor = saved->floor;
    if (pe_re_session_enter(s, store, saved->stage, saved->room, saved->camera, saved->x, saved->z, saved->facing, why, n)) {
        pe_re_session_end(s);
        return -1;
    }
    return 0;
}
