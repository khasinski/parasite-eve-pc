/* Fonts: F1 > Font picks the letters the dialogue boxes and menus draw.
 * Game-agnostic core (zero pe1/ includes): discovers PNG font sheets in mods/fonts/, persists
 * pe_fonts_selection.txt, exposes F1 > Font, and delegates VRAM/width patching to PeFontsHost. */
#include "../host/pe_file_io.h"
#include <SDL3/SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pe_fonts_adapter.h"
#include "pe_fonts_sheet.h"
#include "pe_mod_host.h"
#include "pe_mod_menu.h"

#define MOD_ID "pe_fonts"
#define MAX_FONTS 32
#define NAME_SIZE 64
#define CHOICE_FILE "pe_fonts_selection.txt"

typedef struct Font {
    char file[NAME_SIZE];
    char label[NAME_SIZE];
    PeFontSheet sheet;
} Font;

static Font *s_fonts[MAX_FONTS];
static unsigned s_font_count;
static const char *s_names[MAX_FONTS + 1];
static int s_choice;

static const Font *active_font(void) {
    return s_choice > 0 && (unsigned)s_choice <= s_font_count ? s_fonts[s_choice - 1] : NULL;
}

static const PeFontSheet *active_sheet(void) {
    const Font *f = active_font();
    return f ? &f->sheet : NULL;
}

static int compare_fonts(const void *a, const void *b) {
    return SDL_strcasecmp((*(Font *const *)a)->label, (*(Font *const *)b)->label);
}

static void load_font(const char *dir, const char *file) {
    char path[4096];
    if (s_font_count >= MAX_FONTS || strlen(file) >= NAME_SIZE) return;
    for (unsigned i = 0; i < s_font_count; ++i)
        if (!SDL_strcasecmp(s_fonts[i]->file, file)) return;
    snprintf(path, sizeof path, "%s%s", dir, file);
    SDL_Surface *loaded = SDL_LoadPNG(path);
    SDL_Surface *image = loaded ? SDL_ConvertSurface(loaded, SDL_PIXELFORMAT_RGBA32) : NULL;
    Font *font = image ? calloc(1, sizeof *font) : NULL;
    if (font && !pe_font_sheet_read(image->pixels, (unsigned)image->w, (unsigned)image->h,
                                    (unsigned)image->pitch, &font->sheet)) {
        snprintf(font->file, sizeof font->file, "%s", file);
        snprintf(font->label, sizeof font->label, "%s", file);
        char *dot = strrchr(font->label, '.');
        if (dot) *dot = 0;
        for (char *p = font->label; *p; ++p)
            if (*p == '_') *p = ' ';
        s_fonts[s_font_count++] = font;
        pe_mod_log(MOD_ID, "font \"%s\" from %s", font->label, path);
    } else {
        free(font);
        pe_mod_log(MOD_ID, "skipped %s: not a font picture (PNG, 252 or 256 wide, at least 48 tall)", path);
    }
    SDL_DestroySurface(image);
    SDL_DestroySurface(loaded);
}

static void load_dir(const char *dir) {
    int count = 0;
    char **files = SDL_GlobDirectory(dir, "*.png", SDL_GLOB_CASEINSENSITIVE, &count);
    for (int i = 0; files && i < count; ++i) load_font(dir, files[i]);
    SDL_free(files);
}

static void choice_save(void) {
    char path[4096];
    FILE *f;
    if (pe_mod_path(path, sizeof path, CHOICE_FILE) || !(f = pe_file_open(path, "w"))) return;
    if (active_font()) fputs(active_font()->file, f);
    fclose(f);
}

static void choice_load(void) {
    char path[4096], file[NAME_SIZE] = "";
    FILE *f;
    s_choice = 0;
    if (pe_mod_path(path, sizeof path, CHOICE_FILE) || !(f = pe_file_open(path, "r"))) return;
    if (fgets(file, sizeof file, f)) {
        file[strcspn(file, "\r\n")] = 0;
        for (unsigned i = 0; i < s_font_count; ++i)
            if (!SDL_strcasecmp(s_fonts[i]->file, file)) s_choice = (int)i + 1;
    }
    fclose(f);
}

static int font_get(void) { return s_choice; }

static int font_set(int choice) {
    if (choice < 0 || (unsigned)choice > s_font_count) return 0;
    s_choice = choice;
    choice_save();
    pe_fonts_host()->apply_live(active_sheet());
    return 1;
}

static int fonts_init(void) {
    char dir[4096];
    pe_fonts_host_register_builtin();
    const char *base = SDL_GetBasePath();
    if (base) {
        snprintf(dir, sizeof dir, "%smods/fonts/", base);
        load_dir(dir);
    }
    if (!pe_mod_path(dir, sizeof dir, "mods/fonts/")) load_dir(dir);
    qsort(s_fonts, s_font_count, sizeof *s_fonts, compare_fonts);
    choice_load();
    s_names[0] = "Original";
    for (unsigned i = 0; i < s_font_count; ++i) s_names[i + 1] = s_fonts[i]->label;

    pe_fonts_host()->init(MOD_ID, active_sheet);

    pe_menu_begin("Font");
    pe_menu_top_page("Font", "Change the letters of the game's text.", 0);
    pe_menu_register_live_choice(0, "Font", "Original is the game's own; the others come from mods/fonts/.",
                                 s_names, s_font_count + 1, font_get, font_set);
    pe_menu_begin(0);
    return 0;
}

static void fonts_shutdown(void) {
    s_choice = 0;
    pe_fonts_host()->shutdown();
    for (unsigned i = 0; i < s_font_count; ++i) free(s_fonts[i]);
    memset(s_fonts, 0, sizeof s_fonts);
    s_font_count = 0;
}

const PeMod pe_mod_pe_fonts = {MOD_ID, "Font", "0.1", NULL, fonts_init, fonts_shutdown};
