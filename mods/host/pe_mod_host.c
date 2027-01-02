/* Mod host: PE1's backend for the mod framework. It starts the mods, decides which run, and
 * does PE1's own work around its hooks (saves). The hook table, services, events, files and log
 * are the core's (pe_mod_core.c), which any host shares.
 *
 * The game calls pe_hook_dispatch() from its PE_HOOK lines (pe_hooks.h).
 * PE_HOOK_INIT starts the host: settings are read, mods start in dependency
 * order, and the Mods panel is installed for interactive runs. Hooks before
 * that do nothing. */
#include "pe_file_io.h"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef PE_PS5_PLUGINS
#include <SDL3/SDL_log.h>
#endif

#include "pe_game.h"
#include "pe_chrysler_save.h"
#include "pe_main_menu.h"
#include "pe_mod_core.h"
#include "pe_mod_host.h"
#include "pe_mod_menu.h"
#include "pe_pages.h"
#include "pe_present.h"
#include "pe_preview_graphics.h"
#include "pe_tex_host_pe1.h"
void pe_imported_saves_install(void);   /* pe_imported_saves.h */
void pe_kit_pe1_publish(void);   /* pe_kit_pe1.h */
#include "pe_registry.h"
#include "pe_save.h"
#include "pe_save_dispatch.h"
#include "pe_recovery_snapshot.h"
#include "pe_extension_store.h"
#include "pe_inventory_api.h"
#include "pe_api_native.h"
#include "pe_shop_api.h"
#include "pe_profile_transactions.h"
#include "pe_economy_policy.h"
void pe_debug_control_install(void);   /* pe_debug_control.c */

#define PE_INV_CMD_START_NEW_GAME 1117   /* the EX Game's start (Inv_DispatchCommand) */

extern const PeMod *const g_pe_mods[]; /* generated: pe_mod_list.c */

_Static_assert(PE_HOOK_COUNT <= PE_EVENT_FIRST, "PE1's hooks must end before the core's events");

static int s_save_committed_event = -1;
static void pe_announce_save_committed(const char *path) {
    if (s_save_committed_event >= 0) pe_event_emit(s_save_committed_event, (void *)path);
}

/* ---- the backend the core asks (pe_mod_core.h) ---- */

static const char *pe_hook_name(int id);
static int pe_owner_available(const char *mod_id) {
    return pe_save_owner_available(mod_id) && pe_extension_owner_available(mod_id);
}
/* Language packs, the font and the HD menu are the mods All mods doesn't hold back: a player who
 * picks one gets it with every gameplay mod still off. Their own Manage mods rows turn them off,
 * and with no language picked, or the Original font and menu, the game looks as it always did. */
static int pe_needs_master(const PeMod *mod) {
    return strcmp(mod->id, "pe_lang") != 0 && strcmp(mod->id, "pe_fonts") != 0 &&
           strcmp(mod->id, "pe_hd_menu") != 0;
}

static int pe_default_on(const PeMod *mod) {
    if (!strcmp(mod->id, "pe_randomizer")) return 0;   /* an explicit opt-in while it is being worked on */
#ifdef PE_PS5_PLUGINS
    if (!strcmp(mod->id, "pe_rebalance")) return 0;    /* balance changes: an explicit choice on PS5 */
#endif
    return 1;
}

const PeModBackend *pe_mod_backend(void) {
    static const PeModBackend backend = {
        sizeof(PeModBackend), PE_HOOK_COUNT, pe_reg_callback_active, pe_owner_available, pe_hook_name,
        PE_HOOK_FRAME,
#if defined(PE_PS5_PLUGINS) && defined(PE_PS5_GPU_NATIVE)
        1, /* Temporary native debug default ONLY; restored explicit Off wins. */
#else
        0,
#endif
        pe_default_on, pe_needs_master, "PARASITE EVE" };
    return &backend;
}

void pe_mods_shutdown_now(void) {
    pe_mod_core_shutdown();
    pe_tex_host_pe1_shutdown();
}

static void pe_host_start(const PeHookInit *init) {
    pe_mod_core_open(init ? init->prefs_file : NULL, init && init->interactive);
    pe_mod_log(NULL, "mod host started (mod API %d, %s)", PE_MOD_API_VERSION, pe_mod_interactive() ? "interactive" : "headless");
    pe_menu_load_settings();
    /* The Wardrobe left the Collection (November 2026): a player who turned the Collection off
     * keeps the Wardrobe off too. */
    pe_menu_alias_setting(PE_MENU_MANAGE "/PE Enhancements: wardrobe", PE_MENU_MANAGE "/PE Enhancements: collection");
    /* The battle rewards left the economy mod (bridge findings D10): the same for them. */
    pe_menu_alias_setting(PE_MENU_MANAGE "/PE Enhancements: battle rewards", PE_MENU_MANAGE "/PE Enhancements: economy");
    pe_menu_alias_setting(PE_MENU_MANAGE "/PE Enhancements: Mod Catalog", PE_MENU_MANAGE "/PE Enhancements: economy");
    pe_menu_alias_setting(PE_MENU_MANAGE "/PE Enhancements: shops", PE_MENU_MANAGE "/PE Enhancements: economy");
    /* HD HUD and HD Menu merged into one mod entry: keep an old Manage mods choice. */
    pe_menu_alias_setting(PE_MENU_MANAGE "/HD HUD & Menu Mod", PE_MENU_MANAGE "/HD Menu Atlas");
    pe_menu_alias_setting(PE_MENU_MANAGE "/HD HUD & Menu Mod", PE_MENU_MANAGE "/HD HUD");
    pe_pages_describe();
    pe_registry_reset(); /* bind registry affinity before any provider initialization */
    pe_extension_install();
    pe_chrysler_save_install();
    pe_inventory_api_install();
    pe_shop_api_install();
    pe_profile_transactions_install();
    pe_service_publish("profile_transactions",1,&g_pe_profile_transactions_api,NULL);
    pe_service_publish("content_registry",1,&g_pe_content_registry_api,NULL);
    pe_service_publish("inventory_actions",1,&g_pe_inventory_actions_api,NULL);
    pe_service_publish("equipment_effects",1,&g_pe_equipment_effects_api,NULL);
    extern const PeEquipmentGuardApi g_pe_equipment_guard_api;
    pe_service_publish("equipment_guard",1,&g_pe_equipment_guard_api,NULL);
    pe_service_publish("catalog_entries",1,&g_pe_catalog_entries_api,NULL);
    pe_service_publish("economy_shop",1,&g_pe_economy_shop_api,NULL);
    pe_service_publish("economy_policy",1,&g_pe_economy_policy_api,NULL);
    pe_tex_host_pe1_install();
    pe_imported_saves_install();   /* pe_imported_saves.h: imported games' saves on PE's cards */
    pe_main_menu_rows_install();   /* main_menu_rows_api.h: rows left out of Aya's menu */
    pe_kit_pe1_publish();   /* pe_kit_pe1.h: the game's own functions, for mods built elsewhere */
    s_save_committed_event = pe_event_id(PE_EVENT_SAVE_COMMITTED);
    pe_save_committed_listener = pe_announce_save_committed;
    pe_mod_core_start_mods(pe_plugins_mods(g_pe_mods));
    pe_registry_seal();          /* every mod has started: the definitions they declared are judged now */
    if (pe_mod_core_all(0)) {                              /* off: nothing but F1 touches the game */
        pe_main_menu_init();
        pe_equip_sync_init();
        pe_present_install();
        pe_preview_gpu_install();
    }
    pe_save_install();                           /* always: a save made with mods off keeps their data too */
    pe_debug_control_install();                  /* only with PE_DEBUG_CONTROL set: test scripts */
    if (pe_mod_interactive()) pe_panel_install();
    pe_mod_core_start();                         /* inactive mods' handlers stay registered, skipped */
}

int pe_host_init(const PeHookInit *init) {
#ifdef PE_PS5_PLUGINS
    const char *slash;
    /* Never fall back to cwd when an invalid/oversized preference directory
     * cannot fit the host's existing bounded path storage. */
    if (!init || !init->prefs_file || init->prefs_file[0] != '/' ||
        !(slash = strrchr(init->prefs_file, '/')) ||
        (size_t)(slash - init->prefs_file + 1) >= PE_MOD_PREFS_DIR_MAX) {
        fprintf(stderr, "[mods] PS5 host disabled: invalid absolute preferences path\n");
        return -1;
    }
#endif
    if (!pe_mod_core_started()) pe_host_start(init);
    return 0;
}

static const char *pe_hook_name(int id) {
    static const char *const names[PE_HOOK_COUNT] = {
        [PE_HOOK_INIT] = "init",
        [PE_HOOK_SCENE_START] = "scene start",
        [PE_HOOK_SCENE_END] = "scene end",
        [PE_HOOK_FRAME] = "frame",
        [PE_HOOK_BATTLE_UPDATE] = "battle update",
        [PE_HOOK_ENEMY_HIT] = "enemy hit",
        [PE_HOOK_SPELL] = "spell",
        [PE_HOOK_HELP_TEXT] = "help text",
        [PE_HOOK_BATTLE_REWARDS] = "battle rewards",
        [PE_HOOK_INV_COMMAND] = "inventory command",
        [PE_HOOK_ITEM_ADD] = "item add",
        [PE_HOOK_STEAL] = "steal",
        [PE_HOOK_SAVE_WRITE] = "save write",
        [PE_HOOK_SAVE_READ] = "save read",
        [PE_HOOK_ITEM_COUNT] = "item count",
        [PE_HOOK_SLOT_ROW] = "slot row",
        [PE_HOOK_TOOL_TRANSFER] = "tool transfer",
        [PE_HOOK_PAD_READ] = "pad read",
        [PE_HOOK_LIST_ROWS] = "list rows",
        [PE_HOOK_MAIN_MENU_ACTION] = "main menu action",
        [PE_HOOK_SCRIPT_RANDOM] = "script random",
        [PE_HOOK_PLAYER_MOVE] = "player move",
        [PE_HOOK_PAD_MAP] = "pad map",
        [PE_HOOK_ACTOR_STEP] = "actor step",
        [PE_HOOK_ITEM_USE] = "item use",
        [PE_HOOK_TEXT_LOOKUP] = "text lookup",
        [PE_HOOK_INVENTORY_SORTED] = "inventory sorted",
        [PE_HOOK_INVENTORY_HEADER] = "inventory header",
        [PE_HOOK_EQUIP_EFFECT] = "equip effect",
        [PE_HOOK_TEXTBOXES] = "textboxes",
        [PE_HOOK_ITEM_ACTIONS] = "item actions",
        [PE_HOOK_MAIN_MENU_ICON] = "main menu icon",
        [PE_HOOK_ENEMY_HIT_END] = "enemy hit end",
        [PE_HOOK_PLAYER_BANK] = "player bank",
        [PE_HOOK_INVENTORY_ROW] = "inventory row",
        [PE_HOOK_POWER_AVAILABLE] = "power available",
        [PE_HOOK_POWER_COST] = "power cost",
        [PE_HOOK_PLAYER_ROWS] = "player rows",
        [PE_HOOK_PLAYER_TEXTURES] = "player textures",
        [PE_HOOK_FRAME_DRAWN] = "frame drawn",
        [PE_HOOK_NEW_GAME] = "new game",
        [PE_HOOK_TEXT_PAGE] = "text page",
        [PE_HOOK_TIM_UPLOAD] = "tim upload",
        [PE_HOOK_TEXT_GLYPH] = "text glyph",
        [PE_HOOK_ITEM_REMOVE] = "item remove",
        [PE_HOOK_INVENTORY_REBUILD] = "inventory rebuild",
        [PE_HOOK_STORAGE_TRANSFER] = "storage transfer",
        [PE_HOOK_SLOT_DRAWN] = "slot drawn",
        [PE_HOOK_HP_LOSS] = "hp loss",
        [PE_HOOK_EQUIPMENT_GUARD] = "equipment guard",
        [PE_HOOK_TITLE_FRAME] = "title frame",
        [PE_HOOK_TEXT_STRETCH] = "text stretch",
        [PE_HOOK_TEXT_LETTER] = "text letter",
        [PE_HOOK_TEXT_SCRIPT] = "text script",
        [PE_HOOK_DISC_READ] = "disc read",
        [PE_HOOK_AT_CHARGE] = "at charge",
        [PE_HOOK_PLAYER_ACTION_END] = "player action end",
        [PE_HOOK_PLAYER_ACTION] = "player action",
        [PE_HOOK_BATTLE_HUD] = "battle hud",
        [PE_HOOK_ENEMY_DAMAGE] = "enemy damage",
        [PE_HOOK_TARGET_PREVIEW] = "target preview",
        [PE_HOOK_PE_RECOVERY] = "pe recovery",
        [PE_HOOK_ACTION_MODE] = "action mode",
        [PE_HOOK_PLAYER_ACTION_CANCEL] = "player action cancel",
        [PE_HOOK_ENEMY_EFFECT] = "enemy effect",
        [PE_HOOK_SPELL_DONE] = "spell done",
        [PE_HOOK_STEAL_RESULT] = "steal result",
        [PE_HOOK_AUTO_MEDICINE] = "auto medicine",
        [PE_HOOK_ACTOR_RENDER] = "actor render",
        [PE_HOOK_FIELD_BACKGROUND] = "field background",
        [PE_HOOK_FIELD_FOREGROUND] = "field foreground",
        [PE_HOOK_FIELD_CAMERA] = "field camera",
        [PE_HOOK_FIELD_MOVE] = "field movement",
        [PE_HOOK_ITEM_ACTIONS_READY] = "item actions ready",
        [PE_HOOK_ITEM_ACTION_ROW] = "item action row",
        [PE_HOOK_QUICK_SEND_STACK] = "quick send stack",
        [PE_HOOK_MIRROR_MODEL] = "mirror model",
        [PE_HOOK_ENEMY_FIELD] = "enemy field",
        [PE_HOOK_ENEMY_POWER] = "enemy power",
        [PE_HOOK_FIELD_WEAPON_DRAW] = "field weapon draw",
        [PE_HOOK_HELD_WEAPON] = "held weapon",
        [PE_HOOK_CUTSCENE_WEAPON_POSE] = "cutscene weapon pose",
        [PE_HOOK_FIELD_WEAPON_POSE] = "field weapon pose",
        [PE_HOOK_EQUIP_ROW] = "equip row",
        [PE_HOOK_EX_POST_RESET] = "ex post reset",
        [PE_HOOK_MOVE_RESOLVED] = "move resolved",
        [PE_HOOK_ENEMY_AI_DECISION] = "enemy ai decision",
        [PE_HOOK_TUNE_UP_COUNTS] = "tune-up counts",
        [PE_HOOK_SCRIPT_PAD] = "script pad",
        [PE_HOOK_SAVE_INVENTORY] = "save inventory",
        [PE_HOOK_TITLE_UI] = "title ui",
        [PE_HOOK_PLAYER_DEFEAT] = "player defeat",
        [PE_HOOK_WEAPON_FIRED] = "weapon fired",
        [PE_HOOK_VRAM_UPLOAD] = "vram upload",
        [PE_HOOK_BP_PRICE] = "bp price",
        [PE_HOOK_AMMO_POOL] = "ammo pool",
        [PE_HOOK_WEAPON_SHOT] = "weapon shot",
        [PE_HOOK_EFFECT_PICTURE] = "effect picture",
        [PE_HOOK_MENU_DRAW] = "menu draw",
    };
    return id >= 0 && id < PE_HOOK_COUNT && names[id] ? names[id] : "?";
}

int pe_hook_dispatch(int id, void *ctx) {
    int handled;
    if (id >= PE_EVENT_FIRST) return pe_event_emit(id, ctx);
    if (!pe_mod_core_started()) return 0;
    if (pe_mod_core_enter(id) < 0) return -1;
    if (id == PE_HOOK_FRAME && pe_free_field()) {
        const PeApiNative *native = pe_api_native();
        if(native->inventory && native->bag_limit) {
            short *lists[3] = {native->inventory->slots, native->inventory->storage, native->inventory->specialStorage};
            int limit = native->bag_limit();
            unsigned sizes[3] = {limit < 0 ? 0u : limit > 50 ? 50u : (unsigned)limit, 100, 82};
            pe_extension_refill_stacks(lists, sizes);
            if (!pe_mod_is_running("pe_stacks")) pe_save_refill_legacy_stacks(lists, sizes);
        }
    }
    if (id == PE_HOOK_SAVE_WRITE && ctx) {
        if (pe_chrysler_save_capture() < 0) {
            pe_mod_core_leave();
            pe_toast("Cannot save Chrysler floor data; previous save kept");
            return -1;
        }
        int result = pe_save_begin_write();
        if (result < 0) { pe_mod_core_leave(); pe_save_report_refusal(result); return result; }
    }
    /* The mods' saved records go back before any mod's own load handler sees the save. */
    if (id == PE_HOOK_SAVE_READ && ctx) {
        const char *alone = pe_save_wants_alone((const uint8_t *)ctx);
        if (alone) pe_mod_stand_alone(alone);    /* first: the other mods' records load as off */
        pe_save_on_read((const uint8_t *)ctx);
        pe_extension_apply_load();
        pe_chrysler_save_restore();
        pe_inventory_api_loaded(); pe_shop_api_loaded(); pe_economy_policy_reset();
        pe_profile_transactions_loaded();
    }
    /* A new game: every record resets, and nothing carries over, before any mod hears of it. */
    if (id == PE_HOOK_NEW_GAME) { pe_save_new_game(); pe_extension_new_game(); pe_chrysler_save_restore(); pe_shop_api_loaded(); pe_economy_policy_reset(); }
    handled = pe_mod_core_run(id, ctx, id != PE_HOOK_NEW_GAME);
    /* After every mod's own save handler: the records go into the save. */
    if (id == PE_HOOK_SAVE_WRITE && ctx) {
        pe_inventory_api_before_save();
        if (pe_extension_stage() < 0) {
            pe_save_abort_write(); pe_mod_core_leave();
            pe_toast("Cannot save mod extension data; previous save kept"); return -1;
        }
        int result = pe_save_finish_write((uint8_t *)ctx);
        if (result < 0) { pe_extension_cancel(); pe_mod_core_leave(); pe_save_report_refusal(result); return result; }
    }
    /* The EX Game starts with this script command; the title's New Game sends PE_HOOK_NEW_GAME
     * itself. Mods hear both the one way. */
    if (!handled && id == PE_HOOK_INV_COMMAND && ctx && ((const PeHookInvCommand *)ctx)->command == PE_INV_CMD_START_NEW_GAME)
        pe_hook_dispatch(PE_HOOK_NEW_GAME, &(PeHookNewGame){PE_NEW_GAME_EX});
    pe_mod_core_leave();
    return handled;
}

/* ---- crash report room snapshot: save tail ----
 * The host's records fill the block as a real save would write them (pe_save.h), from memory: no
 * mod code runs, so no mod's save handler runs each room. Called when a room starts, on
 * the game thread, never inside the crash handler. Not while mod code is running, since its data
 * may be half changed. */
int pe_mod_snapshot_save_tail(unsigned char *block) {
    if (pe_mod_core_call_depth()) return -1;
    return pe_save_try_crash_tail(block);
}

/* ---- crash report Mods section (runs inside the crash handler: reads only) ---- */

void pe_mod_crash_describe(char *out, size_t size, int on_game_thread) {
    size_t n = 0;
    int i, depth = pe_mod_core_call_depth() < PE_MOD_MAX_CALLS ? pe_mod_core_call_depth() : PE_MOD_MAX_CALLS;
#define PE_OUT(...) \
    do { \
        int w_ = n < size ? snprintf(out + n, size - n, __VA_ARGS__) : 0; \
        if (w_ > 0) n += (size_t)w_ < size - n ? (size_t)w_ : size - n - 1; \
    } while (0)

    PE_OUT("Mod API %d, mod host %s, All mods %s\r\n", PE_MOD_API_VERSION, pe_mod_core_started() ? "started" : "not started yet",
           pe_mod_core_all(0) ? "on" : pe_mod_core_running_count() ? "off (only Language packs and Font ran)" : "off (mods did not touch the game)");
    for (i = 0; i < pe_mod_core_count(); i++) {
        const PeMod *mod = pe_mod_core_mod(i);
        PE_OUT("  %s: %s\r\n", mod->name, pe_mod_core_note(i)[0] ? pe_mod_core_note(i) : mod->id);
        if (pe_mod_core_crash_text(i)[0]) PE_OUT("    %s\r\n", pe_mod_core_crash_text(i));   /* pe_mod_crash_note */
    }

    if (!depth) {
        PE_OUT("Mod code running at the crash: none.%s\r\n",
               pe_mod_core_all(0) ? " A mod can still have changed game data earlier: if this repeats, try the same steps "
                          "with All mods off." : "");
    } else {
        const char *mod_id = NULL, *what = NULL, *detail = NULL, *m, *w, *d;
        pe_mod_core_call(depth - 1, &mod_id, &what, &detail);
        PE_OUT("Mod code running at the crash%s (innermost first):\r\n",
               on_game_thread ? "" : " on the game thread (the crash itself was on another thread)");
        for (i = depth - 1; i >= 0; i--)
            if (pe_mod_core_call(i, &m, &w, &d))
                PE_OUT("  %s (%s): %s%s%s\r\n", pe_mod_core_label(m), m ? m : "host", w, d ? " " : "", d ? d : "");
        if (pe_mod_core_call_depth() > PE_MOD_MAX_CALLS) PE_OUT("  (%d more calls not kept)\r\n", pe_mod_core_call_depth() - PE_MOD_MAX_CALLS);
        if (on_game_thread && mod_id && strcmp(mod_id, "host") && strcmp(mod_id, "menu"))
            PE_OUT("Most likely cause: the mod \"%s\" (%s), in its %s%s%s. The call stack below shows which of its "
                   "functions.\r\n", pe_mod_core_label(mod_id), mod_id, what, detail ? " " : "", detail ? detail : "");
    }

    /* Saved F1 rows (pe_mods.ini), read directly so no mod code runs here. */
    int settings = 0;
    PE_OUT("Mod settings (F1, saved in pe_mods.ini):\r\n");
    for (i = 0; i < pe_menu_row_count(); i++) {
        const PeMenuRow *row = pe_menu_row(i);
        if (!row || !row->value) continue;
        const int v = *row->value;
        switch (row->kind) {
        case PE_ROW_TOGGLE:
            PE_OUT("  %s/%s = %s\r\n", row->page, row->label, v ? "On" : "Off");
            break;
        case PE_ROW_CHOICE:
            PE_OUT("  %s/%s = %s\r\n", row->page, row->label,
                   v >= 0 && (unsigned)v < row->count ? row->names[v] : "?");
            break;
        case PE_ROW_INT:
            PE_OUT("  %s/%s = %d\r\n", row->page, row->label, v);
            break;
        case PE_ROW_DYNAMIC_CHOICE:
            PE_OUT("  %s/%s = choice %d\r\n", row->page, row->label, v);
            break;
        default:
            continue;
        }
        settings++;
    }
    if (!settings) PE_OUT("  none\r\n");
    PE_OUT("Mods' save data (the room snapshot): ");
    pe_save_crash_describe(out, size, &n);
#undef PE_OUT
}

int pe_mod_snapshot_recovery(const unsigned char*native,unsigned size,PeModRecoverySnapshot*out){
    if(pe_mod_core_call_depth()||pe_mod_core_dispatch_depth()||!pe_mod_core_started()||pe_reg_callback_active())return -1;
    return pe_recovery_snapshot_capture(native,size,out);
}

#if PE_NATIVE_STATE_CPU_COMPONENTS
#include <stdint.h>
#include "pe_state_mod_contract.h"
extern int pe_mod_state_panel_closed(void);
extern int pe_main_menu_state_empty(void);
extern int pe_present_state_empty(void);
extern int pe_save_state_idle(void);
#if PE_NATIVE_STATE_ASSISTS
extern int pe_assists_state_options(uint32_t [3]);
#endif
#if PE_NATIVE_STATE_QOL
#include "pe_checkpoint_qol.h"
#endif
#if PE_NATIVE_STATE_ECONOMY
#include "pe_checkpoint_economy.h"
#endif
#if PE_NATIVE_STATE_COLLECTION
#include "pe_checkpoint_collection.h"
#endif
#if PE_NATIVE_STATE_REBALANCE
#include "pe_checkpoint_rebalance.h"
#endif
extern int pe_save_checkpoint_walk(const unsigned char *,unsigned char *,size_t,int);
extern void pe_equip_sync_state_invalidate(void);
static int s_state_blocker;
static const char*s_state_blocker_mod;
static char s_state_blocker_text[128];
int pe_mod_state_options(uint32_t out[4]){s_state_blocker=0;s_state_blocker_mod=0;
#define STATE_DENY(reason) do{s_state_blocker=(reason);return 0;}while(0)
 if(!out||!pe_mod_core_started())STATE_DENY(1);if(pe_mod_core_call_depth()||pe_mod_current())STATE_DENY(2);if(!pe_mod_state_panel_closed())STATE_DENY(3);if(!pe_save_state_idle())STATE_DENY(4);
 for(int i=0;i<pe_mod_core_count();i++){const char *id=pe_mod_core_mod(i)->id;if(strcmp(id,"pe_assists")&&strcmp(id,"pe_qol")&&strcmp(id,"pe_rebalance")&&strcmp(id,"pe_economy")&&strcmp(id,"pe_collection"))STATE_DENY(5);}
 {const char *id;int on;for(int i=0;pe_mod_core_handler(i,&id,&on);i++)if(on&&id){if(strcmp(id,"host")&&strcmp(id,"menu")&&strcmp(id,"present")&&strcmp(id,"pe_assists")
#if PE_NATIVE_STATE_QOL
 &&strcmp(id,"pe_qol")
#endif
#if PE_NATIVE_STATE_ECONOMY
 &&strcmp(id,"pe_economy")
#endif
#if PE_NATIVE_STATE_COLLECTION
 &&strcmp(id,"pe_collection")
#endif
#if PE_NATIVE_STATE_REBALANCE
 &&strcmp(id,"pe_rebalance")
#endif
 ){s_state_blocker_mod=id;STATE_DENY(6);}}}
 if(!pe_mod_core_all(1)&&!pe_mod_core_all(0)&&!pe_mod_core_running_count()){out[0]=out[1]=out[2]=out[3]=0;return 1;}
 if(!pe_mod_core_all(1)||!pe_mod_core_all(0))STATE_DENY(6);
 for(int i=0;i<pe_mod_core_count();i++)if(pe_mod_core_on(i,0)!=pe_mod_core_on(i,1))STATE_DENY(10);
 unsigned mask=0;for(int i=0;i<pe_mod_core_running_count();i++){const PeMod*const run=pe_mod_core_running(i);if(!strcmp(run->id,"pe_assists"))mask|=1u;
#if PE_NATIVE_STATE_QOL
 else if(!strcmp(run->id,"pe_qol"))mask|=2u;
#endif
#if PE_NATIVE_STATE_ECONOMY
 else if(!strcmp(run->id,"pe_economy"))mask|=4u;
#endif
#if PE_NATIVE_STATE_COLLECTION
 else if(!strcmp(run->id,"pe_collection"))mask|=8u;
#endif
#if PE_NATIVE_STATE_REBALANCE
 else if(!strcmp(run->id,"pe_rebalance"))mask|=16u;
#endif
 else {s_state_blocker_mod=run->id;STATE_DENY(6);}}
 if(!pe_main_menu_state_empty()||!pe_present_state_empty())STATE_DENY(7);
 out[0]=2u|(mask<<8);out[1]=out[2]=out[3]=0;
#if PE_NATIVE_STATE_ASSISTS
 if((mask&1)&&!pe_assists_state_options(out+1))STATE_DENY(8);
#else
 if(mask&1)STATE_DENY(5);
#endif
#if PE_NATIVE_STATE_QOL
 if((mask&2)&&!pe_qol_checkpoint_ready())STATE_DENY(9);
#endif
#if PE_NATIVE_STATE_ECONOMY
 if((mask&4)&&!pe_economy_checkpoint_ready())STATE_DENY(11);
#endif
#if PE_NATIVE_STATE_COLLECTION
 if((mask&8)&&!pe_collection_checkpoint_ready())STATE_DENY(12);
#endif
#if PE_NATIVE_STATE_REBALANCE
 if((mask&16)&&!pe_rebalance_checkpoint_ready())STATE_DENY(13);
#endif
 return 1;
#undef STATE_DENY
}
const char *pe_mod_state_blocker(void){uint32_t exact[4];if(pe_mod_state_options(exact))return "Experimental current-room checkpoint";switch(s_state_blocker){case 1:return "Mods host is not initialized";case 2:return "A mod callback is still running";case 3:return "Close the Mods panel before checkpointing";case 4:return "Pending or live mod-save data is not checkpoint-owned";case 5:return "This build contains an unowned mod; use the supported mod list";case 6:if(s_state_blocker_mod){snprintf(s_state_blocker_text,sizeof s_state_blocker_text,"%s still needs checkpoint ownership",s_state_blocker_mod);return s_state_blocker_text;}return "The current startup mod configuration is not checkpoint-owned";case 7:return "Close the custom mod screen or picture first";case 9:return "Finish the QOL inventory/key-screen job first";case 10:return "A mod activation change is pending; restore it or restart";case 13:
#if PE_NATIVE_STATE_REBALANCE
return pe_rebalance_checkpoint_blocker();
#else
return "Rebalance checkpoint ownership is not included";
#endif
case 12:
#if PE_NATIVE_STATE_COLLECTION
return pe_collection_checkpoint_blocker();
#else
return "Collection ownership is not included in this build";
#endif
case 11:return "Finish the Economy/Wayne menu or item-list transaction first";default:return "Assist settings are invalid";}}
int pe_mod_state_walk(const unsigned char *in,unsigned char *out,size_t bytes,int apply){
 if(bytes!=PE_MOD_STATE_BYTES||(!in&&!out))return 0;uint32_t exact[4];if(!pe_mod_state_options(exact))return 0;
 if(apply&&(!in||!pe_mod_state_walk(in,0,bytes,0)))return 0;
 unsigned caps=0;
#if PE_NATIVE_STATE_QOL
 caps|=1u;
#endif
#if PE_NATIVE_STATE_ECONOMY
 caps|=2u;
#endif
#if PE_NATIVE_STATE_COLLECTION
 caps|=4u;
#endif
#if PE_NATIVE_STATE_REBALANCE
 caps|=8u;
#endif
 if(out){memset(out,0,bytes);memcpy(out,PE_MOD_STATE_MAGIC,8);for(unsigned i=0;i<4;i++)out[8+i]=(unsigned char)(PE_MOD_STATE_BYTES>>(i*8));out[12]=(unsigned char)caps;}
 else if(memcmp(in,PE_MOD_STATE_MAGIC,8)||((uint32_t)in[8]|(uint32_t)in[9]<<8|(uint32_t)in[10]<<16|(uint32_t)in[11]<<24)!=PE_MOD_STATE_BYTES||in[12]!=caps||in[13]||in[14]||in[15])return 0;
 if(!pe_save_checkpoint_walk(in?in+16:0,out?out+16:0,1536,apply))return 0;
#if PE_NATIVE_STATE_QOL
 if(!pe_qol_checkpoint_walk(in?in+1552:0,out?out+1552:0,512,apply))return 0;
#else
 if(in)for(unsigned i=1552;i<2064;i++)if(in[i])return 0;
#endif
#if PE_NATIVE_STATE_ECONOMY
 if(!pe_economy_checkpoint_walk(in?in+2064:0,out?out+2064:0,4096,apply))return 0;
#else
 if(in)for(unsigned i=2064;i<6160;i++)if(in[i])return 0;
#endif
#if PE_NATIVE_STATE_COLLECTION
 if(!pe_collection_checkpoint_walk(in?in+6160:0,out?out+6160:0,1024,apply))return 0;
#else
 if(in)for(unsigned i=6160;i<7184;i++)if(in[i])return 0;
#endif
#if PE_NATIVE_STATE_REBALANCE
 if(!pe_rebalance_checkpoint_walk(in?in+7184:0,out?out+7184:0,3088,apply))return 0;
#else
 if(in)for(unsigned i=7184;i<PE_MOD_STATE_BYTES;i++)if(in[i])return 0;
#endif
 return 1;
}
int pe_mod_state_idle(void){uint32_t exact[4];return pe_mod_state_options(exact);}
void pe_mod_state_after_restore(void){/* Pure derived-cache reset on both target and rollback outcomes. */pe_equip_sync_state_invalidate();}
#endif

#ifdef PE_PS5_GPU_NATIVE
int pe_mod_master_active_now(void){return pe_mod_core_all(1);}
int pe_mod_master_requested(void){return pe_mod_core_all(0);}
void pe_mod_master_toggle_next_launch(void){if(pe_mod_core_request_all(!pe_mod_core_all(0))<0)return;pe_mod_manage_refresh();pe_menu_save_settings();}
int pe_mod_request_assists_only(void){if(pe_mod_core_request_all(pe_mod_core_all(0))<0)return 0;int found=0;for(int i=0;i<pe_mod_core_count();i++)if(!strcmp(pe_mod_core_mod(i)->id,"pe_assists"))found=1;if(!found)return 0;for(int i=0;i<pe_mod_core_count();i++)pe_mod_core_request(i,!strcmp(pe_mod_core_mod(i)->id,"pe_assists"));pe_mod_core_request_all(1);pe_mod_manage_refresh();pe_menu_save_settings();return 1;}
#endif
