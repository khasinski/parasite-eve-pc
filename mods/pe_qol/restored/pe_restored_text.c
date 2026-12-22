/* Shared native PE1 dialogue textbox helper for all pe_qol/restored/ modules. */
#include "pe_restored.h"

#include <stdint.h>
#include <stdio.h>

#include "pe_gametext.h"
#include "pe1/pad_state.h"
#include "pe1/textbox.h"
#include "pe1/textbox_open.h"

enum {
    BOX_PAGE_ID = 0x7E02,
    BOX_STATE_SHOWN = 2,
    BOX_MAX_W = 264,
    BOX_MAX_LINES = 4,
    BOX_BUF_CAP = 320
};

static uint8_t s_buf[BOX_BUF_CAP];
static TextboxEntry *s_box;
static int s_cooldown;
static int s_reopen_cooldown;
static int s_is_confirm;
static PeRestoredConfirmFn s_confirm_fn;
static void *s_confirm_user;
static const char *s_next_page;
static char s_source_text[512];

static int glyph_adv(uint8_t g) {
    if (g < g_TextboxGlyphCount && g_TextboxGlyphWidths) {
        int w = (int)g_TextboxGlyphWidths[g].right - (int)g_TextboxGlyphWidths[g].left;
        return w > 0 ? w : 6;
    }
    return 8;
}

int pe_restored_text_open(void) {
    if (s_box && s_box->state == BOX_STATE_SHOWN && s_box->page_id == BOX_PAGE_ID) return 1;
    s_box = NULL;
    return 0;
}

void pe_restored_text_close(void) {
    if (s_box && s_box->page_id == BOX_PAGE_ID) {
        s_box->state = 0;
        s_box->control.flags &= ~0x02000000u;
    }
    s_box = NULL;
    s_is_confirm = 0;
    s_confirm_fn = NULL;
    s_confirm_user = NULL;
    s_next_page = NULL;
    s_reopen_cooldown = 6;
}

static int show_text_page(const char *text, TextboxEntry *reuse) {
    TextboxEntry *e = reuse;
    int i, lines = 1, line_w = 0, max_w = 0, out = 0;
    const uint8_t sp = pe_glyph(' ');
    const int sp_w = glyph_adv(sp);
    const char *p = text;

    if (!text || !*text) return 0;
    while (*p == ' ' || *p == '\n') ++p;
    if (!*p) return 0;

    if (!e) {
        for (i = 0; i < 4; ++i) {
            if (g_TextboxEntries[i].state == 0) {
                e = &g_TextboxEntries[i];
                break;
            }
        }
    }
    if (!e) return 0;

    s_next_page = NULL;
    while (*p && out + 4 < BOX_BUF_CAP) {
        if (*p == '\n') {
            if (lines >= BOX_MAX_LINES) {
                s_next_page = p + 1;
                break;
            }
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
        const char *ws = p;
        int w_len = 0, w_px = 0;
        while (*p && *p != ' ' && *p != '\n') {
            w_px += glyph_adv(pe_glyph(*p));
            ++w_len;
            ++p;
        }
        if (line_w > 0 && line_w + sp_w + w_px > BOX_MAX_W) {
            if (lines >= BOX_MAX_LINES) {
                s_next_page = ws;
                break;
            }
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
    if (s_next_page) {
        while (*s_next_page == ' ' || *s_next_page == '\n') ++s_next_page;
        if (!*s_next_page) s_next_page = NULL;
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
        /* Consume the opening button press so Menu_DrawTextboxEntries() does not
         * immediately auto-close the box on this same frame. */
        g_FieldPadPressed = 0;
        g_FieldPadBits = 0;
        s_box = e;
        s_cooldown = 4;
        s_is_confirm = 0;
        s_confirm_fn = NULL;
        s_confirm_user = NULL;
    }
    return 1;
}

int pe_restored_text_show(const char *text) {
    if (!text || !*text) return 0;
    snprintf(s_source_text, sizeof s_source_text, "%s", text);
    return show_text_page(s_source_text, NULL);
}

int pe_restored_confirm(const char *prompt, const char *yes_label, const char *no_label,
                        PeRestoredConfirmFn on_done, void *user) {
    TextboxEntry *e = NULL;
    PeText t;
    int i;
    if (!prompt || !*prompt) return 0;
    for (i = 0; i < 4; ++i) {
        if (g_TextboxEntries[i].state == 0) {
            e = &g_TextboxEntries[i];
            break;
        }
    }
    if (!e) return 0;

    pe_t_init(&t);
    pe_t_str(&t, prompt);
    pe_t_byte(&t, G_NEWLINE);
    pe_t_choice(&t, 2);
    pe_t_option(&t, 1); pe_t_str(&t, (yes_label && *yes_label) ? yes_label : "Yes");
    pe_t_option(&t, 0); pe_t_str(&t, (no_label && *no_label) ? no_label : "No");
    pe_t_byte(&t, G_END);
    for (i = 0; i < t.n && i < BOX_BUF_CAP; ++i) s_buf[i] = t.b[i];

    e->page_id = BOX_PAGE_ID;
    e->style = 0;
    e->background = 1;
    e->x = 0x14;
    e->y = 0xAE;
    e->width = 280;
    e->height = 54;
    e->control.flags &= ~(0x000F0000u | 0x00100000u | 0x00200000u | 0x01C00000u);
    e->control.flags |= 0x02000000u; /* managed by pe_restored_text_tick(); never auto-close on X */
    e->control.parts.delay = 0;
    e->control.parts.elapsed = 0;
    e->message = s_buf;
    e->state = BOX_STATE_SHOWN;
    g_DialogueChoiceCursor = 0;
    g_MenuEquipSlotIndex = -1;
    /* Consume the opening button press so Menu_DrawTextboxEntries() does not
     * act on the Cross press that opened this prompt. */
    g_FieldPadPressed = 0;
    g_FieldPadBits = 0;

    s_box = e;
    s_cooldown = 4;
    s_is_confirm = 1;
    s_confirm_fn = on_done;
    s_confirm_user = user;
    return 1;
}

int pe_restored_text_tick(uint32_t pad_pressed) {
    if (!pe_restored_text_open()) {
        if (s_reopen_cooldown > 0) {
            --s_reopen_cooldown;
            return 1;
        }
        return 0;
    }
    /* Suppress field movement/interact while reading the box without touching battle flags. */
    g_FieldPadBits = 0;
    g_FieldPadPressed = 0;
    if (s_cooldown > 0) {
        --s_cooldown;
        return 1;
    }
    if (s_is_confirm) {
        if (pad_pressed & (PE_RESTORED_BTN_UP | PE_RESTORED_BTN_DOWN)) {
            g_DialogueChoiceCursor = g_DialogueChoiceCursor ? 0 : 1;
        } else if (pad_pressed & PE_RESTORED_BTN_CROSS) {
            PeRestoredConfirmFn fn = s_confirm_fn;
            void *user = s_confirm_user;
            int yes = (g_DialogueChoiceCursor == 0);
            pe_restored_text_close();
            if (fn) fn(yes, user);
        } else if (pad_pressed & (PE_RESTORED_BTN_CIRCLE | PE_RESTORED_BTN_TRIANGLE)) {
            PeRestoredConfirmFn fn = s_confirm_fn;
            void *user = s_confirm_user;
            pe_restored_text_close();
            if (fn) fn(0, user);
        }
        return 1;
    }
    if (pad_pressed & PE_RESTORED_BTN_CROSS) {
        if (s_next_page) {
            show_text_page(s_next_page, s_box);
        } else {
            pe_restored_text_close();
        }
    } else if (pad_pressed & (PE_RESTORED_BTN_CIRCLE | PE_RESTORED_BTN_TRIANGLE)) {
        pe_restored_text_close();
    }
    return 1;
}
