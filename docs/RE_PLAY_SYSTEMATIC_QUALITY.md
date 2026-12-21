# RE-Play Systematized Audits & Improvements

> **Core Principle:** *Ensure things work as expected first through automated, systemic verification — then make targeted improvements, and lock every fix with a regression check so it never silently regresses.*

This document catalogs:
1. Every **automated audit and verification suite** already built.
2. Every **systemic defect or gap** discovered by audits or live playtests.
3. A **tiered, prioritized execution plan** (Tier 0: Verify & Fix Broken Expectations → Tier 1: New Systemic Audits to Build → Tier 2: Polish & Multi-Game Improvements).

See [RE_PLAY_INDEX.md](RE_PLAY_INDEX.md) for links to all subsystem specifications.

---

## 1. The Verification-First Workflow

Every change to RE-Play should follow this four-step loop:

1. **Audit / Reproduce Systematically:** When one bug is spotted in playtesting (e.g., a floating zombie, a no-windup attack, an end-of-clip audio blip), write or run a systemic audit across **all rooms, all scenarios, all models, or all audio waves** to find every instance of the same root cause — not just the one room where it was noticed.
2. **Fix at the Root Layer:** Fix the shared decoder, animation/hit-frame table, placement pipeline, or host adapter rather than adding one-off room hacks.
3. **Verify Live (Headless + Recorded Capture / Playtest):** Static pose audits catch structural defects, but timing, hurt-clip sync, audio quality, and feel must be confirmed in recorded fights or live playtests.
4. **Lock with a Regression Gate:** Add a fast host-free CTest (`mod-re-*`) or audit check and ensure all 6 CI jobs pass (`windows-source-only`, `linux-x86_64`, `linux-arm64`, `linux-no-downloads`, `macos`, `android`).

---

## 2. Existing Automated Audits & Verification Gates

| Audit / Test | Location | What It Verifies | Current Baseline |
| --- | --- | --- | --- |
| **RE2 Actor Visibility, Ceiling Drops & Floor Height Audit** | `tools/re2_actor_audit.c` | All 5 scenarios (Leon A/B, Claire A/B, HUNK): 629 rooms, 1,245 placements — missing models, ceiling-vent drops, off-floor poses, static prop height (`EM4B` desk preservation) | **Passing** (0 missing models, 17/17 ceiling drops, 0 off-floor ground poses) |
| **RE2 Attack-Clip & Hit-Timing Audit** | `pe-re-play` audit script + `pe_model_audit.c` | 218 enemy models, 262 attack clips — flags attacks whose hit lands on frame 0 / last frame without a hit marker, or swings clipping below floor | **236 pass, 26 review (= 6 unique attacks)** + 28 special clips (grabs/leaps/finishers) untimed; see §3.1 |
| **RE2 Decomp Script Table Parity** | `mod-re2-decomp` (`tests/pe_re2_decomp_test.c`) | Checks `pe_re_sce.c` `Sce_jmp_tbl` and record sizes against `pe_re2_decomp.h` (generated from matched DualShock decomp) | **Passing** (56 record sizes, 139 decomp functions) |
| **Full-Scenario Route & Save-Reload Sweep** | `mod-re-route` (`tests/pe_re_route_test.c`) | Walks Leon A, Claire A, Leon B, Claire B, HUNK to endings, optionally reloading from every room checkpoint and typewriter (`PE_TEST_RE_RELOAD=1`) | **Passing** (all 5 scenarios reach endings; 0 leaked memory) |
| **Inventory, Menu & Save v1–v6 Unit Tests** | `mod-re-inv`, `mod-re-menu` | Transactional pocket/box/combine/use, 64-item pagination, lossless weapon storage (save v6 `2,046` bytes), battle recovery, native handoff, synthetic `"testgame"` provider | **Passing** (15/15 RE-Play CTests green) |
| **Portability & Host-Free Link Guards** | `mod-re-portability*`, `mod-host-free-link`, `mod-re-host-stub` | Guarantees zero PE1 symbols/headers in shared RE-Play core and truncated `ReHost` tail safety | **Passing** |
| **Combat Balance Simulator** | `tools/re2_balance_sim.py` | Simulates all 5 RE2 scenarios for HP, ammo, EXP, Aya level curve, Liberate availability, and headshot rates across presets | **Passing** (used to tune Classic RE2 / PE RPG / Survival Hard) |
| **Targeted Recorded-Fight Captures** | `tests/re2_rpd_licker.py`, `tests/re2_alligator_canister.py`, `tests/re2_adult_g_offspring.py`, `tests/enemy_import_fights.py` | End-to-end visual & combat verification for Licker, Alligator (both routes), Adult G + offspring, street/RPD/boss fights, and Game Over | **Passing** |

---

## 3. Subsystem Backlog: Verify First, Then Improve

### 3.1 Animations, Hit Timing & Contact Sync (Priority: **P0**)

**What the RE2 Attack-Clip Audit Found (218 models, 262 attack clips):**
- **236 / 262** attack clips pass.
- **26 flagged rows = 6 unique attacks** (all landing on first or last frame without a hit marker):

| Enemy | Move | Current Issue | Status / Action |
| --- | --- | --- | --- |
| **G's Arm (`em37`)** | Move 2 | Single frozen pose, instant 15 dmg with no wind-up; sits at floor level instead of mounted on G | **Fix ready on `fix/re2-g-arm-strike`** (uses RE2's two real swings with allowed hit frames 61–69 / 53–59; verified in recorded fight). **Still open:** merge into `feat/re-play` + `split/4-re-play`, and attach arms to G's body in `7-04` so they join the train fight at proper height. |
| **G's 4th Form (`em34`)** | Move 14 | Single-frame clip, instant 30 dmg on attack start | **Investigate in RE2 decomp** (`em34` attack routine), map real swing/wind-up frames, verify in recorded fight. |
| **Giant Moth (`em3a`)** | Move 4 | Hits on frame 0 of 4 frames (instant 20 dmg, no wind-up) | **Investigate in RE2 decomp** (`em3a`), map real hit window, verify in recorded fight. |
| **Giant Spider (`em25`)** | Move 7 | Hits on last of 17 frames (furthest reach; may look late) | **Verify in recorded fight** — confirm visual contact aligns with Aya's flinch. |
| **G Young (`em27`)** | Move 7 | Hits on last of 10 frames (furthest reach; may look late) | **Verify in recorded fight** — confirm visual contact aligns with Aya's flinch. |
| **Roaches (`em29`)** | Move 2 | First of 5 frames (starts cling, no direct damage) | **Expected** — confirm cling transition looks clean in recorded fight. |

**Additional Animation Items:**
- **28 Special Clips (leaps, grabs, finishers):** Not timed by the static pose audit. Extend the audit or add recorded-fight verification so grab contact frames and Aya's hurt/flinch alignment are confirmed (including **Mr. X** and **Super Tyrant**).
- **Aya's Grab, Knock-Down & Death Clips** (from `RE_PLAY_ROADMAP.md`): Wire Aya's grab, knock-down, and death animations with matching RE2 sounds, blood effects, and screen shakes.
- **Commit the Attack-Clip Audit Script:** Ensure the audit script and baseline CSV live in `tools/` and can be re-run cleanly in CI or locally after every enemy/animation change.

---

### 3.2 Audio & Cutscene Performance (Priority: **P1**)

**Fixed in `re-play-0.5`:**
- Added de-click fade-in/fade-out, 256-frame trailing zero-padding, and a 12-voice always-stereo SDL3 pool in `mods/pe_assets/pe_assets.c` (eliminated end-of-clip static blips on footsteps/doors and mono↔stereo device-reopen stutters).
- Updated `pe_imp_spu_decode()` (`mods/import/core/pe_imp_spu.c`) to stop decoding and zero-fill after PS1 SPU one-shot end blocks (`(flags & 1) && !(flags & 2)`).
- Stopped per-frame `updated <room>: N enemies placed` log flushes during cutscenes (`mods/pe_re_play/pe_re_play.c`), fixing the `1-01` Kendo cutscene stutter.

**Systemic Audits to Build:**
- **VAB/ADPCM Waveform Quality Audit (`tools/re2_audio_audit`):** Scan every imported `sound.bin` across RE2's core, room, door, and enemy banks for:
  - Non-zero DC offset or abrupt end-of-buffer spikes (> threshold in final 28 samples).
  - Decoded clipping (`±32767` saturation runs) or silent/empty waves.
  - Mismatched EDT/VAB wave mappings.
- **Cutscene & Heavy-Room Frame-Time Audit:** Profile frame times (max ms, 99th percentile, `LoadImage`/`DrawSync` counts, log writes) across heavy scripted rooms (`1-01` Kendo, `1-00` street, `2-04` Licker, `4-0A` Alligator, `7-04` G5 train) to catch any hidden per-frame stalls before releases.

---

### 3.3 Scene Scripts, Bosses & Decomp Parity (Priority: **P1**)

**Verify First:**
- Merge the combined combat + G-arm branch cleanly into `feat/re-play` and `split/4-re-play` and confirm zero regressions on the full `mod-*` sweep.
- Verify the **4 rooms with over-budget/skipped scripts** noted in the disc-2 walk (`1-03`, `3-05`, `4-04`, `6-05`).
- Verify **ESP / common effect assets** against retail frames (`RE2_SCENE_SCRIPTS.md`) and list any effects visibly missed during playtesting.

**Then Improve:**
- Finish migrating the remaining `pe_re_sce.c` opcodes to RE2's matched decompiled functions (Mr. X and Alligator last).
- Attach `em37` G-arms to G in `7-04` (final train fight).
- Compare state traces against the standalone RE2 port once it plays past the street.

---

### 3.4 Combat Aggro, Spacing & Balance Tuning (Priority: **P1 — Human Playtest Driven**)

**Verify First:**
- Confirm **Aya passing behind foreground objects** in battle (`RE_PLAY_ROADMAP.md` / `RE_PLAY_BATTLES.md`).
- Confirm **first-frame battle VRAM safety** (G5 in `RE_PLAY_BATTLES.md` — fixed map of PE1's battle VRAM so first-frame enemy packs can never overlap battle textures).
- Check **Stop → Continue after an imported battle** crash (listed in `re-play-0.4` known issues) and lock with a regression test.

**Then Improve:**
- Resolve **S5 / D16**: fixed battle scale vs. scaled weapon ranges.
- Human feel pass on **Phase 1 modular aggro** (`RE_PLAY_COMBAT_AGGRO.md`): desk/furniture detours, attack windup & spacing, escape & recovery pacing, and tuning the 3 combat presets (`Classic RE2`, `Parasite Eve RPG`, `Survival Hard`) based on real player feedback from `re-play-0.5`.

---

### 3.5 Menus, Inventory & Save Integrity (Priority: **P2 — Maintenance & Polish**)

**Current State:** Phases A–F complete and tested (`mod-re-inv`, `mod-re-menu`, save v6 `2,046/2,048` bytes).

**Verify First (Human Playtest on `re-play-0.5`):**
- Verify layout legibility at both **320×240** and **1080p/widescreen** for Status tabs, Two-Column Item Box, Battle Recovery (`Select`), and Field Context Prompt Pill.
- Verify keyboard + gamepad equivalence (`L1`/`R1` paging, `Left`/`Right` tabs & panes, anti-bleed on open/close).
- Verify save v6 typewriter round-trip with stored Grenade Launcher (Flame/Acid rounds) and endless Gatling Gun, plus v5 → v6 upgrade from an existing `re-play-0.4` save.

**Then Improve (Optional):**
- Render actual RE2 item icons (`ITEMALL.PIX`) beside rows in `pe_re_ui_pe1.c` (with bounded texture cache and clean fallback to category badges).
- Optional spatial RE2 map image (`MAPS.PIX`) preview inside the Status **Map** tab.
- Optional RE2 document page viewer (`FILES.TIM`) inside the Status **Files** tab.
- Optional pickup confirmation toggle (deferred in `RE_PLAY_MENUS_AND_INVENTORY.md` §8).

---

### 3.6 Cross-Platform CI & Multi-Game Portability (Priority: **P2**)

**Verify First:**
- Keep all 6 `native-c` CI jobs green on every PR/push.
- Automate `platform/ps5/native-gpu/manifest.json` `compatibilitySources` verification in a local pre-push check so `mod-ps5-compatibility-export` never surprises CI.

**Then Improve:**
- Onboard **Resident Evil 1** (`mods/pe_src_re1/`) or **Resident Evil 3** (`mods/pe_src_re3/`) as a second playable `PeReItemRules` + `PeReBattleRules` provider to prove end-to-end multi-game scalability.

---

## 4. Recommended Execution Order

| Tier | Goal | Concrete Next Slices |
| --- | --- | --- |
| **Tier 0 — Verify & Fix Broken Expectations** | Eliminate known combat, animation, crash, and merge gaps before adding new features | 1. Merge combined combat + `fix/re2-g-arm-strike` cleanly into `feat/re-play` & `split/4-re-play` (0 test regressions).<br>2. Investigate & fix no-windup attacks: `em34` (G4 move 14) and `em3a` (Moth move 4), plus verify `em25`/`em27`/`em29` & Mr. X in recorded fights.<br>3. Fix `Stop → Continue` after battle crash.<br>4. Confirm `re-play-0.5` live playtest feedback (footsteps/doors audio, Kendo speed, Phase A–F menus). |
| **Tier 1 — Build Missing Systemic Audits** | Turn one-off bug hunts into repeatable automated checks | 1. Commit the RE2 attack-clip & hit-timing audit tool to `tools/`.<br>2. Add `tools/re2_audio_audit` (scan all imported VAB waves for end-spikes, clipping, DC offset).<br>3. Add cutscene/heavy-room frame-time & `DrawSync` profiler check. |
| **Tier 2 — Polish & Expansion** | Elevate feel, visuals, and multi-game breadth | 1. Attach `em37` G-arms to G in `7-04`.<br>2. Aya grab/knock-down/death clips + sounds/blood/shakes.<br>3. RE2 item icons (`ITEMALL.PIX`), map (`MAPS.PIX`), and file pages (`FILES.TIM`) in the Phase C/F GPU overlay.<br>4. Finish remaining decomp opcodes in `pe_re_sce.c`.<br>5. Onboard RE1 or RE3 as the second playable RE-Play game. |
