/* F1 > HD menu: the Triangle menu's letters and pictures at the internal resolution. The game draws its menu from
 * little pictures in texture memory; pe_hd_menu_sheet.c makes larger ones of them, and here each draw list gets a
 * one-word command before every such picture, telling the renderer where the larger one is. The game's own packets
 * and texture memory stay as they are, so at 1x, or for a picture this doesn't know, the original shows. */
#include <SDL3/SDL.h>
#include <psyz/gpu.h>
#include <psyz/video.h>
#include <stdlib.h>
#include <string.h>

#include "common.h"
#include "pe1/draw_state.h"
#include "pe1/psyq_gpu.h"
#include "pe1/render_packets.h"
#include "pe_hd_menu_sheet.h"
#include "pe_hooks.h"
#include "pe_mod_api.h"
#include "pe_mod_menu.h"
#include "ui/pe_ui.h"

#define MOD_ID "pe_hd_menu"
#define MARKS 1024
#define LIST_END 0xFFFFFFu                    /* the last entry's address */
#define VRAM_WORDS (1024 * 512)

typedef struct Mark {                        /* a draw list entry of one word: the command and the mark's number */
    RenderNativeTag tag;
    u_long word;
    float rect[4];
} Mark;

static int s_style;                          /* PeHdmStyle; the original by default */
static Mark s_marks[2][MARKS];
static unsigned s_opcode;
static PeHdmSheet s_sheet;
static uint64_t s_source;                    /* what the sheet was made from */
static int s_made, s_made_style, s_made_scale;
static int s_look = 1;                       /* texture memory may have changed */
static Uint64 s_last;                        /* when the menu was last drawn */

static int on_mark(const u_long *words, int available, void *user) {
    const unsigned id = (unsigned)words[0] & 0xFFFFFFu;
    const Mark *m = &s_marks[id >> 16 & 1][(id & 0xFFFF) % MARKS];
    (void)available, (void)user;
    Psyz_GpuSelectUiSheet(m->rect[0], m->rect[1], m->rect[2], m->rect[3]);
    return 1;
}

static int have_opcode(void) {
    static const unsigned char k_try[] = {0xF2, 0xF1, 0xF0, 0xEF, 0xEE};
    for (size_t i = 0; !s_opcode && i < sizeof k_try; i++)
        if (Psyz_GpuRegisterCommandHandlerIfVacant(k_try[i], on_mark, NULL) >= 0) s_opcode = k_try[i];
    return s_opcode != 0;
}

static void drop(void) {
    if (s_made) Psyz_GpuLoadUiSheet(NULL, 0, 0);
    pe_hdm_free(&s_sheet);
    s_made = 0;
}

/* The sheet for what is in texture memory now. */
static int ready(void) {
    static PeHdmCell cells[PE_HDM_CELLS];
    const int scale = Psyz_VideoGetInternalResolution() > 4 ? 8 : 4;
    const Uint64 now = SDL_GetTicks();
    if (now - s_last > 250) s_look = 1;      /* just opened, or back from F1, where the font may have changed */
    s_last = now;
    if (s_made && !s_look && s_made_style == s_style && s_made_scale == scale) return Psyz_GpuHasUiSheet();
    uint16_t *vram = malloc(VRAM_WORDS * sizeof *vram);
    uint8_t (*glyphs)[8] = calloc(PE_HDM_PICTURES, sizeof *glyphs);
    if (vram && glyphs) {
        RECT all = {0, 0, 1024, 512};
        DrawSync(0);
        StoreImage(&all, (u_long *)vram);
        DrawSync(0);
        s_look = 0;
        for (int i = 0; i < PE_HDM_PICTURES; i++) memcpy(glyphs[i], Draw_LookupGlyphDescriptor(i), sizeof glyphs[i]);
        pe_hdm_cells(cells, glyphs[0], PE_HDM_PICTURES);
        const uint64_t source = pe_hdm_source(cells, vram);
        if (!s_made || source != s_source || s_made_style != s_style || s_made_scale != scale) {
            drop();
            if (!pe_hdm_build(&s_sheet, cells, vram, scale, (PeHdmStyle)s_style, pe_ui_glyph) &&
                Psyz_GpuLoadUiSheet(s_sheet.rgba, s_sheet.w, s_sheet.h) > 0) {
                s_made = 1, s_source = source, s_made_style = s_style, s_made_scale = scale;
                pe_log("hd-menu", "%dx, %d redrawn, %d ms", scale, s_sheet.redrawn, (int)(SDL_GetTicks() - now));
            }
            pe_hdm_free(&s_sheet);           /* the renderer has it; the cells stay for pe_hdm_find */
        }
    }
    free(glyphs);
    free(vram);
    return s_made && Psyz_GpuHasUiSheet();
}

/* Where the packet's first primitive is on the sheet. `page` follows the list's draw modes. */
static int look_up(const uint32_t *p, uintptr_t count, unsigned *page, float *rect) {
    const unsigned code = p[0] >> 24;
    if (code == 0x64 && count >= 4) {
        const int u = p[2] & 255, v = p[2] >> 8 & 255, w = p[3] & 0xFFFF, h = p[3] >> 16;
        return w > 0 && h > 0 && w <= 256 && h <= 256 &&
               pe_hdm_find(&s_sheet, (int)(*page & 31), (int)(*page >> 7 & 3), p[2] >> 16, u, v, u + w, v + h, w, h, rect);
    }
    if (code == 0x2C && count >= 9) {
        const int x0 = (int16_t)p[1], y0 = (int16_t)(p[1] >> 16), x1 = (int16_t)p[7], y1 = (int16_t)(p[7] >> 16);
        const int u0 = p[2] & 255, v0 = p[2] >> 8 & 255, u1 = p[8] & 255, v1 = p[8] >> 8 & 255;
        *page = p[4] >> 16;                  /* a quad sets the page for the sprites after it */
        /* only an upright picture: its other two corners share these ones' sides */
        if ((p[4] & 0xFFFF) != ((unsigned)v0 << 8 | (unsigned)u1) || (p[6] & 0xFFFF) != ((unsigned)v1 << 8 | (unsigned)u0)) return 0;
        return pe_hdm_find(&s_sheet, (int)(*page & 31), (int)(*page >> 7 & 3), p[2] >> 16, u0, v0, u1, v1, abs(x1 - x0), abs(y1 - y0), rect);
    }
    return 0;
}

static int on_menu_draw(void *ctx, void *user) {
    PeHookMenuDraw *d = ctx;
    const int buffer = d->buffer & 1;
    RenderNativeTag *before = NULL, *tag = d->order;
    unsigned page = 0, marks = 0;
    (void)user;
    if (s_style <= PE_HDM_OFF || s_style > PE_HDM_REDRAWN) {
        drop();
        return 0;
    }
    if (Psyz_VideoGetInternalResolution() < 2 || !have_opcode() || !ready()) return 0;
    for (unsigned steps = 0; tag && steps < 65536; steps++) {
        const uint32_t *p = (const uint32_t *)(tag + 1);
        if (tag->length) {
            float rect[4];
            if (p[0] >> 24 == 0xE1) page = p[0];
            else if (before && marks < MARKS && look_up(p, tag->length, &page, rect)) {
                Mark *m = &s_marks[buffer][marks];
                memcpy(m->rect, rect, sizeof rect);
                m->word = (u_long)s_opcode << 24 | (u_long)buffer << 16 | marks++;
                m->tag.length = 1;
                m->tag.address = before->address;
                before->address = (uintptr_t)&m->tag;
            }
        }
        if (tag->address == LIST_END) break;
        before = tag;
        tag = (RenderNativeTag *)tag->address;
    }
    return 0;
}

static int on_upload(void *ctx, void *user) {
    (void)ctx, (void)user;
    s_look = 1;
    return 0;
}

static int hd_menu_init(void) {
    static const char *const k_styles[] = {"Original", "Smooth", "Redrawn"};
    pe_hook_add(PE_HOOK_MENU_DRAW, on_menu_draw, NULL, PE_PRIORITY_LATE, MOD_ID);
    pe_hook_add(PE_HOOK_TIM_UPLOAD, on_upload, NULL, PE_PRIORITY_LATE, MOD_ID);
    pe_menu_begin("HD menu");
    pe_menu_top_page("HD menu", "The Triangle menu's letters and icons in high resolution.", 55);
    pe_menu_register_choice(0, "Letters and icons",
                            "Smooth rounds the game's own. Redrawn also writes the text anew. Needs internal resolution 2x or more.",
                            &s_style, k_styles, 3);
    pe_menu_begin(0);
    return 0;
}

const PeMod pe_mod_pe_hd_menu = {MOD_ID, "HD menu", "0.1", NULL, hd_menu_init, drop};
