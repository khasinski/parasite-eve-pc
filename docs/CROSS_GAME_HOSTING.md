# Cross-game hosting: one import system, any host

The goal: the same import mechanism works in whichever game hosts it. Today
Parasite Eve (this PE1 port) hosts content read from Resident Evil 1-3 (plus
Dino Crisis and FF7 models and sound). Next, the RE2 PC port should host the
same system and import from Parasite Eve: PE1 first, later PE2.

Two words used throughout:

- **Source game:** the game whose disc is read (RE2 here today; PE1 for an RE2
  host).
- **Host game:** the engine the player is running, which shows the imported
  content (PE1 today; the RE2 port next).

## Layers

| # | Layer | What it does | Code today | Portable? |
|---|-------|--------------|-----------|-----------|
| 1 | Mod framework | mods, services, events, files, saves, menus, toasts | `mods/host/pe_mod_api.h` (API), `pe_mod_host.c` + `pe_hooks.h` (PE1 backend) | API yes; backend is PE1's |
| 2 | Disc, store, catalog | read disc images, keep neutral data under stable IDs | `mods/import/core` | yes (guarded) |
| 3 | Source readers | one per source game: disc files to neutral data | `mods/pe_src_<game>` | yes (guarded) |
| 4 | Import menu and jobs | scan discs, pick and build assets | `mods/pe_import` + `hosts/<host>/import_host` | yes (guarded) |
| 5 | Build targets | neutral data to the host's own formats (skins, enemy packs) | `mods/import/targets/pe1` | per host, by design |
| 6 | Runtimes | play a source game's rooms inside the host | `mods/pe_re_play` (RE rooms) | yes (guarded) |
| 7 | Host adapters | the host's side of 4 and 6 | `mods/pe_re_play/hosts/pe1`, `mods/pe_import/hosts/pe1` | per host, by design |
| 8 | Contracts between mods | room snapshot, battle trip, field audio | `mods/host/re_play_api.h`, `pe_trip_result.*`, `re_field_audio.h` | yes (guarded) |

"Guarded" means `mods/cmake/CheckRePortability.cmake` fails the build if a
file in that layer includes PE1's engine headers (`pe1/`, `pe_game.h`,
`pe_hooks.h`, `pe_imp_pe.h`, `pe_mod_host.h`), uses its globals, or names the
host game in text the player reads. `tests/pe_re_portability_guard_test.cmake`
keeps the guard honest.

Names: the `pe_` prefix is the project's namespace, not "Parasite Eve only".
Renaming hundreds of symbols would buy nothing. What matters is that the
portable layers never reach into an engine, and that host-specific text comes
from the host (`ReHostGame`, the import host).

## Done (2026-12-07)

- [x] Every source reader (`pe_src_re1/2/3`, `pe_src_dc1`, `pe_src_ff7`) and the
      import menu and jobs use only the neutral mod API (`pe_mod_api.h`). None
      of them includes `pe_mod_host.h`, which pulls in PE1's hooks.
- [x] The guard covers every `pe_src_*` reader (not just RE1-3) and rejects
      `pe_mod_host.h` in the portable layers.
- [x] The RE runtime names its host only through `ReHostGame` (3217d603c), and
      the guard rejects host names in its text (53669819d).

## RE2 hosts PE1: what to build

A starting checklist; each item gets its own breakdown when we start it.

### A. The mod framework on the RE2 port (layer 1)

- [ ] Split `pe_mod_host.c` into the neutral part (mod list, services, events,
      files, saves, menus, toasts) and a PE1 backend (its hooks).
- [ ] An RE2 backend: the RE2 port's frame, input, save and draw points as
      hooks, its own hook list in place of `pe_hooks.h`.
- [ ] The F1 panel and menus drawn by the RE2 port.

### B. PE1 as a source game (layer 3)

- [ ] `pe_src_pe1`: PE1's disc into neutral data: Aya's and the enemies'
      models and animations, room pictures and masks, sounds and songs (AKAO
      is already read), movies, a naming table, and a rig profile.
- [ ] Share the disc parsers that `mods/import/targets/pe1/pe_imp_pe_disc.c`
      already has for PE1's own builds; don't write them twice.
- [ ] Later: `pe_src_pe2`.

### C. Take the PE1 target out of the neutral core (layer 2)

The store's data is neutral, but a few profiles still assume PE1 is the host:

- [ ] Rig profiles (`pe_imp_rig.h`) fit a source skeleton onto Aya's. Make the
      destination skeleton the target's.
- [ ] Enemy profiles (`pe_imp_enemy.h`) and the model guess (`pe_imp_guess.h`)
      use PE field units and face Aya. Make the scale and facing per target.
- [ ] Remove the wording that assumes PE1 ("Parasite Eve packs", "Aya") from
      core comments as each of these moves.

### D. RE2 build targets (layer 5)

- [ ] `mods/import/targets/re2`: skins onto Leon and Claire, imported enemies in
      RE2's model and animation formats, sounds into its banks.

### E. A runtime for PE content in RE2 (layer 6)

- [ ] First, PE1's enemies in RE2 rooms: the reverse of `pe_enemy_import`, in
      RE2's real-time combat.
- [ ] Then PE1's rooms: its field scripts, cameras and collision, the way
      `pe_re_play` plays RE rooms. That's a new runtime next to `pe_re_play`,
      sharing the store and the contracts.

### F. RE2 host adapters (layer 7)

- [ ] `hosts/re2/import_host` for the import menu.
- [ ] A host for the runtime(s) of E, as `hosts/pe1` is for `pe_re_play`
      ([RE_HOST_ADAPTERS.md](RE_HOST_ADAPTERS.md)).

### G. Guard the new code

- [ ] Run the portability guard over the new layers. Give the RE2 port's
      engine headers their own forbidden list, so neither engine leaks into
      shared code.
