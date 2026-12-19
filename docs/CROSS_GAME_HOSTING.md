# Hosts and guests

The import system has one relationship: a **host** game runs, and **guest**
games' content is read from their discs and played inside it.

- **Host:** the engine the player is running. Today that's this PE1 port.
  Another native port, such as the RE2 PC port
  ([khasinski/resident-evil-2-pc](https://github.com/khasinski/resident-evil-2-pc)),
  can become a host by writing its own adapters.
- **Guest:** a game whose disc is read into neutral types (via its reader): RE1-3
  today (with Dino Crisis and FF7 models and sound). Any game with a reader can
  be a guest, PE1 included.

There is no "two-way" mechanism. "RE2 runs PE1 content" is the same
relationship with a different host and guest. What has to hold is the line
between them: shared code never reaches into a host engine, and the host never
reaches into a guest's internals.

## Layers

| # | Layer | Side | Code today | Rule |
|---|-------|------|-----------|------|
| 1 | Mod framework API and core | shared | `mods/host/pe_mod_api.h`, `pe_mod_core.*`, `pe_mod_menu.*`, `pe_mod_panel_core.*`, `pe_save_core.*` | no engine |
| 1b | Mod framework backend | host | `mods/host/pe_mod_host.c`, `pe_mod_panel.c`, `pe_save.c`, `pe_hooks.h` (PE1) | one per host |
| 2 | Disc, index/cache, catalog | shared | `mods/import/core` | no engine, no guest |
| 2b | Room, movie and picture types | shared, RE-Play only | `mods/import/world` | no engine, no guest; core never includes it |
| 3 | Guest readers: models | guest | `mods/pe_src_<game>` | no engine |
| 3b | Guest readers: rooms, audio, movies | guest, RE-Play only | `mods/pe_src_<game>/world` | no engine |
| 4 | Import menu and jobs | shared | `mods/pe_import` | no engine |
| 4b | Import host | host | `mods/pe_import/hosts/<host>` | one per host |
| 5 | Build targets | host | `mods/import/targets/<host>` | one per host |
| 6 | Runtimes (play a guest's rooms) | guest | `mods/pe_re_play` (RE rooms) | no engine |
| 7 | Runtime hosts | host | `mods/pe_re_play/hosts/<host>` (`ReHost`) | one per host |
| 8 | Contracts between mods | shared | `mods/host/re_play_api.h`, `pe_trip_result.*`, `re_field_audio.h`, `pe_shared_services.h` | no engine |

## Model Import and RE-Play

`-DPE_RE_PLAY=OFF` builds Model Import alone: costumes and enemies from the other games' discs, with
no room runtime (layers 2b, 3b, 6 and 7 left out, and F1 > Import > Rooms with them). The default,
ON, builds both. The rule between them is one-way: RE-Play may call Model Import (the store,
registry, models), never the reverse. RE-Play adds itself through `pe_imp_add_type` (the store's
loaders for its asset types), `pe_imp_add_reader`, and `pe_src_<game>_world_init`. CI builds and
tests the OFF configuration in the Linux no-downloads job.

The rows marked "no engine" are checked by `mods/cmake/CheckRePortability.cmake`,
and `tests/pe_re_portability_guard_test.cmake` keeps the check honest. A file
in those layers fails the build if it includes a host engine's headers (`pe1/`,
`pe_game.h`, `pe_hooks.h`, `pe_imp_pe.h`, `pe_mod_host.h`), uses the engine's
globals, or names the host in text the player reads. Host-specific text comes
from the host (`ReHostGame`, the import host).

The `pe_` prefix is the project's namespace, not "Parasite Eve only".

## Reading discs on demand (no bulk extraction)

The contract between guest readers (3), the importer core (2), runtimes (6) and
host adapters (4b/5/7) is the **neutral in-memory types** (`PeImpModel`,
`PeImpRoomLogic`, `PeImpImageSet`, `PeImpSound`, `PeImpSong`, `PeImpDoorScene`,
`PeImpMovie`), not an unpacked copy of every disc on disk.

Moving from bulk extract-once storage to **disc-backed on-demand loading**:

- **Fast index-only scan:** pointing the host at a disc image (`.cue`/`.bin`,
  `.iso`, `.chd`) or PC game folder reads only the directory / archive index and
  writes a small catalog mapping `<game>:<id>` to `(disc path, file/sector span,
  reader)` — kilobytes and milliseconds instead of gigabytes and minutes.
- **On-demand decode through the same `pe_src_*` readers:** when a runtime or
  builder calls `pe_imp_load_*`, `mods/import/core` opens or reuses a pooled
  `PeImpDisc*` handle for that disc (supporting multi-disc games and paired
  files), runs the matching `PeImpReader` on just that asset, and returns the
  neutral struct directly. Neither `pe_src_*` readers nor runtimes like
  `pe_re_play` change their interface.
- **Direct streaming for large media:** `.STR` movies and CD-XA audio stream
  straight from disc sectors instead of copying hundreds of megabytes out of the
  image.
- **Cache only expensive host builds (and hot rooms):** host-format compiled
  outputs — retargeted Wardrobe costumes and PE1 battle enemy packs — still
  build lazily on first use (or when requested in F1 > Import) and stay cached
  in the host's pack folder. An optional small LRU cache can keep recently
  decoded rooms hot on slower storage.
- **Smooth transition:** existing extracted stores continue to load through the
  same `pe_imp_load_*` calls while disc-backed entries roll out (tracked in
  [RE_PLAY_ROADMAP.md](RE_PLAY_ROADMAP.md), item 8).

## Reading game bytes safely

Game files put numbers at any byte, so shared code (import/core, import/world, the RE-Play core and
the `pe_src_*` readers) never reads a 16- or 32-bit number through a cast pointer: on an odd address
that is undefined and can crash on some machines. `mods/import/core/pe_bytes.h` is the one way in:

- `pe_le16`, `pe_le16s`, `pe_le32`, `pe_be16` and the rest read a number byte by byte, at any address,
  the same on every machine; `pe_put_le16`/`pe_put_le32` write one.
- `PeBytes` is a bounded view (`pe_bytes_le16(v, at)` returns 0 past the end) for readers that walk a file.
- A struct laid over game bytes (a script record) sits between `PE_BYTES_VIEW_BEGIN` and
  `PE_BYTES_VIEW_END`, which make it byte-aligned, and `PE_BYTES_VIEW_CHECK(Type, size)` fails the
  build if the struct is not byte-aligned or not the record's size.

`mods/cmake/CheckRawReads.cmake` (test `mod-re-raw-reads`) fails the build on a raw cast read, on a
file's own copy of a byte reader, and on a `*_REC` struct with no `PE_BYTES_VIEW_CHECK`;
`tests/pe_raw_reads_guard_test.cmake` (test `mod-re-raw-reads-guard`) keeps that check honest. A cast
of the program's own field, `*(ULONG *)&work->Routine_0`, is allowed: that memory is aligned.
A new guest adds no readers of its own and needs no change to the check.

## Adding a host

What a new native port, such as RE2's, writes. Nothing in the shared or guest
layers changes.

- [ ] A mod framework backend (1b) on the shared core (`pe_mod_core.h`): its
      `pe_mod_backend()` (its hook count and frame hook, when registration is
      locked, whether a mod's saved data is loaded, hook names, and which mods
      start on or ignore All mods), a call to `pe_mod_core_start_mods()` with its
      mod list, its frame, input, save and draw points as hooks, and the F1 panel
      drawn by it.
- [ ] An import host (4b).
- [ ] Build targets for its formats (5): skins onto its player, imported enemies,
      sounds. For skins: its player skeleton by joint (`PeImpSkeleton`), passed
      to `pe_imp_rig_resolve`. For enemies: how tall a man stands in its units,
      passed to `pe_imp_enemy_defaults`.
- [ ] A runtime host (7) for each guest runtime it wants to play
      ([RE_HOST_ADAPTERS.md](RE_HOST_ADAPTERS.md)).
- [ ] Its own forbidden list in the portability check (`-DHOST_RULES=<file>`, modeled on
      `mods/cmake/PortabilityHostPe1.cmake`), so its engine can't leak into shared code either.

## Mods on both sides

Mods depend on each other in one direction only: a host's mods may use shared
ones (PE1's enemy fights use `enemy_build` from the import menu), but shared and
guest code never needs a host's mod. What it wants from a host comes in one of
two ways:

- **The host's adapter** (`ImportHost`, `ReHost`) for what every host must
  answer, even "no": every callback is optional and checked.
- **A shared service** (`pe_shared_services.h`: `assets`, `audio`,
  `enemy_build`; `re_field_audio.h`: `field_audio`) for what a host may offer.
  Shared code asks with `pe_service_get` and carries on without it.

The portability check enforces both rules:

- Shared and guest code can't include `pe_services.h`, which holds PE1's own
  mods' services (Junk, costumes, the Wardrobe...).
- It can't name a host mod in a string. Every mod folder outside `pe_import`,
  `pe_re_play` and `pe_src_*` counts as a host mod. That covers a `requires`
  list, `pe_mod_is_running("...")` and `pe_mod_requested("...")`.

The host-free link test checks it at run time: the shared and guest mods start,
and run, with no host mods at all.

A new service shared code needs goes in `pe_shared_services.h`. A host mod that
offers it publishes it under that name. A second host offers its own, or
nothing.

## Adding a guest

What a new guest game writes. No host changes.

- [ ] A reader (3): its disc files into the store's neutral types, a naming
      table, a rig profile by joint (`PE_JOINT_*`), and its enemies' frame
      (`pe_imp_set_enemy_frame`).
- [ ] Optionally, a runtime (6) to play its rooms, with its own rules. RE-Play is
      the model for that.

PE1 as a guest would reuse the disc parsers in
`mods/import/targets/pe1/pe_imp_pe_disc.c`.

## Keeping the line clean

Done:

- [x] Every guest reader and the import menu use only the mod framework API
      (`pe_mod_api.h`), not PE1's backend (`pe_mod_host.h`).
- [x] The check covers every `pe_src_*` reader and rejects `pe_mod_host.h` in
      shared and guest layers.
- [x] The RE runtime names its host only through `ReHostGame`.
- [x] The shared and guest layers link without any host: `test-host-free-link`
      (`tests/pe_host_free_link_test.c`) builds the import core, every
      `pe_src_*` reader, the import menu and the RE-Play core with no engine,
      no psyz and no host include folder, and starts them. This proves at link
      time what the check proves in source.

What a host provides, as the linker sees it (the test links the shared core,
`pe_mod_core.c`, and its stand-ins for the rest are in `tests/pe_null_host.c`
and `tests/pe_re_headless_host.c`):

- Its mod framework backend: `pe_mod_backend()` and its mod list for the core,
  the F1 panel (`pe_menu_confirm`, `pe_mod_panel_close`) and `pe_toast`. Starting
  the mods, Manage mods, services, events, files, the log and the F1 rows are
  the core's.
- `import_host()`, the import host (4b).
- `re_host()`, the runtime host (7).

Still to do:

- [x] The mod framework's core is apart from PE1's backend: `pe_mod_core.c`
      keeps the handler table, events, services, files, the log and which mod
      code is running, and the portability check covers it. Mod events are
      numbered from `PE_EVENT_FIRST`, so the core doesn't need PE1's hook list.
      `pe_mod_host.c` keeps PE1's policy: which mods run, the save work around
      its hooks, hook names, crash reports and checkpoints.
- [x] Starting the mods in dependency order, running alone, Manage mods, the F1
      rows and `pe_mods.ini` are in the core too. The backend says which mods
      start on (PE1: the randomizer starts off) and which ignore All mods (PE1:
      language packs and the font). The link test starts its mods through them.
- [x] Shared code needs no host mod. The import menu no longer requires PE1's
      `pe_wardrobe`: new packs go to the host (`ImportHost.packs_built`), and
      whether to show the Sounds and Music pages is the host's answer
      (`ImportHost.previews`), not a check on PE1's `pe_assets`. Every
      `ImportHost` callback is optional. The link test runs the import menu on a
      host with none of them.
- [x] Shared F1 panel navigation (`pe_mod_panel_core.*`: page tree, cursor
      memory, digit editor, help/key hints, info-row watching, and
      `PeModBackend.game_title` header naming) and a host-neutral `"PEMC"` mod
      save container (`pe_save_core.*`, `mod-save-core`) are split into the
      portable framework layer (checked by `CheckRePortability.cmake` and linked
      in `test-host-free-link`). PE1's SDL3/PsyZ renderer (`pe_mod_panel.c`) and
      memory-card tail wrapper (`pe_save.c`, with its legacy `PKEY`/`SORT`
      window) stay PE1's backend.
- [x] Guest rigs name a person's joints (`PE_JOINT_*`, `pe_imp_rig.h`), never
      Aya's bones. The host says which of its bones each joint is
      (`PeImpSkeleton`; PE1's is `g_pe1_skeleton` in its import target, `pe_imp_pe_model.c`, used by the skins and by RE-Play's effects on the player), and
      `pe_imp_rig_resolve` combines the two. RE1-3 and Dino Crisis resolve onto
      Aya exactly as the old tables did, and onto any other skeleton (the link
      test).
- [x] Enemy size and facing come from both sides. The guest gives its frame
      (`pe_imp_set_enemy_frame`: which way its models face, and how tall a man
      stands in its units: RE 2900). The host gives how tall that man stands in
      its own units (PE1: `PE1_PERSON`, 551). RE in PE1 still comes out at
      190 per mille.
- [x] Neutral enemy measuring (`pe_imp_enemy_look`) and move picking
      (`pe_imp_enemy_pick_moves`) are separate from PE1's battle balance:
      `pe_imp_enemy_guess_with` lets any host supply its own balance callback
      (hp, speed, radius, attack powers) without touching PE1's formulas or
      enemy pack format (`mod-enemy-guess`, `mod-host-free-link`).
- [x] The portability check (`mods/cmake/CheckRePortability.cmake`) loads
      per-host forbidden lists (`mods/cmake/PortabilityHostPe1.cmake`, or one
      or more files via `-DHOST_RULES=...`), allows a guest reader
      (`pe_src_<game>/`) to name its own game when that game is also a host
      while still enforcing engine-header, global, host-mod and other-host
      checks, and is verified with a second host's rules and combined multi-host
      checks (`mod-re-portability-guard`).
- [x] A standalone stub second `ReHost` adapter
      (`mods/pe_re_play/hosts/stub/re_host_stub.c`, `mod-re-host-stub`) and
      `test-host-free-link` (exercising `PeModBackend`, `pe_mod_panel_core`,
      `pe_save_core`, `ImportHost`, custom build targets, `PeImpSkeleton`,
      `pe_imp_enemy_guess_with`, and new guest registration) prove every
      shared/host boundary with no PE1 headers, libraries or host mods.
