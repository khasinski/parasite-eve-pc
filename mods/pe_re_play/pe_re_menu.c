#include "pe_re_menu.h"

#include <stdio.h>
#include <string.h>

static void clear_event(PeReMenuEvent *ev) {
    if (ev) memset(ev, 0, sizeof *ev);
}

static void emit_event(PeReMenuEvent *ev, PeReMenuEventKind kind, uint32_t param, const char *text) {
    if (!ev) return;
    ev->kind = kind;
    ev->param = param;
    snprintf(ev->text, sizeof ev->text, "%s", text ? text : "");
}

static PeReMenuLayer *top_layer(PeReMenu *m) {
    return m && m->depth > 0 ? &m->stack[m->depth - 1] : NULL;
}

static const PeReMenuLayer *top_layer_c(const PeReMenu *m) {
    return m && m->depth > 0 ? &m->stack[m->depth - 1] : NULL;
}

static int push_layer(PeReMenu *m, PeReMenuLayer layer) {
    if (!m || m->depth >= PE_RE_MENU_STACK_MAX) return -1;
    m->stack[m->depth++] = layer;
    return 0;
}

static void format_entry_label(const PeReInvEntry *e, const char *prefix, char *out, size_t n) {
    if (e->unlimited) snprintf(out, n, "%s%s (endless)", prefix, e->name);
    else if (e->count > 1) snprintf(out, n, "%s%s x%u", prefix, e->name, (unsigned)e->count);
    else snprintf(out, n, "%s%s", prefix, e->name);
}

static const char *who_plays(const PeReSession *s) {
    if (!s) return "Player";
    if (s->player_id == 12) return "HUNK";
    return s->player ? "Claire" : "Leon";
}

void pe_re_menu_init(PeReMenu *m) {
    if (m) memset(m, 0, sizeof *m);
}

void pe_re_menu_close_all(PeReMenu *m) {
    if (m) m->depth = 0;
}

int pe_re_menu_active(const PeReMenu *m) {
    return m && m->depth > 0;
}

PeReScreenKind pe_re_menu_screen(const PeReMenu *m) {
    const PeReMenuLayer *l = top_layer_c(m);
    return l ? l->screen : PE_RE_SCREEN_NONE;
}

static void open_root(PeReMenu *m, PeReMenuLayer layer) {
    if (!m) return;
    m->depth = 0;
    push_layer(m, layer);
}

void pe_re_menu_open_status(PeReMenu *m, int tab) {
    open_root(m, (PeReMenuLayer){.screen = PE_RE_SCREEN_STATUS, .active_tab = tab});
}

void pe_re_menu_open_item_box(PeReMenu *m) {
    open_root(m, (PeReMenuLayer){.screen = PE_RE_SCREEN_ITEM_BOX});
}

void pe_re_menu_open_key_picker(PeReMenu *m) {
    open_root(m, (PeReMenuLayer){.screen = PE_RE_SCREEN_KEY_PICKER});
}

void pe_re_menu_open_map(PeReMenu *m, uint32_t stage) {
    open_root(m, (PeReMenuLayer){.screen = PE_RE_SCREEN_MAP, .param = stage});
}

void pe_re_menu_open_pause(PeReMenu *m) {
    open_root(m, (PeReMenuLayer){.screen = PE_RE_SCREEN_PAUSE});
}

void pe_re_menu_open_battle_recovery(PeReMenu *m) {
    open_root(m, (PeReMenuLayer){.screen = PE_RE_SCREEN_BATTLE_RECOVERY});
}

static void add_row(PeReUiFrame *f, PeReUiRow row) {
    if (f->row_count < PE_RE_MENU_ROWS_MAX) f->rows[f->row_count++] = row;
}

static void build_map_frame(const PeReMenuLayer *l, const PeReSession *s,
                            const PeReItemRules *rules, const PeReMenuHostInfo *host, PeReUiFrame *f);
static void build_pause_frame(const PeReMenuHostInfo *host, PeReUiFrame *f);

/* What's carried less the readable files, which have the Files tab. */
static int list_items(const PeReInvState *inv, const PeReSession *s, const PeReItemRules *rules, PeReInvEntry out[PE_RE_POCKET_MAX]) {
    const int np = pe_re_inv_list_pocket(inv, s, rules, out, PE_RE_POCKET_MAX);
    int n = 0;
    for (int i = 0; i < np && i < PE_RE_POCKET_MAX; i++) if (out[i].category != PE_RE_CAT_FILE) out[n++] = out[i];
    return n;
}

/* A file's page: only of one the player has, and only pages the story has reached. */
static void build_document_frame(const PeReMenuLayer *l, const PeReSession *s, const PeReItemRules *rules,
                                 const PeReMenuHostInfo *host, PeReUiFrame *f) {
    const uint16_t item = (uint16_t)l->param;
    const PeReDoc *d = host ? pe_re_docs_find(host->docs, item) : NULL;
    int have = pe_re_carries(&s->progress, item);
    for (int i = 0; i < s->progress.boxed && !have; i++) have = s->progress.box[i].item == item;
    char name[48];
    pe_re_item_name(s->items, item, name, sizeof name);
    snprintf(f->title, sizeof f->title, "%s", have ? name : "Files");
    int pages = d && have ? d->pages : 0;
    int written = 0;                               /* a story pack's pages can all be read from the start */
    if (pages && host->note && host->note(s, item, 0, &written)) pages = written;
    else if (pages && rules && rules->doc_pages) pages = rules->doc_pages(item, pages, &s->progress.flags);
    if (pages > 0) {
        const int page = l->doc_page < pages ? l->doc_page : pages - 1;
        f->doc = (PeReDocView){.on = 1, .item = item, .cover = d->cover, .text = (uint16_t)(d->first + page),
                               .page = (uint16_t)page, .pages = (uint16_t)pages};
        snprintf(f->doc.asset, sizeof f->doc.asset, "%s", host->docs->asset);
        if (written) {
            f->doc.written = 1, f->doc.text = 0;
            snprintf(f->doc.words, sizeof f->doc.words, "%s", host->note(s, item, page, &written));
        }
        snprintf(f->description, sizeof f->description, "Page %d of %d", page + 1, pages);
        snprintf(f->hint, sizeof f->hint, "%s[O] Back", pages > 1 ? "[Left/Right] Turn the page   " : "");
    }
    add_row(f, (PeReUiRow){.action = PE_RE_MENU_ACT_BACK, .enabled = 1, .label = "Back"});
}

static void build_files_tab(const PeReInvState *inv, const PeReSession *s,
                            const PeReItemRules *rules, const PeReMenuHostInfo *host, PeReUiFrame *f) {
    PeReInvEntry pocket[PE_RE_POCKET_MAX], boxed[PE_RE_BOX_MAX];
    const int np = pe_re_inv_list_pocket(inv, s, rules, pocket, PE_RE_POCKET_MAX);
    const int nb = pe_re_inv_list_box(inv, s, rules, boxed, PE_RE_BOX_MAX);
    int found = 0;
    for (int i = 0; i < np && i < PE_RE_POCKET_MAX; i++) {
        if (pocket[i].category != PE_RE_CAT_FILE) continue;
        PeReUiRow row = {
            .action = pe_re_docs_find(host ? host->docs : NULL, pocket[i].item) ? PE_RE_MENU_ACT_READ_FILE : PE_RE_MENU_ACT_CHECK_ITEM,
            .ref = pocket[i].ref,
            .item = pocket[i].item,
            .category = PE_RE_CAT_FILE,
            .enabled = 1,
        };
        snprintf(row.label, sizeof row.label, "%s", pocket[i].name);
        add_row(f, row);
        found++;
    }
    for (int i = 0; i < nb && i < PE_RE_BOX_MAX; i++) {
        if (boxed[i].category != PE_RE_CAT_FILE) continue;
        const int read = pe_re_docs_find(host ? host->docs : NULL, boxed[i].item) != NULL;
        PeReUiRow row = {
            .action = read ? PE_RE_MENU_ACT_READ_FILE : PE_RE_MENU_ACT_NONE,
            .ref = boxed[i].ref,
            .item = boxed[i].item,
            .category = PE_RE_CAT_FILE,
            .enabled = (uint8_t)read,
        };
        snprintf(row.label, sizeof row.label, "%s (in box)", boxed[i].name);
        add_row(f, row);
        found++;
    }
    if (!found) {
        add_row(f, (PeReUiRow){.action = PE_RE_MENU_ACT_NONE, .enabled = 0,
                               .label = "No files acquired yet."});
    }
}

static void build_status_frame(const PeReMenuLayer *l, const PeReInvState *inv, const PeReSession *s,
                               const PeReItemRules *rules, const PeReMenuHostInfo *host, PeReUiFrame *f) {
    const char *rname = rules && rules->room_name ? rules->room_name(s->stage, s->room) : NULL;
    if (rname && rname[0])
        snprintf(f->title, sizeof f->title, "Status - %s", rname);
    else
        snprintf(f->title, sizeof f->title, "Status: %s  %d/%d", who_plays(s), f->slots_used, f->slots_max);
    snprintf(f->hint, sizeof f->hint, "[L/R] Tabs   [Up/Down] Move   [X] Select   [O] Close");

    const int tab = l ? (l->active_tab & 3) : 0;
    if (tab == 1) {
        PeReMenuLayer map_l = *l;
        map_l.param = s->stage;
        build_map_frame(&map_l, s, rules, host, f);
        return;
    }
    if (tab == 2) {
        build_files_tab(inv, s, rules, host, f);
        return;
    }
    if (tab == 3) {
        if (host && host->has_native_menu) {
            add_row(f, (PeReUiRow){.action = PE_RE_MENU_ACT_OPEN_NATIVE_MENU, .param = 0, .enabled = 1,
                                   .label = "Host Gear / Weapons"});
            add_row(f, (PeReUiRow){.action = PE_RE_MENU_ACT_OPEN_NATIVE_MENU, .param = 1, .enabled = 1,
                                   .label = "Host Abilities"});
        }
        build_pause_frame(host, f);
        return;
    }

    PeReInvEntry pocket[PE_RE_POCKET_MAX];
    const int np = list_items(inv, s, rules, pocket);
    for (int i = 0; i < np && i < PE_RE_POCKET_MAX; i++) {
        PeReUiRow row = {
            .action = PE_RE_MENU_ACT_OPEN_ITEM_ACTIONS,
            .ref = pocket[i].ref,
            .item = pocket[i].item,
            .count = pocket[i].count,
            .pane = 0,
            .category = pocket[i].category,
            .width = pocket[i].width,
            .enabled = 1,
            .badge = pocket[i].can_combine ? 2 : 0,
        };
        format_entry_label(&pocket[i], "", row.label, sizeof row.label);
        add_row(f, row);
    }
    if (host && host->rounds) {
        for (int r = 0; r < host->round_count; r++) {
            char name[48];
            pe_re_item_name(s->items, host->rounds[r].item, name, sizeof name);
            PeReUiRow row = {
                .action = PE_RE_MENU_ACT_OPEN_ROUND_ACTIONS,
                .param = host->rounds[r].item,
                .item = host->rounds[r].item,
                .count = host->rounds[r].count,
                .pane = 0,
                .category = PE_RE_CAT_AMMO,
                .width = 1,
                .enabled = 1,
                .badge = host->rounds[r].loaded ? 1 : 0,
            };
            snprintf(row.label, sizeof row.label, "%s x%u%s", name, (unsigned)host->rounds[r].count,
                     host->rounds[r].loaded ? " (loaded)" : "");
            add_row(f, row);
        }
    }
    PeReUiRow map_row = {
        .action = PE_RE_MENU_ACT_OPEN_MAP,
        .param = s->stage,
        .pane = 0,
        .enabled = 1,
    };
    snprintf(map_row.label, sizeof map_row.label, "Map (Stage %u)", (unsigned)s->stage + 1);
    add_row(f, map_row);
    if (host && host->has_native_menu) {
        PeReUiRow gear_row = {.action = PE_RE_MENU_ACT_OPEN_NATIVE_MENU, .param = 0, .enabled = 1};
        snprintf(gear_row.label, sizeof gear_row.label, "Host Gear / Weapons");
        add_row(f, gear_row);
        PeReUiRow abil_row = {.action = PE_RE_MENU_ACT_OPEN_NATIVE_MENU, .param = 1, .enabled = 1};
        snprintf(abil_row.label, sizeof abil_row.label, "Host Abilities");
        add_row(f, abil_row);
    }
    (void)l;
}

static void build_item_actions_frame(const PeReMenuLayer *l, const PeReInvState *inv, const PeReSession *s,
                                     const PeReItemRules *rules, PeReUiFrame *f) {
    PeReInvEntry pocket[PE_RE_POCKET_MAX];
    const int np = pe_re_inv_list_pocket(inv, s, rules, pocket, PE_RE_POCKET_MAX);
    const PeReInvEntry *sel = NULL;
    for (int i = 0; i < np && i < PE_RE_POCKET_MAX; i++)
        if (pocket[i].ref.entry_key == l->focus_ref.entry_key) { sel = &pocket[i]; break; }
    if (!sel) {
        snprintf(f->title, sizeof f->title, "Item");
        add_row(f, (PeReUiRow){.action = PE_RE_MENU_ACT_BACK, .enabled = 1, .label = "Back"});
        return;
    }
    format_entry_label(sel, "", f->title, sizeof f->title);
    add_row(f, (PeReUiRow){.action = PE_RE_MENU_ACT_USE_ITEM, .ref = sel->ref, .item = sel->item, .enabled = 1, .label = "Use"});
    add_row(f, (PeReUiRow){.action = PE_RE_MENU_ACT_OPEN_COMBINE, .ref = sel->ref, .item = sel->item, .enabled = 1,
                           .badge = sel->can_combine ? 2 : 0, .label = "Combine"});
    add_row(f, (PeReUiRow){.action = PE_RE_MENU_ACT_CHECK_ITEM, .ref = sel->ref, .item = sel->item, .enabled = 1, .label = "Check"});
    add_row(f, (PeReUiRow){.action = PE_RE_MENU_ACT_BACK, .enabled = 1, .label = "Back"});
}

static void build_round_actions_frame(const PeReMenuLayer *l, const PeReSession *s,
                                      const PeReMenuHostInfo *host, PeReUiFrame *f) {
    char name[48];
    pe_re_item_name(s->items, (uint16_t)l->param, name, sizeof name);
    snprintf(f->title, sizeof f->title, "%s", name);
    if (host && host->rounds) {
        for (int r = 0; r < host->round_count; r++)
            if (host->rounds[r].item == l->param)
                snprintf(f->title, sizeof f->title, "%s x%u%s", name, (unsigned)host->rounds[r].count,
                         host->rounds[r].loaded ? " (loaded)" : "");
    }
    add_row(f, (PeReUiRow){.action = PE_RE_MENU_ACT_LOAD_ROUND, .param = l->param, .item = (uint16_t)l->param, .enabled = 1, .label = "Use"});
    add_row(f, (PeReUiRow){.action = PE_RE_MENU_ACT_CHECK_ROUND, .param = l->param, .item = (uint16_t)l->param, .enabled = 1, .label = "Check"});
    add_row(f, (PeReUiRow){.action = PE_RE_MENU_ACT_BACK, .enabled = 1, .label = "Back"});
}

static void build_combine_frame(const PeReMenuLayer *l, const PeReInvState *inv, const PeReSession *s,
                                const PeReItemRules *rules, PeReUiFrame *f) {
    PeReInvEntry pocket[PE_RE_POCKET_MAX];
    const int np = list_items(inv, s, rules, pocket);
    uint16_t src_item = 0;
    for (int i = 0; i < np && i < PE_RE_POCKET_MAX; i++)
        if (pocket[i].ref.entry_key == l->focus_ref.entry_key) { src_item = pocket[i].item; break; }
    snprintf(f->title, sizeof f->title, "Combine");
    for (int i = 0; i < np && i < PE_RE_POCKET_MAX; i++) {
        if (pocket[i].ref.entry_key == l->focus_ref.entry_key) continue;
        const int mixes = rules && rules->combine_recipe && src_item && rules->combine_recipe(src_item, pocket[i].item);
        PeReUiRow row = {
            .action = PE_RE_MENU_ACT_COMBINE_WITH,
            .ref = pocket[i].ref,
            .item = pocket[i].item,
            .count = pocket[i].count,
            .category = pocket[i].category,
            .width = pocket[i].width,
            .enabled = 1,
            .badge = mixes ? 2 : 0,
        };
        format_entry_label(&pocket[i], "With ", row.label, sizeof row.label);
        add_row(f, row);
    }
    /* a part goes with a carried weapon (RE2's gun parts): every carried weapon is offered, the ones
     * it fits marked */
    if (rules && rules->weapon_recipe && rules->category && src_item &&
        rules->category(src_item) == PE_RE_CAT_UPGRADE && s->weapon_upgrade) {
        PeReInvEntry weapons[PE_RE_OWNED_WEAPONS];
        const int nw = pe_re_inv_list_weapons(inv, s, rules, weapons, PE_RE_OWNED_WEAPONS);
        for (int i = 0; i < nw && i < PE_RE_OWNED_WEAPONS; i++) {
            PeReUiRow row = {
                .action = PE_RE_MENU_ACT_COMBINE_WITH,
                .ref = weapons[i].ref,
                .item = weapons[i].item,
                .count = weapons[i].count,
                .category = weapons[i].category,
                .width = weapons[i].width,
                .enabled = 1,
                .badge = rules->weapon_recipe(src_item, weapons[i].item) ? 2 : 0,
            };
            format_entry_label(&weapons[i], "With ", row.label, sizeof row.label);
            add_row(f, row);
        }
    }
}

static void build_item_box_frame(const PeReInvState *inv, const PeReSession *s,
                                 const PeReItemRules *rules, PeReUiFrame *f) {
    PeReInvEntry pocket[PE_RE_POCKET_MAX], weapons[PE_RE_OWNED_WEAPONS], boxed[PE_RE_BOX_MAX];
    const int np = list_items(inv, s, rules, pocket);
    const int nw = pe_re_inv_list_weapons(inv, s, rules, weapons, PE_RE_OWNED_WEAPONS);
    const int nb = pe_re_inv_list_box(inv, s, rules, boxed, PE_RE_BOX_MAX);
    snprintf(f->title, sizeof f->title, "Item box (%d/%d | Box %d/%d)",
             f->slots_used, f->slots_max, f->box_used, f->box_max);
    snprintf(f->hint, sizeof f->hint, "Cross: Transfer   Circle: Close");
    for (int i = 0; i < np && i < PE_RE_POCKET_MAX; i++) {
        PeReUiRow row = {
            .action = PE_RE_MENU_ACT_BOX_PUT,
            .ref = pocket[i].ref,
            .item = pocket[i].item,
            .count = pocket[i].count,
            .pane = 0,
            .category = pocket[i].category,
            .width = pocket[i].width,
            .enabled = pocket[i].can_store,
        };
        format_entry_label(&pocket[i], "Put in: ", row.label, sizeof row.label);
        add_row(f, row);
    }
    for (int i = 0; i < nw && i < PE_RE_OWNED_WEAPONS; i++) {
        PeReUiRow row = {
            .action = PE_RE_MENU_ACT_BOX_PUT,
            .ref = weapons[i].ref,
            .item = weapons[i].item,
            .count = weapons[i].count,
            .pane = 0,
            .category = weapons[i].category,
            .width = weapons[i].width,
            .enabled = weapons[i].can_store,
            .badge = weapons[i].equipped ? 1 : 0,
        };
        format_entry_label(&weapons[i], "Store gun: ", row.label, sizeof row.label);
        add_row(f, row);
    }
    for (int i = 0; i < nb && i < PE_RE_BOX_MAX; i++) {
        PeReUiRow row = {
            .action = PE_RE_MENU_ACT_BOX_TAKE,
            .ref = boxed[i].ref,
            .item = boxed[i].item,
            .count = boxed[i].count,
            .pane = 1,
            .category = boxed[i].category,
            .width = boxed[i].width,
            .enabled = boxed[i].can_withdraw,
        };
        format_entry_label(&boxed[i], "Take out: ", row.label, sizeof row.label);
        add_row(f, row);
    }
}

/* Contextual key-item picker: puts KEY/UPGRADE items first, then everything else so no legitimate
 * script input is ever hidden while key items are immediately surfaced at the top. */
static void build_key_picker_frame(const PeReInvState *inv, const PeReSession *s,
                                   const PeReItemRules *rules, PeReUiFrame *f) {
    PeReInvEntry pocket[PE_RE_POCKET_MAX];
    const int np = list_items(inv, s, rules, pocket);
    snprintf(f->title, sizeof f->title, "Use which item?");
    for (int pass = 0; pass < 2; pass++) {
        for (int i = 0; i < np && i < PE_RE_POCKET_MAX; i++) {
            const int is_key = (pocket[i].category == PE_RE_CAT_KEY || pocket[i].category == PE_RE_CAT_UPGRADE);
            if ((pass == 0 && !is_key) || (pass == 1 && is_key)) continue;
            PeReUiRow row = {
                .action = PE_RE_MENU_ACT_USE_ITEM,
                .ref = pocket[i].ref,
                .item = pocket[i].item,
                .count = pocket[i].count,
                .category = pocket[i].category,
                .width = pocket[i].width,
                .enabled = 1,
            };
            format_entry_label(&pocket[i], "", row.label, sizeof row.label);
            add_row(f, row);
        }
    }
}

static void build_map_frame(const PeReMenuLayer *l, const PeReSession *s,
                            const PeReItemRules *rules, const PeReMenuHostInfo *host, PeReUiFrame *f) {
    const uint32_t stage = l->param < 7 ? l->param : s->stage;
    const int visited = pe_re_session_stage_visited_count(s, stage);
    const char *sname = rules && rules->stage_name ? rules->stage_name(stage) : "Area";
    snprintf(f->title, sizeof f->title, "Map: Stage %u - %s (%d)", (unsigned)stage + 1, sname, visited);
    if (host && host->map_pictures && !l->map_list && !pe_re_map_view(s, (int)l->map_page - 1, &f->map)) {
        const char *rname = rules && rules->room_name ? rules->room_name(s->stage, s->room) : NULL;
        if (rname && rname[0]) snprintf(f->title, sizeof f->title, "Map - %s", rname);
        else snprintf(f->title, sizeof f->title, "Map - %x-%02X", (unsigned)s->stage + 1, (unsigned)s->room);
        for (int i = 0; host->map_keys && i < f->map.count && f->map_keys < PE_IMP_EXE_MAP_LOCKS; i++) {
            const PeReMapPiece *p = &f->map.piece[i];
            if (!p->key) continue;
            pe_re_item_name(s->items, p->key, f->map_key[f->map_keys].name, sizeof f->map_key[0].name);
            f->map_key[f->map_keys].x = p->x, f->map_key[f->map_keys++].y = p->y;
        }
        const int here = host->items_left ? pe_re_pickups_left(s->logic, &s->run, &s->progress) : 0;
        for (int i = 0; !host->items_left && i < f->map.count; i++) f->map.piece[i].left = 0;
        snprintf(f->description, sizeof f->description, "%s%s%s%s", !f->map.arrow ? "Another floor" : here ? "Red: here (items left)" : "Red: this room",
                 ". Blue: visited.",
                 host->items_left ? " Orange: items left." : "", f->map.locks ? " Bright bars: locked." : "");
        snprintf(f->hint, sizeof f->hint, "%s%s[X] Room list   [O] Close", f->screen == PE_RE_SCREEN_STATUS ? "[L/R] Tabs   " : "",
                 f->map.up || f->map.down ? "[Up/Down] Floor   " : "");
    } else if (host && host->map_pictures && l->map_list) {
        add_row(f, (PeReUiRow){.action = PE_RE_MENU_ACT_MAP_PICTURE, .enabled = 1, .label = "Show the map"});
    }
    {
        PeReUiRow row = {.action = PE_RE_MENU_ACT_MAP_SUMMARY, .param = stage, .enabled = 1};
        snprintf(row.label, sizeof row.label, "Room list (Stage %u)", (unsigned)stage + 1);
        add_row(f, row);
    }
    if (stage == s->stage && s->logic) {
        uint32_t ndoors = 0;
        if (pe_imp_logic_section(s->logic, PE_IMP_LOGIC_DOOR, &ndoors, NULL)) {
            uint16_t seen[16];
            int nseen = 0;
            for (uint32_t i = 0; i < ndoors && nseen < 16; i++) {
                PeImpDoor d;
                if (pe_imp_logic_door(s->logic, i, &d)) continue;
                if (!pe_re_scd_live(&s->run, d.at) ||
                    pe_re_zone_kind(&s->run, d.zone.id, d.zone.sce, NULL) != d.zone.sce) continue;
                const uint16_t key = (uint16_t)((d.stage << 8) | d.room);
                int dup = 0;
                for (int j = 0; j < nseen; j++) if (seen[j] == key) { dup = 1; break; }
                if (dup) continue;
                seen[nseen++] = key;
                const int vis = pe_re_session_room_visited(s, d.stage, d.room);
                const char *rname = rules && rules->room_name ? rules->room_name(d.stage, d.room) : NULL;
                PeReUiRow row = {.action = PE_RE_MENU_ACT_MAP_EXIT, .param = key, .enabled = 1};
                if (rname && rname[0])
                    snprintf(row.label, sizeof row.label, "Exit -> %s (%s)", rname, vis ? "visited" : "new");
                else
                    snprintf(row.label, sizeof row.label, "Exit -> %x-%02X (%s)",
                             (unsigned)d.stage + 1, (unsigned)d.room, vis ? "visited" : "new");
                add_row(f, row);
            }
        }
    }
    for (uint32_t st = 0; st < 7; st++) {
        if (st == stage) continue;
        const int cnt = pe_re_session_stage_visited_count(s, st);
        if (!cnt) continue;
        PeReUiRow row = {.action = PE_RE_MENU_ACT_MAP_STAGE, .param = st, .enabled = 1};
        snprintf(row.label, sizeof row.label, "Stage %u (%d visited)", (unsigned)st + 1, cnt);
        add_row(f, row);
    }
    add_row(f, (PeReUiRow){.action = PE_RE_MENU_ACT_BACK, .enabled = 1, .label = "Back"});
}

static void build_battle_recovery_frame(const PeReInvState *inv, const PeReSession *s,
                                        const PeReItemRules *rules, PeReUiFrame *f) {
    PeReInvEntry items[PE_RE_POCKET_MAX];
    const int n = pe_re_inv_list_battle_recovery(inv, s, rules, items, PE_RE_POCKET_MAX);
    snprintf(f->title, sizeof f->title, "Battle Recovery (%d)", n);
    snprintf(f->hint, sizeof f->hint, "[Up/Down] Select   [X] Use   [O] Close");
    for (int i = 0; i < n && i < PE_RE_POCKET_MAX; i++) {
        PeReHealSpec spec = {0};
        if (rules && rules->heal_spec) rules->heal_spec(items[i].item, &spec);
        PeReUiRow row = {
            .action = PE_RE_MENU_ACT_USE_BATTLE_RECOVERY,
            .ref = items[i].ref,
            .item = items[i].item,
            .count = items[i].count,
            .category = PE_RE_CAT_RECOVERY,
            .width = items[i].width,
            .enabled = items[i].can_use,
        };
        char base[40];
        format_entry_label(&items[i], "", base, sizeof base);
        if (spec.heal_pct >= 100 && spec.cure_poison)
            snprintf(row.label, sizeof row.label, "%s (Full + Cure)", base);
        else if (spec.heal_pct >= 100)
            snprintf(row.label, sizeof row.label, "%s (Full HP)", base);
        else if (spec.heal_pct > 0 && spec.cure_poison)
            snprintf(row.label, sizeof row.label, "%s (%d%% + Cure)", base, spec.heal_pct);
        else if (spec.heal_pct > 0)
            snprintf(row.label, sizeof row.label, "%s (%d%% HP)", base, spec.heal_pct);
        else if (spec.cure_poison)
            snprintf(row.label, sizeof row.label, "%s (Cure Poison)", base);
        else
            snprintf(row.label, sizeof row.label, "%s", base);
        add_row(f, row);
    }
}

static void build_pause_frame(const PeReMenuHostInfo *host, PeReUiFrame *f) {
    const char *hname = host && host->host_name && host->host_name[0] ? host->host_name : "the host game";
    snprintf(f->title, sizeof f->title, "Paused");
    add_row(f, (PeReUiRow){.action = PE_RE_MENU_ACT_PAUSE_RESUME, .enabled = 1, .label = "Resume"});
    add_row(f, (PeReUiRow){.action = PE_RE_MENU_ACT_PAUSE_UNSTICK, .enabled = 1, .label = "Unstick scene"});
    add_row(f, (PeReUiRow){.action = PE_RE_MENU_ACT_PAUSE_LAST_ROOM, .enabled = 1, .label = "Back to last room"});
    add_row(f, (PeReUiRow){.action = PE_RE_MENU_ACT_PAUSE_TITLE, .enabled = 1, .label = "Title menu"});
    {
        PeReUiRow back = {.action = PE_RE_MENU_ACT_PAUSE_QUIT, .enabled = 1};
        snprintf(back.label, sizeof back.label, "Back to %s", hname);
        add_row(f, back);
    }
    add_row(f, (PeReUiRow){.action = PE_RE_MENU_ACT_PAUSE_REPORT, .enabled = 1, .label = "Write a bug report"});
}

void pe_re_menu_build_frame(const PeReMenu *m, const PeReInvState *inv, const PeReSession *s,
                            const PeReItemRules *rules, const PeReMenuHostInfo *host, PeReUiFrame *out) {
    if (!out) return;
    memset(out, 0, sizeof *out);
    const PeReMenuLayer *l = top_layer_c(m);
    if (!l || !s || !inv) return;
    out->screen = l->screen;
    out->revision = inv->revision;
    out->active_tab = l->active_tab;
    out->active_pane = l->active_pane;
    out->slots_used = pe_re_inv_slots_used(&s->progress, rules);
    out->slots_max = pe_re_inv_slots_max(&s->progress, s->player, rules);
    out->box_used = pe_re_box_total_used(&s->progress);
    out->box_max = rules && rules->box_slots > 0 ? rules->box_slots : PE_RE_BOX_MAX;

    switch (l->screen) {
    case PE_RE_SCREEN_STATUS:        build_status_frame(l, inv, s, rules, host, out); break;
    case PE_RE_SCREEN_ITEM_ACTIONS:  build_item_actions_frame(l, inv, s, rules, out); break;
    case PE_RE_SCREEN_ROUND_ACTIONS: build_round_actions_frame(l, s, host, out); break;
    case PE_RE_SCREEN_COMBINE:       build_combine_frame(l, inv, s, rules, out); break;
    case PE_RE_SCREEN_ITEM_BOX:      build_item_box_frame(inv, s, rules, out); break;
    case PE_RE_SCREEN_KEY_PICKER:    build_key_picker_frame(inv, s, rules, out); break;
    case PE_RE_SCREEN_MAP:             build_map_frame(l, s, rules, host, out); break;
    case PE_RE_SCREEN_PAUSE:           build_pause_frame(host, out); break;
    case PE_RE_SCREEN_DOCUMENT:        build_document_frame(l, s, rules, host, out); break;
    case PE_RE_SCREEN_BATTLE_RECOVERY: build_battle_recovery_frame(inv, s, rules, out); break;
    default: break;
    }

    if (rules && rules->icon && rules->game)
        snprintf(out->icons, sizeof out->icons, "%s:items/icons", rules->game);
    for (int i = 0; i < out->row_count; i++)
        for (unsigned half = 0; half < 2; half++)
            out->rows[i].icon[half] = (int16_t)(out->icons[0] && out->rows[i].item ? rules->icon(out->rows[i].item, half) : -1);

    int cursor = l->cursor;
    if (cursor >= out->row_count) cursor = out->row_count > 0 ? out->row_count - 1 : 0;
    if (cursor < 0) cursor = 0;
    out->cursor = cursor;
    out->page = l->page;

    /* Populate contextual description for the focused row when not already set. */
    if (!out->description[0] && out->row_count > 0) {
        const PeReUiRow *r = &out->rows[out->cursor];
        PeReHealSpec hs = {0};
        if (r->item && rules && rules->heal_spec && rules->heal_spec(r->item, &hs)) {
            if (hs.heal_pct >= 100 && hs.cure_poison)
                snprintf(out->description, sizeof out->description, "Restores full HP and cures poison (field & battle).");
            else if (hs.heal_pct >= 100)
                snprintf(out->description, sizeof out->description, "Restores full HP (field & battle).");
            else if (hs.heal_pct > 0 && hs.cure_poison)
                snprintf(out->description, sizeof out->description, "Restores %d%% HP and cures poison (field & battle).", hs.heal_pct);
            else if (hs.heal_pct > 0)
                snprintf(out->description, sizeof out->description, "Restores %d%% HP (field & battle).", hs.heal_pct);
            else if (hs.cure_poison)
                snprintf(out->description, sizeof out->description, "Cures poison status (field & battle).");
        } else if (r->badge == 2) {
            snprintf(out->description, sizeof out->description, "Can be combined with another item in your pocket.");
        } else if (r->category == PE_RE_CAT_WEAPON && r->item) {
            snprintf(out->description, sizeof out->description,
                     r->action == PE_RE_MENU_ACT_BOX_TAKE
                     ? "Stored guest weapon - keeps exact loaded rounds and ammo type."
                     : "Guest weapon - can be stored safely in the Item Box.");
        } else if (r->category == PE_RE_CAT_KEY && r->item) {
            snprintf(out->description, sizeof out->description, "Key item - use at matching locks or room puzzles.");
        } else if (r->category == PE_RE_CAT_SAVE_TOKEN && r->item) {
            snprintf(out->description, sizeof out->description, "Ink Ribbon - use at a typewriter to save progress.");
        } else if (r->category == PE_RE_CAT_FILE && r->item) {
            snprintf(out->description, sizeof out->description, r->action == PE_RE_MENU_ACT_READ_FILE ? "Read it." : "Acquired file document.");
        } else if (r->action == PE_RE_MENU_ACT_OPEN_NATIVE_MENU) {
            snprintf(out->description, sizeof out->description,
                     r->param == 1 ? "Open host abilities menu."
                                   : "Open host weapons, armor, and tools menu.");
        }
    }
}

void pe_re_menu_move(PeReMenu *m, int delta, int row_count) {
    PeReMenuLayer *l = top_layer(m);
    if (!l || row_count <= 0) return;
    int next = l->cursor + delta;
    while (next < 0) next += row_count;
    l->cursor = next % row_count;
}

void pe_re_menu_switch_pane(PeReMenu *m, int pane) {
    PeReMenuLayer *l = top_layer(m);
    if (!l) return;
    l->active_pane = pane ? 1 : 0;
}

void pe_re_menu_move_in_frame(PeReMenu *m, const PeReUiFrame *frame, int delta) {
    PeReMenuLayer *l = top_layer(m);
    if (!l || !frame || frame->row_count <= 0) return;
    if (frame->map.on) {
        const unsigned to = delta < 0 ? frame->map.up : frame->map.down;
        if (to) l->map_page = (uint8_t)(to + 1);
        return;
    }
    if (frame->doc.on) return;
    if (frame->screen != PE_RE_SCREEN_ITEM_BOX) {
        pe_re_menu_move(m, delta, frame->row_count);
        return;
    }
    int indices[PE_RE_MENU_ROWS_MAX];
    int count = 0, cur_pos = -1;
    const uint8_t want = (uint8_t)(l->active_pane ? 1 : 0);
    for (int i = 0; i < frame->row_count; i++) {
        if (frame->rows[i].pane == want) {
            if (i == l->cursor) cur_pos = count;
            indices[count++] = i;
        }
    }
    if (count == 0) {
        pe_re_menu_move(m, delta, frame->row_count);
        return;
    }
    if (cur_pos < 0) {
        l->cursor = indices[0];
        return;
    }
    int next = cur_pos + delta;
    while (next < 0) next += count;
    l->cursor = indices[next % count];
}

static void turn_page(PeReMenuLayer *l, const PeReDocView *d, int by) {
    const int to = d->page + by;
    l->doc_page = (uint16_t)(to < 0 ? 0 : to >= d->pages ? d->pages - 1 : to);
}

void pe_re_menu_pane_in_frame(PeReMenu *m, const PeReUiFrame *frame, int pane) {
    PeReMenuLayer *l = top_layer(m);
    if (!l || !frame) return;
    if (frame->screen == PE_RE_SCREEN_STATUS) {
        l->active_tab = (l->active_tab + (pane ? 1 : 3)) % 4;
        l->map_list = l->map_page = 0;
        l->cursor = 0;
        l->page = 0;
        return;
    }
    if (frame->doc.on) {
        turn_page(l, &frame->doc, pane ? 1 : -1);
        return;
    }
    if (frame->row_count <= 0) return;
    const uint8_t want = (uint8_t)(pane ? 1 : 0);
    l->active_pane = want;
    for (int i = 0; i < frame->row_count; i++) {
        if (frame->rows[i].pane == want) {
            l->cursor = i;
            return;
        }
    }
}

int pe_re_menu_confirm_in_frame(PeReMenu *m, const PeReUiFrame *frame) {
    PeReMenuLayer *l = top_layer(m);
    if (l && frame && frame->doc.on) {
        turn_page(l, &frame->doc, 1);
        return 1;
    }
    if (!l || !frame || !frame->map.on) return 0;
    l->map_list = 1;
    l->cursor = 0;
    return 1;
}

void pe_re_menu_cancel(PeReMenu *m, PeReMenuEvent *ev) {
    clear_event(ev);
    if (!m || m->depth <= 0) return;
    m->depth--;
    if (m->depth == 0) emit_event(ev, PE_RE_MENU_EV_CLOSED, 0, "");
}

void pe_re_menu_select(PeReMenu *m, PeReInvState *inv, PeReSession *s,
                       const PeReItemRules *rules, const PeReMenuHostInfo *host,
                       int row_index, PeReMenuEvent *ev) {
    clear_event(ev);
    PeReMenuLayer *l = top_layer(m);
    if (!l || !inv || !s) return;
    PeReUiFrame f;
    pe_re_menu_build_frame(m, inv, s, rules, host, &f);
    if (row_index < 0 || row_index >= f.row_count) return;
    l->cursor = row_index;
    const PeReUiRow *row = &f.rows[row_index];

    switch (row->action) {
    case PE_RE_MENU_ACT_BACK:
        pe_re_menu_cancel(m, ev);
        return;
    case PE_RE_MENU_ACT_OPEN_ITEM_ACTIONS:
        push_layer(m, (PeReMenuLayer){.screen = PE_RE_SCREEN_ITEM_ACTIONS, .focus_ref = row->ref});
        return;
    case PE_RE_MENU_ACT_OPEN_ROUND_ACTIONS:
        push_layer(m, (PeReMenuLayer){.screen = PE_RE_SCREEN_ROUND_ACTIONS, .param = row->param});
        return;
    case PE_RE_MENU_ACT_OPEN_COMBINE: {
        PeReInvEntry pocket[PE_RE_POCKET_MAX];
        const int np = list_items(inv, s, rules, pocket);
        int guns = 0;                                       /* a part's partners are the carried guns too */
        if (rules && rules->weapon_recipe && rules->category && rules->category(row->item) == PE_RE_CAT_UPGRADE &&
            s->weapon_upgrade) {
            PeReInvEntry weapons[PE_RE_OWNED_WEAPONS];
            guns = pe_re_inv_list_weapons(inv, s, rules, weapons, PE_RE_OWNED_WEAPONS);
        }
        if (np <= 1 && guns <= 0) {
            m->depth = 0;
            emit_event(ev, PE_RE_MENU_EV_SAY, 0, "There's nothing to combine it with.");
            return;
        }
        push_layer(m, (PeReMenuLayer){.screen = PE_RE_SCREEN_COMBINE, .focus_ref = row->ref});
        return;
    }
    case PE_RE_MENU_ACT_OPEN_MAP:
        push_layer(m, (PeReMenuLayer){.screen = PE_RE_SCREEN_MAP, .param = row->param});
        return;
    case PE_RE_MENU_ACT_USE_ITEM: {
        char msg[160] = "";
        const PeReInvResult res = pe_re_inv_use(inv, s, rules, row->ref, msg, sizeof msg);
        m->depth = 0;
        if (res == PE_RE_INV_OK) emit_event(ev, PE_RE_MENU_EV_STATUS, row->item, msg);
        else emit_event(ev, PE_RE_MENU_EV_SAY, row->item, msg[0] ? msg : "You can't use that here.");
        return;
    }
    case PE_RE_MENU_ACT_READ_FILE:
        push_layer(m, (PeReMenuLayer){.screen = PE_RE_SCREEN_DOCUMENT, .param = row->item});
        return;
    case PE_RE_MENU_ACT_CHECK_ITEM: {
        PeReInvEntry pocket[PE_RE_POCKET_MAX];
        const int np = pe_re_inv_list_pocket(inv, s, rules, pocket, PE_RE_POCKET_MAX);
        char label[64] = "", text[220] = "";
        int found = -1;
        for (int i = 0; i < np && i < PE_RE_POCKET_MAX; i++)
            if (pocket[i].ref.entry_key == row->ref.entry_key) { found = i; break; }
        if (found >= 0) {
            format_entry_label(&pocket[found], "", label, sizeof label);
            int n = snprintf(text, sizeof text, "%s.", label);
            for (int i = 0; i < np && i < PE_RE_POCKET_MAX && n < (int)sizeof text - 56; i++) {
                if (i == found) continue;
                const int mixes = (rules && rules->combine_recipe && rules->combine_recipe(pocket[found].item, pocket[i].item)) ||
                                  pe_re_combined(s, pocket[found].item, pocket[i].item);
                if (mixes) n += snprintf(text + n, sizeof text - (size_t)n, " It goes with the %s.", pocket[i].name);
            }
            PeReInvEntry weapons[PE_RE_OWNED_WEAPONS];
            const int nw = s->weapon_upgrade && rules && rules->weapon_recipe
                ? pe_re_inv_list_weapons(inv, s, rules, weapons, PE_RE_OWNED_WEAPONS) : 0;
            for (int i = 0; i < nw && i < PE_RE_OWNED_WEAPONS && n < (int)sizeof text - 56; i++)
                if (rules->weapon_recipe(pocket[found].item, weapons[i].item))
                    n += snprintf(text + n, sizeof text - (size_t)n, " It goes with the %s.", weapons[i].name);
        }
        m->depth = 0;
        emit_event(ev, PE_RE_MENU_EV_SAY, row->item, text);
        return;
    }
    case PE_RE_MENU_ACT_COMBINE_WITH: {
        char msg[160] = "";
        uint16_t made = 0;
        const PeReInvResult res = row->ref.source == PE_RE_INV_GUEST_WEAPON
            ? pe_re_inv_upgrade(inv, s, rules, l->focus_ref, row->ref, &made, msg, sizeof msg)
            : pe_re_inv_combine(inv, s, rules, l->focus_ref, row->ref, &made, msg, sizeof msg);
        m->depth = 0;
        emit_event(ev, PE_RE_MENU_EV_SAY, made, msg[0] ? msg : (res == PE_RE_INV_OK ? "Combined." : "Those can't be combined."));
        return;
    }
    case PE_RE_MENU_ACT_LOAD_ROUND:
        m->depth = 0;
        emit_event(ev, PE_RE_MENU_EV_LOAD_ROUND, row->param, "");
        return;
    case PE_RE_MENU_ACT_CHECK_ROUND: {
        char name[48], text[160];
        pe_re_item_name(s->items, (uint16_t)row->param, name, sizeof name);
        snprintf(text, sizeof text, "%s, special ammunition.", name);
        m->depth = 0;
        emit_event(ev, PE_RE_MENU_EV_SAY, row->param, text);
        return;
    }
    case PE_RE_MENU_ACT_BOX_PUT: {
        char msg[160] = "";
        const PeReInvResult res = pe_re_inv_put_box(inv, s, rules, row->ref, msg, sizeof msg);
        if (res != PE_RE_INV_OK) {
            m->depth = 0;
            emit_event(ev, PE_RE_MENU_EV_SAY, row->item, msg[0] ? msg : "The item box is full.");
        }
        return; /* stays in Item Box with focus preserved */
    }
    case PE_RE_MENU_ACT_BOX_TAKE: {
        char msg[160] = "";
        const PeReInvResult res = pe_re_inv_take_box(inv, s, rules, row->ref, msg, sizeof msg);
        if (res != PE_RE_INV_OK) {
            m->depth = 0;
            emit_event(ev, PE_RE_MENU_EV_SAY, row->item, msg[0] ? msg : "You can't carry any more.");
        }
        return; /* stays in Item Box with focus preserved */
    }
    case PE_RE_MENU_ACT_MAP_SUMMARY: {
        char summary[256];
        pe_re_session_format_map(s, row->param, summary, sizeof summary);
        m->depth = 0;
        emit_event(ev, PE_RE_MENU_EV_SAY, row->param, summary);
        return;
    }
    case PE_RE_MENU_ACT_MAP_EXIT: {
        const unsigned dst_stage = row->param >> 8, dst_room = row->param & 0xFFu;
        const int vis = pe_re_session_room_visited(s, dst_stage, dst_room);
        const char *sname = rules && rules->stage_name ? rules->stage_name(dst_stage) : "Area";
        char msg[160];
        snprintf(msg, sizeof msg, "Door to %x-%02X (%s): %s.",
                 dst_stage + 1, dst_room, sname, vis ? "already visited" : "not visited yet");
        m->depth = 0;
        emit_event(ev, PE_RE_MENU_EV_SAY, row->param, msg);
        return;
    }
    case PE_RE_MENU_ACT_MAP_PICTURE:
        l->map_list = l->map_page = 0;
        l->cursor = 0;
        return;
    case PE_RE_MENU_ACT_MAP_STAGE:
        l->param = row->param;
        l->cursor = 0;
        l->page = 0;
        return;
    case PE_RE_MENU_ACT_PAUSE_RESUME:    m->depth = 0; emit_event(ev, PE_RE_MENU_EV_CLOSED, 0, ""); return;
    case PE_RE_MENU_ACT_PAUSE_UNSTICK:   m->depth = 0; emit_event(ev, PE_RE_MENU_EV_PAUSE_UNSTICK, 0, ""); return;
    case PE_RE_MENU_ACT_PAUSE_LAST_ROOM: m->depth = 0; emit_event(ev, PE_RE_MENU_EV_PAUSE_LAST_ROOM, 0, ""); return;
    case PE_RE_MENU_ACT_PAUSE_TITLE:     m->depth = 0; emit_event(ev, PE_RE_MENU_EV_PAUSE_TITLE, 0, ""); return;
    case PE_RE_MENU_ACT_PAUSE_QUIT:      m->depth = 0; emit_event(ev, PE_RE_MENU_EV_PAUSE_QUIT, 0, ""); return;
    case PE_RE_MENU_ACT_PAUSE_REPORT:    m->depth = 0; emit_event(ev, PE_RE_MENU_EV_PAUSE_REPORT, 0, ""); return;
    case PE_RE_MENU_ACT_OPEN_NATIVE_MENU:
        m->depth = 0;
        emit_event(ev, PE_RE_MENU_EV_OPEN_NATIVE_MENU, row->param, "");
        return;
    case PE_RE_MENU_ACT_USE_BATTLE_RECOVERY: {
        char msg[160] = "";
        const PeReInvResult res = pe_re_inv_use_battle(inv, s, rules, row->ref, msg, sizeof msg);
        m->depth = 0;
        if (res == PE_RE_INV_OK) emit_event(ev, PE_RE_MENU_EV_STATUS, row->item, msg);
        else emit_event(ev, PE_RE_MENU_EV_SAY, row->item, msg[0] ? msg : "Can't use that right now.");
        return;
    }
    default: return;
    }
}

/* ---- Paginated text-dialogue fallback adapter ---- */

int pe_re_menu_page_build(const PeReMenu *m, const PeReUiFrame *frame, int max_choices, PeReMenuPage *out) {
    if (!out || !frame) return 0;
    memset(out, 0, sizeof *out);
    if (max_choices > 32) max_choices = 32;
    if (max_choices < 3 || frame->row_count <= 0) return 0;

    /* Single page if everything fits directly. */
    if (frame->row_count <= max_choices) {
        out->page = 0;
        for (int i = 0; i < frame->row_count; i++) {
            snprintf(out->labels[i], sizeof out->labels[i], "%s", frame->rows[i].label);
            out->label_ptrs[i] = out->labels[i];
            out->row_map[i] = i;
        }
        out->count = frame->row_count;
        out->initial_at = frame->cursor >= 0 && frame->cursor < out->count ? frame->cursor : 0;
        return out->count;
    }

    /* Multi-page: reserve 2 slots for "< Prev page" and "Next page >" so every row is reachable. */
    const int per_page = max_choices - 2;
    const int total_pages = (frame->row_count + per_page - 1) / per_page;
    int page = m && top_layer_c(m) ? top_layer_c(m)->page : 0;
    if (page < 0) page = 0;
    if (page >= total_pages) page = total_pages - 1;
    out->page = page;

    int n = 0;
    if (page > 0) {
        snprintf(out->labels[n], sizeof out->labels[n], "< Prev page (%d/%d)", page, total_pages);
        out->label_ptrs[n] = out->labels[n];
        out->row_map[n] = -1;
        n++;
    }
    const int start = page * per_page;
    const int end = start + per_page < frame->row_count ? start + per_page : frame->row_count;
    out->initial_at = page > 0 ? 1 : 0;
    for (int i = start; i < end && n < max_choices; i++) {
        snprintf(out->labels[n], sizeof out->labels[n], "%s", frame->rows[i].label);
        out->label_ptrs[n] = out->labels[n];
        out->row_map[n] = i;
        if (i == frame->cursor) out->initial_at = n;
        n++;
    }
    if (page + 1 < total_pages && n < max_choices) {
        snprintf(out->labels[n], sizeof out->labels[n], "Next page > (%d/%d)", page + 2, total_pages);
        out->label_ptrs[n] = out->labels[n];
        out->row_map[n] = -2;
        n++;
    }
    out->count = n;
    return n;
}

int pe_re_menu_page_pick(PeReMenu *m, const PeReMenuPage *page, int choice,
                         PeReInvState *inv, PeReSession *s, const PeReItemRules *rules,
                         const PeReMenuHostInfo *host, PeReMenuEvent *ev) {
    clear_event(ev);
    if (!m || !page) return 0;
    if (choice < 0) {
        pe_re_menu_cancel(m, ev);
        return pe_re_menu_active(m) ? 1 : 0;
    }
    if (choice >= page->count) return 0;
    const int mapped = page->row_map[choice];
    PeReMenuLayer *l = top_layer(m);
    if (mapped == -1) {
        if (l && l->page > 0) l->page--;
        return 1;
    }
    if (mapped == -2) {
        if (l) l->page++;
        return 1;
    }
    pe_re_menu_select(m, inv, s, rules, host, mapped, ev);
    return pe_re_menu_active(m) ? 1 : 0;
}
