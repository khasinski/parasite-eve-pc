# Porting Wardrobe to Another Game (PE2, RE2, MGS, ...)

`mods/pe_wardrobe/` is split into a **game-agnostic core** (`mods/pe_wardrobe/*.c`, zero `pe1/` includes) and a **pluggable game adapter** (`mods/pe_wardrobe/adapters/<PE_WARDROBE_GAME>/`).

## Quick Checklist to Port to a New Game

1. **Copy the core untouched:** `mods/pe_wardrobe/*.c` and `mods/pe_wardrobe/*.h`.
2. **Create `mods/pe_wardrobe/adapters/<game>/`:**
   - Implement `void pe_wardrobe_game_register_builtin(void)` calling `pe_wardrobe_game_register(&k_host, &k_backend)`.
   - Fill in `PeWardrobeHost`:
     - `game_id` (`"pe2"`, `"re2"`, `"mgs"`, ...)
     - `default_character` & `active_character()` (supports multi-character games like RE2's `"leon"`, `"claire"`, `"ada"`, `"hunk"`, `"tofu"`!)
     - `game_loaded()`, `in_battle()`, `free_field()`, `request_reload()`
   - Fill in `PeWardrobeBackend` *(optional — omit on Day 1 if starting with built-in native outfits)* for runtime custom skin loading & previews.
   - Fill in `PeWardrobeSkinPacker` *(optional — for `F1 > Import` / universal `.glb` source packs)* via `pe_wardrobe_packer_register()`. Reuse `pe_skin_quant.h` (`pe_skin_quantize16`, `pe_skin_atlas_fit`, `pe_skin_build_atlas_4bpp`) for 4bpp PS1 texture repacking & 16-color CLUT quantization!
   - Add `<game>_costumes.c` registering the game's built-in outfits.
3. **Select your adapter in CMake:** configure with `-DPE_WARDROBE_GAME=pe2` (or `re2`, etc.).

## Multi-Character & Multi-Slot Persistence

`pe_wardrobe_profile.c` stores worn outfits per `(character, slot)` in `pe_wardrobe.ini`:

```text
format 1
imported none
worn leon body re2/leon_rpd
worn claire body re2/claire_classic
worn aya armor pe2/tactical_vest
costume re2/leon_rpd
costume re2/claire_classic
costume pe2/tactical_armor
```

Legacy 2-token `worn <key>` lines remain supported for PE1 backward compatibility.

## Multi-Game Pack Manifests (`pack.json`)

| Field | Values | Meaning |
|---|---|---|
| `kind` | `"assets"` *(default)* or `"source"` | Prebuilt binary bundle vs. universal source pack |
| `target_game` | `"pe1"`, `"pe2"`, `"re2"`, `"any"` | Which game can load this pack (omitted `"assets"` defaults to `"pe1"`) |
| `target_abi` | `1` | Binary bundle ABI version (higher values are cleanly refused) |

Use [`mods/pe_wardrobe/adapters/pe1/`](../adapters/pe1/) as the reference implementation.
