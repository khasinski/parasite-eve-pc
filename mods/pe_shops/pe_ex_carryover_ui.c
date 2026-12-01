/*
 * Wayne's Workshop UI services for Equipment Naming (issue #240) and EX Carryover / Archive
 * (issue #242). Registered via pe_ws_register_service() so they appear natively inside Wayne's
 * Workshop and reuse PeScreen, native Yes/No prompts (pe_confirm), and the native PS1 name
 * editor (Menu_OpenStagedRenameScreen).
 */
#include <stdio.h>
#include <string.h>

#include "pe_ex_carryover.h"
#include "pe_gametext.h"
#include "pe_hooks.h"
#include "pe_main_menu.h"
#include "pe_mod_host.h"
#include "pe_shops.h"
#include "pe_workshop_model.h"
#include "pe1/draw_state.h"
#include "pe1/inventory.h"
#include "pe1/menu_draw_list.h"
#include "pe1/menu_item_list_input.h"
#include "pe1/menu_sound.h"
#include "pe1/menu_widget.h"
#include "pe1/text.h"

#define PE_CARRY_UI_ROWS   6
#define PE_CARRY_UI_GAP    4
#define PE_CARRY_ARMOR     9

enum {
    CARRY_MODE_NONE = 0,
    CARRY_MODE_RENAME,
    CARRY_MODE_REGISTER,
    CARRY_MODE_ARCHIVE,
    CARRY_MODE_SUMMARY
};

typedef struct CarrySummaryRow {
    char left[40];
    char right[20];
    int dim;
} CarrySummaryRow;

static PeScreen s_screen;
static MenuWidgetNode *s_info;
static int s_mode;
static int s_open;
static PeCarryOwnedItem s_owned[PE_CARRY_SLOTS];
static int s_owned_count;
static CarrySummaryRow s_summary[PE_CARRY_ARCHIVE_CAP + 8];
static int s_summary_count;
static char s_note[72];
static u8 s_text[PE_GAMETEXT_MAX];

/* Pending confirmation / rename transaction state */
static int s_pending_row = -1;
static int s_pending_eq_slot = -1;
static int s_pending_free_rename = 0;
static int s_pending_action = 0; /* 1=rename commit, 2=register, 3=post-reg rename prompt, 4=reclaim */
static u8 s_staged_name[PE_CARRY_NAME_BYTES];

static int ui_cursor(void) { return s_screen.list ? MenuWidget_GridCellIndex(s_screen.list) : 0; }

static void ui_print(const char *ascii) {
    Draw_PrintRawText(pe_text_from_ascii(s_text, sizeof s_text, ascii));
}

static void ui_print_right(const char *ascii, int width) {
    const int x = g_TextCursorX, y = g_TextCursorY;
    pe_text_from_ascii(s_text, sizeof s_text, ascii);
    g_TextCursorX = x + width - Draw_MeasureTextWidth(s_text);
    Draw_PrintRawText(s_text);
    g_TextCursorX = x;
    g_TextCursorY = y;
}

static void ui_fit(u8 *text, size_t size, int width) {
    size_t n = 0;
    while (n < size - 1 && text[n] != G_END) ++n;
    if (Draw_MeasureTextWidth(text) <= width) return;
    while (n && (text[n] = G_END, Draw_MeasureTextWidth(text) > width)) --n;
    if (n >= 3) text[n - 3] = text[n - 2] = text[n - 1] = pe_glyph('.');
    while (n && Draw_MeasureTextWidth(text) > width) text[--n] = G_END;
}

static void ui_copy_display_name(u8 *out, size_t out_sz, int eq_slot, uint8_t item_id) {
    const uint8_t *custom = eq_slot >= 0 ? pe_carry_get_name(eq_slot) : NULL;
    const u8 *src = custom ? custom : (item_id ? Text_LookupTable8(item_id - 1) : NULL);
    size_t i = 0;
    if (src) {
        while (i + 1 < out_sz && src[i] != G_END) { out[i] = src[i]; ++i; }
        out[i] = G_END;
    } else {
        pe_text_from_ascii(out, out_sz, pe_ws_item_name(item_id));
    }
}

static void ui_draw_row_pair(const u8 *left_glyphs, const char *right_ascii, int dim) {
    const int width = g_DrawTextPosX - 4, x = g_TextCursorX, y = g_TextCursorY;
    u8 label[PE_GAMETEXT_MAX];
    int room;
    size_t i = 0;
    pe_text_from_ascii(s_text, sizeof s_text, right_ascii);
    room = width - Draw_MeasureTextWidth(s_text) - 8;
    while (i + 1 < sizeof label && left_glyphs[i] != G_END) { label[i] = left_glyphs[i]; ++i; }
    label[i] = G_END;
    if (room > 0) ui_fit(label, sizeof label, room);
    if (dim) Draw_SetTextDimmed(1);
    Draw_PrintRawText(label);
    g_TextCursorX = x;
    g_TextCursorY = y;
    ui_print_right(right_ascii, width);
    Draw_SetTextDimmed(0);
}

static void ui_build_summary(void) {
    int i, fw = -1, fa = -1;
    s_summary_count = 0;
    s_owned_count = pe_carry_list_owned(s_owned, PE_CARRY_SLOTS);

    for (i = 0; i < s_owned_count; ++i) {
        if (!s_owned[i].is_free_pair) continue;
        if (g_InventoryRuntime.equipment[s_owned[i].eq_slot].kind == PE_CARRY_ARMOR) {
            if (fa < 0) fa = s_owned[i].eq_slot;
        } else {
            if (fw < 0) fw = s_owned[i].eq_slot;
        }
    }

    if (fw >= 0 && s_summary_count < (int)(sizeof s_summary / sizeof s_summary[0])) {
        snprintf(s_summary[s_summary_count].left, sizeof s_summary[0].left, "%s",
                 pe_ws_item_name(g_InventoryRuntime.equipment[fw].itemId));
        snprintf(s_summary[s_summary_count].right, sizeof s_summary[0].right, "Day 1 Free");
        s_summary[s_summary_count].dim = 0;
        ++s_summary_count;
    }
    if (fa >= 0 && s_summary_count < (int)(sizeof s_summary / sizeof s_summary[0])) {
        snprintf(s_summary[s_summary_count].left, sizeof s_summary[0].left, "%s",
                 pe_ws_item_name(g_InventoryRuntime.equipment[fa].itemId));
        snprintf(s_summary[s_summary_count].right, sizeof s_summary[0].right, "Day 1 Free");
        s_summary[s_summary_count].dim = 0;
        ++s_summary_count;
    }
    for (i = 0; i < s_owned_count && s_summary_count < (int)(sizeof s_summary / sizeof s_summary[0]); ++i) {
        if (s_owned[i].eq_slot == fw || s_owned[i].eq_slot == fa) continue;
        if (!s_owned[i].is_registered && !s_owned[i].is_chrysler) continue;
        snprintf(s_summary[s_summary_count].left, sizeof s_summary[0].left, "%s",
                 pe_ws_item_name(g_InventoryRuntime.equipment[s_owned[i].eq_slot].itemId));
        snprintf(s_summary[s_summary_count].right, sizeof s_summary[0].right, "%s",
                 s_owned[i].is_registered ? "Day 2 EX" : "Day 2 CB");
        s_summary[s_summary_count].dim = 0;
        ++s_summary_count;
    }
    for (i = 0; i < pe_carry_archive_count() && s_summary_count < (int)(sizeof s_summary / sizeof s_summary[0]); ++i) {
        const PeCarryArchiveEntry *e = pe_carry_archive_entry(i);
        if (!e) continue;
        snprintf(s_summary[s_summary_count].left, sizeof s_summary[0].left, "%s",
                 pe_ws_item_name(e->record.itemId));
        snprintf(s_summary[s_summary_count].right, sizeof s_summary[0].right, "In Archive");
        s_summary[s_summary_count].dim = 1;
        ++s_summary_count;
    }
}

static int ui_refresh_data(void) {
    if (s_mode == CARRY_MODE_RENAME || s_mode == CARRY_MODE_REGISTER) {
        s_owned_count = pe_carry_list_owned(s_owned, PE_CARRY_SLOTS);
        return s_owned_count;
    }
    if (s_mode == CARRY_MODE_ARCHIVE) {
        return pe_carry_archive_count();
    }
    if (s_mode == CARRY_MODE_SUMMARY) {
        ui_build_summary();
        return s_summary_count;
    }
    return 0;
}

static void ui_draw_row(int row) {
    u8 left[PE_GAMETEXT_MAX];
    char right[24];

    if (s_mode == CARRY_MODE_RENAME) {
        const PeCarryOwnedItem *it;
        const ItemDataRecord *rec;
        if (row < 0 || row >= s_owned_count) {
            if (row == 0) { Draw_SetTextDimmed(1); ui_print("No weapons or armor owned"); Draw_SetTextDimmed(0); }
            return;
        }
        it = &s_owned[row];
        rec = &g_InventoryRuntime.equipment[it->eq_slot];
        ui_copy_display_name(left, sizeof left, it->eq_slot, rec->itemId);
        snprintf(right, sizeof right, "%u J", PE_CARRY_RENAME_COST);
        ui_draw_row_pair(left, right, pe_carry_available_junk() < PE_CARRY_RENAME_COST && !it->has_name);
        return;
    }

    if (s_mode == CARRY_MODE_REGISTER) {
        const PeCarryOwnedItem *it;
        const ItemDataRecord *rec;
        int dim = 0;
        if (row < 0 || row >= s_owned_count) {
            if (row == 0) { Draw_SetTextDimmed(1); ui_print("No weapons or armor owned"); Draw_SetTextDimmed(0); }
            return;
        }
        it = &s_owned[row];
        rec = &g_InventoryRuntime.equipment[it->eq_slot];
        ui_copy_display_name(left, sizeof left, it->eq_slot, rec->itemId);
        if (it->is_registered) {
            snprintf(right, sizeof right, "EX");
            dim = 1;
        } else if (it->is_chrysler) {
            snprintf(right, sizeof right, "CB Free");
            dim = 1;
        } else {
            snprintf(right, sizeof right, "%u J", PE_CARRY_REGISTER_COST);
            dim = pe_carry_available_junk() < PE_CARRY_REGISTER_COST;
        }
        ui_draw_row_pair(left, right, dim);
        return;
    }

    if (s_mode == CARRY_MODE_ARCHIVE) {
        const PeCarryArchiveEntry *e = pe_carry_archive_entry(row);
        if (!e) {
            if (row == 0) { Draw_SetTextDimmed(1); ui_print("Wayne's EX Archive is empty"); Draw_SetTextDimmed(0); }
            return;
        }
        if (e->name[0] != G_END) {
            size_t i = 0;
            while (i + 1 < sizeof left && e->name[i] != G_END) { left[i] = e->name[i]; ++i; }
            left[i] = G_END;
        } else {
            ui_copy_display_name(left, sizeof left, -1, e->record.itemId);
        }
        snprintf(right, sizeof right, "%s",
                 (e->flags & PE_CARRY_FLAG_REGISTERED) ? "Free (EX)" : "Free (CB)");
        ui_draw_row_pair(left, right, !pe_carry_storage_open());
        return;
    }

    if (s_mode == CARRY_MODE_SUMMARY) {
        if (row < 0 || row >= s_summary_count) {
            if (row == 0) { Draw_SetTextDimmed(1); ui_print("No items queued for EX carryover"); Draw_SetTextDimmed(0); }
            return;
        }
        pe_text_from_ascii(left, sizeof left, s_summary[row].left);
        ui_draw_row_pair(left, s_summary[row].right, s_summary[row].dim);
    }
}

static void ui_draw_list(MenuWidgetNode *node) { MenuWidget_DrawList(node, ui_draw_row); }

static void ui_draw_info_row(int line) {
    const int row = ui_cursor();
    char buf[80];

    if (s_mode == CARRY_MODE_RENAME) {
        if (line == 0) {
            if (row >= 0 && row < s_owned_count) {
                const PeCarryOwnedItem *it = &s_owned[row];
                snprintf(buf, sizeof buf, "Base: %s   %s",
                         pe_ws_item_name(g_InventoryRuntime.equipment[it->eq_slot].itemId),
                         it->location == PE_CARRY_LOC_STORAGE ? "(Wayne Storage)" : "(Bag)");
                ui_print(buf);
            } else {
                ui_print("Rename any owned weapon or armor");
            }
        } else if (line == 1) {
            ui_print("8 Junk to change. Blank = free reset. Cancel = free.");
        }
        return;
    }

    if (s_mode == CARRY_MODE_REGISTER) {
        if (line == 0) {
            snprintf(buf, sizeof buf, "Archive projected: %d/%d   Junk: %u",
                     pe_carry_projected_archive_count(), PE_CARRY_ARCHIVE_CAP,
                     (unsigned)pe_carry_available_junk());
            ui_print(buf);
        } else if (line == 1) {
            ui_print("150 Junk once. Includes optional free rename. Day 2 reclaim.");
        }
        return;
    }

    if (s_mode == CARRY_MODE_ARCHIVE) {
        if (line == 0) {
            snprintf(buf, sizeof buf, "Archived: %d/%d   %s",
                     pe_carry_archive_count(), PE_CARRY_ARCHIVE_CAP,
                     pe_carry_storage_open() ? "X: Reclaim free" : "Opens on Day 2");
            ui_print(buf);
        } else if (line == 1) {
            ui_print("Unclaimed gear stays safe across repeated EX runs.");
        }
        return;
    }

    if (s_mode == CARRY_MODE_SUMMARY) {
        if (line == 0) {
            snprintf(buf, sizeof buf, "Wayne Archive after EX: %d/%d slots",
                     pe_carry_projected_archive_count(), PE_CARRY_ARCHIVE_CAP);
            ui_print(buf);
        } else if (line == 1) {
            ui_print("Free pair -> Day 1 bag. Registered & Chrysler -> Day 2 Archive.");
        }
    }
}

static void ui_draw_info(MenuWidgetNode *node) { MenuWidget_DrawList(node, ui_draw_info_row); }

static void ui_refuse(const char *why) {
    Menu_PlayErrorSound();
    snprintf(s_note, sizeof s_note, "%s", why);
}

static void ui_rebind_rows(int keep_row) {
    int rows = ui_refresh_data();
    pe_screen_rows(&s_screen, rows > 0 ? rows : 1,
                   keep_row < rows ? keep_row : rows > 0 ? rows - 1 : 0);
}

static void ui_on_confirm(int yes);

static void ui_on_rename_editor_done(int confirmed, const unsigned char *text, void *ctx) {
    char q[96];
    (void)ctx;
    pe_carry_set_editor_preview_buf(NULL);
    if (!confirmed || !text) {
        snprintf(s_note, sizeof s_note, "Rename canceled (0 Junk)");
        return;
    }
    if (text[0] == G_END) {
        s_staged_name[0] = G_END;
        s_pending_action = 1;
        pe_confirm("Reset name to default (free)?", 1, ui_on_confirm);
        return;
    }
    if (s_pending_free_rename) {
        uint32_t charged = 0;
        char said[64] = "";
        int ok = pe_carry_rename_slot(s_pending_eq_slot, s_staged_name, 1, &charged, said, sizeof said);
        if (ok) Menu_PlayConfirmSound();
        else Menu_PlayErrorSound();
        snprintf(s_note, sizeof s_note, "%s", said[0] ? said : "Done");
        ui_rebind_rows(s_pending_row);
        return;
    }
    s_pending_action = 1;
    snprintf(q, sizeof q, "Save new name for %u Junk?", PE_CARRY_RENAME_COST);
    pe_confirm(q, 0, ui_on_confirm);
}

static void ui_launch_rename(int row, int eq_slot, int free_rename) {
    ItemDataRecord *rec = &g_InventoryRuntime.equipment[eq_slot];
    const uint8_t *cur = pe_carry_get_name(eq_slot);
    s_pending_row = row;
    s_pending_eq_slot = eq_slot;
    s_pending_free_rename = free_rename;
    memset(s_staged_name, 0xFF, sizeof s_staged_name);
    pe_carry_set_editor_preview_buf(s_staged_name);
    Menu_OpenStagedRenameScreen(rec, s_staged_name, cur, ui_on_rename_editor_done, NULL);
}

static void ui_on_confirm(int yes) {
    uint32_t charged = 0;
    char said[64] = "";
    int action = s_pending_action;
    s_pending_action = 0;
    if (!yes) {
        if (action == 1) snprintf(s_note, sizeof s_note, "Rename canceled (0 Junk)");
        return;
    }
    if (action == 1) {
        int ok = pe_carry_rename_slot(s_pending_eq_slot, s_staged_name, s_pending_free_rename,
                                      &charged, said, sizeof said);
        if (ok) Menu_PlayConfirmSound();
        else Menu_PlayErrorSound();
        snprintf(s_note, sizeof s_note, "%s", said[0] ? said : "Done");
        ui_rebind_rows(s_pending_row);
    } else if (action == 2) {
        int ok = pe_carry_register_slot(s_pending_eq_slot, &charged, said, sizeof said);
        if (ok) {
            Menu_PlayConfirmSound();
            snprintf(s_note, sizeof s_note, "%s", said[0] ? said : "Registered for EX");
            ui_rebind_rows(s_pending_row);
            if (charged > 0) {
                s_pending_action = 3;
                pe_confirm("Add a free nickname now?", 0, ui_on_confirm);
            }
        } else {
            ui_refuse(said[0] ? said : "Could not register");
        }
    } else if (action == 3) {
        ui_launch_rename(s_pending_row, s_pending_eq_slot, 1);
    } else if (action == 4) {
        int ok = pe_carry_archive_reclaim(s_pending_row, said, sizeof said);
        if (ok) Menu_PlayConfirmSound();
        else Menu_PlayErrorSound();
        snprintf(s_note, sizeof s_note, "%s", said[0] ? said : "Done");
        ui_rebind_rows(s_pending_row);
    }
}

static void ui_close(void) {
    if (!s_open) return;
    pe_carry_set_editor_preview_buf(NULL);
    pe_screen_close(&s_screen);
    s_info = NULL;
    s_open = 0;
    s_mode = CARRY_MODE_NONE;
    s_note[0] = '\0';
}

static int ui_input(MenuWidgetNode *panel, unsigned int buttons) {
    const int row = ui_cursor();
    char q[96];
    if (panel != s_screen.panel || pe_confirm_open()) return 0;
    if (buttons & PE_MENU_CIRCLE) {
        Menu_PlayCancelSound();
        ui_close();
        return 1;
    }
    if (!(buttons & PE_MENU_CROSS)) return 0;

    if (s_mode == CARRY_MODE_RENAME) {
        if (row < 0 || row >= s_owned_count) { ui_refuse("No weapons or armor owned"); return 1; }
        ui_launch_rename(row, s_owned[row].eq_slot, 0);
        return 1;
    }
    if (s_mode == CARRY_MODE_REGISTER) {
        const PeCarryOwnedItem *it;
        if (row < 0 || row >= s_owned_count) { ui_refuse("No weapons or armor owned"); return 1; }
        it = &s_owned[row];
        if (it->is_registered) { ui_refuse("Already registered for EX"); return 1; }
        if (it->is_chrysler) { ui_refuse("Chrysler gear is already protected free"); return 1; }
        if (pe_carry_projected_archive_count() >= PE_CARRY_ARCHIVE_CAP) {
            ui_refuse("Wayne Archive full (64/64)");
            return 1;
        }
        if (pe_carry_available_junk() < PE_CARRY_REGISTER_COST) {
            ui_refuse("Not enough Junk (need 150)");
            return 1;
        }
        s_pending_row = row;
        s_pending_eq_slot = it->eq_slot;
        s_pending_action = 2;
        snprintf(q, sizeof q, "Register %s for EX (%u Junk)?",
                 pe_ws_item_name(g_InventoryRuntime.equipment[it->eq_slot].itemId),
                 PE_CARRY_REGISTER_COST);
        pe_confirm(q, 0, ui_on_confirm);
        return 1;
    }
    if (s_mode == CARRY_MODE_ARCHIVE) {
        const PeCarryArchiveEntry *e = pe_carry_archive_entry(row);
        if (!e) { ui_refuse("Archive is empty"); return 1; }
        if (!pe_carry_storage_open()) { ui_refuse("Opens on Day 2 with Wayne's storage"); return 1; }
        s_pending_row = row;
        s_pending_action = 4;
        snprintf(q, sizeof q, "Reclaim %s for free?", pe_ws_item_name(e->record.itemId));
        pe_confirm(q, 1, ui_on_confirm);
        return 1;
    }
    return 1;
}

static int ui_help(void *ctx, void *user) {
    u8 **text = (u8 **)ctx;
    char line[96];
    (void)user;
    if (!s_open || !s_screen.list || MenuWidget_GetCurrentNode() != s_screen.list) return 0;
    if (s_note[0]) snprintf(line, sizeof line, "%s", s_note);
    else if (s_mode == CARRY_MODE_RENAME)
        snprintf(line, sizeof line, "Rename Gear   Junk %u   X: Edit (8 J)   O: Back", (unsigned)pe_carry_available_junk());
    else if (s_mode == CARRY_MODE_REGISTER)
        snprintf(line, sizeof line, "EX Registration   Junk %u   X: Register (150 J)   O: Back", (unsigned)pe_carry_available_junk());
    else if (s_mode == CARRY_MODE_ARCHIVE)
        snprintf(line, sizeof line, "EX Archive (%d/%d)   X: Reclaim   O: Back", pe_carry_archive_count(), PE_CARRY_ARCHIVE_CAP);
    else
        snprintf(line, sizeof line, "EX Carryover Summary   O: Back");
    *text = pe_text_from_ascii(s_text, sizeof s_text, line);
    return 0;
}

static int ui_open_mode(int mode, MenuWidgetNode *from) {
    const MenuWidgetSimpleDescriptor *d = MenuWidget_LookupSimpleDescriptor(1);
    int rows;
    if (s_open) ui_close();
    s_mode = mode;
    s_open = 1;
    s_note[0] = '\0';
    rows = ui_refresh_data();
    pe_screen_open_game(&s_screen, from, PE_CARRY_UI_ROWS, ui_draw_list, ui_input);
    pe_screen_rows(&s_screen, rows > 0 ? rows : 1, 0);
    s_info = pe_screen_panel(&s_screen, d->x, d->y + s_screen.panel->visible_rows + PE_CARRY_UI_GAP,
                             d->width, 2, ui_draw_info);
    return 1;
}

/* ---- PeWsService callbacks ---- */
static int svc_always(void) { return 1; }
static int svc_open_rename(MenuWidgetNode *from)   { return ui_open_mode(CARRY_MODE_RENAME, from); }
static int svc_open_register(MenuWidgetNode *from) { return ui_open_mode(CARRY_MODE_REGISTER, from); }
static int svc_open_archive(MenuWidgetNode *from)  { return ui_open_mode(CARRY_MODE_ARCHIVE, from); }
static int svc_open_summary(MenuWidgetNode *from)  { return ui_open_mode(CARRY_MODE_SUMMARY, from); }

static const PeWsService s_svc_rename = {
    "pe_shops.rename", "Rename Gear",
    "Rename any owned gun or armor (8 Junk; blank resets free)",
    svc_always, svc_open_rename
};
static const PeWsService s_svc_register = {
    "pe_shops.ex_register", "EX Registration",
    "Keep any gun or armor in EX Mode (150 Junk once + free rename)",
    svc_always, svc_open_register
};
static const PeWsService s_svc_archive = {
    "pe_shops.ex_archive", "EX Archive",
    "Reclaim carried-over and Chrysler gear for free (Day 2+)",
    svc_always, svc_open_archive
};
static const PeWsService s_svc_summary = {
    "pe_shops.ex_summary", "EX Summary",
    "Preview what carries into Day 1 bag and Day 2 Wayne Archive",
    svc_always, svc_open_summary
};

void pe_ex_carryover_ui_register(const char *mod_id) {
    pe_ws_register_service(&s_svc_rename);
    pe_ws_register_service(&s_svc_register);
    pe_ws_register_service(&s_svc_archive);
    pe_ws_register_service(&s_svc_summary);
    pe_hook_add(PE_HOOK_HELP_TEXT, ui_help, NULL, PE_PRIORITY_NORMAL, mod_id);
}
