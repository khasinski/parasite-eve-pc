/* Host-neutral F1 Mods panel navigation and state model (pe_mod_panel_core.h).
 * No engine, SDL, or GPU dependencies: any host's renderer and input loop can drive it. */
#include <stdio.h>
#include <string.h>

#include "pe_mod_api.h"
#include "pe_mod_core.h"
#include "pe_mod_panel_core.h"

#define PE_PANEL_OFF_NOTE "Off: turn it on in Manage mods, then restart. "

static const char *panel_tr(PePanelLocalizeFn localize, const char *text) {
    if (!text) return "";
    return localize ? localize(text) : text;
}

void pe_panel_model_init(PePanelModel *p) {
    if (!p) return;
    memset(p, 0, sizeof *p);
    p->edit.row = -1;
    p->flash.row = -1;
}

int pe_panel_link_index(const PePanelModel *p, const char *page) {
    int i;
    if (!p || !page) return -1;
    for (i = 0; i < p->count; ++i)
        if (p->entries[i].row < 0 && strcmp(p->entries[i].page, page) == 0) return i;
    return -1;
}

void pe_panel_build_entries(PePanelModel *p) {
    const size_t plen = strlen(p->path);
    int i, rows = 0, links, a, b;
    p->count = 0;
    if (!pe_menu_page_shown(p->path)) return;   /* hidden now (pe_menu_page_shown_if): nothing on it */
    /* Rows of this page first, in registration order. */
    for (i = 0; i < pe_menu_row_count() && p->count < PE_PANEL_MAX_ENTRIES; ++i)
        if (strcmp(pe_menu_row(i)->page, p->path) == 0) {
            PePanelEntry *e = &p->entries[p->count++];
            memset(e, 0, sizeof *e);
            e->row = i;
            ++rows;
        }
    /* Then a link per sub-page that has rows somewhere below it. */
    for (i = 0; i < pe_menu_row_count() && p->count < PE_PANEL_MAX_ENTRIES; ++i) {
        const char *page = pe_menu_row(i)->page, *rest;
        const PeMenuPageInfo *info;
        PePanelEntry *e;
        if (plen == 0) rest = page;
        else if (strncmp(page, p->path, plen) == 0 && page[plen] == '/') rest = page + plen + 1;
        else continue;
        e = &p->entries[p->count];
        memset(e, 0, sizeof *e);
        e->row = -1;
        snprintf(e->page, sizeof e->page, "%.*s", (int)(rest - page + strcspn(rest, "/")), page);
        if (pe_panel_link_index(p, e->page) >= 0 || !pe_menu_page_shown(e->page)) continue;
        e->name_at = (int)(rest - page);
        info = pe_menu_page_info(e->page);
        e->order = info ? info->order : 1000 + p->count;
        p->count++;
    }
    /* Links by order (stable insertion sort). */
    links = p->count - rows;
    for (a = rows + 1; a < rows + links; ++a) {
        PePanelEntry tmp = p->entries[a];
        for (b = a; b > rows && p->entries[b - 1].order > tmp.order; --b)
            p->entries[b] = p->entries[b - 1];
        p->entries[b] = tmp;
    }
}

int *pe_panel_remembered_cursor(PePanelModel *p, const char *path) {
    int i, free_at = -1;
    for (i = 0; i < PE_PANEL_MAX_REMEMBERED; ++i) {
        if (p->remembered[i].path[0] && strcmp(p->remembered[i].path, path) == 0)
            return &p->remembered[i].cursor;
        if (!p->remembered[i].path[0] && free_at < 0) free_at = i;
    }
    if (free_at < 0) free_at = 0;
    snprintf(p->remembered[free_at].path, sizeof p->remembered[0].path, "%s", path);
    p->remembered[free_at].cursor = 0;
    return &p->remembered[free_at].cursor;
}

void pe_panel_clamp_cursor(PePanelModel *p) {
    if (p->cursor >= p->count) p->cursor = p->count ? p->count - 1 : 0;
    if (p->cursor < 0) p->cursor = 0;
    if (p->cursor < p->scroll) p->scroll = p->cursor;
    if (p->cursor >= p->scroll + PE_PANEL_VISIBLE_ROWS) p->scroll = p->cursor - PE_PANEL_VISIBLE_ROWS + 1;
}

void pe_panel_go(PePanelModel *p, const char *path, int cursor) {
    *pe_panel_remembered_cursor(p, p->path) = p->cursor;
    snprintf(p->path, sizeof p->path, "%s", path ? path : "");
    pe_panel_build_entries(p);
    p->cursor = cursor >= 0 ? cursor : *pe_panel_remembered_cursor(p, p->path);
    p->scroll = 0;
    pe_panel_clamp_cursor(p);
}

/* The page to open on: the last one, else the list of mods (always shown, even with one). */
void pe_panel_open_page(PePanelModel *p) {
    pe_panel_build_entries(p);
    if (p->path[0] && p->count) { pe_panel_clamp_cursor(p); return; }
    pe_panel_go(p, "", -1);
}

int pe_panel_at_top(const PePanelModel *p) { return !p->path[0]; }

void pe_panel_go_up(PePanelModel *p) {
    char parent[PE_PANEL_PATH_MAX], came_from[PE_PANEL_PATH_MAX], *slash;
    int at;
    snprintf(came_from, sizeof came_from, "%s", p->path);
    snprintf(parent, sizeof parent, "%s", came_from);
    slash = strrchr(parent, '/');
    if (slash) *slash = '\0';
    else parent[0] = '\0';
    pe_panel_go(p, parent, -1);
    if ((at = pe_panel_link_index(p, came_from)) >= 0) {
        p->cursor = at;
        pe_panel_clamp_cursor(p);
    }
}

int pe_panel_visible_rows(const PePanelModel *p) {
    const int n = p->count < PE_PANEL_VISIBLE_ROWS ? p->count : PE_PANEL_VISIBLE_ROWS;
    return n > 0 ? n : 1;
}

const PePanelEntry *pe_panel_selected(const PePanelModel *p) {
    return p->count ? &p->entries[p->cursor] : NULL;
}

/* Does page `page` (or a page below it) have a row of an active mod? */
int pe_panel_page_active(const char *page) {
    const size_t n = strlen(page);
    int i;
    for (i = 0; i < pe_menu_row_count(); ++i) {
        const PeMenuRow *row = pe_menu_row(i);
        if (strncmp(row->page, page, n) == 0 && (row->page[n] == '\0' || row->page[n] == '/') &&
            pe_menu_row_active(row))
            return 1;
    }
    return 0;
}

const char *pe_panel_help_text(const PePanelModel *p, PePanelLocalizeFn localize, char *buf, size_t size) {
    const PePanelEntry *e;
    const PeMenuPageInfo *info;
    const char *description;
    int off;
    pe_mod_manage_refresh();
    e = pe_panel_selected(p);
    if (!e) return panel_tr(localize, "Nothing here yet.");
    if (e->row >= 0) {
        description = pe_menu_row(e->row)->description;
        off = !pe_menu_row_active(pe_menu_row(e->row));
    } else {
        info = pe_menu_page_info(e->page);
        description = info && info->description ? info->description : "Open this page.";
        off = !pe_panel_page_active(e->page);
    }
    if (!off) return description;
    description = panel_tr(localize, description);
    if (buf && size) {
        snprintf(buf, size, "%s%s", PE_PANEL_OFF_NOTE, description);
        return buf;
    }
    return description;
}

const char *pe_panel_key_hints(const PePanelModel *p, PePanelLocalizeFn localize, char *buf, size_t size) {
    const PePanelEntry *e = pe_panel_selected(p);
    const char *back = pe_panel_at_top(p) ? "Esc close" : "Esc back";
    const char *action = "";
    if (e && e->row < 0) action = "Enter open";
    else if (e && pe_menu_row(e->row)->kind == PE_ROW_DIGITS) {
        if (p->edit.row == e->row)
            return "0-9 type   Left/Right digit   Up/Down change   Enter done   Esc cancel";
        action = "Enter edit   C copy   Ctrl+V paste";
    } else if (e && pe_menu_row(e->row)->kind == PE_ROW_ACTION) action = "Enter run";
    else if (e && pe_menu_row_adjustable(pe_menu_row(e->row))) action = "Left/Right change";
    if (buf && size) {
        snprintf(buf, size, panel_tr(localize, "Up/Down select   %s%s%s   F1 close"),
                 action, *action ? "   " : "", back);
        return buf;
    }
    return "";
}

void pe_panel_move(PePanelModel *p, int delta) {
    if (!p->count) return;
    p->cursor = (p->cursor + delta + p->count) % p->count;
    pe_panel_clamp_cursor(p);
}

void pe_panel_page_move(PePanelModel *p, int delta) {
    if (!p->count) return;
    p->cursor += delta;
    if (p->cursor < 0) p->cursor = 0;
    pe_panel_clamp_cursor(p);
}

void pe_panel_back(PePanelModel *p) {
    if (pe_panel_at_top(p)) p->open = 0;
    else pe_panel_go_up(p);
}

void pe_panel_accept(PePanelModel *p) {
    const PePanelEntry *e = pe_panel_selected(p);
    char page[PE_PANEL_PATH_MAX];
    if (!e) return;
    if (e->row >= 0) {
        PeMenuRow *row = pe_menu_row(e->row);
        if (row->kind == PE_ROW_DIGITS) {
            unsigned i;
            int v = *row->value;
            for (i = row->count; i-- > 0; v /= 10) p->edit.digit[i] = v % 10;
            p->edit.row = e->row;
            p->edit.pos = 0;
            return;
        }
        pe_menu_row_accept(row);
        return;
    }
    snprintf(page, sizeof page, "%s", e->page);
    pe_panel_go(p, page, -1);
}

void pe_panel_step(PePanelModel *p, int direction) {
    const PePanelEntry *e = pe_panel_selected(p);
    if (e && e->row >= 0) pe_menu_row_step(pe_menu_row(e->row), direction);
}

int pe_panel_clipboard(PePanelModel *p, int paste) {
    const PePanelEntry *e = pe_panel_selected(p);
    PeMenuRow *row;
    if (!e || e->row < 0 || (row = pe_menu_row(e->row))->kind != PE_ROW_DIGITS) return 0;
    p->flash.row = e->row;
    if (paste) p->flash.text = pe_menu_row_paste(row) ? "PASTED" : "NO SEED TO PASTE";
    else p->flash.text = pe_menu_row_copy(row) ? "COPIED" : "COPY FAILED";
    return 1;
}

void pe_panel_edit_done(PePanelModel *p, int keep) {
    PeMenuRow *row;
    unsigned i;
    if (p->edit.row < 0) return;
    row = pe_menu_row(p->edit.row);
    if (keep && row && row->value) {
        *row->value = 0;
        for (i = 0; i < row->count; ++i) *row->value = *row->value * 10 + p->edit.digit[i];
    }
    p->edit.row = -1;
}

void pe_panel_edit_type(PePanelModel *p, int digit) {
    int n;
    if (p->edit.row < 0 || digit < 0 || digit > 9) return;
    n = (int)pe_menu_row(p->edit.row)->count;
    p->edit.digit[p->edit.pos] = digit;
    if (p->edit.pos < n - 1) ++p->edit.pos;
}

void pe_panel_edit_move(PePanelModel *p, int delta) {
    int n, next;
    if (p->edit.row < 0) return;
    n = (int)pe_menu_row(p->edit.row)->count;
    next = p->edit.pos + delta;
    if (next < 0) next = 0;
    if (next >= n) next = n - 1;
    p->edit.pos = next;
}

void pe_panel_edit_bump(PePanelModel *p, int delta) {
    int *d;
    if (p->edit.row < 0) return;
    d = &p->edit.digit[p->edit.pos];
    *d = (*d + (delta >= 0 ? 1 : 9)) % 10;
}

void pe_panel_edit_edge(PePanelModel *p, int end) {
    int n;
    if (p->edit.row < 0) return;
    n = (int)pe_menu_row(p->edit.row)->count;
    p->edit.pos = end && n > 0 ? n - 1 : 0;
}

int pe_panel_watch_info(PePanelModel *p) {
    uint32_t h = 2166136261u;
    char value[512];
    int i, visible = pe_panel_visible_rows(p);
    for (i = p->scroll; i < p->count && i < p->scroll + visible; ++i) {
        const PePanelEntry *e = &p->entries[i];
        PeMenuRow *row;
        const char *q;
        if (e->row < 0 || !(row = pe_menu_row(e->row)) || row->kind != PE_ROW_INFO) continue;
        pe_menu_row_value_text(row, value, sizeof value);
        for (q = value; *q; ++q) h = (h ^ (unsigned char)*q) * 16777619u;
        h = (h ^ (uint32_t)i) * 16777619u;
    }
    if (h != p->info_hash) {
        p->info_hash = h;
        p->dirty = 1;
        return 1;
    }
    return 0;
}

const char *pe_panel_host_title(void) {
    const PeModBackend *b = pe_mod_backend();
    return PE_MOD_BACKEND_HAS(b, game_title) && b->game_title[0] ? b->game_title : "MODS";
}
