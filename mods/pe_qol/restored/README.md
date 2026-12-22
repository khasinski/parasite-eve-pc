# `pe_qol/restored` — Modular Cut-Content Restoration Framework

Owned by `pe_qol` and surfaced in **F1 → PE Enhancements → Restored** (its own section right alongside **QoL**; every restored feature has a master toggle + its own sub-page such as `Restored/NYPD Police HQ`, enabled by default and toggleable Off at any time).

## Architecture

- [`pe_restored.h`](pe_restored.h) / [`pe_restored.c`](pe_restored.c): Registry (`PeRestoredModule`), unified `PE_HOOK_SCENE_START` / `PE_HOOK_FRAME` / `PE_HOOK_FIELD_FOREGROUND` dispatcher with `PE_JAPAN` and free-field guards, and `pe_mod_state("restored")`.
- [`pe_restored_patch.c`](pe_restored_patch.c): Pure, standalone-testable all-or-nothing byte-checked room-script patcher (`pe_restored_apply_patches`) and examine hotspot lookup (`pe_restored_find_examine`).
- [`pe_restored_door.c`](pe_restored_door.c): Shared 15-bit RGB5551 `POLY_FT4` visual door overlay (ordering-table bucket 4094, zero CLUT conflict) + doorway sparkle cue.
- [`pe_restored_text.c`](pe_restored_text.c): Shared native PE1 dialogue textbox helper.

## Built-In Modules

- **`precinct/`** (`precinct_rooms`, Issue #241): Restores the four cut NYPD Police HQ rooms (M053/M054 on Days 1–2, M109/M110 on Day 3) via Wayne's Weapons Storage (M052/M108), with a visual NYPD steel door, examine lines, and the Day 3 Tactical Training Unit live-fire drill + Officer Ranking board (`.pe-ext` persisted).

## Adding Another Cut-Content Restoration

1. Create `mods/pe_qol/restored/<feature>/` defining `const PeRestoredModule g_pe_restored_<feature>`.
2. Declare it in `pe_restored.h` and register it with one `pe_restored_module_add(&g_pe_restored_<feature>)` call in `pe_restored.c`.
3. CMake (`mods/CMakeLists.txt`) automatically compiles all `mods/pe_qol/restored/**/*.c` files into `pe-mods`.
