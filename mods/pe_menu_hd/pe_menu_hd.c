/* HD Menu Atlas mod: show the 4x HD menu/system texture page (PE.IMG entry 9,
 * tpage 0x07, CLUT rows 34 + 227..253) through PsyZ's opt-in full-coverage
 * page-HD path (PSYZ_PAGE_HD_FULL_COVERAGE). The upscaled page images are
 * private local assets under extracted_assets/ (git-ignored); no game data
 * lives in the repository.
 *
 * The renderer keeps one HD texture page at a time, so while a battle is
 * running (pe_in_battle()) this mod stands down and lets pe_hud_hd own the
 * page for the battle HUD; the menu page resumes on the next field frame. */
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

#define MOD_ID "pe_menu_hd"
#define CLUT_Y0 34
#define CLUT_Y1 253

static int s_enabled = 1;
static int s_page_hd_ready;
static PeImage s_page_hd;
static PeImage s_page_ref;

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

static int try_load_picture(const char *path, PeImage *out) {
    size_t n = 0;
    uint8_t *data = read_file(path, &n);
    PeImage img;
    memset(&img, 0, sizeof img);
    if (!data) return -1;
    if (pe_hd_picture_decode(data, n, &img) != 0 || !img.rgba ||
        img.w != img.h || (img.w != 1024 && img.w != 2048)) {
        free(data);
        if (img.rgba) pe_hd_picture_image_free(&img);
        return -1;
    }
    free(data);
    *out = img;
    return 0;
}

static int load_named_page(const char *name, PeImage *out) {
    const char *env = getenv("PE_MENU_HD_PAGE_DIR");
    char path[4096];
    if (env && *env) {
        snprintf(path, sizeof path, "%s/%s", env, name);
        if (try_load_picture(path, out) == 0) return 0;
    }
    const char *base = SDL_GetBasePath();
    if (base) {
        int n = snprintf(path, sizeof path, "%smods/pe_menu_hd/%s", base, name);
        if (n > 0 && (size_t)n < sizeof path && try_load_picture(path, out) == 0) return 0;
    }
    if (pe_mod_path(path, sizeof path, "mods/pe_menu_hd/") == 0) {
        size_t len = strlen(path);
        int n = snprintf(path + len, sizeof path - len, "%s", name);
        if (n > 0 && (size_t)n < sizeof path - len && try_load_picture(path, out) == 0) return 0;
    }
    const char *rels[] = {
        "extracted_assets/menu_atlas_from_disc/menu_hd/menu_page/",
        "../extracted_assets/menu_atlas_from_disc/menu_hd/menu_page/",
    };
    for (size_t i = 0; i < sizeof rels / sizeof rels[0]; ++i) {
        snprintf(path, sizeof path, "%s%s", rels[i], name);
        if (try_load_picture(path, out) == 0) return 0;
    }
    if (base) {
        int n = snprintf(path, sizeof path,
                         "%s../extracted_assets/menu_atlas_from_disc/menu_hd/menu_page/%s", base, name);
        if (n > 0 && (size_t)n < sizeof path && try_load_picture(path, out) == 0) return 0;
    }
    return -1;
}

static int load_page_images(void) {
    if (load_named_page("menu_page_hd_clean.png", &s_page_hd) != 0 ||
        load_named_page("menu_page_ref.png", &s_page_ref) != 0) {
        pe_mod_log(MOD_ID, "menu page images not found; place menu_page_hd_clean.png and menu_page_ref.png in mods/pe_menu_hd/ beside the game or preferences (or set PE_MENU_HD_PAGE_DIR)");
        pe_hd_picture_image_free(&s_page_hd);
        pe_hd_picture_image_free(&s_page_ref);
        return -1;
    }
    pe_mod_log(MOD_ID, "loaded HD menu page (%dx%d)", s_page_hd.w, s_page_hd.h);
    return 0;
}

static int ensure_page_hd(void) {
    u16 page;
    if (s_page_hd_ready) return 1;
    if (!s_page_hd.rgba || !s_page_ref.rgba) return 0;

    Psyz_GpuSetSpriteAtlasesEnabled(1);
    page = GetTPage(0, 0, 0x1C0, 0); /* VRAM page (448,0), 4bpp: tpage 0x07 */
    if (Psyz_GpuSetPageHdEx(page, CLUT_Y0, CLUT_Y1, s_page_hd.rgba, s_page_ref.rgba,
                            s_page_hd.w, s_page_hd.h, s_page_hd.w * 4,
                            PSYZ_PAGE_HD_FULL_COVERAGE) != 1) {
        pe_mod_log(MOD_ID, "Psyz_GpuSetPageHdEx failed for tpage %04x", page);
        return 0;
    }
    Psyz_GpuSetPageHdWindows(NULL, 0); /* the page uses native UVs directly */
    s_page_hd_ready = 1;
    pe_mod_log(MOD_ID, "HD menu atlas active: tpage %04x, CLUT rows %u-%u", page, CLUT_Y0, CLUT_Y1);
    return 1;
}

static int on_frame(void *ctx, void *user) {
    (void)ctx; (void)user;
    if (!s_enabled) {
        if (s_page_hd_ready) {
            if (!pe_in_battle()) Psyz_GpuSetPageHd(0, 0, 0, NULL, NULL, 0, 0, 0);
            s_page_hd_ready = 0;
        }
        return 0;
    }
    if (pe_in_battle()) {
        /* One HD page at a time: hand the page to pe_hud_hd during battles. */
        s_page_hd_ready = 0;
        return 0;
    }
    (void)ensure_page_hd();
    return 0;
}

/* The title and initial Continue/Load memory-card screens run in the title
 * overlay loop, not the field frame loop, so they never receive PE_HOOK_FRAME. */
static int on_title_frame(void *ctx, void *user) {
    (void)ctx; (void)user;
    if (!s_enabled) {
        if (s_page_hd_ready) {
            Psyz_GpuSetPageHd(0, 0, 0, NULL, NULL, 0, 0, 0);
            s_page_hd_ready = 0;
        }
        return 0;
    }
    (void)ensure_page_hd();
    return 0;
}

static int menu_hd_init(void) {
    (void)load_page_images();
    pe_hook_add(PE_HOOK_FRAME, on_frame, NULL, PE_PRIORITY_NORMAL, MOD_ID);
    pe_hook_add(PE_HOOK_TITLE_FRAME, on_title_frame, NULL, PE_PRIORITY_NORMAL, MOD_ID);
    pe_menu_begin("HD Menu Atlas");
    pe_menu_register_toggle(0, "HD Menu Atlas",
                            "Use the HD menu/system texture page (tpage 07, all menu glyphs, icons and Aya's portrait).",
                            &s_enabled, NULL);
    pe_menu_begin(0);
    return 0;
}

static void menu_hd_shutdown(void) {
    pe_hd_picture_image_free(&s_page_hd);
    pe_hd_picture_image_free(&s_page_ref);
}

const PeMod pe_mod_pe_menu_hd = {MOD_ID, "HD Menu Atlas", "0.1", NULL, menu_hd_init, menu_hd_shutdown};
