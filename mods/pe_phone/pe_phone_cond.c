/* Built-in game-state conditions for call files' `needs = ...` (Phase 2, design section 13).
 *
 *   aya.hp.low        current HP is below a third of max HP
 *   aya.ammo.low      equipped gun's loaded + reserve rounds are at most a quarter of its capacity
 *   aya.has.<item>    Aya's bag holds item <item> (numeric item id or lowercase slug of its name)
 *   bp.over.<n>       Aya's unspent BP is greater than n
 *   heard.<key>       call <key> has been heard this playthrough
 *   playthrough.first first playthrough (new_game_count == 0)
 *   playthrough.ex    EX Game playthrough (new_game_count > 0)
 */
#include <ctype.h>
#include <stdlib.h>
#include <string.h>

#include "pe_game.h"
#include "pe_gametext.h"
#include "pe_phone.h"

/* Lowercase slug of an item name: letters/digits kept, other runs collapsed to '_'. */
static void pe_slug(const char *src, char *out, size_t cap) {
    size_t n = 0;
    int sep = 0;
    for (; src && *src && n + 1 < cap; ++src) {
        const unsigned char c = (unsigned char)*src;
        if (isalnum(c)) {
            if (sep && n > 0 && n + 1 < cap) out[n++] = '_';
            sep = 0;
            if (n + 1 < cap) out[n++] = (char)tolower(c);
        } else {
            sep = 1;
        }
    }
    out[n] = 0;
}

static int pe_aya_hp_low(void) {
    if (!pe_save_loaded() || g_AyaSaveState.max_hp == 0) return 0;
    return (unsigned)g_AyaSaveState.current_hp * 3u < (unsigned)g_AyaSaveState.max_hp;
}

static int pe_aya_ammo_low(void) {
    const ItemDataRecord *w;
    int cap, total;
    if (!pe_save_loaded()) return 0;
    w = pe_equipped(0);
    if (!w || !w->iconId) return 0;
    cap = (int)w->baseStats[2] + (int)w->bonusStats[2];
    if (cap <= 0) return 0;                              /* melee / club: no ammo */
    total = (int)w->ammo + (int)w->reserveAmmo;
    return total * 4 <= cap;
}

static int pe_aya_has_item(const char *want) {
    char *end = NULL;
    long num;
    int is_num, i, limit;
    if (!pe_save_loaded() || !want || !*want) return 0;
    num = strtol(want, &end, 0);
    is_num = (end && *end == 0 && num > 0 && num < 0x100);
    limit = Inv_GetAyaSlotLimit();
    if (limit > 50) limit = 50;
    for (i = 0; i < limit; ++i) {
        const short slot = g_AyaSaveState.inventory_items[i];
        const ItemDataRecord *rec;
        unsigned id;
        if (slot <= 0) continue;
        rec = Inv_LookupItemRecord(slot);
        id = rec ? (unsigned)rec->itemId : (unsigned)slot;
        if (!id || id >= 0x100) continue;
        if (is_num) {
            if ((long)id == num) return 1;
        } else {
            const unsigned char *raw = (const unsigned char *)Text_LookupTable8(id - 1u);
            char ascii[64], slug[64];
            if (!raw) continue;
            pe_text_to_ascii(ascii, sizeof ascii, raw);
            pe_slug(ascii, slug, sizeof slug);
            if (!strcmp(slug, want)) return 1;
        }
    }
    return 0;
}

int pe_phone_builtin_condition(const char *name, int *holds, int *known) {
    if (!name || !*name) return 0;
    if (!strcmp(name, "aya.hp.low")) {
        *known = 1;
        *holds = pe_aya_hp_low();
        return 1;
    }
    if (!strcmp(name, "aya.ammo.low")) {
        *known = 1;
        *holds = pe_aya_ammo_low();
        return 1;
    }
    if (!strcmp(name, "playthrough.first")) {
        *known = 1;
        *holds = pe_save_loaded() && g_AyaSaveState.new_game_count == 0;
        return 1;
    }
    if (!strcmp(name, "playthrough.ex")) {
        *known = 1;
        *holds = pe_save_loaded() && g_AyaSaveState.new_game_count > 0;
        return 1;
    }
    if (!strncmp(name, "bp.over.", 8) && name[8]) {
        char *end = NULL;
        unsigned long n = strtoul(name + 8, &end, 10);
        if (end && *end == 0) {
            *known = 1;
            *holds = pe_save_loaded() && g_AyaSaveState.bonus_points > n;
            return 1;
        }
        return 0;
    }
    if (!strncmp(name, "aya.has.", 8) && name[8]) {
        *known = 1;
        *holds = pe_aya_has_item(name + 8);
        return 1;
    }
    if (!strncmp(name, "heard.", 6) && name[6]) {
        const char *key = name + 6;
        *known = pe_phone_calls()->find(key) != NULL;
        *holds = pe_phone_calls()->heard(key);
        return 1;
    }
    return 0;
}
