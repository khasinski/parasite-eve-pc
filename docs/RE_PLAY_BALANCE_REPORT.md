# RE-Play Combat Balance & Tuning Report (Leon A, Leon B, Claire A, Claire B, HUNK)

Generated from live C tables ([pe_src_re2_enemies.c](../mods/pe_src_re2/pe_src_re2_enemies.c), [pe_re_battle_re2.c](../mods/pe_re_play/pe_re_battle_re2.c), [pe_enemy_battle.c](../mods/pe_enemy_import/hosts/pe1/pe_enemy_battle.c), [pe_re_weapons.c](../mods/pe_re_play/hosts/pe1/pe_re_weapons.c), [pe_re_ammo.c](../mods/pe_re_play/hosts/pe1/pe_re_ammo.c)) and real RE2 Disc 1 / Disc 2 `Item_aot_set` scans via [tools/re2_balance_sim.py](../tools/re2_balance_sim.py).

## 1. Real Disc Weapon & Ammo Inventories

Scanned directly from `PL0/RDT/ROOM*0.RDT` (Disc 1) and `PL1/RDT/ROOM*1.RDT` (Disc 2):

| Scenario | Weapons Acquired (Stage) | Total Ammo on Disc (incl. loaded) |
| --- | --- | --- |
| **Leon A / Leon B** | Handgun (start), Shotgun (St 1), Magnum (St 2), SMG (St 2/6) | `898` Handgun, `138` Shotgun, `72` Magnum, `200` SMG |
| **Claire A / Claire B** | Handgun (start), Bowgun (St 1), G.Launcher (St 1), SMG (St 2/6), Sparkshot (St 5) | `818` Handgun, `126` Bolts, `66` Grenade, `42` Flame, `42` Acid, `100` Sparkshot, `200` SMG |
| **HUNK (4th Survivor)** | Handgun, Shotgun, Magnum (fixed starting kit, 0 pickups) | `60` Handgun, `12` Shotgun, `16` Magnum |

All scenarios also have Aya's **always-available Baton** (0 ammo, no gunfire noise) and **PE abilities** (regenerating PE + mid-fight Heal).

---

## 2. Five-Scenario Simulation (RPG Full-Clear, 75% Pickups Found, 400 Trials Each)

### A. Baseline (Current RE-Play: no auto-aim Headshot %, raw RE2 `k_life`, `attack_gap = 24t / 0.40s`)

| Scenario | Deaths / Run | St 1 Deaths | St 2+ Deaths | Heals / Run | Baton Turns | Ammo Used (`spent / picked`, `dry%`) |
| --- | ---: | ---: | ---: | ---: | ---: | --- |
| **Leon A** | 2.00 | 2.00 | 0.00 | 29.8 | 0.0 | HG `277/673` (0%), SG `46/102` (0%), MG `47/54` (0%), SMG `0/150` |
| **Leon B** | 1.00 | 1.00 | 0.00 | 27.0 | 4.4 | HG `230/673` (0%), SG `41/102` (0%), MG `54/54` (**100%**), SMG `0/150` |
| **Claire A** | 1.81 | 1.81 | 0.00 | 26.8 | 0.0 | HG `277/613` (0%), Bolts `0/95`, GL `75/113` (2%), SMG `0/150`, Spark `0/75` |
| **Claire B** | 1.00 | 1.00 | 0.00 | 26.4 | 0.0 | HG `230/613` (0%), Bolts `0/95`, GL `97/113` (0%), SMG `0/150`, Spark `0/75` |
| **HUNK** | 0.00 | 0.00 | 0.00 | 3.5 | 0.0 | HG `33/60` (0%), SG `8/12` (0%), MG `4/16` (0%) |

### B. Tuned RPG Proposal (Auto-aim Headshot %, `attack_gap = 42t / 0.70s`, Regular HP `1.35×`, Boss HP `1.65×`)

| Scenario | Deaths / Run | St 1 Deaths | St 2+ Deaths | Heals / Run | Baton Turns | Ammo Used (`spent / picked`, `dry%`) |
| --- | ---: | ---: | ---: | ---: | ---: | --- |
| **Leon A** | 1.89 | 1.89 | 0.00 | 32.2 | 8.0 | HG `321/673` (0%), SG `58/102` (14%), MG `54/54` (100%), SMG `0/150` |
| **Leon B** | 0.99 | 0.99 | 0.00 | 29.0 | 23.1 | HG `266/673` (0%), SG `52/102` (0%), MG `54/54` (100%), SMG `0/150` |
| **Claire A** | 1.96 | 1.96 | 0.00 | 30.1 | 0.1 | HG `322/613` (0%), Bolts `0/95`, GL `104/113` (6%), SMG `0/150`, Spark `0/75` |
| **Claire B** | 1.00 | 1.00 | 0.00 | 28.6 | 9.6 | HG `266/613` (0%), Bolts `0/95`, GL `113/113` (100%), SMG `0/150`, Spark `21/75` (0%) |
| **HUNK** | 0.00 | 0.00 | 0.00 | 5.2 | 0.0 | HG `52/60` (5%), SG `9/12` (0%), MG `6/16` (0%) |

---

## 3. Key Balance Findings

1. **Stage 1 Crowds (`1-00` Street & `1-03` Courtyard) account for 100% of campaign deaths across Leon A/B and Claire A/B.**
   - At Level 1–2 Aya has only ~22 PE (one Heal). When gunfire pulls all 4 distant bystanders (`hearing_radius = 4000`), 6–7 zombies dealing `20/200` (`10%` max HP) per bite overwhelm her even at `attack_gap = 42t`.
   - **Lever:** Tighten `hearing_radius` in Stage 1 / opening street (e.g. `4000 → 2400`) or cap simultaneous gunfire joins per wave so RPG players who choose to fight in `1-00`/`1-03` face a hard 2–3 zombie fight instead of a 7-zombie wipe.
2. **Late-game bosses melt on raw RE2 `k_life[]` because PE1 ATK scales ~4–5× by Stage 5–7.**
   - On baseline, Mr. X (`250 HP`) dies in `4.7 s`, Super Tyrant (`200 HP`) in `3.1 s`, and Lab Ivy+Licker in `3.8 s`.
   - Scaling regular HP to `~1.35×` and boss HP to `~1.65×` brings boss fights into a satisfying RPG length while keeping Stages 2–7 at `0.00` unfair deaths/run (with PE Heal + Baton fallback covering Magnum/GL dry-outs in Scenario B).
3. **Auto-aim Headshot % cleanly replaces RE2's manual pitch aiming.**
   - Proposed weapon-class headshot rates: Handgun `14%` (`1.85×`), Shotgun `28%` (`2.10×`, strong zombie decap), Magnum/Rifle `24%` (`2.25×`), Bowgun `12%` (`1.60×`), SMG `8%` (`1.55×`), Grenade `10%` (`1.40×`), with a `0.65×` bonus cap on bosses and zombie instant-decap below `45%` HP.
   - Cuts zombie/Licker TTK by `15–22%` and gives Shotgun/Magnum/Bowgun distinct tactical identities without trivializing bosses.
4. **Claire's Bowgun & SMG are overshadowed by her 150 combined Grenade/Flame/Acid rounds.**
   - In Claire A/B, Grenade Launcher covers both crowds and bosses until Stage 6–7 (when Sparkshot and Baton finally step in). Giving Bowgun a faster ATB/headshot niche or slightly tuning Grenade pickup scaling (`~0.8×`) makes all of Claire's weapons shine.
5. **HUNK (4th Survivor) hits the exact survival-horror sweet spot on the Tuned RPG preset.**
   - `52/60` Handgun (`87%` used, `5%` dry), `9/12` Shotgun (`75%`), `6/16` Magnum (`38%`), `5.2` heals, `0%` unfair wipes — tight, tense, and completable without softlocks.

---

## 4. Aya's Level Curve & Parasite Energy Abilities

Using PE1's real `LEVEL_EXP` table (`src/main/text/tables.c`, `Combat-Simulation-Toolkit/tools/pe_weapon_sim/economy/tables.py`) and RE-Play's current `exp = clamp(hp / 6, 5, 999)` (`mods/import/core/pe_imp_guess.c:424`):

| Scenario | End St 1 | End St 2 | End St 3 | End St 4 | End St 5 | End St 6 | Final Level (Total EXP) |
| --- | --- | --- | --- | --- | --- | --- | --- |
| **Leon A** | Lv 12 | Lv 14 | Lv 16 | Lv 17 | Lv 17 | Lv 18 | **Lv 18** (`2,454` EXP, HP 210, PE 354) |
| **Leon B** | Lv 11 | Lv 14 | Lv 15 | Lv 16 | Lv 17 | Lv 18 | **Lv 18** (`2,187` EXP, HP 210, PE 354) |
| **Claire A** | Lv 12 | Lv 14 | Lv 16 | Lv 16 | Lv 17 | Lv 18 | **Lv 18** (`2,287` EXP, HP 210, PE 354) |
| **Claire B** | Lv 11 | Lv 14 | Lv 15 | Lv 16 | Lv 17 | Lv 18 | **Lv 18** (`2,187` EXP, HP 210, PE 354) |
| **HUNK** | Lv 12 | — | — | — | — | — | **Lv 12** (`357` EXP, HP 133, PE 162) |

### Why Current Flat `exp = hp / 6` Breaks PE1's RPG Arc
- **Too fast in Stage 1:** PE1's early `LEVEL_EXP` thresholds are tiny (`Lv 12` = 325 EXP), so Aya rockets from Lv 1 → Lv 12 on the street/courtyard alone.
- **Hard-capped at Lv 18 for Stages 2–7:** PE1's late `LEVEL_EXP` curve is exponential (`Lv 20` = 3,744; `Lv 26` = 22,289; `Lv 33` = 168,061). Flat `hp / 6` (13 EXP/zombie, 150 EXP/G3) can **never** reach Lv 20+, permanently locking **Gene Heal (Lv 20), Preraise (Lv 22), Heal 3 (Lv 26), Full Recover (Lv 30), and Liberate (Lv 33)** — and even **Medic (Lv 18, 600 PE)** is uncastable at Lv 18's 354 max PE.

### All 15 PE1 Parasite Energy Abilities in RE2 Combat

| Lv | Ability | PE Cost | Combat Impact in RE2 |
| ---: | --- | --- | --- |
| 1 | **Heal 1** | 60 | `+30 HP` (or `15%` max HP rebalanced). Core mid-fight sustain; 2–3 casts/fight by Lv 12. |
| 2 | **Detox** | 100 / 60 | Cures Poison — counters **Giant Spiders** (`4-01`) and **Poison Ivy** (`6-05`) without Blue Herbs. |
| 4 | **Barrier** | 1/3 max PE | Absorbs hits — huge mitigation vs **Alligator** (`60/200`), **Mr. X** (`40–50/200`), and crowds. |
| 6 | **Energyshot** | Full PE | **Primary offensive PE (~2×–2.5× weapon damage, DEF pierce).** One-shots zombies/Lickers/Ivy and chunks `40–100%` of raw boss HP if bosses aren't scaled up. |
| 8 | **Scan** | 50 / 30 | Shows enemy weaknesses & resistances. |
| 10 | **Slow** | 90 | Halves enemy speed/attack cadence (50% neutral) — strong vs **Dogs, Lickers, Mr. X, Super Tyrant**. |
| 12 | **Haste** | 200 | ~1.5× ATB speed (cures stiffness) — dramatically boosts DPS & heal cadence. |
| 14 | **Heal 2** | 120 | `+60 HP` (or `30%` max HP). |
| 16 | **Confuse** | 150 | Turns crowded rooms (`1-03`, `2-0B`, `6-05`) against themselves (50% neutral). |
| 18 | **Medic** | 600 | Full ailment cure (requires Lv 21+ PE pool or PE Light armor). |
| 20 | **Gene Heal** | 400 | Regen over time *(locked under flat `hp/6`)*. |
| 22 | **Preraise** | 1000 | Auto-revive on lethal hit — insurance vs Alligator / Mr. X / Super Tyrant *(locked)*. |
| 26 | **Heal 3** | 500 | `+280 HP` / `65%` max HP *(locked)*. |
| 30 | **Full Recover** | 1300 | Full HP + all ailments *(locked)*. |
| 33 | **Liberate** | Full PE | **Ultimate offensive PE (~600–1,200+ burst dmg)** — needs Stage 6–7 boss HP `1.8–2.5×` so finale bosses survive 1 cast *(locked)*. |

### Recommended EXP Pacing (`exp_scale[stage]` in `PeReCombatTuning`)
- **St 1 (`0.25×`):** End St 1 at **Lv 6–7** (Heal 1, Detox, Barrier, Energyshot — matches PE1 Day 1).
- **St 2–3 (`1.5× → 3×`):** Reach **Lv 12–16** in RPD (Scan, Slow, Haste, Heal 2, Confuse).
- **St 4–5 (`8× → 20×`):** Reach **Lv 20–24** in Sewers/Factory (Medic, Gene Heal, Preraise).
- **St 6–7 (`60× → 150×` + boss EXP bonus):** Reach **Lv 28–33** in Lab/Escape (Heal 3, Full Recover, **Liberate** for the finale!).

---

## Presets as the game has them (2026-12-22)

`python3 tools/re2_preset_check.py --trials 400` reads the three presets from RE2's game pack (`pe_re_tuning_re2.c`), plays all five scenarios and works out Aya's level from the EXP each preset pays. (Sections 2 and 4 above describe the proposal before the presets were built.)

| Preset | Level after stages 1 to 6 | Deaths a run after stage 1 | HUNK deaths a run |
| --- | --- | --- | --- |
| Classic RE2 | 11-12 / 14 / 15-16 / 16 / 17 / 18 | 0.00 | 0.00 |
| RPG Balanced | 6-7 / 14 / 18 / 22 / 27-28 / 32-33 | 0.8 to 1.3 | 0.00 |
| Survival Hard | 6-7 / 14 / 18 / 22 / 27-28 / 32-33 | 1.8 to 2.7 | 0.03 |

- **Fixed:** RPG Balanced and Survival Hard paid too little EXP from stage 4 on. She ended stage 5 at 24-25 and stage 6 at 30, and finished at 31, so Liberate (level 33) never came although the late bosses are scaled for it. `exp_scale` for stages 4 to 7 is now 18, 125, 290, 300 (was 12, 45, 140, 180).
- **Open, for a playtest:** most of RPG Balanced's late deaths are one room, the lab corridor `6-05` (two ivies and an evolved Licker). Its stage 6 `hp_scale` of 5.5 gives 0.7 to 1.2 deaths a run there; 4.5 gives about 0.3 and 4.0 about 0.1. The report's goal is none, but how hard the lab should be is a choice, so it is unchanged.
- **Open, for a playtest:** the model loses the `1-00` and `1-03` crowds almost every time on every preset, Classic too. It has every bystander join and no running away, so it can't say how those rooms really play.

## The inventory and drops design, played (2026-12-22)

`python3 tools/re2_design_check.py --trials 200 [--compensate] [--bp-attack 2,5,9,...] [--bp-baton 2,5,9,...] [--baton-check] [--detail]` plays the three presets with the design in the Claude Doc "RE-Play inventory: carrying, storage and supplies": no workbench or PE gun upgrades, a rare bullet drop (RPG 1 kill in 30, Hard 1 in 60, Classic none) through a per-type carry cap (RE2's one-slot amount: Classic and Hard 1x, RPG 2x), the baton as a silent ammo saver, Leon's three RE2 gun parts, and the level band on and off. Three play styles: fight (clear every room), melee (clear every room, baton on small zombie groups), avoid (bosses and blocking rooms only). Numbers are deaths a run after stage 1, averaged over Leon A/B and Claire A/B, 200 trials.

| Preset | As built | Design, fight | Design, melee | Design, avoid (band off / on) | Design with HP lowered (`--compensate`), fight |
| --- | --- | --- | --- | --- | --- |
| Classic RE2 | 0.00 | 0.05 | 0.06 | 0.15 (no band) | 0.05 |
| RPG Balanced | 1.03 | 3.38 | 3.30 | 2.07 / 1.93 | 0.90 |
| Survival Hard | 2.20 | 4.62 | 4.39 | 2.87 / 2.50 | 2.24 |

- **Main finding:** taking away PE's gun upgrades is what moves the numbers. Turning the upgrades back on alone brings RPG Balanced from 3.4 to 0.9 deaths a run; the cap, the drop and the parts each move it by 0.3 or less. The presets' `hp_scale` was tuned for guns with PE's "+" on them: without it a shot does 89, 81, 74, 67, 67, 63 and 62% of the damage the presets expect in stages 1 to 7. Lowering both HP scales by those shares (`--compensate`) brings each preset back to about where it was built.
- **BP:** the same gap is 4, 10, 18, 28, 40, 55 and 65 gun Attack points by stages 1 to 7. Buying half of it with BP (`--bp-attack 2,5,9,14,20,27,32`) leaves RPG at 1.9 deaths a run; all of it, 0.9. How much BP RE2 kills pay isn't in the repo (disc row).
- **Melee upgrades:** baton Attack bought with BP (`--bp-baton`) changes no death count, because Aya doesn't die in the small zombie rooms the baton is for. It makes them quicker and cheaper: with half the gap bought, a lone zombie on RPG takes about 7.5 s and 12% of her life (9 s and 15% without); with all of it, 6.5 s and 10%. Bosses stay slow with the baton (37 to 67 s for the Alligator and Birkin with all of it). Spending the same BP on guns lowers RPG deaths from 3.4 to 1.9 a run; on the baton, not at all; half and half, 2.6.
- **Melee:** saves about 320 handgun rounds a run on RPG Balanced (86 fired, not 408) with the same deaths, so it works as the ammo saver. With the RPG baton a lone zombie takes 8 to 10 s and 14 to 16% of Aya's life at every stage; on Classic 1 to 5 s; on Hard 11 to 13 s.
- **Carry cap:** RPG's 2x never fills for a player who shoots everything; 1x leaves about 200 handgun rounds behind on Classic without anyone running dry. On Survival Hard 1x plus its 0.8 ammo makes the handgun run dry in about 75% of full-clear runs (25% with no cap), and melee brings that to none.
- **Rare drop:** about 26 rounds a run on RPG and 13 on Hard, 4% of the handgun ammo found. It changes no death count, so it is a feel choice.
- **Level band:** players who clear every room sit inside the band at every stage, so it never changes their game. Avoiders sit 4 to 5 levels under it through stages 1 to 3 and lose bosses far more (RPG 0.89 boss losses a run against 0.17). With the band on, avoiders' deaths drop about 7% on RPG and 13% on Hard, from the HP drop; the catch-up EXP doesn't move their level. Nobody in these runs goes above the band.
- **Still open:** the lab corridor `6-05` stays the main killer after `--compensate` (0.76 a run on RPG). The gun parts' stages (2, 4, 6) are a guess until a disc run (row in `RE_PLAY_PLAYTEST.md`).

---

## 5. Modular, Scalable & Extensible Tuning Architecture

To keep RE-Play portable across future source games (RE1, RE2, RE3, Dino Crisis, etc.) and easy to tune without recompiling, represent combat tuning as a **data-driven profile layered on `PeReBattleRules`** (zero game-specific constants in shared `pe_re_battle.c` or `pe_enemy_battle.c`):

```c
/* Portable combat tuning profile — owned by each game's battle rules provider
 * (e.g. pe_re_battle_re2.c), overridable per scenario/stage or via INI/F1 preset. */
typedef struct PeReHeadshotRule {
    uint8_t chance_pct;      /* auto-aim headshot % for this weapon class (0 = off) */
    uint16_t mult_pct;       /* damage multiplier in percent (e.g. 185 = 1.85x) */
    uint8_t decap_hp_pct;    /* instant kill threshold % on decap-eligible foes (0 = none) */
    uint8_t decap_chance;    /* % chance to decap on qualifying headshot */
} PeReHeadshotRule;

typedef struct PeReCombatTuning {
    const char *preset;              /* "classic", "rpg", "hard", or custom INI name */
    float hp_scale[8];               /* per-stage regular enemy HP multiplier (1.0 default) */
    float boss_hp_scale[8];          /* per-stage boss HP multiplier */
    float exp_scale[8];              /* per-stage EXP multiplier to match PE1's exponential LEVEL_EXP curve */
    float damage_scale;              /* multiplier on enemy blow damage */
    float ammo_pickup_scale[12];     /* per-ammo-scheme slot pickup multiplier */
    uint16_t attack_gap_ticks;       /* 60Hz global gap between foe attacks (0 = rule default) */
    uint16_t max_gunfire_joins;      /* cap bystanders pulled per gunfire event (0 = uncapped) */
    float hearing_scale[8];          /* per-stage hearing_radius multiplier (e.g. 0.6 in St 1) */
    uint16_t boss_headshot_cap_pct;  /* cap headshot bonus on bosses (e.g. 65%) */
    PeReHeadshotRule headshot[8];    /* indexed by PE weapon class (Handgun, Shotgun, SMG, ...) */
} PeReCombatTuning;
```

### Why This Design Scales Cleanly
- **Per-game providers:** `pe_re_battle_re2.c` supplies RE2's defaults; future RE1 / RE3 / Dino Crisis adapters supply their own `PeReCombatTuning` without touching shared combat code.
- **Scenario & stage awareness:** `hp_scale[stage]`, `boss_hp_scale[stage]`, and `hearing_scale[stage]` fix Stage 1 crowding and Stage 5–7 boss melt independently, and Scenario B / HUNK can apply a lightweight overlay.
- **User-modifiable presets:** A single preset selector (`Classic RE2`, `RPG Balanced`, `Survival Hard`) + optional `pe_re_tuning.ini` override lets players and testers iterate live without rebuilding.
- **Closed-loop calibration:** `tools/re2_balance_sim.py` can read/write the exact same profile fields (`--all-scenarios`, `--campaign`, `--sweep-headshot`) so every tweak is statistically verified across all 5 scenarios before landing in C.

### A bit of both: BP plus a smaller HP cut (2026-12-22)

Chris chose to make up for PE's gun upgrades with both BP and lower enemy HP. `--compensate --bp-attack 2,5,9,14,20,27,32`
sizes the HP cut for only the part BP doesn't buy: enemy HP times 0.94, 0.91, 0.87, 0.84, 0.84, 0.81, 0.81 by stage
(the cut alone needed 0.89 down to 0.62). Deaths a run after stage 1: RPG fight 0.88, melee 0.95, avoid 0.87 / 0.76
with the band; Hard fight 2.14, melee 2.06, avoid 1.50 / 1.25. That matches the cut alone (RPG 0.90, Hard 2.24), so
the split can move with how much BP RE2 kills pay once a disc run shows it.
