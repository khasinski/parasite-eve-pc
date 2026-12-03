#include <stdio.h>
#include <string.h>

#include "pe_mutation.h"
#include "../pe_collection/pe_collection_data.h"
#include "pe_mod_host.h"
#include "pe1/aya.h"
#include "pe1/game_state.h"

/* EX Mode & Chrysler Building Hybrid Encounter Director.
 *
 * Three-layer data-driven distribution validated by 100-campaign simulation
 * (tools/ex_balance_sim.py --distribution):
 *  1. Curated EX Signature Set-Fights for iconic story & Chrysler rooms
 *  2. Species-to-Trait biological affinity weighting (2.5x natural fit)
 *  3. Anti-repetition Shuffle-Bag (last 3 traits) + Dry-Streak/Breather pacing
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

/* Curated signature EX set-fights (thematic rooms in EX Story & Chrysler). */
typedef struct PeMutExSetFight {
    int room;
    PeMutTraitId primary;
    PeMutTraitId partner_slot_trait; /* PE_MUT_NONE unless a 2nd distinct slot gets a support trait */
    PeMutTier tier;
    int min_enemies;
    PeMutCastKind cast_kind;         /* optional active cast assigned to caster slot */
} PeMutExSetFight;

static const PeMutExSetFight s_ex_set_fights[] = {
    /* EX Story signatures */
    {  59, PE_MUT_VOLATILE_RUPTURE,    PE_MUT_NONE,              PE_MUT_TIER_CHAMPION, 1, PE_MUT_CAST_NONE },           /* Day 2 Snakes */
    {  66, PE_MUT_TWIN_LINK,           PE_MUT_NONE,              PE_MUT_TIER_ALPHA,    2, PE_MUT_CAST_NONE },           /* Day 2 Red Snakes */
    {  80, PE_MUT_SYMBIOTIC_SCAVENGER, PE_MUT_SYNAPTIC_CATALYST, PE_MUT_TIER_CHAMPION, 2, PE_MUT_CAST_RESONANT_GUARD }, /* Day 2 Bear+Blackbird */
    {  81, PE_MUT_SYNAPTIC_CATALYST,   PE_MUT_NONE,              PE_MUT_TIER_CHAMPION, 2, PE_MUT_CAST_NONE },           /* Day 2 Blackbirds */
    {  85, PE_MUT_CALCIFIED_CARAPACE,  PE_MUT_SYNAPTIC_CATALYST, PE_MUT_TIER_CHAMPION, 2, PE_MUT_CAST_MITO_LANCE },     /* Day 2 Plants */
    { 104, PE_MUT_MITO_SIPHON,         PE_MUT_NONE,              PE_MUT_TIER_CHAMPION, 1, PE_MUT_CAST_MITO_LANCE },     /* Day 3 Spiders */
    { 107, PE_MUT_TWIN_LINK,           PE_MUT_NONE,              PE_MUT_TIER_ALPHA,    2, PE_MUT_CAST_NONE },           /* Day 3 Dogmen */
    { 110, PE_MUT_SYMBIOTIC_SCAVENGER, PE_MUT_NONE,              PE_MUT_TIER_CHAMPION, 2, PE_MUT_CAST_RESONANT_GUARD }, /* Day 3 Yellow Rats */
    /* Chrysler Building verified signatures */
    { 308, PE_MUT_VOLATILE_RUPTURE,    PE_MUT_NONE,              PE_MUT_TIER_CHAMPION, 1, PE_MUT_CAST_NONE },           /* F1-10 Rats */
    { 406, PE_MUT_CALCIFIED_CARAPACE,  PE_MUT_NONE,              PE_MUT_TIER_CHAMPION, 1, PE_MUT_CAST_FORKED_LANCE },   /* F45 Scorpion */
    { 413, PE_MUT_MITO_SIPHON,         PE_MUT_NONE,              PE_MUT_TIER_CHAMPION, 1, PE_MUT_CAST_RESONANT_GUARD }, /* F55 Armadillos+Squirrel */
    { 416, PE_MUT_TWIN_LINK,           PE_MUT_NONE,              PE_MUT_TIER_ALPHA,    2, PE_MUT_CAST_FORKED_LANCE },   /* F55 Double Squirrel */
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

/* Session-local anti-repetition shuffle-bag & pacing state (never touches PS1 RNG). */
static PeMutTraitId s_recent_traits[3];
static int s_dry_streak = 0;
static int s_stress_streak = 0;

static void record_recent_trait(PeMutTraitId trait)
{
    if (trait == PE_MUT_NONE)
        return;
    s_recent_traits[2] = s_recent_traits[1];
    s_recent_traits[1] = s_recent_traits[0];
    s_recent_traits[0] = trait;
    s_dry_streak = 0;
    if (trait == PE_MUT_TWIN_LINK || trait == PE_MUT_SYNAPTIC_CATALYST ||
        trait == PE_MUT_VOLATILE_RUPTURE || trait == PE_MUT_HYPER_FRENZY)
        s_stress_streak++;
    else
        s_stress_streak = 0;
}

static uint32_t ex_mix32(uint32_t x)
{
    x ^= x >> 16;
    x *= 0x7feb352du;
    x ^= x >> 15;
    x *= 0x846ca68bu;
    x ^= x >> 16;
    return x;
}

static int name_in_list(const char *name, const char *const *list, unsigned count)
{
    for (unsigned i = 0; i < count; ++i) {
        if (strcmp(name, list[i]) == 0)
            return 1;
    }
    return 0;
}

/* Exclude fast Skirmishers & Ambushers from Hyper-Metabolic Frenzy so it
 * never feels cheap or undodgeable on Birds/Bats/Snakes/Moles. */
int pe_mut_ex_is_frenzy_eligible(int species)
{
    if (species < 0 || (unsigned)species >= PE_CREATURES)
        return 1;
    static const char *const excluded[] = {
        "Blackbird", "Bird", "Bat", "Parrot", "Fly",
        "Snake", "Red Snake", "Green Snake", "Mole",
    };
    return !name_in_list(g_pe_creatures[species].name, excluded, sizeof excluded / sizeof excluded[0]);
}

/* Biological species-to-trait affinity check (2.5x weight for natural PE1 pairings). */
static int species_has_affinity(int species, PeMutTraitId trait)
{
    if (species < 0 || (unsigned)species >= PE_CREATURES)
        return 0;
    const char *name = g_pe_creatures[species].name;
    static const char *const carapace[] = {"Armadillo", "Bear", "Monkey", "Plant", "Scorpion", "Lizard", "Frog"};
    static const char *const catalyst[] = {"Blackbird", "Bird", "Spider", "Gold Spider", "Plant", "Fly", "Parrot"};
    static const char *const siphon[]   = {"Bat", "Spider", "Gold Spider", "Snake", "Red Snake", "Green Snake", "Slime", "Squirrel"};
    static const char *const scav[]     = {"Rat", "Yellow Rat", "Giant Rat", "Gold Rat", "Bear", "Dogman", "Ratman"};
    static const char *const frenzy[]   = {"Bear", "Dogman", "Ratman", "Slime", "Frog", "Lizard", "Armadillo"};
    static const char *const vol[]      = {"Snake", "Red Snake", "Green Snake", "Slime", "Rat", "Yellow Rat", "Frog", "Spider", "Squirrel"};
    static const char *const cryo[]     = {"Lizard", "Cat", "Scorpion", "Squirrel", "Plant", "Dogman", "Slime", "Armadillo"};
    static const char *const twin[]     = {"Red Snake", "Dogman", "Ratman", "Squirrel", "Bear", "Blackbird", "Monkey", "Spider"};

    switch (trait) {
    case PE_MUT_CALCIFIED_CARAPACE:  return name_in_list(name, carapace, sizeof carapace / sizeof carapace[0]);
    case PE_MUT_SYNAPTIC_CATALYST:   return name_in_list(name, catalyst, sizeof catalyst / sizeof catalyst[0]);
    case PE_MUT_MITO_SIPHON:         return name_in_list(name, siphon,   sizeof siphon   / sizeof siphon[0]);
    case PE_MUT_SYMBIOTIC_SCAVENGER: return name_in_list(name, scav,     sizeof scav     / sizeof scav[0]);
    case PE_MUT_HYPER_FRENZY:        return name_in_list(name, frenzy,   sizeof frenzy   / sizeof frenzy[0]);
    case PE_MUT_VOLATILE_RUPTURE:    return name_in_list(name, vol,      sizeof vol      / sizeof vol[0]);
    case PE_MUT_CRYO_STATIC:         return name_in_list(name, cryo,     sizeof cryo     / sizeof cryo[0]);
    case PE_MUT_TWIN_LINK:           return name_in_list(name, twin,     sizeof twin     / sizeof twin[0]);
    default:                         return 0;
    }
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
    if (eligible_count < 2 &&
        (trait == PE_MUT_SYNAPTIC_CATALYST ||
         trait == PE_MUT_SYMBIOTIC_SCAVENGER ||
         trait == PE_MUT_TWIN_LINK))
        return 0;
    if (trait == PE_MUT_TWIN_LINK && !allow_twin)
        return 0;
    if (trait == PE_MUT_HYPER_FRENZY && !pe_mut_ex_is_frenzy_eligible(species))
        return 0;

    if (existing_trait != PE_MUT_NONE) {
        if (trait == existing_trait)
            return 0;
        if (trait == PE_MUT_TWIN_LINK)
            return 0;
        if ((existing_trait == PE_MUT_MITO_SIPHON && trait == PE_MUT_NECROTIC_BLOOM) ||
            (existing_trait == PE_MUT_NECROTIC_BLOOM && trait == PE_MUT_MITO_SIPHON))
            return 0;
    }
    return 1;
}

static int effective_trait_weight(const PeMutBandConfig *band, PeMutTraitId trait, int species)
{
    int w = band->weights[trait] * 10; /* x10 precision for species & shuffle-bag scaling */
    if (w <= 0)
        return 0;
    if (species_has_affinity(species, trait))
        w = (w * 5) / 2; /* 2.5x biological fit bonus */
    if (trait == s_recent_traits[0])
        w = (w * 8) / 100;
    else if (trait == s_recent_traits[1] || trait == s_recent_traits[2])
        w = (w * 25) / 100;
    return w > 0 ? w : 1;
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
        total += effective_trait_weight(band, (PeMutTraitId)t, species);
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
        const int w = effective_trait_weight(band, (PeMutTraitId)t, species);
        if (target < w)
            return (PeMutTraitId)t;
        target -= w;
    }
    return PE_MUT_NONE;
}

static void assign_dynamic_ex_cast(PeMutBattleState *battle, const PeMutBandConfig *band,
                                   const int *eligible_slots, int eligible_count,
                                   int lead_idx, uint32_t h0)
{
    if (!g_pe_mut_active_casts || eligible_count <= 0)
        return;

    int cast_chance = 0;
    int allow_forked = 0;
    if (band->band_id >= 3 && band->band_id <= 6) {
        cast_chance = 35;
    } else if (band->band_id >= 12 && band->band_id <= 13) {
        cast_chance = 45;
    } else if (band->band_id >= 14) {
        cast_chance = 55;
        allow_forked = 1;
    }
    if (cast_chance <= 0)
        return;
    if (g_pe_mut_ex_intensity == PE_MUT_EX_RELENTLESS)
        cast_chance += 15;

    if ((int)(ex_mix32(h0 ^ 0x5151u) % 100u) >= cast_chance)
        return;

    const int caster_idx = (eligible_count >= 2) ? ((lead_idx + 1) % eligible_count) : lead_idx;
    const int caster_slot = eligible_slots[caster_idx];

    PeMutCastKind pool[4];
    int pool_n = 0;
    pool[pool_n++] = PE_MUT_CAST_MITO_LANCE;
    if (eligible_count >= 2 && (band->band_id >= 4 || band->band_id >= 12))
        pool[pool_n++] = PE_MUT_CAST_RESONANT_GUARD;
    if (allow_forked) {
        pool[pool_n++] = PE_MUT_CAST_FORKED_LANCE;
        pool[pool_n++] = PE_MUT_CAST_INWARD_BLOOM;
    }

    const PeMutCastKind pick = pool[ex_mix32(h0 ^ 0x7373u) % (uint32_t)pool_n];
    pe_mut_casts_assign(battle, caster_slot, pick);
}

static void announce_chrysler_ecology(const PeMutBandConfig *band, int is_chrysler)
{
    static int s_last_band_announced = -1;
    if (!is_chrysler || !band || band->band_id == s_last_band_announced)
        return;
    s_last_band_announced = band->band_id;

    static const char *const s_ecology_tips[7] = {
        "Volatile & Carapace warm-up",
        "Catalyst packs & Siphon PE play",
        "Scavenger bounties & Frenzy rushers",
        "Cryo-Static, Twin-Link & Casts",
        "Chain-blast Crucible & Active Casts",
        "Twin-Link, Siphon & Resonant Guard",
        "Apex Dual-Trait Strains online",
    };
    const int idx = band->band_id - 11;
    if (idx >= 0 && idx < 7) {
        char msg[128];
        snprintf(msg, sizeof msg, "%s — %s", band->label, s_ecology_tips[idx]);
        pe_toast(msg);
        pe_log("mutation", "ecology_banner band=%d label=%s", band->band_id, band->label);
    }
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

    if (g_pe_mut_scope == PE_MUT_SCOPE_EX_AUTO && !is_ex && !is_chrysler)
        return;
    if (g_pe_mut_scope == PE_MUT_SCOPE_EX_CHRYSLER && !is_chrysler && !(is_ex && day >= 6))
        return;

    const PeMutBandConfig *band = select_band(is_chrysler, max_enemy_hp);
    battle->is_chrysler = is_chrysler;
    battle->ex_band = band->band_id;
    battle->bp_cap = band->bp_cap;
    announce_chrysler_ecology(band, is_chrysler);

    /* 1. Check Curated EX Signature Set-Fights first. */
    for (unsigned i = 0; i < sizeof s_ex_set_fights / sizeof s_ex_set_fights[0]; ++i) {
        const PeMutExSetFight *sf = &s_ex_set_fights[i];
        if (sf->room != room || eligible_count < sf->min_enemies)
            continue;
        if (sf->primary == PE_MUT_TWIN_LINK && eligible_count >= 2) {
            pe_mut_assign_twins(eligible_slots[0], eligible_slots[1]);
        } else {
            pe_mut_assign_slot(eligible_slots[0], sf->primary, PE_MUT_NONE, sf->tier);
            if (sf->partner_slot_trait != PE_MUT_NONE && eligible_count >= 2)
                pe_mut_assign_slot(eligible_slots[1], sf->partner_slot_trait, PE_MUT_NONE, PE_MUT_TIER_CHAMPION);
        }
        if (g_pe_mut_active_casts && sf->cast_kind != PE_MUT_CAST_NONE) {
            const int caster_slot = (sf->cast_kind == PE_MUT_CAST_RESONANT_GUARD && eligible_count >= 2)
                                    ? eligible_slots[1] : eligible_slots[0];
            pe_mut_casts_assign(battle, caster_slot, sf->cast_kind);
        }
        record_recent_trait(sf->primary);
        pe_log("mutation", "ex_set_fight room=%d band=%s primary=%s cast=%s bp_cap=%d",
               room, band->label, pe_mut_trait_config(sf->primary)->name,
               pe_mut_cast_name(sf->cast_kind), battle->bp_cap);
        return;
    }

    /* 2. Dynamic Shuffle-Bag & Pacing Wave roll. */
    s_encounter_seq++;
    const uint32_t h0 = ex_mix32((uint32_t)room * 2654435761u ^
                                 (uint32_t)(g_AyaSaveState.new_game_count + 1u) * 2246822519u ^
                                 (uint32_t)eligible_count * 3266489917u ^
                                 s_encounter_seq * 668265263u);

    int chance = band->chance_pct;
    if (g_pe_mut_ex_intensity == PE_MUT_EX_RELENTLESS)
        chance = chance + 20 > 100 ? 100 : chance + 20;

    const int max_dry = is_chrysler ? 2 : 3;
    if (s_dry_streak >= max_dry)
        chance = 100;
    else if (s_stress_streak >= 3 && chance < 100)
        chance /= 2; /* breather room after 3 high-stress fights */

    if ((int)(h0 % 100u) >= chance) {
        s_dry_streak++;
        s_stress_streak = 0;
        pe_log("mutation", "ex_skip room=%d band=%s chance=%d dry=%d",
               room, band->label, chance, s_dry_streak);
        return;
    }

    const int lead_idx = (int)(ex_mix32(h0 ^ 0x1357u) % (uint32_t)eligible_count);
    const int lead_slot = eligible_slots[lead_idx];
    const int lead_species = eligible_species[lead_idx];

    /* Chrysler F61-77 Apex Strain: curated 2-trait Apex enemy. */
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
                record_recent_trait(s_apex_pairs[pick].primary);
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
        record_recent_trait(PE_MUT_TWIN_LINK);
        pe_log("mutation", "ex_band room=%d band=%s twin=1", room, band->label);
        return;
    }

    pe_mut_assign_slot(lead_slot, primary, PE_MUT_NONE, PE_MUT_TIER_CHAMPION);
    record_recent_trait(primary);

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

    assign_dynamic_ex_cast(battle, band, eligible_slots, eligible_count, lead_idx, h0);

    pe_log("mutation", "ex_band room=%d band=%s mutated=%d bp_cap=%d",
           room, band->label, battle->mutated_count, battle->bp_cap);
}
