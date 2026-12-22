/* RE-Play's menus drawn into a picture (pe_re_ui_draw.h). */
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "pe_re_ui_draw.h"
#include "../../pe_re_item_rules.h"

static PeColor cat_color(uint8_t cat) {
    switch (cat) {
    case PE_RE_CAT_KEY:        return (PeColor){0.92f, 0.76f, 0.28f, 1.0f};
    case PE_RE_CAT_WEAPON:     return (PeColor){0.86f, 0.30f, 0.32f, 1.0f};
    case PE_RE_CAT_AMMO:       return (PeColor){0.90f, 0.56f, 0.24f, 1.0f};
    case PE_RE_CAT_RECOVERY:   return (PeColor){0.28f, 0.78f, 0.48f, 1.0f};
    case PE_RE_CAT_UPGRADE:    return (PeColor){0.32f, 0.74f, 0.92f, 1.0f};
    case PE_RE_CAT_SAVE_TOKEN: return (PeColor){0.72f, 0.48f, 0.90f, 1.0f};
    case PE_RE_CAT_FILE:       return (PeColor){0.42f, 0.72f, 0.95f, 1.0f};
    default:                   return (PeColor){0.55f, 0.62f, 0.72f, 1.0f};
    }
}

static const char *cat_tag(uint8_t cat) {
    switch (cat) {
    case PE_RE_CAT_KEY:        return "KEY";
    case PE_RE_CAT_WEAPON:     return "WEP";
    case PE_RE_CAT_AMMO:       return "AMO";
    case PE_RE_CAT_RECOVERY:   return "MED";
    case PE_RE_CAT_UPGRADE:    return "UPG";
    case PE_RE_CAT_SAVE_TOKEN: return "SAV";
    case PE_RE_CAT_FILE:       return "FIL";
    default:                   return "ITM";
    }
}

void pe_re_ui_panel_frame(PeSurface *s, int w, int h, float rad, PeColor bg, PeColor border) {
    pe_ui_fill_round_rect(s, 0.0f, 0.0f, (float)w, (float)h, rad, border);
    pe_ui_fill_round_rect(s, 2.0f, 2.0f, (float)(w - 4), (float)(h - 4), rad > 2.0f ? rad - 2.0f : 0.0f, bg);
}

/* How many icon cells wide a list's icon column is: 2 when an item in it is drawn two slots wide, 0 when
 * its icons aren't imported (the category tag stands in). `pane` -1: every row. */
static int icon_cells(const PeReUiFrame *f, const PeReUiDraw *d, int pane) {
    int cells = 0;
    for (int i = 0; i < f->row_count && cells < 2; i++) {
        const PeReUiRow *r = &f->rows[i];
        if ((pane >= 0 && r->pane != pane) || !pe_re_pics_get(d->icons, d->store, f->icons, r->icon[0], NULL, NULL)) continue;
        cells = r->icon[1] >= 0 ? 2 : 1;
    }
    return cells;
}

/* The row's icon in its column at x, 40 x 30 a cell; 0 when the item has none. */
static int draw_icon(PeSurface *s, const PeReUiFrame *f, const PeReUiRow *r, const PeReUiDraw *d, float x, float y,
                     float cell_w, float cell_h, int cells) {
    unsigned iw = 0, ih = 0;
    const uint8_t *left = pe_re_pics_get(d->icons, d->store, f->icons, r->icon[0], &iw, &ih);
    if (!left) return 0;
    const int wide = r->icon[1] >= 0;
    if (cells == 2 && !wide) x += cell_w * 0.5f;
    pe_ui_draw_image(s, x, y, cell_w, cell_h, left, (int)iw, (int)ih);
    const uint8_t *right = wide ? pe_re_pics_get(d->icons, d->store, f->icons, r->icon[1], &iw, &ih) : NULL;
    if (right) pe_ui_draw_image(s, x + cell_w, y, cell_w, cell_h, right, (int)iw, (int)ih);
    return 1;
}

static void draw_row(PeSurface *s, const PeReUiFrame *f, const PeReUiRow *r, const PeReUiDraw *d, int cells,
                     float x, float y, float w, float h, float em, int selected, int pane_active, int show_cat) {
    if (selected) {
        PeColor hi = pane_active ? (PeColor){0.24f, 0.38f, 0.58f, 0.92f} : (PeColor){0.18f, 0.22f, 0.30f, 0.72f};
        pe_ui_fill_round_rect(s, x, y, w, h, 4.0f, hi);
        if (pane_active)
            pe_ui_fill_rect(s, (int)x, (int)(y + 3.0f), 3, (int)(h - 6.0f), pe_ui_accent);
    }
    float tx = x + 10.0f;
    const float base = y + h * 0.5f + em * 0.36f;
    const float cell_h = floorf(h - 2.0f), cell_w = floorf(cell_h * 4.0f / 3.0f);
    if (show_cat && cells && draw_icon(s, f, r, d, floorf(tx), floorf(y + 1.0f), cell_w, cell_h, cells)) {
        tx += cell_w * (float)cells + 8.0f;
    } else if (show_cat && r->item != 0) {
        const float bw = em * 2.45f;
        const float bh = em * 1.30f;
        const float by = y + (h - bh) * 0.5f;
        PeColor cc = cat_color(r->category);
        pe_ui_fill_round_rect(s, tx, by, bw, bh, 3.0f, pe_ui_alpha(cc, 0.22f));
        pe_ui_draw_text(s, tx + bw * 0.5f, by + bh * 0.76f, em * 0.68f, cat_tag(r->category), cc, PE_ALIGN_CENTRE);
        tx += (cells ? fmaxf(bw, cell_w * (float)cells) : bw) + 8.0f;
    }
    PeColor tc = !r->enabled ? pe_ui_muted : (selected ? (PeColor){1.0f, 1.0f, 1.0f, 1.0f} : pe_ui_text);
    pe_ui_draw_text(s, tx, base, em, r->label, tc, PE_ALIGN_LEFT);

    if (r->badge == 1) {
        pe_ui_draw_text(s, x + w - 10.0f, base, em * 0.78f, "[EQUIP]", (PeColor){0.95f, 0.80f, 0.35f, 1.0f}, PE_ALIGN_RIGHT);
    } else if (r->badge == 2) {
        pe_ui_draw_text(s, x + w - 10.0f, base, em * 0.78f, "[MIX]", (PeColor){0.35f, 0.85f, 0.60f, 1.0f}, PE_ALIGN_RIGHT);
    }
}

static void render_item_box(PeSurface *s, const PeReUiFrame *f, int pw, int ph, float sc, const PeReUiDraw *d) {
    const PeColor bg = {0.06f, 0.08f, 0.11f, 0.95f};
    const PeColor bdr = {0.26f, 0.34f, 0.46f, 0.95f};
    const PeColor sub_bg = {0.09f, 0.11f, 0.16f, 0.92f};
    pe_re_ui_panel_frame(s, pw, ph, 10.0f * sc, bg, bdr);

    const float pad = 16.0f * sc;
    const float hdr_h = 38.0f * sc;
    const float ftr_h = 46.0f * sc;
    const float em_title = 17.0f * sc;
    const float em_body = 13.5f * sc;
    const float em_small = 11.5f * sc;

    /* Header */
    pe_ui_draw_text(s, pad, pad + em_title * 0.9f, em_title, f->title[0] ? f->title : "ITEM BOX", pe_ui_text, PE_ALIGN_LEFT);
    char cap_buf[64];
    snprintf(cap_buf, sizeof cap_buf, "Pocket %d/%d   |   Box %d/%d",
             f->slots_used, f->slots_max, f->box_used, f->box_max);
    pe_ui_draw_text(s, (float)pw - pad, pad + em_title * 0.85f, em_small, cap_buf, pe_ui_muted, PE_ALIGN_RIGHT);
    pe_ui_fill_rect(s, (int)pad, (int)(pad + hdr_h - 4.0f * sc), (int)(pw - 2.0f * pad), 1, pe_ui_alpha(bdr, 0.6f));

    /* Two columns: Left = Carried (pane 0), Right = Item Box (pane 1) */
    const float gap = 14.0f * sc;
    const float col_w = ((float)pw - 2.0f * pad - gap) * 0.5f;
    const float col_y = pad + hdr_h + 6.0f * sc;
    const float col_h = (float)ph - col_y - ftr_h - pad;

    for (int pane = 0; pane < 2; pane++) {
        const float cx = pad + (float)pane * (col_w + gap);
        const int active = (f->active_pane == pane);
        PeColor pbdr = active ? pe_ui_accent : pe_ui_alpha(bdr, 0.5f);
        pe_ui_fill_round_rect(s, cx, col_y, col_w, col_h, 6.0f * sc, pbdr);
        pe_ui_fill_round_rect(s, cx + 1.5f, col_y + 1.5f, col_w - 3.0f, col_h - 3.0f, 5.0f * sc, sub_bg);

        char hdr[48];
        if (pane == 0) snprintf(hdr, sizeof hdr, "CARRIED (%d/%d)", f->slots_used, f->slots_max);
        else snprintf(hdr, sizeof hdr, "ITEM BOX (%d/%d)", f->box_used, f->box_max);
        pe_ui_draw_text(s, cx + 10.0f * sc, col_y + 20.0f * sc, em_small, hdr,
                        active ? pe_ui_accent : pe_ui_muted, PE_ALIGN_LEFT);

        /* Collect rows belonging to this pane. */
        int rows[PE_RE_MENU_ROWS_MAX];
        int count = 0, cur_local = -1;
        for (int i = 0; i < f->row_count; i++) {
            if (f->rows[i].pane == (uint8_t)pane) {
                if (i == f->cursor) cur_local = count;
                rows[count++] = i;
            }
        }
        const float list_y = col_y + 28.0f * sc;
        const float list_h = col_h - 34.0f * sc;
        const int cells = icon_cells(f, d, pane);
        const float row_h = (cells ? 34.0f : 26.0f) * sc;
        int visible = (int)(list_h / row_h);
        if (visible < 1) visible = 1;

        if (count == 0) {
            pe_ui_draw_text(s, cx + col_w * 0.5f, list_y + list_h * 0.45f, em_small,
                            pane == 0 ? "(Pocket empty)" : "(Item Box empty)", pe_ui_muted, PE_ALIGN_CENTRE);
            continue;
        }
        int scroll = 0;
        if (cur_local >= 0 && count > visible) {
            scroll = cur_local - visible / 2;
            if (scroll < 0) scroll = 0;
            if (scroll > count - visible) scroll = count - visible;
        }
        for (int v = 0; v < visible && scroll + v < count; v++) {
            const int idx = rows[scroll + v];
            draw_row(s, f, &f->rows[idx], d, cells, cx + 6.0f * sc, list_y + (float)v * row_h,
                     col_w - 16.0f * sc, row_h - 2.0f * sc, em_body,
                     idx == f->cursor, active, 1);
        }
        /* Scrollbar thumb when list overflows */
        if (count > visible) {
            const float sb_x = cx + col_w - 7.0f * sc;
            const float sb_h = list_h;
            const float thumb_h = fmaxf(16.0f * sc, sb_h * ((float)visible / (float)count));
            const float thumb_y = list_y + (sb_h - thumb_h) * ((float)scroll / (float)(count - visible));
            pe_ui_fill_rect(s, (int)sb_x, (int)list_y, (int)(3.0f * sc + 1.0f), (int)sb_h, pe_ui_alpha(bdr, 0.25f));
            pe_ui_fill_round_rect(s, sb_x, thumb_y, 3.5f * sc, thumb_h, 2.0f, active ? pe_ui_accent : pe_ui_muted);
        }
    }

    /* Footer: description + control hint */
    const float fy = (float)ph - ftr_h - pad * 0.5f;
    if (f->description[0])
        pe_ui_draw_text(s, pad, fy + 16.0f * sc, em_small, f->description, pe_ui_text, PE_ALIGN_LEFT);
    pe_ui_draw_text(s, pad, fy + 36.0f * sc, em_small * 0.92f,
                    f->hint[0] ? f->hint : "[L/R] Switch Pane   [Up/Down] Move   [X] Store/Take   [O] Close",
                    pe_ui_muted, PE_ALIGN_LEFT);
}

/* The map as large as fits, in the middle, on black as the game has it, and under it where another floor is. */
typedef struct { float x, y, w, h; } Box;

/* The keys' names beside their doors, each where it covers no other name and no mark if there is such a place. */
static void draw_map_keys(PeSurface *s, const PeReUiFrame *f, const PeReMapArt *art, float ox, float oy, float fit, Box in, float sc) {
    const float em = 9.5f * sc, h = 13.0f * sc, side = 8.0f * fit, gap = 2.0f * sc;
    Box used[2 * PE_IMP_EXE_MAP_LOCKS];
    int n = 0;
    for (int i = 0; i < f->map.count && n < PE_IMP_EXE_MAP_LOCKS; i++)
        if (f->map.piece[i].v == 0xF8)                   /* the marks' line of the sheet */
            used[n++] = (Box){ox + (float)(f->map.piece[i].x - art->x0) * fit, oy + (float)(f->map.piece[i].y - art->y0) * fit, side * 0.75f, side * 0.75f};
    for (int k = 0; k < f->map_keys; k++) {
        const float mx = ox + (float)(f->map_key[k].x - art->x0) * fit, my = oy + (float)(f->map_key[k].y - art->y0) * fit;
        const float w = pe_ui_text_width(f->map_key[k].name, em) + 6.0f * sc, mid = my + (side * 0.75f - h) * 0.5f;
        const Box at[6] = {{mx + side + gap, mid, w, h}, {mx - w - gap, mid, w, h},
                           {mx + (side - w) * 0.5f, my + side + gap, w, h}, {mx + (side - w) * 0.5f, my - h - gap, w, h},
                           {mx + side + gap, my + side + gap, w, h}, {mx - w - gap, my + side + gap, w, h}};
        int best = -1;
        for (int c = 0; c < 6; c++) {
            const Box b = at[c];
            if (b.x < in.x || b.y < in.y || b.x + b.w > in.x + in.w || b.y + b.h > in.y + in.h) continue;
            int hit = 0;
            for (int u = 0; u < n; u++)
                hit |= b.x < used[u].x + used[u].w && used[u].x < b.x + b.w && b.y < used[u].y + used[u].h && used[u].y < b.y + b.h;
            if (best < 0 || !hit) best = c;
            if (!hit) break;
        }
        if (best < 0) continue;
        const Box b = at[best];
        used[n++] = b;
        pe_ui_fill_round_rect(s, b.x, b.y, b.w, b.h, 2.0f * sc, (PeColor){0.0f, 0.0f, 0.0f, 0.8f});
        pe_ui_draw_text(s, b.x + 3.0f * sc, b.y + h * 0.75f, em, f->map_key[k].name, pe_ui_text, PE_ALIGN_LEFT);
    }
}

static void draw_map(PeSurface *s, const PeReUiFrame *f, const PeReMapArt *art, const uint8_t *map, int mw, int mh, float x, float y,
                     float w, float h, float sc) {
    pe_ui_fill_round_rect(s, x, y, w, h, 5.0f * sc, (PeColor){0.0f, 0.0f, 0.0f, 1.0f});
    const float em = 11.5f * sc, whole = h;
    if (f->map.up || f->map.down) h -= 18.0f * sc;       /* a line under the map for the floors */
    const float fit = fminf((w - 16.0f * sc) / (float)mw, (h - 12.0f * sc) / (float)mh);
    const float dw = floorf((float)mw * fit), dh = floorf((float)mh * fit);
    const float ox = floorf(x + (w - dw) * 0.5f), oy = floorf(y + (h - dh) * 0.5f);
    pe_ui_draw_image(s, ox, oy, dw, dh, map, mw, mh);
    draw_map_keys(s, f, art, ox, oy, fit, (Box){x, y, w, h}, sc);
    const float line = y + whole - 7.0f * sc;
    if (f->map.up) pe_ui_draw_text(s, x + 10.0f * sc, line, em, "Up: the floor above", pe_ui_accent, PE_ALIGN_LEFT);
    if (f->map.down) pe_ui_draw_text(s, x + w - 10.0f * sc, line, em, "Down: the floor below", pe_ui_accent, PE_ALIGN_RIGHT);
}

/* The next line of `*text` at most `room` wide, into out: up to a \n or the last space that fits, or as much of a
 * longer word as does. `*text` moves past it. Its width. */
static float wrap_line(const char **text, char *out, size_t size, float em, float room) {
    const char *t = *text;
    size_t fits = 0, next = 0;
    for (size_t n = 0; t[n] && t[n] != '\n';) {
        const size_t word = n + strcspn(t + n, " \n");
        if (word >= size) break;
        memcpy(out, t, word);
        out[word] = 0;
        if (pe_ui_text_width(out, em) > room) break;
        fits = word, next = n = word + strspn(t + word, " ");
    }
    if (!fits && t[0] && t[0] != '\n' && t[0] != ' ') {      /* a word wider than the line: whole letters of it, at least one */
        for (size_t n = 0; t[n] && t[n] != ' ' && t[n] != '\n';) {
            size_t letter = n + 1;
            while (((unsigned char)t[letter] & 0xC0) == 0x80) letter++;
            if (letter >= size) break;
            memcpy(out, t, letter);
            out[letter] = 0;
            if (fits && pe_ui_text_width(out, em) > room) break;
            fits = n = letter;
        }
        next = fits;
    }
    if (!next && t[0] && t[0] != '\n') next = 1;             /* always on */
    out[fits] = 0;
    *text = t + next + (t[next] == '\n');
    return pe_ui_text_width(out, em);
}

/* A page written by a story pack, w x h: as large as a page of the game's own, or smaller until all of it fits. */
static void draw_words(PeSurface *s, const char *words, float x, float y, float w, float h, float unit) {
    enum { LARGEST = 22, SMALLEST = 8 };                    /* halves of a unit */
    char line[PE_RE_DOC_WORDS];
    float em = 0;
    for (int size = LARGEST; size >= SMALLEST; size--) {
        em = 0.5f * (float)size * unit;
        int lines = 0;
        for (const char *t = words; *t; lines++) wrap_line(&t, line, sizeof line, em, w);
        if ((float)lines * em * 1.35f <= h) break;
    }
    float down = y + em;
    for (const char *t = words; *t && down < y + h; down += em * 1.35f) {
        wrap_line(&t, line, sizeof line, em, w);
        pe_ui_draw_text(s, x + unit, down + unit, em, line, (PeColor){0.0f, 0.0f, 0.0f, 0.9f}, PE_ALIGN_LEFT);
        pe_ui_draw_text(s, x, down, em, line, pe_ui_text, PE_ALIGN_LEFT);
    }
}

/* An open file as RE2 lays it out (ST_SUB04.C St_disp_file, 320 x 240): the page's text at (25, 30), 256 wide, over the
 * cover at (100, 60), which is the part of its picture below the text's height. The text's own shadow keeps it
 * readable. 0 when its pictures aren't there. */
static int draw_document(PeSurface *s, const PeReUiFrame *f, const PeReUiDraw *d, float x, float y, float w, float h, float sc) {
    enum { LEFT = 25, TOP = 30, COVER_X = 100, COVER_Y = 60, WIDE = 256, TALL = 176 };
    unsigned tw = 0, th = 0, cw = 0, ch = 0;
    if (!d->docs) return 0;
    /* a written page still measures the first page's picture: the cover starts below that height */
    const int first = f->doc.written ? f->doc.cover + 1 : f->doc.text;
    pe_re_pics_keep(d->docs, f->doc.cover, first);
    const uint8_t *text = pe_re_pics_get(d->docs, d->store, f->doc.asset, first, &tw, &th);
    if (!text && !f->doc.written) return 0;
    const uint8_t *cover = pe_re_pics_get(d->docs, d->store, f->doc.asset, f->doc.cover, &cw, &ch);
    pe_ui_fill_round_rect(s, x, y, w, h, 5.0f * sc, (PeColor){0.0f, 0.0f, 0.0f, 1.0f});
    const float fit = fminf((w - 16.0f * sc) / WIDE, (h - 12.0f * sc) / TALL);
    const float ox = floorf(x + (w - WIDE * fit) * 0.5f), oy = floorf(y + (h - TALL * fit) * 0.5f);
    if (cover && text && ch > th)
        pe_ui_draw_image(s, ox + (COVER_X - LEFT) * fit, oy + (COVER_Y - TOP) * fit, (float)cw * fit, (float)(ch - th) * fit,
                         cover + 4 * (size_t)cw * th, (int)cw, (int)(ch - th));
    if (f->doc.written) {
        pe_ui_fill_rect(s, (int)ox, (int)oy, (int)(WIDE * fit), (int)(TALL * fit), (PeColor){0.0f, 0.0f, 0.0f, 0.35f});
        draw_words(s, f->doc.words, ox + 6.0f * fit, oy + 4.0f * fit, (WIDE - 12) * fit, (TALL - 8) * fit, fit);
    } else pe_ui_draw_image(s, ox, oy, (float)tw * fit, (float)th * fit, text, (int)tw, (int)th);
    return 1;
}

static void render_single_pane(PeSurface *s, const PeReUiFrame *f, int pw, int ph, float sc, const PeReUiDraw *d) {
    const PeColor bg = {0.06f, 0.08f, 0.11f, 0.95f};
    const PeColor bdr = {0.26f, 0.34f, 0.46f, 0.95f};
    pe_re_ui_panel_frame(s, pw, ph, 10.0f * sc, bg, bdr);

    const float pad = 16.0f * sc;
    const float hdr_h = 38.0f * sc;
    const float ftr_h = 46.0f * sc;
    const float em_title = 17.0f * sc;
    const float em_body = 14.0f * sc;
    const float em_small = 11.5f * sc;

    pe_ui_draw_text(s, pad, pad + em_title * 0.9f, em_title, f->title[0] ? f->title : "RE-PLAY", pe_ui_text, PE_ALIGN_LEFT);

    /* Right header info: pocket slots + life on Status screen */
    char meta[96] = "";
    if (f->screen == PE_RE_SCREEN_STATUS) {
        if (d->life_max > 0)
            snprintf(meta, sizeof meta, "HP %u/%u   |   Pocket %d/%d",
                     d->life, d->life_max,
                     f->slots_used, f->slots_max);
        else
            snprintf(meta, sizeof meta, "Pocket %d/%d", f->slots_used, f->slots_max);
    } else if (f->screen == PE_RE_SCREEN_KEY_PICKER) {
        snprintf(meta, sizeof meta, "Pocket %d/%d", f->slots_used, f->slots_max);
    }
    if (meta[0])
        pe_ui_draw_text(s, (float)pw - pad, pad + em_title * 0.85f, em_small, meta, pe_ui_muted, PE_ALIGN_RIGHT);

    pe_ui_fill_rect(s, (int)pad, (int)(pad + hdr_h - 4.0f * sc), (int)(pw - 2.0f * pad), 1, pe_ui_alpha(bdr, 0.6f));

    float list_y = pad + hdr_h + 6.0f * sc;
    /* Phase F: Tab bar on Status screen (Inventory | Map | Files | System). */
    if (f->screen == PE_RE_SCREEN_STATUS) {
        static const char *const k_tabs[4] = {"Inventory", "Map", "Files", "System"};
        const float tab_h = 24.0f * sc;
        const float tab_w = ((float)pw - 2.0f * pad - 12.0f * sc) * 0.25f;
        for (int t = 0; t < 4; t++) {
            const float tx = pad + (float)t * (tab_w + 4.0f * sc);
            const int active = ((f->active_tab & 3) == t);
            pe_ui_fill_round_rect(s, tx, list_y, tab_w, tab_h, 4.0f * sc,
                                  active ? pe_ui_alpha(pe_ui_accent, 0.30f) : (PeColor){0.10f, 0.13f, 0.18f, 0.80f});
            pe_ui_draw_text(s, tx + tab_w * 0.5f, list_y + tab_h * 0.70f, em_small, k_tabs[t],
                            active ? pe_ui_accent : pe_ui_muted, PE_ALIGN_CENTRE);
        }
        list_y += tab_h + 8.0f * sc;
    }
    const float list_h = (float)ph - list_y - ftr_h - pad;
    const int show_cat = (f->screen == PE_RE_SCREEN_STATUS || f->screen == PE_RE_SCREEN_COMBINE ||
                          f->screen == PE_RE_SCREEN_KEY_PICKER || f->screen == PE_RE_SCREEN_BATTLE_RECOVERY);
    const int cells = show_cat ? icon_cells(f, d, -1) : 0;
    const float row_h = (cells ? 36.0f : 28.0f) * sc;
    int visible = (int)(list_h / row_h);
    if (visible < 1) visible = 1;

    int scroll = 0;
    if (f->row_count > visible) {
        scroll = f->cursor - visible / 2;
        if (scroll < 0) scroll = 0;
        if (scroll > f->row_count - visible) scroll = f->row_count - visible;
    }
    int mw = 0, mh = 0;
    const uint8_t *map = f->map.on && d->map ? pe_re_map_art(d->map, d->store, &f->map, &mw, &mh) : NULL;
    if (map) draw_map(s, f, d->map, map, mw, mh, pad, list_y, (float)pw - 2.0f * pad, list_h, sc);
    const int doc = f->doc.on && draw_document(s, f, d, pad, list_y, (float)pw - 2.0f * pad, list_h, sc);
    for (int v = 0; !map && !doc && v < visible && scroll + v < f->row_count; v++) {
        const int idx = scroll + v;
        draw_row(s, f, &f->rows[idx], d, cells, pad, list_y + (float)v * row_h,
                 (float)pw - 2.0f * pad - (f->row_count > visible ? 10.0f * sc : 0.0f),
                 row_h - 3.0f * sc, em_body, idx == f->cursor, 1, show_cat);
    }

    if (!map && f->row_count > visible) {
        const float sb_x = (float)pw - pad - 5.0f * sc;
        const float thumb_h = fmaxf(16.0f * sc, list_h * ((float)visible / (float)f->row_count));
        const float thumb_y = list_y + (list_h - thumb_h) * ((float)scroll / (float)(f->row_count - visible));
        pe_ui_fill_rect(s, (int)sb_x, (int)list_y, (int)(3.0f * sc + 1.0f), (int)list_h, pe_ui_alpha(bdr, 0.25f));
        pe_ui_fill_round_rect(s, sb_x, thumb_y, 3.5f * sc, thumb_h, 2.0f, pe_ui_accent);
    }

    const float fy = (float)ph - ftr_h - pad * 0.5f;
    pe_ui_fill_rect(s, (int)pad, (int)(fy - 4.0f * sc), (int)(pw - 2.0f * pad), 1, pe_ui_alpha(bdr, 0.4f));
    if (f->description[0])
        pe_ui_draw_text(s, pad, fy + 16.0f * sc, em_small, f->description, pe_ui_text, PE_ALIGN_LEFT);
    pe_ui_draw_text(s, pad, fy + 36.0f * sc, em_small * 0.92f,
                    f->hint[0] ? f->hint : "[Up/Down] Move   [X] Confirm   [O] Back",
                    pe_ui_muted, PE_ALIGN_LEFT);
}

void pe_re_ui_draw(PeSurface *s, const PeReUiFrame *f, int pw, int ph, float sc, const PeReUiDraw *d) {
    if (f->screen == PE_RE_SCREEN_ITEM_BOX) render_item_box(s, f, pw, ph, sc, d);
    else render_single_pane(s, f, pw, ph, sc, d);
}

int pe_re_ui_draw_caption(PeSurface *s, const char *text, int win_w, float sc) {
    enum { LINES = 3 };
    char line[LINES][200];
    int lines = 0;
    const float em = 20.0f * sc, room = (float)win_w * 0.8f;
    float widest = 0;
    if (!text || !*text || !pe_ui_font_ready()) return 0;
    while (*text && lines < LINES) {
        const float w = wrap_line(&text, line[lines++], sizeof line[0], em, room);
        if (w > widest) widest = w;
    }
    int w = (int)(widest + 36.0f * sc), h = (int)((float)lines * em * 1.3f + 16.0f * sc);
    if (w > win_w) w = win_w;
    if (!pe_ui_surface_begin(s, w, h)) return 0;
    pe_ui_fill_round_rect(s, 0, 0, (float)w, (float)h, 6.0f * sc, (PeColor){0.0f, 0.0f, 0.0f, 0.62f});
    for (int i = 0; i < lines; i++)
        pe_ui_draw_text(s, (float)w * 0.5f, 8.0f * sc + em * (1.3f * (float)i + 1.0f), em, line[i], pe_ui_text, PE_ALIGN_CENTRE);
    pe_ui_surface_finish(s);
    return 1;
}
