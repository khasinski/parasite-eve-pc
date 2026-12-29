# Import add-ons

An add-on brings readers for other games from outside this repository: a person puts one `.pemod` file in
the `mods` folder beside the settings, and its games appear under F1 > Import at the next start.
`pe_mods.log` says what was loaded, or why not.

The first one, for Resident Evil 1 to 3 and Dino Crisis, is in preparation. While an add-on is
there, the built-in readers for the same game step aside.

## What an add-on can do

A `.pemod` file is a WebAssembly module, run by an interpreter (WAMR). It has its own memory and can call
only the functions below; one that asks for anything else is not loaded. It can't open files or use the
network. A bad pointer or an endless loop ends that one read, and the import goes on.

It makes models, animations, sounds, songs, room pictures, room logic, doors, item tables and pictures. `mods/import/addon/pe_imp_addon.c` checks everything it hands over.

## The interface (version 1)

The game offers, in the import module `pe`:

| Function | |
|---|---|
| `emit(type, id, name, data, size)` | one item; type and ID as `pe_imp_emit`, data in the flat form below |
| `emit_alias(id, name)` | as `pe_imp_emit_alias` |
| `emit_record(id, name, schema, version, data, size)` | 1.1: one Record, below |
| `indexing()` | 1 while only IDs are wanted: `emit` may then pass no data (size 0) |
| `disc_files()`, `disc_name(i, out, cap)`, `disc_size(i)`, `disc_read(i, out, size)` | the disc, only during `pe_addon_companion` |

The add-on exports `memory` and:

| Function | |
|---|---|
| `pe_addon_abi()` | 1 |
| `pe_addon_manifest()` | JSON text: what it registers. Called once, first |
| `pe_addon_alloc(size)`, `pe_addon_free(at)` | memory for what the game passes in |
| `pe_addon_read(reader, data, size, companion, companion_size, path)` | decode a file; 0, or -1 |
| `pe_addon_why()` | the reason for the last -1 |
| `pe_addon_companion(reader, path)` | the disc's index of the file read with this one, or -1 |
| `pe_addon_weapon(source, id, out)` | nine numbers: `PeImpWeaponInfo` in order; -1 if it isn't a weapon |

The manifest is a list of rows, each `{"is": "<kind>", ...}`, in the order they are registered. The first is
`{"is":"addon","name":...,"version":...,"notices":...}`. The others are the importer's own registration calls
(`game`, `disc_id`, `reader`, `naming`, `rig`, `auto`, `weapons`, `enemy`, `enemy_anim`, `enemy_attack`,
`enemy_cues`, `enemy_frame`, `enemy_strength`, `enemy_kind`, `enemy_next`, `enemy_body`, `enemy_moves`,
`enemy_start`); `add_row` in `pe_imp_addon.c` lists their fields. `tests/addon/small.c` is a complete small
add-on.

An `enemy_moves` row names a creature's moves by number: `"moves":[attack, hurt, walk, die, attack frames, leap
height, leap reach]`, where -1 leaves one to the game's guess and -2 says there is none. These fields are
optional, and never guessed:

- `"more":[attack2, attack3, attack4, hurt from behind, second hurt, idle + 1]`; 0 is none.
- `"named":[{"name":"leap","clip":[move, use, from, to]}]`: up to six more clips a mod can play by name. The use
  is a `PE_IMP_CLIP_*` in `pe_imp_enemy.h`; from and to are the frames a blow lands on.
- `"windows":[move, from, to, ...]`: for up to four attacks, the frames they can land on; twelve numbers.
- `"touch":[move, ...]`: up to four attacks that land whenever the body touches Aya; four numbers.
- `"bank":"sub0"`: the moves are in the animation `<enemy>/sub0`, not `<enemy>/moves`.

Clip and bank names are 1 to 23 of `a-z`, `0-9` and `_`.

Flat form, little-endian, no padding:

- Model: bones; parents, relative and absolute positions; parts; for each part its triangle, quad and skin
  counts (skin bit 0: triangles, bit 1: quads), then those arrays; palette rows and palettes; width,
  height and picture.
- Animation: bones, frames a second, moves; for each move its frames and whether it has speeds, then
  data, events and speeds.
- Sound: rate, frames, the samples.
- Song: format, the two sequences' sizes, the instruments', the samples', then the payload.
- Room pictures (ImageSet): format, width, height, count; sizes, extra sizes, then the payload.
- Room logic, door scene, item table, pictures: game, player, stage, room, then the sections.

## Records (interface 1.1)

A Record is bytes that the add-on's own code reads, such as a room's layout or a script table. The game
stores a Record and hands it back by ID exactly as it came; it never parses one. The add-on and the code
that reads its records can then change their layout together, without a change in the game.

- **Emitting.** A reader that makes records has the Record bit (2048) in `"produces"`. It calls
  `emit_record` with:
  - a schema name: 1 to 31 of `a-z 0-9 . _ -`, starting with a letter, such as `re2.room`;
  - its own version of that schema;
  - the bytes, at most 16 MB.

  While only IDs are wanted (`indexing()` is 1), it may pass no bytes.
- **Reading.** A mod gets a record from the `assets` service: `acquire_record("<game>:<id>")`, then
  `record_view` once `status` is 1. It checks the schema and version before reading the bytes.
  Native code can call `pe_imp_catalog_record` instead.
- **Older games.** A game older than 1.1 doesn't offer `emit_record`, so an add-on that imports it
  doesn't load there, and `pe_mods.log` says why. `pe_addon_abi()` stays 1, so add-ons that don't use
  records load on both.

A reader whose items are movies is only a manifest row (`"produces"` Movie, `"xa": 2`): the game decodes
STR files itself.

The arrays hold the structs of `mods/import/core/pe_imp.h` as they are. `emit` doesn't take records.
