/* HD HUD & Menu Mod: replaces two texture pages through PsyZ's opt-in
 * full-coverage page-HD path (PSYZ_PAGE_HD_FULL_COVERAGE):
 *   - HD HUD:  HUD_TIM (tpage 0x34, CLUT rows 0x1F8..0x1FF, 8 palettes),
 *              used by the battle HUD and the field-menu HP/PE status panel.
 *   - HD Menu: the menu/system page (tpage 0x07, CLUT rows 34 + 227..253),
 *              used by Aya's menu, title/Continue/memory-card screens, etc.
 * The two toggles are independent and can be active together (PsyZ keeps
 * separate page-HD slots for the 2048 HUD page and the 1024/2048 menu page).
 * The upscaled page images are private local assets under extracted_assets/
 * (git-ignored); no game data lives in the repository. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <SDL3/SDL.h>
#include <psyz/gpu.h>

#include "common.h"
#include "pe_game.h"
#include "pe_hd_pictures.h"
#include "pe_mod_host.h"
#include "pe_mod_menu.h"
#include "pe1/psyq_gpu.h"

#define MOD_ID "pe_hud_menu_hd"
#define PAGE_NAME "HD HUD & Menu Mod"
#define MENU_CLUT_Y0 34u
#define MENU_CLUT_Y1 253u
#define HUD_PAGE_W 2048
#define HUD_PAGE_H 2048
#define HUD_PALETTE_ROWS 8
#define HUD_CLUT_Y0 0x1F8u
#define HUD_CLUT_Y1 (HUD_CLUT_Y0 + HUD_PALETTE_ROWS - 1)
#define HUD_CLUT_X_LOW4 3 /* GetClut(0x130, y) & 15 */

static int s_hud_enabled = 1;  /* F1 toggle: HD HUD */
static int s_menu_enabled = 1; /* F1 toggle: HD Menu */

static int s_hud_page_hd_ready;
static int s_menu_page_hd_ready;
static PeImage s_hud_hd, s_hud_ref;
static PeImage s_menu_hd, s_menu_ref;

static uint8_t *read_file(const char *path, size_t *size) {
    FILE *f = fopen(path, "rb");
    uint8_t *buf;
    long n;
    if (!f) return NULL;
    if (fseek(f, 0, SEEK_END) != 0) { fclose(f); return NULL; }
    n = ftell(f);
    if (n <= 0 || n > 32 * 1024 * 1024) { fclose(f); return NULL; }
    rewind(f);
    buf = (uint8_t *)malloc((size_t)n);
    if (!buf) { fclose(f); return NULL; }
    if (fread(buf, 1, (size_t)n, f) != (size_t)n) { free(buf); fclose(f); return NULL; }
    fclose(f);
    *size = (size_t)n;
    return buf;
}

static int try_load_picture(const char *path, PeImage *out, int menu) {
    size_t n = 0;
    uint8_t *data = read_file(path, &n);
    PeImage img;
    memset(&img, 0, sizeof img);
    if (!data) return -1;
    if (pe_hd_picture_decode(data, n, &img) != 0 || !img.rgba ||
        (menu ? (img.w != img.h || (img.w != 1024 && img.w != 2048))
              : (img.w != HUD_PAGE_W || img.h != HUD_PAGE_H))) {
        free(data);
        if (img.rgba) pe_hd_picture_image_free(&img);
        return -1;
    }
    free(data);
    *out = img;
    return 0;
}

static int try_named(const char *env_var, const char *folder, const char *name,
                     PeImage *out, int menu) {
    char path[4096];
    const char *env = getenv(env_var);
    if (env && *env) {
        snprintf(path, sizeof path, "%s/%s", env, name);
        if (try_load_picture(path, out, menu) == 0) return 0;
    }
    const char *base = SDL_GetBasePath();
    if (base) {
        int n = snprintf(path, sizeof path, "%smods/%s/%s", base, folder, name);
        if (n > 0 && (size_t)n < sizeof path && try_load_picture(path, out, menu) == 0) return 0;
    }
    if (pe_mod_path(path, sizeof path, "mods/") == 0) {
        size_t len = strlen(path);
        int n = snprintf(path + len, sizeof path - len, "%s/%s", folder, name);
        if (n > 0 && (size_t)n < sizeof path - len && try_load_picture(path, out, menu) == 0) return 0;
    }
    return -1;
}

static int load_fallback(const char *rels[], size_t count, const char *name,
                         PeImage *out, int menu) {
    char path[4096];
    const char *base = SDL_GetBasePath();
    for (size_t i = 0; i < count; ++i) {
        snprintf(path, sizeof path, "%s%s", rels[i], name);
        if (try_load_picture(path, out, menu) == 0) return 0;
    }
    if (base) {
        for (size_t i = 0; i < count; ++i) {
            int n = snprintf(path, sizeof path, "%s../%s%s", base, rels[i], name);
            if (n > 0 && (size_t)n < sizeof path && try_load_picture(path, out, menu) == 0) return 0;
        }
    }
    return -1;
}

/* Search the combined folder first, then the old standalone folders/asset dirs. */
static int load_named_page(int menu, const char *name, PeImage *out) {
    static const char *hud_dirs[] = {"pe_hud_menu_hd", "pe_hud_hd"};
    static const char *menu_dirs[] = {"pe_hud_menu_hd", "pe_menu_hd"};
    const char *dirs[2];
    size_t dir_count;
    if (menu) {
        dirs[0] = menu_dirs[0]; dirs[1] = menu_dirs[1]; dir_count = 2;
    } else {
        dirs[0] = hud_dirs[0]; dirs[1] = hud_dirs[1]; dir_count = 2;
    }
    for (size_t i = 0; i < dir_count; ++i)
        if (try_named(menu ? "PE_MENU_HD_PAGE_DIR" : "PE_HUD_HD_PAGE_DIR",
                      dirs[i], name, out, menu) == 0)
            return 0;
    if (menu) {
        static const char *rels[] = {
            "extracted_assets/menu_atlas_from_disc/menu_hd/menu_page/",
            "../extracted_assets/menu_atlas_from_disc/menu_hd/menu_page/",
        };
        return load_fallback(rels, sizeof rels / sizeof rels[0], name, out, menu);
    } else {
        static const char *rels[] = {
            "extracted_assets/hud_from_disc/hud_tim/hud_page/",
            "../extracted_assets/hud_from_disc/hud_tim/hud_page/",
        };
        return load_fallback(rels, sizeof rels / sizeof rels[0], name, out, menu);
    }
}

static int load_pages(void) {
    int ok = 1;
    if (load_named_page(1, "menu_page_hd_clean.png", &s_menu_hd) != 0 ||
        load_named_page(1, "menu_page_ref.png", &s_menu_ref) != 0) {
        pe_mod_log(MOD_ID, "HD Menu page images not found; place menu_page_hd_clean.png and menu_page_ref.png in mods/" MOD_ID "/ beside the game or preferences (or set PE_MENU_HD_PAGE_DIR)");
        pe_hd_picture_image_free(&s_menu_hd);
        pe_hd_picture_image_free(&s_menu_ref);
        ok = 0;
    } else {
        pe_mod_log(MOD_ID, "loaded HD menu page (%dx%d)", s_menu_hd.w, s_menu_hd.h);
    }
    if (load_named_page(0, "hud_page_hd_clean_all8.png", &s_hud_hd) != 0 ||
        load_named_page(0, "hud_page_ref_clean_all8.png", &s_hud_ref) != 0) {
        pe_mod_log(MOD_ID, "HD HUD page images not found; place hud_page_hd_clean_all8.png and hud_page_ref_clean_all8.png in mods/" MOD_ID "/ beside the game or preferences (or set PE_HUD_HD_PAGE_DIR)");
        pe_hd_picture_image_free(&s_hud_hd);
        pe_hd_picture_image_free(&s_hud_ref);
        ok = 0;
    } else {
        pe_mod_log(MOD_ID, "loaded clean redrawn HD HUD pages (all 8 palettes, %dx%d)", s_hud_hd.w, s_hud_hd.h);
    }
    return ok ? 0 : -1;
}

static unsigned short s_hud_windows[128][3];

static int ensure_hud_page(void) {
    u16 page;
    if (s_hud_page_hd_ready) return 1;
    if (!s_hud_hd.rgba || !s_hud_ref.rgba) return 0;
    memset(s_hud_windows, 0, sizeof s_hud_windows);
    for (int r = 0; r < HUD_PALETTE_ROWS; ++r) {
        for (int k = 0; k < 16; ++k) {
            unsigned idx = (unsigned)r * 16u + (unsigned)k;
            s_hud_windows[idx][0] = 0;
            s_hud_windows[idx][1] = (unsigned short)(r * 128);
            s_hud_windows[idx][2] = 1024;
        }
    }
    Psyz_GpuSetSpriteAtlasesEnabled(1);
    page = GetTPage(0, 1, 0x100, 0x1E0);
    if (Psyz_GpuSetPageHdEx(page, HUD_CLUT_Y0, HUD_CLUT_Y1, s_hud_hd.rgba, s_hud_ref.rgba,
                            HUD_PAGE_W, HUD_PAGE_H, HUD_PAGE_W * 4,
                            PSYZ_PAGE_HD_FULL_COVERAGE) != 1) {
        pe_mod_log(MOD_ID, "Psyz_GpuSetPageHdEx failed for HD HUD tpage %04x", page);
        return 0;
    }
    Psyz_GpuSetPageHdWindows(&s_hud_windows[0][0], 128);
    s_hud_page_hd_ready = 1;
    pe_mod_log(MOD_ID, "HD HUD active: tpage %04x, palettes %03x-%03x", page, HUD_CLUT_Y0, HUD_CLUT_Y1);
    return 1;
}

static int ensure_menu_page(void) {
    u16 page;
    if (s_menu_page_hd_ready) return 1;
    if (!s_menu_hd.rgba || !s_menu_ref.rgba) return 0;
    Psyz_GpuSetSpriteAtlasesEnabled(1);
    page = GetTPage(0, 0, 0x1C0, 0); /* VRAM page (448,0), 4bpp: tpage 0x07 */
    if (Psyz_GpuSetPageHdEx(page, MENU_CLUT_Y0, MENU_CLUT_Y1, s_menu_hd.rgba, s_menu_ref.rgba,
                            s_menu_hd.w, s_menu_hd.h, s_menu_hd.w * 4,
                            PSYZ_PAGE_HD_FULL_COVERAGE) != 1) {
        pe_mod_log(MOD_ID, "Psyz_GpuSetPageHdEx failed for HD Menu tpage %04x", page);
        return 0;
    }
    Psyz_GpuSetPageHdWindows(NULL, 0); /* the menu page uses native UVs directly */
    s_menu_page_hd_ready = 1;
    pe_mod_log(MOD_ID, "HD Menu active: tpage %04x, CLUT rows %u-%u", page, MENU_CLUT_Y0, MENU_CLUT_Y1);
    return 1;
}

static void update_hud_page(void) {
    if (s_hud_enabled) {
        (void)ensure_hud_page();
    } else if (s_hud_page_hd_ready) {
        Psyz_GpuClearPageHd(GetTPage(0, 1, 0x100, 0x1E0));
        s_hud_page_hd_ready = 0;
    }
}

static void update_menu_page(int in_battle) {
    if (s_menu_enabled && !in_battle) {
        (void)ensure_menu_page();
    } else if (s_menu_page_hd_ready) {
        Psyz_GpuClearPageHd(GetTPage(0, 0, 0x1C0, 0));
        s_menu_page_hd_ready = 0;
    }
}

static int on_battle_hud(void *ctx, void *user) {
    (void)ctx; (void)user;
    if (s_hud_enabled) (void)ensure_hud_page();
    return 0;
}

static int on_frame(void *ctx, void *user) {
    (void)ctx; (void)user;
    update_hud_page();
    update_menu_page(pe_in_battle());
    return 0;
}

/* The title and initial Continue/Load memory-card screens run in the title
 * overlay loop, not the field frame loop, so they never receive PE_HOOK_FRAME. */
static int on_title_frame(void *ctx, void *user) {
    (void)ctx; (void)user;
    update_hud_page();
    update_menu_page(0);
    return 0;
}

/* The title's memory-card Select Slot/File list screens run in the game's
 * native menu loop (Menu_RunFrameWithArg), which does not call PE_HOOK_FRAME or
 * PE_HOOK_TITLE_FRAME. Refresh the page state from this existing menu draw
 * hook as well so live toggle changes reach those screens. */
static int on_menu_draw(void *ctx, void *user) {
    (void)ctx; (void)user;
    update_hud_page();
    update_menu_page(pe_in_battle());
    return 0;
}

static int hud_menu_hd_init(void) {
    (void)load_pages();
    /* Keep old standalone-toggle settings when they exist. */
    pe_menu_alias_setting(MOD_ID "/hud", "HD HUD/HD HUD");
    pe_menu_alias_setting(MOD_ID "/menu", "HD Menu Atlas/HD Menu Atlas");
    pe_hook_add(PE_HOOK_BATTLE_HUD, on_battle_hud, NULL, PE_PRIORITY_LATE, MOD_ID);
    pe_hook_add(PE_HOOK_FRAME, on_frame, NULL, PE_PRIORITY_NORMAL, MOD_ID);
    pe_hook_add(PE_HOOK_TITLE_FRAME, on_title_frame, NULL, PE_PRIORITY_NORMAL, MOD_ID);
    pe_hook_add(PE_HOOK_MENU_DRAW, on_menu_draw, NULL, PE_PRIORITY_NORMAL, MOD_ID);
    pe_menu_begin(PAGE_NAME);
    pe_menu_register_toggle_key(NULL, MOD_ID "/hud", "HD HUD",
                                "Use the clean redrawn full 4x HD HUD atlas (battle HUD and field-menu HP/PE panel).",
                                &s_hud_enabled, NULL);
    pe_menu_register_toggle_key(NULL, MOD_ID "/menu", "HD Menu",
                                "Use the HD menu/system texture page (all menu glyphs, icons and Aya's portrait).",
                                &s_menu_enabled, NULL);
    pe_menu_begin(0);
    return 0;
}

static void hud_menu_hd_shutdown(void) {
    if (s_hud_page_hd_ready)
        Psyz_GpuClearPageHd(GetTPage(0, 1, 0x100, 0x1E0));
    if (s_menu_page_hd_ready)
        Psyz_GpuClearPageHd(GetTPage(0, 0, 0x1C0, 0));
    s_hud_page_hd_ready = 0;
    s_menu_page_hd_ready = 0;
    pe_hd_picture_image_free(&s_hud_hd);
    pe_hd_picture_image_free(&s_hud_ref);
    pe_hd_picture_image_free(&s_menu_hd);
    pe_hd_picture_image_free(&s_menu_ref);
}

const PeMod pe_mod_pe_hud_menu_hd = {MOD_ID, PAGE_NAME, "1.0", NULL, hud_menu_hd_init, hud_menu_hd_shutdown};
