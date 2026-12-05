/* Wardrobe in Aya's menu: Bestiary-style owned outfit browser and an isolated model stage.
 * Cross only wears; this screen never purchases, unlocks or invokes a provider's gameplay loader.
 * Ownership, availability and deferred equipment changes remain in pe_wardrobe.c.
 * L2 / R2 switch to weapons on view (pe_wardrobe_weapons.c): Aya's gun and imported weapons, to
 * look at only (Cross does nothing there).
 */
#include <stdio.h>
#include <string.h>
#include "pe1_wardrobe_adapter.h"
#include "pe_gametext.h"
#include "pe_main_menu.h"
#include "pe_mod_host.h"
#include "pe_translate.h"
#include "pe_model_stage.h"
#include "pe1/draw_state.h"
#include "pe1/menu_draw_list.h"
#include "pe1/menu_sound.h"
#include "pe1/menu_widget.h"

#define PE_LIST_ROWS 6
#define PE_INFO_ROWS 3
#define PE_LIST_W 124
#define PE_GAP 4
#define PE_PICTURE 128
#define PE_GROUPS 258              /* one unique group per outfit, plus All outfits */
#define PE_MAX 257                 /* wardrobe registry's 256, plus story clothes; weapons' 256 */
#define PE_ICON_SHIFT_X 3
#define PE_ICON_SHIFT_Y 2
#define PE_L2 0x1u
#define PE_R2 0x2u
#define PE_L1 0x4u
#define PE_R1 0x8u
#define PE_LEFT 0x8000u
#define PE_RIGHT 0x2000u
#define PE_TRIANGLE 0x10u
#define PE_SQUARE 0x80u
#define PE_PRESS 0x20u
#define PE_REPEAT 0x20000u

static PeScreen s_screen;
static MenuWidgetNode *s_frame, *s_info;
static PeModelStage s_stage;
static u8 s_text[160];
static char s_note[96];
static const char *s_group[PE_GROUPS];
static int s_groups, s_category, s_member[PE_MAX], s_members, s_cursor[PE_GROUPS];
static int s_shown = -1, s_shown_mode, s_bank = -1, s_preview, s_paused;
static int s_mode;                 /* 0 outfits, 1 weapons */
static int s_tick, s_drawn_tick, s_note_tick = -1000;

/* Index zero is always the story outfit; all other indices come from the owned-only registry. */
static const PeCostume *pe_costume(int index) { return index > 0 ? pe_wardrobe_owned(index - 1) : NULL; }
static const char *pe_group_name(const PeCostume *c) { return c && c->group && *c->group ? c->group : "Aya's outfits"; }
static int pe_items(void) {
    const int n = s_mode ? pe_ward_weapons_count() : pe_wardrobe_owned_count() + 1;
    return n < PE_MAX ? n : PE_MAX;
}
static const char *pe_item_group(int i) { return s_mode ? pe_ward_weapon_group(i) : pe_group_name(pe_costume(i)); }
static const char *pe_item_name(int i) {
    const PeCostume *c = pe_costume(i);
    return s_mode ? pe_ward_weapon_name(i) : c ? c->name : "Aya's own clothes";
}
static int pe_current(void) {
    int row = s_screen.list ? MenuWidget_GridCellIndex(s_screen.list) : -1;
    return row >= 0 && row < s_members ? s_member[row] : -1;
}

/* The native font varies in width. Fit every line, including names supplied by other mods. */
/* Six names of at most 16 glyphs plus 72 info glyphs stay below 10 KB of native
 * text packets, reserving over 6 KB of the 16 KB menu arena for the stock chrome. */
static void pe_print(const char *line, int width, unsigned cap) {
    const char *translated = pe_l10n_ui(line);
    size_t n = 0;
    pe_tr_ascii(s_text, cap + 1, translated);
    while (n < sizeof s_text - 1 && s_text[n] != 0xFF) ++n;
    if (strlen(translated) > cap || Draw_MeasureTextWidth(s_text) > width) {
        while (n && (s_text[n] = 0xFF, Draw_MeasureTextWidth(s_text) > width)) --n;
        if (n >= 3) s_text[n - 3] = s_text[n - 2] = s_text[n - 1] = pe_glyph('.');
        while (n && Draw_MeasureTextWidth(s_text) > width) s_text[--n] = 0xFF;
    }
    Draw_PrintRawText(s_text);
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
    for (i = 0; i < pe_items(); ++i)
        if (!s_category || !strcmp(pe_item_group(i), s_group[s_category])) s_member[s_members++] = i;
}

static void pe_row(int row) {
    const PeCostume *c;
    if (row < 0 || row >= s_members) return;
    c = pe_costume(s_member[row]);
    if (!s_mode && pe_wardrobe_worn() == c) Draw_SetColor(0x408080);   /* worn outfit in the game's yellow */
    pe_print(pe_item_name(s_member[row]), s_screen.list->draw_state - 4, 16);
    Draw_SetColor(0x808080);
}

static void pe_update_model(void) {
    int index = pe_current(), bank = pe_wardrobe_story_bank();
    const PeCostume *c = pe_costume(index);
    s_drawn_tick = s_tick;
    if (pe_confirm_open()) { pe_stage_hide(&s_stage); s_shown = -1; return; }
    if (s_mode && (index != s_shown || s_shown_mode != s_mode)) {   /* a weapon: its own loader */
        PeModelSource src;
        s_shown = index; s_shown_mode = s_mode;
        s_preview = pe_ward_weapon_source(index, &src) && pe_stage_show(&s_stage, &src, 0);
        if (!s_preview) pe_stage_show(&s_stage, NULL, 0);
    } else if (!s_mode && (index != s_shown || bank != s_bank || s_shown_mode != s_mode)) {
        PeModelSource src = {0};
        s_shown = index; s_shown_mode = s_mode; s_bank = bank; s_preview = 0;
        src.kind = PE_MODEL_SKIN;
        src.map = (uint16_t)(c && c->bank >= 0 ? c->bank : bank);
        if (c && c->bank < 0) src.folder = c->bundle;
        /* A custom gameplay callback must never run while browsing. Its provider may not
         * have a standalone skin bundle, in which case keep the outfit wearable without a preview. */
        if (index >= 0 && (!c || c->bank >= 0))
            s_preview = pe_stage_show(&s_stage, &src, 0);
        else if (index >= 0 && c && !c->load && c->bundle && *c->bundle && pe_skin_preview_source(c->bundle, &src))
            s_preview = pe_stage_show(&s_stage, &src, 0);
        else pe_stage_show(&s_stage, NULL, 0);
    }
    pe_stage_pause(&s_stage, s_paused);
    pe_stage_draw(&s_stage);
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
    if (index < 0) return;
    /* Costumes are cosmetic. Combat styles are their own mod (pe_styles). */
    if (row == 0) line = pe_item_name(index);
    if (row == 1) line = s_mode ? pe_ward_weapon_note(index) : pe_wardrobe_worn() == c ? "Worn" : "X: Wear this outfit";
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

/* Outfits or weapons: the list starts over on the first group (outfits: on the one worn). */
static void pe_set_mode(int mode) {
    const PeCostume *worn = pe_wardrobe_worn();
    int row = 0, k;
    s_mode = mode;
    pe_build_groups(); s_category = 0; pe_build_members();
    memset(s_cursor, 0, sizeof s_cursor);
    for (k = 0; !mode && worn && k < pe_wardrobe_owned_count(); ++k) if (pe_wardrobe_owned(k) == worn) row = k + 1;
    pe_screen_rows(&s_screen, s_members ? s_members : 1, row);
}

static void pe_close(void) {
    pe_stage_fullscreen(&s_stage, 0);
    pe_stage_hide(&s_stage);
    pe_ward_weapons_release();
    pe_screen_close(&s_screen);
    s_frame = s_info = NULL;
    s_shown = -1;
}

static int pe_input(MenuWidgetNode *panel, unsigned int buttons) {
    const int index = pe_current();
    const PeCostume *c = pe_costume(index);
    if (panel != s_screen.panel) return 0;
    if (s_stage.fullscreen && (buttons & (PE_MENU_CIRCLE | PE_MENU_CROSS | PE_TRIANGLE))) {
        pe_stage_fullscreen(&s_stage, 0); Menu_PlayCancelSound(); return 1;
    }
    if (buttons & PE_MENU_CIRCLE) { pe_close(); Menu_PlayCancelSound(); return 1; }

    if (buttons & PE_PRESS) return 1;
    if (buttons & (PE_L2 | PE_R2)) { pe_set_mode(!s_mode); Menu_PlayMoveSound(); return 1; }
    if (buttons & PE_MENU_CROSS) {
        if (s_mode || index < 0 || (index > 0 && !c) || pe_wardrobe_worn() == c) { Menu_PlayErrorSound(); return 1; }
        pe_wardrobe_wear_later(c);
        snprintf(s_note, sizeof s_note, pe_l10n_ui("%s when you close the menu"), c ? pe_l10n_ui("Wearing it") : pe_l10n_ui("Back to her own clothes"));
        s_note_tick = s_tick;
        Menu_PlayConfirmSound(); return 1;
    }
    if (buttons & PE_TRIANGLE) {
        if (!s_preview || index != s_shown) { Menu_PlayErrorSound(); return 1; }
        pe_stage_fullscreen(&s_stage, 1); Menu_PlayConfirmSound(); return 1;
    }
    if (buttons & (PE_L1 | PE_R1)) {
        pe_set_group(s_category + ((buttons & PE_R1) ? 1 : -1)); Menu_PlayMoveSound(); return 1;
    }
    if (buttons & (PE_LEFT | PE_RIGHT)) { pe_stage_turn(&s_stage, (buttons & PE_RIGHT) ? 96 : -96); return 1; }
    if ((buttons & PE_SQUARE) && !(buttons & PE_REPEAT)) { s_paused = !s_paused; Menu_PlayMoveSound(); return 1; }
    return 0;
}

static int pe_on_help_text(void *ctx, void *user) {
    char line[160];
    size_t n;
    (void)user;
    if (!s_screen.list || MenuWidget_GetCurrentNode() != s_screen.list) return 0;
    if (s_tick - s_note_tick < 150) snprintf(line, sizeof line, "%s", s_note);
    else if ((s_tick / 150) % 3 == 1) snprintf(line, sizeof line, "%s", pe_l10n_ui("L1 R1: Group   Left Right: Turn"));
    else if ((s_tick / 150) % 3 == 2)
        snprintf(line, sizeof line, "%s", pe_l10n_ui(s_mode ? "L2 R2: Outfits   Square: Pause" : "L2 R2: Weapons   X: Wear"));
    else if (s_mode) snprintf(line, sizeof line, pe_l10n_ui("%s   %d weapons"), pe_l10n_ui(s_group[s_category]), s_members);
    else snprintf(line, sizeof line, pe_l10n_ui("%s   %d outfits   X: Wear"), pe_l10n_ui(s_group[s_category]), s_members);
    pe_tr_ascii(s_text, sizeof s_text, line);
    n = 0;
    while (n < sizeof s_text - 1 && s_text[n] != 0xFF) ++n;
    while (n && Draw_MeasureTextWidth(s_text) > 278) s_text[--n] = 0xFF;
    *(u8 **)ctx = s_text;
    return 0;
}

static int pe_on_frame(void *ctx, void *user) {
    (void)ctx; (void)user; ++s_tick;
    if (s_shown >= 0 && s_tick - s_drawn_tick > 2) { pe_stage_hide(&s_stage); s_shown = -1; }
    return 0;
}

static void pe_open(MenuWidgetNode *main_list) {
    const MenuWidgetSimpleDescriptor *d = MenuWidget_LookupSimpleDescriptor(1);
    const int x = d && d->x > 0 ? d->x : 28, y = d && d->y > 0 ? d->y : 24;
    const int width = d && d->width > 0 ? d->width : 252;
    int ix, iy, iw, ih, bx, by, bw, bh;
    pe_ward_weapons_refresh();
    s_mode = 0; pe_build_groups(); s_category = 0; pe_build_members();
    s_note_tick = -1000; s_shown = -1; s_preview = s_paused = 0;
    pe_stage_fullscreen(&s_stage, 0);
    pe_screen_open(&s_screen, main_list, x, y, PE_LIST_W, PE_LIST_ROWS, pe_draw_list, pe_input);
    s_screen.list->update = pe_screen_preview_input;
    s_frame = pe_screen_panel(&s_screen, x + PE_LIST_W + PE_GAP, y, width - PE_LIST_W - PE_GAP, PE_LIST_ROWS, pe_draw_preview);
    pe_screen_inside(s_screen.list, &ix, &iy, &iw, &ih);
    s_info = pe_screen_panel(&s_screen, x, iy + ih + 3 * PE_GAP, width, PE_INFO_ROWS, pe_draw_info);
    if (!s_frame || !s_info) { pe_close(); return; }
    pe_screen_inside(s_frame, &bx, &by, &bw, &bh);
    if (bw > PE_PICTURE) bx += (bw - PE_PICTURE) / 2, bw = PE_PICTURE;
    if (bh > PE_PICTURE) by += (bh - PE_PICTURE) / 2, bh = PE_PICTURE;
    pe_stage_place(&s_stage, bx, by, bw, bh);
    pe_set_mode(0);
}

/* Once there's something to look at: an outfit owned, or a weapon imported (Aya's gun is always
 * listed). */
static int pe_row_shown(void) { return pe_wardrobe_owned_count() > 0 || pe_ward_weapons_count() > 1; }

/* The Equip Armor icon twice, the one behind up and right; the pair centred on the icon's spot. */
static void pe_icon(PeHookMainMenuIcon *icon) {
    const int armor = PE_MAIN_MENU_SPRITE + PE_ACTION_EQUIP_ARMOR;
    const int x = -(PE_ICON_SHIFT_X / 2), y = (PE_ICON_SHIFT_Y + 1) / 2;
    pe_icon_sprite(armor, x + PE_ICON_SHIFT_X, y - PE_ICON_SHIFT_Y);   /* the one behind */
    pe_icon_sprite(armor, x, y);
    icon->sprite = -1;
}

static const PeMainMenuRow s_row = { "Wardrobe", 0, pe_row_shown, pe_open, pe_icon };

void pe_wardrobe_menu_register(const char *mod_id) {
    pe_stage_init(&s_stage, 3, 0x101828u);  /* Bestiary owns slot 2; tools use 0 and 1 */
    pe_ward_weapons_refresh();               /* whether there's a weapon to show the row for */
    pe_main_menu_add(&s_row, 30);
    pe_hook_add(PE_HOOK_HELP_TEXT, pe_on_help_text, NULL, PE_PRIORITY_LATE, mod_id);
    pe_hook_add(PE_HOOK_FRAME, pe_on_frame, NULL, PE_PRIORITY_NORMAL, mod_id);
}

#if PE_NATIVE_STATE_CPU_COMPONENTS
#include "pe_checkpoint_collection.h"
int pe_wardrobe_menu_checkpoint_walk(const unsigned char*in,unsigned char*out,int apply){(void)in;(void)out;if(s_screen.panel||s_screen.list)return 0;for(unsigned i=0;i<PE_SCREEN_EXTRA;i++)if(s_screen.extra[i])return 0;if(apply){memset(&s_screen,0,sizeof s_screen);memset(s_text,0,sizeof s_text);s_note[0]=0;}return 1;}
#endif
