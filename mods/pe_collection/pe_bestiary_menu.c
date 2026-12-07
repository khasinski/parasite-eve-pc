/*
 * The Bestiary in Aya's own menu (bridge findings pe-bestiary-viewer-plan-2026-10-26.md, phase 3):
 * a "Bestiary" row after the game's rows (host extra rows, pe_main_menu.h), shown once a creature is
 * met, opens a screen built from the game's own widgets:
 *
 *   left   the area's creatures (L1 / R1 change area); unmet ones are "???"
 *   right  a game panel whose inside is the creature's model (image presenter, pe_present.h),
 *          turning slowly with its idle animation; Left / Right turn it by hand
 *   below  what is known, by tier: basics, weaknesses, loot; a locked tier says how to unlock it
 *
 * Unmet creatures (decisions, plan section 9): in an area the player has reached, a black silhouette;
 * in areas not reached, and bosses, nothing (their shapes are reveals). The model on show is a host
 * viewer (pe_viewer.h), with its standard buttons: Left / Right turn (smoothly while held), Square
 * pauses, Start faces it front again, Triangle shows it full screen (Triangle, Cross or Circle back).
 * Select shows the next form (parts, phases), L2 / R2 scroll the details in the box and step through
 * the creature's animations full screen, Circle goes back. Full screen takes every button, keeps
 * Up / Down and L1 / R1 browsing (an area change lands on a creature with a picture), and names in the
 * title bar what changed.
 *
 * Cross buys the next tier of a met creature with Junk, after the game's Yes / No (pe_confirm).
 * NEW: a creature with tiers not looked at yet is listed in the game's yellow; looking at it for a
 * moment clears that, and its new tiers stay yellow in the info panel while it is selected. The
 * title bar takes turns showing the area's count and the controls. F1 Debug/Collection has the
 * testing tools (a creature's tiers, kills, NEW marks, resets).
 */
#include <stdio.h>
#include <string.h>

#include "pe_collection.h"
#include "pe_gametext.h"
#include "pe_main_menu.h"
#include "pe_mod_host.h"
#include "pe_translate.h"
#include "pe_viewer.h"
#include "pe1/draw_state.h"
#include "pe1/menu_draw_list.h"
#include "pe1/menu_sound.h"
#include "pe1/menu_widget.h"
#include "pe1/pad_state.h"

#define PE_MAX            512
#define PE_AREAS          32
#define PE_LIST_ROWS      6       /* with the info panel's 4 rows, the screen's 224 lines */
#define PE_INFO_ROWS      4
#define PE_LIST_W         124     /* the creature list; the model's frame takes the rest */
#define PE_GAP            4
#define PE_SLOT           2       /* presenter slot (the viewer test uses 0 and 1) */
#define PE_BOX_RGB        0x101828u
#define PE_MENU_L1        0x4u
#define PE_MENU_R1        0x8u
#define PE_MENU_L2        0x1u
#define PE_MENU_R2        0x2u
#define PE_MENU_TRIANGLE  0x10u
#define PE_MENU_SELECT    0x100u
#define PE_MENU_PRESS     0x20u           /* Cross down (PE_MENU_CROSS comes on its release) */
#define PE_COLOR_NEW      0x408080        /* the game's yellow (a better stat) */
#define PE_COLOR_TEXT     0x808080
#define PE_LOOK_TICKS     30              /* selected this long: looked at, no longer NEW */
#define PE_HELP_TICKS     150             /* each title-bar page */
#define PE_SAID_TICKS     150             /* a purchase's result stays in the title bar */

static PeScreen s_screen;
static MenuWidgetNode *s_frame, *s_info;
static u8 s_text[2048];
/* Wrapped lines reference complete encoded glyphs, including language-pack tokens. */
typedef struct { unsigned short source, start, length, tier; } PeInfoLine;
static u8 s_info_text[PE_INFO_ROWS][2048];
static PeInfoLine s_info_lines[256];
static int s_info_count, s_info_top, s_info_creature = -1;
static unsigned s_info_state;

/* areas: the sections creatures register under, in order */
static const char *s_area_name[PE_AREAS];
static int s_areas, s_area, s_member[PE_MAX], s_members;
static int s_cursor[PE_AREAS];                      /* remembered per area */

/* the model on show */
static PeViewer s_viewer;
static int s_shown = -1, s_shown_form = -1, s_shown_mode = -1, s_form;
static int s_tick;
static int s_announced = -1;                        /* full screen: a creature already named in the title bar */

/* NEW marks and buying */
static unsigned s_fresh;                            /* the selected creature's NEW tiers when reached */
static int s_look_tick, s_looked;
static int s_buying = -1;                           /* the creature the Yes / No is about */
static int s_said_tick = -1000;
static char s_said[96];

static const PeBestiaryApi *pe_b(void) { return &g_pe_bestiary_api; }

static int pe_area_of(const PeCreatureInfo *c) {
    int a;
    for (a = 0; a < s_areas; ++a) if (strcmp(s_area_name[a], c->section ? c->section : "") == 0) return a;
    return -1;
}

static void pe_build_areas(void) {
    const PeCreatureInfo *c;
    int h;
    s_areas = 0;
    for (h = 0; h < PE_MAX && (c = pe_b()->info(h)); ++h)
        if (pe_area_of(c) < 0 && s_areas < PE_AREAS) s_area_name[s_areas++] = c->section ? c->section : "";
}

static void pe_build_members(void) {
    const PeCreatureInfo *c;
    int h;
    s_members = 0;
    for (h = 0; h < PE_MAX && (c = pe_b()->info(h)); ++h)
        if (pe_area_of(c) == s_area) s_member[s_members++] = h;
}

static int pe_met(int h) { return (pe_b()->state(h) & PE_BESTIARY_MET) != 0; }

/* An area is reached once a creature in it, or (story areas) in a later story area, is met. */
static int pe_reached(int area) {
    const PeCreatureInfo *c, *first = NULL;
    int h;
    for (h = 0; h < PE_MAX && (c = pe_b()->info(h)); ++h) {
        if (pe_area_of(c) == area && !first) first = c;
        if (pe_met(h) && (pe_area_of(c) == area || (pe_area_of(c) > area && first && !c->ex && !first->ex))) return 1;
    }
    return 0;
}

/* 0 nothing shown, 1 silhouette, 2 the model */
static int pe_view_mode(int h) {
    const PeCreatureInfo *c = pe_b()->info(h);
    if (!c) return 0;
    if (pe_met(h)) return 2;
    return !c->boss && pe_reached(s_area) ? 1 : 0;
}

static int pe_current(void) {
    const int row = s_screen.list ? MenuWidget_GridCellIndex(s_screen.list) : 0;
    return row >= 0 && row < s_members ? s_member[row] : -1;
}

static const char *pe_name(int h) {
    const PeCreatureInfo *c = h >= 0 ? pe_b()->info(h) : NULL;
    return c && pe_met(h) ? pe_l10n_ui(c->name) : "???";
}

/* Full screen, an area change: the remembered creature if it has a picture, else the area's first
 * that has one; -1 if none has. (pe_view_mode reads s_area: call with the area already chosen.) */
static int pe_showable_row(int remembered) {
    int i;
    if (remembered >= 0 && remembered < s_members && pe_view_mode(s_member[remembered])) return remembered;
    for (i = 0; i < s_members; ++i) if (pe_view_mode(s_member[i])) return i;
    return -1;
}

/* ---- the list ---- */
static int pe_list_text(int h) {
    unsigned pos = 0, glyphs = 0;
    pe_tr_ascii(s_text, sizeof s_text, pe_name(h));
    while (s_text[pos] != G_END) {
        const unsigned next = pos + (Pe_ExtendedGlyph(s_text + pos, NULL) ? 4u : 1u);
        const u8 saved = s_text[next];
        s_text[next] = G_END;
        if (Draw_MeasureTextWidth(s_text) > s_screen.list->draw_state - 4) break;
        s_text[next] = saved;
        pos = next; ++glyphs;
    }
    s_text[pos] = G_END;
    return glyphs;
}

static void pe_row(int row) {
    const int h = row >= 0 && row < s_members ? s_member[row] : -1;
    const PeCreatureInfo *c = h >= 0 ? pe_b()->info(h) : NULL;
    if (!c) return;
    if (!pe_met(h)) Draw_SetTextDimmed(1);
    else if (pe_bestiary_new(h)) Draw_SetColor(PE_COLOR_NEW);
    pe_list_text(h);
    Draw_PrintRawText(s_text);
    Draw_SetTextDimmed(0);
    Draw_SetColor(PE_COLOR_TEXT);
}

/* The selection's NEW tiers are kept while it stays selected; after a moment it counts as looked at. */
static void pe_update_new(int h, int changed) {
    if (changed) {
        s_fresh = h >= 0 ? pe_bestiary_new(h) : 0;
        s_look_tick = s_tick;
        s_looked = 0;
    }
    if (h >= 0 && !s_looked && s_tick - s_look_tick >= PE_LOOK_TICKS) {
        s_looked = 1;
        if (pe_bestiary_new(h)) pe_bestiary_seen(h);
    }
}

/* ---- the model ---- */
static void pe_update_model(void) {
    const int h = pe_current(), mode = h >= 0 ? pe_view_mode(h) : 0;
    pe_viewer_drawn(&s_viewer);
    pe_update_new(h, h != s_shown);
    if (pe_confirm_open()) {                        /* the Yes / No sits where the model would paste over it */
        pe_viewer_hide(&s_viewer);
        s_shown_mode = -1;                          /* shown again once it closes */
        return;
    }
    if (h != s_shown || s_form != s_shown_form || mode != s_shown_mode) {
        PeModelSource src;
        if (h != s_shown) {
            s_form = 0;
            if (s_viewer.stage.fullscreen && s_shown >= 0 && h != s_announced) pe_viewer_note(&s_viewer, pe_name(h));   /* browsed */
            s_announced = -1;
        }
        s_shown = h;
        s_shown_form = s_form;
        s_shown_mode = mode;
        pe_viewer_show(&s_viewer, mode && pe_b()->model(h, s_form, &src) ? &src : NULL, mode == 1);
    }
    pe_viewer_draw(&s_viewer);
}

static void pe_draw_list(MenuWidgetNode *node) {
    MenuWidget_DrawList(node, pe_row);
    pe_update_model();                              /* once a menu frame */
}

/* ---- the info panel: what is known, by tier ---- */
static void pe_elements(char *out, size_t size, unsigned bits) {
    static const char *const names[5] = {"heat", "frost", "cyanide", "acid", "tranq"};
    int i, n = 0;
    out[0] = 0;
    for (i = 0; i < 5; ++i) {
        if (!(bits & (1u << i)) || (size_t)n >= size) continue;
        int added = snprintf(out+n,size-(size_t)n,"%s%s",n?", ":"",pe_l10n_ui(names[i]));
        if (added<0 || (size_t)added>=size-(size_t)n) break;
        n += added;
    }
    if (!n) snprintf(out, size, "%s", pe_l10n_ui("none"));
}

static void pe_info_source(int row, char *line, size_t size) {
    const int h = pe_current();
    const PeCreatureInfo *c = h >= 0 ? pe_b()->info(h) : NULL;
    const PeBestiaryNotes *n = (h >= 0 && pe_b()->notes) ? pe_b()->notes(h) : NULL;
    const unsigned state = h >= 0 ? pe_b()->state(h) : 0;
    char a[128], b[128];
    if (!c) return;
    line[0] = 0;
    if (n) {
        if (!(state & PE_BESTIARY_MET)) {
            if (row == 0) snprintf(line, size, "???");
            if (row == 1) snprintf(line, size, "%s", pe_l10n_ui("Not observed yet: encounter this mutation in EX or Chrysler combat"));
        } else if (row == 0 && n->header) {
            snprintf(line, size, "%s", pe_l10n_ui(n->header));
        } else if (row == 1 && n->tell) {
            snprintf(line, size, "%s", pe_l10n_ui(n->tell));
        } else if (row == 2 && n->behavior) {
            snprintf(line, size, "%s", pe_l10n_ui(n->behavior));
        } else if (row == 3 && n->counterplay) {
            snprintf(line, size, "%s", pe_l10n_ui(n->counterplay));
        }
        return;
    }
    if (!(state & PE_BESTIARY_MET)) {
        if (row == 0) snprintf(line, size, "???");
        if (row == 1) snprintf(line, size, "%s", c->boss ? pe_l10n_ui("Not met yet") : pe_l10n_ui("Not met yet: defeat one to learn about it"));
    } else if (row == 0) {
        snprintf(line, size, pe_l10n_ui("%s  HP %u  Def %u  Kills %u"), pe_l10n_ui(c->name), c->hp, c->defense, pe_b()->kills(h));
    } else if (row == 1) {
        if (state & PE_BESTIARY_WEAK) {
            pe_elements(a, sizeof a, c->weak);
            pe_elements(b, sizeof b, c->strong);
            snprintf(line, size, pe_l10n_ui("Weak: %s   Strong: %s"), a, b);
        } else {
            snprintf(line, size, pe_l10n_ui("Weaknesses: Scan, %s or %u Junk"), c->boss ? pe_l10n_ui("defeat") : pe_l10n_ui("5 kills"), c->price_weak);
        }
    } else if (row == 2) {
        if (state & PE_BESTIARY_LOOT) snprintf(line, size, pe_l10n_ui("Drop: %s"), c->drop ? pe_l10n_ui(c->drop) : "-");
        else if (c->boss) snprintf(line, size, pe_l10n_ui("Loot: %u Junk"), c->price_loot);
        else snprintf(line, size, pe_l10n_ui("Loot: 15 kills or %u Junk"), c->price_loot);
    } else if (row == 3 && (state & PE_BESTIARY_LOOT)) {
        snprintf(line, size, pe_l10n_ui("Steal: %s"), c->steal ? pe_l10n_ui(c->steal) : "-");
    }
}

/* Wrap to the native widget's actual pixel width; fullscreen still uses the game's
 * 320-pixel coordinate space. Never split a four-byte translated glyph. */
static void pe_build_info(void) {
    const int h = pe_current();
    const unsigned state = h >= 0 ? pe_b()->state(h) : 0;
    const int width = s_info ? s_info->draw_state - 4 : 1;
    char line[512];
    /* Keep 6 KB of the native 16 KB packet arena for frames, title and side rail.
     * Dense text must wrap before exhausting it, even with a narrow font. */
    int list_glyphs = 0;
    if (s_screen.list) {
        for (int i = 0; i < s_screen.list->visible_rows; ++i) {
            const int row = s_screen.list->scroll_y + i;
            if (row < s_members) list_glyphs += pe_list_text(s_member[row]);
        }
    }
    int max_glyphs = (0x2800 / (int)sizeof(RenderTexturedQuad) - list_glyphs) / PE_INFO_ROWS;
    if (max_glyphs < 1) max_glyphs = 1;
    if (h != s_info_creature || state != s_info_state) s_info_top = 0;
    s_info_creature = h;
    s_info_state = state;
    s_info_count = 0;
    for (int row = 0; row < PE_INFO_ROWS; ++row) {
        u8 *text = s_info_text[row];
        unsigned begin = 0;
        line[0] = 0;
        pe_info_source(row, line, sizeof line);
        pe_tr_ascii(text, sizeof s_info_text[row], line);
        while (text[begin] != G_END && s_info_count < 256) {
            unsigned pos = begin, fit = begin, space = begin;
            int glyphs = 0;
            while (text[pos] != G_END) {
                const unsigned bytes = Pe_ExtendedGlyph(text + pos, NULL) ? 4u : 1u;
                const unsigned next = pos + bytes;
                const u8 saved = text[next];
                int measured;
                text[next] = G_END;
                measured = Draw_MeasureTextWidth(text + begin);
                text[next] = saved;
                /* A space that overflows still ends the line: break there, not at the
                 * previous space, so the word before it stays on this line. */
                if (text[pos] == 0x0F) space = pos;
                if ((measured > width || glyphs >= max_glyphs) && fit > begin) break;
                fit = next;
                ++glyphs;
                pos = next;
            }
            unsigned stop = text[pos] != G_END && space > begin ? space : fit;
            PeInfoLine *out = &s_info_lines[s_info_count++];
            out->source = row; out->start = begin; out->length = stop - begin;
            out->tier = row == 0 ? PE_BESTIARY_MET : row == 1 ? PE_BESTIARY_WEAK : PE_BESTIARY_LOOT;
            begin = stop;
            while (text[begin] == 0x0F) ++begin;
        }
    }
    const int max_top = s_info_count > PE_INFO_ROWS ? s_info_count - PE_INFO_ROWS : 0;
    if (s_info_top > max_top) s_info_top = max_top;
}

static void pe_info_row(int row) {
    const int index = s_info_top + row;
    if (index >= s_info_count) return;
    const PeInfoLine *line = &s_info_lines[index];
    memcpy(s_text, s_info_text[line->source] + line->start, line->length);
    s_text[line->length] = G_END;
    Draw_SetTextDimmed((s_info_state & PE_BESTIARY_MET) && !(s_info_state & line->tier));
    if ((s_info_state & PE_BESTIARY_MET) && (s_fresh & line->tier)) Draw_SetColor(PE_COLOR_NEW);
    Draw_PrintRawText(s_text);
    Draw_SetTextDimmed(0);
    Draw_SetColor(PE_COLOR_TEXT);
}

static void pe_draw_info(MenuWidgetNode *node) {
    pe_build_info();
    MenuWidget_DrawList(node, pe_info_row);
}

/* ---- input ---- */
static void pe_set_area(int area) {
    if (s_screen.list) s_cursor[s_area] = MenuWidget_GridCellIndex(s_screen.list);
    s_area = (area % s_areas + s_areas) % s_areas;
    pe_build_members();
    pe_screen_rows(&s_screen, s_members ? s_members : 1, s_cursor[s_area]);
}

/* Full screen, L1 / R1: the next area (in that direction) with a creature to show, landing on it, so
 * the picture never goes empty; named in the title bar. 0 if no other area has one. */
static int pe_step_area_showable(int step) {
    const int from = s_area;
    int k, row;
    for (k = 1; k < s_areas; ++k) {
        s_area = ((from + step * k) % s_areas + s_areas) % s_areas;
        pe_build_members();
        if ((row = pe_showable_row(s_cursor[s_area])) >= 0) {
            const int to = s_area;
            s_area = from;
            pe_build_members();
            pe_set_area(to);
            char line[96];
            if (!s_members) return 0;                     /* the list came out empty after all */
            if (row >= s_members) row = 0;
            pe_screen_rows(&s_screen, s_members, row);
            s_announced = s_member[row];
            snprintf(line, sizeof line, "%s   %s", pe_l10n_ui(s_area_name[s_area]), pe_name(s_announced));
            pe_viewer_note(&s_viewer, line);
            return 1;
        }
    }
    s_area = from;
    pe_build_members();
    return 0;
}

static void pe_close(void) {
    pe_viewer_hide(&s_viewer);
    s_cursor[s_area] = MenuWidget_GridCellIndex(s_screen.list);
    pe_screen_close(&s_screen);
    s_frame = s_info = NULL;
    s_shown = -1;
}

static void pe_say(const char *text) {
    snprintf(s_said, sizeof s_said, "%s", text);
    s_said_tick = s_tick;
}

/* The Yes / No's answer: Yes spends the Junk. */
static void pe_buy_answer(int yes) {
    const int h = s_buying;
    unsigned bit;
    char msg[96];
    s_buying = -1;
    if (!yes || h < 0) return;
    (void)pe_bestiary_next_price(h, &bit);
    if (pe_bestiary_buy(h)) {
        if (h == pe_current()) s_fresh |= bit;
        snprintf(msg, sizeof msg, pe_l10n_ui("Learned its %s   Junk %u"), bit == PE_BESTIARY_WEAK ? pe_l10n_ui("weaknesses") : pe_l10n_ui("loot"), pe_col_junk());
        pe_say(msg);
    } else {
        pe_say(pe_col_last_said());
        Menu_PlayErrorSound();
    }
}

/* Cross: the next tier, if it can be bought now, after a Yes / No. */
static void pe_buy(int h) {
    char msg[96];
    unsigned bit = 0, price;
    if (h < 0 || !pe_met(h)) { pe_say("Meet it first"); Menu_PlayErrorSound(); return; }
    price = pe_bestiary_next_price(h, &bit);
    if (!bit) { pe_say("Everything about it is known"); Menu_PlayErrorSound(); return; }
    if (!pe_col_junk_ready(msg, sizeof msg)) { pe_say(msg); Menu_PlayErrorSound(); return; }
    if (pe_col_junk() < price) {
        snprintf(msg, sizeof msg, pe_l10n_ui("Need %u Junk (have %u)"), price, pe_col_junk());
        pe_say(msg);
        Menu_PlayErrorSound();
        return;
    }
    snprintf(msg, sizeof msg, pe_l10n_ui("Learn its %s for %u Junk?"), bit == PE_BESTIARY_WEAK ? pe_l10n_ui("weaknesses") : pe_l10n_ui("loot"), price);
    s_buying = h;
    pe_confirm(msg, 1, pe_buy_answer);
    Menu_PlayConfirmSound();
}

static int pe_input(MenuWidgetNode *panel, unsigned int buttons) {
    const int h = pe_current();
    if (panel != s_screen.panel) return 0;
    if (pe_viewer_input_fullscreen(&s_viewer, buttons)) return 1;
    if (buttons & PE_MENU_CIRCLE) { pe_close(); Menu_PlayCancelSound(); return 1; }
    if (!s_viewer.stage.fullscreen && (buttons & (PE_MENU_L2 | PE_MENU_R2))) {   /* full screen: animation */
        pe_build_info();
        const int max_top = s_info_count > PE_INFO_ROWS ? s_info_count - PE_INFO_ROWS : 0;
        const int next = s_info_top + ((buttons & PE_MENU_R2) ? 1 : -1);
        if (next >= 0 && next <= max_top) { s_info_top = next; Menu_PlayMoveSound(); }
        return 1;
    }
    if (buttons & PE_MENU_PRESS) return 1;          /* Cross down: acted on at its release */
    if (buttons & PE_MENU_CROSS) { pe_buy(h); return 1; }
    if (buttons & (PE_MENU_L1 | PE_MENU_R1)) {
        const int step = (buttons & PE_MENU_R1) ? 1 : -1;
        if (!s_viewer.stage.fullscreen) pe_set_area(s_area + step);
        else if (!pe_step_area_showable(step)) { Menu_PlayErrorSound(); return 1; }
        Menu_PlayMoveSound();
        return 1;
    }
    if (buttons & PE_MENU_SELECT) {
        char line[48];
        if (h >= 0 && pe_view_mode(h) && pe_b()->model(h, s_form + 1, NULL)) ++s_form;
        else if (s_form) s_form = 0;
        else { Menu_PlayErrorSound(); return 1; }
        snprintf(line, sizeof line, "%s %d", pe_l10n_ui("Form"), s_form + 1);
        pe_viewer_note(&s_viewer, line);
        Menu_PlayMoveSound();
        return 1;
    }
    /* Triangle full screen (a creature with a model), Left / Right, L2 / R2 (full screen), Square, Start */
    if (pe_viewer_input(&s_viewer, buttons, h >= 0 && pe_view_mode(h))) return 1;
    if (buttons & ~PE_VIEWER_REPEAT) pe_log("bestiary", "screen buttons=0x%X (unhandled)", buttons);
    return 0;
}

/* ---- the title bar: a purchase just made or refused; else, in turn, the area's count and the controls ---- */
static int pe_on_help_text(void *ctx, void *user) {
    u8 **text = (u8 **)ctx;
    char line[96];
    int i, met = 0;
    (void)user;
    if (!s_screen.list || MenuWidget_GetCurrentNode() != s_screen.list) return 0;
    if (s_tick - s_said_tick < PE_SAID_TICKS) {
        snprintf(line, sizeof line, "%s", s_said);
    } else if (pe_viewer_note_text(&s_viewer)) {
        snprintf(line, sizeof line, "%s", pe_viewer_note_text(&s_viewer));
    } else {
        /* In turn: what's on show (box: the area's count; full screen: the creature), browsing, the
         * viewer's pages, this screen's own, and in the box the Info page when the details scroll. */
        const int full = s_viewer.stage.fullscreen, viewer = pe_viewer_help_pages(&s_viewer, 0);
        int info, page;
        pe_build_info();
        info = !full && s_info_count > PE_INFO_ROWS ? s_info_count - PE_INFO_ROWS + 1 : 1;
        page = (s_tick / PE_HELP_TICKS) % (3 + viewer + (info > 1));
        if (page == 0 && full) {
            snprintf(line, sizeof line, "%s", pe_name(pe_current()));
        } else if (page == 0) {
            for (i = 0; i < s_members; ++i) met += pe_met(s_member[i]);
            snprintf(line, sizeof line, pe_l10n_ui("%s   %d / %d   Junk %u"), s_areas ? pe_l10n_ui(s_area_name[s_area]) : "", met, s_members, pe_col_junk());
        } else if (page == 1) {
            snprintf(line, sizeof line, "%s", pe_l10n_ui("Up Down: Pick   L1 R1: Area"));
        } else if (page < 2 + viewer) {
            pe_viewer_help(&s_viewer, 0, page - 2, line, sizeof line);
        } else if (page == 2 + viewer) {
            snprintf(line, sizeof line, "%s", pe_l10n_ui(full ? "Select: Form" : "X: Buy   Select: Form"));
        } else {
            snprintf(line, sizeof line, pe_l10n_ui("L2 R2: Info   %u / %u"), (unsigned)s_info_top + 1, (unsigned)info);
        }
    }
    *text = pe_viewer_fit(pe_tr_ascii(s_text, sizeof s_text, line), sizeof s_text, PE_VIEWER_TITLE_WIDTH);
    return 0;
}

/* The screen's model stays only while the screen draws (a battle or a closed menu stops it). */
static int pe_on_frame(void *ctx, void *user) {
    (void)ctx;
    (void)user;
    ++s_tick;
    if (pe_viewer_frame(&s_viewer, s_shown >= 0)) s_shown = -1;
    return 0;
}

static void pe_open(MenuWidgetNode *main_list) {
    /* The game's screen area (Aya's inventory panel, right of the menu's icon rail, under the title
     * bar), widened to the right edge of the status screen's right-hand panel (28..308 on both the
     * USA and Japanese discs) so the details get room without covering the rail. */
    const MenuWidgetSimpleDescriptor *d = MenuWidget_LookupSimpleDescriptor(1);
    const MenuWidgetSimpleDescriptor *r = MenuWidget_LookupSimpleDescriptor(7);
    const int x = d && d->x > 0 ? d->x : 28, y = d && d->y > 0 ? d->y : 24, base = d && d->width > 0 ? d->width : 252;
    const int right = r && r->x > 0 && r->width > 0 ? r->x + r->width : 308;
    const int width = right - x > base ? right - x : base;
    int ix, iy, iw, ih, bx, by, bw, bh;
    pe_build_areas();
    if (!s_areas) return;
    if (s_area >= s_areas) s_area = 0;
    pe_screen_open(&s_screen, main_list, x, y, PE_LIST_W, PE_LIST_ROWS, pe_draw_list, pe_input);
    s_screen.list->update = pe_screen_preview_input;
    s_frame = pe_screen_panel(&s_screen, x + PE_LIST_W + PE_GAP, y, width - PE_LIST_W - PE_GAP, PE_LIST_ROWS, NULL);
    pe_screen_inside(s_screen.list, &ix, &iy, &iw, &ih);
    s_info = pe_screen_panel(&s_screen, x, iy + ih + 3 * PE_GAP, width, PE_INFO_ROWS, pe_draw_info);
    pe_screen_inside(s_frame, &bx, &by, &bw, &bh);
    pe_viewer_place(&s_viewer, bx, by, bw, bh, y);   /* full screen: under the title bar */
    pe_log("bestiary", "screen: list %d,%d %dx%d  model box %d,%d %dx%d", ix, iy, iw, ih,
           s_viewer.stage.x, s_viewer.stage.y, s_viewer.stage.w, s_viewer.stage.h);
    s_shown = -1;
    s_info_creature = -1;
    s_info_top = 0;
    pe_build_members();
    pe_screen_rows(&s_screen, s_members ? s_members : 1, s_cursor[s_area]);
}

/* Shown once a creature is met. */
static int pe_row_shown(void) {
    int h;
    for (h = 0; h < PE_MAX && pe_b()->info(h); ++h) if (pe_met(h)) return 1;
    return 0;
}

/* The row's icon: the "B" of the menu's own BP icon (its texels at 2,1, 6 x 8), drawn 9 x 12 (one
 * and a half times) and centred in the icon's spot. */
#define PE_B_U 2
#define PE_B_V 1
#define PE_B_W 6
#define PE_B_H 8
#define PE_B_DRAW_W 9
#define PE_B_DRAW_H 12
static void pe_icon(PeHookMainMenuIcon *icon) {
    pe_icon_part(PE_MAIN_MENU_SPRITE + PE_ACTION_BONUS_POINTS, PE_B_U, PE_B_V, PE_B_W, PE_B_H,
                 (PE_ICON_SIZE - PE_B_DRAW_W) / 2, (PE_ICON_SIZE - PE_B_DRAW_H) / 2, PE_B_DRAW_W, PE_B_DRAW_H);
    icon->sprite = -1;
}

static const PeMainMenuRow s_row = { "Bestiary", 0, pe_row_shown, pe_open, pe_icon };

/* Live state for test tools (pe_mod_state.h): where the screen is and what the viewer shows.
 * Names are the English ones, whatever the language. Reads only. */
static void pe_menu_state(PeStateWriter *w, void *user) {
    const int h = pe_current();
    const PeCreatureInfo *c = h >= 0 ? pe_b()->info(h) : NULL;
    (void)user;
    pe_state_bool(w, "open", s_screen.list != NULL);
    pe_state_text(w, "area", s_area >= 0 && s_area < s_areas ? s_area_name[s_area] : NULL);
    pe_state_int(w, "row", s_screen.list ? MenuWidget_GridCellIndex(s_screen.list) : -1);
    pe_state_int(w, "rows", s_members);
    pe_state_int(w, "creature", h);
    pe_state_text(w, "name", c ? c->name : NULL);
    pe_state_bool(w, "met", c && pe_met(h));
    pe_state_int(w, "form", s_form);
    pe_state_int(w, "info_top", s_info_top);
    pe_state_int(w, "info_lines", s_info_count);
    pe_viewer_state(w, "viewer", &s_viewer);
}

void pe_bestiary_menu_register(const char *mod_id) {
    pe_viewer_init(&s_viewer, PE_SLOT, PE_BOX_RGB);
    (void)pe_mod_state_provider("bestiary_screen", pe_menu_state, NULL);
    pe_main_menu_add(&s_row, 25);                   /* between Key Items and the Wardrobe */
    pe_hook_add(PE_HOOK_HELP_TEXT, pe_on_help_text, NULL, PE_PRIORITY_LATE, mod_id);
    pe_hook_add(PE_HOOK_FRAME, pe_on_frame, NULL, PE_PRIORITY_NORMAL, mod_id);
}

#if PE_NATIVE_STATE_CPU_COMPONENTS
#include "pe_checkpoint_collection.h"
const char*pe_bestiary_menu_checkpoint_blocker(void){if(s_viewer.stage.rgba)return "Collection preview cache is retained; restart before checkpointing";return "Close the Bestiary screen and pending purchase first";}
int pe_bestiary_menu_checkpoint_walk(const unsigned char*in,unsigned char*out,int apply){(void)in;(void)out;if(s_screen.panel||s_screen.list||s_buying>=0||s_viewer.stage.shown||s_viewer.stage.has_source||s_viewer.stage.model||s_viewer.stage.rgba)return 0;for(unsigned i=0;i<PE_SCREEN_EXTRA;i++)if(s_screen.extra[i])return 0;if(apply){memset(&s_screen,0,sizeof s_screen);s_frame=s_info=0;s_shown=s_shown_form=s_shown_mode=-1;s_text[0]=0;s_said[0]=0;s_fresh=0;s_looked=0;s_look_tick=0;}return 1;}
#endif
