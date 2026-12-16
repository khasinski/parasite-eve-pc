/* When PE1's host lets go of a room's textures (mods/host/pe_tex_host_pe1.c): at the old room's end, before the
 * next one loads. What a mod loads while the next room loads stays through that room's first frame and its
 * battles, whatever the room number says meanwhile. The real host and manager over pages that go nowhere. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "common.h"
#include "pe1/display_env.h"
#include "pe1/draw_buffers.h"
#include "pe1/game_state.h"
#include "pe1/psyq_gpu.h"
#include "pe_hooks.h"
#include "pe_mod_host.h"
#include "pe_shared_services.h"
#include "pe_tex_host_pe1.h"

Pe1GameState g_GameState;
DRAWENV g_RenderDrawEnvArray[2];
DISPENV g_RenderDispEnvArray[2];
static PeHookFn s_hook[PE_HOOK_COUNT];
static const PeTexApi *s_api;
static int s_battle, s_room = 30;

int pe_hook_add(int id, PeHookFn fn, void *user, int priority, const char *mod) {
    (void)user; (void)priority; (void)mod;
    assert(id >= 0 && id < PE_HOOK_COUNT && !s_hook[id]);
    s_hook[id] = fn;
    return 0;
}
int pe_service_publish(const char *name, int version, const void *api, const char *mod) {
    (void)version; (void)mod;
    assert(!strcmp(name, PE_TEX_SERVICE));
    s_api = api;
    return 0;
}
int pe_in_battle(void) { return s_battle; }
int pe_game_loaded(void) { return 1; }
int pe_room_number(void) { return s_room; }
int DrawSync(int mode) { (void)mode; return 0; }
int LoadImage(RECT *r, void *p) { (void)r; (void)p; return 0; }
int StoreImage(RECT *r, void *p) { (void)r; (void)p; return 0; }
int Psyz_GpuGetExtraTextureBankCount(void) { return 7; }
int Psyz_GpuLoadExtraTexture(int bank, int x, int y, int w, int h, const unsigned short *p) {
    (void)bank; (void)x; (void)y; (void)w; (void)h; (void)p;
    return 0;
}
int Psyz_GpuClearExtraTextureBank(int bank) { (void)bank; return 0; }

static void fire(int id) { assert(s_hook[id]); s_hook[id](NULL, NULL); }

static PeTexHandle take(uint32_t scope) {
    static const uint16_t px[64 * 16], cl[16];
    PeTexPlacement at = {.struct_size = sizeof at};
    const PeTexHandle h = s_api->alloc(&(PeTexRequest){.struct_size = sizeof(PeTexRequest), .owner = "test", .kind = PE_TEX_KIND_MODEL,
        .scope = scope, .flags = PE_TEX_FLAG_EXTRA_ONLY, .bpp = PE_TEX_4BPP, .tex_w = 64, .tex_h = 16, .pixels = px,
        .clut_count = 1, .cluts = cl, .priority = PE_TEX_PRI_NORMAL}, &at);
    assert(h);
    return h;
}
static int has(PeTexHandle h) { PeTexPlacement at = {.struct_size = sizeof at}; return s_api->get(h, &at) == 0; }

int main(void) {
    pe_tex_host_pe1_install();
    assert(s_api);
    const PeTexHandle worn = take(PE_TEX_SCOPE_SESSION);
    for (int round = 0; round < 3; ++round) {
        const PeTexHandle early = take(PE_TEX_SCOPE_ROOM);      /* while the room loads */
        fire(PE_HOOK_SCENE_START);
        fire(PE_HOOK_FRAME);
        assert(has(early));
        const PeTexHandle late = take(PE_TEX_SCOPE_ROOM);
        s_battle = 1;
        fire(PE_HOOK_BATTLE_UPDATE);
        const PeTexHandle foe = take(PE_TEX_SCOPE_BATTLE);
        fire(PE_HOOK_BATTLE_UPDATE);
        assert(has(foe));
        s_battle = 0;
        fire(PE_HOOK_FRAME);
        assert(!has(foe) && has(early) && has(late));
        const PeTexHandle last = take(PE_TEX_SCOPE_BATTLE);
        s_battle = 1;
        s_room += round ? 1 : 0;                                /* a door is taken (first: into the same room): still drawn */
        fire(PE_HOOK_BATTLE_UPDATE);
        assert(has(early) && has(late));
        fire(PE_HOOK_SCENE_END);
        assert(!has(early) && !has(late) && !has(last) && has(worn));
        s_battle = 0;
    }
    const PeTexHandle room = take(PE_TEX_SCOPE_ROOM);
    fire(PE_HOOK_SAVE_READ);
    assert(!has(room) && !has(worn));
    pe_tex_host_pe1_shutdown();
    puts("pe_tex_host_room_test: all tests passed");
    return 0;
}
