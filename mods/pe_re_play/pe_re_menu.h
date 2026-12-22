#ifndef PE_RE_MENU_H
#define PE_RE_MENU_H
/* Portable, host-free RE-Play menu controller & read-only UI snapshot (Phase B).
 *
 * Owns a bounded modal stack (Status, Item Actions, Combine, Item Box, Contextual Key Picker,
 * Map, Pause) with revision-validated PeReInvRef handles, focus preservation, and bounded
 * pagination so maximum-length lists (e.g. 64-item box) are always 100% reachable even through
 * a text-dialogue fallback adapter.
 *
 * Emits read-only PeReUiFrame snapshots for rich host renderers (Phase C) and exposes a
 * paginated choice-list adapter for minimal/text hosts. Zero host or PE1 dependencies. */
#include <stddef.h>
#include <stdint.h>

#include "pe_re_docs.h"
#include "pe_re_inv.h"
#include "pe_re_item_rules.h"
#include "pe_re_map.h"
#include "pe_re_session.h"

#define PE_RE_MENU_STACK_MAX 6
#define PE_RE_MENU_ROWS_MAX  80    /* pocket + weapons + rounds + box */
#define PE_RE_MENU_LABEL_MAX 48

typedef enum {
    PE_RE_SCREEN_NONE = 0,
    PE_RE_SCREEN_STATUS,
    PE_RE_SCREEN_ITEM_ACTIONS,
    PE_RE_SCREEN_ROUND_ACTIONS,
    PE_RE_SCREEN_COMBINE,
    PE_RE_SCREEN_ITEM_BOX,
    PE_RE_SCREEN_KEY_PICKER,
    PE_RE_SCREEN_MAP,
    PE_RE_SCREEN_PAUSE,
    PE_RE_SCREEN_BATTLE_RECOVERY,
    PE_RE_SCREEN_DOCUMENT                      /* a readable file, opened from the Files tab */
} PeReScreenKind;

typedef enum {
    PE_RE_MENU_ACT_NONE = 0,
    PE_RE_MENU_ACT_OPEN_ITEM_ACTIONS,
    PE_RE_MENU_ACT_OPEN_ROUND_ACTIONS,
    PE_RE_MENU_ACT_OPEN_COMBINE,
    PE_RE_MENU_ACT_OPEN_MAP,
    PE_RE_MENU_ACT_USE_ITEM,
    PE_RE_MENU_ACT_CHECK_ITEM,
    PE_RE_MENU_ACT_COMBINE_WITH,
    PE_RE_MENU_ACT_LOAD_ROUND,
    PE_RE_MENU_ACT_CHECK_ROUND,
    PE_RE_MENU_ACT_BOX_PUT,
    PE_RE_MENU_ACT_BOX_TAKE,
    PE_RE_MENU_ACT_MAP_SUMMARY,
    PE_RE_MENU_ACT_MAP_EXIT,
    PE_RE_MENU_ACT_MAP_STAGE,
    PE_RE_MENU_ACT_MAP_PICTURE,
    PE_RE_MENU_ACT_READ_FILE,
    PE_RE_MENU_ACT_PAUSE_RESUME,
    PE_RE_MENU_ACT_PAUSE_UNSTICK,
    PE_RE_MENU_ACT_PAUSE_LAST_ROOM,
    PE_RE_MENU_ACT_PAUSE_TITLE,
    PE_RE_MENU_ACT_PAUSE_QUIT,
    PE_RE_MENU_ACT_PAUSE_REPORT,
    PE_RE_MENU_ACT_USE_BATTLE_RECOVERY,
    PE_RE_MENU_ACT_OPEN_NATIVE_MENU,
    PE_RE_MENU_ACT_BACK
} PeReMenuActionKind;

typedef enum {
    PE_RE_MENU_EV_NONE = 0,
    PE_RE_MENU_EV_CLOSED,          /* modal stack emptied */
    PE_RE_MENU_EV_SAY,             /* show ev.text in dialogue/toast */
    PE_RE_MENU_EV_STATUS,          /* update non-blocking status bar with ev.text */
    PE_RE_MENU_EV_LOAD_ROUND,      /* host: load round item ev.param */
    PE_RE_MENU_EV_PAUSE_UNSTICK,
    PE_RE_MENU_EV_PAUSE_LAST_ROOM,
    PE_RE_MENU_EV_PAUSE_TITLE,
    PE_RE_MENU_EV_PAUSE_QUIT,
    PE_RE_MENU_EV_PAUSE_REPORT,
    PE_RE_MENU_EV_OPEN_NATIVE_MENU
} PeReMenuEventKind;

typedef struct {
    PeReMenuEventKind kind;
    uint32_t param;
    char text[256];
} PeReMenuEvent;

typedef struct {
    PeReMenuActionKind action;
    PeReInvRef ref;
    uint32_t param;                /* round item, door key, stage index, etc. */
    uint16_t item;
    uint32_t count;
    uint8_t pane;                  /* 0 = left/main, 1 = right/box */
    uint8_t category;              /* PeReItemCategory */
    uint8_t width;                 /* 1 or 2 slots */
    uint8_t enabled;               /* 1 if actionable, 0 if disabled/info-only */
    uint8_t badge;                 /* 1 = equipped/loaded, 2 = combinable partner */
    int16_t icon[2];               /* pictures of the frame's icon record, left and right half; -1 none */
    char label[PE_RE_MENU_LABEL_MAX];
} PeReUiRow;

/* Read-only UI snapshot emitted by pe_re_menu_build_frame(). Contains no mutable pointers. */
typedef struct PeReUiFrame {
    PeReScreenKind screen;
    uint32_t revision;
    int active_tab;                /* Status: 0=Inventory, 1=Map, 2=Files, 3=System */
    int active_pane;               /* Item Box: 0=Carried, 1=Box */
    int cursor;
    int page;
    int slots_used;
    int slots_max;
    int box_used;
    int box_max;
    char title[80];
    char description[160];
    char hint[96];
    char icons[32];                /* the imported pictures record rows' icons are in; empty: none */
    PeReUiRow rows[PE_RE_MENU_ROWS_MAX];
    int row_count;
    struct { char name[40]; int16_t x, y; } map_key[PE_IMP_EXE_MAP_LOCKS];   /* keys to name beside their doors' 8 x 8 marks */
    int map_keys;
    PeReDocView doc;               /* on: an open file's page, to draw instead of the rows */
    PeReMapView map;               /* on: draw this instead of the rows, which stay for hosts that can't */
} PeReUiFrame;

/* Optional external round-ammo entries supplied by the host (e.g. Grenade Launcher shells). */
typedef struct {
    uint16_t item;
    uint32_t count;
    uint8_t loaded;
} PeReMenuRound;

typedef struct {
    const PeReMenuRound *rounds;
    int round_count;
    const char *host_name;         /* e.g. "the host game" */
    uint8_t has_native_menu;       /* 1 if host supports open_native_menu handoff (Phase E) */
    uint8_t map_pictures;          /* 1 if the host draws frames and the game's maps are imported */
    uint8_t items_left;            /* 1 to show on the map which rooms had items left */
    const PeReDocs *docs;          /* the game's files, when the host draws frames; NULL: they can't be read */
    uint8_t map_keys;              /* 1 to name on the map the keys that locked doors were found to need */
    /* A story pack's page `page` of file `item`, with how many it has (pe_re_story_note); NULL when the file is
     * the game's own. NULL here: they all are. */
    const char *(*note)(const PeReSession *s, uint16_t item, int page, int *pages);
} PeReMenuHostInfo;

typedef struct {
    PeReScreenKind screen;
    int cursor;
    int page;
    int active_tab;
    int active_pane;
    uint32_t param;                /* map stage, selected round item, etc. */
    uint8_t map_list;              /* the room list, not the picture */
    uint8_t map_page;              /* the map page looked at, plus one; 0: the player's */
    uint16_t doc_page;             /* the open file's page */
    PeReInvRef focus_ref;          /* item ref focused when entering a submenu */
} PeReMenuLayer;

typedef struct {
    PeReMenuLayer stack[PE_RE_MENU_STACK_MAX];
    int depth;
} PeReMenu;

/* Lifecycle */
void pe_re_menu_init(PeReMenu *m);
void pe_re_menu_close_all(PeReMenu *m);
int pe_re_menu_active(const PeReMenu *m);
PeReScreenKind pe_re_menu_screen(const PeReMenu *m);

/* Open top-level screens (resets stack to the requested screen). */
void pe_re_menu_open_status(PeReMenu *m, int tab);
void pe_re_menu_open_item_box(PeReMenu *m);
void pe_re_menu_open_key_picker(PeReMenu *m);
void pe_re_menu_open_map(PeReMenu *m, uint32_t stage);
void pe_re_menu_open_pause(PeReMenu *m);
void pe_re_menu_open_battle_recovery(PeReMenu *m);

/* Build a read-only UI snapshot for the top screen of the modal stack. */
void pe_re_menu_build_frame(const PeReMenu *m, const PeReInvState *inv, const PeReSession *s,
                            const PeReItemRules *rules, const PeReMenuHostInfo *host,
                            PeReUiFrame *out);

/* Normalized navigation & selection. */
typedef enum {
    PE_RE_UI_IN_NONE = 0,
    PE_RE_UI_IN_MOVE,              /* delta rows (e.g. -1 up, +1 down) */
    PE_RE_UI_IN_PANE,              /* switch pane (0 = left/carried, 1 = right/box) */
    PE_RE_UI_IN_CONFIRM,           /* select current row */
    PE_RE_UI_IN_CANCEL             /* back / close */
} PeReUiInput;

void pe_re_menu_move(PeReMenu *m, int delta, int row_count);
void pe_re_menu_switch_pane(PeReMenu *m, int pane);
/* Pane-aware navigation for two-column rich renderers (Phase C). */
void pe_re_menu_move_in_frame(PeReMenu *m, const PeReUiFrame *frame, int delta);
void pe_re_menu_pane_in_frame(PeReMenu *m, const PeReUiFrame *frame, int pane);
/* Confirm while the frame shows a map: its room list instead; a file: its next page. 1 if it did. */
int pe_re_menu_confirm_in_frame(PeReMenu *m, const PeReUiFrame *frame);
void pe_re_menu_cancel(PeReMenu *m, PeReMenuEvent *ev);
void pe_re_menu_select(PeReMenu *m, PeReInvState *inv, PeReSession *s,
                       const PeReItemRules *rules, const PeReMenuHostInfo *host,
                       int row_index, PeReMenuEvent *ev);

/* ---- Paginated text-dialogue fallback adapter ----
 * Maps `frame->rows` into at most `max_choices` labels (reserving slots for "< Prev page" /
 * "Next page >" when frame->row_count > max_choices) so every row up to PE_RE_MENU_ROWS_MAX
 * is reachable in pe_re_box_choose(). */
typedef struct {
    int page;
    int row_map[32];               /* >= 0: index into frame->rows; -1: prev page; -2: next page */
    int count;
    int initial_at;
    char labels[32][PE_RE_MENU_LABEL_MAX];
    const char *label_ptrs[32];
} PeReMenuPage;

int pe_re_menu_page_build(const PeReMenu *m, const PeReUiFrame *frame, int max_choices, PeReMenuPage *out);
/* Apply a choice index returned by dialogue_choice(): handles paging internally (returns 1 if
 * the caller should reopen the dialogue on the new page, 0 if handled/closed with `ev`). */
int pe_re_menu_page_pick(PeReMenu *m, const PeReMenuPage *page, int choice,
                         PeReInvState *inv, PeReSession *s, const PeReItemRules *rules,
                         const PeReMenuHostInfo *host, PeReMenuEvent *ev);

#endif
