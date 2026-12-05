/* Phone Calls: after Aya saves at a phone, she can stay on the line for a short call.
 * See pe_phone.h for the files; pe_phone_spot.c and pe_phone_flow.c for how it works in the game;
 * README.txt in the player's pe_calls folder (pe_phone_readme) for how calls are written. */
#include <stdio.h>
#include <string.h>

#include "pe_mod_host.h"
#include "pe_mod_menu.h"
#include "pe_phone.h"

#define PE_PHONE_PAGE "Phone Calls"
#define PE_PAGE_LOG   "Call log"
#define PE_PAGE_WRITE "Writing calls"

static int s_mode = PE_PHONE_ASK;
static int s_tone = PE_TONE_MIXED;
static int s_sounds = 1;
static int s_unsaved = 1;                 /* ask after a phone use with no save too (No, or backing out) */
static int s_preview;                     /* 0: a call picked as usual; n: call n-1 */
static int s_log_pick;                    /* selected entry in Call log */
static const char *const k_modes[] = {"Ask after saving", "Always call", "Off"};
static const char *const k_tones[] = {"Mixed", "Serious only", "Funny only"};

int pe_phone_mode(void) { return s_mode; }
int pe_phone_sounds_on(void) { return s_sounds; }
int pe_phone_unsaved_on(void) { return s_unsaved; }
/* ---- pool switches (the design's 5.4) ----
 * A pool with "switch = Label" gets an F1 row, saved under phone.pool.<name> so rewording the label
 * keeps the choice. Rows are made at start from the files read then; a switch added later (Reload
 * calls) uses its default until the next start. */
#define PE_PHONE_SWITCHES 16

static struct { char name[64]; char key[80]; int on; } s_switch[PE_PHONE_SWITCHES];
static int s_switch_count;

static int pe_switch_at(const char *pool) {
    int i;
    for (i = 0; pool && i < s_switch_count; ++i) if (!strcmp(s_switch[i].name, pool)) return i;
    return -1;
}

int pe_phone_switch_on(const char *pool) {
    const PePhonePool *p;
    const int at = pe_switch_at(pool);
    if (at >= 0) return s_switch[at].on;
    p = pe_phone_store_pool(pe_phone_packs_store(), pool);
    return !p || !p->switch_label || p->switch_default;          /* new since start: its default */
}

static int pe_crossovers_on(void) { return pe_phone_switch_on("crossover"); }   /* "phone.crossovers", as before */

static void pe_register_switches(void) {
    const PePhoneStore *st = pe_phone_packs_store();
    int i;
    for (i = 0; i < st->pool_count; ++i) {
        const PePhonePool *p = &st->pools[i];
        if (!p->switch_label || pe_switch_at(p->name) >= 0) continue;
        if (s_switch_count >= PE_PHONE_SWITCHES) {
            pe_mod_log(PE_PHONE_MOD_ID, "pool %s: no room for more F1 switches (%d at most)", p->name, PE_PHONE_SWITCHES);
            continue;
        }
        snprintf(s_switch[s_switch_count].name, sizeof s_switch[0].name, "%s", p->name);
        snprintf(s_switch[s_switch_count].key, sizeof s_switch[0].key, "phone.pool.%s", p->name);
        s_switch[s_switch_count].on = p->switch_default;
        pe_menu_register_toggle_key(0, s_switch[s_switch_count].key, p->switch_label,
                                    p->switch_help ? p->switch_help : "Calls in this pool can come up.",
                                    &s_switch[s_switch_count].on, NULL);
        ++s_switch_count;
    }
}

/* After Reload calls: switches the files added or changed since start wait for a restart. */
static int pe_switches_waiting(void) {
    const PePhoneStore *st = pe_phone_packs_store();
    int i, n = 0;
    for (i = 0; i < st->pool_count; ++i)
        if (st->pools[i].switch_label && pe_switch_at(st->pools[i].name) < 0) {
            pe_mod_log(PE_PHONE_MOD_ID, "pool %s: its switch shows in F1 after a restart (until then: %s)", st->pools[i].name,
                       st->pools[i].switch_default ? "on" : "off");
            ++n;
        }
    return n;
}

int pe_phone_tone_mask(void) {
    if (s_tone == PE_TONE_SERIOUS) return 1 << PE_CALL_SERIOUS;
    if (s_tone == PE_TONE_FUNNY) return 1 << PE_CALL_FUNNY;
    return (1 << PE_CALL_SERIOUS) | (1 << PE_CALL_FUNNY);
}

/* ---- F1 rows ---- */

static void pe_forget(void) {
    pe_phone_calls()->reset();
    pe_toast("Phone: this save's heard calls forgotten (kept at the next save)");
}

static void pe_info_last(char *out, unsigned size) { pe_phone_game(NULL)->spot_status(out, size); }
static void pe_info_calls(char *out, unsigned size) {
    const char *kept = pe_phone_kept_status();
    if (*kept) snprintf(out, size, "%d calls, %d problem(s). %s", pe_phone_calls_count(), pe_phone_packs_problems(), kept);
    else snprintf(out, size, "%d calls, %d problem(s), %u one-time heard", pe_phone_calls_count(),
                  pe_phone_packs_problems(), pe_phone_heard_count());
}
static void pe_info_update(char *out, unsigned size) {
    const int fallbacks = pe_phone_packs_fallbacks();
    if (pe_phone_packs_old_pe1()) snprintf(out, size, "Your old pe1.txt plays: Upgrade call files moves it into pe1");
    else if (fallbacks) snprintf(out, size, "%s; %d of your edits broken, the game's own used", pe_phone_packs_update_status(), fallbacks);
    else snprintf(out, size, "%s", pe_phone_packs_update_status());
}

static void pe_info_phones(char *out, unsigned size) {
    const PePhoneStore *st = pe_phone_packs_store();
    snprintf(out, size, "%d phones, %d areas, %d pools", st->point_count, st->area_count, st->pool_count);
}

static const PePhoneCall *pe_find_by_hash(uint32_t h) {
    int i, n = pe_phone_calls_count();
    for (i = 0; i < n; ++i) {
        const PePhoneCall *c = pe_phone_call_at(i);
        if (c && pe_phone_key_hash32(c->key) == h) return c;
    }
    return NULL;
}

static unsigned pe_log_count(void) {
    uint32_t keys[PE_KEPT_LOG];
    const int n = pe_phone_kept_log_list(pe_phone_kept_record(), keys, PE_KEPT_LOG);
    return n > 0 ? (unsigned)n : 1u;
}

static const char *pe_log_name(unsigned idx) {
    static char buf[96];
    uint32_t keys[PE_KEPT_LOG];
    const int n = pe_phone_kept_log_list(pe_phone_kept_record(), keys, PE_KEPT_LOG);
    const PePhoneCall *c;
    if (n <= 0) return "None heard yet";
    if ((int)idx >= n) return "?";
    c = pe_find_by_hash(keys[idx]);
    if (!c) { snprintf(buf, sizeof buf, "(removed call %08X)", keys[idx]); return buf; }
    snprintf(buf, sizeof buf, "%s: %s", c->caller, c->key);
    return buf;
}

static void pe_log_replay(void) {
    uint32_t keys[PE_KEPT_LOG];
    const int n = pe_phone_kept_log_list(pe_phone_kept_record(), keys, PE_KEPT_LOG);
    const PePhoneCall *c;
    if (n <= 0 || s_log_pick < 0 || s_log_pick >= n) { pe_toast("Phone: no call heard yet"); return; }
    c = pe_find_by_hash(keys[s_log_pick]);
    if (!c) { pe_toast("Phone: that call is no longer loaded"); return; }
    pe_phone_flow_debug(PE_PHONE_ALWAYS, c->key);
}

static void pe_write_report(void) {
    if (pe_phone_packs_write_report()) pe_toast("Phone: wrote pe_calls/report.txt");
    else pe_toast("Phone: couldn't write pe_calls/report.txt");
}

static void pe_upgrade(void) {
    char msg[96];
    int upgraded = 0, looked;
    if (pe_phone_flow_busy()) { pe_toast("Phone: not during a call"); return; }
    looked = pe_phone_packs_upgrade(&upgraded);
    if (looked < 0) { pe_toast("Phone: no pe_calls folder"); return; }
    (void)pe_phone_packs_load();
    s_preview = 0;
    if (upgraded) snprintf(msg, sizeof msg, "Phone: %d file(s) upgraded, see upgrade-report.txt", upgraded);
    else snprintf(msg, sizeof msg, "Phone: every call file is up to date");
    pe_toast(msg);
}

static void pe_reload(void) {
    char msg[96];
    int problems;
    if (pe_phone_flow_busy()) { pe_toast("Phone: not during a call"); return; }
    problems = pe_phone_packs_load();
    s_preview = 0;
    if (pe_switches_waiting()) snprintf(msg, sizeof msg, "Phone: %d calls; a new pool switch shows after a restart", pe_phone_calls_count());
    else if (problems) snprintf(msg, sizeof msg, "Phone: %d calls, %d problem(s): see pe_mods.log", pe_phone_calls_count(), problems);
    else snprintf(msg, sizeof msg, "Phone: %d calls loaded", pe_phone_calls_count());
    pe_toast(msg);
}

static void pe_open_folder(void) {
    if (!pe_phone_packs_open_folder()) pe_toast("Phone: couldn't open the pe_calls folder");
}

static unsigned pe_preview_count(void) { return (unsigned)pe_phone_calls_count() + 1u; }
static const char *pe_preview_name(unsigned i) {
    const PePhoneCall *c = i ? pe_phone_call_at((int)i - 1) : NULL;
    return i == 0 ? "Any (picked as usual)" : c ? c->key : "?";
}
static const char *pe_preview_key(void) {
    const PePhoneCall *c = s_preview ? pe_phone_call_at(s_preview - 1) : NULL;
    return c ? c->key : NULL;
}

static void pe_play_now(void) { pe_phone_flow_debug(PE_PHONE_ALWAYS, pe_preview_key()); }
static void pe_ask_now(void) { pe_phone_flow_debug(PE_PHONE_ASK, pe_preview_key()); }

static void pe_check(void) {
    const int bad = pe_phone_flow_check_calls();
    char msg[80];
    if (bad < 0) snprintf(msg, sizeof msg, "Phone: not now (no font yet, or a call is up)");
    else snprintf(msg, sizeof msg, "Phone: %d call(s) need a look (pe_mods.log)", bad);
    pe_toast(msg);
}

static int pe_phone_init(void) {
    pe_phone_game_register_builtin();
    pe_phone_service_register(PE_PHONE_MOD_ID);
    (void)pe_phone_calls()->add_condition("phone.crossovers", pe_crossovers_on);
    (void)pe_phone_packs_load();
    pe_phone_game(NULL)->init(PE_PHONE_MOD_ID);
    pe_phone_flow_register(PE_PHONE_MOD_ID);
    pe_phone_state_register();

    pe_menu_begin(PE_PHONE_PAGE);
    pe_menu_top_page(PE_PHONE_PAGE, "After saving at a phone, Aya can stay on the line for a short call.", 50);
    pe_menu_register_choice(0, "Phone calls",
                            "Ask after saving: \"Stay on the line?\" (No first). Always call: no question. Off: nothing.",
                            &s_mode, k_modes, 3);
    pe_menu_register_toggle(0, "Ask without saving too",
                            "Also ask after using a phone without saving (No to saving, or backing out of the save screen).",
                            &s_unsaved, NULL);
    pe_menu_register_choice(0, "Call tone", "Which calls can come up: the sensible ones, the silly ones, or both.",
                            &s_tone, k_tones, 3);
    pe_register_switches();                               /* the pools' switches: Crossover calls and any a file adds */
    pe_menu_register_toggle(0, "Phone sounds", "The phone's own sounds: picking up and dialling, then putting it down.",
                            &s_sounds, NULL);
    pe_menu_register_action(0, "Forget heard calls",
                            "This save forgets the calls it heard: one-time calls can come back.", pe_forget);
    pe_menu_register_info(0, "Last phone", "The last save phone seen: room, story value and day.", pe_info_last);
    pe_menu_register_info(0, "Calls", "Calls loaded, mistakes in the call files, one-time calls this save heard.", pe_info_calls);
    pe_menu_register_info(0, "Phones", "Phones, areas and pools defined across your call files.", pe_info_phones);
    pe_menu_register_info(0, "Call updates", "What this version changed in your pe_calls/pe1 (update-report.txt has every call).",
                          pe_info_update);

    pe_menu_page(PE_PAGE_LOG, "Calls heard this playthrough (newest first). Pick one to replay it.", 70);
    pe_menu_register_dynamic_choice(PE_PAGE_LOG, "Heard call", "Calls recorded in this save's call log.",
                                    &s_log_pick, PE_KEPT_LOG, pe_log_count, pe_log_name);
    pe_menu_register_action(PE_PAGE_LOG, "Replay call", "Play the call chosen above at the next free field moment.",
                            pe_log_replay);

    pe_menu_page(PE_PAGE_WRITE, "Your own calls: edit the text files in pe_calls, reload, try one.", 80);
    pe_menu_register_action(PE_PAGE_WRITE, "Open calls folder",
                            "The pe_calls folder beside your preferences: pe1 is the game's calls, README.txt how to write your own.",
                            pe_open_folder);
    pe_menu_register_action(PE_PAGE_WRITE, "Reload calls", "Read the call files again (no restart). Mistakes: pe_mods.log.",
                            pe_reload);
    pe_menu_register_dynamic_choice(PE_PAGE_WRITE, "Try call", "The call Play it now plays (Any: picked as usual).",
                                    &s_preview, 256, pe_preview_count, pe_preview_name);
    pe_menu_register_action(PE_PAGE_WRITE, "Play it now", "At the next free field moment, without saving: the call chosen above.",
                            pe_play_now);
    pe_menu_register_action(PE_PAGE_WRITE, "Ask now", "At the next free field moment: \"Stay on the line?\", then the call chosen above.",
                            pe_ask_now);
    pe_menu_register_action(PE_PAGE_WRITE, "Upgrade call files",
                            "Older call files to the new format (backups kept; upgrade-report.txt lists every change).",
                            pe_upgrade);
    pe_menu_register_action(PE_PAGE_WRITE, "Check calls", "Measure every call and check conditions, actions and links (pe_mods.log).",
                            pe_check);
    pe_menu_register_action(PE_PAGE_WRITE, "Write report", "Write pe_calls/report.txt: every day and phone, with exact chatter odds.",
                            pe_write_report);
    pe_menu_begin(0);
    return 0;
}

const PeMod pe_mod_pe_phone = {PE_PHONE_MOD_ID, "Phone Calls", "0.2", NULL, pe_phone_init, NULL};
