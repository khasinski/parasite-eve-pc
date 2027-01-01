/* Item randomizer: New Game shuffles what room chests, pickups and character gifts hand out, from a
 * six-digit seed picked under F1 > Randomizer (no difficulty to pick: the Hard rules). The game keeps the seed it started
 * with and the layout it gave (save records), so loading always gives the same layout, in a later version
 * of the game too; F1 changes only reach the next New Game. Battle drops, Wayne's Junk trades and the Chrysler Building stay vanilla.
 *
 * Other mods run beside it. What it relies on: its story gates have the last word on a key
 * (PE_HANDLED_STOP), a key counts as held in the bag or in the key pocket (pe_rand_holds), and an enemy's
 * own numbers go in before any mod that changes them looks (pe_rand_battle_register).
 *
 * How items move: when a room has loaded (PE_HOOK_SCENE_START, before its first frame; the room data
 * is in g_GameState.loaded_scene_assets in the disc's layout), the item operands of its spots are
 * rewritten in the loaded script, all or none per room. The game's own code then runs unchanged:
 * the full-bag swap, the item a chest keeps for the player, the opened bit, the "You got" popup.
 * Changing the id in Inv_AddItem instead would also catch steals, drops, unequips and the New Game
 * kit, and would turn the item a chest keeps for the player into the seed's item. A room whose
 * script isn't byte for byte what the table expects stays vanilla.
 *
 * Enemies (F1 > Randomizer > Randomize enemies, on top of the items, same seed): the seed's foe plan
 * (pe_rand_foes_generate) goes into the model and AI switches, which give each moved slot its foe's model,
 * animations and script at every load of its room; the slot keeps its stats. Real bosses stay and
 * appear in no other slot.
 * The game keeps whether it was started with enemies on (the "pe_randomizer.foes" record). */
#include "../host/pe_file_io.h"
#include <SDL3/SDL.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#include "pe_game.h"
#include "pe_item_table.h"
#include "pe_mod_host.h"
#include "pe_mod_menu.h"
#include "pe_save.h"
#include "pe_save_emission.h"
#include "pe_save_query.h"
#include "pe_extension_store.h"
#include "pe_services.h"
#include "pe1/asset_table.h"
#include "pe1/game_state.h"
#include "pe1/game_timers.h"
#include "pe1/inventory.h"
#include "pe1/inventory_slots.h"
#include "pe1/scene_room.h"
#include "pe1/script_queue.h"
#include "pe1/script_state.h"
#include "pe_randomizer.h"
#include "pe_rand_locks.h"
#include "pe_rand_spots.h"
#include "pe_rand_taken.h"
#include "pe_rand_foes.h"

#define MOD_ID "pe_randomizer"

/* What this game was started with: saved as the "pe_randomizer.run" record. */
typedef struct PeRandRun {
    uint8_t on, difficulty, logic, table;
    uint32_t seed;
} PeRandRun;
_Static_assert(sizeof(PeRandRun) == 8, "the saved record's layout");

static PeRandRun s_run, s_layout_for;
static uint16_t s_layout[PE_RAND_SPOTS];
static PeRandResult s_result;
static int s_layout_ready;
static int s_enabled, s_difficulty = PE_RAND_HARD, s_seed;   /* s_seed: six digits, 0..999999 */
static unsigned char s_room_warned[SCENE_ROOM_COUNT + 1];
/* Named only for a save from a build that still had difficulties. */
static const char *const s_rules_names[] = {", Easy rules", ", Medium rules", ""};
/* Enemies of this game: saved as the "pe_randomizer.foes" record (none in an older save: off). */
typedef struct PeRandFoesRun {
    uint8_t on, version, reserved[2];
} PeRandFoesRun;
_Static_assert(sizeof(PeRandFoesRun) == 4, "the saved record's layout");
static PeRandFoesRun s_foes_run;
static int s_foes_enabled;
/* The run's layout and foe plan as they are, saved as "pe_randomizer.items" and "pe_randomizer.plan": a later
 * version, whose generator gives the seed something else, goes on with these. count 0: none kept (a save from
 * before them), so the seed gives the layout, in the version it was made with only. A longer table changes a
 * record's size: raise the record's version and give it an upgrade() that reads the shorter one. */
typedef struct PeRandItems {
    uint16_t count, reserved;
    uint8_t item[PE_RAND_SPOTS];      /* by spot number */
} PeRandItems;
_Static_assert(sizeof(PeRandItems) == 200, "the saved record's layout: a new size needs a new record version");
enum { PE_RAND_PLAN_FOES = 320, PE_RAND_PLAN1_FOES = 259 };   /* the record's room; version 1's, as many as it had foes */
typedef struct PeRandPlan {
    uint16_t count;
    uint8_t low[PE_RAND_PLAN_FOES], high[PE_RAND_PLAN_FOES / 8];   /* by the run's version's foe numbers, 9 bits each */
} PeRandPlan;
_Static_assert(sizeof(PeRandPlan) == 362, "the saved record's layout: a new size needs a new record version");
_Static_assert(PE_RAND_FOES <= PE_RAND_PLAN_FOES, "a foe number is 9 bits, and the record has room for them");
static PeRandItems s_items;
static PeRandPlan s_kept_plan;
/* Both again in the save's companion file (host/pe_extension_store.h), only once the save itself has no room for
 * one of them: the other mods' data fills it quickly. */
typedef struct PeRandLayout {
    PeRandItems items;
    PeRandPlan plan;
} PeRandLayout;
_Static_assert(sizeof(PeRandLayout) == 562, "the saved section's layout: a new size needs a new section version");
static PeRandLayout s_spare;
static const PeExtensionSection s_spare_section = {"pe_randomizer/layout", 1, 1, sizeof s_spare, &s_spare, NULL, NULL, NULL};
static int s_spare_warned;
/* The hints this run asked for, saved as "pe_randomizer.hints" from the first one on: bit (item - 0xC8) of a key,
 * in `place` once its day and place were told, in `exact` once its spot was. */
typedef struct PeRandHints {
    uint32_t place, exact;
} PeRandHints;
_Static_assert(sizeof(PeRandHints) == 8, "the saved record's layout");
static PeRandHints s_hints;
/* The end screen (pe_rand_finish_scene): the finished run's numbers are taken, and the game has cleared it. */
#define PE_RAND_CMD_CLEARED 1117   /* INV_CMD_START_NEW_GAME: after the credits, before the Clear Data save's prompt */
static int s_finish_ready, s_finish_due;
static const PeSaveRecord s_record, s_foes_record, s_items_record, s_plan_record, s_hints_record;

/* New games use the Hard rules for now: F1 has no row for the difficulty, and the player is told of none. Saves
 * started on Easy or Medium keep theirs. Only the run test sets one, to keep the rest checked (-1: what a player
 * gets). */
void pe_rand_test_options(int difficulty) {
    if (difficulty >= 0) s_difficulty = difficulty;
}
static uint16_t s_plan[PE_RAND_FOES];
static unsigned s_plan_moved;
static int s_plan_given;       /* the switches hold this game's plan (tests force their own swaps otherwise) */

static uint32_t pe_rand_seed(void) {
    return s_seed >= 0 && s_seed <= 999999 ? (uint32_t)s_seed : 0;
}

/* The save's own layout into out (spots newer than it stay vanilla): 0 when it has none this build can use. */
static int pe_rand_kept_layout(uint16_t *out) {
    if (!s_items.count || s_items.count > PE_RAND_SPOTS || s_run.table < PE_RAND_SPOTS_SINCE ||
        s_run.table > PE_RAND_TABLE_VERSION || s_run.logic > PE_RAND_LOGIC_VERSION) return 0;
    for (unsigned i = 0; i < PE_RAND_SPOTS; ++i) out[i] = i < s_items.count ? s_items.item[i] : g_pe_rand_spots[i].vanilla;
    return !pe_rand_layout_kept(g_pe_rand_spots, s_items.count, out);
}

/* This build can play the run: its own version's (the seed gives the layout), or one whose layout is in the save. */
static int pe_rand_supported(void) {
    uint16_t kept[PE_RAND_SPOTS];
    if (s_run.difficulty >= PE_RAND_DIFFICULTIES) return 0;
    return (s_run.logic == PE_RAND_LOGIC_VERSION && s_run.table == PE_RAND_TABLE_VERSION) || pe_rand_kept_layout(kept);
}

/* The run's version is one whose plan this build knows, from the save or again from the seed. */
static int pe_rand_foes_supported(void) {
    return s_run.on && pe_rand_supported() && s_foes_run.on && s_foes_run.version >= PE_RAND_FOES_SINCE &&
           s_foes_run.version <= PE_RAND_FOES_VERSION;
}

/* The save's own plan into s_plan: 0 when it has none. */
static int pe_rand_kept_plan(void) {
    uint16_t foes[PE_RAND_FOES];
    const unsigned n = pe_rand_foes_of(g_pe_rand_foes, PE_RAND_FOES, s_foes_run.version, foes);
    if (!s_kept_plan.count || s_kept_plan.count > n) return 0;
    for (unsigned i = 0; i < PE_RAND_FOES; ++i) s_plan[i] = (uint16_t)i;
    for (unsigned k = 0; k < s_kept_plan.count; ++k) {
        const unsigned from = s_kept_plan.low[k] | (s_kept_plan.high[k / 8] >> (k % 8) & 1u) << 8;
        if (from < n) s_plan[foes[k]] = foes[from];
    }
    return 1;
}

/* The layout and the plan have a place in the next save: their records, or the companion file when one doesn't fit
 * (asked again at every room, as other mods' data grows). With neither the run still plays, in this version. */
static void pe_rand_keep_room(void) {
    int fit = 1;
    if (!s_run.on) return;
    if (s_items.count && pe_save_enable_record(&s_items_record) != PE_SAVE_EMISSION_OK) fit = 0;
    if (s_kept_plan.count && pe_save_enable_record(&s_plan_record) != PE_SAVE_EMISSION_OK) fit = 0;
    if (fit && !s_spare.items.count) return;
    if (pe_extension_enable(&s_spare_section) == PE_REG_OK) {
        s_spare.items = s_items;
        s_spare.plan = s_kept_plan;
    } else if (!fit && !s_spare_warned) {
        s_spare_warned = 1;
        pe_mod_log(MOD_ID, "no save space for the layout: only this version can play this game's items and enemies");
    }
}

/* The run's plan as its record has it, once. */
static void pe_rand_keep_plan(void) {
    if (s_kept_plan.count) return;
    uint16_t foes[PE_RAND_FOES], number[PE_RAND_FOES] = {0};
    const unsigned n = pe_rand_foes_of(g_pe_rand_foes, PE_RAND_FOES, s_foes_run.version, foes);
    for (unsigned k = 0; k < n; ++k) number[foes[k]] = (uint16_t)k;
    memset(&s_kept_plan, 0, sizeof s_kept_plan);
    for (unsigned k = 0; k < n; ++k) {
        const unsigned from = number[s_plan[foes[k]]];
        s_kept_plan.low[k] = (uint8_t)from;
        s_kept_plan.high[k / 8] |= (uint8_t)((from >> 8 & 1) << (k % 8));
    }
    s_kept_plan.count = (uint16_t)n;
}

/* This game's plan into the switches (they swap at each room load), or nothing when its enemies are vanilla. */
static void pe_rand_foes_apply(void) {
    if (s_plan_given) { pe_rand_model_clear(); pe_rand_ai_clear(); pe_rand_battle_clear(); }
    s_plan_given = 0;
    s_plan_moved = 0;
    if (!pe_rand_foes_supported()) return;
    if (pe_rand_kept_plan()) {
        s_plan_moved = pe_rand_foes_keep(g_pe_rand_foes, g_pe_rand_foe_ok[0], PE_RAND_FOES, s_plan);
    } else {
        s_plan_moved = pe_rand_foes_generate(g_pe_rand_foes, g_pe_rand_foe_ok[0], PE_RAND_FOES, s_run.seed, s_foes_run.version, s_plan);
        pe_rand_keep_plan();
    }
    pe_rand_model_clear();
    pe_rand_ai_clear();
    pe_rand_battle_clear();
    for (unsigned i = 0; i < PE_RAND_FOES; ++i) {
        const PeRandFoe *a = &g_pe_rand_foes[i], *b = &g_pe_rand_foes[s_plan[i]];
        if (s_plan[i] == i) continue;
        pe_rand_model_force(a->room, a->entity, b->room, b->entity);
        pe_rand_ai_force(a->room, a->entity, b->room, b->entity);
        /* the new foe keeps the slot's own numbers (HP, defense, speed, exp...) and attack power */
        pe_rand_battle_force(a->room, a->entity, a->room, a->entity);
        pe_rand_battle_attack(a->room, a->entity, b->room, b->entity);
    }
    s_plan_given = 1;
    pe_log("rand_foes", "seed=%06u version=%u moved=%u of %u", (unsigned)s_run.seed, (unsigned)s_foes_run.version,
           s_plan_moved, (unsigned)PE_RAND_FOES);
}

static int pe_is_key_item(unsigned id) { return (id >= 0x38 && id <= 0x3E) || (id >= 0xC8 && id <= 0xDC); }

/* Can sit in a pickup or gift: bag items and ammo, whose add fails only on a full bag, the same way
 * the spot's own item does. Not equipment (it also needs a free equipment record) or keys. */
static int pe_gift_safe(unsigned id) {
    ItemDataRecord *item;
    if (!id || id > 0xFF || pe_is_key_item(id) || !(item = Item_LookupBaseData(id - 1))) return 0;
    return item->kind == 10 || (item->kind >= 12 && item->kind <= 18);
}

static const char *pe_item_name(unsigned id) {
    for (unsigned i = 0; i < PE_ITEM_COUNT; ++i)
        if (pe_item_ids[i] == id) return pe_item_names[i];
    return "?";
}

/* As the game shows it: the table tells items of one name apart by their id ("DEFENSE 1 29"). */
static const char *pe_item_shown(char *out, size_t size, unsigned id) {
    char tail[8];
    size_t length, cut = (size_t)snprintf(tail, sizeof tail, " %02X", id);
    snprintf(out, size, "%s", pe_item_name(id));
    length = strlen(out);
    if (length <= cut || strcmp(out + length - cut, tail)) return out;
    for (unsigned i = 0; i < PE_ITEM_COUNT; ++i)
        if (strlen(pe_item_names[i]) == length - cut && !strncmp(pe_item_names[i], out, length - cut)) { out[length - cut] = 0; break; }
    return out;
}

/* The run's layout as its record has it. */
static void pe_rand_keep_layout(void) {
    memset(&s_items, 0, sizeof s_items);
    for (unsigned i = 0; i < PE_RAND_SPOTS; ++i) s_items.item[i] = (uint8_t)s_layout[i];
    s_items.count = PE_RAND_SPOTS;
}

static int pe_rand_ready(void) {
    if (!s_run.on || !pe_rand_supported()) return 0;
    if (!s_layout_ready || memcmp(&s_layout_for, &s_run, sizeof s_run)) {
        if (pe_rand_kept_layout(s_layout)) {
            memset(&s_result, 0, sizeof s_result);
            for (unsigned i = 0; i < PE_RAND_SPOTS; ++i)
                s_result.keys_moved += (g_pe_rand_spots[i].flags & PE_RAND_KEY) && s_layout[i] != g_pe_rand_spots[i].vanilla;
            s_result.keys_locked = !s_result.keys_moved;
        } else {
            pe_rand_generate(g_pe_rand_spots, PE_RAND_SPOTS, s_run.seed, s_run.difficulty, pe_gift_safe, s_layout, &s_result);
            pe_rand_keep_layout();
        }
        s_layout_for = s_run;
        s_layout_ready = 1;
        memset(s_room_warned, 0, sizeof s_room_warned);
        pe_log("rand_layout", "seed=%06u difficulty=%u tries=%u keys_moved=%u fallback=%d keys_locked=%d",
               (unsigned)s_run.seed, (unsigned)s_run.difficulty, s_result.attempts, s_result.keys_moved,
               s_result.fallback, s_result.keys_locked);
    }
    return 1;
}

static uint32_t pe_get32(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }
static void pe_put32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24); }

static int pe_rand_scene(void *ctx, void *user) {
    uint8_t *room = (uint8_t *)g_GameState.loaded_scene_assets;
    int map = pe_room_number();
    unsigned first = 0, end, patched = 0;
    size_t bytes;
    (void)ctx;
    (void)user;
    if (!room || map < 1 || map > SCENE_ROOM_COUNT || !pe_rand_ready()) return 0;
    pe_rand_keep_room();
    while (first < PE_RAND_SITES && g_pe_rand_sites[first].map < map) ++first;
    for (end = first; end < PE_RAND_SITES && g_pe_rand_sites[end].map == map; ++end) {}
    if (first == end) return 0;
    bytes = (size_t)g_RoomSectorTable[map - 1].roomSectors * 2048;
    /* all or none: a half-patched room could give one version of a spot's item and not the other */
    for (unsigned i = first; i < end; ++i) {
        const PeRandSite *s = &g_pe_rand_sites[i];
        int same = s->at <= bytes && bytes - s->at >= 16;
        for (unsigned w = 0; same && w < 4; ++w) {
            uint32_t have = pe_get32(room + s->at + 4 * w);
            same = have == s->expect[w] || (w == 2u + s->operand && have == s_layout[s->spot]);
        }
        if (!same) {
            if (!s_room_warned[map]) {
                s_room_warned[map] = 1;
                pe_mod_log(MOD_ID, "M%03d: script differs from the table at +%06X; its items stay vanilla",
                           map, (unsigned)s->at);
            }
            return 0;
        }
    }
    for (unsigned i = first; i < end; ++i) {
        const PeRandSite *s = &g_pe_rand_sites[i];
        pe_put32(room + s->at + 8 + 4 * s->operand, s_layout[s->spot]);
        patched += s_layout[s->spot] != g_pe_rand_spots[s->spot].vanilla;
    }
    pe_log("rand_room", "map=%d sites=%u changed=%u", map, end - first, patched);
    return 0;
}

/* Ways back on Hard, from Day 2 on: Carnegie Hall and its sewer, and the hospital's power cut, are
 * places the story leaves only one way, so their chests would be gone for a key that comes later.
 * The mod can't add a door, so an existing one leads somewhere else: a door is op 49 with its target
 * room's scene token as the one immediate operand, rewritten here when the room starts (same check as
 * the item sites). Aya's spot in a room comes from V0x1, which the old room set for the door's old
 * target; the new room gets a value one of its own ways in sets, when the room Aya left had a moved door. */
typedef struct PeRandDoor {
    uint16_t from;
    uint32_t at;           /* the door step, from the room's task block (the step listing's offset) */
    uint16_t old, to;      /* the room it led to, the room it leads to now */
    uint32_t came;         /* V0x1 in the new room */
    const char *what;      /* for the spoiler */
} PeRandDoor;
static const PeRandDoor s_doors[] = {
    {24, 0x1F5C, 0, 378, 0x17A, "Carnegie Hall front (later days): the right-hand map door leads to the lobby"},
    {378, 0x770, 1, 24, 0x18, "Carnegie Hall lobby: the street door leads back to the front (later days)"},
    {27, 0xB80, 26, 12, 0xC, "Carnegie Hall sewer: the door back to M026 leads to backstage"},
    {320, 0xC10, 329, 127, 0x7E, "Hospital power cut: the shortcut door to M329 leads to the first-floor hall M127"},
};
#define PE_RAND_DOOR_COUNT (sizeof s_doors / sizeof *s_doors)

/* Story flags Hard sets when a room starts, from a story value (V0x4a) on: a door that only a one-time
 * event opens, which the key walks went through (tools/hardwalk.py; no run sets the flag once it's missed). */
typedef struct PeRandFlag {
    uint16_t map;
    uint8_t var;           /* V0x.. */
    uint32_t bits;
    uint16_t from;         /* V0x4a */
} PeRandFlag;

static const PeRandFlag s_flags[] = {
    {94, 0x19, 0x20, 0x190},   /* Soho M094 from Day 3: the door to M095 (chests 49-52), opened by M094's event */
};
#define PE_RAND_FLAG_COUNT (sizeof s_flags / sizeof *s_flags)
#define PE_RAND_DAY2 0x88u             /* V0x4a: Day 1 is over */
static int s_door_moved = -1;          /* the moved door of the room that started last, or -1 */

static uint32_t pe_room_token(unsigned map) {
    char name[8];
    snprintf(name, sizeof name, "m%04ui", map);
    return (uint32_t)Text_ParseBase32Id((signed char *)name);
}

/* Doors that test a story flag a key's own pickup sets, not the key: that flag is also the pickup's
 * done-guard, so it stays the pickup's, and the doors test a V0x19 bit no room uses instead (spottable.py's
 * rule), set at the room's start when Aya holds the key. Never the spot's flag: that is set by whatever item the
 * spot now gives, so it would open the door without the key.
 * - The Theater keys on Hard: M012's doors to M014/M016/M018/M022 (V0x18 0x20, the Dressing Room Key's)
 *   and M319 (0x80000, the Rehearsal Room Key's). No Theater key can be in M012 itself.
 * - The Blue Cardkey: M339's door to M329 tests V0x41 0x2, set by its vanilla spot in M328 (spot 180)
 *   whatever item that now gives, so a moved card met "need the Blue Cardkey" at the door. The door
 *   takes the card and sets V0x42 0x20 (its open-after flag, tested before these), and no spot is in M339.
 * - The St. Francis Key: M321's door to M327 tests V0x41 0x1, set by its vanilla spot in M325 (spot 179, also
 *   that gift's done-guard). Two tests pick the door's locked or open handler at the room's start, five pick
 *   whether a way out of M321 sets V0x41 0x400000 (read in M320 / M321 / M323): all seven follow the key.
 *   The door's unlock scene takes the key and sets V0x41 0x8, so the bit is also set once that has run.
 *   M329 sets V0x41 0x1 and 0x8 on entry, and M329 is reached by the Blue Cardkey door without passing
 *   this one (M323 -> M339): the mod drops those two sets, so neither the door nor spot 179's done-guard
 *   is set there. No spot is in M321. */
typedef struct PeRandFlagLock {
    uint32_t at;           /* the op 9 bit test (T<dest> = V<old_var> & mask), from the room's task block */
    uint8_t dest, old_var;
    uint32_t old_mask, new_mask;
} PeRandFlagLock;

static const PeRandFlagLock s_theater_locks[] = {
    {0xB94, 0, 0x18, 0x20, 0x10000000}, {0xE44, 0, 0x18, 0x20, 0x10000000},   /* M014, M014 */
    {0x10EC, 0, 0x18, 0x20, 0x10000000}, {0x1684, 0, 0x18, 0x20, 0x10000000},   /* M016, M018 */
    {0x192C, 0, 0x18, 0x20, 0x10000000}, {0x1D7C, 0, 0x18, 0x80000, 0x20000000},   /* M022, M319 */
};
static const PeRandFlagLock s_blue_locks[] = {
    {0x1344, 1, 0x41, 0x2, 0x40000000}, {0x1398, 0, 0x41, 0x2, 0x40000000},   /* M329, both tests of the door */
};
static const PeRandFlagLock s_francis_locks[] = {
    {0x118C, 0, 0x41, 0x1, 0x2000000}, {0x11F4, 0, 0x41, 0x1, 0x2000000},   /* the door's two handlers */
    {0x450, 0, 0x41, 0x1, 0x2000000}, {0x608, 0, 0x41, 0x1, 0x2000000}, {0x1DF0, 0, 0x41, 0x1, 0x2000000},
    {0x1EAC, 0, 0x41, 0x1, 0x2000000}, {0x1F68, 0, 0x41, 0x1, 0x2000000},   /* ways out: V0x41 0x400000 */
};
#define PE_RAND_THEATER_MAP 12
#define PE_RAND_DRESSING_KEY 0xC8
#define PE_RAND_REHEARSAL_KEY 0xC9
#define PE_RAND_BLUE_MAP 339
#define PE_RAND_BLUE_KEY 0xD2
#define PE_RAND_FRANCIS_MAP 321
#define PE_RAND_FRANCIS_KEY 0xD1
#define PE_RAND_FRANCIS_DONE 0x8u   /* V0x41: the door's unlock scene ran (it took the key) */
#define PE_RAND_M329 329
static const uint32_t s_m329_sets[][2] = { {0xA6C, 0x1}, {0xA94, 0x8} };   /* T0 = V0x41 | mask, then V0x41 = T0 */

/* In the bag, or in the key pocket (pe_qol), which takes keys out of it. */
static int pe_rand_holds(unsigned item) {
    const PeKeysApi *keys = (const PeKeysApi *)pe_service_get("keys", 1);
    if (keys && keys->held && keys->held((uint16_t)item)) return 1;
    for (unsigned i = 0; i < sizeof g_AyaInventoryItems / sizeof *g_AyaInventoryItems; ++i)
        if ((unsigned)g_AyaInventoryItems[i] == item) return 1;
    return 0;
}

/* Points the loaded room's tests at their V0x19 bits: all or none, each the six words the scan saw (or
 * already rewritten). */
static void pe_rand_flag_locks(uint8_t *room, int map, const PeRandFlagLock *locks, unsigned count, const char *what) {
    size_t bytes = (size_t)g_RoomSectorTable[map - 1].roomSectors * 2048, dir, table, base;
    dir = pe_get32(room + 4);
    if (dir > bytes || bytes - dir < sizeof(SceneRoomDirectory)) return;
    table = ((const SceneRoomDirectory *)(room + dir))->taskBlock & 0x3FFFFF;
    if (table > bytes - 8) return;
    base = pe_get32(room + table + 4) & 0xFFFFFF;
    for (int pass = 0; pass < 2; ++pass)
        for (unsigned i = 0; i < count; ++i) {
            const PeRandFlagLock *l = &locks[i];
            size_t at = base + l->at;
            uint32_t var, mask;
            if (at > bytes - 24) return;
            var = pe_get32(room + at + 16);
            mask = pe_get32(room + at + 20);
            if (pass == 0) {
                if (pe_get32(room + at) != 0x01308009u || pe_get32(room + at + 4) || pe_get32(room + at + 8) != 3 ||
                    pe_get32(room + at + 12) != l->dest ||
                    !((var == l->old_var && mask == l->old_mask) || (var == 0x19 && mask == l->new_mask))) {
                    if (!s_room_warned[map]) {
                        s_room_warned[map] = 1;
                        pe_mod_log(MOD_ID, "M%03d: key test +%06X differs from the table; %s", map, (unsigned)l->at, what);
                    }
                    return;
                }
            } else {
                pe_put32(room + at + 16, 0x19);
                pe_put32(room + at + 20, l->new_mask);
            }
        }
}

static int pe_rand_theater(void *ctx, void *user) {
    uint8_t *room = (uint8_t *)g_GameState.loaded_scene_assets;
    (void)ctx;
    (void)user;
    if (!room || pe_room_number() != PE_RAND_THEATER_MAP || !s_run.on || !pe_rand_supported() ||
        s_run.difficulty != PE_RAND_HARD) return 0;
    /* from Day 2 both: Day 1 can't end without them (M018's 0x54 and M023's 0x5e are behind these doors) */
    if (pe_rand_holds(PE_RAND_DRESSING_KEY) || g_ScriptVariableBank[SCRIPT_VAR_AREA] >= PE_RAND_DAY2)
        g_ScriptVariableBank[0x19] |= 0x10000000u;
    if (pe_rand_holds(PE_RAND_REHEARSAL_KEY) || g_ScriptVariableBank[SCRIPT_VAR_AREA] >= PE_RAND_DAY2)
        g_ScriptVariableBank[0x19] |= 0x20000000u;
    pe_rand_flag_locks(room, PE_RAND_THEATER_MAP, s_theater_locks, sizeof s_theater_locks / sizeof *s_theater_locks,
                       "the Theater doors stay vanilla");
    pe_log("rand_theater", "V0x19=%#x", (unsigned)g_ScriptVariableBank[0x19]);
    return 0;
}

/* Every difficulty: the card moves on Medium too. Set or cleared each time, so the bit follows the card. */
static int pe_rand_blue_door(void *ctx, void *user) {
    uint8_t *room = (uint8_t *)g_GameState.loaded_scene_assets;
    (void)ctx;
    (void)user;
    if (!room || pe_room_number() != PE_RAND_BLUE_MAP || !s_run.on || !pe_rand_supported()) return 0;
    if (pe_rand_holds(PE_RAND_BLUE_KEY))
        g_ScriptVariableBank[0x19] |= 0x40000000u;
    else
        g_ScriptVariableBank[0x19] &= ~0x40000000u;
    pe_rand_flag_locks(room, PE_RAND_BLUE_MAP, s_blue_locks, sizeof s_blue_locks / sizeof *s_blue_locks,
                       "the Blue Cardkey door stays vanilla");
    pe_log("rand_blue", "V0x19=%#x", (unsigned)g_ScriptVariableBank[0x19]);
    return 0;
}

/* M329's two sets of the St. Francis flags become V0x41 | 0: all or none, the six words checked. */
static void pe_rand_m329(uint8_t *room) {
    size_t bytes = (size_t)g_RoomSectorTable[PE_RAND_M329 - 1].roomSectors * 2048, dir, table, base;
    dir = pe_get32(room + 4);
    if (dir > bytes || bytes - dir < sizeof(SceneRoomDirectory)) return;
    table = ((const SceneRoomDirectory *)(room + dir))->taskBlock & 0x3FFFFF;
    if (table > bytes - 8) return;
    base = pe_get32(room + table + 4) & 0xFFFFFF;
    for (int pass = 0; pass < 2; ++pass)
        for (unsigned i = 0; i < sizeof s_m329_sets / sizeof *s_m329_sets; ++i) {
            size_t at = base + s_m329_sets[i][0];
            uint32_t mask;
            if (at > bytes - 24) return;
            mask = pe_get32(room + at + 20);
            if (pass == 0) {
                if (pe_get32(room + at) != 0x01308009u || pe_get32(room + at + 4) || pe_get32(room + at + 8) != 2 ||
                    pe_get32(room + at + 12) || pe_get32(room + at + 16) != 0x41 || (mask != s_m329_sets[i][1] && mask)) {
                    if (!s_room_warned[PE_RAND_M329]) {
                        s_room_warned[PE_RAND_M329] = 1;
                        pe_mod_log(MOD_ID, "M329: flag set +%06X differs from the table; it still opens the St. Francis door",
                                   (unsigned)s_m329_sets[i][0]);
                    }
                    return;
                }
            } else
                pe_put32(room + at + 20, 0);
        }
}

/* Same for the St. Francis Key (every difficulty). */
static int pe_rand_francis_door(void *ctx, void *user) {
    uint8_t *room = (uint8_t *)g_GameState.loaded_scene_assets;
    (void)ctx;
    (void)user;
    if (!room || !s_run.on || !pe_rand_supported()) return 0;
    if (pe_room_number() == PE_RAND_M329) {
        pe_rand_m329(room);
        return 0;
    }
    if (pe_room_number() != PE_RAND_FRANCIS_MAP) return 0;
    if (pe_rand_holds(PE_RAND_FRANCIS_KEY) || (g_ScriptVariableBank[0x41] & PE_RAND_FRANCIS_DONE))
        g_ScriptVariableBank[0x19] |= 0x2000000u;
    else
        g_ScriptVariableBank[0x19] &= ~0x2000000u;
    pe_rand_flag_locks(room, PE_RAND_FRANCIS_MAP, s_francis_locks, sizeof s_francis_locks / sizeof *s_francis_locks,
                       "the St. Francis door stays vanilla");
    pe_log("rand_francis", "V0x19=%#x", (unsigned)g_ScriptVariableBank[0x19]);
    return 0;
}

/* The officer outside Carnegie Hall (M001, spot 0) gives his ammo ten times: V0x1a counts his gives and his
 * talk refuses at == 10. The random item comes once, so the test becomes >= 1 (>=: a save where he already
 * gave a few is done too). */
#define PE_RAND_OFFICER_MAP 1
#define PE_RAND_OFFICER_TEST 0x2282Cu   /* from the room's start: T0 = V0x1a == 10 */

static int pe_rand_officer(void *ctx, void *user) {
    static const uint32_t vanilla[6] = {0x01308009u, 0, 11, 0, 0x1A, 10}, once[6] = {0x01308009u, 0, 12, 0, 0x1A, 1};
    uint8_t *room = (uint8_t *)g_GameState.loaded_scene_assets;
    size_t bytes;
    int is_vanilla = 1, is_once = 1;
    (void)ctx;
    (void)user;
    if (!room || pe_room_number() != PE_RAND_OFFICER_MAP || !s_run.on || !pe_rand_supported()) return 0;
    bytes = (size_t)g_RoomSectorTable[PE_RAND_OFFICER_MAP - 1].roomSectors * 2048;
    if (bytes < PE_RAND_OFFICER_TEST + sizeof vanilla) return 0;
    for (unsigned i = 0; i < 6; ++i) {
        uint32_t word = pe_get32(room + PE_RAND_OFFICER_TEST + 4 * i);
        is_vanilla &= word == vanilla[i];
        is_once &= word == once[i];
    }
    if (!is_vanilla && !is_once) {
        if (!s_room_warned[PE_RAND_OFFICER_MAP]) {
            s_room_warned[PE_RAND_OFFICER_MAP] = 1;
            pe_mod_log(MOD_ID, "M001: the officer's count differs from the table; he gives his item ten times");
        }
        return 0;
    }
    for (unsigned i = 0; i < 6; ++i) pe_put32(room + PE_RAND_OFFICER_TEST + 4 * i, once[i]);
    return 0;
}

static int pe_rand_doors(void *ctx, void *user) {
    uint8_t *room = (uint8_t *)g_GameState.loaded_scene_assets;
    int map = pe_room_number(), moved = s_door_moved;
    (void)ctx;
    (void)user;
    s_door_moved = -1;
    if (!room || map < 1 || map > SCENE_ROOM_COUNT || !s_run.on || !pe_rand_supported() ||
        s_run.difficulty != PE_RAND_HARD || g_ScriptVariableBank[SCRIPT_VAR_AREA] < PE_RAND_DAY2) return 0;
    for (unsigned i = 0; i < PE_RAND_FLAG_COUNT; ++i) {
        const PeRandFlag *f = &s_flags[i];
        if (f->map != map || g_ScriptVariableBank[SCRIPT_VAR_AREA] < f->from ||
            (g_ScriptVariableBank[f->var] & f->bits) == f->bits) continue;
        g_ScriptVariableBank[f->var] |= f->bits;
        pe_log("rand_flag", "map=%d V0x%x|=%#x", map, (unsigned)f->var, (unsigned)f->bits);
    }
    if (moved >= 0 && s_doors[moved].to == map) {
        g_ScriptVariableBank[SCRIPT_VAR_ROOM] = s_doors[moved].came;
        pe_log("rand_door", "map=%d from=%d came=%#x", map, s_doors[moved].from, (unsigned)s_doors[moved].came);
    }
    for (unsigned i = 0; i < PE_RAND_DOOR_COUNT; ++i) {
        const PeRandDoor *d = &s_doors[i];
        size_t bytes = (size_t)g_RoomSectorTable[map - 1].roomSectors * 2048, dir, table, at;
        uint32_t head, token;
        if (d->from != map) continue;
        dir = pe_get32(room + 4);
        if (dir > bytes || bytes - dir < sizeof(SceneRoomDirectory)) return 0;
        table = ((const SceneRoomDirectory *)(room + dir))->taskBlock & 0x3FFFFF;
        if (table > bytes - 8) return 0;
        at = (pe_get32(room + table + 4) & 0xFFFFFF) + d->at;
        if (at > bytes - 12) return 0;
        head = pe_get32(room + at);
        token = pe_get32(room + at + 8);
        /* op 49, one operand, immediate */
        if (head != (49u | 1u << 13) || (token != pe_room_token(d->old) && token != pe_room_token(d->to))) {
            if (!s_room_warned[map]) {
                s_room_warned[map] = 1;
                pe_mod_log(MOD_ID, "M%03d: door +%06X differs from the table; it stays vanilla", map, (unsigned)d->at);
            }
            continue;
        }
        pe_put32(room + at + 8, pe_room_token(d->to));
        s_door_moved = (int)i;
    }
    return 0;
}

/* The spot's own item: vanilla, this run's, or what its sites in the loaded room hold now (both
 * items of a roll). */
static int pe_rand_spot_item(const uint8_t *room, size_t bytes, int map, unsigned spot, unsigned item) {
    if (item == g_pe_rand_spots[spot].vanilla) return 1;
    if (s_layout_ready && s_run.on && pe_rand_supported() && item == s_layout[spot]) return 1;
    for (unsigned i = 0; i < PE_RAND_SITES; ++i) {
        const PeRandSite *s = &g_pe_rand_sites[i];
        if (s->map == map && s->spot == spot && s->at <= bytes && bytes - s->at >= 16 &&
            pe_get32(room + s->at + 8 + 4 * s->operand) == item) return 1;
    }
    return 0;
}

/* A gift on a full bag (randomizer on): one slot past the bag (g_InvOverflowSlotCount, 11/10) so the
 * give can't fail. Many gifts set their done flag either way, and a gift that was ammo never had a
 * retry: the item was lost for good (Day 3 NYPD, M116). The host moves it into the bag's first empty
 * slot later and shrinks the bag back (pe_equip_sync.c), so no slot is gained for good. */
static void pe_rand_gift_room(unsigned spot) {
    if (!s_run.on || !pe_rand_supported() || g_pe_rand_spots[spot].kind != PE_RAND_GIFT ||
        g_InvItemPtr != g_AyaSaveState.inventory_items || g_InvSlotLimit >= 50) return;
    for (int i = 0; i < g_InvSlotLimit; ++i)
        if (!g_InvItemPtr[i]) return;
    ++g_InvOverflowSlotCount;
    g_InvSlotLimit = Inv_GetAyaSlotLimit();
    pe_log("rand_gift_full", "spot=%u slots=%d", spot, (int)g_InvSlotLimit);
}

/* A table spot giving its item: a rand_give row (play log), on or off, for tools/keylogic.py,
 * which works out from a run which keys each spot needs. During a script step the cursor is just past
 * it, so a GiveItem (two operands, 16 bytes) starts 16 bytes back. Only rows for the table's own give
 * steps are written; steals, drops and menus aren't script gives. A battle that starts right after a
 * give leaves the cursor there, so its rewards look like that step: only the spot's own item counts. */
static int pe_rand_item_add(void *ctx, void *user) {
    const uint8_t *room = (const uint8_t *)g_GameState.loaded_scene_assets;
    const int *item = ctx;
    int map = pe_room_number();
    uintptr_t base = (uintptr_t)room, cursor = (uintptr_t)g_ScriptCursor;
    size_t bytes, at;
    (void)user;
    if (!room || !item || map < 1 || map > SCENE_ROOM_COUNT || pe_in_battle() || cursor < base + 16) return 0;
    bytes = (size_t)g_RoomSectorTable[map - 1].roomSectors * 2048;
    if (cursor - base > bytes) return 0;
    at = cursor - base - 16;
    if ((pe_get32(room + at) & 0x1FFFu) != 167u) return 0;
    for (unsigned i = 0; i < PE_RAND_GIVES && g_pe_rand_gives[i].map <= map; ++i)
        if (g_pe_rand_gives[i].map == map && g_pe_rand_gives[i].at == at) {
            if (pe_rand_spot_item(room, bytes, map, g_pe_rand_gives[i].spot, (unsigned)*item)) {
                pe_log("rand_give", "map=%d at=%06X spot=%u item=0x%02X", map, (unsigned)at,
                       (unsigned)g_pe_rand_gives[i].spot, (unsigned)*item);
                pe_rand_gift_room(g_pe_rand_gives[i].spot);
            }
            break;
        }
    return 0;
}

/* The game asking whether Aya holds a movable key (a lock, or the script near one): a rand_lock row,
 * once per key and room per launch and run, for keylogic.py's before= (where a key may go). */
static unsigned char s_lock_logged[PE_RAND_MAX_KEYS][SCENE_ROOM_COUNT + 1];

static void pe_rand_lock_seen(unsigned item) {
    int map = pe_room_number();
    unsigned k = 0;
    if (map < 1 || map > SCENE_ROOM_COUNT) return;
    for (unsigned i = 0; i < PE_RAND_SPOTS && k < PE_RAND_MAX_KEYS; ++i) {
        if (!(g_pe_rand_spots[i].flags & PE_RAND_KEY)) continue;
        if (g_pe_rand_spots[i].vanilla == item) {
            if (!s_lock_logged[k][map]) pe_log("rand_lock", "item=0x%02X map=%d", item, map);
            s_lock_logged[k][map] = 1;
            return;
        }
        ++k;
    }
}

/* Story gates (pe_rand_locks.h): a moved key opens its lock only once the story has reached the lock's
 * vanilla point, the bit its vanilla spot sets; until then the lock's own key test hears "not held".
 * An early key is then harmless. Only the table's steps are gated (a script asking about a key for
 * another reason gets the true answer), only for keys that moved, only in a randomized run. A shut gate
 * ends the question (PE_HANDLED_STOP): the key pocket, asked next, would answer "held". The
 * script step just run is `size` bytes back from the cursor (8 + 4 per operand). A rand_gate row
 * whenever a lock's state changes. */
static unsigned char s_gate_state[PE_RAND_LOCKS];   /* 0 not seen, 1 shut, 2 open */

static int pe_rand_gate_shut(unsigned item, unsigned opcode, size_t size) {
    const uint8_t *room = (const uint8_t *)g_GameState.loaded_scene_assets;
    const PeRandLock *lock;
    int map = pe_room_number(), shut;
    uintptr_t base = (uintptr_t)room, cursor = (uintptr_t)g_ScriptCursor;
    size_t bytes, at;
    unsigned l = 0;
    if (!room || map < 1 || map > SCENE_ROOM_COUNT || cursor < base + size || !pe_rand_ready()) return 0;
    bytes = (size_t)g_RoomSectorTable[map - 1].roomSectors * 2048;
    if (cursor - base > bytes) return 0;
    at = cursor - base - size;
    if ((pe_get32(room + at) & 0x1FFFu) != opcode) return 0;
    while (l < PE_RAND_LOCKS && !(g_pe_rand_locks[l].map == map && g_pe_rand_locks[l].at == at)) ++l;
    if (l == PE_RAND_LOCKS) return 0;
    lock = &g_pe_rand_locks[l];
    if (lock->item != item || s_layout[lock->spot] == g_pe_rand_spots[lock->spot].vanilla) return 0;
    shut = !(g_ScriptVariableBank[lock->var] & lock->bit);
    if (s_gate_state[l] != 2 - shut) {
        s_gate_state[l] = (unsigned char)(2 - shut);
        pe_log("rand_gate", "map=%d at=%06X item=0x%02X %s", map, (unsigned)at, item, shut ? "shut" : "open");
    }
    return shut;
}

static int pe_rand_item_count(void *ctx, void *user) {
    int **args = ctx;
    (void)user;
    if (!args || !args[0]) return 0;
    pe_rand_lock_seen((unsigned)*args[0]);
    if (!pe_rand_gate_shut((unsigned)*args[0], 168, 16)) return 0;
    *args[1] = 0;
    return PE_HANDLED_STOP;
}

/* No room script sends 1102 (the rooms ctest walks them all), so the table has no such step and this
 * gate never shuts today; it's here so a 1102 lock can't slip past. 1112 (remove) is never gated. */
static int pe_rand_inv_command(void *ctx, void *user) {
    PeHookInvCommand *c = ctx;
    (void)user;
    if (c && c->command == PE_RAND_CMD_CLEARED) s_finish_due = s_finish_ready;
    if (!c || (c->command != 1102 && c->command != 1112)) return 0;
    pe_rand_lock_seen((unsigned)c->value);
    if (c->command != 1102 || !pe_rand_gate_shut((unsigned)c->value, 233, 28)) return 0;
    c->result = 0;
    return PE_HANDLED_STOP;
}

/* A spot for the player: "Day 2, Central Park, chest 3" (counted in table order among its place's spots of that kind). */
static const char *const s_area_names[] = {"?", "Theater", "Sewer", "NYPD", "Central Park", "Soho", "Hospital", "Chinatown",
    "Sewer", "Subway", "Museum", "Warehouse", "Carrier", "Liberty", "Cruiser"};   /* PeRandSpot.area; spottable.py AREA_NAMES */
static const char *const s_kind_names[] = {[PE_RAND_CHEST] = "chest", [PE_RAND_PICKUP] = "pickup", [PE_RAND_GIFT] = "gift"};
#define PE_RAND_AREAS (sizeof s_area_names / sizeof *s_area_names)

static const char *pe_rand_area_name(unsigned area) { return s_area_names[area < PE_RAND_AREAS ? area : 0]; }

static unsigned pe_rand_spot_number(unsigned n) {
    const PeRandSpot *spot = &g_pe_rand_spots[n];
    unsigned number = 1;
    for (unsigned i = 0; i < n; ++i)
        number += g_pe_rand_spots[i].day == spot->day && g_pe_rand_spots[i].area == spot->area && g_pe_rand_spots[i].kind == spot->kind;
    return number;
}

static const char *pe_rand_spot_name(char *out, size_t size, unsigned n) {
    const PeRandSpot *spot = &g_pe_rand_spots[n];
    snprintf(out, size, "Day %u, %s, %s %u", (unsigned)spot->day, pe_rand_area_name(spot->area), s_kind_names[spot->kind], pe_rand_spot_number(n));
    return out;
}

/* Where the mod's tables and logs have it, for bug reports: " [M030/M031, spot 13]". Every room the spot is in (sites
 * are sorted by map: one chest can show in several) and its number in the tools (hard-reach.txt and the rest). */
static void pe_rand_spot_rooms(FILE *f, unsigned n) {
    unsigned last = 0;
    fprintf(f, " [");
    for (unsigned i = 0; i < PE_RAND_SITES; ++i) {
        if (g_pe_rand_sites[i].spot != n || g_pe_rand_sites[i].map == last) continue;
        fprintf(f, "%sM%03u", last ? "/" : "", (unsigned)g_pe_rand_sites[i].map);
        last = g_pe_rand_sites[i].map;
    }
    fprintf(f, ", spot %u]", n);
}

/* randomizer-<seed>.txt beside the preferences: where every key item is, Hard's ways back, then every
 * spot that changed. */
static void pe_rand_spoiler(void) {
    char name[64], was[64], path[1100], temp[1110];
    FILE *f;
    snprintf(name, sizeof name, "randomizer-%06u.txt", (unsigned)s_run.seed);
    if (pe_mod_path(path, sizeof path, name) != 0) return;
    snprintf(temp, sizeof temp, "%s.tmp", path);
    if (!(f = pe_file_open(temp, "w"))) { pe_toast("Randomizer: couldn't write the spoiler file"); return; }
    fprintf(f, "Parasite Eve randomizer, seed %06u%s%s (logic %u, table %u", (unsigned)s_run.seed,
            s_rules_names[s_run.difficulty], s_foes_run.on ? ", enemies" : "", (unsigned)s_run.logic, (unsigned)s_run.table);
    if (s_foes_run.on) fprintf(f, ", enemies %u", (unsigned)s_foes_run.version);
    fprintf(f, ")\n");
    if (s_result.keys_locked) fprintf(f, "Key items stay in their places.\n");
    else if (s_result.fallback) fprintf(f, "No layout passed its checks: %s.\n", s_result.fallback == 1 ? "key items stay in their places" : "nothing moved");
    fprintf(f, "\nKey items:\n");
    for (unsigned n = 0; n < PE_RAND_SPOTS; ++n) {
        unsigned from = n;
        if (!pe_is_key_item(s_layout[n])) continue;
        for (unsigned i = 0; i < PE_RAND_SPOTS; ++i)
            if (g_pe_rand_spots[i].vanilla == s_layout[n]) { from = i; break; }
        fprintf(f, "  %s: %s", pe_item_name(s_layout[n]), pe_rand_spot_name(name, sizeof name, n));
        if (from == n) fprintf(f, " (not moved)");
        else fprintf(f, " (was %s)", pe_rand_spot_name(was, sizeof was, from));
        pe_rand_spot_rooms(f, n);
        fprintf(f, "\n");
    }
    if (s_run.difficulty == PE_RAND_HARD) {
        fprintf(f, "\nWays back (from Day 2):\n");
        for (unsigned i = 0; i < PE_RAND_DOOR_COUNT; ++i) fprintf(f, "  M%03u: %s\n", (unsigned)s_doors[i].from, s_doors[i].what);
    }
    fprintf(f, "\nEvery changed spot, by day and place:\n");
    for (unsigned day = 0; day <= 6; ++day)
        for (unsigned area = 0; area < PE_RAND_AREAS; ++area) {
            int titled = 0;
            for (unsigned n = 0; n < PE_RAND_SPOTS; ++n) {
                const PeRandSpot *spot = &g_pe_rand_spots[n];
                if (spot->day != day || spot->area != area || s_layout[n] == spot->vanilla) continue;
                if (!titled) fprintf(f, "\n  Day %u, %s\n", day, pe_rand_area_name(area));
                titled = 1;
                fprintf(f, "    %s %u: %s (was %s)", s_kind_names[spot->kind], pe_rand_spot_number(n),
                        pe_item_shown(name, sizeof name, s_layout[n]), pe_item_shown(was, sizeof was, spot->vanilla));
                pe_rand_spot_rooms(f, n);
                fprintf(f, "\n");
            }
        }
    if (s_foes_run.on) {
        fprintf(f, "\nEnemies (%u of %u slots moved):\n", s_plan_moved, (unsigned)PE_RAND_FOES);
        for (unsigned i = 0; i < PE_RAND_FOES; ++i) {
            const PeRandFoe *a = &g_pe_rand_foes[i], *b = &g_pe_rand_foes[s_plan[i]];
            if (s_plan[i] == i) continue;
            fprintf(f, "  %s: %s, from %s (was %s) [M%03u e%u, from M%03u]\n", a->place, b->name, b->place, a->name,
                    (unsigned)a->room, (unsigned)a->entity, (unsigned)b->room);
        }
    }
    if (!pe_file_close_written(f)) { pe_file_remove(temp); pe_toast("Randomizer: couldn't write the spoiler file"); return; }
    if (!pe_profile_replace(temp, path)) { pe_file_remove(temp); pe_toast("Randomizer: couldn't write the spoiler file"); }
}

/* The share code: nine digits, so F1's digits row types, copies and pastes it. First the options (bit 0: enemies; + 2
 * Medium, + 4 Easy rules, which only old games have), then the seed's six, then two that check them: a weighted sum of
 * the seven, so one wrong digit or two swapped neighbours never pass, plus the versions that decide what a seed gives,
 * so a code from a build that gives the seed something else doesn't either. The enemies' version counts with them off
 * too: counting it only with them on would let some versions cancel out a wrong first digit. */
enum { PE_RAND_CODE_ENEMIES = 1, PE_RAND_CODE_RULES = 2 };
#define PE_RAND_CODE_VERSIONS ((unsigned)PE_RAND_LOGIC_VERSION + PE_RAND_TABLE_VERSION + PE_RAND_FOES_VERSION)
static int s_code, s_code_shown;   /* the Share code row's value, and what the mod last put there */
static int s_code_refused;
static int s_code_copied = -1;     /* this game's code, once copied */

static int pe_rand_code_make(unsigned options, uint32_t seed, unsigned versions) {
    static const unsigned char weight[6] = {17, 13, 11, 9, 7, 3};   /* odd, not of 5: no digit's change is lost mod 100 */
    unsigned sum = options + versions;
    uint32_t left = seed;
    for (unsigned i = 6; i-- > 0; left /= 10) sum += weight[i] * (left % 10);
    return (int)((options * 1000000u + seed) * 100u + sum % 100u);
}

static int pe_rand_code_next(void) {
    return pe_rand_code_make(s_foes_enabled ? PE_RAND_CODE_ENEMIES : 0, pe_rand_seed(), PE_RAND_CODE_VERSIONS);
}

/* A code into the seed and the enemy setting: 0, both left alone, when it isn't one this build can play. */
static int pe_rand_code_take(int code) {
    const unsigned options = (unsigned)code / 100000000u;
    const uint32_t seed = (uint32_t)code / 100u % 1000000u;
    if (code < 0 || options > PE_RAND_CODE_ENEMIES || code != pe_rand_code_make(options, seed, PE_RAND_CODE_VERSIONS)) return 0;
    s_seed = (int)seed;
    s_foes_enabled = options & PE_RAND_CODE_ENEMIES;
    return 1;
}

/* A digits row tells nobody it changed: the row above it and New Game look. A typed code goes into the settings, and
 * the row then shows the settings' own code, so a refused one never stays there. */
static void pe_rand_code_sync(void) {
    int next;
    if (s_code != s_code_shown) {
        s_code_refused = !pe_rand_code_take(s_code);
        s_code = s_code_shown = pe_rand_code_next();
        pe_log("rand_code", "taken=%d", !s_code_refused);
        return;
    }
    next = pe_rand_code_next();
    if (next != s_code_shown) s_code_refused = 0;
    s_code = s_code_shown = next;
}

/* Every new game (the title's New Game or Tutorial, or the EX Game), after the host has reset the
 * record: the only place a run's settings are taken. Never the Tutorial. */
static int pe_rand_new_game(void *ctx, void *user) {
    const PeHookNewGame *game = ctx;
    char line[96];
    (void)user;
    pe_rand_code_sync();   /* a code just typed counts, drawn or not */
    if (!game || game->kind != PE_NEW_GAME_EX) s_finish_ready = s_finish_due = 0;   /* the EX Game begins as its run ends */
    memset(s_lock_logged, 0, sizeof s_lock_logged);   /* a new run: its locks are logged again */
    memset(s_gate_state, 0, sizeof s_gate_state);
    s_door_moved = -1;
    s_layout_ready = 0;
    memset(&s_items, 0, sizeof s_items);
    memset(&s_kept_plan, 0, sizeof s_kept_plan);
    memset(&s_hints, 0, sizeof s_hints);
    s_run.on = s_enabled && game && game->kind != PE_NEW_GAME_TUTORIAL;
    s_run.difficulty = (uint8_t)(s_difficulty >= 0 && s_difficulty < PE_RAND_DIFFICULTIES ? s_difficulty : PE_RAND_HARD);
    s_run.logic = PE_RAND_LOGIC_VERSION;
    s_run.table = PE_RAND_TABLE_VERSION;
    s_run.seed = pe_rand_seed();
    if (s_run.on && pe_save_enable_record(&s_record) != PE_SAVE_EMISSION_OK) {
        s_run.on = 0;
        pe_toast("Randomizer: no save space for the seed; this game uses original items");
    }
    s_foes_run.on = (uint8_t)(s_run.on && s_foes_enabled);
    if (s_foes_run.on && pe_save_enable_record(&s_foes_record) != PE_SAVE_EMISSION_OK) {
        s_foes_run.on = 0;
        pe_toast("Randomizer: no save space for enemy settings; this game uses original enemies");
    }
    s_foes_run.version = PE_RAND_FOES_VERSION;
    if (!s_run.on || !pe_rand_ready()) {   /* the items take their save space before the enemy plan */
        pe_rand_foes_apply();
        pe_log("rand_newgame", "on=0 keys_moved=0");
        return 0;
    }
    pe_rand_foes_apply();
    s_spare_warned = 0;
    pe_rand_keep_room();
    pe_log("rand_newgame", "on=1 seed=%06u difficulty=%u keys_moved=%u", (unsigned)s_run.seed,
           (unsigned)s_run.difficulty, s_result.keys_moved);
    pe_rand_spoiler();
    snprintf(line, sizeof line, "Randomizer: seed %06u%s%s", (unsigned)s_run.seed, s_rules_names[s_run.difficulty],
             s_foes_run.on ? ", enemies" : "");
    pe_toast(line);
    return 0;
}

/* Earlier writers included these records even in ordinary games. Release their space before
 * other mods migrate their records, but preserve unrecognized layouts the host is carrying. */
static void pe_rand_retire_disabled(const PeSaveRecord *record, int enabled) {
    PeSaveRecordStatus status;
    if (!enabled && pe_save_query_record(record->name, &status) == 0 &&
        status.load == PE_SAVE_RECORD_LOADED)
        pe_save_retire_record(record);
}

static int pe_rand_save_read(void *ctx, void *user) {
    (void)ctx;
    (void)user;
    pe_rand_retire_disabled(&s_record, s_run.on);
    pe_rand_retire_disabled(&s_foes_record, s_foes_run.on);
    pe_rand_retire_disabled(&s_items_record, s_run.on);
    pe_rand_retire_disabled(&s_plan_record, s_run.on && s_foes_run.on);
    pe_rand_retire_disabled(&s_hints_record, s_run.on);
    /* what the save had no room for is in its companion file */
    if (s_run.on && !s_items.count) s_items = s_spare.items;
    if (s_run.on && s_foes_run.on && !s_kept_plan.count) s_kept_plan = s_spare.plan;
    s_spare_warned = 0;
    s_layout_ready = 0;
    s_finish_ready = s_finish_due = 0;
    s_door_moved = -1;   /* the loaded room is the save's, not one past a moved door */
    if (s_run.on && !pe_rand_supported()) {
        pe_toast("Randomizer: this save's layout is from another version; items stay vanilla");
        pe_mod_log(MOD_ID, "save from logic %u / table %u, this build %u / %u: items stay vanilla",
                   (unsigned)s_run.logic, (unsigned)s_run.table, PE_RAND_LOGIC_VERSION, PE_RAND_TABLE_VERSION);
    }
    if (s_run.on && pe_rand_supported() && s_foes_run.on && !pe_rand_foes_supported()) {
        pe_toast("Randomizer: this save's enemies are from another version; enemies stay vanilla");
        pe_mod_log(MOD_ID, "save's enemies from version %u, this build %u: enemies stay vanilla",
                   (unsigned)s_foes_run.version, PE_RAND_FOES_VERSION);
    }
    if (pe_rand_ready()) {
        pe_rand_foes_apply();
        pe_rand_keep_room();
    } else pe_rand_foes_apply();
    return 0;
}

/* A layout this build can't play is kept as it is (saved back unchanged), only not used. */
static int pe_rand_check_record(void *data) {
    const PeRandRun *run = data;
    return run->on > 1;
}
/* The mod is off this session and the save is randomized: rooms load vanilla, so a spot the run
 * already emptied may hold an item that is now somewhere else. The record is kept as it is. */
static void pe_rand_release(void *data) {
    const PeRandRun *run = data;
    if (!run->on) return;
    pe_mod_log(MOD_ID, "randomized save (seed %06u) loaded with the mod off: items stay vanilla", (unsigned)run->seed);
    pe_toast("This save is randomized: turn the Randomizer mod back on to keep its items");
}
static const PeSaveRecord s_record = {"pe_randomizer.run", 1, &s_run, sizeof s_run, pe_rand_check_record, NULL, NULL,
                                      pe_rand_release, NULL, 0};
/* Enemies from an unknown version are kept as they are, only not used; with the mod off they are vanilla anyway. */
static int pe_rand_check_foes(void *data) {
    const PeRandFoesRun *run = data;
    return run->on > 1;
}
static const PeSaveRecord s_foes_record = {"pe_randomizer.foes", 1, &s_foes_run, sizeof s_foes_run, pe_rand_check_foes,
                                           NULL, NULL, NULL};
/* The layout and the plan are expendable: a save too full for them (other mods' data beside them) is made
 * without, the enemies first. The companion file has them then (pe_rand_keep_room), or the seed gives them again
 * in the same version. */
static const PeSaveRecord s_items_record = {"pe_randomizer.items", 1, &s_items, sizeof s_items, NULL, NULL, NULL, NULL,
                                            NULL, 1};
/* Version 1 is the same list with room for its 259 foes. */
static int pe_rand_plan_upgrade(void *data, const uint8_t *old, unsigned size, unsigned version) {
    PeRandPlan *plan = data;
    if (version != 1 || size != sizeof plan->count + PE_RAND_PLAN1_FOES + (PE_RAND_PLAN1_FOES + 7) / 8) return 1;
    memset(plan, 0, sizeof *plan);
    memcpy(&plan->count, old, sizeof plan->count);
    memcpy(plan->low, old + sizeof plan->count, PE_RAND_PLAN1_FOES);
    memcpy(plan->high, old + sizeof plan->count + PE_RAND_PLAN1_FOES, (PE_RAND_PLAN1_FOES + 7) / 8);
    return plan->count > PE_RAND_PLAN1_FOES;
}
static const PeSaveRecord s_plan_record = {"pe_randomizer.plan", 2, &s_kept_plan, sizeof s_kept_plan, NULL, pe_rand_plan_upgrade, NULL,
                                           NULL, NULL, 2};
static const PeSaveRecord s_hints_record = {"pe_randomizer.hints", 1, &s_hints, sizeof s_hints, NULL, NULL, NULL, NULL,
                                            NULL, 2};

static void pe_rand_random_seed(void) {
    uint32_t x = (uint32_t)time(NULL) ^ (uint32_t)clock() * 2654435761u;
    x ^= x >> 15; x *= 2246822519u; x ^= x >> 13;
    s_seed = (int)(x % 1000000u);
}

static void pe_rand_run_text(char *out, unsigned size) {
    if (!pe_save_loaded() || !s_run.on) { snprintf(out, size, "Not randomized"); return; }
    if (!pe_rand_supported()) { snprintf(out, size, "Other version: vanilla"); return; }
    pe_rand_ready();
    snprintf(out, size, "%06u%s, %s%s", (unsigned)s_run.seed, s_rules_names[s_run.difficulty],
             s_result.keys_locked || s_result.fallback ? "keys vanilla" : "keys moved",
             pe_rand_foes_supported() ? ", enemies" : s_foes_run.on ? ", enemies vanilla" : "");
}

/* The tracker: what this run has found, read from the game's own record of each spot (pe_rand_taken.h), so it needs
 * nothing in the save and also works on runs begun before it. It never says where an unfound key is. */
#define PE_RAND_TRACK_KEYS 17     /* the table's key spots */
#define PE_RAND_TRACK_PLACES 12   /* its day and area pairs */
static unsigned s_track_keys[PE_RAND_TRACK_KEYS];
static struct { unsigned day, area; char label[40]; } s_track_places[PE_RAND_TRACK_PLACES];
static unsigned s_track_key_count, s_track_place_count;

static int pe_rand_track_ready(char *out, unsigned size) {
    if (pe_save_loaded() && pe_rand_ready()) return 1;
    snprintf(out, size, "-");
    return 0;
}

/* The spot this run found key `k` in; -1: not found; -2: in the bag though its spot doesn't count as taken. */
static int pe_rand_track_key(unsigned k) {
    for (unsigned n = 0; n < PE_RAND_SPOTS; ++n)
        if (s_layout[n] == s_track_keys[k] && pe_rand_taken(g_ScriptVariableBank, n)) return (int)n;
    return pe_rand_holds(s_track_keys[k]) ? -2 : -1;
}

static void pe_rand_track_key_text(char *out, unsigned size, unsigned k) {
    char name[64];
    int spot;
    if (k >= s_track_key_count || !pe_rand_track_ready(out, size)) return;
    spot = pe_rand_track_key(k);
    if (spot >= 0) snprintf(out, size, "%s", pe_rand_spot_name(name, sizeof name, (unsigned)spot));
    else snprintf(out, size, spot == -2 ? "Found" : "Not found");
}

static void pe_rand_track_place_text(char *out, unsigned size, unsigned p) {
    unsigned taken = 0, all = 0;
    if (p >= s_track_place_count || !pe_rand_track_ready(out, size)) return;
    for (unsigned n = 0; n < PE_RAND_SPOTS; ++n) {
        if (g_pe_rand_spots[n].day != s_track_places[p].day || g_pe_rand_spots[n].area != s_track_places[p].area) continue;
        ++all;
        taken += pe_rand_taken(g_ScriptVariableBank, n) != 0;
    }
    snprintf(out, size, "%u of %u", taken, all);
}

static void pe_rand_track_keys_text(char *out, unsigned size) {
    unsigned found = 0;
    if (!pe_rand_track_ready(out, size)) return;
    for (unsigned k = 0; k < s_track_key_count; ++k) found += pe_rand_track_key(k) != -1;
    snprintf(out, size, "%u of %u", found, s_track_key_count);
}

static void pe_rand_track_spots_text(char *out, unsigned size) {
    unsigned taken = 0;
    if (!pe_rand_track_ready(out, size)) return;
    for (unsigned n = 0; n < PE_RAND_SPOTS; ++n) taken += pe_rand_taken(g_ScriptVariableBank, n) != 0;
    snprintf(out, size, "%u of %u", taken, (unsigned)PE_RAND_SPOTS);
}

/* an info row's text function gets no argument: one each */
#define PE_RAND_TRACK_ROWS(X) X(0) X(1) X(2) X(3) X(4) X(5) X(6) X(7) X(8) X(9) X(10) X(11)
#define PE_RAND_TRACK_KEY_ROWS(X) PE_RAND_TRACK_ROWS(X) X(12) X(13) X(14) X(15) X(16)
#define PE_RAND_KEY_ROW(n) static void pe_rand_track_key_##n(char *out, unsigned size) { pe_rand_track_key_text(out, size, n); }
#define PE_RAND_PLACE_ROW(n) static void pe_rand_track_place_##n(char *out, unsigned size) { pe_rand_track_place_text(out, size, n); }
PE_RAND_TRACK_KEY_ROWS(PE_RAND_KEY_ROW)
PE_RAND_TRACK_ROWS(PE_RAND_PLACE_ROW)
#define PE_RAND_KEY_NAME(n) pe_rand_track_key_##n,
#define PE_RAND_PLACE_NAME(n) pe_rand_track_place_##n,
static const PeMenuText s_track_key_rows[PE_RAND_TRACK_KEYS] = {PE_RAND_TRACK_KEY_ROWS(PE_RAND_KEY_NAME)};
static const PeMenuText s_track_place_rows[PE_RAND_TRACK_PLACES] = {PE_RAND_TRACK_ROWS(PE_RAND_PLACE_NAME)};

/* Keys in item order, not the order they are first needed in; places in the story's. */
static void pe_rand_track_register(void) {
    s_track_key_count = s_track_place_count = 0;
    for (unsigned item = 0; item <= 0xFF; ++item)
        for (unsigned n = 0; n < PE_RAND_SPOTS; ++n)
            if ((g_pe_rand_spots[n].flags & PE_RAND_KEY) && g_pe_rand_spots[n].vanilla == item && s_track_key_count < PE_RAND_TRACK_KEYS)
                s_track_keys[s_track_key_count++] = item;
    for (unsigned day = 0; day <= 6; ++day)
        for (unsigned area = 0; area < PE_RAND_AREAS; ++area)
            for (unsigned n = 0; n < PE_RAND_SPOTS; ++n) {
                if (g_pe_rand_spots[n].day != day || g_pe_rand_spots[n].area != area) continue;
                if (s_track_place_count == PE_RAND_TRACK_PLACES) break;
                s_track_places[s_track_place_count].day = day;
                s_track_places[s_track_place_count].area = area;
                snprintf(s_track_places[s_track_place_count++].label, sizeof s_track_places->label, "Day %u, %s", day, pe_rand_area_name(area));
                break;
            }
    pe_menu_page("Keys found", "The key items of the game being played, and where each one was.", 1);
    pe_menu_register_info("Keys found", "Keys found", "Key items this run has found so far.", pe_rand_track_keys_text);
    for (unsigned k = 0; k < s_track_key_count; ++k)
        pe_menu_register_info("Keys found", pe_item_name(s_track_keys[k]),
                              "Where this run had it, once found. The tracker never tells where an unfound key is.", s_track_key_rows[k]);
    pe_menu_page("Places searched", "Chests, pickups and gifts taken in the game being played, by day and place.", 2);
    pe_menu_register_info("Places searched", "All places", "Items taken from chests, pickups and people, of all in the game.", pe_rand_track_spots_text);
    for (unsigned p = 0; p < s_track_place_count; ++p)
        pe_menu_register_info("Places searched", s_track_places[p].label,
                              "Items taken from chests, pickups and people here. A chest whose item was left in it doesn't count.", s_track_place_rows[p]);
}

/* Hints, on request only: the first for a key tells its day and place, the second its spot, and from then on whether
 * Aya is in its room (rooms have no names to give). */
static int s_hint_pick;           /* the Key row: 0 the next key, else s_track_keys[s_hint_pick - 1] */
static const char *s_hint_names[PE_RAND_TRACK_KEYS + 1];

static uint32_t pe_rand_hint_bit(unsigned k) {
    const unsigned item = s_track_keys[k];
    return item >= 0xC8 && item < 0xC8 + 32 ? 1u << (item - 0xC8) : 0;
}

/* The unfound key the story asks for first, by its own spot's day and how many keys that spot takes to reach. Last
 * come the keys of a day this run is past, and Maeda's charms (0xCB-0xCD), which open nothing. -1: all found. */
static int pe_rand_hint_next(void) {
    unsigned reached = 0, best_rank = 0;
    int best = -1;
    for (unsigned n = 0; n < PE_RAND_SPOTS; ++n)
        if (g_pe_rand_spots[n].day > reached && pe_rand_taken(g_ScriptVariableBank, n)) reached = g_pe_rand_spots[n].day;
    for (unsigned k = 0; k < s_track_key_count; ++k) {
        unsigned n = 0, needs = 0, rank;
        if (pe_rand_track_key(k) != -1) continue;
        while (n + 1 < PE_RAND_SPOTS && !((g_pe_rand_spots[n].flags & PE_RAND_KEY) && g_pe_rand_spots[n].vanilla == s_track_keys[k])) ++n;
        for (uint32_t bits = g_pe_rand_spots[n].needs; bits; bits &= bits - 1) ++needs;
        rank = (s_track_keys[k] >= 0xCB && s_track_keys[k] <= 0xCD ? 200000u : g_pe_rand_spots[n].day < reached ? 100000u : 0) +
               g_pe_rand_spots[n].day * 10000u + needs * 256u + n;
        if (best < 0 || rank < best_rank) best = (int)k, best_rank = rank;
    }
    return best;
}

/* The key the page is about, or -1 with the reason in out. */
static int pe_rand_hint_key(char *out, unsigned size) {
    int k;
    if (!pe_rand_track_ready(out, size)) return -1;
    k = s_hint_pick > 0 ? s_hint_pick - 1 : pe_rand_hint_next();
    if (k < 0) snprintf(out, size, "All keys found");
    return k;
}

static unsigned pe_rand_hint_spot(unsigned k) {
    unsigned n = 0;
    while (n + 1 < PE_RAND_SPOTS && s_layout[n] != s_track_keys[k]) ++n;
    return n;
}

static void pe_rand_hint_text(char *out, unsigned size) {
    char name[64];
    const int k = pe_rand_hint_key(out, size), room = pe_room_number();
    unsigned n;
    int here = 0;
    if (k < 0) return;
    if (pe_rand_track_key((unsigned)k) != -1) { snprintf(out, size, "%s: already found", pe_item_name(s_track_keys[k])); return; }
    n = pe_rand_hint_spot((unsigned)k);
    if (s_hints.exact & pe_rand_hint_bit((unsigned)k)) {
        for (unsigned i = 0; i < PE_RAND_SITES; ++i) here |= g_pe_rand_sites[i].spot == n && (int)g_pe_rand_sites[i].map == room;
        snprintf(out, size, "%s: %s%s", pe_item_name(s_track_keys[k]), pe_rand_spot_name(name, sizeof name, n),
                 here ? ". It's in this room!" : room > 0 ? ". Not in this room" : "");
    } else if (s_hints.place & pe_rand_hint_bit((unsigned)k)) {
        snprintf(out, size, "%s: Day %u, %s", pe_item_name(s_track_keys[k]), (unsigned)g_pe_rand_spots[n].day,
                 pe_rand_area_name(g_pe_rand_spots[n].area));
    } else snprintf(out, size, "%s: no hint yet", pe_item_name(s_track_keys[k]));
}

static void pe_rand_hint_ask(void) {
    char why[64];
    const int k = pe_rand_hint_key(why, sizeof why);
    uint32_t bit;
    if (k < 0 || pe_rand_track_key((unsigned)k) != -1) return;
    bit = pe_rand_hint_bit((unsigned)k);
    if (s_hints.exact & bit) return;
    /* without room in the save the hint is still given, only not remembered */
    if (pe_save_enable_record(&s_hints_record) != PE_SAVE_EMISSION_OK)
        pe_mod_log(MOD_ID, "no save space for the hints: this game won't remember them");
    if (s_hints.place & bit) s_hints.exact |= bit;
    else s_hints.place |= bit;
    pe_log("rand_hint", "item=%#x exact=%d", s_track_keys[k], (s_hints.exact & bit) != 0);
}

static void pe_rand_hint_count_text(char *out, unsigned size) {
    unsigned count = 0;
    if (!pe_rand_track_ready(out, size)) return;
    for (uint32_t bits = s_hints.place; bits; bits &= bits - 1) ++count;
    for (uint32_t bits = s_hints.exact; bits; bits &= bits - 1) ++count;
    snprintf(out, size, "%u", count);
}

static int pe_rand_hint_get(void) { return s_hint_pick; }
static int pe_rand_hint_set(int value) {
    if (value < 0 || value > (int)s_track_key_count) return 0;
    s_hint_pick = value;
    return 1;
}

static void pe_rand_hint_register(void) {   /* after pe_rand_track_register: its keys */
    s_hint_names[0] = "Next in the story";
    for (unsigned k = 0; k < s_track_key_count; ++k) s_hint_names[k + 1] = pe_item_name(s_track_keys[k]);
    pe_menu_page("Hints", "Stuck? Ask where a key is: first the day and place, then the exact spot.", 3);
    pe_menu_register_live_choice("Hints", "Key", "The key to ask about: the next one in story order, or one you pick.",
                                 s_hint_names, s_track_key_count + 1, pe_rand_hint_get, pe_rand_hint_set);
    pe_menu_register_action("Hints", "Get a hint", "The first hint for a key tells its day and place. The second tells its spot, "
                            "and whether it's in the room you're in.", pe_rand_hint_ask);
    pe_menu_register_info("Hints", "Hint", "What you asked for so far about this key. Saved with your game.", pe_rand_hint_text);
    pe_menu_register_info("Hints", "Hints used", "How many hints this game has taken.", pe_rand_hint_count_text);
}

static void pe_rand_next_text(char *out, unsigned size) {
    pe_rand_code_sync();
    if (s_code_refused) snprintf(out, size, "That code has a wrong digit or is from another version");
    else if (!s_enabled) snprintf(out, size, "Not randomized: turn on Randomize new games");
    else snprintf(out, size, "Seed %06u%s", (unsigned)pe_rand_seed(), s_foes_enabled ? ", enemies" : "");
}

/* The code of the game being played, whichever version began it; -1: none. */
static int pe_rand_code_this(void) {
    unsigned options;
    if (!pe_save_loaded() || !s_run.on || s_run.difficulty >= PE_RAND_DIFFICULTIES) return -1;
    options = (s_foes_run.on ? PE_RAND_CODE_ENEMIES : 0) + (PE_RAND_HARD - s_run.difficulty) * PE_RAND_CODE_RULES;
    return pe_rand_code_make(options, s_run.seed % 1000000u, (unsigned)s_run.logic + s_run.table + (s_foes_run.on ? s_foes_run.version : PE_RAND_FOES_VERSION));
}

static void pe_rand_code_this_text(char *out, unsigned size) {
    const int code = pe_rand_code_this();
    if (code < 0) snprintf(out, size, "-");
    else snprintf(out, size, "%09d%s", code, code == s_code_copied ? " (copied)" : "");
}

static int pe_rand_code_to_clipboard(int code) {
    char text[16];
    snprintf(text, sizeof text, "%09d", code);
    if (SDL_SetClipboardText(text)) return 1;
    pe_mod_log(MOD_ID, "copy of the share code failed: %s", SDL_GetError());
    return 0;
}

static void pe_rand_code_copy(void) {
    const int code = pe_rand_code_this();
    if (code >= 0 && pe_rand_code_to_clipboard(code)) s_code_copied = code;
}

/* The end screen. After the credits M431 (the day's results) runs with story value 0x2f4: it zeroes the script
 * variables, spots' taken bits included, and then sends PE_RAND_CMD_CLEARED, with which the EX Game's run replaces
 * this one. So the numbers are taken as that room starts, and shown at the next frame or scene end after the command. */
enum { PE_RAND_RESULTS_MAP = 431, PE_RAND_STORY_OVER = 0x2F4, PE_RAND_FINISH_ROWS = 7 };
static char s_finish_rows[PE_RAND_FINISH_ROWS][64];
static int s_finish_code;

static int pe_rand_finish_scene(void *ctx, void *user) {
    char text[64];
    unsigned seconds;
    (void)ctx;
    (void)user;
    if (pe_room_number() != PE_RAND_RESULTS_MAP || g_ScriptVariableBank[SCRIPT_VAR_AREA] != PE_RAND_STORY_OVER) return 0;
    s_finish_due = s_finish_ready = 0;
    if (!pe_save_loaded() || !pe_rand_ready()) return 0;
    seconds = (unsigned)GAME_TIME_COUNTER(2) / 60u;   /* the save menu's play time */
    s_finish_code = pe_rand_code_this();
    snprintf(s_finish_rows[0], sizeof *s_finish_rows, "Seed: %06u%s%s", (unsigned)s_run.seed, s_rules_names[s_run.difficulty],
             pe_rand_foes_supported() ? ", enemies" : "");
    snprintf(s_finish_rows[1], sizeof *s_finish_rows, "Play time: %u:%02u:%02u", seconds / 3600, seconds / 60 % 60, seconds % 60);
    pe_rand_track_keys_text(text, sizeof text);
    snprintf(s_finish_rows[2], sizeof *s_finish_rows, "Keys found: %s", text);
    pe_rand_track_spots_text(text, sizeof text);
    snprintf(s_finish_rows[3], sizeof *s_finish_rows, "Items found: %s", text);
    pe_rand_hint_count_text(text, sizeof text);
    snprintf(s_finish_rows[4], sizeof *s_finish_rows, "Hints used: %s", text);
    snprintf(s_finish_rows[6], sizeof *s_finish_rows, "Continue");
    s_finish_ready = 1;
    return 0;
}

static int pe_rand_finish_show(void *ctx, void *user) {
    const char *rows[PE_RAND_FINISH_ROWS];
    int copied = 0, row = PE_RAND_FINISH_ROWS - 1;
    (void)ctx;
    (void)user;
    if (!s_finish_due) return 0;
    s_finish_due = s_finish_ready = 0;
    pe_log("rand_finish", "%s; %s; %s; %s; %s", s_finish_rows[0], s_finish_rows[1], s_finish_rows[2], s_finish_rows[3], s_finish_rows[4]);
    for (int i = 0; i < PE_RAND_FINISH_ROWS; ++i) rows[i] = s_finish_rows[i];
    do {   /* a row that only tells something leaves the window up */
        snprintf(s_finish_rows[5], sizeof *s_finish_rows, "Share code: %09d%s", s_finish_code, copied ? " (copied)" : "");
        row = pe_menu_choose("Randomizer complete", "You finished this randomized game. Choose the share code to copy it for a friend.",
                             rows, PE_RAND_FINISH_ROWS, row);
        if (row == 5) copied = pe_rand_code_to_clipboard(s_finish_code);
    } while (row >= 0 && row < PE_RAND_FINISH_ROWS - 1);
    return 0;
}

static int pe_rand_init(void) {
    pe_menu_begin("Randomizer");
    pe_menu_top_page("Randomizer", "Shuffle items from a seed. Set before New Game.", 50);
    pe_menu_register_toggle(0, "Randomize new games", "New Game shuffles items with this seed. Your other mods keep running. "
                            "A game keeps the seed it began with.", &s_enabled, NULL);
    /* above the rows a code changes, so all of them are drawn with it */
    pe_menu_register_info(0, "Next New Game", "What New Game starts with these settings.", pe_rand_next_text);
    pe_menu_register_digits(0, "Share code", "The seed and the enemy setting in one code. Type or paste a friend's to play "
                            "the same run, or copy yours. Both need the same version of the randomizer.", &s_code, 9);
    pe_menu_register_digits(0, "Seed", "Six digits: the same seed gives the same items. Enter types a seed, "
                            "C copies it to share.", &s_seed, 6);
    pe_menu_register_action(0, "Random seed", "Pick a new seed.", pe_rand_random_seed);
    pe_menu_register_toggle(0, "Randomize enemies", "New Game also shuffles enemies with the same seed: each takes another "
                            "enemy's model and moves, from any day, and keeps the strength of the one it replaces. "
                            "Some bosses join in: a rat may take the alligator's place, with its strength. "
                            "Off: items only.", &s_foes_enabled, NULL);
    pe_menu_register_info(0, "This game", "The seed this game was started with. F1 changes only reach the next New Game.",
                          pe_rand_run_text);
    pe_menu_register_info(0, "This game's code", "The share code of the game you're playing.", pe_rand_code_this_text);
    pe_menu_register_action(0, "Copy this game's code", "Copies it, to send to a friend.", pe_rand_code_copy);
    s_code = s_code_shown = pe_rand_code_next();   /* the settings are restored now; the row's own saved value isn't used */
    pe_rand_track_register();
    pe_rand_hint_register();
    pe_menu_begin(0);
    pe_hook_add(PE_HOOK_SCENE_START, pe_rand_scene, NULL, PE_PRIORITY_NORMAL, MOD_ID);
    pe_hook_add(PE_HOOK_SCENE_START, pe_rand_doors, NULL, PE_PRIORITY_NORMAL, MOD_ID);
    pe_hook_add(PE_HOOK_SCENE_START, pe_rand_theater, NULL, PE_PRIORITY_NORMAL, MOD_ID);
    pe_hook_add(PE_HOOK_SCENE_START, pe_rand_blue_door, NULL, PE_PRIORITY_NORMAL, MOD_ID);
    pe_hook_add(PE_HOOK_SCENE_START, pe_rand_francis_door, NULL, PE_PRIORITY_NORMAL, MOD_ID);
    pe_hook_add(PE_HOOK_SCENE_START, pe_rand_officer, NULL, PE_PRIORITY_NORMAL, MOD_ID);
    pe_hook_add(PE_HOOK_SCENE_START, pe_rand_finish_scene, NULL, PE_PRIORITY_NORMAL, MOD_ID);
    pe_hook_add(PE_HOOK_FRAME, pe_rand_finish_show, NULL, PE_PRIORITY_NORMAL, MOD_ID);
    pe_hook_add(PE_HOOK_SCENE_END, pe_rand_finish_show, NULL, PE_PRIORITY_NORMAL, MOD_ID);
    pe_hook_add(PE_HOOK_NEW_GAME, pe_rand_new_game, NULL, PE_PRIORITY_NORMAL, MOD_ID);
    pe_hook_add(PE_HOOK_SAVE_READ, pe_rand_save_read, NULL, PE_PRIORITY_EARLY, MOD_ID);
    /* these read only: rows for keylogic.py */
    pe_hook_add(PE_HOOK_ITEM_ADD, pe_rand_item_add, NULL, PE_PRIORITY_EARLY, MOD_ID);
    pe_hook_add(PE_HOOK_ITEM_COUNT, pe_rand_item_count, NULL, PE_PRIORITY_EARLY, MOD_ID);
    pe_hook_add(PE_HOOK_INV_COMMAND, pe_rand_inv_command, NULL, PE_PRIORITY_EARLY, MOD_ID);
    pe_rand_battle_register();
    pe_rand_model_register();
    pe_rand_ai_register();
    return pe_extension_register(&s_spare_section) < 0 || pe_save_register_conditional(&s_items_record) < 0 || pe_save_register_conditional(&s_record) < 0 ||
           pe_save_register_conditional(&s_foes_record) < 0 || pe_save_register_conditional(&s_plan_record) < 0 ||
           pe_save_register_conditional(&s_hints_record) < 0;
}

const PeMod pe_mod_pe_randomizer = {MOD_ID, "Randomizer", "0.1", NULL, pe_rand_init, NULL};
