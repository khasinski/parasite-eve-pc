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

## 4. Modular, Scalable & Extensible Tuning Architecture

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
