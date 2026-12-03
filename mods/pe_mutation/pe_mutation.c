#include <stddef.h>

#include "pe_mutation.h"
#include "pe_hooks.h"
#include "pe_mod_host.h"
#include "pe_mod_menu.h"
#include "pe_pages.h"

#define PE_PAGE_MUTATION PE_PAGE_COMBAT "/Mitochondrial Mutation"

int g_pe_mut_enabled = 0;
int g_pe_mut_scope = PE_MUT_SCOPE_EX_AUTO;
int g_pe_mut_playthrough = PE_MUT_PLAYTHROUGH_EX;
int g_pe_mut_ex_intensity = PE_MUT_EX_STANDARD;
int g_pe_mut_active_casts = 1;
int g_pe_mut_sfx_mode = PE_MUT_SFX_MODE_IMPACT;
int g_pe_mut_indicators = 1;
int g_pe_mut_bp_bonus = 1;

static int mutation_init(void)
{
    static const char *const s_playthrough_names[PE_MUT_PLAYTHROUGH_COUNT] = {
        "EX Only",
        "Normal Only",
        "Both",
    };
    static const char *const s_scope_names[PE_MUT_SCOPE_COUNT] = {
        "Pilot (Day 2)",
        "EX Mode Auto",
        "EX + Chrysler Focus",
        "All Regular Fights",
    };
    static const char *const s_ex_intensity_names[PE_MUT_EX_INTENSITY_COUNT] = {
        "Standard",
        "Relentless",
    };
    static const char *const s_sfx_mode_names[PE_MUT_SFX_MODE_COUNT] = {
        "Off",
        "Impact Only",
        "All Cues",
    };

    g_pe_mut_enabled = 0;
    g_pe_mut_scope = PE_MUT_SCOPE_EX_AUTO;
    g_pe_mut_playthrough = PE_MUT_PLAYTHROUGH_EX;
    g_pe_mut_ex_intensity = PE_MUT_EX_STANDARD;
    g_pe_mut_active_casts = 1;
    g_pe_mut_sfx_mode = PE_MUT_SFX_MODE_IMPACT;
    g_pe_mut_indicators = 1;
    g_pe_mut_bp_bonus = 1;
    pe_mut_reset_battle();

    pe_menu_begin(PE_MENU_PAGE);
    pe_menu_page(PE_PAGE_MUTATION, "Opt-in biological enemy variants for EX Mode, Chrysler Building, and regular fights.", 55);
    if (pe_menu_register_toggle(PE_PAGE_MUTATION, "Enabled",
            "Experimental. Mutate regular enemies with biological traits (bosses remain vanilla).",
            &g_pe_mut_enabled, NULL) != 0 ||
        pe_menu_register_choice(PE_PAGE_MUTATION, "Playthrough",
            "Choose where mutations can appear. EX Only is the default.",
            &g_pe_mut_playthrough, s_playthrough_names, PE_MUT_PLAYTHROUGH_COUNT) != 0 ||
        pe_menu_register_choice(PE_PAGE_MUTATION, "Scope",
            "EX Auto and EX + Chrysler use regular fights on Normal. Pilot covers curated Days 2/3. All covers non-boss fights.",
            &g_pe_mut_scope, s_scope_names, PE_MUT_SCOPE_COUNT) != 0 ||
        pe_menu_register_choice(PE_PAGE_MUTATION, "EX Intensity",
            "Standard: paced EX & Chrysler curve. Relentless: higher density & earlier Apex packs.",
            &g_pe_mut_ex_intensity, s_ex_intensity_names, PE_MUT_EX_INTENSITY_COUNT) != 0 ||
        pe_menu_register_toggle(PE_PAGE_MUTATION, "Active Casts",
            "Allow EX & Chrysler enemies to channel telegraphed abilities (Mitochondrial Lance, Resonant Guard, Forked Lance, Inward Bloom).",
            &g_pe_mut_active_casts, NULL) != 0 ||
        pe_menu_register_choice(PE_PAGE_MUTATION, "Sound Cues",
            "Impact Only (default): silent cast windup like original PE. All Cues: add windup alert. Off: no mod SFX.",
            &g_pe_mut_sfx_mode, s_sfx_mode_names, PE_MUT_SFX_MODE_COUNT) != 0 ||
        pe_menu_register_toggle(PE_PAGE_MUTATION, "Indicators",
            "Show trait emblems, Volatile fuse bars, Synaptic/Twin links, and Apex badges.",
            &g_pe_mut_indicators, NULL) != 0 ||
        pe_menu_register_toggle(PE_PAGE_MUTATION, "Bonus BP",
            "Award +1/+2/+3 Bonus Points (capped per battle) when defeating mutated enemies.",
            &g_pe_mut_bp_bonus, NULL) != 0)
        return -1;

    if (pe_hook_add(PE_HOOK_BATTLE_UPDATE, pe_mut_on_battle_update, NULL,
            PE_PRIORITY_NORMAL, PE_MUT_MOD_ID) != 0 ||
        pe_hook_add(PE_HOOK_ENEMY_DAMAGE, pe_mut_on_enemy_damage, NULL,
            PE_PRIORITY_NORMAL, PE_MUT_MOD_ID) != 0 ||
        pe_hook_add(PE_HOOK_ACTOR_STEP, pe_mut_on_actor_step, NULL,
            PE_PRIORITY_NORMAL, PE_MUT_MOD_ID) != 0 ||
        pe_hook_add(PE_HOOK_PE_RECOVERY, pe_mut_on_pe_recovery, NULL,
            PE_PRIORITY_NORMAL, PE_MUT_MOD_ID) != 0 ||
        pe_hook_add(PE_HOOK_ENEMY_POWER, pe_mut_on_enemy_power, NULL,
            PE_PRIORITY_NORMAL, PE_MUT_MOD_ID) != 0 ||
        pe_hook_add(PE_HOOK_BATTLE_HUD, pe_mut_on_battle_hud, NULL,
            PE_PRIORITY_LATE, PE_MUT_MOD_ID) != 0 ||
        pe_hook_add(PE_HOOK_TARGET_PREVIEW, pe_mut_on_target_preview, NULL,
            PE_PRIORITY_LATE, PE_MUT_MOD_ID) != 0 ||
        pe_hook_add(PE_HOOK_BATTLE_REWARDS, pe_mut_on_battle_rewards, NULL,
            PE_PRIORITY_NORMAL, PE_MUT_MOD_ID) != 0)
        return -1;

    pe_mut_codex_init();
    return 0;
}

static void mutation_shutdown(void)
{
    pe_mut_reset_battle();
}

const PeMod pe_mod_pe_mutation = {
    PE_MUT_MOD_ID,
    "PE Enhancements: Mitochondrial Mutation",
    PE_ENHANCEMENTS_VERSION,
    NULL,
    mutation_init,
    mutation_shutdown,
};
