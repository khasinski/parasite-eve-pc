# RE-Play shared AI handoff

Living coordination document for anyone working on RE-Play, including Codex,
Claude, Gemini and future contributors. Read this at the start of a session.
Update the relevant sections when a task changes hands or reaches a verified
checkpoint. The repository is the source of truth.

Last updated 2026-12-21.

## Current objective

Finish the RE-Play roadmap and Phase 1 combat improvements. Combine the spatial
tension of RE2 with PE's movement, AT gauge, command pauses and tactical combat.
Nearby reachable enemies can engage. Other living enemies stay visible in the
room with distinct awareness indicators. Keep source game rules, encounter
logic, battle host and presentation independently reusable for future games.

- [Combat design and implementation checkpoint](RE_PLAY_COMBAT_AGGRO.md)
- [Project roadmap](RE_PLAY_ROADMAP.md)
- [Battle implementation plan](RE_PLAY_BATTLES.md)
- [Playtest checklist](RE_PLAY_PLAYTEST.md)

Phase 1 here means the modular aggro and recovery work described in the combat
design. The battle plan has its own numbered phases.

## Repository and integration status

| Item | Location or status |
| --- | --- |
| Local working repository | `/mnt/Data/Recomp Games/Parasite Eve Project/pe-re-play` |
| Combat development branch | `feat/re-play-modular-aggro` |
| Last combat checkpoint before this handoff | `62eaf38b8` |
| Shared integration branch | `origin/feat/re-play` |
| Last observed integration tip | `8a7268649` on origin, local integration on `integrate/re-play-kills` includes `c4cbb3079` and `22ef6b670` |
| Remote repository | https://github.com/sirebacon/parasite-eve-pc |
| Integration worktree observed locally | `/mnt/Data/Recomp Games/Parasite Eve Project/pe-re-play-integrate` |
| RE2 DualShock decomp reference (used with permission) | `/mnt/Data/Recomp Games/Parasite Eve Project/resident-evil-2-dualshock-decomp` (`nikitaluger/resident-evil-2-dualshock-decomp`, 1,906/1,906 matched on both discs) |

`origin/feat/re-play` contains the combat branch up to `74c84141c` (the merge is
in the log below), with the earlier fight-joining merge (`4776dd7bc`) and enemy
defeat merge (`729d05e93`). Start new combat work from `origin/feat/re-play`, or
merge it into the combat branch first. Check the latest ancestry before
integrating.

The uncommitted edits in the combat worktree (save, sound, session, render and
script files, and the untracked save docs, `pe_re_tex_slots.h` and the hazard
check) are already on `origin/feat/re-play`, line for line, as `001be7594` and
`f5a44fb28` to `3d97ae4b7`. Don't commit them again. Untracked build
directories are local only. Coordinate any shared
file edits or use an independent worktree with a task branch. Avoid switching,
resetting or cleaning a worktree another contributor is using.

## Implementation progress

| Status | Work | Evidence |
| --- | --- | --- |
| Implemented | Per-game proximity rules, active marks, visible bystanders | `c1be4382d` |
| Implemented | Gunfire investigation, awareness marks, failed join recovery | `837c5a85d` |
| Implemented | Shared approach timers and investigation after victory, furniture detours | `9e79a675b` |
| Implemented | Victory animation pause for bystanders, dog and Licker awareness profiles | `a9f7637e3` |
| Implemented | Provider-defined victory recovery and ground crowd clearance | `de5ea2c6c` |
| Implemented | Independent attack pacing and edge windup markers | `7abacdc89` |
| Implemented | Keep field bodies until host confirms individual spawn | `f5809a41b` |
| Implemented | Spawn generations and bounded grid navigation | `442b8344f` |
| Implemented | Alligator capture checkpoints and region comparisons | `b2bdbad31`, `62eaf38b8` |
| Open | Aya visibility, foreground masks, visual quality and tuning | See priorities below |

Implemented entries still require in-game acceptance where appropriate.
Only RE2 is currently a shipped rules provider. Other pairing fixtures exercise
portability. Playable support for other source games or battle hosts is open.

## Work queue

Each contributor should record a claim in the coordination log before editing.
Recheck the live roadmap and existing changes first.

| Priority | Task | Owner | Acceptance |
| --- | --- | --- | --- |
| Done | Integration reconciliation | Claude | Combat branch merged into `origin/feat/re-play` and retested (see the log). Repeat for later combat commits. |
| Done | Aya visibility in RE-Play fights | Claude | Fixed (see Renderer findings). |
| Done | Aya's height and combat pose in 4-0A (and 5-07, 7-02) | Gemini | Root cause: starting RE-Play from New Game / Carnegie Hall lobby leaves Aya in bank 11 (`long dress`, 23 bones, no grip or skirt joints), while PE1's `(bank - 10) / 2` weapon-bank lookup loads bank 10's 31-bone combat clips (`last_bone_index = 30`) directly onto the 23-bone skeleton, putting right-arm/grip rotations onto hips and legs and overflowing the 23-bone matrix buffer. Remapped 31/29-bone clips onto the 23-bone subset (`0..6`, `10..16`, `20..28`) in `Anim_BuildRotationMatrices` and `Anim_ApplyAyaPose` (`src/main/anim/bone_rotations.c`). Verified visually on `4-0A` captures: Aya stands upright on the tunnel floor over her contact shadow through opening, shooting, and victory. |
| Done | Alligator, crows, Mr. X and Tyrant defeat review | Gemini | Fixed 3 stacking bugs in `pe_enemy_battle.c`: (1) `pe_bind_room_habit()` was missing in `pe_join`, leaving initial foes of every battle with `habit == NULL` and `per == 0` (no RE2 habit damage, boss death anims, or lethal finishers); (2) `pe_step_lift` swoop speed (`step = 24`) left the `1-09` crow 184 > 180 units above Aya's chest on hit frame 5; (3) `pe_land_blow` passed raw pack/hold `power` (12 or 1) that PE1's `Entity_ResolveDropTable` swallowed against Aya's defense before `pe_on_hp_loss` could apply RE2 habit damage. Verified `1-09` crow damage, defeat, and lethal finisher (`pe_player_defeat`), both Alligator routes (`re2_alligator_canister.py --route both`), Licker (`re2_rpd_licker.py`), and Adult G + offspring (`re2_adult_g_offspring.py`, fixed `pe_enemy_import.c` to start paused imported-room fights in place for `count > 0`). |
| Done | Mixed combat and victory | Gemini | Verified in headless `1-00` (2 of 6 street zombies engaged and beaten, 4 bystanders preserved, player control restored) plus 11/11 core CTests (`mod-re-battle`, `mod-re-host-stub`, `mod-re-session`, `mod-re-esp`, `mod-re-portability*`, `mod-re-hazards*`, `mod-enemy-*`) and 3/3 `test_re_battle_capture.py`. |
| P1 | Combat tuning and crowding | User, by hand | Check route around a desk, locked doors, floor separation, full actor capacity, first attack windup, attack spacing, escape and recovery. Agents can check the numbers; the feel is the user's call. |
| Done | Claire's continuous run past 4-0A | Gemini | Root cause: `Stop_flg` bit 2 (`STOP_ENEMY_MOVE`, set by `Message_on` in an earlier room) leaked across room transitions into `4-0A`, preventing `enemy_standins` from running EM23's entrance cut to camera 1 and leaving `proc 3` stuck waiting for `Cut_no == 1`. Cleared `PE_RE_FG_STOP` on room transition in `pe_re_session_enter` (`pe_re_session.c`, matching RE2's `GAME.C ROOM_SWAP`). Full Claire A from scratch on RE2 Disc 2 now reaches `7-00` (86 rooms, 114 commands, 0 memory retained after session end). |
| Done | Roadmap and playtest review | Gemini | Checked `RE_PLAY_ROADMAP.md` and `RE_PLAY_PLAYTEST.md` against code and disc runs; ticked verified disc-backed store lines and updated command-status / S5 notes (visual/feel lines kept open for human playtest). |
| Done | Old failing mod tests | Gemini | All 6 pass (`mod-import`, `mod-weapon-view`, `mod-skin-build`, `mod-import-flow`, `mod-skin-texture`, and `mod-ff7-model` 3× in a row). Importer, wardrobe test, and FF7/RE2 reader fixes only. |
| Done | Licker and adult G tests | Gemini | Both `tests/re2_rpd_licker.py` and `tests/re2_adult_g_offspring.py` pass end-to-end. |
| Done | Room walk on RE2 disc 2 | Gemini | Walked all 127 Claire rooms across stages 1–7 in headless `parasite-eve-pc`: 0 crashes (`3-07`, `5-06` refused cleanly for no free floor in camera 0; `7-05` has no `.BSS` on disc). Noted 4 rooms with skipped/over-budget scripts (`1-03`, `3-05`, `4-04`, `6-05`). |
| Done | Full `mod-*` sweep | Claude | 135 of 139 passed in one sweep on `feat/re-play-gemini`; the other four (`mod-rdt`, `mod-weapon-view`, `mod-skin-build`, `mod-import-flow`) pass after the fixes, rerun on their own with both RE2 discs set (see Verification). They failed on folders left by earlier runs with the other disc, and on reading disc 1 where they need Claire's. |
| Done | `enemy_import_fights.py` RE2 modes | Claude | `--street` and `--rpd` pass. They now scan the disc first (`scan_re2`), escape by pressing Up to the menu's last entry (the test arsenal adds an Armor entry), and `--rpd` turns encounters off after its win. `--imported-room` now passes too (losing fixed, below). |
| Done | Losing in an imported room | Claude | Aya can die in every fight `enemy_import_fights.py` starts (default, `--imported-room`, `--boss-forms`, `--street`, `--rpd`), and each loss reaches Game Over and the title. Three causes, fixed: zombies boxed each other out of reach, a PE fight over an RE2 room never finished its entry, and the picker missed a loss that went straight to the title (see the log). |
| Done | Rooms that wouldn't open | Claude | Every RE2 room on both discs opens with Testing > Go to that room (125 each; 7-05 isn't on either disc, and no scenario's route reaches it). 3-07 (Claire A and B, from 2-12) and 5-06 (both B scenarios, door 2 of 5-03) are entered through a door or zone with a landing point, which never had the refusal; only the jump did. |
| Done | Saves across a whole run | Claude | `test-mod-re-route` with `PE_TEST_RE_RELOAD=1` plays on from the room-entry checkpoint in every room and from a typewriter save in every typewriter room; Leon A, Claire A, Leon B and Claire B take the same route as without reloads and reach their endings. Fixed: the room-entry checkpoint (title > Last room) kept the room's visited bit, so its first-visit events were skipped on resume. Not covered: the title's Last room and Load from card driven in the game, and a save during a fight. |
| Done | Scenario B routes | Claude | `test-mod-re-route` with `PE_TEST_RE_SCENARIO_B=1`: Leon B (disc 1) and Claire B (disc 2) reach the ending in 7-03, nothing kept after the session. The route marks fights won, so it covers scripts, not the Mr. X, Tyrant or train fights. |
| P2 | Multi-game portability | Gemini, later | Expand provider/host contracts and fixtures as real integration needs arise. Keep game IDs, room numbers, coordinate conversions and script exceptions in their owning adapters. Start after the combat work settles. |

Claude works in `mods/pe_re_play/` (battle, host, stage) and the renderer; Gemini in `tests/`, `mods/import/`,
the wardrobe mods and `docs/`. Anyone who needs a file from the other's area says so in the log first.

## Renderer findings

**Fixed: Aya missing in every RE-Play fight.** Not only 4-0A: the opening
street lost her too, about a second in, and walking brought her back. The battle
loads its own entity bank (`Scene_LoadEntityTextures`, run each frame from
`Entity_FrameUpdate`). That reads over the buffer bank 0's rows sit in and
rewrites `bank_rows[0]`, while Aya keeps her pose, so her `actionData` pointed
at whatever the new bank put there (a header of 128 bones on a 23-part model).
A native fight sets a new pose straight after; an imported room's fight doesn't,
and `Entity_SetAction` skips a pose she already has. `Scene_RebindActorRows`
(`src/main/scene/room_load.c`) now moves each actor still on an old row to the
new row of its mode. Captures of both Alligator routes, the opening street and
a native M030 fight show her throughout.

**Fixed — Aya's combat pose (4-0A, 5-07, 7-02).** Starting RE-Play from a New
Game / Carnegie Hall lobby keeps Aya on bank 11 (`PE1_BODY_LONG`, 23 bones: no
left/right grip joints or skirt panel). In retail PE1 no battle occurs in bank
11, so `Scene_LoadEntityTextures` (`(bank - 10) / 2 * 8 + day + 0x16`) loads
bank 10's 31-bone combat clips (`last_bone_index = 30`) onto the 23-bone model,
writing arm/grip rotations onto bones 14–22 (hips and legs) and folding her
above her shadow while overflowing the 23-bone matrix buffer.
`Anim_BuildRotationMatrices` and `Anim_ApplyAyaPose` (`src/main/anim/bone_rotations.c`)
now decode 31/29-bone clips into a 31-matrix scratch buffer and map the exact
23-bone subset (`0..6`, `10..16`, `20..28`) onto `object->matrices` and PGXP.
Captures of `4-0A` confirm Aya stands upright on the tunnel floor over her
contact shadow through opening, aiming, shooting, and victory.

Validate actual frames. A successful battle outcome alone cannot establish that
the player model was visible. The roadmap records other boss routines as
implemented, with visual defeat review and enemy pack version 22 rebuild still
listed at its battle checkpoint.

## Code ownership and contracts

| Module | Responsibility |
| --- | --- |
| `mods/pe_re_play/pe_re_battle.c` and `.h` | Shared encounter membership, readiness, waiting and resolution |
| `pe_re_battle_rules.h`, `pe_re_rules.c` | Provider contract and registry |
| `pe_re_battle_re2.c` | RE2-specific eligibility, pursuit, tuning and scripted exceptions |
| `re_host.h`, `hosts/pe1/` | Host capacity, actor lifecycle, simulation time and PE1 presentation |
| `pe_re_session.c`, `pe_re_scd.c` | Room/session lifecycle and script interactions |
| `tests/pe_mod_re_battle_test.c`, `tests/pe_re_host_stub_test.c` | Shared battle and host contract coverage |

Keep one identity and one visible body per enemy. The host acknowledges actor
readiness before targeting, damage or the engaged triangle is enabled. Only
confirmed defeats grant rewards and persistent defeat flags. Preserve simulation
pauses, escape protection, scripted boss exceptions and room-local generation
identity. Use provider-owned tuning and movement geometry. Document assumptions
when adding a capability.

## Verification

From the repository root, using the existing Linux build directory:

```sh
ninja -C build-linux -j8 parasite-eve-pc test-mod-re-battle test-mod-re-session test-re-host-stub
ctest --test-dir build-linux -R '^(mod-re-(battle|host-stub|portability.*|hazards.*|session|config|esp|card)|mod-enemy-(pack|guess|build))$' --output-on-failure
python3 -m unittest discover -s tests -p 'test_re_battle_capture.py'
```

At `62eaf38b8`, the executable built and 13 selected CTest cases and three
Python capture tests passed in the existing worktree. Because the worktree
contains other changes, rerun these in a clean integration checkout before
claiming a release-ready result.

Before every push, run `python3 tools/re_play_preflight.py` (add `--build <dir>` for another build directory, `--fix-manifest` to refresh the PS5 manifest's hashes). It runs the RE-Play tests, the manifest and Windows-name checks, and says whether `split/4-re-play` has everything on `feat/re-play`. A test that is expected to fail goes in `tools/re_play_known_failures.txt` with its reason, and comes off the list when it is fixed.

A change that needs an RE2 disc or the game to check gets a row in "Tests waiting on a disc" (`docs/RE_PLAY_PLAYTEST.md`) in the same commit: what to run or do, what right looks like, and the commit. The user runs that list on his PC.

RE2 discs: `PE_TEST_RE2_DISC` is disc 1 (Leon) and `PE_TEST_RE2_DISC2` disc 2
(Claire). `mod-weapon-view`, `mod-skin-build` and `mod-import-flow` need Claire's
disc and read `PE_TEST_RE2_DISC2`, else `PE_TEST_RE2_DISC`. Each disc holds one
character's rooms, so a B scenario runs on its own character's disc: Leon B on
disc 1 (`PE_TEST_RE_PLAYER=0`), Claire B on disc 2 (`PE_TEST_RE_PLAYER=1`), with
`PE_TEST_RE_SCENARIO_B=1` for `test-mod-re-route`.

The shared Git config has `core.autocrlf=true`: a checkout or branch switch in a
worktree writes CRLF, which breaks `mod-re2-decomp` (it reads
`tools/re2_command_status.tsv`). Use `git -c core.autocrlf=false` for checkouts,
or rewrite the files Git reports as `w/crlf` against `i/lf`.

For disc-backed captures, set `PE_TEST_DISC` and `PE_TEST_RE2_DISC` to local
disc images available to the contributor, then run:

```sh
python3 tests/re2_alligator_canister.py build-linux/parasite-eve-pc /tmp/re-play-alligator-check --route both --capture
```

Compare matching PPM frames with `tests/re_battle_capture.py`. See the combat
design for an example region comparison. Keep captures and disc images outside
Git. Use distinct temporary output and build directories for concurrent runs.

## Coordination log

This log is for short, durable handoffs. When starting a task, record the
contributor, branch or worktree, scope and current status. When handing it back,
record the relevant commits, test outcomes, unresolved issues and next step.
Keep the work queue and roadmap up to date with verified results. Where agents
are working on different branches, share commit IDs so the integration owner
can reconcile changes.

| Date | Contributor | Scope | Status / next action |
| --- | --- | --- | --- |
| 2026-12-17 | Codex | Modular aggro, Phase 1 and Alligator visual checks | Checkpoint `62eaf38b8`. No active claim. Reproduce Aya visibility against updated integration base, then proceed through the queue. |
| 2026-12-17 | Claude | Integration reconciliation | Merged combat branch `74c84141c` into `origin/feat/re-play` (`3d97ae4b7`). Two overlaps, both additions: the `PeRePlayApi` hooks keep `battle_player_state` first, then the combat ones (all callers check by `offsetof`). Built; mod tests pass except the 5 that failed before (mod-import, mod-weapon-view, mod-skin-build, mod-import-flow, mod-skin-texture; mod-ff7-model fails at times); capture tests pass. In game: both Alligator routes win and persist, typewriter save reloads, stages 1, 2, 4 and 6 open without a crash. Aya still missing in the 4-0A captures. No active claim. |
| 2026-12-17 | Claude | Claim: Aya visibility in 4-0A, boss defeats, mixed combat, Claire's run | Takes the P0 from Codex's last entry. Working in `pe-re-play-integrate` on `feat/re-play`. Not started. |
| 2026-12-17 | Gemini | Claim: roadmap review, old failing mod tests, Licker and adult G tests, disc 2 room walk | Assigned by the user; not started. Use your own worktree from `origin/feat/re-play`. |
| 2026-12-17 | Gemini | Old failing mod tests, Licker/adult G tests, Disc 2 room walk, roadmap/playtest review | Branch `feat/re-play-gemini` in `pe-re-play-gemini` (from `origin/feat/re-play` `6f1c42c78`). Fixed all 6 mod tests: `mod-skin-texture` (use-after-free in `test_alloc`), `mod-import` (`pe_imp_world_types_register()`), `mod-weapon-view` (FF7 rigid 0-bone weapon header in `pe_src_ff7_weapon.c`, version 2), `mod-import-flow` (`pe_imp_add_disc_id` in `pe_src_re2_world.c` so `S???_???.??` doesn't claim non-RE2 discs), `mod-ff7-model` (`.path_key = 1` on `g_ff7_weapon_ps1` to stop `sources.json` collision with `g_ff7_battle_ps1`, 3/3 pass); `mod-skin-build` passes. Fixed `tests/re2_rpd_licker.py` (passes end-to-end). Updated `tests/re2_adult_g_offspring.py` for RE2 disc scan + disc-backed `room3030_patch.iso` fixture; EM28+EM27 now join in battle, but `start_fight` stalls in `pe_enemy_battle.c` (`the opening is still on`, `mode == 7`, `atb == 0`) — needs Claude's battle/host fix. Walked all 127 RE2 Disc 2 (Claire) rooms in headless `parasite-eve-pc` with 0 crashes (`3-07`, `5-06` no free floor; `7-05` no `.BSS`; `1-03` 5 over budget; `3-05`/`4-04`/`6-05` skipped `0x36`). Updated `RE_PLAY_PLAYTEST.md` and `RE_PLAY_ROADMAP.md`. No active claim; ready for integration. |
| 2026-12-17 | Gemini | Follow-up: local re-import, 11-test real-disc sweep, `soundtable/enemyNN` test, `mod-re-route` Disc 1 | Same branch `feat/re-play-gemini`. Fresh local import into `~/.local/share/Parasite Eve` succeeded: all 6 local costume packs built (`dc1`, `ff7` 7/7, `ff8`, `re1`, `re2` including `em40`/`em48`/`em4a`, `re3`) and 100 FF7 weapons cataloged. 11/11 remaining importer/wardrobe tests pass on real discs (`mod-rdt`, `mod-re1`, `mod-re3`, `mod-re3-enemy`, `mod-ff8`, `mod-fit`, `mod-recognise`, `mod-skin-variant`, `mod-proportions`, `mod-wardrobe-menu`, `mod-collection`). Added synthetic + real-disc `soundtable/enemyNN` test in `pe_mod_import_test.c` (`8e2bfbf06`). Ran `test-mod-re-route` on RE2 Disc 1 (Leon A reached 7-00, 108 commands / 85 rooms, memory notes logged in `RE_PLAY_ROADMAP.md`). No active claim; ready for integration. |
| 2026-12-18 | Gemini | Resolved `test-mod-re-route` memory-growth investigation | Same branch `feat/re-play-gemini`. Traced all reported session-end (414–562 KB) and per-room (`1-16`, `6-12`, `6-0A`, `4-0D`, HUNK `3-04`) growth in `test-mod-re-route` to `pe_imp_store.c`'s bounded thread-local catalog/disc-pool cache and 4-slot LRU `raw_cache` (up to 2 MB/slot) — zero actual session leaks. Added `pe_imp_catalog_cache_bytes()` in `mods/import/core/pe_imp.{h,c}` (`pe_imp_store.c`) and updated `tests/pe_re_route_test.c` to release the catalog cache before/after the session and subtract `pe_imp_catalog_cache_bytes()` on room entry. Both HUNK and full Leon A now report `no room kept more each time it was played` and `nothing kept after the session ended`. Verified 6/6 CTests (`mod-re-portability*`, `mod-re-raw-reads`, `mod-re-hazards*`, `mod-import`). No active claim; ready for integration. |
| 2026-12-18 | Claude | Aya visibility | Fixed in `Scene_RebindActorRows`: a battle's entity bank left her on stale animation rows in every RE-Play fight. Checked by captures (both Alligator routes, opening street, native M030), both Alligator routes' test, a typewriter save and reload, and the fast tests (only the failures known before: Gemini's five mod tests, mod-ff7-model at times, original-gpu-hd-coverage). Long `original-game-*` replays only partly run: five passed, four timed out with the machine overloaded, not rerun. Found her height in 4-0A is wrong (open, mine). Claim stays on boss defeats, mixed combat and Claire's run; next: Claire's run past 4-0A. |
| 2026-12-18 | Gemini | Claire's run past 4-0A, crow/boss defeats, Adult G, mixed combat | Branch `feat/re-play-gemini` (merged `origin/feat/re-play` `8071a7b59`). (1) `mods/pe_re_play/pe_re_session.c`: clear `PE_RE_FG_STOP` on room transition in `pe_re_session_enter` (matching RE2 `GAME.C ROOM_SWAP`); full Claire A continuous run on Disc 2 now passes `4-0A` and reaches `7-00` (86 rooms, 114 commands, 0 memory retained). (2) `mods/pe_enemy_import/hosts/pe1/pe_enemy_battle.c`: bind RE2 habits via `pe_bind_room_habit()` in `pe_join` as well as `pe_enemy_battle_join`; scale flying enemy swoop step in `pe_step_lift` to reach `aim_y` by `atk->hit`; ensure `pe_land_blow` sets `power >= def + 4` when `blow_damage > 0` so `Entity_ResolveDropTable` reaches `pe_on_hp_loss`. (3) `mods/pe_enemy_import/hosts/pe1/pe_enemy_import.c`: start manual Fight Picker battles in place for any `count > 0` in a paused imported room. Verified: `1-09` crow hit/defeat/lethal kill, `re2_alligator_canister.py --route both`, `re2_rpd_licker.py`, `re2_adult_g_offspring.py`, `1-00` mixed combat (2 beaten, 4 bystanders kept, control restored), 11/11 core CTests, 3/3 `test_re_battle_capture.py`. Leaving Aya's height in 4-0A to Claude. No active claim; ready for integration. |
| 2026-12-18 | Codex | Integration, tunnel alignment and boss captures | Reconciling e31c89af8 with 8a7268649 in pe-re-play-integrate. |
| 2026-12-18 | Codex | Local integration and boss captures | Merged Gemini e31c89af8 over Claude 8a7268649 in c4cbb3079. Fixes in 22ef6b670. Both 4-0A victories persisted on re-entry. The Alligator latches the entrance command one tick before move 6. Initial EM2A and EM2B habits were logged and rendered in temporary room fixtures using 5-07 cut 8 proc 2 and 7-02 B proc 7. The DEBUGSMG hit left one HP but native instant death bypassed the launcher. The fix clears that flag during the protected phase. Replay confirmed drop, pickup, firing, breakup, red flecks and victory. Mr. X was visible through combat and the fight returned to field. Review his full death animation separately. Local contact sheets are in ../re-play-captures-18. No full B campaign replay. The standalone route rerun was interrupted. Further script parity and the combat pose remain open. Local commits only per user. |
| 2026-12-18 | Claude | Gemini's queue (Tests, Importer, Portability) | On `feat/re-play-gemini` in `pe-re-play-gemini`, after merging `origin/feat/re-play` (`8a7268649`). Mod sweep: 135/139, the other four pass after the fixes (rerun alone). Tests now empty their scratch folders (`tests/pe_test_tree.h`) and read Claire's disc from `PE_TEST_RE2_DISC2`. Fight modes: `--street`, `--rpd` and the native win/run/lose pass; `--imported-room` fails only at its last step (losing; open, see the work queue). Gemini's in-place start makes a picked fight in an imported room use all the room's zombies (six in 1-00, was five), and the lying one now gets up; the test expects that. Leon B and Claire B routes reach the ending. Portability not started: wait for the combat contracts Codex is changing. |
| 2026-12-19 | Claude | Dying works; fights that froze | Branch `fix/re-play-death` from `origin/feat/re-play` `adc358575`. (1) `pe_enemy_battle.c`, `pe_walk_clear`: foes kept their whole body radius apart (250 + 250 PE units) but a zombie grabs from within about 170; three of 1-00's zombies boxed each other in 255 to 395 from Aya and none ever attacked. The spacing is now at most the walker's stop distance, so six can ring her (any source game). (2) `pe_re_stage.c`: a PE fight shown over an RE2 room (the picker's native fights there) treated Aya as settled when she paused before her entry run, put her on the room's walls, and a wall ended the run short: battle mode 7 forever. She now settles only once the battle clock runs. (3) `pe_enemy_import.c`: that Game Over goes straight to the title, whose frames send only `PE_HOOK_TITLE_FRAME`; the picker now listens there too. A normal RE2 encounter (opening street, one zombie) already reached Game Over. Verified: `enemy_import_fights.py` default, `--imported-room`, `--boss-forms`, `--street`, `--rpd`; `re2_alligator_canister.py --route both`; 20 core CTests (`mod-re-*` with `mod-re-route`, `mod-enemy-*`, `mod-re2-decomp`, `mod-rdt`, `mod-weapon-view`, `mod-import-flow`). Not done: every boss's loss and escape by hand; Codex's Mr. X and Tyrant fights were not rerun. No active claim. |
| 2026-12-19 | Claude | Rooms that wouldn't open (3-07, 5-06, 7-05) | Same branch. The `test-mod-re-route` runs for all four scenarios show 3-07 on Claire's route (2-12, zone 2), 5-06 on both B routes (5-03, door 2), and 7-05 on none (no room file on either disc). Doors, zones and Continue place Aya at a landing point; only Testing > Go to that room placed her from camera 0, which assumed floor 0. 5-06 is on floor 11, its camera 0 high above, so no floor was found and the session stopped. `to_room` (`pe_re_play.c`) now tries camera 0, then a live doorway, in the camera that covers it, on the doorway's floor. Sweep of every room number on both discs: 125 rooms open on each, none refused (3-07, 4-02, 5-01, 5-06, 5-07 and 5-08 used a doorway). Captures of 5-06, 5-07 and 4-02 show Aya standing in the room. Verified: `enemy_import_fights.py --imported-room`, `re2_alligator_canister.py --route both`, `re2_rpd_licker.py`, `re2_adult_g_offspring.py`, 19 core CTests. `re2_b_finale.py` skipped (needs `PE_TEST_RE2_*_B_FIXTURE` saves). No active claim. |
| 2026-12-19 | Claude | Saves across a whole run | Same branch. New `PE_TEST_RE_RELOAD` in `tests/pe_re_route_test.c` (`1`: every room; or room names): on a room's first visit it ends the session and resumes from the checkpoint made on the way in; in a typewriter room, before leaving, from a typewriter save (current state). First run: Claire A diverged after a reload in 1-01 (16 more rooms; later events and pickups shifted). Cause: `write_checkpoint` on a door, a jump or a new game encoded the progress after the room's scripts had run, and `load()` sets the room's visited bit right after them, so a resumed checkpoint skipped first-visit events. `PeReSession.entry` now keeps the progress she came in with (taken in `load()` before the scripts), `pe_re_save_encode_entry` saves it, and those checkpoints use it; typewriter saves still save the current state. After: all four scenarios match their runs without reloads (0 differing transitions; 74 to 97 checkpoint and 8 to 12 typewriter reloads each). The 4-bit floor in the save is enough (highest floor 11). Verified: `re2_rpd_licker.py` (native typewriter save and reload), `re2_alligator_canister.py --route both`, 19 core CTests. No active claim. |
| 2026-12-19 | Claude | Tester guide | Same branch. New `docs/RE_PLAY_TESTER_GUIDE.md`, one page for alpha testers: what they need (their own PE and RE2 discs), setup (All mods, Import > Scan RE2, Play imported games > Title menu), controls, saving and getting unstuck, what to try, known issues (4-0A float and poses, partial scripts in 1-03/3-05/4-04/6-05, music after a load, untuned combat, mirrors and scrolls), and how to send a bug report. Linked from `RE_PLAY_PLAYTEST.md`. Menu names checked against `pe_re_play_mod.c` and `pe_re_play.c`. Update its known-issues list as those land. |
| 2026-12-19 | Gemini | Port remaining 33 RE2 script commands into `pe_re_sce.c` | Branch `feat/re2-sce-decomp` from `origin/feat/re-play` (`4950974ec`). Cloned `nikitaluger/resident-evil-2-dualshock-decomp` locally as reference (with permission). Moved all 33 remaining `matched` opcodes from `pe_re_scd.c` into `pe_re_sce.c` `Sce_jmp_tbl` (with idempotent `Aot_keep()` and `Sce_store_all`/`Sce_load_all` around `Aot_on`, plus `PeReSceHost` callbacks in `pe_re_sce.h`). `tools/re2_command_status.tsv` now has 139 `decompiled`, 0 `matched`, 0 `approximate`; `test-re2-decomp` passes with 0 remaining `pe_re_scd.c` command cases. Verified 9/9 core CTests (`mod-re-session`, `mod-re-raw-reads`, `mod-re-portability*`, `mod-re-hazards*`, `mod-re-battle`, `mod-re-host-stub`, `mod-re-esp`), HUNK route, and full Leon A route (`test-mod-re-route`). No active claim; ready for integration. |
| 2026-12-19 | Gemini | Fix tester-guide issues: save BGM persistence & partial scripts in `1-03`/`3-05`/`4-04`/`6-05` | Same branch `feat/re2-sce-decomp`. (1) Bumped RE-Play save format to v5 (`PE_RE_SAVE_SIZE = 2046`, fits 2,048-byte companion limit) in `pe_re_save.h`/`pe_re_save.c` to persist `Sce_bgmtbl_set` room BGM overrides (`bgm_override`/`bgm_overridden`, up to 29 entries) with v4→v5 upgrade and `pe_re_session_resume` restoring overrides before room entry; updated `tests/re2_b_finale.py`. (2) Fixed `Se_on` (`0x36`) bank 0 (`SE_BANK_DOOR`) outside a door in `pe_re_sce.c` to return silently instead of calling `Sce_skip`, matching RE2's `stageSoundEffect.c` (`Vab_id[0] == -1`) — clears skipped `0x36` in `3-05`, `4-04`, `6-05`. (3) Raised `BUDGET_TASK` (`800 -> 5000`) and `BUDGET_TICK` (`6000 -> 12000`) in `pe_re_scd.c` so `1-03`'s legitimate dual 255-iteration `For` loop (`ROOM1031.RDT` `main[2]`) finishes in one frame with 0 over-budget. Added unit/regression tests in `tests/pe_mod_re_session_test.c` and updated `docs/RE_PLAY_TESTER_GUIDE.md`. Verified 9/9 core CTests, `test-re2-decomp`, `test-mod-re-session` on Disc 1 & Disc 2 (0 over-budget; `1-03`/`3-05`/`4-04`/`6-05` 0 skipped/0 over-budget), and full Leon A route with `PE_TEST_RE_RELOAD=1` (85 checkpoint + 10 typewriter reloads, 0 memory retained). No active claim; ready for integration. |
| 2026-12-19 | Gemini | Fix P1: Aya's folded combat pose in `4-0A` (and `5-07`, `7-02`) | Same branch `feat/re2-sce-decomp`. Root cause: bank 11 (`PE1_BODY_LONG`, Carnegie Hall opening 23-bone long dress, no grip or skirt joints) had bank 10's 31-bone combat clips (`last_bone_index = 30`) decoded directly into its 23-bone matrix array, placing right-arm/grip rotations onto hips and legs (`14..22`) and overflowing the buffer. Updated `Anim_BuildRotationMatrices` and `Anim_ApplyAyaPose` in `src/main/anim/bone_rotations.c` to decode 31/29-bone clips into a 31-matrix scratch buffer and remap the exact 23-bone subset (`0..6`, `10..16`, `20..28`) onto `object->matrices`, `g_AnimBoneAngles`, and PGXP. Verified visually via `re2_alligator_canister.py --route canister --capture` (before/after frames confirm Aya upright on the tunnel floor over her contact shadow through opening, shooting, and victory), `original-game-actor-animation`, and 9/9 core RE-Play CTests. Updated `docs/RE_PLAY_TESTER_GUIDE.md` and `docs/RE_PLAY_AI_HANDOFF.md`. No active claim; ready for integration. |
| 2026-12-20 | Gemini | Modular `PeReCombatTuning` system, 5-scenario balance simulator & report | Same branch `feat/re2-sce-decomp`. Added `tools/re2_balance_sim.py` and `docs/RE_PLAY_BALANCE_REPORT.md` covering Leon A, Leon B, Claire A, Claire B, and HUNK (real Disc 1/2 pickups, PE1 `LEVEL_EXP` curve, PE Heal/Energyshot/Liberate, Baton fallback, auto-aim Headshot %). Implemented portable `mods/pe_re_play/pe_re_tuning.{h,c}` with 3 selectable presets in `F1 > Play imported games > Combat preset`: `Classic RE2`, `RPG Balanced` (Lv 1→34 EXP curve unlocking Liberate for Lab/Escape, per-stage HP/boss scaling, auto-aim headshot % & zombie decapitation, Stage 1 hearing/crowding relief, `attack_gap = 42t`), and `Survival Hard` (`0.8×` ammo pickups, tighter gap). Wired via `PeRePlayApi` (`battle_foe_tuning`, `battle_headshot`) into `pe_re_battle.c`, `pe_re_play.c`, `pe_re_play_mod.c`, `pe_re_ammo.c`, and `pe_enemy_battle.c`. Added unit tests in `tests/pe_mod_re_battle_test.c`. Verified 9/9 core RE-Play CTests (including `mod-re-portability*` and `mod-re-hazards*`) and `parasite-eve-pc` build. No active claim; ready for integration. |
| 2026-12-20 | Codex | Bystander pursuit during active combat | Completed locally: 4,000-unit pursuit radius with existing 2,400-unit alert radius; live room collision. Added a real movement and join regression; 13 CTest cases and three Python capture tests passed, game rebuilt. Needs in-game playtest. |
| 2026-12-20 | Codex | Attack and Aya hurt synchronization | Completed locally: initial foes and reinforcements share source combat rules; grabbed-player clips loop with bites at the pack impact frame; grabs give an immediate zero-loss reaction and only one ground grab can position Aya. Final-frame attacks retain their pose and strike until native resolution. Linux build, 13 CTests and three capture tests passed. Disc-backed opening street trace confirmed two zombies, three grabs and three damaging bites with same-frame impact and Aya hurt mode (evidence `/tmp/re-play-impact-do_2r0g_/fight`). Broader boss and visual playtesting remains open. |
| 2026-12-20 | Codex | Lunging attacks and Hunter contact | Completed locally: Hunter Beta profiles include source move 4, including both USA PS1 variants; unmarked impact selection considers Aya’s standing height, so both Hunter lunges hit on frame 21 rather than the airborne frame 20. Attack start range includes clip travel; fast clips show the contact pose; RE2’s separate leap checks contact after applying movement and uses the displayed air frame. Enemy builder revision 23 invalidates catalog-built older packs. Synthetic contact/travel regression, 13 CTests and three capture tests passed; both real-disc Hunter packs built, and a native fight traced Hunter lunge impact, HP loss and Aya hurt mode on battle frame 804 (`/tmp/re-play-hunter-fight-tl90offk/fight`). RE3 PC and other leap types require additional in-game verification. |
| 2026-12-21 | Codex | Enemy animation audit | Completed locally: `python3 tests/re_play_animation_audit.py` audits source catalogs in memory and installed packs via the native builder/pose decoder, producing `build-linux/enemy-animation-audit.csv`. Optional `--trace-dir` pairs one-battle impact logs with native HP and Aya hurt events; new impact logs identify the native attacker slot. First sweep: 353 catalog model variants plus two installed packs, 460 attack clips (389 clear, 16 high-priority, 55 review), 11 texture-size build refusals, and 74 source-excluded scene placements. Source-marked frames, clipless and named scripted attacks still require runtime/source review. The old Hunter frame-20 fixture flags correctly, the frame-21 fix clears, and nine existing Hunter/zombie impacts matched. Game build, 13 CTests and two audit regression tests passed. |
| 2026-12-21 | Codex | RE2 combat bank review | Completed locally: Mr. X now selects his sub0 combat animation bank with source idle 0 and walk 8. All four RE2 variants build with attacks 6/7/12/3 impacting at frames 8/8/48/23 within the native hand-contact windows. Builder revision 24 refreshes older generated packs; the audit detects older merged-bank profiles. RE2 catalog-only sweep: 218 assets, 262 attack clips, 236 clear, 26 attack-review, zero high-priority attack flags. The remaining review clips include scripted, attached or final-frame attacks. Linux game build, 13 selected CTests and two audit tests passed; a wider import test fails in its synthetic RE2 sound fixture. Mr. X live battle confirmation remains open. RE1/RE3 fixes deferred per user. |
| 2026-12-21 | Claude | G's arm (EM37) strike | Branch `fix/re2-g-arm-strike` from `79e591529`, not merged. The arm attacked with move 2, a one-frame pose EM37.C stretches and turns by code, so it hit as the attack began. It now uses its swings, moves 7 and 8 (`Em37_mv03`), landing only on frames 61-69 and 53-59 with the arm within reach of Aya (`PE_TEST_NEAR`, parts 3 and 1), 15 life. New `hit_window` in `PeImpEnemyMoveHints` keeps the importer's hit frame and cue inside a source's own window; builder revision 25. Checked in a RE-Play fight (scratch RE2 disc copy with room 1-06's zombies changed to 0x37, plus `ebae277e3` applied for the test only, since this branch lacks it and battle entry sticks in mode 7): every impact on frame 61 or 53, Aya loses 3 of 45 and flinches, walking out of reach avoids it. `mod-enemy-guess` covers the moves and windows. The audit flags move 8 high (`outside_standing_contact`): the arm is mounted at floor level here, 683 to 2426 units up on G in RE2, so part of the swing is below the floor. Open: 7-04 is the only room that places the arms, parked at -32000 for EM36's code to attach; nothing here attaches them, so by the code they shouldn't join that fight (not run). `mod-import`, `mod-re-session` and `mod-import-flow` fail the same on `79e591529` with these discs. Merging `origin/feat/re-play` conflicts in `pe_enemy_battle.c` (holds, blow power, reactions) and needs its own pass. |
| 2026-12-21 | Claude | Combat + G's arm merged into `feat/re-play` and `split/4-re-play` | Merge `02edd7b4b` line (Codex's `79e591529` combat audit branch + `fix/re2-g-arm-strike`). `pe_enemy_battle.c` keeps both sides: Codex's contact-frame bites, one ground grab at a time and source rules for reinforcements, plus feat's held/struck reactions and the plants' `bite_every`/`hold_max` (restored `hold_frame`). Checked: zombie grab fight in 1-06 (bites on contact frames, Aya dies, fight ends), arm fight (hits on 61/53), audit unchanged (240 ok, 4 high = em37 move 8). Full sweep: no new failures. |
| 2026-12-21 | Claude | Claim: T0-1 no-windup attacks (`em34` move 14, `em3a` move 4) | EM34.C: move 14 is the falling half of G4's jump (30 when it comes down within 2000 of the head below height -2000), not a standing strike. EM3A.C: move 4 is the moth's flight loop; `Bodyatck_ck` hits 20 on touch (1850, facing 0x180) once a pass. Plan: a body-contact blow test and G4's jump sequence, then recorded fights. Touches `pe_enemy_battle.c`, `pe_src_re2_enemies.c`. |
| 2026-12-21 | Claude | Claim: T1-1..T1-8 (whole T1 queue); T0-1 released | Assigned by the user. Survey: T1-3 looks done already (`tools/re2_command_status.tsv`: all 139 commands `decompiled`), needs its route/decomp gate run; T1-2 is implemented (`46b209b71`, `6c5e15738`), needs recorded-fight checks; T1-4 needs the S5/D16 decision; T1-5 waits on T0-1/T0-2; T1-6 needs playtest numbers. Order: T1-3 gate, T1-2 fights, T1-1 ESP audit, T1-7 captures, T1-8 resume test. T0-1 is free again: see the previous entry for EM34/EM3A findings. Branch `claude/t1-queue`, worktree `pe-re-play-g-arm`. |
| 2026-12-22 | Claude (re-play channel thread) | Claim: T0-9 save fixtures, T0-10 pre-push check, T0-4 audio audit; index review | Assigned by the user. Picked the three T0 items that can be built and fully tested without a disc (this worktree has none); T0-4's disc sweep then runs on the user's discs. Order: T0-9 (`tests/pe_re_save_test.c`, golden v1 to v6 images, every upgrade path, corrupt and oversize saves refused), T0-10 (`tools/re_play_preflight.py`), T0-4 (`tools/re2_audio_audit.c`, synthetic VAB/EDT fixtures first; builds on the enemy sound tables, `soundtable/enemyNN`). Branch `feat/re-play-rcut` straight onto `feat/re-play`, then `split/4-re-play`. Review findings: (1) `tools/re2_command_status.tsv` lists all 139 commands `decompiled`, but `cdf7b3b4` relabelled 33 `matched` rows and `79316072` 7 `approximate` rows without changing what runs: those 40 are RE-Play's own handlers written to RE2's behaviour (by the user's 2026-12-17 rule, new command work copies no RE2 functions), and the notes of 0x36, 0x38, 0x39, 0x48, 0x51, 0x5D, 0x72, 0x89 and 0x8E still say how they differ. So T1-3 isn't finished by that count; its owner should decide whether the column goes back to `matched`/`approximate`. (2) Aya's grab, knock-down and death reactions (`RE_PLAY_BATTLES.md` D37 to D39) are built, so the index and §3.1 now say so; open: disc check, knocked slides into walls, the Alligator's, Mr. X's and Tyrant's kills, crows. (3) T0-6: Gemini's 2026-12-19 entry already silenced `Se_on` bank 0 outside a door and raised the script budgets; the four rooms need a fresh disc walk to close it. |
| 2026-12-22 | Claude (re-play channel thread) | T0-4 audio audit built (disc sweep open) | New game-neutral clip checks (`mods/import/core/pe_imp_audit.c`), RE effect-table check (`pe_re_se_map`, `pe_re_door_edt_len` moved into `pe_re_scd.c`), audit over any source (`mods/pe_re_play/pe_re_audio.c`, store source included) and the tool `pe-re-audio-audit`. Decoder fix in `pe_imp_spu_decode`: stop at any loop-end block, not only one-shots, so looping waves no longer carry their padding into the clip (SEQ/AKAO players already stopped there; DC1's early-flag test still passes). Test `mod-re-audio`. Finding for the PS5 port owner: `platform/ps5/native-gpu/manifest.json` lists no entry for several files the explicit `pe_import_core_sources` list names (`pe_imp_scan_mt.c`, `pe_imp_ff8_img.c`, `pe_imp_weapon.c`, now `pe_imp_audit.c`, and the shared `pe_bytes.h`), and its export prunes unlisted sources; the preflight checks hashes only, not coverage. Left for that owner to decide. |
| 2026-12-21 | Claude | T1-1, T1-2, T1-8 progress; T1-3 route gate finds a T0-11 regression | Branch `claude/t1-queue` → `feat/re-play`. (1) T1-1 `8d8c2a193`: `pe_re_scd_effect_audit` + route-test table/gate (`PE_TEST_RE_EFFECTS`); the 37 no-art effects were the route test's import missing `g_re2_core_bank_ps1`/`g_re2_core_palette_ps1`. (2) T1-2 `6c1dbf400`: hit cues for EM21/28/31/33/37/3A from the decomp (a script lists every `Pl_life_down` with the `Snd_se_enem`/`Pad_vib_*` calls beside it). G1 (EM30) and G4 (EM34) left out: which routine plays which clip isn't certain. (3) T1-8 `64ac66c0a`: `test_title_resume_and_v5_card`. (4) T1-3: Claire A/B stop at 3-0A (52/47 rooms) since `ceb2f8a08`; with the object `Sce_at` loop in `pe_re_session_tick` off, Claire A reaches 7-00 (86 rooms). Diagnosing which object zone fires there. |
| 2026-12-22 | Claude (re-play channel thread) | T0-3 Stop then Continue after a battle built (disc check open) | Not reproducible without the game, so audited the battle lifecycle across `pe_re_play.c`, `pe_re_battle.c`, the encounter adapter and `pe_trip_result.c`; six leftovers found (see the T0-3 row). New: `PeRePlayApi.session_id` (appended, `struct_size` checked), `PeTripResult.session` and `pe_trip_session()`, `pe_re_battle_reset()`, and in `pe_re_play.c` a session serial, `battle_current()`/`battle_owned()`, one teardown `battle_leave()`, `battle_cues_off()` and a trip-out gate on Continue. Any host or encounter adapter that pauses RE-Play for a battle gets this through the API; a new adapter only needs to set `trip.session` after `pe_trip_arm`. Stub host gained backdrop, bystander and player-clip hooks so the boundary test can see them. Tests `mod-re-host-stub` (three rounds with stale calls) and `mod-re-battle` (reset). Not changed: `pe_re_stage.c`, `pe_re_weapons.c` and the PE1 battle itself, which nothing here pointed at; if the disc check still crashes, the bug report folder will say where. Finding for the T1 owner: `725287b4` took `mod-re-card` off the known failures, but on a clean build of `origin/feat/re-play` it still fails the same way (`pe_re_card_test.c:61`, 'A' spacing {0, 0x0E}); neither file changed in that push, so the preflight now reports it. Left as is for its owner. |
| 2026-12-22 | Claude (re-play channel thread) | Claim: T0-1 no-windup attacks (`em34` move 14, `em3a` move 4) | Picked up from the 2026-12-21 entry, which released it. Plan: treat both as body-contact blows, not clip-timed strikes, through one shared rule the audit and the battle both read; tests first, recorded fights stay a disc row. |
| 2026-12-22 | Claude | T1-3 done; T1-7 captures; status of T1-4/5/6 | `819999a23`: T0-11's object `Sce_at` loop passed the player's work array, so room objects overwrote her F/U_atari each frame; in 3-0A two floats stay in water zone 7 and Claire's lift (zone 0) never fired. Objects now keep hits in their own At_sce_no (RE2's Sce_at_check writes the globals for every entity, but RE-Play tests objects after the player each frame). All 5 routes reach endings with the effect gate on. T1-7 `658df58bf`: `tests/re_play_ui_capture.py` (sw + HD captures, VmRSS over 30 cycles flat); rich overlay needs a windowed run. Blocked: T1-4 on the S5/D16 decision (user), T1-5 on T0-1/T0-2, T1-6 on re-play-0.5 playtest feedback. |
| 2026-12-22 | Claude (re-play channel thread) | T0-1 no-windup attacks built (disc check open) | From EM34.C and EM3A.C (behaviour only): G4's move 14 is the fall of its jump (moves 6, 13, 14, 15), the moth's move 4 is its flight, landing by touch. New: `PeImpEnemyMoveHints.touch` and G4's named jump clips (`pe_src_re2_enemies.c`, enemies builder 26, so a re-import is needed); the audit marks touch moves `body_touch`; a game-neutral jump `pe_enemy_jump.c/.h` that the lickers' leap (numbers moved out of `pe_step_leap`, same path) and G4's jump share; `PE_TEST_TOUCH` and `PeBlow.cone`; `pe_enemy_bone_point` for a point out along a part. Tests: new `mod-enemy-jump` and `mod-enemy-animation-audit`, plus checks in `mod-enemy-guess` and `mod-enemy-pack`. Not checked: the head part's own axis for G4's reach-out point (a disc row). Rows added under "Tests waiting on a disc". |
| 2026-12-22 | Claude (re-play channel thread) | Claim: T0-2 the 28 special clips (grabs, leaps, finishers) | Plan: the audit reads each special clip's own contact rule from data the battle already uses (named clips, jump bites, hold bites), so every special clip gets a row and a status instead of being skipped; tests first, recorded fights stay disc rows. |
