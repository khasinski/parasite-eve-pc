/* PE Enhancements: Wardrobe, Aya's costumes (bridge findings D8 §12, D9). F1 > PE Enhancements >
 * Wardrobe and a screen in Aya's menu. Until November 2026 part of the Collection (pe_collection);
 * its profile is imported from there once (pe_wardrobe_profile.c).
 *
 * The Wardrobe is a registry: costumes come from packs registered through the `costumes` service
 * (host/pe_services.h). Parasite Eve's own are the first pack (pe_pack_pe1_costumes.c). It needs no
 * other mod: buying uses Junk through the `junk` service when a mod publishes it (pe_economy). This
 * file: the mod, Junk and messages. */
#include <stdio.h>
#include <string.h>

#include "pe_mod_host.h"
#include "pe_mod_menu.h"
#include "pe_model.h"
#include "pe_pages.h"
#include "pe_wardrobe.h"
#include "weapon_look_api.h"

#define MOD_ID "pe_wardrobe"

static char s_said[96];

/* ---- Currency (defaults to "junk" for PE1; other games may set "bp", "points", or NULL) ---- */
static const PeJunkApi *pe_junk(void) {
    const char *svc = pe_wardrobe_host()->currency_service;
    return svc && *svc ? (const PeJunkApi *)pe_service_get(svc, 1) : NULL;
}

int pe_ward_junk_ready(char *why, unsigned size) {
    const PeJunkApi *j = pe_junk();
    const char *cur = pe_wardrobe_host()->currency_name ? pe_wardrobe_host()->currency_name : "Junk";
    if (!pe_wardrobe_host()->game_loaded()) { snprintf(why, size, "Load a game first (%s comes from it)", cur); return 0; }
    if (!j || !j->enabled()) { snprintf(why, size, "Turn on %s economy to buy", cur); return 0; }
    return 1;
}
unsigned pe_ward_junk(void) { const PeJunkApi *j = pe_junk(); return j && pe_wardrobe_host()->game_loaded() ? (unsigned)j->junk() : 0u; }
int pe_ward_spend(unsigned n) { const PeJunkApi *j = pe_junk(); return j && j->enabled() && j->spend(n); }

int pe_ward_refund(unsigned n) {
    const PeJunkApi *j = pe_junk();
    if (!j || !j->give || !j->junk) return 0;
    uint32_t before = j->junk();
    j->give(n);
    return j->junk() >= before && j->junk() - before == n;
}

void pe_ward_say(const char *text) {
    snprintf(s_said, sizeof s_said, "%s", text);
    pe_toast(text);
}
const char *pe_ward_last_said(void) { return s_said[0] ? s_said : "-"; }

static int pe_wardrobe_wearing(void) { return g_pe_costumes_api.worn && g_pe_costumes_api.worn() != NULL; }

static const char k_wardrobe_calls[] =
    "format = 2\n"
    "\n"
    "[defaults]\n"
    "needs = mod.pe_wardrobe wardrobe.wearing\n"
    "once = yes\n"
    "\n"
    "[pack wardrobe]\n"
    "title = Wardrobe Reactions\n"
    "author = PE Enhancements\n"
    "version = 1\n"
    "\n"
    "[daniel_outfit]\n"
    "caller = daniel\n"
    "kind = story\n"
    "tone = funny\n"
    "day = 2-5\n"
    "priority = 8\n"
    "them: Dollis. Half the precinct's asking where you found time to change outfits.\n"
    "aya: Long story, Daniel.\n"
    "them: Just make sure you can still run in it.\n"
    "\n"
    "[wayne_outfit]\n"
    "caller = wayne\n"
    "kind = story\n"
    "tone = funny\n"
    "day = 2-6\n"
    "priority = 7\n"
    "them: Armory, Wayne. Looking sharp out there, {name}.\n"
    "aya: Word travels fast.\n"
    "them: Baker's too busy to check the dress code today anyway.\n"
    "\n"
    "[cathy_outfit]\n"
    "caller = Cathy\n"
    "kind = chatter\n"
    "tone = serious\n"
    "day = 2-4\n"
    "them: 17th Precinct, Cathy. Glad you found something warmer to wear out there.\n"
    "aya: Thanks, Cathy. It's freezing tonight.\n";

static void pe_wardrobe_tick(void) {
    static int s_phone_tried;
    if (!s_phone_tried) {
        const PePhoneCallsApiV2 *v2 = (const PePhoneCallsApiV2 *)pe_service_get("phonecalls", 2);
        s_phone_tried = 1;
        if (v2) {
            (void)v2->add_condition("wardrobe.wearing", pe_wardrobe_wearing);
            (void)v2->add_file("wardrobe", "outfits.txt", k_wardrobe_calls);
        }
    }
    pe_ward_profile_tick();
}

/* ---- the mod ---- */
static void pe_reset(void) {
    if (pe_wardrobe_host()->in_battle()) { pe_ward_say("Reset wardrobe outside battle"); return; }
    pe_ward_profile_clear();
    pe_wardrobe_reset();
    pe_ward_profile_save();
    pe_ward_say("Wardrobe reset");
}

static int wardrobe_init(void) {
    pe_wardrobe_game_register_builtin();
    pe_ward_profile_load();
    pe_ward_profile_transactions_init();
    pe_service_publish("costumes", 1, &g_pe_costumes_api, MOD_ID);
    pe_wardrobe_register(MOD_ID);
    pe_wardrobe_host()->init(MOD_ID);
    pe_packs_scan();
    pe_packs_register();
    pe_model_skin_set_reader(pe_pack_read);          /* menu previews of pack costumes */
    pe_packs_page_register();
    pe_skin_target_register();                       /* F1 > Import builds costumes through it */
    static const PeWardrobePacksApi packs_api = {sizeof(PeWardrobePacksApi), pe_packs_add_new};
    pe_service_publish("wardrobe_packs", 1, &packs_api, MOD_ID);   /* ... and adds them without a restart */
    static const PeWeaponLookApi look_api = {sizeof(PeWeaponLookApi), pe_ward_weapon_look_hold, pe_ward_weapon_look_hide};
    pe_service_publish(PE_WEAPON_LOOK_SERVICE, PE_WEAPON_LOOK_SERVICE_VERSION, &look_api, MOD_ID);   /* a played game's own weapon */
    pe_menu_register_action(PE_PAGE_DEBUG_COLLECTION, "Reset wardrobe", "Forget all costume unlocks and the costume worn.", pe_reset);
    pe_menu_register_tick(pe_wardrobe_tick);
    return 0;
}

static void wardrobe_shutdown(void) { pe_ward_profile_tick(); }

const PeMod pe_mod_pe_wardrobe = {MOD_ID, "PE Enhancements: wardrobe", PE_ENHANCEMENTS_VERSION, NULL, wardrobe_init, wardrobe_shutdown};
