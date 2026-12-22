/* A costume whose model finds no memory as her actor is set up again (Scene_InitEntityPlayer step
 * 0x27: a battle's or a scene's own model going on or coming off). That step is asked again every
 * frame until it can, so the skin loader must hand it a model that fits: the game's own. */
#include <assert.h>
#include <stdio.h>
#include "../mods/pe_wardrobe/adapters/pe1/pe1_skin_loader.c"

Pe1GameState g_GameState;
FieldActor *g_PlayerEntity, *g_FieldActorListHead;
u16 g_PeImageSectorTable[81];
RenderLightingState g_RenderLightingBlock;

static PeHookFn s_rows;
static const void *s_fits;                   /* the one model there is memory for; NULL: any */
static int s_asked;

int pe_hook_add(int hook, PeHookFn fn, void *user, int priority, const char *mod) {
    (void)user, (void)priority, (void)mod;
    if (hook == PE_HOOK_PLAYER_ROWS) s_rows = fn;
    return 0;
}
int Entity_FitModelAllocation(FieldActor *actor, const RenderObjectHeader *model) {
    assert(actor == g_PlayerEntity);
    s_asked++;
    return !s_fits || model == s_fits;
}
int pe_save_loaded(void) { return 1; }
int pe_game_loaded(void) { return 1; }
int pe_free_field(void) { return 0; }
int pe_in_battle(void) { return 1; }
void pe_log(const char *tag, const char *fmt, ...) { (void)tag, (void)fmt; }
int pe_menu_register_toggle(const char *s, const char *l, const char *d, int *f, PeMenuPerFrame p) { (void)s, (void)l, (void)d, (void)f, (void)p; return 0; }
int pe_mod_path(char *out, size_t size, const char *file) { (void)out, (void)size, (void)file; return -1; }
int pe_pack_has(const char *ref, const char *name) { (void)ref, (void)name; return 0; }
int pe_pack_read(const char *r, const char *n, unsigned char **d, unsigned *s, unsigned m) { (void)r, (void)n, (void)d, (void)s, (void)m; return 0; }
const void *pe_service_get(const char *name, int version) { (void)name, (void)version; return NULL; }
const PeCostume *pe_wardrobe_worn(void) { return NULL; }
void Entity_SetActionMode(BattleEntity *e, int mode) { (void)e, (void)mode; assert(0); }
int Draw_LoadTimAsset(TimUploadRecord *tim, void *base) { (void)tim, (void)base; assert(0); return 0; }
int Render_SetupEntityPrims(RenderObjectEntity *o, RenderObjectHeader *h, u8 *p, s16 x, s16 y, s16 m, s16 row, s16 count, s8 **t, int s) {
    (void)o, (void)h, (void)p, (void)x, (void)y, (void)m, (void)row, (void)count, (void)t, (void)s;
    assert(0);
    return 0;
}
int Render_InitRoomPrimState(void *o) { (void)o; assert(0); return 0; }
void Render_DrawWithAnim(RenderObjectEntity *o, void *row, s16 frame, union RenderLightingMatrix *light) { (void)o, (void)row, (void)frame, (void)light; assert(0); }

/* A bundle: its directory at 8, one model record at 64, its model at 96, no rows. */
enum { BUNDLE = 512, MODEL = 96 };
static void bundle(u8 *b) {
    SceneAssetDirectory dir = {0};
    const u32 at = 8, model = MODEL;
    dir.bankRootEntries = 1u << 22 | 64;
    memcpy(b + 4, &at, 4), memcpy(b + 8, &dir, sizeof dir), memcpy(b + 64 + 4, &model, 4);
}

int main(void) {
    static _Alignas(16) u8 skin[BUNDLE], day[BUNDLE], game[BUNDLE], game_day[BUNDLE];
    static FieldActor player;
    PeSkin *k = &s_skin[0];
    bundle(skin), bundle(day), bundle(game), bundle(game_day);
    pe1_skin_register("test");
    assert(s_rows);
    g_PlayerEntity = &player;
    g_SceneAreaType = 10;
    g_GameState.voice_bank_base_1400 = game;
    g_GameState.entity_texture_blob = (void *)game_day;
    s_skins = 1;
    snprintf(k->folder, sizeof k->folder, "big");
    k->loaded = k->ok = 1, k->gun_part = -1;
    k->model = (PeBlob){skin, BUNDLE};
    for (int d = 1; d <= 8; d++) k->day[d] = (PeBlob){day, BUNDLE};

    /* memory for it: worn */
    s_tex = k, s_tex_known = 1;
    g_GameState.scene_init_phase = PE_PLAYER_STEP;
    s_rows(NULL, NULL);
    assert(g_GameState.bank_slots[0] == (void *)(skin + MODEL) && s_pointed == k);

    /* a room load, before there is an actor to fit: her actor will be made for the model */
    s_asked = 0, s_fits = game + MODEL;
    g_GameState.scene_init_phase = 0x20;
    s_rows(NULL, NULL);
    assert(!s_asked && s_pointed == k);

    /* none for it: the game's own, and the step can go on */
    g_GameState.scene_init_phase = PE_PLAYER_STEP;
    s_rows(NULL, NULL);
    assert(s_asked && g_GameState.bank_slots[0] == (void *)(game + MODEL) && !s_pointed && !s_tex);
    s_rows(NULL, NULL);                      /* asked again: still the game's */
    assert(g_GameState.bank_slots[0] == (void *)(game + MODEL));
    puts("a costume without memory: ok");
    return 0;
}
