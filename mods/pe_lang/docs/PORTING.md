# Porting `pe_lang` & `pe_fonts` to Another Game (PE2, RE2, MGS, ...)

Both `mods/pe_lang/` and `mods/pe_fonts/` are split into **game-agnostic cores** (zero `pe1/` or `pe_game.h` includes) and **pluggable per-game adapters** under `adapters/<game>/`.

## Quick Checklist to Port to a New Game

1. **Copy the cores untouched:** `mods/pe_lang/*.c`, `mods/pe_lang/*.h`, `mods/pe_fonts/*.c`, `mods/pe_fonts/*.h`.
2. **Implement `mods/pe_lang/adapters/<game>/`:**
   - Implement `void pe_lang_game_register_builtin(void)` calling `pe_lang_game_register(&k_host, &k_codec)`.
   - Fill in **`PeFontLayout`**: e.g., PE2 `12×16`, RE2 `14×16×16`, MGS `8×12`.
   - Fill in **`PeLangCodec`**: your game's string terminator (`0xFE` in RE2, `0x00` in MGS) and UTF-8 ↔ native glyph encoder/decoder. *(First-class `"utf8/<key>"` UI entries work automatically even without a native bytecode codec!)*
   - Fill in **`PeLangHost`**: `game_id`, text-table prefix map (`pe_lang_pack_table_with`), and your game's text/VRAM hooks.
3. **Implement `mods/pe_fonts/adapters/<game>/`:**
   - Implement `void pe_fonts_host_register_builtin(void)` calling `pe_fonts_host_register(&k_fonts_host)` to upload PNG font sheets to your game's VRAM font page.
4. **Select your adapters in CMake:** configure with `-DPE_LANG_GAME=pe2 -DPE_FONTS_GAME=pe2` (or `re2`, `mgs`).

## Multi-Game `.pelang` Bundles

Include an optional `game.txt` inside a zipped `.pelang` bundle containing the target game ID (`pe1`, `pe2`, `re2`, `mgs`, or `any`). Bundles without `game.txt` default to `pe1` for full backward compatibility.

Use [`mods/pe_lang/adapters/pe1/`](../adapters/pe1/) and [`mods/pe_fonts/adapters/pe1/`](../../pe_fonts/adapters/pe1/) as reference implementations.
