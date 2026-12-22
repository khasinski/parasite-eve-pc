/* The restored precinct's running part against a stand-in host: the drill's life (win, flee), the
 * ranking's save section, the hatch, and the room data given to the game. */
#include <assert.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "../mods/pe_qol/restored/precinct/pe_restored_precinct.c"

u8 g_GameRegion;
PeDisc *g_CdImage;
SceneRoomSectorRange g_RoomSectorTable[SCENE_ROOM_COUNT];
u32 g_ScriptVariableBank[512];
Pe1GameState g_GameState;
SaveRuntimeState g_SaveRuntimeState;
struct FieldActor *g_PlayerEntity;

static struct { int id, priority; PeHookFn fn; } s_hooks[16];
static int s_hook_count, s_battle, s_free = 1, s_enables, s_asked;
static const PeExtensionSection *s_section;

int pe_hook_add(int id, PeHookFn fn, void *user, int priority, const char *mod_id) {
    (void)user; (void)mod_id;
    s_hooks[s_hook_count].id = id;
    s_hooks[s_hook_count].priority = priority;
    s_hooks[s_hook_count++].fn = fn;
    return 0;
}
static void fire(int id, void *ctx) {
    for (int i = 0; i < s_hook_count; ++i) if (s_hooks[i].id == id) s_hooks[i].fn(ctx, NULL);
}
int pe_extension_register(const PeExtensionSection *s) { s_section = s; return 0; }
PeRegResult pe_extension_enable(const PeExtensionSection *s) { assert(s == s_section); ++s_enables; return PE_REG_OK; }
void pe_mod_log(const char *mod_id, const char *fmt, ...) { (void)mod_id; (void)fmt; }
int pe_menu_page(const char *sub, const char *help, int order) { (void)sub; (void)help; (void)order; return 0; }
int pe_menu_register_toggle(const char *sub, const char *label, const char *description, int *value,
                            void (*changed)(void)) {
    (void)sub; (void)label; (void)description; (void)value; (void)changed;
    return 0;
}
void pe_state_bool(PeStateWriter *w, const char *k, int v) { (void)w; (void)k; (void)v; }
void pe_state_int(PeStateWriter *w, const char *k, long long v) { (void)w; (void)k; (void)v; }
void pe_state_text(PeStateWriter *w, const char *k, const char *v) { (void)w; (void)k; (void)v; }
int pe_in_battle(void) { return s_battle; }
int pe_free_field(void) { return s_free && !s_battle; }
int pe_game_loaded(void) { return 1; }
int pe_room_number(void) { return PE_PRECINCT_M110_GARAGE; }
int pe_encounter_roll(const unsigned char *code, size_t bytes) { (void)code; (void)bytes; return 1; }
int pe_npc_spawn(const PeNpcSpec *spec) { (void)spec; return 0; }
void pe_npc_despawn_owner(const char *owner) { (void)owner; }
void pe_npc_draw_all(void) {}
int pe_npc_find_near(int x, int z, const char *owner, PeNpcSpec *out) { (void)x; (void)z; (void)owner; (void)out; return -1; }
const char *pe_npc_name(int handle) { (void)handle; return ""; }
void pe_restored_door_sparkle(const PeRestoredDoor *door, void *ot, int slot) { (void)door; (void)ot; (void)slot; }
int pe_restored_text_show(const char *text) { (void)text; return 1; }
int pe_restored_text_open(void) { return 0; }
int pe_restored_confirm(const char *prompt, const char *yes, const char *no, PeRestoredConfirmFn fn, void *user) {
    (void)prompt; (void)yes; (void)no; (void)fn; (void)user;
    return ++s_asked;
}
void pe_restored_transfer(uint32_t token, uint32_t from, const char *tag) { (void)token; (void)from; (void)tag; }
int Script_LoadGeomState(int **args) { (void)args; return 0; }

/* A disc whose rooms aren't the known ones. */
int pe_disc_room(int map, PeRoomBlobs *out) { (void)map; memset(out, 0, sizeof *out); return 1; }
void pe_disc_room_free(PeRoomBlobs *room) { (void)room; }

static void start_drill(void) {
    static union { SceneAssetView view; unsigned char bytes[4096]; } room;
    int start = 0, end = 100;
    PeHookScriptRandom roll = {.start = &start, .end = &end, .next = (const unsigned *)(room.bytes + 64)};
    g_GameState.loaded_scene_assets = &room.view;
    g_RoomSectorTable[PE_PRECINCT_M110_GARAGE - 1].roomSectors = 2;
    s_drill_armed = 1;
    fire(PE_HOOK_SCRIPT_RANDOM, &roll);
    assert(s_drill_active && !s_drill_armed && end == 1);
    fire(PE_HOOK_FRAME, NULL);              /* the roll's own frame, before the battle: still on */
    assert(s_drill_active);
}
static void fight(int frames) {
    s_battle = 1;
    while (frames--) fire(PE_HOOK_BATTLE_UPDATE, NULL);
}

int main(void) {
    int enabled = 1, i;
    PeHookNewGame new_game = {0};

    assert(!g_pe_restored_precinct.default_enabled);   /* new rooms are opt-in */
    g_pe_restored_precinct.init("pe_qol", &enabled);
    assert(s_section && s_section->data == &s_ranking && s_section->size == sizeof s_ranking);
    for (i = 0; i < s_hook_count; ++i)      /* ahead of Battle frequency, which leaves no roll to see */
        if (s_hooks[i].id == PE_HOOK_SCRIPT_RANDOM) assert(s_hooks[i].priority < PE_PRIORITY_NORMAL);

    /* A won drill is scored once, into the save. */
    fire(PE_HOOK_NEW_GAME, &new_game);
    g_AyaSaveState.current_hp = 100;
    start_drill();
    fight(300);
    assert(!s_enables);
    fire(PE_HOOK_BATTLE_REWARDS, NULL);
    s_battle = 0;
    assert(!s_drill_active && s_enables == 1 && s_ranking.runs_completed == 1 && s_last_rank == 1);

    /* Loading: the host zeroes or fills the section first. Without the record, the default board. */
    {
        const PePrecinctRanking saved = s_ranking;
        memset(&s_ranking, 0, sizeof s_ranking);
        fire(PE_HOOK_SAVE_READ, NULL);
        assert(!strcmp(s_ranking.rows[0].name, "Daniel") && !s_ranking.runs_completed);
        s_ranking = saved;
        fire(PE_HOOK_SAVE_READ, NULL);
        assert(!memcmp(&saved, &s_ranking, sizeof saved) && !s_section->check(&s_ranking));
    }

    /* A fled drill ends there: the next battle, won, is not one. */
    start_drill();
    fight(10);
    s_battle = 0;
    fire(PE_HOOK_FRAME, NULL);
    assert(!s_drill_active);
    fight(10);
    fire(PE_HOOK_BATTLE_REWARDS, NULL);
    s_battle = 0;
    assert(s_ranking.runs_completed == 1);

    /* On a disc with other room data the Days 1-2 hatch, whose exits would reach Day 3, stays shut. */
    g_CdImage = (PeDisc *)&enabled;
    g_pe_restored_precinct.on_frame(PE_PRECINCT_M052_OFFICE, PE_RESTORED_BTN_CROSS, -120, 0, 417);
    assert(!s_asked);
    g_pe_restored_precinct.on_frame(PE_PRECINCT_M108_OFFICE, PE_RESTORED_BTN_CROSS, -120, 0, 417);
    assert(s_asked == 1);

    puts("pe_precinct drill: all checks passed");
    return 0;
}
