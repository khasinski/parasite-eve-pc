# RE-Play shared AI handoff

Living coordination document for anyone working on RE-Play, including Codex,
Claude, Gemini and future contributors. Read this at the start of a session.
Update the relevant sections when a task changes hands or reaches a verified
checkpoint. The repository is the source of truth.

Last updated 2026-12-20.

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
| Last observed integration tip | `3d97ae4b7` |
| Remote repository | https://github.com/sirebacon/parasite-eve-pc |
| Integration worktree observed locally | `/mnt/Data/Recomp Games/Parasite Eve Project/pe-re-play-integrate` |

The local integration reference already contains the earlier fight-joining merge
(`4776dd7bc`) and enemy defeat merge (`729d05e93`). At this checkpoint the
combat branch and integration reference diverge by 9 and 15 commits. Check the
latest ancestry before choosing a base or integrating. Upstream changes include
player holds, knockdowns, camera and held weapon rendering, sound and saves.

The combat worktree has numerous pre-existing edits, including save, session,
render and script files, plus untracked build directories. Their authorship is
unverified. Preserve them and stage only your own changes. Coordinate any shared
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

| Priority | Task | Acceptance |
| --- | --- | --- |
| P0 | Integration reconciliation | Establish latest shared baseline, review overlapping changes and retest after integration. Preserve concurrent work. |
| P0 | Aya visibility in room 4-0A | Player model visible in the opening fight, during movement and on return to field. Verify camera and foreground depth. |
| P1 | Alligator, crows, Mr. X and Tyrant defeat review | Check ordinary and scripted defeat paths, lethal attacks on Aya, animation, effects, rewards, persistent flags, camera and input restoration. |
| P1 | Mixed combat and victory | Verify bystanders remain present, markers match membership, no duplicate bodies or attacks from nonparticipants, and victory pauses movement until control returns. |
| P1 | Combat tuning and crowding | Check route around a desk, locked doors, floor separation, full actor capacity, first attack windup, attack spacing, escape and recovery. |
| P1 | Complete playtest coverage | Leon reached the ending. Claire needs a continuous run past 4-0A. Review the current roadmap's unchecked lines and record evidence. |
| P2 | Multi-game portability | Expand provider/host contracts and fixtures as real integration needs arise. Keep game IDs, room numbers, coordinate conversions and script exceptions in their owning adapters. |

## Open renderer investigation

On the local combat branch, sampled headless captures of the Alligator tunnel
show the enemy and battle HUD but Aya is missing. The standard battle reaches
victory. The model header exists and draw count is one. Clearing visibility
flags, disabling foreground masks and explicitly refreshing the fixed-camera
player transform did not restore her. The sampled battle flags were 0x82
(normal transform update enabled). Temporary probes were removed and the
executable rebuilt.

First reproduce on the intended integration baseline, which has newer camera
and held weapon changes. Trace projected player vertices, depth and triangle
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
| 2026-12-20 | Codex | Bystander pursuit during active combat | Completed locally: 4,000-unit pursuit radius with existing 2,400-unit alert radius; live room collision. Added a real movement and join regression; 13 CTest cases and three Python capture tests passed, game rebuilt. Needs in-game playtest. |
| 2026-12-20 | Codex | Attack and Aya hurt synchronization | Completed locally: initial foes and reinforcements share source combat rules; grabbed-player clips loop with bites at the pack impact frame; grabs give an immediate zero-loss reaction and only one ground grab can position Aya. Final-frame attacks retain their pose and strike until native resolution. Linux build, 13 CTests and three capture tests passed. Disc-backed opening street trace confirmed two zombies, three grabs and three damaging bites with same-frame impact and Aya hurt mode (evidence `/tmp/re-play-impact-do_2r0g_/fight`). Broader boss and visual playtesting remains open. |
| 2026-12-20 | Codex | Lunging attacks and Hunter contact | Completed locally: Hunter Beta profiles include source move 4, including both USA PS1 variants; unmarked impact selection considers Aya’s standing height, so both Hunter lunges hit on frame 21 rather than the airborne frame 20. Attack start range includes clip travel; fast clips show the contact pose; RE2’s separate leap checks contact after applying movement and uses the displayed air frame. Enemy builder revision 23 invalidates catalog-built older packs. Synthetic contact/travel regression, 13 CTests and three capture tests passed; both real-disc Hunter packs built, and a native fight traced Hunter lunge impact, HP loss and Aya hurt mode on battle frame 804 (`/tmp/re-play-hunter-fight-tl90offk/fight`). RE3 PC and other leap types require additional in-game verification. |
| 2026-12-21 | Codex | Enemy animation audit | Completed locally: `python3 tests/re_play_animation_audit.py` audits source catalogs in memory and installed packs via the native builder/pose decoder, producing `build-linux/enemy-animation-audit.csv`. Optional `--trace-dir` pairs one-battle impact logs with native HP and Aya hurt events; new impact logs identify the native attacker slot. First sweep: 353 catalog model variants plus two installed packs, 460 attack clips (389 clear, 16 high-priority, 55 review), 11 texture-size build refusals, and 74 source-excluded scene placements. Source-marked frames, clipless and named scripted attacks still require runtime/source review. The old Hunter frame-20 fixture flags correctly, the frame-21 fix clears, and nine existing Hunter/zombie impacts matched. Game build, 13 CTests and two audit regression tests passed. |
| 2026-12-21 | Codex | RE2 combat bank review | Completed locally: Mr. X now selects his sub0 combat animation bank with source idle 0 and walk 8. All four RE2 variants build with attacks 6/7/12/3 impacting at frames 8/8/48/23 within the native hand-contact windows. Builder revision 24 refreshes older generated packs; the audit detects older merged-bank profiles. RE2 catalog-only sweep: 218 assets, 262 attack clips, 236 clear, 26 attack-review, zero high-priority attack flags. The remaining review clips include scripted, attached or final-frame attacks. Linux game build, 13 selected CTests and two audit tests passed; a wider import test fails in its synthetic RE2 sound fixture. Mr. X live battle confirmation remains open. RE1/RE3 fixes deferred per user. |
| 2026-12-21 | Claude | G's arm (EM37) strike | Branch `fix/re2-g-arm-strike` from `79e591529`, not merged. The arm attacked with move 2, a one-frame pose EM37.C stretches and turns by code, so it hit as the attack began. It now uses its swings, moves 7 and 8 (`Em37_mv03`), landing only on frames 61-69 and 53-59 with the arm within reach of Aya (`PE_TEST_NEAR`, parts 3 and 1), 15 life. New `hit_window` in `PeImpEnemyMoveHints` keeps the importer's hit frame and cue inside a source's own window; builder revision 25. Checked in a RE-Play fight (scratch RE2 disc copy with room 1-06's zombies changed to 0x37, plus `ebae277e3` applied for the test only, since this branch lacks it and battle entry sticks in mode 7): every impact on frame 61 or 53, Aya loses 3 of 45 and flinches, walking out of reach avoids it. `mod-enemy-guess` covers the moves and windows. The audit flags move 8 high (`outside_standing_contact`): the arm is mounted at floor level here, 683 to 2426 units up on G in RE2, so part of the swing is below the floor. Open: 7-04 is the only room that places the arms, parked at -32000 for EM36's code to attach; nothing here attaches them, so by the code they shouldn't join that fight (not run). `mod-import`, `mod-re-session` and `mod-import-flow` fail the same on `79e591529` with these discs. Merging `origin/feat/re-play` conflicts in `pe_enemy_battle.c` (holds, blow power, reactions) and needs its own pass. |
