# RE-Play Documentation Index (Root Document)

Single entry point for all **RE-Play** design, roadmap, audit, handoff, and testing documents.
Start here to see which documents are complete, which are active, and what to read before making changes.

---

## 1. Quick Status Dashboard

| Document | Scope | Status | When to Read |
| --- | --- | --- | --- |
| **[RE_PLAY_SYSTEMATIC_QUALITY.md](RE_PLAY_SYSTEMATIC_QUALITY.md)** | Systematized audits, verification gates & prioritized improvements ("verify first, then improve") | **Active (Primary Backlog)** | Before starting any fix, audit, or polish slice |
| **[RE_PLAY_AI_HANDOFF.md](RE_PLAY_AI_HANDOFF.md)** | Multi-AI coordination (Claude, Codex, Gemini), worktree boundaries & live work queue | **Active** | At the start and end of every AI/contributor session |
| **[RE_PLAY_ROADMAP.md](RE_PLAY_ROADMAP.md)** | Overall RE-Play milestones, remaining RE2 polish items, and decomp parity | **Active (Late Polish)** | Checking remaining RE2 feature & polish items |
| **[RE_PLAY_PLAYTEST.md](RE_PLAY_PLAYTEST.md)** | Human end-to-end playtest checklist for rooms, fights, menus, and audio | **Active (Manual QA)** | Running human playtests on new builds (e.g. `re-play-0.5`) |
| **[RE_PLAY_COMBAT_AGGRO.md](RE_PLAY_COMBAT_AGGRO.md)** | Modular aggro, awareness indicators, recovery & crowding design (Phase 1) | **Implemented — Tuning Open (P1)** | Tuning combat spacing, windups, furniture detours & feel |
| **[RE_PLAY_BALANCE_REPORT.md](RE_PLAY_BALANCE_REPORT.md)** | Statistical balance model & 3 combat presets across all 5 RE2 scenarios | **Implemented — Tuning Open** | Adjusting HP/damage/EXP/Liberate/headshot presets |
| **[RE_PLAY_MENUS_AND_INVENTORY.md](RE_PLAY_MENUS_AND_INVENTORY.md)** | Portable inventory facade, menu stack, GPU overlay, weapon storage (save v6), battle recovery & tabs (Phases A–F) | **Complete (Phases A–F)** | Maintaining or extending UI, inventory, Item Box, or save v6 |
| **[RE_PLAY_BATTLES.md](RE_PLAY_BATTLES.md)** | Battle space, VRAM, cameras, wave joins, boss rules (Phases 1–6), and Aya's grab, knock-down and death reactions (D37–D39) | **Complete (Phases 1–6); D37–D39 built, disc check open** | Working on battle staging, backdrops, or host encounter bridge |
| **[RE_HOST_ADAPTERS.md](RE_HOST_ADAPTERS.md)** | Host-free portability contract (`ReHost`, stub host, multi-game architecture) | **Reference** | Adding `ReHost` callbacks or onboarding RE1/RE3/new hosts |
| **[RE2_SCRIPT_COMMANDS.md](RE2_SCRIPT_COMMANDS.md)** | RE2 SCD opcode tables, decomp verification (`mod-re2-decomp`), and command coverage | **Reference / Active** | Porting remaining opcodes to matched RE2 decomp functions |
| **[RE_PLAY_RE2_TRACE.md](RE_PLAY_RE2_TRACE.md)** | Comparing whole story runs with the standalone RE2 port, frame by frame (`tools/re2_trace_diff.py`) | **Reference** | After changing how room scripts run, or when a scene goes differently from RE2 |
| **[RE2_SCENE_SCRIPTS.md](RE2_SCENE_SCRIPTS.md)** | Room script execution model, flags, work variables, and ESP effects | **Reference** | Debugging room cutscenes, flags, or ESP effects |
| **[RE2_AUDIO.md](RE2_AUDIO.md)** | RE2 BGM, XA voices, VAB/ADPCM SFX, and positional audio | **Reference** | Fixing audio glitches, pitch, or sound-table lookups |
| **[HD_PACKS.md](HD_PACKS.md)** | HD packs for any game: format, lookup order, room pictures in RE-Play, using other programs' HD mods (`tools/hd_pack_map.py`) | **Implemented — room pictures only** | Making or installing an HD pack, adding an HD kind |
| **[RE2_LEON_B_ENDING_VERIFICATION.md](RE2_LEON_B_ENDING_VERIFICATION.md)** | Verified Leon B ending route & input fixture (`RE2_LEON_B_ENDING_INPUTS.json`) | **Reference** | Regressing ending cutscenes/credits |
| **[RE_STORY_PACKS.md](RE_STORY_PACKS.md)** | Replacing, then adding, characters, dialogue, notes and scenes from text files, for RE1 to RE3 | **In progress (R0 to R4 built)** | Before any work on story content |
| **[RE_STORY_GUIDE.md](RE_STORY_GUIDE.md)** | How to write a story pack, step by step, without the code | **Current** | When making or testing a pack |
| **[RE_PLAY_TESTER_GUIDE.md](RE_PLAY_TESTER_GUIDE.md)** | Player-facing setup, controls, and bug-reporting instructions | **Reference** | Updating release notes or tester instructions |

---

## 2. Phase Tracker Across All Documents

Different RE-Play documents use their own phase numbering. This table maps every phase track in one place:

| Track | Document | Phases | Current State |
| --- | --- | --- | --- |
| **Battles & Encounters** | `RE_PLAY_BATTLES.md` | Phases 1–6 | **Done** (open: human visual check of Aya behind foreground objects in battle; disc check of Aya's grab, knock-down, death, blood, sound and vibration reactions D37–D39; not yet built: knocked slides into walls, the Alligator's, Mr. X's and Tyrant's kills, crows) |
| **Menus & Inventory** | `RE_PLAY_MENUS_AND_INVENTORY.md` | Phases 0, A–F | **Done** (shipped in `re-play-0.5`; save v6 at `2,046/2,048` bytes) |
| **Modular Combat Aggro** | `RE_PLAY_COMBAT_AGGRO.md` | Phase 1 | **Implemented**; P1 human feel tuning & recorded-fight hit-timing verification open |
| **Systematized Audits & Polish** | `RE_PLAY_SYSTEMATIC_QUALITY.md` | Tiers 0–2 | **Active** — animation hit timing, G-arm attachment, audio/perf audits, save fixtures. Script commands: `tools/re2_command_status.tsv` lists all 139 as `decompiled`, but 40 of them are RE-Play's own code (33 relabelled from `matched` in `cdf7b3b4`, 7 from `approximate` in `79316072`), and 7 notes still say how they differ from RE2 (see the handoff log, 2026-12-22) |
| **Multi-Game Expansion** | `RE_PLAY_AI_HANDOFF.md` (P2) | Future | **Planned** — RE1 and RE3 playable providers on the shared RE-Play core |

---

## 3. Recommended Reading Order

- **Starting a new engineering session?**
  1. Read **[RE_PLAY_SYSTEMATIC_QUALITY.md](RE_PLAY_SYSTEMATIC_QUALITY.md)** to pick the highest-priority verified defect or audit.
  2. Read **[RE_PLAY_AI_HANDOFF.md](RE_PLAY_AI_HANDOFF.md)** to check active branch claims and worktree ownership.
  3. Open the subsystem reference doc (`RE2_SCRIPT_COMMANDS.md`, `RE_PLAY_BATTLES.md`, `RE_PLAY_MENUS_AND_INVENTORY.md`, or `RE2_AUDIO.md`) for the code you are touching.
- **Playtesting a release (like `re-play-0.5`)?**
  1. Follow **[RE_PLAY_TESTER_GUIDE.md](RE_PLAY_TESTER_GUIDE.md)** to launch and import discs.
  2. Walk through **[RE_PLAY_PLAYTEST.md](RE_PLAY_PLAYTEST.md)** and log any regressions against **[RE_PLAY_SYSTEMATIC_QUALITY.md](RE_PLAY_SYSTEMATIC_QUALITY.md)**.

---

## 4. Core Engineering Invariants (Never Break)

1. **Host-Free Core (`mods/pe_re_play/` outside `hosts/pe1/`):** Must pass `mod-re-portability`, `mod-re-portability-guard`, `mod-host-free-link`, and `mod-re-host-stub` with zero PE1 symbols or headers.
2. **Companion-Store Save Budget:** `"re_play"` section is hard-capped at `2,048` bytes (`PE_RE_SAVE_SIZE == 2046`, v6). Never grow past `2,048` bytes or break v1–v5 upgrade decoding.
3. **Cross-Platform CI (`native-c`):** All 6 jobs (`windows-source-only`, `linux-x86_64`, `linux-arm64`, `linux-no-downloads`, `macos`, `android`) must stay green, including `mod-re2-decomp` and `mod-ps5-compatibility-export` (`platform/ps5/native-gpu/manifest.json`).
4. **Branch Sync:** Keep `origin/feat/re-play` and `origin/split/4-re-play` synchronized on every shipped milestone.
5. **Before Every Push:** `python3 tools/re_play_preflight.py` passes (RE-Play tests, PS5 manifest hashes on both branches, no Windows API names in RE-Play globals, branch sync).
6. **Disc Checks Written Down:** a change that needs an RE2 disc (or the game) to check adds a row to "Tests waiting on a disc" in `docs/RE_PLAY_PLAYTEST.md` in the same commit: what to run or do, what right looks like, and the commit.
