/* RE2's part of the tuning family, listed in RE2's game pack (pe_re_game_re2.c). */

#include "pe_re_tuning.h"
#include "pe_re_game_pack.h"
#include <math.h>
#include <stddef.h>
#include <string.h>
#include "pe_re_game_re2.h"

/* RE2 calibrated presets (derived from tools/re2_balance_sim.py across Leon A/B, Claire A/B, HUNK). */
const PeReCombatTuning pe_re_tuning_re2_presets[PE_RE_TUNING_PRESETS] = {
    [PE_RE_TUNING_CLASSIC] = {
        .preset = "Classic RE2",
        .hp_scale = {1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f},
        .boss_hp_scale = {1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f},
        .exp_scale = {1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f},
        .hearing_scale = {1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f},
        .ammo_pickup_scale = 1.0f,
        .ammo_cap_slots = 1,                    /* one RE2 case slot's worth, as RE2 */
        .melee_attack = 22,                     /* the baton about as strong as a mid PE club (doc 13.3) */
        /* no BP shop, as RE2 has none: every bp_ price 0; no HP cut and no level band, so RE2's values stay;
         * no rare drop (RE2 drops nothing), no PE extras, no Requisition */
        .attack_gap_ticks = 0,
        .boss_headshot_cap_pct = 65,
    },
    [PE_RE_TUNING_PE_RPG] = {
        .preset = "RPG Balanced",
        /* Stage 1..7 (0-based 0..6): scales regular & boss HP with Aya's Lv 7 -> 34 curve
         * so Energyshot and Liberate feel impactful without trivializing late bosses. */
        .hp_scale = {1.5f, 2.2f, 2.8f, 3.5f, 4.5f, 5.5f, 6.0f, 6.0f},
        .boss_hp_scale = {2.0f, 3.2f, 3.6f, 4.0f, 3.5f, 2.4f, 3.8f, 3.8f},
        /* Matches PE1's exponential LEVEL_EXP table: St1 Lv7, St2 Lv13, St3 Lv18, St4 Lv23,
         * St5 Lv28, St6 Lv33 (unlocks Liberate for the escape's bosses).
         * tools/re2_preset_check.py plays the fights and checks the levels. */
        .exp_scale = {0.25f, 1.5f, 3.5f, 18.0f, 125.0f, 290.0f, 300.0f, 300.0f},
        /* Stage 1 tighter hearing_radius (4000 -> 2000) prevents 1-00/1-03 7-zombie wipes. */
        .hearing_scale = {0.50f, 0.90f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f},
        .ammo_pickup_scale = 1.0f,
        .ammo_cap_slots = 2,                    /* two slots' worth: fighting asks for more (inventory doc 7) */
        .melee_attack = 22,                     /* clears a lone zombie (doc 11.3, sim baton_scale 1.0) */
        .bp_gun_attack = 100,                   /* PE's own price (doc 13.3) */
        .bp_melee_attack = 50,                  /* half: melee decides no deaths, cheap melee saves bullets */
        .bp_capacity = 100,
        .bp_other = 100,
        .bag_cap = 20,                          /* RE-Play's guess: leaves a choice of what to carry late on */
        /* HP times this for PE's gun upgrades RE-Play leaves out, the half BP doesn't buy back (doc 13.4;
         * tools/re2_design_check.py upgrade_compensation with BP 2,5,9,14,20,27,32 points). */
        .hp_cut = {0.94f, 0.91f, 0.87f, 0.84f, 0.84f, 0.81f, 0.81f, 0.81f},
        /* The level band's lower half (doc 13.4): the levels re2_preset_check.py's LEVELS expects. */
        .expected_level = {7, 13, 18, 23, 28, 33, 33, 33},
        .band_width = 3, .band_step_pct = 5, .band_cap_pct = 25,   /* a wide band, re2_design_check.py BANDS */
        .drop_one_in = 30,   /* the rare bullet drop (doc 11.2's starting point); no PE extras, no Requisition */
        .attack_gap_ticks = 42,
        .boss_headshot_cap_pct = 65,
        .headshot = {
            [PE_RE_WCLASS_HANDGUN] = {14, 185, 45, 40},
            [PE_RE_WCLASS_SHOTGUN] = {28, 210, 50, 75},
            [PE_RE_WCLASS_SMG]     = { 8, 155, 35, 35},
            [PE_RE_WCLASS_RIFLE]   = {24, 225, 50, 70},
            [PE_RE_WCLASS_GRENADE] = {10, 140,  0,  0},
            [PE_RE_WCLASS_ROCKET]  = { 0, 100,  0,  0},
            [PE_RE_WCLASS_CLUB]    = { 5, 150,  0,  0},
            [PE_RE_WCLASS_BOWGUN]  = {14, 165, 40, 35},
        },
    },
    [PE_RE_TUNING_SURVIVAL_HARD] = {
        .preset = "Survival Hard",
        .hp_scale = {1.8f, 2.7f, 3.4f, 4.2f, 5.4f, 6.6f, 7.2f, 7.2f},
        .boss_hp_scale = {2.4f, 3.8f, 4.2f, 4.8f, 4.2f, 3.0f, 4.5f, 4.5f},
        .exp_scale = {0.25f, 1.5f, 3.5f, 18.0f, 125.0f, 290.0f, 300.0f, 300.0f},
        .hearing_scale = {0.75f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f},
        .ammo_pickup_scale = 0.80f,
        .ammo_cap_slots = 1,
        .melee_attack = 18,                     /* 80%: even melee costs health (doc 13.1, sim baton_scale 0.8) */
        .bp_gun_attack = 150,                   /* the same BP buys about 21 gun points, not 32 (doc 13.3) */
        .bp_melee_attack = 75,
        .bp_capacity = 150,
        .bp_other = 150,
        .bag_cap = 16,                          /* a smaller cap than RPG's */
        /* HP times this for PE's gun upgrades RE-Play leaves out, the half BP doesn't buy back (doc 13.4;
         * tools/re2_design_check.py upgrade_compensation with BP 2,5,9,14,20,27,32 points). */
        .hp_cut = {0.94f, 0.91f, 0.87f, 0.84f, 0.84f, 0.81f, 0.81f, 0.81f},
        /* The level band's lower half (doc 13.4): the levels re2_preset_check.py's LEVELS expects. */
        .expected_level = {7, 13, 18, 23, 28, 33, 33, 33},
        .band_width = 2, .band_step_pct = 4, .band_cap_pct = 15,   /* narrow and weaker, re2_design_check.py BANDS */
        .drop_one_in = 60,   /* half as often as RPG (doc 11.5) */
        .attack_gap_ticks = 30,
        .boss_headshot_cap_pct = 60,
        .headshot = {
            [PE_RE_WCLASS_HANDGUN] = {14, 185, 45, 40},
            [PE_RE_WCLASS_SHOTGUN] = {28, 210, 50, 75},
            [PE_RE_WCLASS_SMG]     = { 8, 155, 35, 35},
            [PE_RE_WCLASS_RIFLE]   = {24, 225, 50, 70},
            [PE_RE_WCLASS_GRENADE] = {10, 140,  0,  0},
            [PE_RE_WCLASS_ROCKET]  = { 0, 100,  0,  0},
            [PE_RE_WCLASS_CLUB]    = { 5, 150,  0,  0},
            [PE_RE_WCLASS_BOWGUN]  = {14, 165, 40, 35},
        },
    },
};
