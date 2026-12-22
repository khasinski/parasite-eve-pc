/* Parasite Eve 1 adapter for pe_fonts: patches PE1's US dialogue font TIM page in VRAM
 * (0x140,0) and updates g_TextboxGlyphSpacing + resident glyphMetrics. */
#include <string.h>

#include "common.h"
#include "pe1/pe_image.h"
#include "pe1/psyq_gpu.h"
#include "pe1/psyq_tim.h"
#include "pe1/resident_tables.h"
#include "pe1/textbox.h"
#include "pe_hooks.h"
#include "pe_mod_host.h"
#include "pe_vram_api.h"
#include "../../pe_fonts_adapter.h"

#define PAGE_BYTES (128u * 256u)        /* 64 words x 256 rows of 4-bit pixels */

static const PeFontSheet *(*s_active_sheet)(void);
static const RECT kPageRect = {0x140, 0, 64, 256};
static PeFontSheet s_game_sheet;
static int s_page_saved;
static PeVramHold s_page_hold;
static unsigned char s_page_work[PAGE_BYTES];

static TextboxGlyphSpacing s_game_widths[78];
static unsigned char s_game_metrics[PE_FONT_CODES];
static int s_metrics_saved;
static int s_widths_touched;

static void install_metrics(const PeFontSheet *sheet) {
    if (!g_ResidentDataPack.directory.glyphMetrics) return;
    unsigned char *metrics = &g_ResidentDataPack.bytes[g_ResidentDataPack.directory.glyphMetrics];
    if (!s_metrics_saved) {
        memcpy(s_game_metrics, metrics, sizeof s_game_metrics);
        s_metrics_saved = 1;
    }
    for (unsigned i = 0; i < PE_FONT_CODES; ++i)
        metrics[i] = sheet && sheet->metric[i] ? sheet->metric[i] : s_game_metrics[i];
}

static void install_widths(const PeFontSheet *sheet) {
    if (!sheet && !s_widths_touched) return;
    s_widths_touched = sheet != NULL;
    memcpy(g_TextboxGlyphSpacing, s_game_widths, sizeof s_game_widths);
    if (sheet)
        for (unsigned i = 0; i < PE_FONT_CODES; ++i)
            if (sheet->advance[i]) {
                g_TextboxGlyphSpacing[i].left = 0;
                g_TextboxGlyphSpacing[i].right = sheet->advance[i];
            }
    install_metrics(sheet);
}

static unsigned char *font_pixels(TimFile *tim) {
    if ((tim->flags & 7) != 0 || !(tim->flags & 8)) return NULL;
    TimBlock *clut = &tim->first_block;
    TimBlock *image = (TimBlock *)&clut->bytes[clut->header.length];
    const RECT *c = &clut->header.rect, *r = &image->header.rect;
    if (c->x != 0x140 || c->y != 0xFC || r->x != 0x140 || r->y != 0 || r->w != 64 || r->h != 256) return NULL;
    return (unsigned char *)image->header.pixels;
}

static int on_tim_upload(void *ctx, void *user) {
    const PeFontSheet *sheet = s_active_sheet ? s_active_sheet() : NULL;
    (void)user;
    if (PE_JAPAN) return 0;
    unsigned char *pixels = font_pixels(ctx);
    if (!pixels) return 0;
    if (!s_page_saved) {
        pe_font_sheet_take(pixels, 128, &s_game_sheet);
        s_page_saved = 1;
    }
    if (sheet) {
        pe_vram_hold(&s_page_hold, "fonts", "font page", kPageRect.x, kPageRect.y, kPageRect.w, kPageRect.h,
                     PE_TEX_SCOPE_SESSION, PE_VRAM_PATCH);   /* the game's own upload carries the sheet */
        pe_font_sheet_write(sheet, pixels, 128);
    }
    install_widths(sheet);
    return 0;
}

static int on_scene_start(void *ctx, void *user) {
    const PeFontSheet *sheet = s_active_sheet ? s_active_sheet() : NULL;
    (void)ctx;
    (void)user;
    if (PE_JAPAN) return 0;
    install_widths(sheet);
    return 0;
}

static void pe1_fonts_init(const char *mod_id, const PeFontSheet *(*active_sheet_fn)(void)) {
    s_active_sheet = active_sheet_fn;
    memcpy(s_game_widths, g_TextboxGlyphSpacing, sizeof s_game_widths);
    pe_hook_add(PE_HOOK_TIM_UPLOAD, on_tim_upload, NULL, PE_PRIORITY_EARLY, mod_id);
    pe_hook_add(PE_HOOK_SCENE_START, on_scene_start, NULL, PE_PRIORITY_EARLY, mod_id);
}

static void pe1_fonts_apply_live(const PeFontSheet *sheet) {
    if (PE_JAPAN) return;
    if (s_page_saved) {
        DrawSync(0);
        StoreImage((RECT *)&kPageRect, s_page_work);
        DrawSync(0);
        pe_font_sheet_write(sheet ? sheet : &s_game_sheet, s_page_work, 128);
        /* T0-12: the sheet edits the game's font page in place (pe_vram_api.h) */
        pe_vram_hold(&s_page_hold, "fonts", "font page", kPageRect.x, kPageRect.y, kPageRect.w, kPageRect.h,
                     PE_TEX_SCOPE_SESSION, PE_VRAM_PATCH);
        LoadImage((RECT *)&kPageRect, s_page_work);
    }
    install_widths(sheet);
}

static void pe1_fonts_shutdown(void) {
    install_widths(NULL);
    s_page_saved = 0;
    pe_vram_unhold(&s_page_hold);
    s_metrics_saved = 0;
    s_active_sheet = NULL;
}

static const PeFontsHost k_pe1_fonts = {
    "pe1",
    pe1_fonts_init,
    pe1_fonts_apply_live,
    pe1_fonts_shutdown,
};

void pe_fonts_host_register_builtin(void) {
    pe_fonts_host_register(&k_pe1_fonts);
}
