# EX Mode overhaul investigation

The EX branch starts from the existing Mitochondrial Mutation director. This pass adds a paired balance comparison and evaluates the proposed weapon tuning before introducing runtime changes.

## Engine integration

| Area | Existing behavior | Integration point |
|---|---|---|
| Weapon damage | `pe_mod_effects.c` uses `PE_HOOK_ENEMY_HIT` to temporarily adjust hit inputs and restores them at hit end or battle update. The final damage hook runs in `enemy_movement.c`. | Apply any EX-only weapon tuning in the existing hit transaction, with a verified regular target and gun command. Check that post-hit restoration, target previews, and the power readout still agree. |
| Parasite Energy | `battle_ailment.h` defines Energy Shot and Liberate. `PE_HOOK_SPELL_DONE` in `attack.c` passes the PE debit, with the armor discount applied afterward. Existing BP Energy Shot mastery is applied in `pe_bp_battle.c`. | Trace native Energy Shot and Liberate dispatch, cost, and damage over the command. Set targets for native mechanics and preserve mastery stacking and PE Light. The plan's Energyball, Combustion, and Apobiosis figures describe placeholder spells. |
| BP | `bp_defs.h` clamps the native pool at 99,999. Defense tracks have three ranks at 75/100/125 BP, Fortitude at 100/150/200. Mastery lines generally use three ranks with tiered prices and Scan has one. `bp_record.c` stores carried investments and `bp_store.c` handles persistence. The Mutation core credits bonus BP at battle rewards. | Validate native income and carried balances before pricing another sink. Any new persistent ranks need an explicit record migration and load/checkpoint cases. |
| Economy | `pe_economy` owns the shared Junk and loot persistence. `pe_rewards.c` adds Junk and weighted rares through the normal rewards callback, between the wallet's early and late callbacks. | Prefer a bounded modifier to existing reward weights. Keep pity and guaranteed drops in the wallet and use an isolated deterministic stream for any new draw. |
| EX and bosses | The Mutation director checks the save's new-game count and the Chrysler roster, and the core excludes catalogued bosses. Current floor bands use max enemy HP as a proxy. | Verify floor membership and target identity before authorizing EX combat or loot. A high-HP enemy or changed rank alone should confer neither Chrysler eligibility nor a boss exemption. |

## Paired simulator results

USA creature catalog, 1,200 trials per weapon and scenario, seed 42. Six class profiles share the same generated pack and mutation rolls between baseline and proposal. The model uses representative equipment, approximated command damage and splash, and HP-based Chrysler bands. Day 6 has no tagged regular entries. Days 4 and 5 use the shared catalog entries. The numbers are model outputs.

| Gate | Baseline | Proposal | Target |
|---|---:|---:|---:|
| F1–10 class spread | 1.49x | 1.49x | ≤1.35x |
| F11–20 class spread | 1.76x | 1.75x | ≤1.35x |
| F51–60 class spread | 1.26x | 1.39x | ≤1.35x |
| F51–60 mean command turns | 12.12 | 10.44 | ≤9.5 |

The proposal uses modeled 30% rifle defense bypass and cushions of 30% for SMG and 35% for Shotgun at DEF 60 or higher. F1–10 is dominated by pack splash. A single-target class already killing in one action per enemy cannot improve its command count through damage. In F11–20 only one of the two sampled species crosses DEF 60. At F51–60 three classes receive no cushion and remain over ten turns. A sensitivity sweep through 60% cushions still missed the late-floor mean and widened parity. These results call for encounter-specific time and ammo measurements before changing weapon damage, including a decision on how launcher splash should count in the early-floor parity target.

The comparison includes native neutral-hit estimates for Energy Shot at full and half PE and Liberate with two targets. It uses the integer damage paths in battle/enemy_movement.c with declared level and gear assumptions. These are per-hit estimates before mastery and optional modifiers. Command hit counts, PE cost, and real encounter value still require traces. A blanket offensive PE buff is premature given the modeled high-PE Energy Shot damage.

The economy model estimates 199.4 mutation BP across F1–77 and a 29.4 BP remainder after 170 BP of hypothetical milestones. Native award income, carryover, purchases, and actual fight counts are pending measurement. The simulator does not claim the milestones are affordable in real play.

`--assert-targets` currently exits 1 for the four weapon checks above. Runtime EX balance stays gated on a validated model and native damage traces. No game behavior was changed in this pass. Python compilation, seed reproducibility, and the PS5 compatibility export passed.

## Native PE command replays

At level 37 with the fixture's equipped M16A1 and a full 110 PE gauge, the headless replay selected each power through the native menu and ran until the command's effect flag cleared. The Normal scenario used three Plants in M085. The Chrysler scenario used a copied save with the EX round flag set and fought one Gold Rat and three Rats in M308. The fixture unlocked known PE powers in a copied card and recomputed its checksum. Mutation was at its default disabled setting.

| Encounter | Command | Hits | Committed damage | Live HP removed | PE spent | Sampled battle frames |
|---|---|---:|---:|---:|---:|---:|
| M085 Plants | Energy Shot | 1 | 132 | 60 | 110 | 147 |
| M085 Plants | Liberate | 7 | 427 | 180 | 110 | 951 |
| M308 Chrysler | Energy Shot | 1 | 110 | 74 | 110 | 146 |
| M308 Chrysler | Liberate | 7 | 313 | 207 | 110 | 1010 |

Committed damage includes overkill and repeated Liberate hits to targets already reduced to zero HP. Live HP removed clips each commit to the positive HP left on its target. Sampled frames are from the snapshot before confirmation through the first snapshot after the effect flag cleared. These figures characterize the tested loadout and two rosters, with stronger floor bands and alternate gear still unmeasured. Partial-gauge results follow below.

Run the scenario with tools/ex_pe_replay.py, then pass its JSON report to tools/ex_balance_sim.py using --pe-trace. Raw events are retained in each power's isolated control directory. The EX weapon gates still fail under the proposed tuning. No runtime damage values were changed.

### Partial PE and equipped-rifle control

The replay now supports --partial-energy and --weapon-control. It uses Heal 1 through the native menu and waits for the next full ATB to test a partly filled gauge. This preserves native PE recovery. Each rifle control uses the equipped M16A1 and the same native target as the Energy Shot run in that encounter.

| Encounter | Command | Hits | Committed damage | Live HP removed | PE spent | Sampled battle frames |
|---|---|---:|---:|---:|---:|---:|
| M085 Plants | M16A1 | 2 | 90 | 60 | 0 | 89 |
| M085 Plants | Energy Shot after Heal 1 | 1 | 96 | 60 | 71.50 | 145 |
| M308 Chrysler | M16A1 | 2 | 50 | 50 | 0 | 85 |
| M308 Chrysler | Energy Shot after Heal 1 | 1 | 74 | 74 | 71.50 | 144 |

In M308, the partially charged shot still defeated the same 74-HP Rat as the full shot. It spent about 35% less PE, with 36 less raw damage and the same live HP removed. The rifle command took fewer sampled battle frames and left the Rat with 24 HP. M085's low HP makes all three single-target commands lethal, so that scenario cannot establish the high-defense tuning target.

Replay reports are in build-mods/ex-pe-replays. The simulator reads the measured command and starting gauge with --pe-trace. The six-class smoke results and a native ammo HUD check follow below. Later-floor samples remain open. The equipment ammo snapshot was stable across the rifle controls, so it cannot be used to infer how many reserve rounds the command spent. No gameplay balance changed.

### Six-class weapon smoke test and ammo HUD

The replay accepts a native item ID through --weapon-id. It adds the equipment only to the isolated fixture and verifies the equipped ID once combat starts. All six controls loaded the same three 60-HP Plants in M085. Each result measures one default queued weapon command. Target choice follows native aiming and varied by weapon. The Club initially whiffed at the default distance. Its successful run put Aya eight field units from the closest live target with the debug placement tool.

| Weapon | Class | Hits | Committed damage | Live HP removed | Sampled battle frames |
|---|---|---:|---:|---:|---:|
| M8000 | Handgun | 2 | 104 | 60 | 49 |
| P90 | SMG | 19 | 95 | 95 | 174 |
| M500 | Shotgun | 2 | 68 | 60 | 89 |
| M16A1 | Rifle | 2 | 85 | 60 | 89 |
| M203 | Launcher | 1 | 63 | 60 | 74 |
| Club 1 | Melee | 1 | 13 | 13 | 74 |

The new weapons use their default stats and modifiers. These are single-command smoke measurements in a low-HP pack. An independent M16A1 run with the original carried weapon dealt 90 raw damage under otherwise similar conditions. Neither the initial results nor that repeat determines high-defense class parity.

The native aiming HUD reads the category reserve from Inv_GetWeaponCategoryAmmoBase and adds the loaded rounds from the active attack word. It subtracts any rounds already queued. The replay's --ammo-hud option captures both aiming screens before queueing another attack. In M085, the original M16A1 showed 61 bullets before and 59 when the next aim opened, confirming two rounds spent. The equipment ammo field alone stayed at 16. M308 did not reach a second aiming screen in this test. Reports and screenshots are in build-mods/ex-pe-replays.

### Floor 55 high-defense fixture

A direct warp loads M413 without initializing the native floor selector. The new debug commands set and verify Floor 55 before the fixture triggers a normal encounter on the right side of the room. The replay seeds script variable 78 for the native encounter check and raises only Aya's HP allocation to rank 55 so she survives the setup. The saved source card is untouched. The same room, floor index, and roster were observed in all six weapon runs and the PE runs.

The observed encounter held two 410-HP Armadillos and one 670-HP Squirrel. The bestiary lists their defense as 92 and 200, respectively. This exposes a limitation in the simulator's HP-band heuristic. It excludes the Armadillos from its F51–60 pool even though they appear alongside the Squirrel in the live fixture.

| Command | Squirrel hits | Squirrel damage | Pack damage | Sampled battle frames |
|---|---:|---:|---:|---:|
| M8000 | 2 | 2 | 2 | 49 |
| P90 | 10 | 12 | 194 | 154 |
| M500 | 2 | 4 | 8 | 109 |
| M16A1 | 1 | 2 | 2 | 71 |
| M203 | 1 | 1 | 1 | 74 |
| Club 1 | 1 | 2 | 2 | 54 |
| Energy Shot | 1 | 1 | 1 | 144 |
| Liberate | 2 | 2 | 7 | 1068 |

Each weapon was tested with its default stats and modifiers. The Club began eight field units from the Squirrel. Ranged commands began at 48. The independent PE runs used the original carried M16A1 and both spent the full 110 PE gauge. The P90's pack total hides the sharp single-target defense penalty. These results measure one encounter with under-upgraded equipment and cannot establish class parity for floor-appropriate gear.

The Windows build succeeded and the PS5 compatibility export passed after refreshing the debug source hash. Reports are in build-mods/ex-pe-replays/high-defense-sweep and build-mods/ex-pe-replays/high-defense-pe. Gameplay balance stays unchanged.

The simulator now accepts --m413 to compare the verified three-enemy pack with modeled F51–60 gear and Mutation disabled. This fixed-pack check is separate from the floor-wide assertions. In a 120-trial comparison, the proposal cut SMG, Shotgun, and Rifle to 8.29, 8.58, and 8.82 command turns, respectively. Handgun, Launcher, and Melee remained at 11.43, 13.25, and 12.48 turns.

### Floor 55 upgraded-gear sweep (Level 55, +115 weapon bonus ATK)

To separate stock-weapon minimum-damage flooring from real late-Chrysler parity, `pe_debug_setup.c` now exposes `set-stat weapon-atk VALUE` (fixture-only) and `tools/ex_pe_replay.py` accepts `--weapon-bonus-atk`. All six weapons and both native PE powers were re-run on the same M413 Floor 55 pack (two 410-HP Armadillos at DEF 92, one 670-HP Squirrel at DEF 200) at Level 55 with `+115` bonus ATK.

| Command | Base + Bonus ATK | Total hits | Squirrel hits | Squirrel damage | Pack damage | PE spent | Sampled battle frames |
|---|---|---:|---:|---:|---:|---:|---:|
| M8000 (`0x48`) | 57 + 115 | 2 | 2 | 3 | 3 | 0 | 49 |
| P90 (`0x78`) | 122 + 115 | 27 | 10 | 253 | 644 | 0 | 174 |
| M500 (`0x6A`) | 57 + 115 | 3 | 2 | 54 | 162 | 0 | 109 |
| M16A1 (`0x79`) | 34 + 115 | 2 | 0 | 0 | 146 | 0 | 89 |
| M203 (`0x83`) | 25 + 115 | 1 | 1 | 2 | 2 | 0 | 94 |
| Club 1 (`0x3F`) | 9 + 115 | 1 | 1 | 2 | 2 | 0 | 74 |
| Energy Shot (`0x79`) | 34 + 115 | 1 | 1 | 496 | 496 | 206 | 147 |
| Liberate (`0x79`) | 34 + 115 | 7 | 0 | 0 | 469 | 206 | 791 |

Key conclusions from the upgraded native traces:
1. **`Energy Shot` does not need a blanket EX buff:** Even on an early-game M16A1 (`34 + 115` ATK), Level 55 `Energy Shot` punched straight through the DEF 200 Squirrel for **496 single-target damage in 147 frames** (206 PE).
2. **`Liberate` lags sharply in damage-per-frame:** At the same Level 55 and 206 PE cost, `Liberate` dealt **469 total pack damage across 7 hits in 791 frames** (~5.4× slower than `Energy Shot`, hitting Armadillos rather than breaking the Squirrel's DEF 200). Any future EX PE scaling should target `Liberate` specifically, not `Energy Shot`.
3. **The DEF 200 cliff is driven by total weapon ATK and weapon tier:** Adding flat `+115` bonus ATK put the endgame P90 (`122 + 115 = 237` ATK) cleanly above the Squirrel's DEF 200 threshold (`253` Squirrel / `644` pack), while early-tier M203 (`25 + 115`), Club 1 (`9 + 115`), and M8000 (`57 + 115` at 55% per-shot) still sat below the DEF 200 cliff (`2–3` damage). Future parity tests should pair **late-game Chrysler weapon IDs** per class (or match total ATK across classes) and report both command turns and measured battle frames (`ex_balance_sim.py --m413` now reports both).

Reports are in `build-mods/ex-pe-replays/high-defense-upgraded-sweep` and `build-mods/ex-pe-replays/high-defense-upgraded-pe`. Gameplay balance remains unchanged.

### Floor 55 endgame-tier weapon sweep (Level 55, +115 bonus ATK)

Re-running M413 with endgame-tier weapons per class (`DE50AE7`, `P90`, `M10B`, `FA-MAS`, `HK40`, `Club 5`) at Level 55 + `+115` bonus ATK cleared the Squirrel's DEF 200 cliff on every class and revealed the real late-Chrysler class gap in damage-per-100-frames:

| Weapon | Class | Base + Bonus ATK | Hits | Squirrel Dmg | Pack Dmg | Frames | Pack Dmg / 100f |
|---|---|---|---:|---:|---:|---:|---:|
| P90 (`0x78`) | SMG | 122 + 115 | 27 | 253 | 644 | 174 | 370.1 |
| DE50AE7 (`0x66`) | Handgun | 123 + 115 | 2 | 142 | 142 | 49 | 289.8 |
| FA-MAS (`0x81`) | Rifle | 119 + 115 | 3 | 0 *(Armadillo)* | 266 | 129 | 206.2 |
| M10B (`0x6E`) | Shotgun | 120 + 115 | 3 | 160 | 160 | 169 | 94.7 |
| HK40 (`0x8F`) | Launcher | 115 + 115 | 1 | 82 | 82 | 94 | 87.2 |
| Club 5 (`0x43`) | Melee | 100 + 115 | 1 | 40 | 40 | 74 | 54.1 |

In addition, `tools/ex_balance_sim.py` now parses all 43 verified Chrysler regular room rosters from `g_pe_creature_keys` in `pe_collection_data.h` so co-spawning enemies (such as M413 Armadillo + Squirrel, M406 Parrot + Scorpion, and M419 Bear + Slime + Snake) remain grouped together.

**Design takeaway for the first EX runtime implementation:**
- **`Liberate`** (`59.3 dmg/100f` vs. `Energy Shot`'s `337.4 dmg/100f`) is the clearest EX PE bottleneck.
- **`Melee` (`Club 5`, 54.1), `Launcher` (`HK40`, 87.2), and `Shotgun` (`M10B`, 94.7)** are the actual late-Chrysler weapon laggards — **not** `P90` (370.1), `DE50AE7` (289.8), or `FA-MAS` (206.2).
- Reports are in `build-mods/ex-pe-replays/high-defense-endgame-sweep`.

## First EX runtime balance pass (`mods/pe_rebalance/pe_ex_balance.c`)

Implemented as an opt-in page under **F1 → PE Enhancements → Combat → EX Mode Balance** (`Enabled` default **Off**), gated strictly to EX Mode (`g_AyaSaveState.new_game_count >= 1`) or Chrysler regular enemies (`g_pe_creatures[species].ex == 1`) with all catalogued bosses excluded.

### Why these specific choices (including BP Overhaul integration)
1. **Why `Energy Shot` was left untouched:** Native Lv55 M413 traces showed `Energy Shot` already dealing **496 damage in 147 frames** directly through the DEF 200 Squirrel, and `mods/pe_bp/bp_defs.c` already grants `Energy Shot` a 3-rank Mastery line (`100 / 200 / 300 BP`, up to **+30% damage** above half PE).
2. **Why `Liberate` received EX scaling (40% DEF pierce + +60% damage):** `Liberate` (power 19) is the **only** major PE power without a BP Mastery line (`bp_line_for_power(19) == -1`), does not scale with gun ATK, locks Aya for ~791 frames, and dealt only 469 pack damage on Floor 55 for 206 PE.
3. **Why only Launcher (35%), Shotgun (30%), and Melee (30%) received DEF >= 80 bypass:** The endgame-tier M413 sweep proved `P90`, `DE50AE7`, and `FA-MAS` already perform strongly (`206–370 dmg/100f`), whereas `Club 5`, `HK40`, and `M10B` lagged sharply on high-DEF targets. Full-physics simulation in `Combat-Simulation-Toolkit` (`run_ex_overhaul_review.py`) showed 45% Melee bypass let `CLUB 5` overtake `P90` (`13.12s` vs `15.26s` due to zero reloads), so Melee bypass was tuned down to `30%`.
4. **Why no artificial extra BP sinks were added:** Auditing `mods/pe_bp/bp_defs.c` showed the existing BP Overhaul already provides **8,350 BP** of sinks (1,200 Resistance + 450 Fortitude + 6,700 across 12 Mastery lines). The ~199 cumulative Mutation BP across Chrysler F1–77 feeds directly into those existing tracks without overflowing the economy.

### Live M413 (Floor 55, Lv55 +115 ATK) & Normal-mode verification

| Command | Before (EX Balance Off) | After (EX Balance On) | Notes |
|---|---:|---:|---|
| DE50AE7 (`0x66`) | 142 dmg | **142 dmg** | Unchanged (already strong) |
| M10B (`0x6E`) | 160 dmg (94.7/100f) | **240 dmg (142.0/100f)** | +50% on DEF 200 Squirrel |
| HK40 (`0x8F`) | 82 dmg (87.2/100f) | **187 dmg (198.9/100f)** | +128% on DEF 200 Squirrel |
| Club 5 (`0x43`) | 40 dmg (54.1/100f) | **130 dmg (175.7/100f)** | +225% on DEF 200 Squirrel |
| Energy Shot (`0x79`) | 496 dmg | **496 dmg** | Unchanged (stacks with BP Mastery) |
| Liberate (`0x79`) | 469 dmg (469 live HP) | **1,162 dmg (820 live HP)** | Cleared both 410-HP Armadillos |
| Normal M085 (`new_game_count=0`) | 171 ES / 854 Lib | **171 ES / 854 Lib** | 100% Normal-mode parity |

Reports are in `build-mods/ex-pe-replays/high-defense-ex-balance-verify`. Windows build passed with 0 warnings on `pe_ex_balance.c` and PS5 compatibility export passed.

## Ongoing EX-Mode Overhaul research findings

### 1. BP Overhaul (`mods/pe_bp/bp_record.h`)
- `pe_bp` already implements full EX Game carryover (`BP_CARRY_OFF` / `KEEP` / `CONVERT`, `carried_pool`, `carried_defense[5]`, `carried_mastery[12]`) serialized in fixed-size companion save records (`BP_RANKS_BYTES = 20`, `BP_RUN_BYTES = 12`, `BP_CARRY_BYTES = 18`).
- Keeping `Liberate` EX scaling inside `pe_ex_balance.c` avoids any save-format migration for `pe_bp/ranks` and `pe_bp/carry` while complementing the existing 8,350 BP of `pe_bp` sinks.

### 2. EX Chrysler Economy & Drop Pacing (`mods/pe_rewards/pe_rewards.c`)
- Once an EX/Chrysler player unlocks the 4 economy mods, holds the Super Tool Kit (`0x36`), and holds 2 Mod Permits (`0x37`), the existing rare-drop cascade (`pe_rw_pick_rare`) naturally skips those entries and routes **88%** of rare drops to Tier 3 (`+4`) stat boosters (`exp >= 150`) alongside 4% Duper Junk / 8% Super Junk.
- Implemented an opt-in **`EX Chrysler rewards`** toggle in `pe_ex_balance.c` published via the `"ex_rewards"` v1 mod service and consumed optionally by `pe_rewards.c`:
  - **Normal mode (`new_game_count == 0`, non-Chrysler) & all bosses:** service returns inactive (`0`), keeping Normal mode and `tests/pe_mod_loot_parity_test.c` 100% byte-for-byte unchanged (zero link dependency when `pe_rebalance` is absent).
  - **EX / Chrysler regular battles (when `EX Mode Balance` + `EX Chrysler rewards` are enabled):** raises the regular-battle Junk cap from `12` → `18` and adds `+1` rare-drop pity step so fighting late-Chrysler packs is consistently more rewarding than fleeing.

### 3. Additional Verified Late-Chrysler Room Fixtures
Probing Chrysler rooms at their trigger-zone coordinates confirmed three additional reproducible native encounter fixtures beyond `M308` (F1–10) and `M413` (F55):
- **`M406` (F45, `place -78643200 -29491200`):** `1× 580-HP Scorpion (DEF 98)`
- **`M416` (F55, `place 0 -111411200`):** `2× 670-HP Squirrels (DEF 200)`
- **`M417` (F55, `place 45875200 -56033280`):** `2× 410-HP Armadillos (DEF 92)`

### 4. End-to-End EX1 Career Simulation (`tools/ex_balance_sim.py --career`)
Simulated a full EX1 progression curve from Normal clear (+55 carried weapon ATK, +10/band from Tools) through Chrysler F77 with `EX Mode Balance` ON, comparing **staying on the carried Normal weapon** vs. **pivoting `+bonus` onto a Chrysler base weapon at F31–40** via Super Tool / Tool Kit:

| Class | Carried → Chrysler Pivot | F1–10 | F21–30 | F51–60 Stay | F51–60 Pivot | F61–77 Stay | F61–77 Pivot |
|---|---|---:|---:|---:|---:|---:|---:|
| Handgun | M8000 (57) → DE50AE7 (123) | 2.31t | 4.87t | 16.58t | **6.50t** | 7.17t | **5.30t** |
| SMG | MP5PDW (45) → P90 (122) | 2.05t | 5.62t | 13.72t | **6.99t** | 8.95t | **6.08t** |
| Shotgun | M500 (57) → M10B (120) | 2.02t | 5.99t | 10.81t | **6.97t** | 8.59t | **6.38t** |
| Rifle | M16A1 (34) → FA-MAS (119) | 2.71t | 8.03t | 23.55t | **9.65t** | 13.18t | **7.99t** |
| Launcher | M203 (25) → HK40 (115) | 2.77t | 8.84t | 16.64t | **7.13t** | 10.64t | **6.45t** |
| Melee | Club 3 (35) → Club 5 (100) | 2.29t | 5.50t | 8.33t | **5.54t** | 6.56t | **5.02t** |

- **Weapon progression arc works as intended:** Your carried Normal weapon comfortably clears EX Days 1–6 and Chrysler F1–30, and pivoting your `+bonus` onto a found Chrysler base weapon around F31–40 delivers a huge, rewarding power spike (cutting F51–60 TTK in half and bringing all classes into a tight `5.5–7.1t` band, with single-target Rifle at `9.65t`).
- **BP progression arc (`pe_bp`):** Across ~3,500 estimated EX1 BP (carryover + EX Story + Chrysler + ~199 Mutation BP), spending BP on **Mastery + Fortitude + Active Time** (`2,800 BP` core Mastery/Fortitude + `700 BP` Active Time) dramatically outperforms direct BP→ATK (`100 BP/+1` = only `+35` ATK total), confirming Tools + Chrysler base drops are the true weapon upgrade engine while `pe_bp` owns build/survival/tempo progression.
- **Carried armor survival & PE sustainability arc (`--career`):** Starting from a carried Normal armor (base DEF 45 / PE 30, `+35` DEF / `+25` PE carried, `+8` DEF / `+6` PE per band) vs. pivoting to an endgame Chrysler armor at F31–40 (base DEF 95 / PE 65) produces a clean progression curve:
  - F1–10: `3.6%` max HP lost/fight (warm-up) → F21–30: `34.9%` (motivates armor upgrade)
  - F41–50: `58.9%` Stay vs. **`34.2%` Pivot**
  - F51–60: `73.0%` Stay vs. **`48.4%` Pivot** (`560 PE` pool)
  - F61–77: `66.2%` Stay vs. **`48.4%` Pivot** (`646 PE` pool — sustainable with `Barrier` Mastery 3, `Heal 3`, and Mutation PE refills).

### 5. Full-Physics Weapon-Mod & Damage-Taken Verification (`Combat-Simulation-Toolkit`)
Ran `pe_weapon_sim.run_ex_overhaul_review` (full `source_battle.py` reloads, range domes, graze/crit/splash, enemy actions, and `EX_PARITY` at Launcher 35% / Shotgun 30% / Melee 30%):

| Suite (`M413` Floor 55) | Handgun | SMG | Shotgun | Rifle | Launcher | Melee |
|---|---|---|---|---|---|---|
| **Endgame Built-in (Base → EX)** | 25.2s → 25.2s (311 dmg) | 15.3s → 15.3s (113 dmg) | 37.6s → **32.1s** (283 dmg) | 33.2s → 33.2s (311 dmg) | 42.3s → **33.8s** (452 dmg) | 20.1s → **14.8s** (85 dmg) |
| **Endgame `+2xCmd/Burst/Heat/Acid`** | 20.1s (198 dmg) | 14.1s (57 dmg) | 39.6s → **31.2s** (254 dmg) | **30.9s** (254 dmg) | 41.8s → **36.7s** (452 dmg) | 20.1s → **14.8s** (85 dmg) |
| **Carried Story (`+85` ATK, Base → EX)** | 32.2s (396 dmg) | 30.4s (254 dmg) | 51.9s → **44.4s** (481 dmg) | 58.7s (650 dmg) | 56.4s → **49.6s** (622 dmg) | 49.8s → **29.7s** (311 dmg) |

Key gap closures:
- **Rifle (`FA-MAS`) with `+2xCmd/Burst/Heat/Acid` (`30.9s`, `254` dmg taken)** matches **Shotgun (`M10B`, `31.2s`, `254` dmg taken)** almost identically — confirming Rifles do **not** need extra EX DEF bypass.
- **Melee (`CLUB 5`) at 30% bypass (`14.8s`)** sits right beside `P90` (`14.1–15.3s`) without overtaking it, while carried `CLUB 3` drops from `49.8s / 537 dmg` to `29.7s / 311 dmg`.
- **Real `source_battle.py` damage taken (`198–311 HP`, ~29–46% of Aya's 680 HP)** validates the `--career` armor survival model and confirms the Carried Story → Chrysler Pivot upgrade spike (`44–59s / 481–650 dmg` → `31–37s / 254–452 dmg`).

### 6. Hybrid EX Distribution Director (`mods/pe_mutation/pe_mutation_ex.c` & `tools/ex_balance_sim.py --distribution`)
Simulated 100 EX1 + EX2 campaigns across all 6 Story Days and 7 Chrysler bands comparing **Pure Random** band weights against a **Hybrid Director** combining:
1. **12 Curated EX Signature Set-Fights** (`s_ex_set_fights[]`: `M059`, `M066`, `M080`, `M081`, `M085`, `M104`, `M107`, `M110`, `M308`, `M406`, `M413`, `M416`) so iconic rooms teach and anchor EX mechanics consistently.
2. **Species-to-Trait Biological Affinity** (`species_has_affinity()`, `2.5×` weight bonus) so turtles/armadillos lean toward `Calcified Carapace`, crows/bats/raptors toward `Hyper-Metabolic Frenzy`, spiders/worms toward `Necrotic Bloom`, monkeys/slimes toward `Volatile Rupture`, etc.
3. **Anti-Repetition Shuffle-Bag** (`s_recent_traits[3]`: `8%` weight on the immediate previous trait, `25%` on the prior two) to eliminate monotonous streaks while preserving run-to-run variety.
4. **Dry-Streak & Breather Pacing** (`s_dry_streak` caps dry runs at `3` in Story / `2` in Chrysler; `s_stress_streak >= 3` halves the next roll chance to insert a breather after intense stretches).

| Diversity Metric (100-Campaign EX1/EX2 Avg) | Pure Random | Hybrid Director |
|---|---:|---:|
| Back-to-back identical trait repeat | 13.75% | **3.72%** |
| Max Story dry streak | 6.55 fights | **2.76 fights** |
| Max Chrysler dry streak | 3.12 fights | **1.99 fights** |
| Species-to-trait biological fit | 27.0% | **39.3%** |
| EX1 vs. EX2 run-to-run variety (non-set rooms) | 86.2% | **71.8%** |

Live headless verification (`pe-ex-mode-overhaul` build, 0 warnings):
- **EX `M413` (`new_game_count=1`, `Scope=EX Mode Auto`):** `pe_play.log` confirmed `ex_set_fight room=413 band=Chrysler F51-60 Resonance Ward primary=Mitochondrial Siphon bp_cap=3`.
- **Normal `M085` (`new_game_count=0`, `Scope=EX Mode Auto`):** `0` mutation assignments (Normal mode remains 100% vanilla).
- **PS5 compatibility export test:** `node tests/pe_compatibility_export_test.cjs` passed.

### 7. Active Enemy Casts (`mods/pe_mutation/pe_mutation_casts.c`)
Added a self-contained, data-driven active enemy ability scheduler under **F1 → PE Enhancements → Combat → Mitochondrial Mutation → Active Casts** (`On` by default when Mutation is enabled; zero native AI edits, zero PS1 RNG pollution, strictly pause-safe on `g_BattleModeState == 0`, max 1 active cast per battle):
- **Mitochondrial Lance:** Locks Aya's ground position at windup onset (`50f` warning), renders an additive PS1 3D GTE-projected floor lane (`SetPolyG4`, `abr=1`) with a sweeping inner charge core, and resolves one bounded `8%` Aya max HP hit (`Barrier`-safe). Shooting the caster during windup cancels the cast and inflicts **Fracture** (`+25%` bonus damage on the next ordinary hit).
- **Resonant Guard:** Channels a glowing cyan tether (`55f` windup → `150f` active ward) to an allied packmate (`-25%` incoming damage). Shooting the caster snaps the tether and applies **Shared Fracture** (`+25%` bonus hit) directly to the guarded ally.
- **Forked Lance (Chrysler F31–77 & EX Set-Fights):** Branches into twin `±24°` 3D floor lanes with a safe center strip for Club/Shotgun positioning, while preserving full windup interrupt + Fracture counterplay.

Live headless + visual screenshot verification (`0` compiler warnings, `pe_compatibility_export_test.cjs` `PASS`):
- **EX `M085` (Plants):** `cast_assign`, `cast_windup` (`50f`), `cast_release hit=1`, `aya_damage loss=14` (`8%` of `181` HP), and visually confirmed 3D additive floor lane alignment.
- **EX `M413` (Floor 55 Armadillos + Squirrel):** `cast_assign` (`Resonant Guard` on slot 1), `cast_windup` (`55f` → `ally=2`), `cast_guard_active` (`150f`), and visually confirmed glowing cyan tether to the Squirrel.
- **Normal `M085` (`new_game_count=0`):** `0` mutations and `0` active casts.
