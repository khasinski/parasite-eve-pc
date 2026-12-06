/* Self-contained native PE1 dialogue textbox helper for pe_precinct. */
#include "pe_precinct_text.h"

#include <stdint.h>
#include <string.h>

#include "pe_gametext.h"
#include "pe1/game_state.h"
#include "pe1/pad_state.h"
#include "pe1/textbox.h"

enum {
    BOX_PAGE_ID = 0x7E02,
    BOX_STATE_SHOWN = 2,
    BOX_MAX_W = 264,
    BOX_MAX_LINES = 5,
    BOX_BUF_CAP = 320,
    BTN_CROSS = 0x0040u,
    BTN_CIRCLE = 0x0020u,
    BTN_TRIANGLE = 0x0010u
};

static uint8_t s_buf[BOX_BUF_CAP];
static TextboxEntry *s_box;
static int s_locked;
static int s_cooldown;

static int glyph_adv(uint8_t g) {
    if (g < g_TextboxGlyphCount && g_TextboxGlyphWidths) {
        int w = (int)g_TextboxGlyphWidths[g].right - (int)g_TextboxGlyphWidths[g].left;
        return w > 0 ? w : 6;
    }
    return 8;
}

static void lock_field(int on) {
    if (on && !s_locked) {
        g_GameStateFlags |= 2u;
        s_locked = 1;
    } else if (!on && s_locked) {
        g_GameStateFlags &= ~2u;
        s_locked = 0;
    }
}

int pe_precinct_text_open(void) {
    if (s_box && s_box->state && s_box->page_id == BOX_PAGE_ID) return 1;
    if (s_box) {
        s_box = NULL;
        lock_field(0);
    }
    return 0;
}

void pe_precinct_text_close(void) {
    if (s_box && s_box->page_id == BOX_PAGE_ID) s_box->state = 0;
    s_box = NULL;
    lock_field(0);
}

int pe_precinct_text_show(const char *text) {
    TextboxEntry *e = NULL;
    int i, lines = 1, line_w = 0, max_w = 0, out = 0;
    const uint8_t sp = pe_glyph(' ');
    const int sp_w = glyph_adv(sp);
    const char *p = text;

    if (!text || !*text) return 0;
    for (i = 0; i < 4; ++i) {
        if (g_TextboxEntries[i].state == 0) {
            e = &g_TextboxEntries[i];
            break;
        }
    }
    if (!e) return 0;

    /* Word-wrap into PE1 glyph bytes; explicit '\n' starts a new line. */
    while (*p && out + 4 < BOX_BUF_CAP) {
        if (*p == '\n') {
            if (lines >= BOX_MAX_LINES) break;
            s_buf[out++] = G_NEWLINE;
            if (line_w > max_w) max_w = line_w;
            line_w = 0;
            ++lines;
            ++p;
            continue;
        }
        if (*p == ' ') {
            ++p;
            continue;
        }
        /* Measure next word */
        const char *ws = p;
        int w_len = 0, w_px = 0;
        while (*p && *p != ' ' && *p != '\n') {
            w_px += glyph_adv(pe_glyph(*p));
            ++w_len;
            ++p;
        }
        if (line_w > 0 && line_w + sp_w + w_px > BOX_MAX_W) {
            if (lines >= BOX_MAX_LINES) break;
            s_buf[out++] = G_NEWLINE;
            if (line_w > max_w) max_w = line_w;
            line_w = 0;
            ++lines;
        }
        if (line_w > 0 && out + 1 < BOX_BUF_CAP) {
            s_buf[out++] = sp;
            line_w += sp_w;
        }
        for (i = 0; i < w_len && out + 2 < BOX_BUF_CAP; ++i) {
            s_buf[out++] = pe_glyph(ws[i]);
        }
        line_w += w_px;
    }
    if (line_w > max_w) max_w = line_w;
    s_buf[out++] = G_END;

    {
        const int w = (max_w + 16) > 304 ? 304 : ((max_w + 16) < 120 ? 120 : (max_w + 16));
        e->page_id = BOX_PAGE_ID;
        e->style = 1;
        e->background = 0;
        e->width = (u16)w;
        e->x = (u16)((320 - w) / 2);
        e->y = (u16)(188 - lines * 12);
        e->height = (u16)(lines * 12 + 12);
        e->control.flags &= ~(0x000F0000u | 0x00100000u | 0x00200000u | 0x01C00000u | 0x02000000u);
        e->control.parts.delay = 0;
        e->control.parts.elapsed = 0;
        e->message = s_buf;
        e->state = BOX_STATE_SHOWN;
        s_box = e;
        s_cooldown = 8;
        lock_field(1);
    }
    return 1;
}

int pe_precinct_text_tick(unsigned pad_pressed) {
    if (!pe_precinct_text_open()) return 0;
    if (s_cooldown > 0) {
        --s_cooldown;
        return 1;
    }
    if (pad_pressed & (BTN_CROSS | BTN_CIRCLE | BTN_TRIANGLE)) {
        pe_precinct_text_close();
    }
    return 1;
}
