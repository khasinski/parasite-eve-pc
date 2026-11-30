#ifndef PE_MUTATION_H
#define PE_MUTATION_H

#include <stdint.h>
#include "pe1/battle_runtime.h"
#include "pe1/field_actor.h"

#define PE_MUT_MOD_ID "pe_mutation"
#define PE_MUT_MAX_SLOTS 7

typedef enum PeMutTraitId {
    PE_MUT_NONE = 0,
    PE_MUT_VOLATILE_RUPTURE,
    PE_MUT_SYNAPTIC_CATALYST,
    PE_MUT_CALCIFIED_CARAPACE,
    PE_MUT_NECROTIC_BLOOM,
    PE_MUT_MITO_SIPHON,
    PE_MUT_SYMBIOTIC_SCAVENGER,
    PE_MUT_TWIN_LINK,
    PE_MUT_CRYO_STATIC,
    PE_MUT_HYPER_FRENZY,
    PE_MUT_TRAIT_COUNT
} PeMutTraitId;

typedef enum PeMutTier {
    PE_MUT_TIER_NONE = 0,
    PE_MUT_TIER_CHAMPION = 1,
    PE_MUT_TIER_ALPHA = 2,
    PE_MUT_TIER_APEX = 3
} PeMutTier;

typedef enum PeMutPlaythrough {
    PE_MUT_PLAYTHROUGH_EX = 0,
    PE_MUT_PLAYTHROUGH_NORMAL,
    PE_MUT_PLAYTHROUGH_BOTH,
    PE_MUT_PLAYTHROUGH_COUNT
} PeMutPlaythrough;

typedef enum PeMutScope {
    PE_MUT_SCOPE_PILOT = 0,
    PE_MUT_SCOPE_EX_AUTO = 1,
    PE_MUT_SCOPE_EX_CHRYSLER = 2,
    PE_MUT_SCOPE_ALL_REGULAR = 3,
    PE_MUT_SCOPE_COUNT
} PeMutScope;

typedef enum PeMutExIntensity {
    PE_MUT_EX_STANDARD = 0,
    PE_MUT_EX_RELENTLESS = 1,
    PE_MUT_EX_INTENSITY_COUNT
} PeMutExIntensity;

typedef enum PeMutCastKind {
    PE_MUT_CAST_NONE = 0,
    PE_MUT_CAST_MITO_LANCE,
    PE_MUT_CAST_RESONANT_GUARD,
    PE_MUT_CAST_FORKED_LANCE,
    PE_MUT_CAST_INWARD_BLOOM,
    PE_MUT_CAST_COUNT
} PeMutCastKind;

typedef enum PeMutSfxMode {
    PE_MUT_SFX_MODE_OFF = 0,
    PE_MUT_SFX_MODE_IMPACT = 1,    /* default: silent windup, impact/shatter/surge cues on */
    PE_MUT_SFX_MODE_ALL = 2,       /* includes cast windup alert */
    PE_MUT_SFX_MODE_COUNT
} PeMutSfxMode;

typedef enum PeMutSfx {
    PE_MUT_SFX_WINDUP = 0,
    PE_MUT_SFX_RELEASE,
    PE_MUT_SFX_SHATTER,
    PE_MUT_SFX_SURGE
} PeMutSfx;

typedef enum PeMutCastPhase {
    PE_MUT_CAST_READY = 0,
    PE_MUT_CAST_WINDUP,
    PE_MUT_CAST_ACTIVE,
    PE_MUT_CAST_RECOVERY,
    PE_MUT_CAST_COOLDOWN
} PeMutCastPhase;

typedef struct PeMutCastState {
    PeMutCastKind kind;
    PeMutCastPhase phase;
    int timer;
    int max_timer;
    int beat;                      /* multi-beat casts (Inward Bloom: 0=outer, 1=inner) */
    int ally_slot;                 /* Resonant Guard target slot, or -1 */
    int origin_x, origin_y, origin_z;
    double dir_x, dir_z;           /* unit direction vector locked at windup */
    double length_u;               /* lane length in field units */
    double half_width_u;           /* lane half-width in field units */
    int hit_applied;               /* ensures <= 1 damaging hit per cast */
} PeMutCastState;

typedef struct PeMutTraitConfig {
    PeMutTraitId id;
    const char *name;
    const char *short_tag;
    unsigned char r, g, b;
} PeMutTraitConfig;

typedef struct PeMutTuning {
    /* Volatile Rupture */
    int volatile_pulse_hp_pct;     /* pulse warning below this HP % */
    int volatile_fuse_far;         /* fuse frames when Aya is at range */
    int volatile_fuse_close;       /* fuse frames when Aya is close / melee / shotgun */
    int volatile_close_dist_u;     /* distance threshold for close fuse extension */
    int volatile_blast_radius_u;   /* Aya blast radius in field units */
    int volatile_chain_radius_u;   /* enemy chain-reaction radius in field units */
    int volatile_aya_hp_pct;       /* bounded Aya damage % of max HP */
    int volatile_chain_hp_pct;     /* chain-reaction damage % of target enemy max HP */

    /* Synaptic Catalyst */
    int catalyst_disrupt_frames;   /* link disruption on Burst/AoE/Club packmate hit */
    int catalyst_shock_frames;     /* Cellular Shock slow duration on Catalyst death */
    int catalyst_shock_speed_pct;  /* movement/anim speed % during Cellular Shock */

    /* Calcified Carapace */
    int carapace_shatter_bonus_pct;/* one-time bonus damage % on shatter */
    int carapace_flank_angle;      /* 12-bit relative angle (0..2048) for flank/rear */
    int carapace_shotgun_dist_u;   /* point-blank Shotgun shatter distance */

    /* Necrotic Bloom */
    int necrotic_hp_pct;           /* active below this HP % */
    int necrotic_radius_u;         /* spore aura radius */
    int necrotic_exposure_frames;  /* continuous unpaused frames before graze */
    int necrotic_aya_hp_pct;       /* bounded graze damage % of Aya max HP */

    /* Mitochondrial Siphon (fun-first: mild drain, big PE refill payoff) */
    int siphon_radius_u;           /* active drain range from Aya */
    int siphon_recovery_pct;       /* Aya passive PE recovery % while inside range (75 = -25%) */
    int siphon_surge_pe_pct;       /* instant PE % restored on Siphon kill */

    /* Symbiotic Scavenger (no-heal bounty design) */
    int scavenger_radius_u;        /* corpse absorption range */
    int scavenger_max_stacks;      /* max biomass overcharge stacks */
    int scavenger_power_per_stack; /* +% enemy attack power per stack */
    int scavenger_bounty_pe_pct;   /* instant PE % burst on killing empowered Scavenger */

    /* Bio-Resonant Pair / Twin-Link */
    int twin_echo_pct;             /* % of damage echoed to live twin */
    int twin_grace_frames;         /* generous double-kill window after first twin dies */
    int twin_berserk_speed_pct;    /* movement/anim speed % during Berserk Grief (110 = +10%) */
    int twin_break_pe_pct;         /* instant PE % burst on killing second twin in window */

    /* Cryo-Static Shell (EX-exclusive hit-cadence shatter) */
    int cryo_rapid_hits;           /* hits within window to shatter (4) */
    int cryo_window_frames;        /* cadence window in unpaused frames (60) */
    int cryo_heavy_hp_pct;         /* single hit >= this % of max HP shatters immediately (25) */
    int cryo_shatter_bonus_pct;    /* bonus damage % on cryo shatter (20) */
    int cryo_chill_frames;         /* slow duration after shatter (45) */
    int cryo_chill_speed_pct;      /* speed % during Cryo-Chill (65 = -35% slow) */

    /* Hyper-Metabolic Frenzy (EX-exclusive Rusher/Controller tempo trait) */
    int frenzy_dormant_frames;     /* normal phase frames (120) */
    int frenzy_overdrive_frames;   /* overdrive phase frames (90) */
    int frenzy_overdrive_speed_pct;/* speed % during Overdrive (118 = +18%) */
    int frenzy_crash_frames;       /* Metabolic Crash slow duration on interrupt (60) */
    int frenzy_crash_speed_pct;    /* speed % during Metabolic Crash (65 = -35% slow) */

    /* Rewards */
    int bp_champion;               /* BP per Champion */
    int bp_alpha;                  /* BP per Alpha */
    int bp_apex;                   /* BP per Apex (Chrysler F61-77) */
    int bp_battle_cap;             /* standard cap (+2) */
    int bp_chrysler_high_cap;      /* Chrysler F41-77 cap (+3) */
} PeMutTuning;

typedef struct PeMutSlotState {
    PeMutTraitId trait;
    PeMutTraitId secondary_trait;  /* PE_MUT_NONE unless Apex (Chrysler F61-77) */
    PeMutTier tier;
    int assigned;
    int was_alive;
    int defeated;
    int shattered;                 /* Calcified Carapace broken */

    /* Volatile Rupture death-swell fuse */
    int volatile_armed;
    int volatile_fuse;
    int volatile_max_fuse;
    int volatile_x, volatile_y, volatile_z;

    /* Synaptic Catalyst link disruption & Cellular Shock */
    int link_disrupt_frames;
    int shock_frames;

    /* Necrotic Bloom proximity exposure */
    int necrotic_exposure;

    /* Symbiotic Scavenger overcharge stacks (no heal, higher stakes + bounty) */
    int scavenger_stacks;

    /* Bio-Resonant Pair / Twin-Link */
    int twin_partner;              /* partner slot index, or -1 */
    int twin_grace_frames;         /* >0: countdown after partner died */
    int twin_berserk;              /* 1: grace expired, twin is in Berserk Grief */

    /* Cryo-Static Shell */
    int cryo_shattered;
    int cryo_hits;
    int cryo_window_timer;
    int cryo_chill_frames;

    /* Hyper-Metabolic Frenzy */
    int frenzy_timer;
    int frenzy_overdrive;
    int frenzy_crashed_cycle;
    int frenzy_crash_frames;

    /* Active enemy cast & Fracture counter-opening */
    PeMutCastState cast;
    int fracture_frames;           /* >0: next ordinary hit deals +25% Fracture bonus */

    /* Brief HUD feedback flash */
    int flash_frames;
    unsigned char flash_r, flash_g, flash_b;
} PeMutSlotState;

typedef struct PeMutBattleState {
    int active;
    int room;
    int is_chrysler;
    int ex_band;                   /* 0 = non-EX, 1..6 = EX Days, 11..17 = Chrysler Bands 1..7 */
    int bp_cap;                    /* battle BP cap (+2 or +3 in high Chrysler) */
    int mutated_count;
    int catalyst_active;
    int siphon_draining;           /* 1 while any live Siphon is within range of Aya */
    int twin_berserk_active;       /* 1 while any live Twin is in Berserk Grief */
    int cast_active_slot;          /* slot currently owning the threat window, or -1 */
    int battle_ticks;              /* unpaused battle simulation frames */
    int tracked_alive[PE_MUT_MAX_SLOTS];
    uint32_t seed;
    PeMutSlotState slots[PE_MUT_MAX_SLOTS];
} PeMutBattleState;

static inline int pe_mut_slot_has_trait(const PeMutSlotState *st, PeMutTraitId trait)
{
    return st && st->assigned && trait != PE_MUT_NONE &&
           (st->trait == trait || st->secondary_trait == trait);
}

/* Shared runtime settings (owned by pe_mutation.c) */
extern int g_pe_mut_enabled;
extern int g_pe_mut_scope;
extern int g_pe_mut_playthrough;
extern int g_pe_mut_ex_intensity;
extern int g_pe_mut_active_casts;
extern int g_pe_mut_sfx_mode;
extern int g_pe_mut_indicators;
extern int g_pe_mut_bp_bonus;

/* Read-only config & state accessors */
const PeMutTraitConfig *pe_mut_trait_config(PeMutTraitId id);
const PeMutTuning *pe_mut_tuning(void);
const PeMutBattleState *pe_mut_state(void);

/* Core hooks (pe_mutation_core.c) */
void pe_mut_reset_battle(void);
int pe_mut_on_battle_update(void *context, void *user);
int pe_mut_on_enemy_damage(void *context, void *user);
int pe_mut_on_actor_step(void *context, void *user);
int pe_mut_on_pe_recovery(void *context, void *user);
int pe_mut_on_enemy_power(void *context, void *user);
int pe_mut_on_battle_rewards(void *context, void *user);

/* EX Mode & Chrysler director (pe_mutation_ex.c) */
int pe_mut_ex_is_frenzy_eligible(int species);
void pe_mut_ex_assign_encounter(PeMutBattleState *battle, int room,
                                const int *eligible_slots, const int *eligible_species,
                                int eligible_count, int is_chrysler, int max_enemy_hp);

/* Active enemy casts (pe_mutation_casts.c) */
const char *pe_mut_cast_name(PeMutCastKind kind);
void pe_mut_casts_assign(PeMutBattleState *battle, int slot_idx, PeMutCastKind kind);
void pe_mut_casts_update(PeMutBattleState *battle);
void pe_mut_casts_on_enemy_damage(PeMutBattleState *battle, int slot_idx,
                                  int *damage, int ordinary);
void pe_mut_casts_draw_hud(const PeMutBattleState *battle, unsigned buffer);

/* Bestiary "Mutations" codex & in-combat Target Preview (pe_mutation_codex.c) */
void pe_mut_codex_init(void);
void pe_mut_codex_reset_battle(void);
void pe_mut_codex_record_trait(PeMutTraitId trait);
void pe_mut_codex_record_cast(PeMutCastKind kind);
int pe_mut_on_target_preview(void *context, void *user);

/* HUD hook (pe_mutation_hud.c) */
int pe_mut_on_battle_hud(void *context, void *user);

/* Helpers shared between core, EX director, casts, and HUD */
const FieldActor *pe_mut_find_actor_for_slot(int slot_index);
int pe_mut_project_world_point(int fixed_x, int fixed_y, int fixed_z, double *out_sx, double *out_sy);
void pe_mut_apply_aya_damage(int pct_max_hp, const char *reason);
void pe_mut_play_sfx(PeMutSfx sfx);
void pe_mut_assign_slot(int slot_idx, PeMutTraitId trait, PeMutTraitId secondary, PeMutTier tier);
void pe_mut_assign_twins(int slot_a, int slot_b);

#endif
