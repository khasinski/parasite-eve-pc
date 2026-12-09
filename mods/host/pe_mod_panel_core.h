#ifndef PE_MOD_PANEL_CORE_H
#define PE_MOD_PANEL_CORE_H

/* Host-neutral F1 Mods panel navigation and state model (docs/CROSS_GAME_HOSTING.md, layer 1).
 * Builds each page's rows and sub-page links from pe_mod_menu.h, remembers each page's cursor,
 * tracks in-place digit editing, formats help and key-hint lines, and watches live info rows for
 * changes. No engine, SDL, or GPU dependencies: any host's renderer and input loop can drive it. */

#include <stddef.h>
#include <stdint.h>

#include "pe_mod_menu.h"

enum {
    PE_PANEL_VISIBLE_ROWS = 12,
    PE_PANEL_MAX_ENTRIES = 256,
    PE_PANEL_MAX_REMEMBERED = 48,
    PE_PANEL_PATH_MAX = 96,
};

typedef struct PePanelEntry {
    int row;                         /* >= 0: a registry row; -1: a link to a sub-page */
    char page[PE_PANEL_PATH_MAX];    /* link: its full path */
    int name_at;                     /* link: where its last segment starts in page */
    int order;                       /* link: sort key */
} PePanelEntry;

typedef struct PePanelRemembered {
    char path[PE_PANEL_PATH_MAX];
    int cursor;
} PePanelRemembered;

/* A digits row (PE_ROW_DIGITS) being typed in: its digits until Enter writes them, Esc drops them. */
typedef struct PePanelEdit {
    int row, pos, digit[9];
} PePanelEdit;

/* A word beside a digits row after C or Ctrl+V ("COPIED"), until the next key. */
typedef struct PePanelFlash {
    int row;
    const char *text;
} PePanelFlash;

typedef struct PePanelModel {
    int open, dirty;
    char path[PE_PANEL_PATH_MAX];    /* current page, "" = the list of mods */
    int cursor, scroll;
    PePanelEntry entries[PE_PANEL_MAX_ENTRIES];
    int count;
    PePanelRemembered remembered[PE_PANEL_MAX_REMEMBERED];
    PePanelEdit edit;
    PePanelFlash flash;
    uint32_t info_hash;
} PePanelModel;

typedef const char *(*PePanelLocalizeFn)(const char *text);

void pe_panel_model_init(PePanelModel *p);
int pe_panel_link_index(const PePanelModel *p, const char *page);
void pe_panel_build_entries(PePanelModel *p);
int *pe_panel_remembered_cursor(PePanelModel *p, const char *path);
void pe_panel_clamp_cursor(PePanelModel *p);
void pe_panel_go(PePanelModel *p, const char *path, int cursor);
void pe_panel_open_page(PePanelModel *p);
int pe_panel_at_top(const PePanelModel *p);
void pe_panel_go_up(PePanelModel *p);
int pe_panel_visible_rows(const PePanelModel *p);
const PePanelEntry *pe_panel_selected(const PePanelModel *p);
int pe_panel_page_active(const char *page);

/* Format the footer help text and desktop key hints into buf (returns buf or a static fallback). */
const char *pe_panel_help_text(const PePanelModel *p, PePanelLocalizeFn localize, char *buf, size_t size);
const char *pe_panel_key_hints(const PePanelModel *p, PePanelLocalizeFn localize, char *buf, size_t size);

void pe_panel_move(PePanelModel *p, int delta);
void pe_panel_page_move(PePanelModel *p, int delta);
void pe_panel_back(PePanelModel *p);
void pe_panel_accept(PePanelModel *p);
void pe_panel_step(PePanelModel *p, int direction);
int pe_panel_clipboard(PePanelModel *p, int paste);

/* Digit-row editor operations while p->edit.row >= 0. */
void pe_panel_edit_done(PePanelModel *p, int keep);
void pe_panel_edit_type(PePanelModel *p, int digit);
void pe_panel_edit_move(PePanelModel *p, int delta);
void pe_panel_edit_bump(PePanelModel *p, int delta);
void pe_panel_edit_edge(PePanelModel *p, int end);

/* Re-hash visible PE_ROW_INFO rows; sets p->dirty = 1 and returns 1 when any text changed. */
int pe_panel_watch_info(PePanelModel *p);

/* Host banner title from pe_mod_backend()->game_title, or "MODS" when unset. */
const char *pe_panel_host_title(void);

#endif
