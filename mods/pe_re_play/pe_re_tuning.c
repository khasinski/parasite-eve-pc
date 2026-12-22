/* Portable combat tuning profiles for RE-Play (see pe_re_tuning.h). */
#include "pe_re_tuning.h"
#include "pe_re_game_pack.h"

#include <math.h>
#include <stddef.h>
#include <string.h>

static int s_preset = PE_RE_TUNING_CLASSIC;

static const char *const k_preset_names[PE_RE_TUNING_PRESETS] = {
    "Classic RE2",
    "RPG Balanced",
    "Survival Hard",
};

/* Neutral fallback for games without a custom tuning profile (RE1, RE3, Dino Crisis, ...). */
static const PeReCombatTuning k_neutral = {
    .preset = "Classic",
    .hp_scale = {1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f},
    .boss_hp_scale = {1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f},
    .exp_scale = {1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f},
    .hearing_scale = {1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f},
    .ammo_pickup_scale = 1.0f,
    .attack_gap_ticks = 0,
    .boss_headshot_cap_pct = 65,
};

/* RE2 calibrated presets (derived from tools/re2_balance_sim.py across Leon A/B, Claire A/B, HUNK). */
const PeReCombatTuning pe_re_tuning_re2_presets[PE_RE_TUNING_PRESETS] = {
    [PE_RE_TUNING_CLASSIC] = {
        .preset = "Classic RE2",
        .hp_scale = {1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f},
        .boss_hp_scale = {1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f},
        .exp_scale = {1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f},
        .hearing_scale = {1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f},
        .ammo_pickup_scale = 1.0f,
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

static int clamp_preset(int preset) {
    return preset < 0 ? 0 : preset >= PE_RE_TUNING_PRESETS ? PE_RE_TUNING_PRESETS - 1 : preset;
}

int pe_re_tuning_preset_count(void) { return PE_RE_TUNING_PRESETS; }

const char *pe_re_tuning_preset_name(int preset) {
    return k_preset_names[clamp_preset(preset)];
}

int pe_re_tuning_get_preset(void) { return clamp_preset(s_preset); }

void pe_re_tuning_set_preset(int preset) { s_preset = clamp_preset(preset); }

int *pe_re_tuning_preset_ptr(void) { return &s_preset; }

const PeReCombatTuning *pe_re_tuning_for(const char *game, int preset) {
    const PeReGamePack *pack = pe_re_game_pack(game);
    return pack && pack->tuning ? &pack->tuning[clamp_preset(preset)] : &k_neutral;
}

const PeReCombatTuning *pe_re_tuning_active(const char *game) {
    return pe_re_tuning_for(game, s_preset);
}

void pe_re_tuning_enemy_stats(const PeReCombatTuning *t, unsigned stage, int boss,
                              int base_hp, int base_exp, int *out_hp, int *out_exp) {
    const unsigned st = stage < PE_RE_TUNING_STAGES ? stage : PE_RE_TUNING_STAGES - 1;
    const float h_mul = t ? (boss ? t->boss_hp_scale[st] : t->hp_scale[st]) : 1.0f;
    const float e_mul = t ? t->exp_scale[st] : 1.0f;
    if (out_hp) {
        long v = lround((double)base_hp * (h_mul > 0.0f ? (double)h_mul : 1.0));
        if (v < 1) v = 1;
        if (v > 30000) v = 30000;
        *out_hp = (int)v;
    }
    if (out_exp) {
        long v = lround((double)base_exp * (e_mul > 0.0f ? (double)e_mul : 1.0));
        if (v < 1) v = 1;
        if (v > 65000) v = 65000;
        *out_exp = (int)v;
    }
}

float pe_re_tuning_hearing_scale(const PeReCombatTuning *t, unsigned stage) {
    const unsigned st = stage < PE_RE_TUNING_STAGES ? stage : PE_RE_TUNING_STAGES - 1;
    const float s = t ? t->hearing_scale[st] : 1.0f;
    return s >= 0.1f ? s : 0.1f;
}

unsigned pe_re_tuning_ammo_count(const PeReCombatTuning *t, unsigned raw_count) {
    if (!raw_count) return 0;
    const float s = t && t->ammo_pickup_scale > 0.0f ? t->ammo_pickup_scale : 1.0f;
    if (s == 1.0f) return raw_count;
    long v = lround((double)raw_count * (double)s);
    return v < 1 ? 1u : (unsigned)v;
}

int pe_re_tuning_eval_headshot(const PeReCombatTuning *t, int weapon_class, int boss,
                               int decap_eligible, int cur_hp, int max_hp,
                               unsigned roll100, unsigned decap_roll100,
                               int base_damage, int *out_headshot, int *out_decap) {
    if (out_headshot) *out_headshot = 0;
    if (out_decap) *out_decap = 0;
    if (!t || base_damage <= 0 || weapon_class < 0 || weapon_class >= PE_RE_WCLASS_COUNT)
        return base_damage;
    const PeReHeadshotRule *r = &t->headshot[weapon_class];
    if (r->chance_pct == 0 || r->mult_pct <= 100 || (roll100 % 100u) >= r->chance_pct)
        return base_damage;

    if (out_headshot) *out_headshot = 1;
    double bonus = (double)(r->mult_pct - 100) / 100.0;
    if (boss) {
        const double cap = (double)(t->boss_headshot_cap_pct ? t->boss_headshot_cap_pct : 65) / 100.0;
        bonus *= cap;
    }
    long dmg = lround((double)base_damage * (1.0 + bonus));
    if (dmg < base_damage) dmg = base_damage;

    if (!boss && decap_eligible && r->decap_hp_pct > 0 && r->decap_chance_pct > 0 &&
        cur_hp > 0 && max_hp > 0 && dmg < cur_hp) {
        const long rem_hp = cur_hp - dmg;
        if (rem_hp * 100 <= (long)max_hp * (long)r->decap_hp_pct &&
            (decap_roll100 % 100u) < r->decap_chance_pct) {
            if (out_decap) *out_decap = 1;
            return cur_hp;
        }
    }
    return (int)dmg;
}
