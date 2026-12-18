# RE-Play shared AI handoff

Living coordination document for anyone working on RE-Play, including Codex,
Claude, Gemini and future contributors. Read this at the start of a session.
Update the relevant sections when a task changes hands or reaches a verified
checkpoint. The repository is the source of truth.

Last updated 2026-12-17.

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
| Last observed integration tip | the merge of `74c84141c` into `3d97ae4b7` (see the log) |
| Remote repository | https://github.com/sirebacon/parasite-eve-pc |
| Integration worktree observed locally | `/mnt/Data/Recomp Games/Parasite Eve Project/pe-re-play-integrate` |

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
| P0 | Aya visibility in room 4-0A | Claude | Player model visible in the opening fight, during movement and on return to field. Verify camera and foreground depth. |
| P1 | Alligator, crows, Mr. X and Tyrant defeat review | Claude | Check ordinary and scripted defeat paths, lethal attacks on Aya, animation, effects, rewards, persistent flags, camera and input restoration. Known: the crow in 1-09 never attacks ("no floor found"). |
| P1 | Mixed combat and victory | Claude | Verify bystanders remain present, markers match membership, no duplicate bodies or attacks from nonparticipants, and victory pauses movement until control returns. |
| P1 | Combat tuning and crowding | User, by hand | Check route around a desk, locked doors, floor separation, full actor capacity, first attack windup, attack spacing, escape and recovery. Agents can check the numbers; the feel is the user's call. |
| P1 | Claire's continuous run past 4-0A | Claude | Leon reached the ending. Claire's scripted route stops in 4-0A; likely tied to the Aya work. |
| Done | Roadmap and playtest review | Gemini | Checked `RE_PLAY_ROADMAP.md` and `RE_PLAY_PLAYTEST.md` against code and disc runs; ticked verified disc-backed store lines and updated command-status / S5 notes (visual/feel lines kept open for human playtest). |
| Done | Old failing mod tests | Gemini | All 6 pass (`mod-import`, `mod-weapon-view`, `mod-skin-build`, `mod-import-flow`, `mod-skin-texture`, and `mod-ff7-model` 3× in a row). Importer, wardrobe test, and FF7/RE2 reader fixes only. |
| Partial | Licker and adult G tests | Gemini → Claude | `tests/re2_rpd_licker.py` fixed and passes end-to-end. `tests/re2_adult_g_offspring.py` updated for disc scan + disc-backed `room3030_patch.iso` fixture, reaches battle with EM28+EM27 joining, but stalls in `pe_enemy_battle.c` (`the opening is still on`, `g_BattleModeState == 7`, `player.atb == 0`) — handed to Claude's battle area. |
| Done | Room walk on RE2 disc 2 | Gemini | Walked all 127 Claire rooms across stages 1–7 in headless `parasite-eve-pc`: 0 crashes (`3-07`, `5-06` refused cleanly for no free floor in camera 0; `7-05` has no `.BSS` on disc). Noted 4 rooms with skipped/over-budget scripts (`1-03`, `3-05`, `4-04`, `6-05`). |
| P2 | Multi-game portability | Gemini, later | Expand provider/host contracts and fixtures as real integration needs arise. Keep game IDs, room numbers, coordinate conversions and script exceptions in their owning adapters. Start after the combat work settles. |

Claude works in `mods/pe_re_play/` (battle, host, stage) and the renderer; Gemini in `tests/`, `mods/import/`,
the wardrobe mods and `docs/`. Anyone who needs a file from the other's area says so in the log first.

## Open renderer investigation

On the local combat branch, sampled headless captures of the Alligator tunnel
show the enemy and battle HUD but Aya is missing. The standard battle reaches
victory. The model header exists and draw count is one. Clearing visibility
flags, disabling foreground masks and explicitly refreshing the fixed-camera
player transform did not restore her. The sampled battle flags were 0x82
(normal transform update enabled). Temporary probes were removed and the
executable rebuilt.

Reproduced after the integration merge, which has the newer camera and held
weapon changes: the opening, defeat and result frames of both routes still show
no Aya. Trace projected player vertices, depth and triangle
submission through the actor renderer if the problem persists. Useful entry
points are `src/main/entity/frame_update.c`, `src/main/render/object.c` and
`mods/pe_re_play/hosts/pe1/pe_re_stage.c`. Validate actual frames. A successful
battle outcome alone cannot establish that the player model was visible.

Both Alligator outcome paths have passed headless tests in earlier work. The
roadmap records other boss routines as implemented, with visual defeat review
and enemy pack version 22 rebuild still listed at its battle checkpoint.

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
