#ifndef PE_RE_TUNING_H
#define PE_RE_TUNING_H
/* Modular, portable combat tuning profiles for RE-Play (game-neutral).
 *
 * Each source game (RE2, RE1, RE3, Dino Crisis, ...) supplies a PeReCombatTuning profile
 * with per-stage HP/EXP/hearing curves, global attack spacing, ammo pickup scaling, and
 * auto-aim headshot/decapitation rules. Shared battle and enemy code reads only this
 * contract and never hardcodes game-specific balance constants. */
#include <stdint.h>

enum {
    PE_RE_TUNING_CLASSIC = 0,       /* Vanilla RE2 life, flat EXP, no auto-aim headshot bonus */
    PE_RE_TUNING_PE_RPG = 1,        /* Accelerated Lv 1->34 EXP (unlocks Liberate), scaled HP, headshot %, St1 crowd relief */
    PE_RE_TUNING_SURVIVAL_HARD = 2, /* Tougher regular/boss HP, tighter attack gap, 0.8x ammo pickups, headshot % */
    PE_RE_TUNING_PRESETS = 3
};

/* Weapon class indices for auto-aim headshot rules (maps cleanly from PE1 weapon classes
 * or any future host's weapon archetypes). */
enum {
    PE_RE_WCLASS_HANDGUN = 0,
    PE_RE_WCLASS_SHOTGUN = 1,
    PE_RE_WCLASS_SMG = 2,
    PE_RE_WCLASS_RIFLE = 3,         /* PE1 Rifle / RE2 Magnum */
    PE_RE_WCLASS_GRENADE = 4,
    PE_RE_WCLASS_ROCKET = 5,
    PE_RE_WCLASS_CLUB = 6,
    PE_RE_WCLASS_BOWGUN = 7,
    PE_RE_WCLASS_COUNT = 8
};

#define PE_RE_TUNING_STAGES 8

typedef struct PeReHeadshotRule {
    uint8_t chance_pct;             /* auto-aim headshot % (0 = disabled) */
    uint16_t mult_pct;              /* damage multiplier in % (185 = 1.85x) */
    uint8_t decap_hp_pct;           /* instant-kill HP threshold % on decap-eligible foes (0 = none) */
    uint8_t decap_chance_pct;       /* % chance to decapitate on a qualifying headshot */
} PeReHeadshotRule;

typedef struct PeReCombatTuning {
    const char *preset;
    float hp_scale[PE_RE_TUNING_STAGES];        /* regular enemy HP multiplier per 0-based stage */
    float boss_hp_scale[PE_RE_TUNING_STAGES];   /* boss HP multiplier per 0-based stage */
    float exp_scale[PE_RE_TUNING_STAGES];       /* EXP multiplier per 0-based stage (matches PE1 LEVEL_EXP) */
    float hearing_scale[PE_RE_TUNING_STAGES];   /* gunfire hearing_radius multiplier per 0-based stage */
    float ammo_pickup_scale;                    /* multiplier on ammo pickup counts (1.0 = vanilla) */
    /* Carry cap per ammo type, in the game's own case slots: the game pack's stack_max (RE2's Item_max, one
     * case slot's worth) times this. 0: no cap but PE's own 999 (a game or profile that gives none). */
    uint8_t ammo_cap_slots;
    /* RE-Play's one melee weapon (inventory doc 13.3): its base Attack in this preset. It sits in a slot of its
     * own outside the bag and grows only with the player's level and BP. 0: no such weapon, the host's own
     * melee weapons stay as they are (a game or profile that gives none). */
    uint8_t melee_attack;
    /* The BP shop (inventory doc 13.3; pe_re_shop.h): what one step costs, by what it buys. 0: not for sale.
     * A profile with every price 0 has no shop (RE2's Classic). */
    uint16_t bp_gun_attack;                     /* a gun's Attack, a point */
    uint16_t bp_melee_attack;                   /* the melee weapon's Attack, a point */
    uint16_t bp_capacity;                       /* an Item Capacity step (a bigger bag) */
    uint16_t bp_other;                          /* Range, Bullets, armor and the player's other stats */
    /* Item Capacity may grow the bag to this many slots, no further (0: the host's own limit). Level-ups
     * still grow it as the host does. */
    uint8_t bag_cap;
    /* Enemy HP (regular and boss) times this per 0-based stage, for the host's gun upgrades RE-Play leaves out
     * that BP doesn't buy back (inventory doc 13.4). 0: no cut. */
    float hp_cut[PE_RE_TUNING_STAGES];
    /* The level band's lower half (inventory doc 13.4): the player's level (as the host shows it) the preset
     * expects by the end of each 0-based stage. 0 for a stage, or band_step_pct 0: no band. RE-Play can't see
     * how far into a stage the player is, so the middle of the stage stands for it (from the last stage's
     * level, or 1, to this one's). Below that by more than band_width levels, enemy HP drops band_step_pct
     * a level, at most band_cap_pct. No catch-up EXP and nothing above the band. */
    uint8_t expected_level[PE_RE_TUNING_STAGES];
    uint8_t band_width;
    uint8_t band_step_pct;
    uint8_t band_cap_pct;
    /* What a fight gives beyond EXP and BP. drop_one_in: a kill's rare ammo drop, 1 in this many, 0 none
     * (the pack's drop table, pe_re_drops.h). host_rewards: 1 lets the host game's own extra battle
     * rewards run (on PE1: extra Junk and the rare cascade); 0 turns them off. host_shop: 1 shows the host
     * game's own supply shop (on PE1: Requisition); 0 hides it. Both are asked through the host's
     * reward_rules service, never by a game's name. */
    uint8_t drop_one_in;
    uint8_t host_rewards;
    uint8_t host_shop;
    uint16_t attack_gap_ticks;                  /* 60Hz global gap between foe attacks (0 = rule default) */
    uint16_t boss_headshot_cap_pct;             /* cap on headshot bonus portion for bosses (e.g. 65%) */
    PeReHeadshotRule headshot[PE_RE_WCLASS_COUNT];
} PeReCombatTuning;

int pe_re_tuning_preset_count(void);
const char *pe_re_tuning_preset_name(int preset);
int pe_re_tuning_get_preset(void);
void pe_re_tuning_set_preset(int preset);
int *pe_re_tuning_preset_ptr(void);

/* Active tuning profile for `game` (e.g. "re2"). Unknown games receive a neutral 1.0x profile. */
const PeReCombatTuning *pe_re_tuning_active(const char *game);
const PeReCombatTuning *pe_re_tuning_for(const char *game, int preset);

/* The level the profile expects partway through a 0-based stage (the middle of it), 0 with no band. */
float pe_re_tuning_expected_level(const PeReCombatTuning *t, unsigned stage);
/* Enemy HP times this for a player at `level` (as the host shows it; 0: not known) in a 0-based stage: 1.0
 * inside or above the band, less below it, 1.0 with no band. */
float pe_re_tuning_band_scale(const PeReCombatTuning *t, unsigned stage, int level);
/* pe_re_tuning_enemy_stats with the player's level, so the band applies. */
void pe_re_tuning_enemy_stats_at(const PeReCombatTuning *t, unsigned stage, int boss, int level,
                                 int base_hp, int base_exp, int *out_hp, int *out_exp);
/* Scale enemy HP (with the profile's hp_cut) and EXP for a 0-based stage. No band. Output pointers may be NULL. */
void pe_re_tuning_enemy_stats(const PeReCombatTuning *t, unsigned stage, int boss,
                              int base_hp, int base_exp, int *out_hp, int *out_exp);

/* Hearing radius multiplier for a 0-based stage (always >= 0.1f). */
float pe_re_tuning_hearing_scale(const PeReCombatTuning *t, unsigned stage);

/* Scale an ammo pickup count (minimum 1 when raw_count > 0). */
unsigned pe_re_tuning_ammo_count(const PeReCombatTuning *t, unsigned raw_count);

/* PE's own ceiling on any reserve of rounds. */
#define PE_RE_AMMO_CEILING 999

/* How many of the game's ammo `item` Aya may carry under profile `t` when one case slot holds `stack_max`:
 * stack_max times the profile's ammo_cap_slots, never above PE_RE_AMMO_CEILING. */
int pe_re_tuning_ammo_cap(const PeReCombatTuning *t, int stack_max);
/* The same for the game being played, with its pack's stack sizes and the active preset. */
int pe_re_ammo_carry_cap(const char *game, uint16_t item);
/* 1 if `count` more of `item` fit on top of `carried`. A pickup that doesn't fit stays in the room whole. */
int pe_re_ammo_fits(const char *game, uint16_t item, int carried, unsigned count);

/* Deterministic headshot evaluator (caller supplies rolls in 0..99).
 * Returns scaled damage (equals base_damage if no headshot); sets *out_decap = 1 on decapitation. */
int pe_re_tuning_eval_headshot(const PeReCombatTuning *t, int weapon_class, int boss,
                               int decap_eligible, int cur_hp, int max_hp,
                               unsigned roll100, unsigned decap_roll100,
                               int base_damage, int *out_headshot, int *out_decap);


#endif
