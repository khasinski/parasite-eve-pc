/* Portable combat tuning profiles for RE-Play (see pe_re_tuning.h). */
#include "pe_re_tuning.h"
#include "pe_re_item_rules.h"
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

/* Neutral fallback for games without a custom tuning profile (RE1, RE3, Dino Crisis, ...). Like every
 * RE-Play game, no rare drop and none of the host's own extras or supply shop (all left 0). */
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

float pe_re_tuning_expected_level(const PeReCombatTuning *t, unsigned stage) {
    const unsigned st = stage < PE_RE_TUNING_STAGES ? stage : PE_RE_TUNING_STAGES - 1;
    if (!t || !t->band_step_pct || !t->expected_level[st]) return 0.0f;
    const float start = st && t->expected_level[st - 1] ? (float)t->expected_level[st - 1] : 1.0f;
    return (start + (float)t->expected_level[st]) * 0.5f;
}

float pe_re_tuning_band_scale(const PeReCombatTuning *t, unsigned stage, int level) {
    const float expect = pe_re_tuning_expected_level(t, stage);
    if (expect <= 0.0f || level <= 0) return 1.0f;
    const float under = (expect - (float)t->band_width) - (float)level;
    if (under <= 0.0f) return 1.0f;
    float cut = under * (float)t->band_step_pct / 100.0f;
    const float cap = (float)t->band_cap_pct / 100.0f;
    if (cut > cap) cut = cap;
    return 1.0f - cut;
}

void pe_re_tuning_enemy_stats_at(const PeReCombatTuning *t, unsigned stage, int boss, int level,
                                 int base_hp, int base_exp, int *out_hp, int *out_exp) {
    const unsigned st = stage < PE_RE_TUNING_STAGES ? stage : PE_RE_TUNING_STAGES - 1;
    float h_mul = t ? (boss ? t->boss_hp_scale[st] : t->hp_scale[st]) : 1.0f;
    if (h_mul <= 0.0f) h_mul = 1.0f;
    if (t && t->hp_cut[st] > 0.0f) h_mul *= t->hp_cut[st];
    h_mul *= pe_re_tuning_band_scale(t, stage, level);
    const float e_mul = t ? t->exp_scale[st] : 1.0f;
    if (out_hp) {
        long v = lround((double)base_hp * (double)h_mul);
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

void pe_re_tuning_enemy_stats(const PeReCombatTuning *t, unsigned stage, int boss,
                              int base_hp, int base_exp, int *out_hp, int *out_exp) {
    pe_re_tuning_enemy_stats_at(t, stage, boss, 0, base_hp, base_exp, out_hp, out_exp);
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

int pe_re_tuning_ammo_cap(const PeReCombatTuning *t, int stack_max) {
    if (!t || !t->ammo_cap_slots || stack_max <= 0) return PE_RE_AMMO_CEILING;
    const int cap = stack_max * t->ammo_cap_slots;
    return cap < PE_RE_AMMO_CEILING ? cap : PE_RE_AMMO_CEILING;
}

int pe_re_ammo_carry_cap(const char *game, uint16_t item) {
    const PeReItemRules *r = game ? pe_re_item_rules(game) : NULL;
    return pe_re_tuning_ammo_cap(pe_re_tuning_active(game), r && r->stack_max ? r->stack_max(item) : 0);
}

int pe_re_ammo_fits(const char *game, uint16_t item, int carried, unsigned count) {
    const int cap = pe_re_ammo_carry_cap(game, item);
    return carried >= 0 && carried <= cap && count <= (unsigned)(cap - carried);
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
