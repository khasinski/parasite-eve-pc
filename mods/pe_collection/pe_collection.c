/* PE Enhancements: Collection, the Bestiary (psxrecomp build's pe_collection.c; bridge findings
 * pe-skins-bestiary-design-2026-10-19.md). F1 > PE Enhancements > Collection. The Wardrobe was part
 * of it until November 2026 and is its own mod now (mods/pe_wardrobe; findings D8 §12, D9); the
 * mod id stays pe_collection, so players' settings and profile keep their names.
 *
 * The Collection is a registry: creatures come from packs registered through the `bestiary`
 * service (host/pe_services.h). Parasite Eve's own are the first pack (pe_pack_pe1.c); an import
 * from another game or a randomizer registers the same way. This file: the mod, Junk and
 * messages. */
#include <stdio.h>
#include <string.h>

#include "pe_collection.h"
#include "pe_game.h"
#include "pe_mod_host.h"
#include "pe_mod_menu.h"
#include "pe_pages.h"

#define MOD_ID "pe_collection"

static char s_said[96];

/* ---- Junk ---- */
static const PeJunkApi *pe_junk(void) { return (const PeJunkApi *)pe_service_get("junk", 1); }

int pe_col_junk_ready(char *why, unsigned size) {
    const PeJunkApi *j = pe_junk();
    if (!pe_game_loaded()) { snprintf(why, size, "Load a game first (Junk comes from it)"); return 0; }
    if (!j || !j->enabled()) { snprintf(why, size, "Turn on Junk economy to buy"); return 0; }
    return 1;
}
unsigned pe_col_junk(void) { const PeJunkApi *j = pe_junk(); return j && pe_game_loaded() ? (unsigned)j->junk() : 0u; }
int pe_col_spend(unsigned n) { const PeJunkApi *j = pe_junk(); return j && j->enabled() && j->spend(n); }

void pe_col_say(const char *text) {
    snprintf(s_said, sizeof s_said, "%s", text);
    pe_toast(text);
}
const char *pe_col_last_said(void) { return s_said[0] ? s_said : "-"; }

/* ---- testing Junk, beside the Bestiary's and the Wardrobe's testing rows ---- */
static int pe_junk_get(void) { return (int)pe_col_junk(); }
static int pe_junk_set(int n) {
    const PeJunkApi *j = pe_junk();
    const unsigned have = pe_col_junk();
    if (!j || !pe_game_loaded() || n < 0) return 0;
    if ((unsigned)n > have) j->give((unsigned)n - have);
    else if ((unsigned)n < have) (void)j->spend(have - (unsigned)n);
    return 1;
}
static void pe_junk_give(void) {
    char msg[64];
    if (!pe_col_junk_ready(msg, sizeof msg)) { pe_col_say(msg); return; }
    pe_junk()->give(1000);
    snprintf(msg, sizeof msg, "Junk %u", pe_col_junk());
    pe_col_say(msg);
}

static int pe_bestiary_studied(void) {
    int h, met = 0;
    if (!g_pe_bestiary_api.info || !g_pe_bestiary_api.state) return 0;
    for (h = 0; h < 128 && g_pe_bestiary_api.info(h); ++h)
        if (g_pe_bestiary_api.state(h) & PE_BESTIARY_MET) ++met;
    return met >= 3;
}

static const char k_collection_calls[] =
    "format = 2\n"
    "\n"
    "[defaults]\n"
    "needs = mod.pe_collection bestiary.studied\n"
    "once = yes\n"
    "\n"
    "[pack collection]\n"
    "title = Bestiary Field Notes\n"
    "author = PE Enhancements\n"
    "version = 1\n"
    "\n"
    "[maeda_notes]\n"
    "caller = maeda\n"
    "kind = story\n"
    "tone = serious\n"
    "day = 3-5\n"
    "priority = 9\n"
    "them: Maeda speaking. {name}, are you still keeping notes on the creatures?\n"
    "aya: Every one I run into.\n"
    "them: Good. Knowing how they react may save your life before this is over.\n"
    "\n"
    "[lab_samples]\n"
    "caller = Crime Lab\n"
    "kind = story\n"
    "tone = serious\n"
    "disc = 2\n"
    "priority = 8\n"
    "them: Crime lab. We got your field reports on the mutated animals.\n"
    "aya: Anything useful?\n"
    "them: More than anything we have here. Keep logging their weaknesses.\n";

static void pe_collection_tick(void) {
    static int s_phone_tried;
    if (!s_phone_tried) {
        const PePhoneCallsApiV2 *v2 = (const PePhoneCallsApiV2 *)pe_service_get("phonecalls", 2);
        s_phone_tried = 1;
        if (v2) {
            (void)v2->add_condition("bestiary.studied", pe_bestiary_studied);
            (void)v2->add_file("collection", "bestiary.txt", k_collection_calls);
        }
    }
    pe_profile_tick();
}

/* ---- the mod ---- */
static void pe_reset(void) {
    pe_profile_clear();
    pe_bestiary_reset();
    pe_profile_save();
    pe_col_say("Collection reset");
}

static int collection_init(void) {
    pe_profile_load();
    pe_profile_transactions_init();
    pe_service_publish("bestiary", 1, &g_pe_bestiary_api, MOD_ID);
    pe_menu_register_live_int(PE_PAGE_DEBUG_COLLECTION, "Junk", "Testing: Junk for buying Bestiary tiers.",
                              0, 99999, 100, pe_junk_get, pe_junk_set);
    pe_menu_register_action(PE_PAGE_DEBUG_COLLECTION, "Give 1000 Junk", "Testing: add 1000 Junk (Junk economy on).", pe_junk_give);
    pe_bestiary_register(MOD_ID);
    pe_bestiary_menu_register(MOD_ID);
    pe_pack_pe1_register();
    pe_menu_register_action(PE_PAGE_DEBUG_COLLECTION, "Reset collection", "Forget all Bestiary unlocks (the Wardrobe has its own reset).", pe_reset);
    pe_menu_register_tick(pe_collection_tick);
    return 0;
}

static void collection_shutdown(void) { pe_profile_tick(); }

const PeMod pe_mod_pe_collection = {MOD_ID, "PE Enhancements: collection", PE_ENHANCEMENTS_VERSION, NULL, collection_init, collection_shutdown};

#if PE_NATIVE_STATE_CPU_COMPONENTS
#include "pe_checkpoint_collection.h"
const char*pe_collection_checkpoint_blocker(void){unsigned char b[256];if(!pe_bestiary_menu_checkpoint_walk(0,b,0))return pe_bestiary_menu_checkpoint_blocker();if(!pe_wardrobe_menu_checkpoint_walk(0,b,0))return "Close the Wardrobe screen first";if(!pe_skin_checkpoint_walk(0,b,0))return "Custom skin or animation resources are not checkpoint-owned; restart with native clothing";if(!pe_wardrobe_checkpoint_walk(0,b,0))return "Finish the costume reload; external costume providers are not checkpoint-owned";return "Collection resource identity is not checkpoint-compatible";}
int pe_collection_checkpoint_ready(void){unsigned char b[256];if(!pe_profile_checkpoint_walk(0,b,0))return 0;if(!pe_bestiary_checkpoint_walk(0,b,0))return 0;if(!pe_wardrobe_checkpoint_walk(0,b,0))return 0;if(!pe_skin_checkpoint_walk(0,b,0))return 0;if(!pe_bestiary_menu_checkpoint_walk(0,b,0))return 0;if(!pe_wardrobe_menu_checkpoint_walk(0,b,0))return 0;return 1;}
int pe_collection_checkpoint_walk(const unsigned char*in,unsigned char*out,size_t bytes,int apply){if(bytes!=PE_COLLECTION_STATE_BYTES||(!in&&!out)||!pe_collection_checkpoint_ready())return 0;if(apply&&(!in||!pe_collection_checkpoint_walk(in,0,bytes,0)))return 0;if(out){memset(out,0,bytes);memcpy(out,"PECOL001",8);}else{if(memcmp(in,"PECOL001",8))return 0;for(unsigned i=8;i<16;i++)if(in[i])return 0;}size_t at=16;if(!pe_profile_checkpoint_walk(in?in+at:0,out?out+at:0,apply))return 0;at+=64;if(!pe_bestiary_checkpoint_walk(in?in+at:0,out?out+at:0,apply))return 0;at+=132;if(!pe_wardrobe_checkpoint_walk(in?in+at:0,out?out+at:0,apply))return 0;at+=16;if(!pe_skin_checkpoint_walk(in?in+at:0,out?out+at:0,apply))return 0;at+=24;if(!pe_bestiary_menu_checkpoint_walk(in?in+at:0,out?out+at:0,apply))return 0;at+=0;if(!pe_wardrobe_menu_checkpoint_walk(in?in+at:0,out?out+at:0,apply))return 0;at+=0;if(at>bytes)return 0;if(in)for(;at<bytes;at++)if(in[at])return 0;return 1;}
#endif
