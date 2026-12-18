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
| Done | Aya visibility in RE-Play fights | Claude | Fixed (see Renderer findings). |
| P1 | Aya's height in 4-0A | Claude | She stands on the tunnel floor in the Alligator fight, not 1800 above it. |
| P1 | Alligator, crows, Mr. X and Tyrant defeat review | Claude | Check ordinary and scripted defeat paths, lethal attacks on Aya, animation, effects, rewards, persistent flags, camera and input restoration. Known: the crow in 1-09 never attacks ("no floor found"). |
| P1 | Mixed combat and victory | Claude | Verify bystanders remain present, markers match membership, no duplicate bodies or attacks from nonparticipants, and victory pauses movement until control returns. |
| P1 | Combat tuning and crowding | User, by hand | Check route around a desk, locked doors, floor separation, full actor capacity, first attack windup, attack spacing, escape and recovery. Agents can check the numbers; the feel is the user's call. |
| P1 | Claire's continuous run past 4-0A | Claude | Leon reached the ending. Claire's scripted route stops in 4-0A; likely tied to the Aya work. |
| P1 | Roadmap and playtest review | Gemini | Check the roadmap's and playtest checklist's unchecked lines against the code; mark what is done, with evidence. Docs only. |
| P1 | Old failing mod tests | Gemini | mod-import, mod-weapon-view, mod-skin-build, mod-import-flow and mod-skin-texture fail on `origin/feat/re-play` and before it. Importer and wardrobe code only. |
| P1 | Licker and adult G tests | Gemini | `tests/re2_rpd_licker.py` and the adult G test start without scanning the RE2 disc first, so they fail. Fix in `tests/` only; the Licker's opening scene may also need more frames. |
| P1 | Room walk on RE2 disc 2 | Gemini | Every room opens on disc 2 without a crash (disc 1 is done). No code changes. If Gemini can't run the game with the discs, hand it back to Claude. |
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

**Open: Aya floats in 4-0A.** The event before the Alligator puts her at height
-1800 (`pos_set`, floor 1), and the room's collision agrees (floor 0 is a wall
there). In battle camera 2 she and the Alligator are both drawn at -1800, but
the tunnel floor in that picture looks like height 0: she stands in the air,
most visibly after walking towards the camera. Check how RE2 draws Leon at that
height in this room before changing anything.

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
| 2026-12-18 | Claude | Aya visibility | Fixed in `Scene_RebindActorRows`: a battle's entity bank left her on stale animation rows in every RE-Play fight. Checked by captures (both Alligator routes, opening street, native M030), both Alligator routes' test, a typewriter save and reload, and the fast tests (only the failures known before: Gemini's five mod tests, mod-ff7-model at times, original-gpu-hd-coverage). Long `original-game-*` replays only partly run: five passed, four timed out with the machine overloaded, not rerun. Found her height in 4-0A is wrong (open, mine). Claim stays on boss defeats, mixed combat and Claire's run; next: Claire's run past 4-0A. |
