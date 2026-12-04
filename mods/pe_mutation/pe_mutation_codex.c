#include <stdio.h>
#include <string.h>

#include "pe_mutation.h"
#include "pe_hooks.h"
#include "pe_mod_host.h"
#include "pe_services.h"
#include "pe1/battle_runtime.h"
#include "pe1/battle_start.h"
#include "pe1/player_entity.h"

/* Bestiary "Mutations" codex + in-combat Target Preview + first-sighting field hints.
 * Uses the optional "bestiary" v1 service cleanly so pe_mutation has zero hard link
 * dependency on pe_collection and degrades gracefully if Collection is disabled. */

typedef struct PeMutCodexEntry {
    PeCreatureInfo info;
    PeBestiaryNotes notes;
    uint16_t model_map;
    uint8_t model_actor;
    const char *combat_tip;
} PeMutCodexEntry;

static const PeMutCodexEntry s_trait_codex[PE_MUT_TRAIT_COUNT] = {
    [PE_MUT_VOLATILE_RUPTURE] = {
        .info = { "pe_mut/volatile_rupture", "Volatile Rupture", "Mutations", 0, 1, 0, 0, 0, 0, NULL, NULL, 0, 0 },
        .notes = {
            "Volatile Rupture  [Mutation Trait]",
            "Tell: Orange-red badge; pulses below 30% HP and swells on death.",
            "Effect: Detonates after a short fuse, hurting Aya and nearby enemies.",
            "Counter: Step clear after lethal blow, or bait packmates for chain blasts.",
        },
        .model_map = 59, .model_actor = 5,
        .combat_tip = "Explodes on death; step clear or bait packmates into the blast",
    },
    [PE_MUT_SYNAPTIC_CATALYST] = {
        .info = { "pe_mut/synaptic_catalyst", "Synaptic Catalyst", "Mutations", 0, 1, 0, 0, 0, 0, NULL, NULL, 0, 0 },
        .notes = {
            "Synaptic Catalyst  [Mutation Trait]",
            "Tell: Cyan badge with pulsing filaments linking nearby packmates.",
            "Effect: Boosts nearby allies' aggression and pack flanking.",
            "Counter: Kill Catalyst first to trigger Cellular Shock (slows survivors).",
        },
        .model_map = 81, .model_actor = 3,
        .combat_tip = "Empowers nearby allies; kill first to shock & slow the pack",
    },
    [PE_MUT_CALCIFIED_CARAPACE] = {
        .info = { "pe_mut/calcified_carapace", "Calcified Carapace", "Mutations", 0, 1, 0, 0, 0, 0, NULL, NULL, 0, 0 },
        .notes = {
            "Calcified Carapace  [Mutation Trait]",
            "Tell: Pale osseous gold badge above enemy.",
            "Effect: Front hits deal normal damage; flanks expose a brittle shell.",
            "Counter: Flank, Acid/Heat mods, point-blank Shotgun, or Launcher shatters (+35%).",
        },
        .model_map = 85, .model_actor = 3,
        .combat_tip = "Flank, Acid/Heat, close Shotgun, or Launcher shatters (+35%)",
    },
    [PE_MUT_NECROTIC_BLOOM] = {
        .info = { "pe_mut/necrotic_bloom", "Necrotic Bloom", "Mutations", 0, 1, 0, 0, 0, 0, NULL, NULL, 0, 0 },
        .notes = {
            "Necrotic Bloom  [Mutation Trait]",
            "Tell: Toxic green badge; activates when wounded below 40% HP.",
            "Effect: Lingering spore aura grazes Aya if she stands point-blank too long.",
            "Counter: Finish wounded host quickly or maintain mid-range spacing.",
        },
        .model_map = 104, .model_actor = 4,
        .combat_tip = "Emits spore aura below 40% HP; keep spacing or finish quickly",
    },
    [PE_MUT_MITO_SIPHON] = {
        .info = { "pe_mut/mito_siphon", "Mitochondrial Siphon", "Mutations", 0, 1, 0, 0, 0, 0, NULL, NULL, 0, 0 },
        .notes = {
            "Mitochondrial Siphon  [Mutation Trait]",
            "Tell: Violet badge and tether to Aya when within drain range.",
            "Effect: Slows Aya's passive PE recovery by 25% while nearby.",
            "Counter: Prioritize kill for an instant +35% Parasite Energy Bio-Surge.",
        },
        .model_map = 406, .model_actor = 4,
        .combat_tip = "Slows PE recovery nearby; kill for an instant +35% PE surge",
    },
    [PE_MUT_SYMBIOTIC_SCAVENGER] = {
        .info = { "pe_mut/symbiotic_scavenger", "Symbiotic Scavenger", "Mutations", 0, 1, 0, 0, 0, 0, NULL, NULL, 0, 0 },
        .notes = {
            "Symbiotic Scavenger  [Mutation Trait]",
            "Tell: Amber-gold badge with overcharge pips above head.",
            "Effect: Absorbs fallen packmates for +15% attack power per stack (no heal).",
            "Counter: Focus early, or kill empowered Scavenger for +20% PE bounty.",
        },
        .model_map = 110, .model_actor = 5,
        .combat_tip = "Gains power from fallen allies; kill early or claim +20% PE bounty",
    },
    [PE_MUT_TWIN_LINK] = {
        .info = { "pe_mut/twin_link", "Bio-Resonant Pair", "Mutations", 0, 1, 0, 0, 0, 0, NULL, NULL, 0, 0 },
        .notes = {
            "Bio-Resonant Pair  [Alpha Trait]",
            "Tell: Paired violet badges linked by a resonant filament.",
            "Effect: Echoes 20% damage between twins; survivor enrages if left alive.",
            "Counter: Defeat second twin within 4s window for +20% PE Resonance Break.",
        },
        .model_map = 107, .model_actor = 5,
        .combat_tip = "Echoes 20% damage to twin; defeat both within 4s for +20% PE",
    },
    [PE_MUT_CRYO_STATIC] = {
        .info = { "pe_mut/cryo_static", "Cryo-Static Shell", "Mutations", 0, 1, 0, 0, 0, 0, NULL, NULL, 0, 0 },
        .notes = {
            "Cryo-Static Shell  [EX Trait]",
            "Tell: Ice-blue badge above enemy.",
            "Effect: Normal hits build crystalline stress toward a Cryo Shatter.",
            "Counter: Land 4 rapid hits or 1 heavy hit (25% HP) for +20% dmg & chill.",
        },
        .model_map = 66, .model_actor = 5,
        .combat_tip = "4 rapid hits or 1 heavy hit shatters for +20% dmg & slow",
    },
    [PE_MUT_HYPER_FRENZY] = {
        .info = { "pe_mut/hyper_frenzy", "Hyper-Metabolic Frenzy", "Mutations", 0, 1, 0, 0, 0, 0, NULL, NULL, 0, 0 },
        .notes = {
            "Hyper-Metabolic Frenzy  [EX Trait]",
            "Tell: Crimson badge that flashes rapidly during Overdrive cycles.",
            "Effect: Periodically surges +18% movement & attack speed.",
            "Counter: Any hit during Overdrive triggers Metabolic Crash (-35% slow).",
        },
        .model_map = 80, .model_actor = 5,
        .combat_tip = "Surges in crimson Overdrive; shoot during Overdrive to crash & slow",
    },
};

static const PeMutCodexEntry s_cast_codex[PE_MUT_CAST_COUNT] = {
    [PE_MUT_CAST_MITO_LANCE] = {
        .info = { "pe_mut/mito_lance", "Mitochondrial Lance", "Mutations", 0, 1, 0, 0, 0, 0, NULL, NULL, 0, 0 },
        .notes = {
            "Mitochondrial Lance  [Active Enemy Cast]",
            "Tell: Glowing amber floor beam & emitter halo charging toward Aya.",
            "Effect: Locks aim at windup and fires a bounded bio-energy lance.",
            "Counter: Sidestep lane, or shoot caster during windup to Interrupt & Fracture (+25%).",
        },
        .model_map = 85, .model_actor = 3,
        .combat_tip = "Sidestep amber floor beam or shoot during windup to Interrupt (+25%)",
    },
    [PE_MUT_CAST_RESONANT_GUARD] = {
        .info = { "pe_mut/resonant_guard", "Resonant Guard", "Mutations", 0, 1, 0, 0, 0, 0, NULL, NULL, 0, 0 },
        .notes = {
            "Resonant Guard  [Active Enemy Cast]",
            "Tell: Continuous cyan energy beam and glowing floor ward on an ally.",
            "Effect: Reduces incoming damage to the guarded ally by 25%.",
            "Counter: Shoot the caster to snap the tether & Fracture the ally (+25%).",
        },
        .model_map = 308, .model_actor = 4,
        .combat_tip = "Shoot the cyan-tether caster to break ward & Fracture ally (+25%)",
    },
    [PE_MUT_CAST_FORKED_LANCE] = {
        .info = { "pe_mut/forked_lance", "Forked Lance", "Mutations", 0, 1, 0, 0, 0, 0, NULL, NULL, 0, 0 },
        .notes = {
            "Forked Lance  [Chrysler EX Cast]",
            "Tell: Twin V-shaped amber plasma lanes branching from the caster.",
            "Effect: Threatens both flanks while leaving a safe strip down the middle.",
            "Counter: Hold the center gap for close fire, or shoot windup to Interrupt (+25%).",
        },
        .model_map = 406, .model_actor = 3,
        .combat_tip = "Hold safe center gap between twin beams or shoot windup to Interrupt",
    },
    [PE_MUT_CAST_INWARD_BLOOM] = {
        .info = { "pe_mut/inward_bloom", "Inward Bloom", "Mutations", 0, 1, 0, 0, 0, 0, NULL, NULL, 0, 0 },
        .notes = {
            "Inward Bloom  [Chrysler EX Cast]",
            "Tell: Two-beat emerald floor ring — outer band warns & pulses, then inner core.",
            "Effect: Forces clean radial movement across the two concentric beats.",
            "Counter: Step outward/inward past spent band, or shoot windup to Interrupt (+25%).",
        },
        .model_map = 104, .model_actor = 4,
        .combat_tip = "Outer emerald ring fires first, then inner — step across or Interrupt",
    },
};

static int s_codex_registered = 0;
static int s_trait_handles[PE_MUT_TRAIT_COUNT];
static int s_cast_handles[PE_MUT_CAST_COUNT];
static uint8_t s_trait_hinted[PE_MUT_TRAIT_COUNT];
static uint8_t s_cast_hinted[PE_MUT_CAST_COUNT];
static int s_last_preview_slot = -1;

static void register_one_entry(const PeBestiaryApi *api, const PeMutCodexEntry *e, int *out_handle)
{
    int h = api->find(e->info.key);
    if (h < 0)
        h = api->add(&e->info);
    if (h < 0) {
        *out_handle = -1;
        return;
    }
    if (api->set_notes)
        api->set_notes(h, &e->notes);
    if (api->set_model && e->model_map > 0) {
        PeModelSource src;
        memset(&src, 0, sizeof src);
        src.kind = PE_MODEL_ROOM;
        src.map = e->model_map;
        src.actor = e->model_actor;
        api->set_model(h, 0, &src);
    }
    *out_handle = h;
}

void pe_mut_codex_init(void)
{
    if (s_codex_registered)
        return;
    for (int i = 0; i < PE_MUT_TRAIT_COUNT; ++i) s_trait_handles[i] = -1;
    for (int i = 0; i < PE_MUT_CAST_COUNT; ++i) s_cast_handles[i] = -1;

    const PeBestiaryApi *api = (const PeBestiaryApi *)pe_service_get("bestiary", 1);
    if (!api || !api->add || !api->find)
        return;

    for (int t = 1; t < PE_MUT_TRAIT_COUNT; ++t)
        register_one_entry(api, &s_trait_codex[t], &s_trait_handles[t]);
    for (int c = 1; c < PE_MUT_CAST_COUNT; ++c)
        register_one_entry(api, &s_cast_codex[c], &s_cast_handles[c]);

    s_codex_registered = 1;
    pe_log("mutation", "codex_registered traits=%d casts=%d",
           PE_MUT_TRAIT_COUNT - 1, PE_MUT_CAST_COUNT - 1);
}

void pe_mut_codex_reset_battle(void)
{
    s_last_preview_slot = -1;
}

void pe_mut_codex_record_trait(PeMutTraitId trait)
{
    if (trait <= PE_MUT_NONE || trait >= PE_MUT_TRAIT_COUNT)
        return;
    pe_mut_codex_init();

    const PeBestiaryApi *api = (const PeBestiaryApi *)pe_service_get("bestiary", 1);
    const int h = s_trait_handles[trait];
    if (api && h >= 0 && !(api->state(h) & PE_BESTIARY_MET)) {
        api->unlock(h, PE_BESTIARY_MET);
        pe_log("mutation", "codex_unlock key=%s", s_trait_codex[trait].info.key);
    }

    if (!s_trait_hinted[trait] && s_trait_codex[trait].combat_tip) {
        s_trait_hinted[trait] = 1;
        char msg[128];
        snprintf(msg, sizeof msg, "%s: %s",
                 s_trait_codex[trait].info.name, s_trait_codex[trait].combat_tip);
        pe_toast(msg);
    }
}

void pe_mut_codex_record_cast(PeMutCastKind kind)
{
    if (kind <= PE_MUT_CAST_NONE || kind >= PE_MUT_CAST_COUNT)
        return;
    pe_mut_codex_init();

    const PeBestiaryApi *api = (const PeBestiaryApi *)pe_service_get("bestiary", 1);
    const int h = s_cast_handles[kind];
    if (api && h >= 0 && !(api->state(h) & PE_BESTIARY_MET)) {
        api->unlock(h, PE_BESTIARY_MET);
        pe_log("mutation", "codex_unlock key=%s", s_cast_codex[kind].info.key);
    }

    if (!s_cast_hinted[kind] && s_cast_codex[kind].combat_tip) {
        s_cast_hinted[kind] = 1;
        char msg[128];
        snprintf(msg, sizeof msg, "%s: %s",
                 s_cast_codex[kind].info.name, s_cast_codex[kind].combat_tip);
        pe_toast(msg);
    }
}

/* In-combat Target Preview hook: while Aya highlights an enemy in Attack/PE aiming,
 * surface a concise 1-line readout of its active Mutation trait / Cast / Fracture state. */
int pe_mut_on_target_preview(void *context, void *user)
{
    (void)user;
    const PeHookTargetPreview *preview = (const PeHookTargetPreview *)context;
    if (!g_pe_mut_enabled || !preview)
        return 0;

    if (preview->phase == 0)
        return 0;
    if (!preview->object) {
        s_last_preview_slot = -1;
        return 0;
    }

    const PeMutBattleState *state = pe_mut_state();
    if (!state || !state->active)
        return 0;

    int found = -1;
    for (int i = 0; i < PE_MUT_MAX_SLOTS; ++i) {
        if (!g_BattleEnemySlots[i].active || g_BattleEnemySlots[i].combatant.hpAlive <= 0)
            continue;
        const FieldActor *actor = pe_mut_find_actor_for_slot(i);
        if (!actor)
            continue;
        const BattleEntity *ent = (const BattleEntity *)actor;
        if ((const void *)actor == preview->object ||
            (const void *)&ent->renderObject == preview->object) {
            found = i;
            break;
        }
    }

    if (found < 0 || found == s_last_preview_slot)
        return 0;
    s_last_preview_slot = found;

    const PeMutSlotState *st = &state->slots[found];
    char msg[144];
    msg[0] = 0;

    if (st->fracture_frames > 0) {
        snprintf(msg, sizeof msg, "[Fractured] Next hit deals +25%% bonus damage!");
    } else if (g_pe_mut_active_casts && st->cast.kind != PE_MUT_CAST_NONE &&
               (st->cast.phase == PE_MUT_CAST_WINDUP || st->cast.phase == PE_MUT_CAST_ACTIVE)) {
        snprintf(msg, sizeof msg, "[%s] %s",
                 s_cast_codex[st->cast.kind].info.name,
                 s_cast_codex[st->cast.kind].combat_tip);
    } else if (st->assigned && st->secondary_trait != PE_MUT_NONE) {
        snprintf(msg, sizeof msg, "[Apex] %s + %s",
                 pe_mut_trait_config(st->trait)->name,
                 pe_mut_trait_config(st->secondary_trait)->name);
    } else if (st->assigned && st->trait > PE_MUT_NONE && st->trait < PE_MUT_TRAIT_COUNT) {
        snprintf(msg, sizeof msg, "[%s] %s",
                 s_trait_codex[st->trait].info.name,
                 s_trait_codex[st->trait].combat_tip);
    } else if (g_pe_mut_active_casts && st->cast.kind != PE_MUT_CAST_NONE) {
        snprintf(msg, sizeof msg, "[%s] %s",
                 s_cast_codex[st->cast.kind].info.name,
                 s_cast_codex[st->cast.kind].combat_tip);
    }

    if (msg[0]) {
        pe_toast(msg);
        pe_log("mutation", "target_preview room=%d slot=%d msg=%s", state->room, found, msg);
    }
    return 0;
}
