#include <string.h>

#include "pe_mutation.h"
#include "../pe_collection/pe_collection_data.h"
#include "pe_mod_host.h"
#include "pe1/aya.h"
#include "pe1/game_state.h"

/* EX Mode & Chrysler Building Encounter Director.
 *
 * Data-driven pacing tables for:
 *  - EX Story Days 1..6 (when g_AyaSaveState.new_game_count >= 1)
 *  - Chrysler Building Floor Bands 1..7 (F1-10 .. F61-77)
 *
 * Enforces anti-frustration guardrails:
 *  - Never 2 Volatile Ruptures in one pack
 *  - Never Siphon + Necrotic together
 *  - Never Hyper-Metabolic Frenzy on fast Skirmishers/Ambushers
 *  - Never pack traits (Catalyst / Scavenger / Twin-Link) on solo enemies
 *  - Only curated, high-fun dual-trait pairs on Chrysler F61-77 Apex enemies */

typedef struct PeMutBandConfig {
    const char *label;
    int band_id;             /* 1..6 = EX Days, 11..17 = Chrysler Bands 1..7 */
    int chance_pct;          /* base % chance an encounter mutates */
    int max_mutated_slots;   /* 1 or 2 */
    int allow_twin_pair;     /* nonzero: Bio-Resonant Pair eligible on 2+ packs */
    int allow_apex;          /* nonzero: curated 2-trait Apex eligible (Chrysler F61-77) */
    int bp_cap;              /* +2 standard, +3 in Chrysler F41-77 */
    int weights[PE_MUT_TRAIT_COUNT];
} PeMutBandConfig;

/* EX Story Days 1..6 pacing curve. */
static const PeMutBandConfig s_ex_day_bands[6] = {
    /* Day 1: Carnegie Hall (warm-up) */
    {
        .label = "EX Day 1", .band_id = 1, .chance_pct = 35,
        .max_mutated_slots = 1, .allow_twin_pair = 0, .allow_apex = 0, .bp_cap = 2,
        .weights = {
            [PE_MUT_VOLATILE_RUPTURE] = 50,
            [PE_MUT_CALCIFIED_CARAPACE] = 50,
        },
    },
    /* Day 2: Central Park */
    {
        .label = "EX Day 2", .band_id = 2, .chance_pct = 50,
        .max_mutated_slots = 2, .allow_twin_pair = 0, .allow_apex = 0, .bp_cap = 2,
        .weights = {
            [PE_MUT_VOLATILE_RUPTURE] = 25,
            [PE_MUT_CALCIFIED_CARAPACE] = 25,
            [PE_MUT_SYNAPTIC_CATALYST] = 25,
            [PE_MUT_MITO_SIPHON] = 25,
        },
    },
    /* Day 3: NYPD / Soho */
    {
        .label = "EX Day 3", .band_id = 3, .chance_pct = 60,
        .max_mutated_slots = 2, .allow_twin_pair = 1, .allow_apex = 0, .bp_cap = 2,
        .weights = {
            [PE_MUT_VOLATILE_RUPTURE] = 18,
            [PE_MUT_CALCIFIED_CARAPACE] = 18,
            [PE_MUT_SYNAPTIC_CATALYST] = 18,
            [PE_MUT_MITO_SIPHON] = 16,
            [PE_MUT_SYMBIOTIC_SCAVENGER] = 16,
            [PE_MUT_TWIN_LINK] = 14,
        },
    },
    /* Day 4: Hospital (+ Cryo-Static Shell) */
    {
        .label = "EX Day 4", .band_id = 4, .chance_pct = 70,
        .max_mutated_slots = 2, .allow_twin_pair = 1, .allow_apex = 0, .bp_cap = 2,
        .weights = {
            [PE_MUT_VOLATILE_RUPTURE] = 14,
            [PE_MUT_CALCIFIED_CARAPACE] = 14,
            [PE_MUT_SYNAPTIC_CATALYST] = 14,
            [PE_MUT_MITO_SIPHON] = 14,
            [PE_MUT_SYMBIOTIC_SCAVENGER] = 14,
            [PE_MUT_TWIN_LINK] = 14,
            [PE_MUT_CRYO_STATIC] = 16,
        },
    },
    /* Day 5: Chinatown / Museum (+ Hyper-Metabolic Frenzy) */
    {
        .label = "EX Day 5", .band_id = 5, .chance_pct = 80,
        .max_mutated_slots = 2, .allow_twin_pair = 1, .allow_apex = 0, .bp_cap = 2,
        .weights = {
            [PE_MUT_VOLATILE_RUPTURE] = 12,
            [PE_MUT_CALCIFIED_CARAPACE] = 12,
            [PE_MUT_SYNAPTIC_CATALYST] = 14,
            [PE_MUT_MITO_SIPHON] = 12,
            [PE_MUT_SYMBIOTIC_SCAVENGER] = 12,
            [PE_MUT_TWIN_LINK] = 12,
            [PE_MUT_CRYO_STATIC] = 14,
            [PE_MUT_HYPER_FRENZY] = 12,
        },
    },
    /* Day 6: Liberty / Ship */
    {
        .label = "EX Day 6", .band_id = 6, .chance_pct = 85,
        .max_mutated_slots = 2, .allow_twin_pair = 1, .allow_apex = 0, .bp_cap = 2,
        .weights = {
            [PE_MUT_VOLATILE_RUPTURE] = 14,
            [PE_MUT_CALCIFIED_CARAPACE] = 12,
            [PE_MUT_SYNAPTIC_CATALYST] = 14,
            [PE_MUT_MITO_SIPHON] = 12,
            [PE_MUT_SYMBIOTIC_SCAVENGER] = 12,
            [PE_MUT_TWIN_LINK] = 12,
            [PE_MUT_CRYO_STATIC] = 12,
            [PE_MUT_HYPER_FRENZY] = 12,
        },
    },
};

/* Chrysler Building 7-Band Biological Ecologies (Floors 1..77). */
static const PeMutBandConfig s_chrysler_bands[7] = {
    /* Band 1: F1-10 Awakening */
    {
        .label = "Chrysler F1-10 Awakening", .band_id = 11, .chance_pct = 50,
        .max_mutated_slots = 1, .allow_twin_pair = 0, .allow_apex = 0, .bp_cap = 2,
        .weights = {
            [PE_MUT_VOLATILE_RUPTURE] = 45,
            [PE_MUT_CALCIFIED_CARAPACE] = 40,
            [PE_MUT_MITO_SIPHON] = 15,
        },
    },
    /* Band 2: F11-20 Neural Hive */
    {
        .label = "Chrysler F11-20 Neural Hive", .band_id = 12, .chance_pct = 65,
        .max_mutated_slots = 2, .allow_twin_pair = 0, .allow_apex = 0, .bp_cap = 2,
        .weights = {
            [PE_MUT_SYNAPTIC_CATALYST] = 40,
            [PE_MUT_MITO_SIPHON] = 35,
            [PE_MUT_CALCIFIED_CARAPACE] = 15,
            [PE_MUT_VOLATILE_RUPTURE] = 10,
        },
    },
    /* Band 3: F21-30 Predatory Biomass */
    {
        .label = "Chrysler F21-30 Predatory Biomass", .band_id = 13, .chance_pct = 75,
        .max_mutated_slots = 2, .allow_twin_pair = 0, .allow_apex = 0, .bp_cap = 2,
        .weights = {
            [PE_MUT_SYMBIOTIC_SCAVENGER] = 38,
            [PE_MUT_HYPER_FRENZY] = 32,
            [PE_MUT_SYNAPTIC_CATALYST] = 15,
            [PE_MUT_VOLATILE_RUPTURE] = 15,
        },
    },
    /* Band 4: F31-40 Crystalline Strain */
    {
        .label = "Chrysler F31-40 Crystalline Strain", .band_id = 14, .chance_pct = 80,
        .max_mutated_slots = 2, .allow_twin_pair = 1, .allow_apex = 0, .bp_cap = 2,
        .weights = {
            [PE_MUT_CRYO_STATIC] = 38,
            [PE_MUT_TWIN_LINK] = 32,
            [PE_MUT_CALCIFIED_CARAPACE] = 15,
            [PE_MUT_MITO_SIPHON] = 15,
        },
    },
    /* Band 5: F41-50 Volatile Crucible */
    {
        .label = "Chrysler F41-50 Volatile Crucible", .band_id = 15, .chance_pct = 85,
        .max_mutated_slots = 2, .allow_twin_pair = 1, .allow_apex = 0, .bp_cap = 3,
        .weights = {
            [PE_MUT_VOLATILE_RUPTURE] = 32,
            [PE_MUT_SYNAPTIC_CATALYST] = 24,
            [PE_MUT_SYMBIOTIC_SCAVENGER] = 22,
            [PE_MUT_HYPER_FRENZY] = 12,
            [PE_MUT_CRYO_STATIC] = 10,
        },
    },
    /* Band 6: F51-60 Resonance Ward */
    {
        .label = "Chrysler F51-60 Resonance Ward", .band_id = 16, .chance_pct = 90,
        .max_mutated_slots = 2, .allow_twin_pair = 1, .allow_apex = 0, .bp_cap = 3,
        .weights = {
            [PE_MUT_TWIN_LINK] = 30,
            [PE_MUT_MITO_SIPHON] = 25,
            [PE_MUT_CRYO_STATIC] = 25,
            [PE_MUT_SYNAPTIC_CATALYST] = 20,
        },
    },
    /* Band 7: F61-77 Apex Strain */
    {
        .label = "Chrysler F61-77 Apex Strain", .band_id = 17, .chance_pct = 100,
        .max_mutated_slots = 2, .allow_twin_pair = 1, .allow_apex = 1, .bp_cap = 3,
        .weights = {
            [PE_MUT_VOLATILE_RUPTURE] = 14,
            [PE_MUT_SYNAPTIC_CATALYST] = 14,
            [PE_MUT_CALCIFIED_CARAPACE] = 12,
            [PE_MUT_MITO_SIPHON] = 12,
            [PE_MUT_SYMBIOTIC_SCAVENGER] = 12,
            [PE_MUT_TWIN_LINK] = 12,
            [PE_MUT_CRYO_STATIC] = 12,
            [PE_MUT_HYPER_FRENZY] = 12,
        },
    },
};

/* Curated, pre-approved Apex dual-trait pairs (Chrysler F61-77 only). */
typedef struct PeMutApexPair {
    PeMutTraitId primary;
    PeMutTraitId secondary;
    int requires_frenzy_eligible;
    int requires_pack;
} PeMutApexPair;

static const PeMutApexPair s_apex_pairs[] = {
    { PE_MUT_CALCIFIED_CARAPACE, PE_MUT_MITO_SIPHON,          0, 0 },
    { PE_MUT_CRYO_STATIC,        PE_MUT_SYMBIOTIC_SCAVENGER,  0, 1 },
    { PE_MUT_VOLATILE_RUPTURE,   PE_MUT_CRYO_STATIC,          0, 0 },
    { PE_MUT_HYPER_FRENZY,       PE_MUT_CALCIFIED_CARAPACE,   1, 0 },
};

static uint32_t ex_mix32(uint32_t x)
{
    x ^= x >> 16;
    x *= 0x7feb352du;
    x ^= x >> 15;
    x *= 0x846ca68bu;
    x ^= x >> 16;
    return x;
}

/* Exclude fast Skirmishers & Ambushers from Hyper-Metabolic Frenzy so it
 * never feels cheap or undodgeable on Birds/Bats/Snakes/Moles. */
int pe_mut_ex_is_frenzy_eligible(int species)
{
    if (species < 0 || (unsigned)species >= PE_CREATURES)
        return 1;
    const char *name = g_pe_creatures[species].name;
    static const char *const excluded[] = {
        "Blackbird", "Bird", "Bat", "Parrot", "Fly",
        "Snake", "Red Snake", "Green Snake", "Mole",
    };
    for (unsigned i = 0; i < sizeof excluded / sizeof excluded[0]; ++i) {
        if (strcmp(name, excluded[i]) == 0)
            return 0;
    }
    return 1;
}

static const PeMutBandConfig *select_band(int is_chrysler, int max_enemy_hp)
{
    if (is_chrysler) {
        if (max_enemy_hp <= 130) return &s_chrysler_bands[0]; /* F1-10 */
        if (max_enemy_hp <= 190) return &s_chrysler_bands[1]; /* F11-20 */
        if (max_enemy_hp <= 300) return &s_chrysler_bands[2]; /* F21-30 */
        if (max_enemy_hp <= 395) return &s_chrysler_bands[3]; /* F31-40 */
        if (max_enemy_hp <= 500) return &s_chrysler_bands[4]; /* F41-50 */
        if (max_enemy_hp <= 700) return &s_chrysler_bands[5]; /* F51-60 */
        return &s_chrysler_bands[6];                          /* F61-77 */
    }
    int day = g_GameState.current_story_day;
    if (day < 1) day = 1;
    if (day > 6) day = 6;
    return &s_ex_day_bands[day - 1];
}

static int trait_allowed_for_slot(PeMutTraitId trait, int species, int eligible_count,
                                  PeMutTraitId existing_trait, int allow_twin)
{
    if (trait == PE_MUT_NONE)
        return 0;
    /* Pack-only traits require >= 2 enemies. */
    if (eligible_count < 2 &&
        (trait == PE_MUT_SYNAPTIC_CATALYST ||
         trait == PE_MUT_SYMBIOTIC_SCAVENGER ||
         trait == PE_MUT_TWIN_LINK))
        return 0;
    if (trait == PE_MUT_TWIN_LINK && !allow_twin)
        return 0;
    if (trait == PE_MUT_HYPER_FRENZY && !pe_mut_ex_is_frenzy_eligible(species))
        return 0;

    /* Anti-frustration combo guardrails when assigning a 2nd slot. */
    if (existing_trait != PE_MUT_NONE) {
        if (trait == existing_trait)
            return 0; /* no duplicate traits in one pack */
        if (trait == PE_MUT_TWIN_LINK)
            return 0; /* Twin-Link only rolls as the primary pair */
        if ((existing_trait == PE_MUT_MITO_SIPHON && trait == PE_MUT_NECROTIC_BLOOM) ||
            (existing_trait == PE_MUT_NECROTIC_BLOOM && trait == PE_MUT_MITO_SIPHON))
            return 0; /* never stack passive drain + proximity spore tax */
    }
    return 1;
}

static PeMutTraitId pick_weighted_trait(const PeMutBandConfig *band, int species,
                                        int eligible_count, PeMutTraitId existing_trait,
                                        uint32_t roll)
{
    int total = 0;
    for (int t = 1; t < PE_MUT_TRAIT_COUNT; ++t) {
        if (band->weights[t] <= 0)
            continue;
        if (!trait_allowed_for_slot((PeMutTraitId)t, species, eligible_count,
                                    existing_trait, band->allow_twin_pair))
            continue;
        total += band->weights[t];
    }
    if (total <= 0)
        return PE_MUT_NONE;

    int target = (int)(roll % (uint32_t)total);
    for (int t = 1; t < PE_MUT_TRAIT_COUNT; ++t) {
        if (band->weights[t] <= 0)
            continue;
        if (!trait_allowed_for_slot((PeMutTraitId)t, species, eligible_count,
                                    existing_trait, band->allow_twin_pair))
            continue;
        if (target < band->weights[t])
            return (PeMutTraitId)t;
        target -= band->weights[t];
    }
    return PE_MUT_NONE;
}

void pe_mut_ex_assign_encounter(PeMutBattleState *battle, int room,
                                const int *eligible_slots, const int *eligible_species,
                                int eligible_count, int is_chrysler, int max_enemy_hp)
{
    static uint32_t s_encounter_seq = 0;
    if (!battle || eligible_count <= 0)
        return;

    const int is_ex = g_AyaSaveState.new_game_count >= 1;
    const int day = g_GameState.current_story_day;

    /* Scope gates:
     *  - EX_AUTO: requires EX Mode (new_game_count >= 1) OR inside Chrysler Building.
     *  - EX_CHRYSLER: requires Chrysler Building OR EX Day 6. */
    if (g_pe_mut_scope == PE_MUT_SCOPE_EX_AUTO && !is_ex && !is_chrysler)
        return;
    if (g_pe_mut_scope == PE_MUT_SCOPE_EX_CHRYSLER && !is_chrysler && !(is_ex && day >= 6))
        return;

    const PeMutBandConfig *band = select_band(is_chrysler, max_enemy_hp);
    battle->is_chrysler = is_chrysler;
    battle->ex_band = band->band_id;
    battle->bp_cap = band->bp_cap;

    /* Non-native deterministic hash incorporating EX run count & encounter sequence. */
    s_encounter_seq++;
    const uint32_t h0 = ex_mix32((uint32_t)room * 2654435761u ^
                                 (uint32_t)(g_AyaSaveState.new_game_count + 1u) * 2246822519u ^
                                 (uint32_t)eligible_count * 3266489917u ^
                                 s_encounter_seq * 668265263u);

    int chance = band->chance_pct;
    if (g_pe_mut_ex_intensity == PE_MUT_EX_RELENTLESS)
        chance = chance + 20 > 100 ? 100 : chance + 20;

    if ((int)(h0 % 100u) >= chance) {
        pe_log("mutation", "ex_skip room=%d band=%s chance=%d", room, band->label, chance);
        return;
    }

    const int lead_idx = (int)(ex_mix32(h0 ^ 0x1357u) % (uint32_t)eligible_count);
    const int lead_slot = eligible_slots[lead_idx];
    const int lead_species = eligible_species[lead_idx];

    /* Chrysler F61-77 Apex Strain: 50% chance (75% on Relentless) to spawn a
     * curated, safe 2-trait Apex enemy. */
    if (band->allow_apex) {
        const int apex_chance = g_pe_mut_ex_intensity == PE_MUT_EX_RELENTLESS ? 75 : 50;
        if ((int)(ex_mix32(h0 ^ 0x9999u) % 100u) < apex_chance) {
            int valid[4];
            int valid_n = 0;
            for (unsigned i = 0; i < sizeof s_apex_pairs / sizeof s_apex_pairs[0]; ++i) {
                if (s_apex_pairs[i].requires_pack && eligible_count < 2)
                    continue;
                if (s_apex_pairs[i].requires_frenzy_eligible &&
                    !pe_mut_ex_is_frenzy_eligible(lead_species))
                    continue;
                valid[valid_n++] = (int)i;
            }
            if (valid_n > 0) {
                const int pick = valid[ex_mix32(h0 ^ 0xBEEFu) % (uint32_t)valid_n];
                pe_mut_assign_slot(lead_slot, s_apex_pairs[pick].primary,
                                   s_apex_pairs[pick].secondary, PE_MUT_TIER_APEX);
                pe_log("mutation", "ex_band room=%d band=%s apex=1", room, band->label);
                return;
            }
        }
    }

    const PeMutTraitId primary = pick_weighted_trait(band, lead_species, eligible_count,
                                                     PE_MUT_NONE, ex_mix32(h0 ^ 0x2468u));
    if (primary == PE_MUT_NONE)
        return;

    if (primary == PE_MUT_TWIN_LINK && eligible_count >= 2) {
        const int partner_idx = (lead_idx + 1) % eligible_count;
        pe_mut_assign_twins(lead_slot, eligible_slots[partner_idx]);
        pe_log("mutation", "ex_band room=%d band=%s twin=1", room, band->label);
        return;
    }

    pe_mut_assign_slot(lead_slot, primary, PE_MUT_NONE, PE_MUT_TIER_CHAMPION);

    /* Optional 2nd Champion on packs of 2+ when band budget allows (capped at 2 total). */
    const int second_chance = g_pe_mut_ex_intensity == PE_MUT_EX_RELENTLESS ? 60 : 35;
    if (band->max_mutated_slots >= 2 && eligible_count >= 2 &&
        (int)(ex_mix32(h0 ^ 0xCAFEu) % 100u) < second_chance) {
        const int sub_idx = (lead_idx + 1) % eligible_count;
        const int sub_slot = eligible_slots[sub_idx];
        const int sub_species = eligible_species[sub_idx];
        const PeMutTraitId second = pick_weighted_trait(band, sub_species, eligible_count,
                                                        primary, ex_mix32(h0 ^ 0xFACEu));
        if (second != PE_MUT_NONE)
            pe_mut_assign_slot(sub_slot, second, PE_MUT_NONE, PE_MUT_TIER_CHAMPION);
    }

    pe_log("mutation", "ex_band room=%d band=%s mutated=%d bp_cap=%d",
           room, band->label, battle->mutated_count, battle->bp_cap);
}
