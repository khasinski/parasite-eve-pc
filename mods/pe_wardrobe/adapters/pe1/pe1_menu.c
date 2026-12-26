/* Wardrobe in Aya's menu: Bestiary-style owned outfit browser and an isolated model stage.
 * Cross only wears; this screen never purchases, unlocks or invokes a provider's gameplay loader.
 * Ownership, availability and deferred equipment changes remain in pe_wardrobe.c.
 * Select switches between outfits and weapons (pe_weapon_list.c): Aya's gun and imported weapons;
 * each keeps its own group and place. Cross on an imported weapon makes it the look of her guns, her
 * melee weapon or both, whichever it can stand in for (pe_weapon_look.c), and on the look in use
 * takes it off; on Aya's gun, both looks come off. Looks only: what she has equipped stays. The model
 * is a host viewer (pe_viewer.h), with its standard buttons: Left / Right turn (smoothly while held),
 * L2 / R2 step through animations, Square pauses, Start faces it front, Triangle shows it full screen
 * (Triangle, Cross or Circle back). Full screen takes every button, keeps Up / Down and L1 / R1
 * browsing, and names in the title bar what changed.
 */
#include <stdio.h>
#include <string.h>
#include "pe1_wardrobe_adapter.h"
#include "pe1_weapon_fit.h"
#include "pe_gametext.h"
#include "pe_main_menu.h"
#include "pe_mod_host.h"
#include "pe_translate.h"
#include "pe_viewer.h"
#include "pe1/draw_state.h"
#include "pe1/menu_draw_list.h"
#include "pe1/menu_sound.h"
#include "pe1/menu_widget.h"

#define PE_LIST_ROWS 6
#define PE_INFO_ROWS 3
#define PE_LIST_W 124
#define PE_GAP 4
#define PE_GROUPS 258              /* one unique group per outfit, plus All outfits */
#define PE_MAX 1024                /* outfits (the registry's 256, plus story clothes) or weapons */
#define PE_ICON_SHIFT_X 3
#define PE_ICON_SHIFT_Y 2
#define PE_L1 0x4u
#define PE_R1 0x8u
#define PE_PRESS 0x20u
#define PE_SELECT 0x100u

static PeScreen s_screen;
static MenuWidgetNode *s_frame, *s_info;
static PeViewer s_viewer;
static u8 s_text[160];
static const char *s_group[PE_GROUPS];
static int s_groups, s_category, s_member[PE_MAX], s_members, s_cursor[PE_GROUPS];
/* Each mode's group and place, kept while the other is on view (and outfits' groups across them). */
static int s_mode_category[2], s_mode_row[2] = {-1, -1}, s_mode_cursor[2][PE_GROUPS];
static int s_shown = -1, s_shown_mode, s_bank = -1, s_preview;
static int s_mode;                 /* 0 outfits, 1 weapons */
static int s_tick;

/* Index zero is always the story outfit; all other indices come from the owned-only registry. */
static const PeCostume *pe_costume(int index) { return index > 0 ? pe_wardrobe_owned(index - 1) : NULL; }
static const char *pe_group_name(const PeCostume *c) { return c && c->group && *c->group ? c->group : "Aya's outfits"; }
static int pe_items(void) {
    const int n = s_mode ? pe_ward_weapons_count() : pe_wardrobe_owned_count() + 1;
    return n < PE_MAX ? n : PE_MAX;
}
static const char *pe_item_group(int i) {
    const char *g = s_mode ? pe_ward_weapon_group(i) : pe_group_name(pe_costume(i));
    return g ? g : "";
}
static const char *pe_item_name(int i) {
    const PeCostume *c = pe_costume(i);
    return s_mode ? pe_ward_weapon_name(i) : c ? c->name : "Aya's own clothes";
}

/* ---- weapon looks ---- */
static const uint32_t k_use[2] = {PE_IMP_WEAPON_GUN, PE_IMP_WEAPON_MELEE};
/* What weapon `i` can be a look for; 0 with the reason in `why`. Her own gun: everything. */
static uint32_t pe_look_uses(int i, char *why, size_t n) {
    const PeImpWeaponInfo *info = pe_ward_weapon_info(i);
    return info ? pe1_weapon_uses(info, why, n) : k_use[0] | k_use[1];
}
/* The uses whose look is weapon `i` now (her own gun: those without one). */
static uint32_t pe_look_on(int i) {
    const char *id = pe_ward_weapon_id(i);
    uint32_t on = 0;
    for (int k = 0; k < 2; k++) {
        const char *look = pe_ward_weapon_look(k_use[k]);
        if (!strcmp(look ? look : "", id)) on |= k_use[k];
    }
    return on;
}
/* What Cross does, or why nothing. */
static const char *pe_look_line(int i, char *why, size_t n) {
    const uint32_t uses = pe_look_uses(i, why, n);
    const int own = !*pe_ward_weapon_id(i);
    if (!uses) return why;
    if (pe_look_on(i) == uses) return own ? "In use" : "In use   X: Take off";
    return own ? "X: Back to her own" : uses == (k_use[0] | k_use[1]) ? "X: Use for all weapons"
         : uses != k_use[0] ? "X: Use for melee"
         : pe_ward_weapon_info(i)->traits & PE_IMP_WEAPON_TWO_HANDED ? "X: Use for long guns" : "X: Use for guns";
}
/* 0 when there is nothing to change. `note` says what will. */
static int pe_look_pick(int i, char *note, size_t n) {
    char why[96] = "";
    const uint32_t uses = pe_look_uses(i, why, sizeof why);
    const char *id = pe_ward_weapon_id(i);
    const int off = !*id || pe_look_on(i) == uses;
    if (!uses || (!*id && pe_look_on(i) == uses)) return 0;
    for (int k = 0; k < 2; k++) if ((uses & k_use[k]) && pe_ward_weapon_look_set(k_use[k], off ? "" : id)) return 0;
    snprintf(note, n, "%s", pe_l10n_ui(off ? "Back to her own weapon" : "New weapon look"));   /* on as the menu closes */
    return 1;
}

static int pe_current(void) {
    int row = s_screen.list ? MenuWidget_GridCellIndex(s_screen.list) : -1;
    return row >= 0 && row < s_members ? s_member[row] : -1;
}

/* The native font varies in width. Fit every line, including names supplied by other mods. */
/* Six names of at most 16 glyphs plus 72 info glyphs stay below 10 KB of native
 * text packets, reserving over 6 KB of the 16 KB menu arena for the stock chrome. */
static void pe_print(const char *line, int width, unsigned cap) {
    pe_tr_ascii(s_text, sizeof s_text, pe_l10n_ui(line));
    Draw_PrintRawText(pe_viewer_fit(s_text, cap + 1, width));   /* at most cap bytes: the packet budget */
}

static void pe_build_groups(void) {
    int i, g;
    s_groups = 1; s_group[0] = s_mode ? "All weapons" : "All outfits";
    for (i = 0; i < pe_items(); ++i) {
        const char *name = pe_item_group(i);
        for (g = 1; g < s_groups && strcmp(s_group[g], name); ++g) {}
        if (g == s_groups && s_groups < PE_GROUPS) s_group[s_groups++] = name;
    }
}

static void pe_build_members(void) {
    int i;
    s_members = 0;
    if (s_category < 0 || s_category >= s_groups) s_category = 0;
    for (i = 0; i < pe_items() && s_members < PE_MAX; ++i)
        if (!s_category || !strcmp(pe_item_group(i), s_group[s_category])) s_member[s_members++] = i;
}

static void pe_row(int row) {
    const PeCostume *c;
    if (row < 0 || row >= s_members) return;
    c = pe_costume(s_member[row]);
    if (s_mode ? pe_look_on(s_member[row]) != 0 : pe_wardrobe_worn() == c) Draw_SetColor(0x408080);   /* worn: the game's yellow */
    pe_print(pe_item_name(s_member[row]), s_screen.list->draw_state - 4, 16);
    Draw_SetColor(0x808080);
}

static void pe_update_model(void) {
    int index = pe_current(), bank = pe_wardrobe_story_bank();
    const PeCostume *c = pe_costume(index);
    pe_viewer_drawn(&s_viewer);
    if (pe_confirm_open()) { pe_viewer_hide(&s_viewer); s_shown = -1; return; }
    if (s_viewer.stage.fullscreen && index >= 0 && s_shown >= 0 && s_shown_mode == s_mode && index != s_shown)
        pe_viewer_note(&s_viewer, pe_item_name(index));            /* browsed in full screen */
    if (s_mode && (index != s_shown || s_shown_mode != s_mode)) {   /* a weapon: its own loader */
        PeModelSource src;
        s_shown = index; s_shown_mode = s_mode;
        s_preview = pe_ward_weapon_source(index, &src) && pe_viewer_show(&s_viewer, &src, 0);
        if (!s_preview) pe_viewer_show(&s_viewer, NULL, 0);
    } else if (!s_mode && (index != s_shown || bank != s_bank || s_shown_mode != s_mode)) {
        PeModelSource src = {0};
        s_shown = index; s_shown_mode = s_mode; s_bank = bank; s_preview = 0;
        src.kind = PE_MODEL_SKIN;
        src.map = (uint16_t)(c && c->bank >= 0 ? c->bank : bank);
        if (c && c->bank < 0) src.folder = c->bundle;
        /* A custom gameplay callback must never run while browsing. Its provider may not
         * have a standalone skin bundle, in which case keep the outfit wearable without a preview. */
        if (index >= 0 && (!c || c->bank >= 0))
            s_preview = pe_viewer_show(&s_viewer, &src, 0);
        else if (index >= 0 && c && !c->load && c->bundle && *c->bundle && pe_skin_preview_source(c->bundle, &src))
            s_preview = pe_viewer_show(&s_viewer, &src, 0);
        else pe_viewer_show(&s_viewer, NULL, 0);
    }
    pe_viewer_draw(&s_viewer);
}

static void pe_draw_list(MenuWidgetNode *node) { MenuWidget_DrawList(node, pe_row); pe_update_model(); }
static void pe_preview_row(int row) {
    if (!s_preview && row == 2) pe_print("No preview", s_frame->draw_state - 4, 16);
}
static void pe_draw_preview(MenuWidgetNode *node) { MenuWidget_DrawList(node, pe_preview_row); }

static void pe_info_row(int row) {
    int index = pe_current();
    const PeCostume *c = pe_costume(index);
    const char *line = "";
    char why[96] = "";
    if (index < 0) return;
    /* Costumes are cosmetic. Combat styles are their own mod (pe_styles). */
    if (row == 0) line = pe_item_name(index);
    if (row == 1) line = s_mode ? pe_look_line(index, why, sizeof why) : pe_wardrobe_worn() == c ? "Worn" : "X: Wear this outfit";
    if (row == 2 && s_mode) line = pe_ward_weapon_info(index) ? pe_ward_weapon_group(index) : pe_ward_weapon_note(index);
    static const unsigned caps[3] = {28, 24, 20};
    pe_print(line, s_info->draw_state - 4, caps[row]);
}
static void pe_draw_info(MenuWidgetNode *node) { MenuWidget_DrawList(node, pe_info_row); }

static void pe_set_group(int group) {
    s_cursor[s_category] = MenuWidget_GridCellIndex(s_screen.list);
    s_category = (group + s_groups) % s_groups;
    pe_build_members();
    pe_screen_rows(&s_screen, s_members ? s_members : 1, s_cursor[s_category]);
}

/* Outfits or weapons. Each mode comes back to its own group and place; the first time a screen
 * shows it, the first group (outfits: on the one worn). */
static void pe_set_mode(int mode) {
    const PeCostume *worn = pe_wardrobe_worn();
    int row = 0, k;
    if (s_screen.list && s_mode_row[s_mode] >= 0) {               /* leaving: keep this mode's place */
        s_cursor[s_category] = MenuWidget_GridCellIndex(s_screen.list);
        s_mode_category[s_mode] = s_category;
        s_mode_row[s_mode] = s_cursor[s_category];
        memcpy(s_mode_cursor[s_mode], s_cursor, sizeof s_cursor);
    }
    s_mode = mode;
    pe_build_groups();
    if (s_mode_row[mode] >= 0) {                                  /* back: where it was */
        s_category = s_mode_category[mode] < s_groups ? s_mode_category[mode] : 0;
        memcpy(s_cursor, s_mode_cursor[mode], sizeof s_cursor);
        pe_build_members();
        row = s_cursor[s_category];
    } else {
        s_category = 0; pe_build_members();
        memset(s_cursor, 0, sizeof s_cursor);
        for (k = 0; !mode && worn && k < pe_wardrobe_owned_count(); ++k) if (pe_wardrobe_owned(k) == worn) row = k + 1;
        s_mode_row[mode] = row;
    }
    if (row < 0 || row >= s_members) row = 0;
    pe_screen_rows(&s_screen, s_members ? s_members : 1, row);
}

static void pe_close(void) {
    pe_viewer_fullscreen(&s_viewer, 0);
    pe_viewer_hide(&s_viewer);
    pe_ward_weapons_release();
    pe_screen_close(&s_screen);
    s_frame = s_info = NULL;
    s_shown = -1;
}

static int pe_input(MenuWidgetNode *panel, unsigned int buttons) {
    const int index = pe_current();
    const PeCostume *c = pe_costume(index);
    if (panel != s_screen.panel) return 0;
    if (pe_viewer_input_fullscreen(&s_viewer, buttons)) return 1;
    if (buttons & PE_MENU_CIRCLE) { pe_close(); Menu_PlayCancelSound(); return 1; }

    if (buttons & PE_PRESS) return 1;
    if ((buttons & PE_SELECT) && !(buttons & PE_VIEWER_REPEAT)) {
        pe_set_mode(!s_mode);
        pe_viewer_note(&s_viewer, pe_l10n_ui(s_mode ? "Weapons" : "Outfits"));
        Menu_PlayMoveSound(); return 1;
    }
    if (buttons & PE_MENU_CROSS) {
        char note[96];
        if (s_mode) {
            if (index < 0 || !pe_look_pick(index, note, sizeof note)) { Menu_PlayErrorSound(); return 1; }
            pe_viewer_note(&s_viewer, note);
            Menu_PlayConfirmSound(); return 1;
        }
        if (index < 0 || (index > 0 && !c) || pe_wardrobe_worn() == c) { Menu_PlayErrorSound(); return 1; }
        pe_wardrobe_wear_later(c);
        snprintf(note, sizeof note, pe_l10n_ui("%s when you close the menu"), c ? pe_l10n_ui("Wearing it") : pe_l10n_ui("Back to her own clothes"));
        pe_viewer_note(&s_viewer, note);
        Menu_PlayConfirmSound(); return 1;
    }
    if (buttons & (PE_L1 | PE_R1)) {
        pe_set_group(s_category + ((buttons & PE_R1) ? 1 : -1));
        if (s_viewer.stage.fullscreen) pe_viewer_note(&s_viewer, pe_l10n_ui(s_group[s_category]));
        Menu_PlayMoveSound(); return 1;
    }
    /* Triangle full screen (with a preview on show), Left / Right, L2 / R2, Square, Start */
    return pe_viewer_input(&s_viewer, buttons, s_preview && index == s_shown);
}

static int pe_on_help_text(void *ctx, void *user) {
    char line[160];
    (void)user;
    if (!s_screen.list || MenuWidget_GetCurrentNode() != s_screen.list) return 0;
    if (pe_viewer_note_text(&s_viewer)) {
        snprintf(line, sizeof line, "%s", pe_viewer_note_text(&s_viewer));
    } else {
        /* In turn, as in the Bestiary: what's on show (box: the group's count; full screen: the item),
         * browsing, the viewer's pages, this screen's own. */
        const int full = s_viewer.stage.fullscreen, viewer = pe_viewer_help_pages(&s_viewer, 1);
        const int page = (s_tick / 150) % (3 + viewer);
        if (page == 0 && full) snprintf(line, sizeof line, "%s", pe_l10n_ui(pe_item_name(pe_current())));
        else if (page == 0 && s_mode) snprintf(line, sizeof line, pe_l10n_ui("%s   %d weapons"), pe_l10n_ui(s_group[s_category]), s_members);
        else if (page == 0) snprintf(line, sizeof line, pe_l10n_ui("%s   %d outfits"), pe_l10n_ui(s_group[s_category]), s_members);
        else if (page == 1) snprintf(line, sizeof line, "%s", pe_l10n_ui("Up Down: Pick   L1 R1: Group"));
        else if (page < 2 + viewer) pe_viewer_help(&s_viewer, 1, page - 2, line, sizeof line);
        else snprintf(line, sizeof line, "%s", pe_l10n_ui(s_mode ? (full ? "Select: Outfits" : "X: Use   Select: Outfits") : full ? "Select: Weapons" : "X: Wear   Select: Weapons"));
    }
    *(u8 **)ctx = pe_viewer_fit(pe_tr_ascii(s_text, sizeof s_text, line), sizeof s_text, PE_VIEWER_TITLE_WIDTH);
    return 0;
}

static int pe_on_frame(void *ctx, void *user) {
    (void)ctx; (void)user; ++s_tick;
    if (pe_viewer_frame(&s_viewer, s_shown >= 0)) s_shown = -1;
    return 0;
}

static void pe_open(MenuWidgetNode *main_list) {
    const MenuWidgetSimpleDescriptor *d = MenuWidget_LookupSimpleDescriptor(1);
    const int x = d && d->x > 0 ? d->x : 28, y = d && d->y > 0 ? d->y : 24;
    const int width = d && d->width > 0 ? d->width : 252;
    int ix, iy, iw, ih, bx, by, bw, bh;
    pe_ward_weapons_refresh();
    s_mode = 0; pe_build_groups(); s_category = 0; pe_build_members();
    s_shown = -1; s_preview = s_viewer.paused = 0;
    s_mode_row[0] = s_mode_row[1] = -1;      /* weapons are listed afresh: no place kept across opens */
    pe_viewer_note(&s_viewer, NULL);
    pe_viewer_fullscreen(&s_viewer, 0);
    pe_screen_open(&s_screen, main_list, x, y, PE_LIST_W, PE_LIST_ROWS, pe_draw_list, pe_input);
    s_screen.list->update = pe_screen_preview_input;
    s_frame = pe_screen_panel(&s_screen, x + PE_LIST_W + PE_GAP, y, width - PE_LIST_W - PE_GAP, PE_LIST_ROWS, pe_draw_preview);
    pe_screen_inside(s_screen.list, &ix, &iy, &iw, &ih);
    s_info = pe_screen_panel(&s_screen, x, iy + ih + 3 * PE_GAP, width, PE_INFO_ROWS, pe_draw_info);
    if (!s_frame || !s_info) { pe_close(); return; }
    pe_screen_inside(s_frame, &bx, &by, &bw, &bh);
    pe_viewer_place(&s_viewer, bx, by, bw, bh, y);   /* full screen: under the title bar */
    pe_set_mode(0);
}

/* Once there's something to look at: an outfit owned, or a weapon imported (Aya's gun is always
 * listed). */
/* Source games register after this mod starts, and a scan can run at any time: look again when either
 * changed, but never under the open screen, whose rows are indexes into the list. */
static int pe_row_shown(void) {
    if (!s_screen.list && pe_ward_weapons_stale()) pe_ward_weapons_refresh();
    return pe_wardrobe_owned_count() > 0 || pe_ward_weapons_count() > 1;
}

/* The Equip Armor icon twice, the one behind up and right; the pair centred on the icon's spot. */
static void pe_icon(PeHookMainMenuIcon *icon) {
    const int armor = PE_MAIN_MENU_SPRITE + PE_ACTION_EQUIP_ARMOR;
    const int x = -(PE_ICON_SHIFT_X / 2), y = (PE_ICON_SHIFT_Y + 1) / 2;
    pe_icon_sprite(armor, x + PE_ICON_SHIFT_X, y - PE_ICON_SHIFT_Y);   /* the one behind */
    pe_icon_sprite(armor, x, y);
    icon->sprite = -1;
}

static const PeMainMenuRow s_row = { "Wardrobe", 0, pe_row_shown, pe_open, pe_icon };

/* Live state for test tools (pe_mod_state.h): the mode, group and item, and what the viewer
 * shows. Names are the English ones. Reads only. */
static void pe_menu_state(PeStateWriter *w, void *user) {
    const int i = pe_current();
    (void)user;
    pe_state_bool(w, "open", s_screen.list != NULL);
    pe_state_text(w, "mode", s_mode ? "weapons" : "outfits");
    pe_state_text(w, "group", s_category > 0 && s_category < s_groups ? s_group[s_category] : NULL);
    pe_state_int(w, "row", s_screen.list ? MenuWidget_GridCellIndex(s_screen.list) : -1);
    pe_state_int(w, "rows", s_members);
    pe_state_text(w, "item", i >= 0 ? pe_item_name(i) : NULL);
    pe_state_text(w, "gun_look", pe_ward_weapon_look(PE_IMP_WEAPON_GUN));
    pe_state_text(w, "melee_look", pe_ward_weapon_look(PE_IMP_WEAPON_MELEE));
    pe_viewer_state(w, "viewer", &s_viewer);
}

void pe_wardrobe_menu_register(const char *mod_id) {
    pe_viewer_init(&s_viewer, 3, 0x101828u);  /* Bestiary owns slot 2; tools use 0 and 1 */
    (void)pe_mod_state_provider("wardrobe_screen", pe_menu_state, NULL);
    pe_main_menu_add(&s_row, 30);
    pe_hook_add(PE_HOOK_HELP_TEXT, pe_on_help_text, NULL, PE_PRIORITY_LATE, mod_id);
    pe_hook_add(PE_HOOK_FRAME, pe_on_frame, NULL, PE_PRIORITY_NORMAL, mod_id);
}

#if PE_NATIVE_STATE_CPU_COMPONENTS
#include "pe_checkpoint_collection.h"
int pe_wardrobe_menu_checkpoint_walk(const unsigned char*in,unsigned char*out,int apply){(void)in;(void)out;if(s_screen.panel||s_screen.list)return 0;for(unsigned i=0;i<PE_SCREEN_EXTRA;i++)if(s_screen.extra[i])return 0;if(apply){memset(&s_screen,0,sizeof s_screen);memset(s_text,0,sizeof s_text);}return 1;}
#endif
