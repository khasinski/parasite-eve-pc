/* A randomized run through saves and game updates: the real mod (pe_randomizer.c and its generator) over the
 * real save records (host/pe_save.c). Built as a LATER version than the one shipped (the test's compile
 * definitions raise the logic, table and foe versions), so a save made to look like today's is a run from
 * before an update: it has to go on with the items and enemies it was started with. No disc needed. */
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <assert.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "../mods/pe_randomizer/pe_randomizer.c"
#include "pe_save_admission.h"
#include "pe_save_recovery.h"

enum { OLD_LOGIC = 13, OLD_TABLE = 14, OLD_FOES = 6 };   /* 0.17.3's; keep them: such saves are out there */
_Static_assert(PE_RAND_LOGIC_VERSION > OLD_LOGIC && PE_RAND_TABLE_VERSION > OLD_TABLE && PE_RAND_FOES_VERSION > OLD_FOES,
               "this test is built as a later version");

/* ---- the host, as far as the mod asks ---- */
static int s_mod_on = 1, s_others_on;
static PeHookFn s_new_game, s_save_read, s_frame;
static char s_toast[256];
static const char *s_current = MOD_ID;

int pe_hook_add(int id, PeHookFn fn, void *user, int priority, const char *mod_id) {
    (void)user; (void)priority; (void)mod_id;
    if (id == PE_HOOK_NEW_GAME) s_new_game = fn;
    if (id == PE_HOOK_SAVE_READ) s_save_read = fn;
    if (id == PE_HOOK_FRAME) s_frame = fn;
    return 0;
}
const char *pe_mod_current(void) { return s_current; }
int pe_mod_active(const char *mod_id) { return !mod_id || (!strcmp(mod_id, MOD_ID) ? s_mod_on : s_others_on); }
int pe_mod_requested(const char *mod_id) { (void)mod_id; return 1; }
/* the key pocket (pe_qol), as far as the mod asks */
static unsigned s_pocketed;
static int pocket_held(uint16_t item) { return item == s_pocketed; }
static const PeKeysApi s_pocket = {NULL, pocket_held};
const void *pe_service_get(const char *name, int version) {
    return !strcmp(name, "keys") && version == 1 && s_pocketed ? &s_pocket : NULL;
}
void pe_mod_log(const char *mod_id, const char *fmt, ...) { (void)mod_id; (void)fmt; }
void pe_log(const char *tag, const char *fmt, ...) { (void)tag; (void)fmt; }
static int s_spoiler_on;   /* the spoiler goes to the working directory; off: no file */
int pe_mod_path(char *out, size_t size, const char *file) {
    if (!s_spoiler_on) return -1;
    snprintf(out, size, "randomizer-save-test-%s", file);
    return 0;
}
void pe_toast(const char *text) { snprintf(s_toast, sizeof s_toast, "%s", text); }
int pe_free_field(void) { return 1; }
int pe_save_loaded(void) { return 1; }
int pe_in_battle(void) { return 0; }
static int s_room = -1;

/* the companion file beside a card, as far as the mod asks: one section */
static int s_companion = 1, s_section_on;
static const PeExtensionSection *s_section;
static struct { int on; uint8_t bytes[2048]; } s_file;   /* the last save's */
int pe_extension_register(const PeExtensionSection *section) { assert(section->size <= sizeof s_file.bytes); s_section = section; return 0; }
PeRegResult pe_extension_enable(const PeExtensionSection *section) {
    assert(section == s_section);
    if (!s_companion) return PE_REG_UNSAVEABLE;
    s_section_on = 1;
    return PE_REG_OK;
}
int pe_room_number(void) { return s_room; }

static struct { const char *label; void (*fn)(char *, unsigned); } s_info[64];   /* the tracker's rows */
static unsigned s_info_count, s_info_top;   /* s_info_top: those on the Randomizer page itself */
static void (*s_copy)(void);
static char s_clipboard[32];
bool SDL_SetClipboardText(const char *text) { snprintf(s_clipboard, sizeof s_clipboard, "%s", text); return true; }
const char *SDL_GetError(void) { return ""; }
static int s_answers[8], s_asked_times;   /* the end screen: what the player chooses, window by window */
static char s_screen[7][64];
int pe_menu_choose(const char *title, const char *help, const char *const *names, unsigned count, int initial) {
    assert(title && help && count == 7 && initial >= 0 && initial < 7 && s_asked_times < 8);
    for (unsigned i = 0; i < count; ++i) snprintf(s_screen[i], sizeof s_screen[i], "%s", names[i]);
    return s_answers[s_asked_times++];
}
static void (*s_ask)(void);              /* the Hints page: Get a hint, and the Key row */
static const char *const *s_pick_names;
static unsigned s_pick_count;
static PeMenuSet s_pick;
void pe_menu_begin(const char *page) { (void)page; }
int pe_menu_page(const char *sub, const char *description, int order) { (void)sub; (void)description; (void)order; return 0; }
int pe_menu_top_page(const char *page, const char *description, int order) { (void)page; (void)description; (void)order; return 0; }
int pe_menu_register_toggle(const char *sub, const char *label, const char *description, int *flag, PeMenuPerFrame per_frame) {
    (void)sub; (void)label; (void)description; (void)per_frame;
    *flag = 1;   /* Randomize new games, Randomize enemies */
    return 0;
}
int pe_menu_register_digits(const char *sub, const char *label, const char *description, int *value, unsigned digits) {
    int top = 1;
    (void)sub; (void)description;
    for (unsigned i = 0; i < digits; ++i) top *= 10;
    assert(digits <= 9 && value && *value < top);
    if (!strcmp(label, "Share code")) *value = 123;   /* a stale one from the settings file */
    return 0;
}
int pe_menu_register_action(const char *sub, const char *label, const char *description, void (*fn)(void)) {
    (void)description;
    if (sub && !strcmp(label, "Get a hint")) s_ask = fn;
    if (!strcmp(label, "Copy this game's code")) s_copy = fn;
    return 0;
}
int pe_menu_register_live_choice(const char *sub, const char *label, const char *description, const char *const *names,
                                 unsigned count, PeMenuGet get, PeMenuSet set) {
    (void)sub; (void)label; (void)description;
    s_pick_names = names; s_pick_count = count; s_pick = set;
    assert(get() == 0);
    return 0;
}
int pe_menu_register_info(const char *sub, const char *label, const char *description, void (*fn)(char *, unsigned)) {
    (void)description;
    if (!sub) sub = "";
    s_info_top += !*sub;
    assert(s_info_count < 64 && label && *label && fn);
    s_info[s_info_count].label = label;
    s_info[s_info_count++].fn = fn;
    return 0;
}

/* ---- the game ---- */
Pe1GameState g_GameState;
u32 g_ScriptVariableBank[512];
GameTimerEntry g_GameTimers[4];
SceneRoomSectorRange g_RoomSectorTable[SCENE_ROOM_COUNT];
ScriptCursorValue g_ScriptCursorValue;
SaveRuntimeState g_SaveRuntimeState;
s32 g_InvSlotLimit;
int g_InvOverflowSlotCount;
static ItemDataRecord s_item;
ItemDataRecord *Item_LookupBaseData(unsigned int index) { s_item.kind = index < 0x16 ? 12 : 1; return &s_item; }

/* ---- the enemy switches: only which swaps they were given ---- */
static uint16_t s_forced[PE_RAND_FOES];
static unsigned foe_index(unsigned room, unsigned entity) {
    for (unsigned i = 0; i < PE_RAND_FOES; ++i)
        if (g_pe_rand_foes[i].room == room && g_pe_rand_foes[i].entity == entity) return i;
    assert(!"a foe of the table");
    return 0;
}
void pe_rand_model_clear(void) { for (unsigned i = 0; i < PE_RAND_FOES; ++i) s_forced[i] = (uint16_t)i; }
int pe_rand_model_force(unsigned room, unsigned entity, unsigned from_room, unsigned from_entity) {
    s_forced[foe_index(room, entity)] = (uint16_t)foe_index(from_room, from_entity);
    return 1;
}
void pe_rand_model_register(void) {}
void pe_rand_ai_clear(void) {}
int pe_rand_ai_force(unsigned a, unsigned b, unsigned c, unsigned d) { (void)a; (void)b; (void)c; (void)d; return 1; }
void pe_rand_ai_register(void) {}
void pe_rand_battle_clear(void) {}
int pe_rand_battle_force(unsigned a, unsigned b, unsigned c, unsigned d) { (void)a; (void)b; (void)c; (void)d; return 1; }
int pe_rand_battle_attack(unsigned a, unsigned b, unsigned c, unsigned d) { (void)a; (void)b; (void)c; (void)d; return 1; }
void pe_rand_battle_register(void) {}

/* ---- playing ---- */
static void new_game(int seed) {
    s_seed = seed;
    pe_save_new_game();
    s_section_on = 0;
    memset(s_section->data, 0, s_section->size);
    s_new_game(&(PeHookNewGame){PE_NEW_GAME_TITLE}, NULL);
}
static void save(uint8_t *card) {
    memset(card, 0, 0x2000);
    assert(pe_save_try_write(card) == 0);   /* never refused */
    s_file.on = s_section_on;
    memcpy(s_file.bytes, s_section->data, s_section->size);
}
static void load_from(const uint8_t *card, int with_file) {
    s_toast[0] = 0;
    /* another game was played in between: nothing may be left over from it */
    memset(&s_items, 0xEE, sizeof s_items);
    memset(&s_kept_plan, 0xEE, sizeof s_kept_plan);
    memset(&s_hints, 0xEE, sizeof s_hints);
    assert(!pe_save_wants_alone(card));   /* other mods stay on, whatever the save */
    pe_save_on_read(card);
    s_section_on = with_file && s_file.on;
    if (s_section_on) memcpy(s_section->data, s_file.bytes, s_section->size);
    else memset(s_section->data, 0, s_section->size);
    if (s_mod_on) s_save_read((void *)card, NULL);
    if (s_frame) s_frame(NULL, NULL);
}
static void load(const uint8_t *card) { load_from(card, 0); }
static int has(const uint8_t *card, const char *name) {
    uint8_t bytes[744];
    unsigned version, size;
    return pe_save_peek(card, name, &version, bytes, sizeof bytes, &size) == 1;
}
/* The card's run as an earlier version wrote it. */
static void as_version(uint8_t *card, unsigned logic, unsigned table, unsigned foes) {
    PeRandRun run = s_run;
    PeRandFoesRun f = s_foes_run;
    run.logic = (uint8_t)logic; run.table = (uint8_t)table; f.version = (uint8_t)foes;
    assert(pe_save_recovery_patch(card, "pe_randomizer.run", 1, &run, sizeof run) == 0);
    assert(pe_save_recovery_patch(card, "pe_randomizer.foes", 1, &f, sizeof f) == 0);
}

/* The spoiler names every spot as the player knows it, each differently, and lists every change once. */
static void spoiler(void) {
    static char text[128 * 1024], names[PE_RAND_SPOTS][64];
    const char *path = "randomizer-save-test-randomizer-641276.txt";
    unsigned changed = 0, listed = 0;
    size_t size;
    FILE *f;
    for (unsigned n = 0; n < PE_RAND_SPOTS; ++n) {
        pe_rand_spot_name(names[n], sizeof names[n], n);
        assert(g_pe_rand_spots[n].day >= 1 && g_pe_rand_spots[n].day <= 6 && !strchr(names[n], '?'));
        for (unsigned i = 0; i < n; ++i) assert(strcmp(names[i], names[n]));
    }
    assert(!strcmp(pe_item_name(0x29), "DEFENSE 1 29") && !strcmp(pe_item_shown(names[0], sizeof names[0], 0x29), "DEFENSE 1"));
    assert(!strcmp(pe_item_shown(names[0], sizeof names[0], 0x04), pe_item_name(0x04)));   /* any other name stays */
    pe_rand_spot_name(names[0], sizeof names[0], 0);
    s_spoiler_on = 1;
    new_game(641276);
    s_spoiler_on = 0;
    f = fopen(path, "r");
    assert(f);
    size = fread(text, 1, sizeof text - 1, f);
    text[size] = 0;
    fclose(f);
    remove(path);
    assert(size && size < sizeof text - 1 && strstr(text, "seed 641276"));
    for (unsigned n = 0; n < PE_RAND_SPOTS; ++n) {
        changed += s_layout[n] != g_pe_rand_spots[n].vanilla;
        if (pe_is_key_item(s_layout[n])) assert(strstr(text, names[n]));
    }
    for (const char *at = strstr(text, "Every changed spot"); (at = strstr(at, ", spot ")); ++at) ++listed;
    assert(changed && listed == changed);
}

static struct { uint8_t bytes[560]; } s_other;
static const PeSaveRecord s_other_record = {"pe_other.data", 1, &s_other, sizeof s_other, NULL, NULL, NULL, NULL, NULL};

static const char *row(const char *label) {
    static char text[128];
    for (unsigned i = 0; i < s_info_count; ++i)
        if (!strcmp(s_info[i].label, label)) { s_info[i].fn(text, sizeof text); return text; }
    assert(!"no such row");
    return "";
}

static void take(unsigned n) {
    const PeRandTaken *t = &g_pe_rand_taken[n];
    if (t->bit) g_ScriptVariableBank[t->var] |= t->value;
    else if (g_ScriptVariableBank[t->var] < t->value) g_ScriptVariableBank[t->var] = t->value;
}

/* The tracker: every key and place has its row, an unfound key's place is never told, and a taken spot counts in its
 * own place only. */
static void tracker(void) {
    char name[64], label[64];
    unsigned keys = 0;
    assert(sizeof g_pe_rand_taken / sizeof *g_pe_rand_taken == PE_RAND_SPOTS);
    for (unsigned n = 0; n < PE_RAND_SPOTS; ++n) {
        keys += (g_pe_rand_spots[n].flags & PE_RAND_KEY) != 0;
        snprintf(label, sizeof label, "Day %u, %s", (unsigned)g_pe_rand_spots[n].day, pe_rand_area_name(g_pe_rand_spots[n].area));
        row(label);
    }
    assert(keys == s_track_key_count && s_info_count == s_track_key_count + s_track_place_count + 4 + s_info_top);
    memset(g_ScriptVariableBank, 0, sizeof g_ScriptVariableBank);
    memset(g_AyaInventoryItems, 0, sizeof g_AyaInventoryItems);
    new_game(641276);
    assert(!strcmp(row("Keys found"), "0 of 17") && !strcmp(row("All places"), "0 of 196"));
    assert(!strcmp(row("Day 2, Central Park"), "0 of 24"));
    for (unsigned k = 0; k < s_track_key_count; ++k) {
        const char *key = pe_item_name(s_track_keys[k]);
        unsigned n = 0;
        while (s_layout[n] != s_track_keys[k]) assert(++n < PE_RAND_SPOTS);
        memset(g_ScriptVariableBank, 0, sizeof g_ScriptVariableBank);
        assert(!strcmp(row(key), "Not found"));
        take(n);
        assert(!strcmp(row(key), pe_rand_spot_name(name, sizeof name, n)));
        snprintf(label, sizeof label, "Day %u, %s", (unsigned)g_pe_rand_spots[n].day, pe_rand_area_name(g_pe_rand_spots[n].area));
        assert(!strncmp(row(label), "1 of ", 5));
    }
    memset(g_ScriptVariableBank, 0, sizeof g_ScriptVariableBank);
    g_AyaInventoryItems[0] = (s16)s_track_keys[0];   /* in the bag some other way */
    assert(!strcmp(row(pe_item_name(s_track_keys[0])), "Found") && !strcmp(row("Keys found"), "1 of 17"));
    g_AyaInventoryItems[0] = 0;
    {   /* a chest Aya swapped into: closed again, but its own item is taken */
        unsigned n = 0;
        while (!g_pe_rand_taken[n].left) ++n;
        assert(g_pe_rand_spots[n].kind == PE_RAND_CHEST && !strcmp(row("All places"), "0 of 196"));
        g_ScriptVariableBank[g_pe_rand_taken[n].left] = 5;
        assert(!strcmp(row("All places"), "1 of 196"));
        g_ScriptVariableBank[g_pe_rand_taken[n].left] = 0;
    }
    for (unsigned n = 0; n < PE_RAND_SPOTS; ++n) take(n);
    assert(!strcmp(row("Keys found"), "17 of 17") && !strcmp(row("All places"), "196 of 196") && !strcmp(row("Day 2, Central Park"), "24 of 24"));
    memset(g_ScriptVariableBank, 0, sizeof g_ScriptVariableBank);
}

/* Hints: nothing until asked, then the place, then the spot; kept by the save, and gone with a new game. */
static void hints(void) {
    static uint8_t before[0x2000], after[0x2000];
    char spot[64], want[160], place[64];
    memset(g_ScriptVariableBank, 0, sizeof g_ScriptVariableBank);
    new_game(641276);
    save(before);
    assert(!has(before, "pe_randomizer.hints"));   /* no space taken by a run without hints */
    assert(s_pick_count == s_track_key_count + 1 && !strcmp(row("Hints used"), "0"));
    for (unsigned k = 0; k < s_track_key_count; ++k) {
        const char *key = pe_item_name(s_track_keys[k]);
        const unsigned n = pe_rand_hint_spot(k);
        unsigned site = 0;
        assert(s_layout[n] == s_track_keys[k] && !strcmp(s_pick_names[k + 1], key) && s_pick((int)k + 1));
        while (g_pe_rand_sites[site].spot != n) ++site;
        snprintf(want, sizeof want, "%s: no hint yet", key);
        assert(!strcmp(row("Hint"), want));
        s_ask();
        snprintf(place, sizeof place, "Day %u, %s", (unsigned)g_pe_rand_spots[n].day, pe_rand_area_name(g_pe_rand_spots[n].area));
        snprintf(want, sizeof want, "%s: %s", key, place);
        assert(!strcmp(row("Hint"), want));
        s_ask();
        snprintf(want, sizeof want, "%s: %s", key, pe_rand_spot_name(spot, sizeof spot, n));
        assert(!strcmp(row("Hint"), want));   /* no room to compare with */
        s_room = g_pe_rand_sites[site].map;
        assert(strstr(row("Hint"), "It's in this room!"));
        s_room = 1;
        assert(strstr(row("Hint"), "Not in this room"));
        s_room = -1;
        s_ask();   /* nothing more to tell, nothing counted */
        snprintf(want, sizeof want, "%u", 2 * (k + 1));
        assert(!strcmp(row("Hints used"), want));
        take(n);
        snprintf(want, sizeof want, "%s: already found", key);
        assert(!strcmp(row("Hint"), want));
        memset(g_ScriptVariableBank, 0, sizeof g_ScriptVariableBank);
    }
    save(after);
    assert(has(after, "pe_randomizer.hints"));
    load(before);
    assert(!strcmp(row("Hints used"), "0"));
    load(after);
    assert(!strcmp(row("Hints used"), "34"));
    new_game(641276);
    assert(!strcmp(row("Hints used"), "0"));
    /* Next in the story: every key in turn as they are found, the charms last; a key of a day gone by waits. */
    assert(s_pick(0) && !s_pick((int)s_pick_count) && !s_pick(-1));
    for (unsigned left = s_track_key_count; left; --left) {
        const int k = pe_rand_hint_next();
        assert(k >= 0 && (left > 3) == !(s_track_keys[k] >= 0xCB && s_track_keys[k] <= 0xCD));
        if (left == s_track_key_count) assert(s_track_keys[k] == 0xC8);
        g_AyaInventoryItems[left] = (s16)s_track_keys[k];
    }
    assert(!strcmp(row("Hint"), "All keys found"));
    s_ask();
    assert(!strcmp(row("Hints used"), "0"));
    memset(g_AyaInventoryItems, 0, sizeof g_AyaInventoryItems);
    for (unsigned n = 0; n < PE_RAND_SPOTS; ++n)
        if (g_pe_rand_spots[n].day == 5 && !pe_is_key_item(s_layout[n])) { take(n); break; }
    assert(s_track_keys[pe_rand_hint_next()] == 0xD5);   /* the Museum's */
    memset(g_ScriptVariableBank, 0, sizeof g_ScriptVariableBank);
}

/* The share code: a friend's gives the same seed, enemies and layout; no single wrong digit, swapped pair or code
 * from another version does. */
static void share_code(void) {
    static uint16_t layout[PE_RAND_SPOTS], plan[PE_RAND_FOES];
    char text[32];
    const int versions = PE_RAND_CODE_VERSIONS;
    int code;
    for (int seed = 0; seed <= 999999; seed += seed < 1000 || seed >= 999000 ? 1 : 997)
        for (int foes = 0; foes < 2; ++foes) {
            s_seed = seed; s_foes_enabled = foes;
            code = pe_rand_code_next();
            assert(code >= 0 && code <= 999999999);
            s_seed = 5; s_foes_enabled = !foes;
            assert(pe_rand_code_take(code) && s_seed == seed && s_foes_enabled == foes);
        }
    /* every one-digit slip and swap of neighbours, over codes of both kinds */
    for (int seed = 7; seed <= 999999; seed += 9973)
        for (int foes = 0; foes < 2; ++foes) {
            s_seed = seed; s_foes_enabled = foes;
            code = pe_rand_code_next();
            for (int at = 1, i = 0; i < 9; ++i, at *= 10) {
                const int digit = code / at % 10, next = i < 8 ? code / at / 10 % 10 : digit;
                for (int d = 0; d < 10; ++d) if (d != digit) assert(!pe_rand_code_take(code + (d - digit) * at));
                if (next != digit) assert(!pe_rand_code_take(code + (next - digit) * at + (digit - next) * at * 10));
            }
            assert(s_seed == seed && s_foes_enabled == foes);   /* refused: nothing changed */
        }
    for (int by = 1; by < 100; ++by) assert(!pe_rand_code_take(pe_rand_code_make(0, 641276, (unsigned)(versions + by))));
    assert(!pe_rand_code_take(pe_rand_code_make(PE_RAND_CODE_RULES, 641276, (unsigned)versions)));   /* Medium rules */
    assert(!pe_rand_code_take(-1));

    /* the rows: what one player copies from their game, another pastes */
    s_foes_enabled = 1;
    new_game(641276);
    memcpy(layout, s_layout, sizeof layout);
    memcpy(plan, s_plan, sizeof plan);
    s_copy();
    snprintf(text, sizeof text, "%s (copied)", s_clipboard);
    assert(strlen(s_clipboard) == 9 && !strcmp(row("This game's code"), text) && !strcmp(row("Next New Game"), "Seed 641276, enemies"));
    assert(s_code == atoi(s_clipboard));
    s_foes_enabled = 0;
    new_game(111111);
    assert(strcmp(row("This game's code"), s_clipboard) && !strcmp(row("Next New Game"), "Seed 111111"));
    s_code = atoi(s_clipboard) + 1;
    assert(strstr(row("Next New Game"), "wrong digit") && s_seed == 111111 && !s_foes_enabled && s_code == pe_rand_code_next());
    assert(strstr(row("Next New Game"), "wrong digit"));
    s_seed = 222222;   /* any change of the settings ends the message */
    assert(!strcmp(row("Next New Game"), "Seed 222222"));
    s_code = atoi(s_clipboard);
    assert(!strcmp(row("Next New Game"), "Seed 641276, enemies"));
    s_seed = 111111; s_foes_enabled = 0;
    row("Next New Game");
    s_code = atoi(s_clipboard);   /* pasted, and New Game before the page was drawn again */
    pe_save_new_game();
    s_new_game(&(PeHookNewGame){PE_NEW_GAME_TITLE}, NULL);
    assert(s_run.seed == 641276 && s_foes_run.on && !memcmp(layout, s_layout, sizeof layout) && !memcmp(plan, s_plan, sizeof plan));
    s_enabled = 0;
    assert(strstr(row("Next New Game"), "Not randomized"));
    s_enabled = 1;
}

/* The key pocket beside it: a key there counts as held, and a shut gate is the last answer to the game's question. */
static void beside(void) {
    static union { uint32_t word[0x10000]; uint8_t byte[0x40000]; } room;
    const void *was = g_GameState.loaded_scene_assets;
    unsigned shut = 0;
    s_pocketed = 0xD2;
    assert(pe_rand_holds(0xD2) && !pe_rand_holds(0xD1));
    s_pocketed = 0;
    assert(!pe_rand_holds(0xD2));
    memset(g_ScriptVariableBank, 0, sizeof g_ScriptVariableBank);
    new_game(641276);
    g_GameState.loaded_scene_assets = (void *)room.byte;
    for (unsigned l = 0; l < PE_RAND_LOCKS; ++l) {
        const PeRandLock *lock = &g_pe_rand_locks[l];
        int item = lock->item, count = 7, *args[2] = {&item, &count};
        if (s_layout[lock->spot] == g_pe_rand_spots[lock->spot].vanilla) continue;
        assert(lock->at + 16 <= sizeof room);
        s_room = lock->map;
        g_RoomSectorTable[lock->map - 1].roomSectors = sizeof room / 2048;
        room.word[lock->at / 4] = 168;
        g_ScriptCursorAddress = (uintptr_t)(room.byte + lock->at + 16);
        assert(pe_rand_item_count(args, NULL) == PE_HANDLED_STOP && count == 0);
        g_ScriptVariableBank[lock->var] |= lock->bit;
        assert(pe_rand_item_count(args, NULL) == 0);
        g_ScriptVariableBank[lock->var] = 0;
        room.word[lock->at / 4] = 0;
        ++shut;
    }
    assert(shut);
    g_GameState.loaded_scene_assets = (void *)was;
    s_room = -1;
}

/* The end screen: numbers from before the ending wipes them, shown once, after the game says it is cleared. */
static void end_screen(void) {
    PeHookInvCommand other = {1102, 1, 0}, cleared = {PE_RAND_CMD_CLEARED, 0, 0};
    unsigned key = 0;
    s_foes_enabled = 1;
    new_game(641276);
    memset(g_ScriptVariableBank, 0, sizeof g_ScriptVariableBank);
    while (s_layout[key] != 0xC8) ++key;
    take(key);
    s_pick(2);   /* another key: a found one gets no hint */
    s_ask();
    g_GameTimers[2].current = ((8 * 60 + 5) * 60 + 9) * 60;
    s_room = PE_RAND_RESULTS_MAP;
    g_ScriptVariableBank[SCRIPT_VAR_AREA] = 0x138;   /* the results of an earlier day */
    pe_rand_finish_scene(NULL, NULL);
    pe_rand_inv_command(&cleared, NULL);
    pe_rand_finish_show(NULL, NULL);
    assert(!s_asked_times);
    g_ScriptVariableBank[SCRIPT_VAR_AREA] = PE_RAND_STORY_OVER;
    pe_rand_finish_scene(NULL, NULL);
    snprintf(s_clipboard, sizeof s_clipboard, "-");
    const int code = pe_rand_code_this(), spots = 1 + (g_pe_rand_taken[195].var == SCRIPT_VAR_AREA) + (g_pe_rand_taken[78].var == SCRIPT_VAR_AREA);
    char want[64];
    memset(g_ScriptVariableBank, 0, sizeof g_ScriptVariableBank);   /* the ending wipes them */
    pe_rand_inv_command(&other, NULL);
    pe_rand_finish_show(NULL, NULL);
    assert(!s_asked_times);
    pe_rand_inv_command(&cleared, NULL);
    s_seed = 5; s_foes_enabled = 0;   /* and the EX Game's run starts before the window opens */
    pe_save_new_game();
    s_new_game(&(PeHookNewGame){PE_NEW_GAME_EX}, NULL);
    assert(s_run.seed == 5);
    s_answers[0] = 2; s_answers[1] = 5; s_answers[2] = 6;   /* a plain row, the code, Continue */
    pe_rand_finish_show(NULL, NULL);
    assert(s_asked_times == 3);
    assert(!strcmp(s_screen[0], "Seed: 641276, enemies") && !strcmp(s_screen[1], "Play time: 8:05:09"));
    assert(!strcmp(s_screen[2], "Keys found: 1 of 17") && !strcmp(s_screen[4], "Hints used: 1") && !strcmp(s_screen[6], "Continue"));
    snprintf(want, sizeof want, "Items found: %d of 196", spots);
    assert(!strcmp(s_screen[3], want));
    snprintf(want, sizeof want, "Share code: %09d (copied)", code);
    assert(!strcmp(s_screen[5], want) && atoi(s_clipboard) == code);
    pe_rand_inv_command(&cleared, NULL);   /* once a run */
    pe_rand_finish_show(NULL, NULL);
    assert(s_asked_times == 3);
    /* no window (headless, or none yet): given up, not asked for every frame */
    s_asked_times = 0; s_answers[0] = -1;
    g_ScriptVariableBank[SCRIPT_VAR_AREA] = PE_RAND_STORY_OVER;
    pe_rand_finish_scene(NULL, NULL);
    pe_rand_inv_command(&cleared, NULL);
    pe_rand_finish_show(NULL, NULL);
    pe_rand_finish_show(NULL, NULL);
    assert(s_asked_times == 1);
    /* a game that isn't randomized, and one left for the title's New Game */
    pe_rand_finish_scene(NULL, NULL);
    pe_rand_inv_command(&cleared, NULL);
    new_game(7);
    pe_rand_finish_show(NULL, NULL);
    s_enabled = 0;
    new_game(7);
    pe_rand_finish_scene(NULL, NULL);
    pe_rand_inv_command(&cleared, NULL);
    pe_rand_finish_show(NULL, NULL);
    assert(s_asked_times == 1);
    s_enabled = 1;
    s_room = -1;
    memset(g_ScriptVariableBank, 0, sizeof g_ScriptVariableBank);
}

int main(void) {
    static uint8_t card[0x2000], old[0x2000], bare[0x2000], again[0x2000];
    static uint16_t layout[PE_RAND_SPOTS], plan[PE_RAND_FOES], plan6[PE_RAND_FOES];
    PeRandItems items;
    PeRandPlan kept6, upgraded;

    assert(pe_rand_init() == 0);
    assert(s_code == s_code_shown && s_code == pe_rand_code_next());   /* not the stale one */
    s_current = "pe_other";
    assert(pe_save_register(&s_other_record) == 0);

    /* A new game keeps its layout and plan, and they come back. */
    new_game(641276);
    assert(s_run.on && s_foes_run.on && s_layout_ready && s_items.count == PE_RAND_SPOTS && s_kept_plan.count == PE_RAND_FOES);
    memcpy(layout, s_layout, sizeof layout);
    memcpy(plan, s_plan, sizeof plan);
    assert(!memcmp(plan, s_forced, sizeof plan) && s_plan_moved > 200);
    save(card);
    load(card);
    assert(pe_rand_ready() && !memcmp(layout, s_layout, sizeof layout) && !memcmp(plan, s_forced, sizeof plan) && !s_toast[0]);

    /* The update: a run of an older version. This one's generator gives its seed something else (seed 111111's
     * layout stands for that: the run below is written with seed 641276's things under seed 111111), and it
     * goes on with its own. */
    new_game(111111);
    assert(memcmp(layout, s_layout, sizeof layout) && memcmp(plan, s_plan, sizeof plan));
    save(old);
    as_version(old, OLD_LOGIC, OLD_TABLE, OLD_FOES);
    load(card);
    assert(pe_save_recovery_patch(old, "pe_randomizer.items", 1, &s_items, sizeof s_items) == 0);
    /* its enemies: seed 641276's of that version, by its own foe numbers */
    s_foes_run.version = OLD_FOES;
    memset(&s_kept_plan, 0, sizeof s_kept_plan);
    pe_rand_foes_apply();
    memcpy(plan6, s_plan, sizeof plan6);
    kept6 = s_kept_plan;
    assert(kept6.count == PE_RAND_PLAN1_FOES && memcmp(plan6, plan, sizeof plan));
    assert(pe_save_recovery_patch(old, "pe_randomizer.plan", 2, &kept6, sizeof kept6) == 0);
    load(old);
    assert(s_run.logic == OLD_LOGIC && s_run.seed == 111111);
    assert(pe_rand_ready() && !memcmp(layout, s_layout, sizeof layout));
    assert(s_plan_given && !memcmp(plan6, s_forced, sizeof plan));
    assert(s_result.keys_moved && !s_result.keys_locked);
    /* and its next saves hold the same */
    save(again);
    load(card); load(again);
    assert(s_run.logic == OLD_LOGIC && pe_rand_ready() && !memcmp(layout, s_layout, sizeof layout) && !memcmp(plan6, s_forced, sizeof plan));

    /* The plan's first record version (its 259 foes and no more room) reads as the same plan. */
    {
        uint8_t first[2 + 259 + 33];
        memcpy(first, &kept6.count, 2);
        memcpy(first + 2, kept6.low, 259);
        memcpy(first + 2 + 259, kept6.high, 33);
        assert(!pe_rand_plan_upgrade(&upgraded, first, sizeof first, 1) && !memcmp(&upgraded, &kept6, sizeof kept6));
        assert(pe_rand_plan_upgrade(&upgraded, first, sizeof first - 1, 1) && pe_rand_plan_upgrade(&upgraded, first, sizeof first, 0));
    }

    /* A run whose enemies are an older version's and whose save has no plan: its seed gives them again, and the
     * next save keeps them. */
    new_game(641276);
    assert(pe_save_retire_record(&s_plan_record) == 0);
    save(bare);
    as_version(bare, PE_RAND_LOGIC_VERSION, PE_RAND_TABLE_VERSION, OLD_FOES);
    load(card); load(bare);
    assert(!s_toast[0] && s_plan_given && !memcmp(plan6, s_forced, sizeof plan) && !memcmp(&s_kept_plan, &kept6, sizeof kept6));
    save(again);
    load(card); load(again);
    assert(has(again, "pe_randomizer.plan") && !memcmp(plan6, s_forced, sizeof plan));

    /* A run of an older version with no layout in it (0.17.3 and before): vanilla, said so, its record kept. */
    new_game(111111);
    assert(pe_save_retire_record(&s_items_record) == 0 && pe_save_retire_record(&s_plan_record) == 0);
    save(bare);
    assert(!has(bare, "pe_randomizer.items") && !has(bare, "pe_randomizer.plan"));
    memcpy(old, bare, sizeof old);
    as_version(old, OLD_LOGIC, OLD_TABLE, OLD_FOES);
    load(old);
    assert(!pe_rand_ready() && !s_plan_given && strstr(s_toast, "another version"));
    save(again);
    assert(has(again, "pe_randomizer.run"));

    /* The same from this version: the seed gives the layout, and the next save keeps it. */
    load(bare);
    assert(!s_toast[0] && pe_rand_ready() && s_items.count == PE_RAND_SPOTS && s_kept_plan.count == PE_RAND_FOES);
    save(again);
    assert(has(again, "pe_randomizer.items") && has(again, "pe_randomizer.plan"));

    /* Versions a stored layout can't be read with: numbers from before PE_RAND_SPOTS_SINCE, or a newer build's. */
    memcpy(old, card, sizeof old);
    load(card);
    as_version(old, OLD_LOGIC, PE_RAND_SPOTS_SINCE - 1, OLD_FOES);
    load(old);
    assert(!pe_rand_ready());
    load(card);
    as_version(old, PE_RAND_LOGIC_VERSION + 1, PE_RAND_TABLE_VERSION, OLD_FOES);
    load(old);
    assert(!pe_rand_ready());
    load(card);
    as_version(old, OLD_LOGIC, OLD_TABLE, PE_RAND_FOES_SINCE - 1);   /* only the enemies: the items go on */
    load(old);
    assert(pe_rand_ready() && !s_plan_given && strstr(s_toast, "enemies are from another version"));

    /* A layout that lost an item isn't used: this version's run makes it anew, an older one plays vanilla. */
    load(card);
    memcpy(old, card, sizeof old);
    items = s_items;
    items.item[0] = items.item[0] == 1 ? 2 : 1;
    assert(pe_save_recovery_patch(old, "pe_randomizer.items", 1, &items, sizeof items) == 0);
    load(old);
    assert(pe_rand_ready() && !memcmp(layout, s_layout, sizeof layout));
    as_version(old, OLD_LOGIC, OLD_TABLE, OLD_FOES);
    load(old);
    assert(!pe_rand_ready());

    /* The mod off, another mod's data beside it: the save is made all the same. What doesn't fit is left out,
     * the run itself never, and this version gives the layout again from the seed. */
    s_mod_on = 0; s_others_on = 1;
    load(card);
    memset(&s_other, 0x5A, sizeof s_other);
    save(again);
    assert(has(again, "pe_other.data") && has(again, "pe_randomizer.run") && has(again, "pe_randomizer.foes"));
    assert(!has(again, "pe_randomizer.items") && !has(again, "pe_randomizer.plan"));
    s_mod_on = 1;
    load(again);
    assert(s_others_on && pe_rand_ready() && !memcmp(layout, s_layout, sizeof layout) && !memcmp(plan, s_forced, sizeof plan));
    save(again);   /* the other mod's data is still there, and still no refusal */
    assert(has(again, "pe_other.data") && !has(again, "pe_randomizer.items"));

    /* All of them on from the start: the save has no room for the layout, so the companion file has it, and the run
     * goes on in a later version with it and only with it. */
    s_companion = 1;
    memset(&s_other, 0x5A, sizeof s_other);
    new_game(641276);
    memcpy(layout, s_layout, sizeof layout);
    memcpy(plan, s_plan, sizeof plan);
    save(again);
    assert(has(again, "pe_other.data") && !has(again, "pe_randomizer.items") && s_file.on);
    assert(!s_spare_warned);
    as_version(again, OLD_LOGIC, OLD_TABLE, PE_RAND_FOES_VERSION);
    load_from(again, 1);
    assert(s_run.logic == OLD_LOGIC && pe_rand_ready() && !memcmp(layout, s_layout, sizeof layout) && !memcmp(plan, s_forced, sizeof plan));
    save(again);
    assert(s_file.on);
    load_from(again, 1);
    assert(pe_rand_ready() && !memcmp(layout, s_layout, sizeof layout));
    load_from(again, 0);
    assert(!pe_rand_ready() && strstr(s_toast, "another version"));
    s_companion = 0;   /* no companion either: said in the log, and the run plays */
    new_game(641276);
    assert(s_spare_warned && pe_rand_ready() && !memcmp(layout, s_layout, sizeof layout));
    s_companion = 1;
    s_others_on = 0;   /* room again: no companion file for it */
    new_game(641276);
    save(again);
    assert(has(again, "pe_randomizer.items") && !s_file.on);

    /* A game that isn't randomized holds none of it. */
    beside();
    spoiler();
    tracker();
    hints();
    share_code();
    end_screen();
    s_enabled = 0;
    new_game(5);
    s_ask();
    s_clipboard[0] = 0;
    s_copy();
    assert(!strcmp(row("This game's code"), "-") && !s_clipboard[0]);
    assert(!strcmp(row("Hint"), "-") && !strcmp(row("Hints used"), "-"));
    assert(!strcmp(row("Keys found"), "-") && !strcmp(row("Day 2, Central Park"), "-"));
    save(again);
    assert(!has(again, "pe_randomizer.run") && !has(again, "pe_randomizer.items") && !has(again, "pe_randomizer.plan"));

    puts("pe_mod_randomizer_save: ok");
    return 0;
}
