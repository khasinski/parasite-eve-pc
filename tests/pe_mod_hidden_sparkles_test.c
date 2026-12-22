/* Exploration sparkles in the Day 1 storeroom, M016 (issue 355), through the
 * shipped catalog and the field hook. */
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "pe_game.h"
#include "pe_hooks.h"
#include "pe_mod_host.h"
#include "pe_mod_menu.h"
#include "pe1/game_state.h"
#include "pe1/geom_state.h"
#include "pe1/pe_image.h"
#include "pe1/player_entity.h"
#include "pe1/psyq_gpu.h"
#include "pe1/render_camera.h"
#include "pe1/render_matrix_slot.h"
#include "pe1/render_prim.h"
#include "pe1/scene_dispatch.h"
#include "pe1/script_queue.h"
#include "pe1/textbox.h"

Pe1GameState g_GameState;
GeomScrollRecord g_GeomScroll;
FieldActor *g_PlayerEntity;
int g_SceneDispatchCur, g_SceneDispatchToken;
u32 g_ScriptVariableBank[512];
u8 g_GameRegion, g_TextboxDrawnThisFrame;

static PeHookFn s_hook;
static int *s_items, *s_entrances;
static int s_prims;

int pe_game_loaded(void) { return 1; }
int pe_in_battle(void) { return 0; }
int pe_free_field(void) { return 1; }
int pe_room_number(void) { return 16; }
void pe_menu_begin(const char *p) { (void)p; }
int pe_menu_page(const char *n, const char *d, int o) { (void)n; (void)d; (void)o; return 0; }
int pe_menu_register_toggle(const char *p, const char *l, const char *d, int *v, PeMenuPerFrame f) {
    (void)p; (void)d; (void)f;
    if (!strcmp(l, "Hidden Item Sparkles")) s_items = v;
    if (!strcmp(l, "Secret Entrance Shine")) s_entrances = v;
    return 0;
}
int pe_hook_add(int id, PeHookFn fn, void *u, int p, const char *m) {
    (void)u; (void)p; (void)m;
    assert(id == PE_HOOK_FIELD_FOREGROUND);
    s_hook = fn;
    return 0;
}
int Render_SetGteScreenOffset(void) { return 0; }
int Render_ResetGteScreenOffset(void) { return 0; }
void SetRotMatrix(const GteMatrix *m) { (void)m; }
void SetTransMatrix(const GteMatrix *m) { (void)m; }
long RotTransPers(const GteShortVector *v, int *sxy, int *p, int *flag) {
    (void)v;
    *sxy = 112 << 16 | 160, *p = 0, *flag = 0;
    return 100;
}
void AddPrim(void *ot, void *p) { (void)ot; (void)p; ++s_prims; }

void pe_hidden_sparkles_register(const char *mod_id);

/* Glints drawn over a whole pulse with Aya at (x, z) and these room bits. */
static int glints(int x, int z, u32 word24, u32 word25) {
    static RenderNativeTag ordering[4096];
    static FieldActor aya;
    static GteMatrix view;
    PeHookFieldForeground frame = {.ordering = ordering};
    aya.pos_x = x * 65536, aya.pos_z = z * 65536;
    g_PlayerEntity = &aya;
    g_ViewMatrixSlot.value = &view;
    g_ScriptVariableBank[24] = word24, g_ScriptVariableBank[25] = word25;
    s_prims = 0;
    for (int i = 0; i < 90; ++i) s_hook(&frame, NULL);
    return s_prims != 0;
}

int main(void) {
    enum { DOORS_OPEN = 0x2000, P220_TAKEN = 0x4000, WALL_BROKEN = 0x800000 };
    pe_hidden_sparkles_register("test");
    assert(s_hook && s_items && s_entrances);
    g_GameState.current_story_day = 1;

    /* The closet: its first inspection opens the doors and brings the rat, and
     * from then on it holds the P220. */
    *s_items = 1;
    assert(!glints(-192, 594, 0, 0));
    assert(glints(-192, 594, 0, DOORS_OPEN));
    assert(!glints(-192, 594, P220_TAKEN, DOORS_OPEN));
    *s_items = 0;
    assert(!glints(-192, 594, 0, DOORS_OPEN));

    /* The cracked wall: until Aya breaks it, from where its script answers. */
    *s_entrances = 1;
    assert(glints(-700, 887, 0, 0));
    assert(!glints(-700, 887, WALL_BROKEN, 0));
    assert(!glints(-192, 594, 0, 0));
    *s_entrances = 0;
    assert(!glints(-700, 887, 0, 0));
    puts("hidden sparkles: storeroom closet and wall");
    return 0;
}
