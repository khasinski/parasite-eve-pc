/* PE1's "game_vram" service (mods/host/pe_vram_host_pe1.c) as a mod sees it, through pe_vram_api.h: the
 * game's images (both hooks), a battle's map in the log once it ends, a clash told once, claims let go
 * as battles, rooms and sessions end. Fake hooks; the real host and ledger. */
#include <assert.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include "pe_mod_host.h"
#include "pe_vram_api.h"
#include "pe_vram_host_pe1.h"
#include "pe1/psyq_tim.h"

static PeHookFn s_hook[PE_HOOK_COUNT];
static const PeVramApi *s_api;
static int s_battle, s_entering, s_logged;
static char s_log[1024];

int pe_hook_add(int id, PeHookFn fn, void *user, int priority, const char *mod) {
    (void)user; (void)priority; (void)mod;
    assert(id >= 0 && id < PE_HOOK_COUNT && !s_hook[id]);
    s_hook[id] = fn;
    return 0;
}
int pe_service_publish(const char *name, int version, const void *api, const char *mod) {
    (void)mod;
    assert(!strcmp(name, PE_VRAM_SERVICE) && version == PE_VRAM_SERVICE_VERSION);
    s_api = api;
    return 0;
}
const void *pe_service_get(const char *name, int version) {
    assert(!strcmp(name, PE_VRAM_SERVICE) && version == PE_VRAM_SERVICE_VERSION);
    return s_api;
}
void pe_mod_log(const char *mod, const char *format, ...) {
    va_list args;
    (void)mod;
    va_start(args, format);
    vsnprintf(s_log, sizeof s_log, format, args);
    va_end(args);
    ++s_logged;
}
int pe_in_battle(void) { return s_battle; }
void pe_cost_note(int kind, uint32_t n) { (void)kind; (void)n; }
int pe_battle_entering(void) { return s_entering; }

/* A TIM with a palette: its palette block (a 16 x 1 row), then its image block (header only). */
typedef struct { int magic, flags; int clut_len; RECT clut; uint16_t colours[16]; int image_len; RECT image; } FakeTim;
typedef struct { int magic, flags; int image_len; RECT image; } FakeTimNoPalette;
#include <stddef.h>
_Static_assert(offsetof(FakeTim, image_len) == offsetof(TimFile, first_block) + 4 + 8 + 32, "blocks follow on");

static void fire(int id, void *ctx) { assert(s_hook[id]); s_hook[id](ctx, NULL); }
static void upload(int x, int y, int w, int h) {
    RECT r = {(short)x, (short)y, (short)w, (short)h};
    fire(PE_HOOK_VRAM_UPLOAD, &r);
}

static void test_battle_map(void) {
    FakeTim tim = {0x10, 8, 4 + 8 + 32, {0, 480, 16, 1}, {0}, 12, {512, 0, 64, 256}};
    s_logged = 0;
    upload(320, 256, 64, 64);                       /* the room's own, before the battle */
    s_battle = 1;
    fire(PE_HOOK_TIM_UPLOAD, &tim);                 /* the battle loads before its first frame */
    upload(896, 256, 64, 256);
    fire(PE_HOOK_BATTLE_UPDATE, NULL);
    /* a mod claims the room picture's place: none of the battle's images is there */
    uint32_t pic = pe_vram_claim("re_play", "room picture", 320, 256, 320, 240, PE_TEX_SCOPE_BATTLE);
    assert(pic && s_logged == 0);
    fire(PE_HOOK_BATTLE_UPDATE, NULL);
    /* the game loads onto it mid-battle: told once */
    upload(400, 300, 32, 32);
    upload(400, 300, 32, 32);
    assert(s_logged == 1 && strstr(s_log, "400,300 32x32 was loaded over re_play room picture"));
    s_battle = 0;
    fire(PE_HOOK_FRAME, NULL);                      /* the battle ends: its map, its claims gone */
    assert(s_logged == 2 && strstr(s_log, "battle texture map: 4 image(s)") && strstr(s_log, "512,0 64x256") &&
           strstr(s_log, "0,480 16x1") && strstr(s_log, "896,256 64x256") && strstr(s_log, "400,300 32x32") &&
           !strstr(s_log, "320,256 64x64"));
    upload(400, 300, 32, 32);
    assert(s_logged == 2);
    pe_vram_release(&pic);
    assert(!pic);
}

/* PE loads a battle's images while the battle is entered, before it is marked running (the log of a
 * real fight: the battle's two images came in with only the entry flag up): they are in its map. */
static void test_entry_loads(void) {
    s_logged = 0;
    upload(320, 256, 64, 64);                       /* the room's own */
    s_entering = 1;
    upload(896, 256, 64, 256);
    upload(832, 448, 64, 64);
    s_battle = 1;
    fire(PE_HOOK_BATTLE_UPDATE, NULL);
    s_entering = 0;
    fire(PE_HOOK_BATTLE_UPDATE, NULL);
    s_battle = 0;
    fire(PE_HOOK_FRAME, NULL);
    assert(s_logged == 1 && strstr(s_log, "battle texture map: 2 image(s)") && strstr(s_log, "896,256 64x256") &&
           strstr(s_log, "832,448 64x64") && !strstr(s_log, "320,256"));
}

static void test_covers(void) {
    s_logged = 0;
    s_battle = 1;
    FakeTimNoPalette bare = {0x10, 2, 12, {320, 256, 128, 128}};
    fire(PE_HOOK_TIM_UPLOAD, &bare);                /* the battle's own image where the picture goes */
    uint32_t pic = pe_vram_claim("re_play", "room picture", 320, 256, 320, 240, PE_TEX_SCOPE_BATTLE);
    assert(pic && s_logged == 1 && strstr(s_log, "320,256 128x128 is under re_play room picture"));
    fire(PE_HOOK_SCENE_END, NULL);                  /* a door mid-fight: the map, the claim gone */
    assert(s_logged == 2 && strstr(s_log, "battle texture map: 1 image(s)"));
    s_battle = 0;
    upload(320, 256, 8, 8);
    assert(s_logged == 2);
}

static void test_scopes(void) {
    s_logged = 0;
    uint32_t room = pe_vram_claim("m", "room", 0, 0, 8, 8, PE_TEX_SCOPE_ROOM);
    uint32_t keep = pe_vram_claim("m", "session", 16, 0, 8, 8, PE_TEX_SCOPE_SESSION);
    assert(room && keep);
    fire(PE_HOOK_SCENE_END, NULL);
    upload(0, 0, 32, 8);
    assert(s_logged == 1 && strstr(s_log, "m session"));
    fire(PE_HOOK_NEW_GAME, NULL);
    upload(0, 0, 32, 4);
    assert(s_logged == 1);
    assert(!pe_vram_claim("m", "bad", 0, 0, 0, 8, PE_TEX_SCOPE_ROOM));
    assert(!pe_vram_claim("m", "bad", 900, 0, 200, 8, PE_TEX_SCOPE_ROOM));
}

/* T0-12: the hold helpers a writer calls before each upload: one claim for repeated writes to one
 * part, a new one when the part moves or its scope ended, a patch that the game may load over. */
static void test_holds(void) {
    PeVramHold h = {0}, f = {0};
    s_logged = 0;
    pe_vram_hold(&h, "re_play", "room picture", 320, 256, 320, 240, PE_TEX_SCOPE_ROOM, PE_VRAM_HOLD);
    const uint32_t first = h.handle;
    assert(first && s_api->live(first));
    pe_vram_hold(&h, "re_play", "room picture", 320, 256, 320, 240, PE_TEX_SCOPE_ROOM, PE_VRAM_HOLD);
    assert(h.handle == first);                      /* the same part: the same claim */
    fire(PE_HOOK_SCENE_END, NULL);                  /* its scope ends without telling the mod */
    assert(!s_api->live(first));
    pe_vram_hold(&h, "re_play", "room picture", 320, 256, 320, 240, PE_TEX_SCOPE_ROOM, PE_VRAM_HOLD);
    assert(h.handle && h.handle != first && s_api->live(h.handle));
    upload(330, 260, 4, 4);
    assert(s_logged == 1 && strstr(s_log, "was loaded over re_play room picture"));
    pe_vram_unhold(&h);
    assert(!h.handle);
    upload(340, 260, 4, 4);
    assert(s_logged == 1);
    /* a patch: the game loading its font page is expected */
    pe_vram_hold(&f, "fonts", "font page", 0x140, 0, 64, 256, PE_TEX_SCOPE_SESSION, PE_VRAM_PATCH);
    upload(0x140, 0, 64, 256);
    assert(f.handle && s_logged == 1);
    /* another mod on it: told, both named */
    PeVramHold g = {0};
    pe_vram_hold(&g, "lang", "glyphs", 0x140, 0, 63, 12, PE_TEX_SCOPE_SESSION, PE_VRAM_PATCH);
    assert(s_logged == 2 && strstr(s_log, "lang's glyphs at 320,0 63x12 meets fonts's part 320,0 64x256"));
    pe_vram_unhold(&g);
    pe_vram_unhold(&f);
}

int main(void) {
    pe_vram_host_pe1_install();
    pe_vram_host_pe1_install();                     /* twice: once */
    assert(s_api && s_api->struct_size >= sizeof *s_api);
    test_battle_map();
    test_entry_loads();
    test_covers();
    test_scopes();
    test_holds();
    pe_vram_host_pe1_shutdown();
    puts("vram host passed");
    return 0;
}
