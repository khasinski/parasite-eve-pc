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
| **G's Arm (`em37`)** | Move 2 | Single frozen pose, instant 15 dmg with no wind-up; sits at floor level instead of mounted on G | **Fixed and merged** into `feat/re-play` and `split/4-re-play` (2026-12-21): RE2's two real swings, hit frames 61–69 / 53–59, verified in recorded fights. **T0-8 built (2026-12-22, disc check open):** the arms ride on G's body part 2 at RE2's four seats (`PeImpEnemyMoveHints.mount`), join the fight with G, can't be hurt and go when G dies; the audit now measures each swing from its seat ("Mounted" rows), so move 8's below-floor flag should clear after a re-import (enemies builder 27). |
| **G's 4th Form (`em34`)** | Move 14 | Single-frame clip, instant 30 dmg on attack start | **Built (T0-1, 2026-12-22; disc check open):** move 14 is not a blow of its own but the fall of G4's jump (EM34 `Em34_mv05`/`_mv06`): wind-up move 6 (takes off on frame 19), flight move 13, fall move 14, landing move 15, 90 frames' rest. The importer now names them `leap_start`, `leap`, `leap_fall`, `leap_land` instead of making 6 and 14 attacks, and G4 jumps on the shared jump (`pe_enemy_jump.c`) with its own numbers: 15 from the head on wind-up frames 16 to 19, 30 while falling below 2000. Its blows are now moves 0 and 26. |
| **Giant Moth (`em3a`)** | Move 4 | Hits on frame 0 of 4 frames (instant 20 dmg, no wind-up) | **Built (T0-1, 2026-12-22; disc check open):** move 4 is its flight loop and RE2 lands it by touch (EM3A `Bodyatck_ck`: body within 0x73A of Aya, her within 0x180 of its facing, once a pass), so no frame is the contact one. The importer marks it a touch move (`PeImpEnemyMoveHints.touch`); the audit reports it `body_touch` (clear), and the battle tests it with the new `PE_TEST_TOUCH`. |
| **Giant Spider (`em25`)** | Move 7 | Hits on last of 17 frames (furthest reach; may look late) | **Verify in recorded fight** — confirm visual contact aligns with Aya's flinch. |
| **G Young (`em27`)** | Move 7 | Hits on last of 10 frames (furthest reach; may look late) | **Verify in recorded fight** — confirm visual contact aligns with Aya's flinch. |
| **Roaches (`em29`)** | Move 2 | First of 5 frames (starts cling, no direct damage) | **Expected** — confirm cling transition looks clean in recorded fight. |

**Additional Animation Items:**
- **28 Special Clips (leaps, grabs, finishers):** **Audited (T0-2, 2026-12-22; recorded fights open).** Each named clip now says in the importer's move hints what RE2 plays it for (`PeImpEnemyMoveHints.named[].use`): moving only (the lickers' and G4's take-offs and landings, G4's flight), a blow on RE2's own frames (the lickers' bite on leap frames 11 to 14, Mr. X's weakened-Aya swing on 0x38 to 0x3B, G4's bites on wind-up frames 16 to 19 and on any frame of its fall), after a kill (the crows' landing and feeding, the Alligator's, Mr. X's and the Tyrant's finishers), or a death (the Alligator's canister). The audit gives every named clip a row from that (`named_travel`, `named_blow`, `named_after_kill`, `named_death`; the room summon is `runtime_spawn`), checks a blow's frames lie in its clip (`named_blow_outside` is high) and reports the pose's reach on them; a clip with no use said, or missing from the pack, stays for review. The zombies' and dogs' grabs and the plants' catch are attack clips with hold numbers, already in the attack rows.
- **Aya's Grab, Knock-Down & Death Clips** (from `RE_PLAY_ROADMAP.md`): **Built** (`6c5e1573`, `389a34c1`, `46b209b7`; `RE_PLAY_BATTLES.md` D37–D39): grabs and struggles, knock-downs and throws, deaths, with RE2's enemy-set sounds, blood and pad shakes, covered by `mod-re-session`. Still open: a recorded-fight check (T1-2), knocked slides into walls, and the Alligator's, Mr. X's and Tyrant's kills and the crows.
- **Commit the Attack-Clip Audit Script:** The script is `tests/re_play_animation_audit.py` (with `tests/pe_enemy_animation_audit.inc`); its classifier now runs in every test pass as `mod-enemy-animation-audit`. A full run needs an imported catalog, so it is a row in "Tests waiting on a disc" (T0-1).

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
- ~~Merge the combined combat + G-arm branch cleanly into `feat/re-play` and `split/4-re-play`~~ **Done 2026-12-21**: 366-test sweep shows no new failures (the 9 that fail also fail on `feat/re-play` before the merge: 5 localization/text, `original-game-player-input-assets`, `original-gpu-hd-coverage`, `mod-import`, `mod-re-session`).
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
| **Tier 0 — Verify & Fix Broken Expectations** | Eliminate known combat, animation, crash, and merge gaps before adding new features | 1. ~~Merge combined combat + `fix/re2-g-arm-strike`~~ (done 2026-12-21).<br>2. Investigate & fix no-windup attacks: `em34` (G4 move 14) and `em3a` (Moth move 4), plus verify `em25`/`em27`/`em29` & Mr. X in recorded fights.<br>3. Fix `Stop → Continue` after battle crash.<br>4. Confirm `re-play-0.5` live playtest feedback (footsteps/doors audio, Kendo speed, Phase A–F menus). |
| **Tier 1 — Build Missing Systemic Audits** | Turn one-off bug hunts into repeatable automated checks | 1. Commit the RE2 attack-clip & hit-timing audit tool to `tools/`.<br>2. Add `tools/re2_audio_audit` (scan all imported VAB waves for end-spikes, clipping, DC offset).<br>3. Add cutscene/heavy-room frame-time & `DrawSync` profiler check. |
| **Tier 2 — Polish & Expansion** | Elevate feel, visuals, and multi-game breadth | 1. Attach `em37` G-arms to G in `7-04`.<br>2. Aya grab/knock-down/death clips + sounds/blood/shakes.<br>3. RE2 item icons (`ITEMALL.PIX`), map (`MAPS.PIX`), and file pages (`FILES.TIM`) in the Phase C/F GPU overlay.<br>4. Finish remaining decomp opcodes in `pe_re_sce.c`.<br>5. Onboard RE1 or RE3 as the second playable RE-Play game. |

---

## 5. AI-Ready T0 / P0 Systematized Task Queue

Each task below is self-contained, systematized (audits the whole class of bugs, not one room), and has an explicit verification gate. Claim a task in [RE_PLAY_AI_HANDOFF.md](RE_PLAY_AI_HANDOFF.md) before editing overlapping files, and keep `origin/feat/re-play` and `origin/split/4-re-play` in sync.

| ID | Task | Systemic Scope & Target Files | Verification Gate | Parallelizable? |
| --- | --- | --- | --- | --- |
| **T0-1** | **Fix Remaining No-Windup Attacks & Commit Attack-Clip Audit** *(Built: Claude, re-play channel thread, 2026-12-22; disc check open. Both flagged moves were body blows, not clip-timed strikes. Shared mechanisms: (1) the importer's move hints say which moves land by touch (`touch`) and name a source's jump clips, and the audit reads them; (2) one game-neutral jump (`mods/pe_enemy_import/pe_enemy_jump.c`: wind-up, take-off, flight, fall, landing, rest, up to two bites by phase, frame and height, by body or by a point out from a part) that the lickers' leap and G4's jump both run on as data; (3) `PE_TEST_TOUCH` for blows that land on contact (the moth). Tests: `mod-enemy-jump` (the lickers' leap keeps its old path frame for frame; G4 takes off on frame 19, falls, lands, each bite once), `mod-enemy-guess` (the hints), `mod-enemy-pack` (a point out from a part), `mod-enemy-animation-audit`. Open: the disc rows in RE_PLAY_PLAYTEST.md (re-import plus audit run, G4's jump and the moth in fights, em25/em27/em29 and Mr. X checks).)* | Investigate `em34` (G4 move 14) and `em3a` (Moth move 4) against `resident-evil-2-dualshock-decomp`; map real wind-up & allowed hit-frame windows using the shared hit-frame table (`mods/pe_enemy_import/`, `mods/pe_src_re2/`). Commit the 218-model / 262-clip audit script to `tools/`. Verify `em25`, `em27`, `em29`, and Mr. X in recorded fights. | Attack-clip audit reports **0 high-priority** and **0 unreviewed no-windup** rows; recorded fights confirm wind-up + Aya flinch on contact frames. | After `fix/re2-g-arm-strike` merge |
| **T0-2** | **Audit & Verify 28 Special Clips (Grabs, Leaps, Finishers)** *(Built: Claude, re-play channel thread, 2026-12-22; recorded fights open. Shared mechanism: every named clip carries what the source plays it for in the importer's move hints, and the audit reads that, so a new named clip without a stated use shows up for review. The jump numbers moved to `mods/pe_enemy_import/pe_enemy_jump_re2.c` and the clip names to `pe_jump_clip_name`, so the battle and the checks read one copy; `mod-enemy-guess` fails if a named blow's frames and the battle's jump bites ever differ, if any RE2 named clip has no use, and checks the audit's rows on a made-up pack (a blow found in its clip, a travel clip, a blow past its clip's end, a missing clip). `mod-enemy-animation-audit` checks the new statuses. Open: the recorded-fight rows in RE_PLAY_PLAYTEST.md.)* | Extend the attack-clip audit to cover the 28 special clips (grabs, leaps, lethal finishers) across all RE2 enemy packs; verify contact-frame alignment and Aya hurt/grab/defeat transitions in recorded fights (zombies, Licker, dogs, Ivy, Mr. X, Tyrant). | All 28 special clips audited in CSV; recorded fights pass with visible contact + correct damage/defeat timing. | Yes (after T0-1 audit script lands) |
| **T0-3** | **Fix `Stop → Continue` Post-Battle Crash** *(Built: Claude, 2026-12-22; disc check open. Not reproduced here (no disc), so fixed by audit: six things from the stopped session lived on into Continue: (1) Aya's battle clip stayed on the host, (2) the battle director (phase, grace, joined foes, room) was never reset, (3) rumble and battle cue memory stayed set, (4) a battle trip still out at Stop could call into the new session (`battle_step`, `player_state`, `resume_after_battle`), (5) Continue could start while the encounter side was still putting Aya back, (6) the stopped trip's result could be applied to the new session. Shared mechanism: every session gets a number (`PeRePlayApi.session_id`); a battle belongs to the session that began it and every battle call from an older one is ignored; one teardown (`battle_leave`) runs on Stop, on loading a save and on battle end; `pe_re_battle_reset` gives each session a fresh director keeping only the settings; Continue waits (up to 60 s) while a battle trip is out; `PeTripResult.session` stops a stale result from being applied. `mod-re-host-stub` runs enter, fight, Stop mid-battle, Continue, fight again three times with stale calls in between; `mod-re-battle` checks the reset; both clean under the leak checker. The stub host now has backdrop, bystander and player-clip hooks. Open: the disc row in RE_PLAY_PLAYTEST.md.)* | Reproduce and fix the crash when choosing `Stop` after an imported battle and then `Continue`. Audit full battle teardown & re-entry lifecycle (`pe_re_play.c`, `pe_re_stage.c`, `pe_re_weapons.c`, `pe_enemy_battle.c`: backdrop release, `PeReTexSlots` drop, weapon unload/reload, battle state reset). | Automated headless regression test runs `enter room → fight → win/escape → Stop → Continue → fight again` with 0 crashes or leaks. | Yes (independent of T0-1/T0-2) |
| **T0-4** | **Systemic VAB/ADPCM Audio Quality Audit (`tools/re2_audio_audit.c`)** *(Built: Claude, 2026-12-22; disc sweep open. `pe-re-audio-audit <store> [game]` (`tools/re_play_audio_audit.c` over `mods/pe_re_play/pe_re_audio.c`) runs every imported clip through game-neutral checks (`mods/import/core/pe_imp_audit.c`: empty, DC offset, loud held runs, end spike, end step; limits are data) and checks every effect table (core and weapon `soundtable/*`, enemy sets, door heads, RE2 room RDTs) against its VAB header and the waves actually kept: empty, ok, partial, broken, missing. Exit 0 clean, 1 findings. Systemic fix found while building it: the shared decoder played on past a repeat's loop-end block, so a looping wave's trailing padding (a 0x07 block of 0x77 nibbles) decoded as a loud held burst at the clip's end; it now stops at any loop end, as the SPU does and as the SEQ and AKAO players already did. `mod-re-audio` shows every check both firing and staying quiet, the decoder stop, the table check agreeing with playback, and the audit over a made-up import. Open: run it on both discs' stores and record the counts here.)* | Build a read-only audit scanning every imported RE2 `sound.bin` (core, room, door, enemy banks) for: non-zero end-block spikes, DC offset, sustained `±32767` clipping, empty waves, and broken EDT→VAB wave mappings (`mods/import/core/pe_imp_spu.c`, `mods/pe_assets/pe_assets.c`). Fix any systemic decoder/playback defects found. | Audit runs across both RE2 discs with **0 broken EDT mappings** and **0 end-click spikes**; footsteps & doors verified clean. | Yes (fully independent) |
| **T0-5** | **Heavy-Cutscene & Room Frame-Time / Stall Audit** *(Claimed: Claude, re-play channel thread, 2026-12-22)* | Build an instrumented headless sweep of heavy scripted rooms (`1-01` Kendo, `1-00` street, `2-04` Licker, `4-0A` Alligator, `6-05`, `7-04` train) logging per-frame `LoadImage`/`DrawSync` counts, `pe_tex_hold` churn, audio stream opens, and `pe_mod_log` disk writes (`mods/pe_re_play/hosts/pe1/pe_re_stage.c`, `pe_re_play.c`, `pe_assets.c`). Eliminate any per-frame spikes. | Zero per-frame texture-hold thrashing, zero mid-cutscene audio-device reopens, and zero per-frame log-flush spam across all profiled rooms. | Yes (independent) |
| **T0-6** | **Fix Over-Budget / Skipped Room Scripts (`1-03`, `3-05`, `4-04`, `6-05`)** *(Claimed: Claude, re-play channel thread, 2026-12-22)* | Diagnose why those 4 rooms hit script budget/skip limits during the 127-room Disc 2 walk (`mods/pe_re_play/pe_re_scd.c`, `pe_re_sce.c`). Compare against `resident-evil-2-dualshock-decomp` and fix root wait/loop/opcode handling. | All 125+ rooms on both RE2 discs run with **0 unexpected script budget overruns**; `mod-re-route` (all 5 scenarios) and `mod-re2-decomp` pass. | Yes (coordinate `pe_re_sce.c` edits) |
| **T0-7** | **First-Frame Battle VRAM Map (G5) & Battle Foreground Occlusion Audit** *(Built: Claude, re-play channel thread, 2026-12-22; disc check open)* | Replace first-frame battle VRAM guessing (`RE_PLAY_BATTLES.md` G5) with a deterministic PE1 battle VRAM map (`mods/host/pe_tex_host_pe1.c`, `mods/pe_enemy_import/`). Audit Aya and enemy occlusion behind foreground masks in battle across rooms with foreground layers (`pe_re_stage.c`). | Zero VRAM overlap warnings on first-frame spawns; visual captures confirm Aya passes cleanly behind foreground objects in battle. | Yes (independent) |
| **T0-8** | **Attach `em37` G-Arms to G in `7-04` Final Train Fight** *(Built: Claude, re-play channel thread, 2026-12-22; disc check open. Game-neutral `mount` hint (parent kind, Type mask, body part, seats, unhurt) in the importer's move hints, read by the fight's joining rule, the trip's boss pick, the PE1 battle (seats riders on the parent's part each frame) and the attack audit; RE2's numbers from EM37.C. Not matched: G choosing which arm swings, arms growing in, rooted and lower-seat arms. Rows under "Tests waiting on a disc".)* | Wire `em37` arms onto G's body at RE2's mounted height in `7-04` (`mods/pe_re_play/pe_re_scd.c`, `pe_re_battle_re2.c`, `pe_re_stage.c`) so they join the train fight and swing at proper height instead of clipping below floor level. | `7-04` recorded fight shows G-arms mounted on G and connecting cleanly; attack-clip audit drops `em37` from high-priority to **pass**. | After `fix/re2-g-arm-strike` merge |
| **T0-9** | **Save v1–v6 Golden Fixtures & Checkpoint Integrity Suite** *(Done: Claude, 2026-12-22. `mod-re-save` (`tests/pe_re_save_test.c`) checks frozen v1–v6 images (`tests/pe_re_save_fixtures.h`, laid out by `tools/re_play_save_fixtures.py` from the format notes, not by the encoder): each decodes to what it holds, upgrades, and saves again byte for byte; the encoder writes the v6 image exactly; 10 damaged fields, wrong sizes and versions are refused; 24,000 randomly damaged saves never read out of bounds (clean under the address checker); build-time checks keep the section within 2,048 bytes and fail the build when `PE_RE_SAVE_VERSION` moves without a new image. Title Last room and card load in the game stay with T1-8.)* | Add checked-in golden byte fixtures for RE-Play save v1, v2, v3, v4, v5, and v6 (including stored weapons with Flame/Acid rounds & endless ammo) in `tests/pe_mod_re_inv_test.c` or `tests/pe_re_save_test.c`. Test every upgrade path (`v1→v6`..`v5→v6`), corrupt-save rejection, and `PE_RE_SAVE_SIZE <= 2048` ceiling. | All v1–v6 golden fixtures decode/upgrade cleanly; fuzz/corrupt cases rejected; `mod-re-inv` and `mod-re-route` (`PE_TEST_RE_RELOAD=1`) pass. | Yes (fully independent) |
| **T0-10** | **One-Command Local Pre-Push CI Parity Guard (`tools/re_play_preflight.py`)** *(Done: Claude, 2026-12-22. `python3 tools/re_play_preflight.py` runs every RE-Play CTest (failures allowed only when listed with a reason in `tools/re_play_known_failures.txt`, and a listed test that passes fails the check), checks the PS5 manifest's hashes in the working tree and at both branch tips (`--fix-manifest` rewrites them), refuses a global with a Windows API name in any RE-Play object, and reports commits on `feat/re-play` missing from `split/4-re-play`. `mod-re-preflight` proves each check catches its problem on made-up cases. Its first run found `split/4-re-play`'s manifest stale for its own `CMakeLists.txt`, fixed in `2ae500fe`.)* | Build a fast local preflight script that checks: (1) all 15 RE-Play CTests + `mod-re2-decomp`, (2) `platform/ps5/native-gpu/manifest.json` `compatibilitySources` SHA-256 parity (preventing macOS `mod-ps5-compatibility-export` failures), (3) exported Win32-colliding symbols (e.g. non-`static` `Sleep`) in `pe-re-play-core`, and (4) `feat/re-play` ↔ `split/4-re-play` sync status. | Script exits 0 on clean tree and catches synthetic mismatches (stale manifest hash or exported `Sleep`) with clear remediation output. | Yes (fully independent) |
| **T0-11** | **Pushable Objects & Interactive Puzzles Audit + Implementation** *(Done)* | Audited all RE2 rooms across Leon & Claire (17 pushable objects in `1-0C`, `2-03`, `2-16`, `3-06`, `4-04`, `6-03`; 11 `OM_BOX` crates; 32 `PE_RE_SAT_OBJECT` triggers; 8 `PE_RE_ZONE_DRAWER` desk drawers). Implemented portable `Om_move` solid AABB collision, 6-frame push windup (`PE_RE_STAT_OM_MOVE`), wall/object/enemy blocking (`SCA_OM = 0x4000`, `Oma_on_om`), `OM_BOX` drop kinematics, `PE_RE_SAT_OBJECT (0x04)` object-triggered `EVENT`/`FLAG` dispatch, and `PE_RE_ZONE_DRAWER` Small Key / Lockpick unlocking (`pe_re_scd.h`, `pe_re_zone.{h,c}`, `pe_re_session.c`, `pe_re_play.c`). | **Verified**: `test_pushable_objects_and_puzzles` in `tests/pe_mod_re_session_test.c` covers solid collision, push-to-plate (`PE_RE_SAT_OBJECT`), `SCA_OM` wall block, object-on-object block, and `PE_RE_ZONE_DRAWER` unlock/take; 26/26 RE-Play CTests pass. | Done |

---

## 6. AI-Ready T1 / P1 Systematized Task Queue (Audits, Decomp Parity & Core Feel)

Run these once **T0** blockers are closed (or in parallel where file scopes don't overlap). Each task turns a broad polish area into a verified, repeatable system.

| ID | Task | Systemic Scope & Target Files | Verification Gate | Parallelizable? |
| --- | --- | --- | --- | --- |
| **T1-1** | **ESP & Common Visual Effects Retail-Frame Audit** *(In progress: Claude, 2026-12-21. Programmatic part done (`0239b28b6`): the route sweep audits every effect the scripts start and fails if one draws nothing. All 37 no-art effects across the 5 routes were the route test's import lacking the common effect bank; with it, Claire A gives 117 effects (96 room bank, 21 common), 0 missing. Retail-frame captures still to do)* | Catalog every ESP effect ID triggered across RE2's rooms (`mods/pe_re_play/pe_re_esp.c`, `mods/pe_re_play/hosts/pe1/pe_re_stage.c`, `docs/RE2_SCENE_SCRIPTS.md`). Label against retail frames/decomp and fix visibly missing or mis-anchored effects (blood, fire, steam, glass, muzzle flashes). | Effect audit table updated with verified labels; `mod-re-esp` passes; visual captures confirm blood/fire/glass anchor cleanly. | Yes (independent) |
| **T1-2** | **Aya Grab, Knock-Down & Death Clips + Audio/Blood/Shake** *(In progress: Claude, 2026-12-21. Hit cues extended from the decomp's every `Pl_life_down` (`d74aa03f8`: crow, adult G, G2, G3, G's arm, moth); zombie grab/bite/death and G's arm hits seen in recorded fights earlier. `tests/re2_rpd_licker.py` passes (Licker beaten, gone after card reload) but under god mode it never strikes Aya; Licker/crow/boss hits on Aya still to record)* | Wire Aya's grab, knock-down, and death animations with matching RE2 sounds, blood ESPs, and screen shakes across all grabber/finisher enemies (`mods/pe_enemy_import/`, `mods/pe_re_play/pe_re_reaction.c`, `pe_re_stage.c`). | Recorded fights for zombie grab, Licker/crow/boss knock-down, and Game Over death show synchronized clip + SFX + blood + shake. | Coordinate with T0-2 |
| **T1-3** | **Finish Remaining `pe_re_sce.c` Decomp Opcode Migrations** *(Done: Claude, 2026-12-22. All 139 commands decompiled; `mod-re2-decomp` passes. All 5 routes reach their endings (`819999a23`): Leon A 7-00 (84 rooms), Claire A 7-00 (86), Leon B 7-03 (74), Claire B 7-03 (97), HUNK 1-1C (30). The Claire 3-0A stop was T0-11's object `Sce_at` writing the player's U_atari (3-0A's floats sit in its water zone); objects now keep their hits in their own At_sce_no)* | Migrate remaining hand-written script opcodes in `mods/pe_re_play/pe_re_sce.c` to matched RE2 DualShock decomp functions (Mr. X & Alligator last) and update `tools/re2_command_status.tsv`. | `mod-re2-decomp` passes; `mod-re-route` reaches endings across all 5 scenarios (Leon A/B, Claire A/B, HUNK) with 0 regressions. | Coordinate with T0-6 |
| **T1-4** | **Battle Scale vs. Weapon Range Calibration (S5 / D16)** *(Done: Claude, 2026-12-22, playtest open. The user chose a fixed battle scale. One portable rule, `pe_re_battle_room_scale`, gives the stage's k and every battle consumer's `units_per_pe_unit`: size 100's k in battle, the size setting only in the field. `mod-re-battle` `test_battle_scale`: sizes 50-200 give the same host distance for a foe, so weapon reach doesn't change with size; room bounds were already covered. D16/S5 closed in `docs/RE_PLAY_BATTLES.md`. Behaviour is unchanged from Codex's 793160727, which already did this inside the stage. Open: the playtest across room sizes, and whether the room's change of size at battle start (sizes other than 100) is acceptable)* | Audit weapon reach vs. battle-space scale across tight rooms (`1-01` Kendo, corridors) and large rooms (`1-00`, `4-0A`, `7-04`) in `mods/pe_re_play/pe_re_battle.c` and `mods/pe_enemy_import/`. Implement one consistent scaling rule and document it in `docs/RE_PLAY_BATTLES.md`. | `mod-re-battle` covers min/max room bounds and weapon ranges; playtest confirms rifles/shotguns/handguns feel consistent across room sizes. | Yes (independent) |
| **T1-5** | **Modular Aggro & Crowding Tuning Pass (`RE_PLAY_COMBAT_AGGRO.md` P1)** *(Claimed: Claude, 2026-12-21)* | Systematically test and tune desk/furniture detours, locked-door & floor separation, first-attack windup, multi-enemy attack spacing, and escape/recovery pacing (`mods/pe_re_play/pe_re_battle.c`, `pe_re_battle_re2.c`, `mods/pe_enemy_import/`). | Headless crowding fixtures + human playtest confirm fair first-hit reaction windows, no stuck pathing around furniture, and clean escape/recovery. | After T0-1/T0-2 |
| **T1-6** | **Combat Balance Preset Calibration (3 Presets)** *(Claimed: Claude, 2026-12-21)* | Re-run `tools/re2_balance_sim.py` against `re-play-0.5` playtest feedback (headshot %, ammo consumption, baton/PE fallback, Lv 1–34 Liberate curve, boss HP) and tune `mods/pe_re_play/pe_re_tuning.{h,c}` + `docs/RE_PLAY_BALANCE_REPORT.md`. | Simulator reports target survival/ammo/level curves across all 5 scenarios; `mod-re-battle` and `mod-combat-presets` pass. | Yes (independent) |
| **T1-7** | **320×240 & Widescreen UI Layout & Input-Equivalence Audit** *(In progress: Claude, 2026-12-22. `tests/re_play_ui_capture.py` (`658df58bf`) captures status (all tabs), pause and item box in 2-08 at 320×224 software and 1593×896 GPU (internal 4, widescreen): text fallback fits, every screen closes; 30 status open/close cycles leave VmRSS unchanged (198,460 KB sw, 434,188 KB HD). Headless runs always use the text fallback: the rich overlay (`pe_re_ui_pe1_present`) needs a GPU window, so its captures and keyboard = gamepad need a windowed run)* | Capture and verify all Phase C–F GPU overlays (Status 4 tabs, Two-Column Item Box at 64/64 items, Battle Recovery, Field Prompt Pill) at both `320×240` and `1920×1080` (`mods/pe_re_play/hosts/pe1/pe_re_ui_pe1.c`, `pe_re_menu.c`). Verify zero clipping, crisp scrollbars, and keyboard = gamepad equivalence. | Captures at `320×240` and `1920×1080` verified clean; repeated open/close shows 0 surface/memory leaks; `mod-re-menu` passes. | Yes (independent) |
| **T1-8** | **In-Game Card Load & Title `Last Room` Verification** *(Automated part done: Claude, 2026-12-21, `ea616f45f`. `mod-re-inv` `test_title_resume_and_v5_card`: a v5 card upgrades byte for byte and loads with weapons carried; the Last-room checkpoint restores stored guest weapons with rounds/ammo and re-encodes identically; equipped+stored is refused. Manual playtest still open)* | Verify `Title → Load from card` and `Title → Last room` end-to-end in `mods/pe_re_play/pe_re_title.c` & `pe_re_play.c`, including upgrading a real `re-play-0.4` (v5) save to v6 and resuming with stored guest weapons. | Automated headless test covers title-resume + v5→v6 card load with stored weapons; manual playtest confirms room/weapon/ammo restoration. | Yes (after T0-9) |

---

## 7. AI-Ready T2 / P2 Systematized Task Queue (Rich Polish & Multi-Game Expansion)

High-value visual upgrades and multi-game expansion once T0 and T1 are solid.

| ID | Task | Systemic Scope & Target Files | Verification Gate | Parallelizable? |
| --- | --- | --- | --- | --- |
| **T2-1** | **RE2 Item Icons (`ITEMALL.PIX`) in GPU Overlay** | Decode and cache imported RE2 item icons in `mods/pe_re_play/hosts/pe1/pe_re_ui_pe1.c` (bounded cache, released on shutdown/session unload) for Status, Item Box, Combine, Key Picker, and Battle Recovery, falling back cleanly to category badges when missing. | Icons render cleanly at `320×240` and HD; missing-icon fallback tested; repeated open/close shows bounded memory & 0 leaks. | Yes (independent) |
| **T2-2** | **Spatial RE2 Map Image (`MAPS.PIX`) in Status Map Tab** | Render imported `MAPS.PIX` floor maps inside Status Tab 1 (`Map`) with current-room highlight, visited rooms (`PE_RE_FG_MAP`), and verified room names (`pe_re_menu.c`, `pe_re_ui_pe1.c`, `pe_src_re2_files.c`). | Map renders per stage/floor with accurate visited-room highlighting; falls back cleanly to text exit list when `MAPS.PIX` is absent. | Yes (independent) |
| **T2-3** | **RE2 Document Page Viewer (`FILES.TIM`) in Status Files Tab** | Allow opening any acquired RE2 file (`0x68..0x80`) from Status Tab 2 (`Files`) to browse its imported `FILES.TIM` pages (`Left`/`Right` page turn, `Circle` back) in `pe_re_menu.c` and `pe_re_ui_pe1.c`. | Acquiring a file in-game unlocks it in `Files`, opens its pages cleanly, and never exposes unacquired documents. | Yes (independent) |
| **T2-4** | **Optional Pickup-Confirm & HUD Prompt Preferences** | Add opt-in toggles in `F1 → Play imported games` (`pe_re_play_mod.c`, `pe_re_play.c`) for "Confirm field pickups" (with stale-target re-validation on confirm) and "Field prompt pill" visibility. | Preferences persist cleanly; stale pickup target dismissed safely on confirm without granting item. | Yes (independent) |
| **T2-5** | **RE2 Standalone Port State-Trace Diffing** | Add a deterministic state-trace dumper (flags, work vars, room transitions, enemy slots) in `tools/` to diff RE-Play's script execution frame-by-frame against the standalone RE2 port past the street. | Diff tool runs cleanly on recorded routes and flags any flag/work divergence. | Yes (after T1-3) |
| **T2-6** | **Multi-Game Provider #2: Resident Evil 1 (`re1`)** | Implement `PeReItemRules` and `PeReBattleRules` for RE1 on top of `mods/pe_src_re1/`, proving full multi-game portability across inventory, menus, item box, and battles. | `mod-re-inv`, `mod-re-menu`, `mod-re-portability*`, and an RE1 room-walk smoke test pass with zero RE1 hacks in shared core. | Yes (independent) |
| **T2-7** | **Multi-Game Provider #3: Resident Evil 3 (`re3`)** | Implement `PeReItemRules` (including gunpowder mixing recipes) and `PeReBattleRules` for RE3 on top of `mods/pe_src_re3/`. | `mod-re-inv` (gunpowder combine recipes), `mod-re-menu`, `mod-re-portability*`, and an RE3 room-walk smoke test pass. | Yes (independent) |
| **T2-8** | **Host-Stub Tail Coverage & One-Click Pre-Release Workflow** | Expand `tests/pe_re_host_stub_test.c` to exercise every Phase C–F optional `ReHost` tail callback (both present and truncated) and add a `workflow_dispatch` release-packaging job to `.github/workflows/pc.yml` for `re-play-*` builds. | `mod-re-host-stub` covers full & truncated `ReHost` tails; `workflow_dispatch` packages Windows/Linux/Android + `SHA256SUMS` automatically. | Yes (independent) |
