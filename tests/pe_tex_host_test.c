/* PE1's texture manager (mods/host/pe_tex_host_pe1.c) as a mod sees it, through pe_tex_api.h: when the host lets
 * go of a battle's, a room's and a session's textures, and what a mod's hold says then. The real host and manager
 * over banks that go nowhere. */
#include <assert.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include "pe_mod_host.h"
#include "pe_model_hd.h"
#include "pe_tex_api.h"
#include "pe_tex_host_pe1.h"
#include <psyz/gpu.h>

static PeHookFn s_hook[PE_HOOK_COUNT];
static const PeTexApi *s_api;
static int s_battle, s_banks = 7, s_logged;
static char s_log[1024];

int pe_hook_add(int id, PeHookFn fn, void *user, int priority, const char *mod) {
    (void)user; (void)priority; (void)mod;
    assert(id >= 0 && id < PE_HOOK_COUNT && !s_hook[id]);
    s_hook[id] = fn;
    return 0;
}
int pe_service_publish(const char *name, int version, const void *api, const char *mod) {
    (void)mod;
    assert(!strcmp(name, PE_TEX_SERVICE) && version == PE_TEX_SERVICE_VERSION);
    s_api = api;
    return 0;
}
static const void *s_model_pictures;
const void *pe_service_get(const char *name, int version) {
    if (!strcmp(name, PE_MODEL_PICTURES)) return s_model_pictures;
    assert(!strcmp(name, PE_TEX_SERVICE) && version == PE_TEX_SERVICE_VERSION);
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
int Psyz_GpuGetExtraTextureBankCount(void) { return s_banks; }
int Psyz_GpuLoadExtraTexture(int bank, int x, int y, int w, int h, const unsigned short *p) {
    (void)bank; (void)x; (void)y; (void)w; (void)h; (void)p;
    return 0;
}
static int s_cleared;
int Psyz_GpuClearExtraTextureBank(int bank) { (void)bank; ++s_cleared; return 0; }

static int s_hd_room = 3, s_hd_next, s_hd_live[64], s_hd_at[6];
int Psyz_GpuSetExtraTextureHd(int bank, int x, int y, int w, int h, unsigned clut, const void *rgba, int width, int height, int pitch) {
    int live = 0;
    (void)rgba; (void)width; (void)height; (void)pitch;
    for (int i = 0; i < 64; ++i) live += s_hd_live[i];
    if (live >= s_hd_room) return 0;
    memcpy(s_hd_at, (int[]){bank, x, y, w, h, (int)clut}, sizeof s_hd_at);
    s_hd_live[++s_hd_next] = 1;
    return s_hd_next;
}
int Psyz_GpuHasExtraTextureHd(int id) { return s_hd_live[id]; }
void Psyz_GpuReleaseExtraTextureHd(int id) { s_hd_live[id] = 0; }

static void fire(int id) { assert(s_hook[id]); s_hook[id](NULL, NULL); }

static const uint16_t s_px[1024 * 256], s_cl[16];
static PeTexRequest ask(uint32_t scope, int w, int h) {
    return (PeTexRequest){.struct_size = sizeof(PeTexRequest), .owner = "test", .tag = "picture", .scope = scope,
        .bpp = PE_TEX_4BPP, .tex_w = w, .tex_h = h, .pixels = s_px, .clut_count = 1, .cluts = s_cl};
}
static PeTexHold take(uint32_t scope) {
    PeTexHold hold = {0};
    const PeTexRequest r = ask(scope, 64, 16);
    assert(pe_tex_hold(&hold, &r) && pe_tex_held(&hold) && hold.at.handle == hold.handle);
    return hold;
}

static void test_scopes(void) {
    PeTexHold worn = take(PE_TEX_SCOPE_SESSION);
    for (int round = 0; round < 3; ++round) {
        PeTexHold early = take(PE_TEX_SCOPE_ROOM);              /* while the room loads */
        fire(PE_HOOK_FRAME);
        assert(pe_tex_held(&early));
        PeTexHold late = take(PE_TEX_SCOPE_ROOM);
        s_battle = 1;
        fire(PE_HOOK_BATTLE_UPDATE);
        PeTexHold foe = take(PE_TEX_SCOPE_BATTLE);
        fire(PE_HOOK_BATTLE_UPDATE);
        assert(pe_tex_held(&foe));
        s_battle = 0;
        fire(PE_HOOK_FRAME);
        assert(!pe_tex_held(&foe) && pe_tex_held(&early) && pe_tex_held(&late));
        PeTexHold last = take(PE_TEX_SCOPE_BATTLE);
        s_battle = 1;
        fire(PE_HOOK_BATTLE_UPDATE);
        assert(pe_tex_held(&early) && pe_tex_held(&late));
        fire(PE_HOOK_SCENE_END);                                /* a door in the middle of a fight */
        assert(!pe_tex_held(&early) && !pe_tex_held(&late) && !pe_tex_held(&last) && pe_tex_held(&worn));
        s_battle = 0;
    }
    for (int i = 0; i < 2; ++i) {
        PeTexHold room = take(PE_TEX_SCOPE_ROOM), session = take(PE_TEX_SCOPE_SESSION);
        fire(i ? PE_HOOK_NEW_GAME : PE_HOOK_SAVE_READ);
        assert(!pe_tex_held(&room) && !pe_tex_held(&session) && !pe_tex_held(&worn));
    }
}

/* The old room draws once more after a quick load has read the save: the pixels stay until the room ends. */
static void test_last_frame(void) {
    const PeTexRequest whole = ask(PE_TEX_SCOPE_SESSION, 1024, 256);
    fire(PE_HOOK_SCENE_END);
    s_cleared = 0;
    PeTexHold old = take(PE_TEX_SCOPE_SESSION);
    fire(PE_HOOK_SAVE_READ);
    PeTexHold next = take(PE_TEX_SCOPE_SESSION);
    assert(!pe_tex_held(&old) && !s_cleared);
    assert(old.at.clut_base != next.at.clut_base);                         /* not over the old one */
    fire(PE_HOOK_SCENE_END);
    assert(!s_cleared && pe_tex_held(&next));                              /* one bank, still in use */
    pe_tex_drop(&next);
    assert(s_cleared == 1);

    s_banks = 1;                                                           /* no room for both: the old ones give way */
    assert(pe_tex_hold(&old, &whole) && !pe_tex_hold(&next, &whole));
    fire(PE_HOOK_NEW_GAME);
    assert(pe_tex_hold(&next, &whole) && !pe_tex_held(&old));
    pe_tex_drop(&next);
    s_banks = 7;
}

static void test_holds(void) {
    PeTexStats st = {.struct_size = sizeof st};
    PeTexHold hold = {0}, set[3] = {{0}};
    const PeTexRequest small = ask(PE_TEX_SCOPE_SESSION, 64, 16), whole = ask(PE_TEX_SCOPE_SESSION, 1024, 256);
    PeTexRequest bad = small;
    assert(!pe_tex_held(&hold));
    pe_tex_drop(&hold);
    assert(pe_tex_hold(&hold, &small) && pe_tex_hold(&hold, &small));      /* again: the first one is let go */
    s_api->stats(&st);
    assert(st.held == 1);
    bad.pixels = NULL;
    assert(!pe_tex_hold(&hold, &bad) && !pe_tex_held(&hold));
    s_api->stats(&st);
    assert(!st.held);

    s_banks = 1;                                                           /* two rows of pages, less the palettes' corner */
    assert(!pe_tex_hold_all(set, (PeTexRequest[]){small, whole, whole}, 3) && !set[0].handle && !set[1].handle && !set[2].handle);
    s_api->stats(&st);
    assert(!st.held && !strcmp(pe_tex_why_not(), "no room in the extra texture pages"));
    assert(pe_tex_hold_all(set, (PeTexRequest[]){small, small, small}, 3));
    for (int i = 0; i < 3; ++i) assert(pe_tex_held(&set[i])), pe_tex_drop(&set[i]);
}

/* HD pictures: put where the texture is, only inside it, and gone when it is. */
static void test_hd(void) {
    static const uint8_t rgba[16];
    PeTexHold hold = take(PE_TEX_SCOPE_ROOM), other = take(PE_TEX_SCOPE_SESSION);
    PeTexHd hd = {.struct_size = sizeof hd, .x = 128, .y = 4, .w = 128, .h = 12, .rgba = rgba, .width = 2, .height = 2, .pitch = 8};
    assert(pe_tex_hd(&hold, &hd) == 1 && pe_tex_hd_count(&hold) == 1 && !pe_tex_hd_count(&other));
    assert(s_hd_at[0] == (hold.at.tpage >> 9 & 7) && s_hd_at[1] == (hold.at.tpage & 15) * 64 + 32 &&
           s_hd_at[2] == (hold.at.tpage >> 4 & 1) * 256 + 4 && s_hd_at[3] == 32 && s_hd_at[4] == 12 &&
           s_hd_at[5] == hold.at.clut_base);
    for (int i = 0; i < 7; ++i) {
        PeTexHd bad = hd;
        if (i == 0) bad.x = 130;                                           /* not a whole halfword */
        if (i == 1) bad.w = 132;                                           /* past the texture */
        if (i == 2) bad.h = 13;
        if (i == 3) bad.clut_row = 1;
        if (i == 4) bad.rgba = NULL;
        if (i == 5) bad.struct_size = 0;
        if (i == 6) bad.x = -4;
        assert(pe_tex_hd(&hold, &bad) == -1);
    }
    assert(pe_tex_hd(&hold, &hd) == 1 && pe_tex_hd(&other, &hd) == 1 && pe_tex_hd(&other, &hd) == 0);   /* full */
    fire(PE_HOOK_SCENE_END);                                               /* the room's go: room again */
    assert(!pe_tex_hd_count(&hold) && !pe_tex_hd(&(PeTexHold){0}, &hd) && pe_tex_hd(&hold, &hd) == -1);
    assert(pe_tex_hd(&other, &hd) == 1 && pe_tex_hd_count(&other) == 2);
    memset(s_hd_live, 0, sizeof s_hd_live);                                /* the renderer started again */
    assert(!pe_tex_hd_count(&other) && pe_tex_hd(&other, &hd) == 1 && pe_tex_hd_count(&other) == 1);
    PeTexHd any = hd;
    any.clut_row = PE_TEX_HD_ANY_PALETTE;
    assert(pe_tex_hd(&other, &any) == 1 && s_hd_at[5] == PSYZ_EXTRA_HD_ANY_CLUT);
    any.clut_row = -2;
    assert(pe_tex_hd(&other, &any) == -1);
    assert(pe_tex_hd(&other, NULL) == 1 && !pe_tex_hd_count(&other));     /* let go of, the texture kept */
    pe_tex_drop(&other);
}

/* A model's HD columns (pe_model_hd.h): each with its own palette, put once, and again when they must be. */
static unsigned s_version = 1;
static int s_asked, s_given;
static uint8_t s_column[4 * 256 * 512];
static unsigned hd_version(void) { return s_version; }
static int hd_picture(const char *asset, int column, PeImage *out) {
    assert(!strcmp(asset, "re2:enemy/em10"));
    ++s_asked;
    if (column == 1) return 0;                                             /* none for this one */
    ++s_given;
    *out = (PeImage){256, 512, s_column};
    return 1;
}
static void hd_release(PeImage *im) { assert(im->rgba == s_column), --s_given; }
static const PeModelPicturesApi s_pictures = {sizeof s_pictures, hd_version, hd_picture, hd_release};

static void test_model_hd(void) {
    PeTexHold hold = {0};
    PeTexRequest r = ask(PE_TEX_SCOPE_SESSION, 128, 12);                   /* 256 texels, 12 rows, one palette */
    r.bpp = PE_TEX_8BPP;
    assert(pe_tex_hold(&hold, &r));
    PeModelHd hd = {0};
    const int second[] = {3};
    #define SHOW(palettes) pe_model_hd(&hd, &hold, "re2:enemy/em10", 2, 256, 12, palettes, 1)
    SHOW(NULL);
    assert(!s_asked && !hd.kept);                                          /* no mod has any */
    s_model_pictures = &s_pictures;
    SHOW(NULL);
    assert(!s_asked && !hd.kept);                                          /* palette 0 is neither column's own */
    s_version = 2;
    SHOW(second);
    assert(s_asked == 1 && hd.kept == 1 && !s_given && pe_tex_hd_count(&hold) == 1);
    assert(s_hd_at[1] == (hold.at.tpage & 15) * 64 + 64 && s_hd_at[3] == 64 && s_hd_at[4] == 12);
    SHOW(second);
    assert(s_asked == 1);                                                  /* there already */
    memset(s_hd_live, 0, sizeof s_hd_live);
    SHOW(second);
    assert(s_asked == 2 && pe_tex_hd_count(&hold) == 1);                   /* the renderer started again */
    s_hd_room = 0, s_version = 3;
    SHOW(second);
    assert(s_asked == 3 && !hd.kept);                                      /* no room now */
    s_hd_room = 3;
    for (int i = 0; i < 119; i++) SHOW(second);
    assert(s_asked == 3);
    SHOW(second);
    assert(s_asked == 4 && hd.kept == 1);                                  /* asked again in a while */
    s_version = 0;
    SHOW(second);
    assert(s_asked == 4 && !hd.kept && !pe_tex_hd_count(&hold));           /* switched off */
    s_model_pictures = NULL;
    pe_tex_drop(&hold);
    #undef SHOW
}

/* A refusal is logged with its reason, and once however often a mod asks. */
static void test_log(void) {
    PeTexHold big = {0}, hold = {0};
    const PeTexRequest whole = ask(PE_TEX_SCOPE_SESSION, 1024, 256);
    PeTexRequest bad = ask(PE_TEX_SCOPE_SESSION, 64, 16);
    s_banks = 1;
    assert(pe_tex_hold(&big, &whole));
    s_logged = 0;
    for (int i = 0; i < 3; ++i) assert(!pe_tex_hold(&hold, &whole));
    assert(s_logged == 1 && strstr(s_log, "no room for 1024x256+1") && strstr(s_log, "[1: test picture 1024x256+1]"));
    bad.tex_h = 300;
    for (int i = 0; i < 3; ++i) assert(!pe_tex_hold(&hold, &bad));
    assert(s_logged == 2 && strstr(s_log, "256 rows"));
    bad.struct_size = 0;
    assert(!pe_tex_hold(&hold, &bad) && s_logged == 3 && strstr(s_log, "struct_size"));
    pe_tex_drop(&big);
    s_banks = 0;                                                           /* a build without banks: nothing to say each time */
    assert(!pe_tex_hold(&hold, &whole) && s_logged == 3 && !strcmp(pe_tex_why_not(), "this build has no extra texture pages"));
    s_banks = 7;
}

int main(void) {
    const PeTexApi *published;
    PeTexHold hold = {0};
    const PeTexRequest r = ask(PE_TEX_SCOPE_ROOM, 64, 16);
    assert(!pe_tex_hold(&hold, &r) && !strcmp(pe_tex_why_not(), "no texture manager"));
    pe_tex_host_pe1_install();
    published = s_api;
    assert(published && published->struct_size == sizeof *published);
    pe_tex_host_pe1_install();                                             /* again: nothing */
    test_scopes();
    test_last_frame();
    test_holds();
    test_hd();
    test_model_hd();
    test_log();
    hold = take(PE_TEX_SCOPE_SESSION);
    pe_tex_host_pe1_shutdown();
    assert(!pe_tex_held(&hold) && !pe_tex_hold(&hold, &r));                /* a mod that is still about */
    pe_tex_drop(&hold);
    fire(PE_HOOK_FRAME);
    fire(PE_HOOK_SCENE_END);
    puts("pe_tex_host_test: all tests passed");
    return 0;
}
