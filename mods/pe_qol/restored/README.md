# `pe_qol/restored` — Modular Cut-Content Restoration Framework

Owned by `pe_qol` and surfaced in **F1 → PE Enhancements → Restored** (its own section right alongside **QoL**; every restored feature has a master toggle + its own sub-page such as `Restored/NYPD Police HQ`; the features are off by default).

## Architecture

- [`pe_restored.h`](pe_restored.h) / [`pe_restored.c`](pe_restored.c): Registry (`PeRestoredModule`), unified `PE_HOOK_SCENE_START` / `PE_HOOK_FRAME` / `PE_HOOK_FIELD_FOREGROUND` dispatcher with `PE_JAPAN` and free-field guards, and `pe_mod_state("restored")`.
- [`pe_restored_patch.c`](pe_restored_patch.c): Pure, standalone-testable all-or-nothing byte-checked room-script patcher (`pe_restored_apply_patches`) and examine hotspot lookup (`pe_restored_find_examine`).
- [`pe_restored_door.c`](pe_restored_door.c): Shared doorway sparkle cue (untextured triangles, no VRAM).
- [`pe_restored_text.c`](pe_restored_text.c): Shared native PE1 dialogue textbox helper.

## Built-In Modules

- **`precinct/`** (`precinct_rooms`, Issue #241): Restores the four cut NYPD Police HQ rooms (M054/M053 on Days 1–2, M109/M110 on Day 3) via Wayne's Weapons Storage (M052/M108), with a hatch in its floor (a sparkle marks it), examine lines, and the Day 3 Tactical Training Unit live-fire drill + Officer Ranking board (kept in the save's `.pe-ext` companion).
  - The disc has the Days 1–2 pair crossed: M053 holds the armory's script and floor with the garage's picture and cameras, M054 the reverse. The module matches them up as the game reads the rooms (`PE_HOOK_DISC_READ`), each under the number its picture has: M054 is the armory, M053 the garage. The armory's exits, which on the disc lead to Day 3 (M108, M110), stay in Days 1–2. This runs with the feature off too, so a save made there still loads. If the disc's data isn't exactly the known one, the M052 hatch stays shut.
  - A drill counts when its battle is won. Escaping ends it without a score; the board arms the next.

## Adding Another Cut-Content Restoration

1. Create `mods/pe_qol/restored/<feature>/` defining `const PeRestoredModule g_pe_restored_<feature>`.
2. Declare it in `pe_restored.h` and register it with one `pe_restored_module_add(&g_pe_restored_<feature>)` call in `pe_restored.c`.
3. CMake (`mods/CMakeLists.txt`) automatically compiles all `mods/pe_qol/restored/**/*.c` files into `pe-mods`.
