# Save System Rollout Plan

Status: plan, nothing started. Written 2026-12-08 against:
- `feat/re-play` at `3fce46be7`;
- khasinski's `main` at `539d6ae4e`;
- khasinski's `parasite-eve-psyz` at `f286f7e`.

All fetched 2026-12-08.

This plan says which repository and branch each piece of the save work lands on, in what order,
and why. It doesn't repeat the design or the byte layouts. It cites them:

- **[MULTI_GAME_SAVES.md](MULTI_GAME_SAVES.md)**, cited as **MGS** with a section number (for
  example MGS 5.2). It holds the design, the stages, and the risk IDs in MGS 12.
- **[SAVE_FORMATS.md](SAVE_FORMATS.md)**, cited as **SF** with a part and section (for example
  SF A5). It holds the byte formats, reader rules and findings.

---

## 0. Facts this plan rests on

| Fact | Consequence |
|---|---|
| In this checkout, **`origin` and `mine` both point at `sirebacon/parasite-eve-pc`**, and khasinski's repository is **`upstream`**. | This plan says `upstream/main` for khasinski's `main`, the branch that requests and older notes call "`origin/main`". Every upstream PR branch is cut from `upstream/main`. |
| `upstream/main` (`539d6ae4e`) is fully merged into `feat/re-play`, which is 293 commits ahead. | Upstream fixes flow down by a plain merge, with no rebase. |
| `mine/main` is 495 commits behind `upstream/main`. | `mine/main` is not a base for anything. Don't cut branches from it. |
| `feat/re-play` already changes 5 save-area files that upstream doesn't have (157 lines added, 48 removed), and adds a sixth, `pe_extension_section.h`. | The ABI has already drifted. This plan closes the drift first (PR U0). |
| Those changes are: `pe_extension_peek` and the split of `pe_extension_section.h`; `PE_HOOK_SAVE_INVENTORY`, `PE_HOOK_AMMO_POOL` and the title hooks in `include/pe_hooks.h`; and the RE2 load path in `save_flow.c`. | Without U0 they keep causing conflicts. |
| A companion commit deletes the previous generation's file (`pe_extension_store.c`, `remove(s_previous_file)`), while slot history keeps only the card block (SF A10). | **Restoring a slot from history today restores a card whose companion is gone.** This is a real bug that users can hit now (MGS I4). It is what U2 fixes. |
| `save_flow.c` calls `CardHistory_KeepFile` and ignores its result. | It publishes even when no backup was made (MGS W8). |
| `pe_file_io.h` and `pe_extension_store.c` use ANSI file calls (`fopen`, A functions) on UTF-8 paths. | Saving can break when the Windows user name has accents or non-Latin letters (MGS W1-W3). |
| The RE-Play checkpoint is written with `fopen("wb")` in place (`pe_re_play.c`, `write_checkpoint`). | A crash mid-write loses it (MGS R4). It's fork-only code. |
| PE uses **`khasinski/parasite-eve-psyz`** as the submodule `third_party/psyz`. The PE2 port (`khasinski/parasite-eve-ii-pc`) uses it too. | A change there reaches two games. Section 1.4 decides what may go there. |
| PE1's `main` and `feat/re-play` both pin psyz `42bda90`. PE2 pins `9358a45`, a commit that isn't on psyz's `main`. psyz's `main` is 28 commits ahead of PE1's pin (18 without merges) (GPU, CD reads, the preview hooks from PR #46). | The two games already run different psyz commits. A psyz bump is its own PR in each game, never part of a save PR. |
| psyz's Windows file layer already converts paths to UTF-16, adds `\\?\`, and opens with `_SH_DENYNO` (`plat_win.c`, `file_path_utf16`, `psyz_open`). | **MGS W1–W3 aren't in psyz.** They are in PE's own `pe_file_io.h` and in the `fopen` calls in `pe_extension_store.c`, including the `fopen` in `pe_mod_save_publish`. U3 stays in PE. |
| psyz maps `bu00:` and `bu10:` to folders through PE's callback (`Psyz_AdjustPathCB(Host_CardPath)` in `main.c`), cuts file names to the card-name length (`truncate_filename`), and serves the original game's card reads, listing and erase. The card **write** is PE's own (`save_flow.c`, a temp file through SDL, then `pe_mod_save_publish`). | Every save-plan PR changes code on PE's side of that callback. No PR in Tiers 1–3 needs a psyz change. |

**Corrections already applied to both docs (verified 2026-12-08):**
- The file is `re_play_checkpoint.bin`, not `re_play_last.bin`: 8 places in MGS, plus SF D1.
- The export writes RAW `.mcd` only: MGS 5.9, SF A11 and SF D2.
- Upstream PRs branch off upstream's `main`: MGS 6.

**Partner audit folded in (2026-12-08, `SAVE_SYSTEM_AUDIT.md`; verdicts in MGS 12.1):**
- The companion stays `PEEX` 1. Its limits are raised as constants (SF B0), so U8 and U9 no longer
  add `PEEX` 2 or extlink v2; both move to Tier 4.
- RE-Play gets its own `.pesave` game saves first, with no shared-host change (MGS Stage 3-min):
  new PR R5. R2 becomes a fallback.
- New Tier 1 PRs: U12 (registration results must be checked) and U13 (warn before loading an old
  quick save with no mod data).
- U1, U2, U3 and U4 grow: "Save anyway?" override, quarantine of corrupt history copies, the UTF-8
  code page manifest, and a 100 ms retry cap on the game thread.
- Not adopted, because the code disproves them: RE2-6 (the ribbon is spent only on commit) and
  SV-9 (clashing ids are refused).

---

## 1. Repository and branch topology

### 1.1 Roles

| Ref | Role | Who writes it |
|---|---|---|
| `upstream/main` (khasinski) | The source of truth for the shared mod host and the save ABI. | khasinski merges PRs. |
| `mine/save/<topic>` | Short-lived PR branches, **cut from `upstream/main`**, one per PR in Tiers 1–2. Pushed to `mine`; the PR targets `upstream`. | Us. Deleted after merge. |
| `mine/feat/re-play` | RE-Play's integration branch. It takes in upstream by merge, and adds only RE-Play code. | Us. |
| `mine/fix/re-play-<topic>` | Short-lived fork-only fixes, cut from `feat/re-play`, fast-forwarded back. | Us. |
| `mine/main` | Stale, and not used by this plan. Refresh it from `upstream/main` only if a later PR needs it. | — |

### 1.2 File ownership

| Area | Owner | Rule |
|---|---|---|
| `mods/host/pe_save*`, `pe_extension_*`, `pe_checkpoint_game.c`, `pe_recovery_snapshot.c`, `pe_inventory_api.c`, `pe_file_io.h` | **Upstream** | Changed only through an upstream PR branch. |
| `src/main/memcard/*`, `include/pe1/card_*.h` | **Upstream** | Same. |
| `include/pe_hooks.h` | **Upstream** | New hooks are appended, and existing IDs never move. |
| `save-editor/*` | **Upstream** | Same. Never touch `feat/rust-debug-tools` (Codex's branch). |
| `docs/SAVE_FORMATS.md` | **Upstream** (from U6) | Fork changes go upstream first. |
| `mods/pe_re_play/*`, `mods/host/re_host*.{c,h}`, `hosts/pe1/*` | **`feat/re-play`** | Never sent in an upstream save PR. |
| `docs/MULTI_GAME_SAVES.md`, `docs/SAVE_ROLLOUT_PLAN.md` | **`feat/re-play`** | Only a short excerpt goes upstream, in the pitch (2.3). |

### 1.3 Flow and cadence

```text
upstream/main ──► mine/save/<topic> ──PR──► upstream/main ──merge──► mine/feat/re-play
                                     │
                                     └──merge the PR branch early──► mine/feat/re-play
                                        (only when RE-Play needs it before upstream merges)
```

- **After each upstream merge** of a save PR, merge `upstream/main` into `feat/re-play` within a
  day. Do it weekly anyway.
- **Early use of an unmerged PR:** merge the PR **branch** (never cherry-pick it), so the same
  commits arrive again later with no conflict. Note it in the merge message.
- **If upstream changes the PR in review**, merge the updated branch again. If upstream rejects
  it, revert the merge on `feat/re-play` (2.4, rule 6).

### 1.4 The third repository: `parasite-eve-psyz`

| Ref | Role |
|---|---|
| `khasinski/parasite-eve-psyz` `main` | The PS1 SDK replacement (PsyZ, from Xeeynamo/psyz) shared by PE1 and PE2: file I/O, `libcard`, path mapping, GPU, audio. |
| `third_party/psyz` in each game | A pinned commit. PE1 pins `42bda90`; PE2 pins `9358a45`. |

**Policy for the save rollout:**

1. **Nothing in this plan changes psyz.** Card names, folders, history, companions, formats and the
   publish step are all on PE's side of `Psyz_AdjustPathCB` and `save_flow.c`. If a PR seems to
   need a psyz change, the design is wrong first: look for a hook on PE's side.
2. **If a psyz change is ever needed**, it is game-neutral (no Parasite Eve names; `PE_PS5` blocks
   already exist and are not to be extended). It sits behind a feature macro, as
   `PSYZ_HAS_PREVIEW_GPU_HOOKS` does. It goes as its own PR to `khasinski/parasite-eve-psyz`, cut
   from psyz `main`, and must build and run in **both** PE1 and PE2 before merge. Each game then
   bumps its pin in its own PR.
3. **Never bump the psyz pin on `feat/re-play`.** The pin moves only when upstream PE moves it, and
   `feat/re-play` takes the new pin by merging `upstream/main`. A pin that differs between
   `feat/re-play` and `upstream/main` is drift (5.2 rule 8).
4. **Don't stack a pin bump into a save PR.** A save PR that also bumps psyz would bring in 18
   unrelated GPU and CD commits. Reviewers couldn't separate them, and a revert would undo
   both.

---

## 2. Phase 0: alignment gate (before the first code PR)

### 2.1 Checklist

| # | Step | Where | Done when |
|---|---|---|---|
| 0.1 | Confirm the corrections in section 0 | Both docs | `grep re_play_last docs/` finds only SF D1's note; MGS 5.9 says RAW only. **Done.** |
| 0.2 | Fetch `upstream` and psyz; record the base commits and both games' psyz pins | — | Recorded in section 0. |
| 0.3 | Reproduce the history-restore bug on a build of `upstream/main`: save twice, restore the older history copy, load it | Local | The load refuses or starts mods from defaults. Write down the exact symptom; it goes in U2's PR text. |
| 0.4 | Check whether MGS I1 (a stale companion binding after a restore) is reachable on `upstream/main` (quick load, title load) or only through RE-Play | Local | U5 is either kept upstream or moved to Tier 3. |
| 0.5 | Commit both docs and this plan to `feat/re-play` | `mine/feat/re-play` | One docs commit; no code. |
| 0.6 | Prepare the upstream docs PR (U6): SF Part A (without A8, which is RE-Play's), Part C, and Part D's findings 3–5 and 7–8 | `mine/save/formats-spec` | Built from `upstream/main`; the A8 references are dropped. |
| 0.7 | Pitch to khasinski (2.3) as an issue, linking U6's draft | upstream issue | Posted only when you say so. |
| 0.8 | **Gate:** khasinski answers, or a week passes with no objection to Tier 1 | — | Tier 1 code PRs open. Tier 2 waits for an explicit yes on the direction. |
| 0.9 | Record the current test baseline on `upstream/main` and `feat/re-play`: which save tests fail today (audit ST-2, ST-4) | Local, before the first code PR | A list in U6's PR text, so no PR is blamed for an old failure. |

Tier 1 bug fixes don't need the pitch accepted: they change no format. Tier 2 does.

### 2.2 What gets committed where

| Doc | `feat/re-play` | Upstream |
|---|---|---|
| `SAVE_FORMATS.md` | Whole file (0.5) | U6: Parts A (without A8), C, and D (3–5, 7–8). Part B only after the pitch is accepted, as a separate PR. |
| `MULTI_GAME_SAVES.md` | Whole file (0.5) | Not as a file. The pitch quotes MGS 2 (principles) and MGS 6 Stages 0a–0c. |
| `SAVE_ROLLOUT_PLAN.md` | Whole file (0.5) | Never. |

### 2.3 The pitch (one issue, short)

**Title:** "Save safety fixes now, then lifting companion limits in small steps"

1. **Real bugs, small PRs, no format change.**
   - Restoring from slot history loses mod data (0.3's symptom).
   - A failed history copy still overwrites the save.
   - Non-ASCII Windows paths break saving.

   About seven PRs of tens to a couple of hundred lines each.
2. **A written format spec.** SF Part A documents what `main` writes today, byte by byte, with
   test files that the C code and the save editor both pass. No behaviour change.
3. **Then the limits, in steps that never strand a save:**
   - read first (one release), write after (MGS 6, Stages 0a and 0b);
   - the compatibility matrix in MGS 6 shows that no build ever damages a save.

   The ask: does this direction fit before any code is written?
4. **What is not proposed now:** a save service, a ledger, per-game save files in the shared host,
   or multi-host abstractions. These are listed as later, driven by need.

Plain wording, no RE-Play detail beyond "a mod that needs more than 2 KB per section".

---

## 3. Phased PR roadmap

The tiers in order: risk lowest first, upstream acceptance easiest first, and relief to
`feat/re-play` largest first within each tier.

### Tier 1: bug fixes and durability (no format change)

| PR | Repo / base | Title |
|---|---|---|
| **U0** | upstream / `upstream/main` | Upstream the fork's save-area hooks (closes the ABI drift) |
| **U1** | upstream / `upstream/main` | Don't publish a card save when its history copy failed |
| **U2** | upstream / `upstream/main` | Slot history keeps the companion; Restore brings it back |
| **U3** | upstream / `upstream/main` | Unicode (W) file calls and sharing flags on save paths |
| **U4** | upstream / `upstream/main` | Retry transient write errors; POSIX folder fsync |
| **U5** | upstream or Tier 3 (decided by 0.4) | Rebind the companion and crash snapshots on every restore |
| **R1** | fork / `feat/re-play` | `re_play_checkpoint.bin` through temp-and-replace; warn before another game's checkpoint is overwritten |
| **U12** | upstream / `upstream/main` | Registration results must be checked (`PE_NODISCARD`); fix the 8 `(void)` callers; loud dropped tail records |
| **U13** | upstream / `upstream/main` | Warn "no mod data" before loading an older quick save that has no companion |

U1–U4, U12, U13 and R1 can run in parallel. U0 goes first, because it removes the drift that the others
would otherwise conflict with.

### Tier 2: specification, read-ahead, limit relief (upstream, after the pitch)

| PR | Repo / base | Title |
|---|---|---|
| **U6** | upstream / `upstream/main` | `docs/SAVE_FORMATS.md` (Part A) and `tests/save-formats` fixtures |
| **U7** | upstream / `upstream/main` | `save-editor`: `pe-save inspect` and `check` on the U6 fixtures |
| **U8** | upstream / `upstream/main` | Read-ahead: raised `PEEX` 1 limits on the read side, every buffer sized to them, heap buffers (MGS Stage 0a, SF B0; writes nothing larger) |
| **U9** | upstream / `upstream/main` | Write side of the raised limits, `pe_host/content2`; catalog in both places (MGS Stage 0b; still `PEEX` 1) |
| **U10** | upstream / `upstream/main` | Free the tail (MGS Stage 0c), at least one release after U9 |

### Tier 3: RE-Play adoption (fork, after the Tier 2 pieces it needs)

| PR | Repo / base | Needs | Title |
|---|---|---|---|
| **R5** | fork / `feat/re-play` | R1 | "Stage 3-min": RE-Play's own `.pesave` game saves (`GAME_PROGRESS` plus `host_slot`, no HOST block), all 40 flag groups at real width; no shared-host change (MGS Stage 3-min) |
| **R2** | fork / `feat/re-play` | U9 merged upstream; only if R5 is dropped | Fallback: `PeReSaved` v4 in the companion, keeping flag groups 36–39 now that a section can exceed 2 KB |
| **R3** | fork / `feat/re-play` | U8 | Prototype `ReHost` snapshot, restore and validate (MGS Stage 2); go or no-go for R4 |
| **U11** | upstream / `upstream/main` | R3 = go | "Stage 1-lite": the `HOST_STATE` record kind and restore-and-rebind only (MGS principle 15); no ledger |
| **R4** | fork / `feat/re-play` | R5, R3, U11 | Embed HOST in R5's `.pesave` saves, and offer to move `PeReSaved` / `re_play_checkpoint.bin` progress (MGS Stage 3, 7.4) |

Order within Tier 3: R5 (needs only R1), then R3, U11, R4. R5 removes the 2 KB pressure on
`PeReSaved` without waiting for Tier 2.

### Tier 4: parked, each with the trigger that pulls it

| Capability | MGS / SF | Trigger |
|---|---|---|
| PS1-safe export (Stage P) | MGS 5.9, Stage P; SF B5; X1–X8 | A user asks to take a modded save to a PS1 or emulator, **and** one retail save from DuckStation confirms SF B5's all-zero tail. Exit gate: one export loads in DuckStation and on a real PS1 through a card writer. |
| Ledger and native-state stripping | MGS 3.8; F4, I4–I7, G5 | A reported broken save from an uninstalled mod's items, or a second mod adds items through `pe_host/content`. |
| Mod renames, `depends_on`, cycles, orphan pruning | MGS 3.9 | The first real mod rename or split, or a mod storing another mod's ids. |
| Cloud-sync conflict copies, Files On-Demand | MGS 5.4; W5, W10 | A report of a duplicated or cloud-only save. |
| Stage 4 tail relief (`pe_stacks`, `pe_ammo_types`, `pe_phone` to the companion) | MGS Stage 4 | The tail's 744 bytes are full again (`pe_save_register` returns -1 for a shipped mod). |
| Multi-host (PE2, RE hosts), `THUMB`, `PEHYB001` | MGS 4; SF A12 | A second host adapter exists in code. |
| Save service with policy caps and change-tracked crash snapshots | MGS Stage 1, 3.6; B1, F8 | Crash snapshots cost more than a frame, or a mod needs more than 64 KB. |
| Save I/O on a worker thread | MGS 5.2; audit SV-7 | A reported hitch on save, or U4's retries need more than 100 ms to clear real sharing violations. |
| `PEEX` 2 and extlink v2 | SF B1 (second magic), B3; audit RE2-2 | A companion needs a manifest, more than 255 sections, or more than 64 KB in one section. |

---

## 4. PR cards

Each card lists: base, scope, references, relief to `feat/re-play`, and exit criteria. "Tests"
means the existing CMake test targets plus new ones named in the card.

### U0: upstream the fork's save-area hooks
- **Base:** `upstream/main` → branch `save/host-hooks-sync`.
- **Scope:**
  - `pe_extension_section.h` split out of `pe_extension_store.h`;
  - `pe_extension_peek`;
  - `PE_HOOK_SAVE_INVENTORY` (appended to `include/pe_hooks.h`);
  - the hook call sites in `save_flow.c`.

  Not in scope: title hooks, `PE_HOOK_AMMO_POOL` and the RE2 load path. These are RE-Play's own,
  and are offered separately only if khasinski wants them.
- **References:** MGS 1.4; SF A5 (the peek reads `PEEX` 1 without staging).
- **Relief:** removes most of the drift in the 6 save-area files, so Tier 1–2 PRs merge into
  `feat/re-play` without conflicts.
- **Exit:**
  - `git diff upstream/main feat/re-play -- mods/host/pe_extension_* include/pe_hooks.h` shows only
    RE-Play's own hooks.
  - Existing save tests pass on both branches.

### U1: refuse to publish without a history copy
- **Base:** `upstream/main` → `save/history-required`.
- **Scope:**
  - `save_flow.c` checks `CardHistory_KeepFile`, which returns OK, NO_PREVIOUS, IDENTICAL, CORRUPT
    or FAILED;
  - NO_PREVIOUS (first save in a slot) and IDENTICAL count as success;
  - on FAILED, the temp file is kept and the player sees "couldn't keep a copy of your previous
    save" with **Save anyway?** (default No). No overwrites nothing (audit SV-4, DS-4).
- **References:** MGS 5.2 step 4; W8; audit SV-4, DS-4.
- **Relief:** none directly; protects every branch's users.
- **Exit:**
  - A test where the history folder can't be written leaves the old save byte-identical and shows
    the prompt; answering Yes publishes.
  - A first save into an empty slot never prompts. The normal path is unchanged.

### U2: history keeps the companion
- **Base:** `upstream/main` → `save/history-companion`. Needs 0.3's reproduction.
- **Scope:**
  - `CardHistory_KeepFile` also copies the `.pex` generation that the card's extlink names, beside
    the card copy;
  - `CardHistory_Restore` puts that generation back before the card;
  - PS5 keeps one copy;
  - a restore of a copy that has no companion follows MGS 3.8's rule (allowed only if the pool has
    no mod item ids);
  - **validate before keeping** (audit SV-5): the current save is checked (card CRC, `PEMC` tail)
    before it becomes a history copy. A corrupt one goes to `history/quarantine/` and never pushes
    a good copy out of the rotation (KeepFile returns CORRUPT).
- **References:** MGS 1.4, 1.5, 5.2 step 4, 7.1 rule 2, Stage 0a; SF A4, A5, A10, D9, D10; I4, F2,
  B5; audit SV-5.
- **Relief:** RE-Play progress lives in the companion (SF A8). Today a history restore silently
  loses it.
- **Exit:**
  - Save, save, restore the older copy, load: every companion section matches what was saved.
  - The history folder holds card and `.pex` pairs.
  - Pruning removes both together.
  - A corrupt current save lands in `history/quarantine/`, and the older good copies remain.

### U3: Unicode file calls
- **Base:** `upstream/main` → `save/unicode-paths`.
- **Scope:**
  - `pe_file_io.h`, the `fopen` calls in `pe_extension_store.c`, and the card store's writes convert
    UTF-8 to UTF-16 and use `CreateFileW` / `MoveFileExW`;
  - reads open with `FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE`;
  - `\\?\` only with W calls;
  - a stopgap that ships first in the same PR: the UTF-8 `activeCodePage` entry in the Windows
    application manifest, so any A call left over still gets UTF-8 (audit SV-6).
- **References:** MGS 5.1 (file calls); W1–W3; audit SV-6.
- **Not psyz:** psyz's Windows layer already converts to UTF-16 (`plat_win.c`). This PR copies its
  approach (`\\?\` for absolute paths, `\\?\UNC\` for network paths) into PE's `pe_file_io.h`, so
  both layers treat paths the same way.
- **Relief:** none specific; it fixes saving for any player with a non-ASCII profile path.
- **Exit:**
  - A test profile under a folder named with accented and CJK characters saves, loads and keeps
    history.
  - A save done while another handle reads the file succeeds.

### U4: retries and folder fsync
- **Base:** `upstream/main` → `save/write-retries`. Lands after U3 (same functions).
- **Scope:**
  - retry `ERROR_SHARING_VIOLATION` and `ERROR_LOCK_VIOLATION`, capped at **100 ms in all** while
    saving runs on the game thread (audit SV-7). The cap rises to about a second only once save I/O
    moves to a worker (Tier 4);
  - for a read-only target: clear the attribute once;
  - any other access-denied fails at once with the Controlled Folder Access message;
  - on POSIX, `fsync` the folder after `rename`.
- **References:** MGS 5.2 (retries, POSIX), Stage 0a; W4, W7, G1–G2; audit SV-7.
- **Relief:** none specific.
- **Exit:** tests inject each error code. Retried codes succeed after a simulated release; the
  others fail at once with their message.

### U5: rebind on every restore (only if 0.4 finds it upstream)
- **Base:** `upstream/main` → `save/restore-rebind`. If 0.4 shows it only through RE-Play, it
  moves into U11.
- **Scope:** every restore path resets the companion store's carry-forward buffer, path and
  generation from the loaded save. It also drops both crash room snapshots.
- **References:** MGS principle 15, 5.3 step 8; I1, I2.
- **Relief:** prerequisite for R4; avoids writing one save's mod data into another.
- **Exit:** a test loads save A, then quick-loads B, then saves. B's companion holds only B's
  sections.

### R1: atomic RE-Play checkpoint
- **Base:** `feat/re-play` → `fix/re-play-checkpoint-atomic`, fast-forwarded back.
- **Scope:**
  - `pe_re_play.c` `write_checkpoint` writes `re_play_checkpoint.bin.<pid>.tmp`, flushes, and
    replaces;
  - a warning before a checkpoint for one imported game replaces another game's.
- **References:** MGS 1.3, Stage 0a; SF A8; R4.
- **Exit:** killing the process during a write leaves the previous checkpoint loadable. The
  warning appears in the harness when switching games.

### U12: registration results must be checked
- **Base:** `upstream/main` → `save/checked-registration`.
- **Scope:**
  - a `PE_NODISCARD` attribute on `pe_save_register`, `pe_save_register_conditional`,
    `pe_extension_register`, `pe_extension_enable` and `pe_hook_add`;
  - fix the 8 callers that cast the result away: `pe_extension_store.c:116`,
    `pe_inventory_api.c:135`, `pe_profile_transactions.c:111`, `pe_shop_api.c:76-77`,
    `pe_ex_carryover.c:138-144`. Each either fails its mod's start-up loudly or logs and disables
    the feature;
  - a CI grep that fails on `(void)pe_`;
  - a tail record dropped on load (unknown id, bad size) is logged with its id, never silent
    (audit SV-10).
- **References:** MGS 1.2, Stage 0a; SF A3, C; audit SV-1, SV-10.
- **Relief:** later limit changes (U8, U9) can't fail silently in a caller.
- **Exit:** the build has no `(void)pe_` left. A test registers past a limit and sees the failure
  reach the mod's log.

### U13: warn before loading a quick save with no mod data
- **Base:** `upstream/main` → `save/quicksave-no-companion`.
- **Scope:** `pe_quicksave` loading a `PECP` 1 file whose companion part is empty, while mods with
  companion sections are enabled, asks "This quick save has no mod data. Mods start from defaults.
  Load anyway?" `PECP` 1 is unchanged (frozen).
- **References:** MGS 7.2 (quick saves row); SF A6; audit RE2-5.
- **Relief:** RE-Play progress is not silently reset by an old quick save.
- **Exit:** a fixture quick save without a companion prompts; one with a companion doesn't.

### U6: the format spec
- **Base:** `upstream/main` → `save/formats-spec`.
- **Scope:**
  - `docs/SAVE_FORMATS.md`: Parts A (without A8), C and D;
  - a generator for `tests/save-formats/` (known-good and known-bad files, each bad file labelled);
  - a C test that reads every fixture.

  No real saves, no game data.
- **References:** MGS 8.1; SF 0.1 (checksum check values), A1–A7, A9–A11, C.
- **Relief:** gives every later PR a reviewable contract, and lets RE-Play's tests share the
  fixtures.
- **Exit:**
  - The C test passes every fixture.
  - The checksum check values match: `0xCBF43926` for CRC-32, `0xD64E` for the card CRC-16.

### U7: save editor parity
- **Base:** `upstream/main` → `save/editor-inspect`. After U6.
- **Scope:** `save-editor` `pe-save inspect | check` for `PEMC` 1, `PEEX` 1 and `PECP` 1, run on
  U6's fixtures in CI.
- **References:** MGS Stage 0a (last bullet), 8.1 (shared meaning); SF C.
- **Exit:** the Rust and C readers agree on every fixture, both on the verdict and on the error.

### U8: read-ahead (Stage 0a)
- **Base:** `upstream/main` → `save/read-ahead`. After the pitch is accepted, and after U6 and U12.
- **Scope:** readers accept the raised `PEEX` 1 limits in SF B0 (1 MB file, 255 sections, 64 KB a
  section). Every buffer that holds a companion is sized to them:
  - the five arrays in `pe_extension_store.c`, moved to the heap;
  - `s_candidates`;
  - the `PECP` companion bounds;
  - `PE_RECOVERY_COMPANION_MAX` and the engine's crash snapshots (refuse, never truncate);
  - `save-editor/src/companion.rs`.

  **Writes nothing larger than today.** `PeExtensionSection2` and `PeReader` are added only if a
  section over 64 KB is ever needed (Tier 4). SF B0 lands in the same PR.
- **References:** MGS 3.7, Stage 0a, compatibility matrix; SF B0, A5, A6, A9; F8, R7, B7; audit
  RE2-2, SV-3.
- **Relief:** the first step towards sections over 2 KB. Builds from this point on can open saves
  that U9 builds write.
- **Exit:**
  - A fixture companion at each raised limit is read in C and Rust; one byte over is refused.
  - A today-sized `PEEX` 1 save round-trips byte for byte.
  - Matrix row "0a" passes.

### U9: write the new companion (Stage 0b)
- **Base:** `upstream/main` → `save/raised-limits`. Waits until U8 is in **both** release lines
  (MGS 6, release lines).
- **Scope:**
  - registration and the writer accept the raised limits (still `PEEX` 1, extlink 1);
  - `pe_host/content2` (SF B4) as a companion section, upgraded from `PEC1`;
  - `pe_economy.catalog` written to the tail and the companion under the tail-CRC rule;
  - the extlink stays conditional.
- **References:** MGS 3.8 (last bullet), Stage 0b; SF B0, B4; B6, RA, RC.
- **Relief:** no 2 KB section cap and no 16-section cap for any mod. With R5 in place this is no
  longer on RE-Play's critical path.
- **Exit:**
  - Matrix rows "0b" pass.
  - A pre-0a build refuses a larger companion loudly without damaging it, and locks a larger known
    section (SF B0).
  - The catalog survives a load in a 0a build.

### U10: free the tail (Stage 0c)
- **Base:** `upstream/main` → `save/free-tail`. At least one release after U9.
- **Scope:** the catalog is no longer written to the tail, and the extlink is unconditional.
- **References:** MGS Stage 0c; RA.
- **Exit:** matrix row "0c" passes, and the tail has free room for Tier 4's Stage 4.

### R5: RE-Play's own game saves (Stage 3-min)
- **Base:** `feat/re-play` → `feat/re-play-pesave`. Needs R1 only; no upstream PR.
- **Scope:** all in `mods/pe_re_play`:
  - the `.pesave` codec (SF B1, B2) inside the RE-Play module, MANIFEST and RECORDS blocks only;
  - `GAME_PROGRESS` records with all 40 flag groups at their real widths (audit RE2-1), plus the
    `host_slot` manifest key naming the PE card slot and companion generation;
  - `register_progress` as a front for `encode`/`decode` with a `max_size` (HA-1); a refused enable
    spends no ribbon and tells the player (HA-2); clear before apply on every load (HA-3);
  - switching games as a transaction with an abort path (DS-6);
  - slot rows that name the game, with a prompt before overwriting another game's slot (RE2-7);
  - `character` and `scenario_id` keys (RE2-9).
- **References:** MGS Stage 3-min, 3.7, 7.2, 7.4; SF B1, B2; audit DS-2, DS-6, HA-1–HA-3, RE2-1,
  RE2-7, RE2-9.
- **Relief:** RE-Play stops depending on the companion's 2 KB section cap, and R2 becomes a
  fallback.
- **Exit:**
  - The five RE2 endings route tests pass from `.pesave` saves.
  - Flag groups 36–39 survive a save and load.
  - A process killed mid-switch leaves the previous game loadable.
  - A pre-R5 build ignores the `.pesave` folder and its PE saves still load.

### R2: `PeReSaved` v4 (fallback, only if R5 is dropped)
- **Base:** `feat/re-play`, after U9 is merged upstream and `upstream/main` is merged into
  `feat/re-play`.
- **Scope:** keep flag groups 36–39 (ExData) in the companion. Groups 10–35 can stay cut at 128
  bits: no script uses the rest (2026-12-06 scanner; audit RE2-1 overstated this).
  `pe_re_save_upgrade` gains v3→v4.
- **References:** SF A8 (the 2 KB note); MGS 1.3; audit RE2-1.
- **Exit:** the five RE2 endings route tests still pass. A v3 save upgrades, and a v4 save
  round-trips.

### R3: `ReHost` prototype (Stage 2)
- **Base:** `feat/re-play` → `feat/re-host-snapshot`.
- **Scope:**
  - `ReHost.snapshot`, `restore`, `validate` and `compat` in `re_host_pe1.c`;
  - the typewriter waits for a free-field frame;
  - same-room reload.
- **References:** MGS 4.1, Stage 2, 10.2 (questions 2–4); R9–R10, I2.
- **Exit:**
  - A snapshot taken in an RE room, then restored, equals a real card load of the same state
    (byte compare of the native block outside the tail).
  - The pointer-field list (MGS 9.2) is complete.

  **No-go** means R4 falls back to keeping PE1's card slot and storing only `GAME_PROGRESS` (MGS
  Stage 2, last bullet).

### U11: Stage 1-lite
- **Base:** `upstream/main` → `save/host-state`. Only after R3 = go.
- **Scope:** the `HOST_STATE` record kind and restore-and-rebind for every restore path (absorbs
  U5 if it moved). Hook dispatch gets `GAME_ENTER` / `GAME_LEAVE`. **No ledger, no aliases.**
- **References:** MGS 3.4, principle 15, Stage 1 (bullets 2 and 6 only); I1, I3, F1.
- **Exit:** the U5 test, plus a `pe_host/*` record failing makes the whole HOST fail, never a
  defaulted record.

### R4: per-game saves for RE-Play (Stage 3)
- **Base:** `feat/re-play`, after R5, R3 = go and U11 merged.
- **Scope:**
  - R5's `.pesave` game saves gain an embedded HOST (a `PECP` 1 payload), replacing `host_slot`;
  - the slot list reads manifests;
  - per-run checkpoints;
  - the flows in MGS 5.7;
  - moving `PeReSaved` on load, offered to the player (MGS 7.4); `re_play_checkpoint.bin` is
    offered as a save, never renamed;
  - the original goes into history first.
- **References:** MGS 3.2, 3.7, 5.1, 5.3, 5.7, 7.2–7.5, Stage 3; SF B1, B2; F6, F7, I8, R11.
- **Exit:**
  - The tests in MGS 7.5 pass.
  - All five RE2 endings are reachable from saves made on this build.
  - A pre-R4 save upgrades once and is never changed in place.

---

## 5. Dependencies, conflict prevention, rollback

### 5.1 Graph

```text
Phase 0 ── 0.3, 0.4 reproductions ── 0.5 docs on feat/re-play ── 0.7 pitch
   │
   ├─ Tier 1 (no pitch needed) ─────────────────────────────────────────────┐
   │    U0 ──┬── U1                                                          │
   │         ├── U2                                                          │
   │         ├── U3 ── U4                                                    │
   │         ├── U5 (or into U11)                                            │
   │         ├── U12                                                         │
   │         └── U13                                                         │
   │    R1 (fork, any time) ── R5 (fork, Stage 3-min)                        │
   │                                                                          ▼
   ├─ Tier 2 (after the pitch) ── U6 ──┬── U7                     merge upstream/main
   │                         U12 ──────┴── U8 ═release═► U9 ═release═► U10  into feat/re-play
   │                                                     │                   after each merge
   └─ Tier 3 ── R5 ── R3 (needs U8) ── go? ── U11 ── R4  └── R2 (only if R5 is dropped)
```

`═release═►` means the step waits for a release in both release lines (upstream builds and
`re-play-X.Y`).

**Parallel tracks:**
- U1, U2, U3, U12, U13, R1 and then R5 can run at the same time.
- U6 and U7 can run while Tier 1 is in review.
- R3 can start as soon as U8 is merged or merged early.

### 5.2 Rules

1. **No host save edits on `feat/re-play`.** A change to a file in 1.2's upstream rows starts as an
   upstream PR branch. If RE-Play can't wait, merge that branch (never cherry-pick).
2. **One topic per PR branch.** Don't stack upstream PRs on each other's branches unless the card
   says "after". Rebase a waiting PR onto the new `upstream/main` only when it actually conflicts.
3. **`feat/re-play` writes nothing upstream can't read** (MGS RC). Until U8 is in an upstream
   release, the `re-play` line writes companions within today's limits only, even if it has merged
   U9's branch early. R5's `.pesave` files are RE-Play's own and live in their own folder, so
   upstream builds never open them. Ship U9's write path in `re-play` builds only after upstream ships U8.
4. **The spec moves with the code.** A PR that changes a format changes `docs/SAVE_FORMATS.md` and
   its fixtures in the same PR (SF preamble).
5. **Read before write, always.** Every new format reaches readers one release before any writer
   (MGS 7.1, Stage 0a/0b split). No PR may both introduce and write a format.
6. **Rollback is a revert, never a data migration.**
   - Tier 1 PRs change no format, so a revert is safe.
   - U8 reads only, so a revert is safe.
   - U9 and later: a revert leaves saves that the U8 reader still opens (MGS compatibility matrix).
     Never revert U8 after U9 has shipped.
   - On `feat/re-play`, an early-merged branch that upstream rejects is reverted with
     `git revert -m 1 <merge>`.
7. **Originals are never changed in place.** Any upgrade path first copies the original into history
   (MGS 7.1 rule 2), and U2 makes that copy include the companion.
8. **Hold the drift down.** Before opening each upstream PR, and after each merge into
   `feat/re-play`, run:
   ```text
   git diff --stat upstream/main feat/re-play -- mods/host/pe_save* mods/host/pe_extension_* \
       mods/host/pe_checkpoint_game.c mods/host/pe_file_io.h include/pe_hooks.h src/main/memcard
   ```
   After U0, the only lines allowed in that diff are RE-Play's title hooks, the ammo pool hook and
   the RE2 load path. Anything else is drift to send upstream or remove.
   Also check that the psyz pin matches:
   ```text
   git ls-tree upstream/main third_party/psyz
   git ls-tree feat/re-play third_party/psyz
   ```
   The two commits must match (1.4 rule 3).
9. **Push only to `mine`.** Upstream PRs are opened from `mine/save/<topic>` only when you say so.
   Merges into `feat/re-play` and any force push are asked first.
10. **psyz is out of scope.** No save PR touches `third_party/psyz` (1.4). A psyz change, if one is
    ever needed, gets its own PR to `khasinski/parasite-eve-psyz` and a test in PE2 as well as PE1.
