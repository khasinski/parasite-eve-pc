#ifndef PE_RE_BATTLE_RULES_H
#define PE_RE_BATTLE_RULES_H

#include "pe_re_session.h"

typedef struct {
    PeReEnemyPlacement lead;
    int effect;
    int needs_choice; /* The adapter may ask about the canister. */
} PeReBossFight;

typedef struct PeReBattleRules {
    const char *game;
    int max_foes;
    double floor_height;
    /* Source units and running simulation ticks. Zero alert radius means contact only. */
    double alert_radius;
    double pursuit_radius; /* independent of encounter eligibility; zero uses alert radius */
    unsigned alert_ticks;
    unsigned attack_gap; /* running ticks between independent attack starts */
    unsigned victory_ticks; /* ordinary field encounters only, zero disables */
    double hearing_radius;
    unsigned investigate_ticks;
    /* Optional per-placement tuning. Providers may adjust the defaults. */
    void (*awareness)(const PeReEnemyPlacement *, unsigned *delay, double *hearing);
    void (*heard)(PeReSession *, const PeReEnemyPlacement *);
    int (*combatant)(const PeReSession *, const PeReEnemyPlacement *);
    int (*pursues)(const PeReSession *, const PeReEnemyPlacement *);
    double (*encounter_radius)(const PeReSession *);
    int (*boss)(const PeReSession *, PeReBossFight *);
    int (*joins_boss)(const PeReSession *, const PeReBossFight *, const PeReEnemyPlacement *);
    void (*chase_step)(PeReSession *, PeReEnemyPlacement *, int, double x, double z, int floor);
} PeReBattleRules;

const PeReBattleRules *pe_re_battle_lookup(const PeReBattleRules *const *providers, size_t count, const char *game);
const PeReBattleRules *pe_re_battle_rules(const char *game);
extern const PeReBattleRules pe_re_battle_re2_rules;

#endif
