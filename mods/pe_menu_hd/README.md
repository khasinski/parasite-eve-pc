# HD Menu Atlas

Replaces the menu/system texture page (`PE.IMG` entry 9, texture page `0x07` at VRAM
`448,0`, CLUT rows `34` and `227–253`) with a 4× HD reconstruction of every glyph
in the resident glyph table: item icons, menu words, menu icons, numbers/marks,
Game Over, and the 32×32 8bpp Aya portrait overlay (glyph `0x47`, tpage `0x87`).

## Requirements

- A mod-enabled build with the PsyZ opt-in full-coverage page-HD renderer changes
  (`Psyz_GpuSetPageHdEx(..., PSYZ_PAGE_HD_FULL_COVERAGE)` from companion PR
  khasinski/parasite-eve-psyz#58: page HD alpha preservation, `hdUV.z = 8` mode,
  page-HD sprite path).
- `internal_resolution >= 2` (4× recommended).
- Generated page images:
  - `menu_page_hd_clean.png` (1024×1024 premultiplied-alpha RGBA material)
  - `menu_page_ref.png` (1024×1024 opaque native-colour reference)

The images are derived from the game's own menu artwork and are not committed to the
repository. Generate them locally from your own USA disc with:

```sh
python3 extracted_assets/menu_atlas_from_disc/extract_menu_atlas.py
python3 extracted_assets/menu_atlas_from_disc/menu_hd/make_menu_atlas.py
```

## Install

Place the two page images in either location:

- `<executable folder>/mods/pe_menu_hd/`
- `<preferences>/mods/pe_menu_hd/`

or set `PE_MENU_HD_PAGE_DIR` to a folder containing them. The mod also looks in the
private build tree path `extracted_assets/menu_atlas_from_disc/menu_hd/menu_page/`.

Then start the game:

1. Press **F1 → Manage mods → All mods** and enable **HD Menu Atlas**.
2. Restart the game.
3. Toggle it later under **F1 → HD Menu Atlas → HD Menu Atlas**.

Expected log lines:

```text
pe_menu_hd: loaded 4x HD menu page (1024x1024)
pe_menu_hd: HD menu atlas active: tpage 0007, CLUT rows 34-253
```

## Atlas layout

- Native source: `PE.IMG` entry 9 raw image at VRAM `(448, 0)`, 64×254 halfwords:
  256×254 4bpp pixels (128 bytes/row), plus the 32×32 8bpp portrait sharing the
  VRAM bytes in texel rectangle `(0,152)–(32,184)`.
- HD material: 1024×1024, 4× native texel coordinates, premultiplied alpha.
- Exact vector trace (v4): every glyph's native palette-index bitmap from PE.IMG
  entry 9 is traced 1:1 into smooth cubic Bézier vector contours with Potrace,
  one colour layer per exact CLUT RGB value from the glyph-table CLUT words (VRAM
  rows 34 and 227–253; row-227 64-colour palette for the 8bpp portrait). No font
  or shape substitutions: the original pixel-font letterforms, gradient ribbons,
  Game Over swash, icons and Aya portrait are preserved with crisp antialiased
  vector edges.
- Detail/sharpness pass (v5): the v4 SVG render is passed through local
  Real-ESRGAN x4plus-anime (ncnn Vulkan) to turn the traced pictograms into clean
  shaded illustrations (guns gain trigger/slide/barrel shading; the portrait gains
  detailed hair/face rendering; icons and lettering gain crisp highlights) while
  preserving the exact layout and silhouettes. The default page is 1024×1024 (4×);
  optional 8× files are generated for `internal_resolution 8`:
  `menu_page_hd_clean_8x.png` + `menu_page_ref_8x.png` (rename to the main
  filenames or point `PE_MENU_HD_PAGE_DIR` at a folder holding them).
- The generator also writes the editable vector source
  `menu_page/menu_page_hd_clean.svg` (1024×1024 viewBox), which can be imported
  into Inkscape or Blender. The mod accepts either 1024×1024 or 2048×2048 pages.
- No page windows: texel `(u,v)` maps directly to the HD page at
  `page_size / 256` pixels per native texel (4 pixels at 1024×1024, 8 at
  2048×2048), so the same single image serves all 92 glyph CLUTs and the portrait.
- The HD material uses premultiplied alpha and full-coverage mode draws that
  authored alpha directly. The native fallback keeps PS1 palette transparency
  (`0x0000` see-through, non-zero palette entries opaque), so item icons with an
  opaque backdrop and Aya's portrait keep their backgrounds.
- CLUT rows 34 and 227–253 are embedded in the page and are never drawn as texture.

## Locked HD asset subsets

Approved HD remaster subsets are kept locally under
`extracted_assets/menu_atlas_from_disc/menu_hd/v4_locked/` (excluded from git;
do not publish game-derived artwork). The authoritative ledger is
`v4_locked/status.json`, with a human-readable summary in `v4_locked/README.md`.

**Compiled atlas version: v5** (final locked-cell rebuild from the
`v4_locked` ledger).

Current lock status: **155 / 155 glyphs locked**, **0 pending**, across 1 locked
main group (11 glyphs) and 31 active locked subgroups (144 glyphs; 64 locked
subgroup revision directories including superseded history).

All 155 glyphs are now locked. The compiled v5 page, release manifest, and
original-vs-v5 A/B sheets are kept locally under
`menu_hd/v5_release/` and `menu_hd/comparisons/`.

Latest lock:
- `03j_beige_box_standard_badges_r3` — rev 3 fix of `0x32` Steal and
  `0x33` Steal on Attack: the right-side tonfa foreground is mirrored
  horizontally in place around its own bbox centre so it points left like
  the original glyphs; canonical 128×48 badge plate and bag/arrow-or-burst
  foregrounds untouched. Other 33 badges carried unchanged from r2.
  Supersedes `03j_beige_box_standard_badges_r2` (kept as history).
- `01i_beige_box_standard_items_r4` — rev 4 rework of `0x16` SP: approved
  HD SP lettering/panel kept; the tile frame is rebuilt at 4× to match the
  original 16×12 opaque item-tile layout values (pale top/left highlight,
  mid bevel, dark right/bottom shadow, original dark-red panel notch and
  bottom beige lip; square corners, full alpha) so the main-menu **Key
  Items** row uses the original beveled tile layout in HD. Other 30 item
  cells carried unchanged from r3. Supersedes
  `01i_beige_box_standard_items_r3` (kept as history).
- `10a_menu_tab_letter_icons_r4` — rev 4 rework of `0x5E` B.P: top B/P
  group rebuilt at 4× to the original 16×16 layout values (brown/olive
  plate footprint `y=1..8`, B plaque `x=2..7`, P plaque `x=8..13`, bright
  letter boxes B `x=3..7`/`y=2..8`, P `x=9..13`/`y=2..8`, old extra period
  removed) while keeping the approved HD lettering style and gauge
  (`y=9..13`); the maintainer's Bestiary crop (`u=2,v=1,w=6,h=8` drawn
  9×12) therefore shows the original B-only layout in HD. Other four cells
  carried unchanged from r3 (including the 0x5C SORT box rework).
  Supersedes `10a_menu_tab_letter_icons_r3` (kept as history).
- `10d_items_armor_ctx_v3` — rev 3 centering of `0x56` ITEM BOX / Items tab
  icon: shifted right +5 px inside the 64×64 cell so the main case body is
  horizontally centered in the 16×16 tile (solid bbox `x=11..51`, center `31`
  vs cell center `31.5`); artwork/palette/alpha and `0x59` Armor cell unchanged.
  Supersedes `10d_items_armor_ctx_v2` (kept as history).
- `07_menu_word_labels_gold_r3` — rev 3 stylistic contour cleanup of `0x93`
  BONUS POINT: smoothed the dark outline top ridge above the `INT` letters to a
  clean flat contour (`x=165..222`, solid outline top `y=12` with matching 51%
  anti-alias row `y=11`); ribbon rows `y10/y11` rebuilt from the smooth ribbon
  gradient. Gold lettering/ribbon silhouette unchanged; other ten cells carried
  unchanged from r2. Supersedes `07_menu_word_labels_gold_r2` (kept as history).
- `07_menu_word_labels_gold_r2` — rev 2 cleanup of `0x94` EQUIPMENT: removed
  the stray outer-tail gold/gray flecks on the Q (pixels to the right of the main
  tail, restored to solid outline RGB `34,29,14`); main Q body, inner tail, text
  and ribbon preserved. Other ten menu-word cells carried unchanged from
  `07_menu_word_labels_gold`. Supersedes `07_menu_word_labels_gold` (kept as
  history).
- `11a_option_command_buttons_v4` — rev 4 rework of `0x62` END box: text layer
  kept and shifted +2 px right to center at 31.5; bottom box replaced the rounded
  bubble with a 4× square beveled frame matching the original 10×5 native
  footprint (`x=12..51`, `y=36..55`) with dark top/left and pale bottom/right
  edges and transparent interior. Other four cells carried unchanged from v3.
  Supersedes `11a_option_command_buttons_v3` (kept as history).
- `10a_menu_tab_letter_icons_r3` — rev 3 rework of `0x5C` SORT bottom box:
  text/backing kept; new 4× square split box matching the original 10×5 native
  footprint (`x=12..51`, `y=36..55`) with filled dark left half (`x=16..31`),
  transparent right half, greenish-gray bottom bevel under the filled half and
  pale beveled bottom/right edges. Other four cells carried unchanged from r2.
  Supersedes `10a_menu_tab_letter_icons_r2` (kept as history).
- `01i_beige_box_standard_items_r3` — rev 3 cleanup of Group 01 item icons on
  the canonical 64×48 item tile: removed the small beige junk artifact at the
  top-right edge of `0x08` (21 old beige border pixels accidentally restored in
  r2), keeping the repaired crate outline/details; other cells carried unchanged
  from r2. Supersedes `01i_beige_box_standard_items_r2` (r2 kept as history).
  Atlas rebuilt (155/155 cells; 154 unique rectangles + identical `0x5F`/`0x86`
  duplicate).
- `01i_beige_box_standard_items_r2` — rev 2 repair of Group 01 item icons
  `0x00–0x1E` on the canonical 64×48 item tile: restored lost foreground
  outline/detail pixels on `0x04` rocket launcher and `0x08` ammo crate; all
  other cells carried unchanged from r1. Supersedes
  `01i_beige_box_standard_items` (r1 kept as history).
- `03j_beige_box_standard_badges_r2` — rev 2 repair of Group 03 equipment
  effect badges `0x23–0x45` on the canonical 128×48 badge plate: restored
  `0x32`/`0x33` sword hilt/pommel + outlines, `0x38` lightning outlines/details,
  and `0x3E`/`0x3F` chest/number outlines from the locked Boogu V2 source
  sprites; all other cells carried unchanged from r1. Supersedes
  `03j_beige_box_standard_badges` (r1 kept as history). Atlas rebuilt
  (155/155 cells; 154 unique rectangles + identical `0x5F`/`0x86` duplicate)
  and re-verified in the real game with HD Menu Atlas active (tpage 0007).
- `01i_beige_box_standard_items` — Group 01 item icons `0x00–0x1E` (31 glyphs)
  standardized onto the locked canonical 64×48 beige item tile
  (`bg_item_tile_hd_64x48.png`): all old/non-standard beige tiles replaced while
  preserving foreground art, positions, palettes and dimensions. `0x02`/`0x03`/
  `0x05` rebuilt from their locked transparent source sprites, `0x06`/`0x10`
  matted with a per-cell beige background model, already-canonical cells copied
  unchanged, and `0x1A` (transparent non-beige number card) unchanged. Supersedes
  01a–01h and the Group 01 part of `14_handgun_motif` (old dirs kept as history).
- `03j_beige_box_standard_badges` — Group 03 equipment effect badges
  `0x23–0x45` (35 glyphs) standardized onto the locked canonical 128×48 badge
  plate (`bg_badge_plate_hd_128x48.png`): 18 old-box cells rebuilt with
  foreground preserved and 17 already-canonical cells unchanged. Supersedes
  03a–03i and the Group 03 part of `14_handgun_motif` (old dirs kept as
  history). Atlas rebuilt (155/155 cells; 154 unique rectangles + identical
  `0x5F`/`0x86` duplicate) and verified in the real game with HD Menu Atlas
  active (tpage 0007, menu screenshot in
  `menu_hd/v4_local/beige_box_standardization/real_game_verify/`).
- `13b_game_over_logo_0x8b_v3ai` — glyph `0x8B` Game Over logo:
  all from-scratch rework samples rejected; V3AI cell locked unchanged
  (480×96 cell, original 120×24 ×4). Group 13 complete; atlas complete
  (155/155 glyphs locked).
- `13a_aya_portrait_0x47_v3ai` — glyph `0x47` Aya Brea 32×32 8bpp
  portrait: V3AI cell locked unchanged (128×128 cell).
- `12d_darkness_0x6b_v3ai` — glyph `0x6B` Darkness battle status icon:
  V3AI cell locked unchanged (64×64 cell). Group 12 complete (0 pending).
- `12c_status_medallions_v3ai_batch` — glyphs `0x6D` Poison, `0x6F`
  Darkness immunity, `0x70` Stiffness immunity, `0x71` Poison immunity, `0x72`
  Defense down, `0x73` Haste, `0x74` Gene Heal, `0x75` Preraise, `0x76`
  Barrier, `0x77` PlayStation Cross button: V3AI cells locked unchanged
  (10 glyphs; 0x77 48×48). Remaining pending: `0x6B` Darkness, `0x47`
  Aya portrait, `0x8B` Game Over logo.
- `12b_stiffness_0x6c_from_0x38` — glyph `0x6C` Stiffness: replaced the
  V3AI zigzag with the locked `0x38` lightning streak pair, matted and stretched
  to 48×49 at `(8,7)` to match the old 49px length; clean radial gray plate +
  clean tinted `0x6A` bevel ring; old zigzag/ring remnants removed. Group 12
  now has 11 pending.
- `12a_confusion_pair_0x6a_0x6e` — glyphs `0x6A` Confusion (V3AI
  unchanged) and `0x6E` Confusion immunity: plain `?` replaced with the
  `0x6A` spiral `?` at original scale/placement; smooth clean radial gray
  interior; red prohibition ring/slash rebuilt without stray red pixels;
  complete bottom dot asset composited on top of the red ring. Group 12 now
  has 12 pending.
- `03e_armor_effect_0x39_rework_r2` — glyph `0x39` Resist Darkness armor
  effect: reopened and relocked with the V3AI `0x6B` sunglasses asset replacing
  the old Boogu glasses (54×21 sprite at (56,13)); prohibition/plate/cell
  preserved. Group 03 complete (0 pending).
- `11d_name_entry_jp_latin_selected` — glyphs `0x63` hiragana あ (v1),
  `0x64` katakana ア (v1), `0x65` Latin capital A (v2): corrected from-scratch
  unified trio selection, dark engraved silver/black style on transparent 64×64
  cells. Group 11 complete (0 pending).
- `11c_v3ai_port_interior_semi55` — glyphs `0x84` Port 1 and `0x85` Port 2
  memory-card port icons: V3AI cells with box interior background set to 55%
  alpha (`140/255`), numeral fill left unchanged (original cream/white),
  border/outlines/stitches untouched; verified in real in-game `Select Slot`
  dialog. Group 11 now has 3 pending (`0x63, 0x64, 0x65`).
- `11b_off_on_progress_v2` — glyphs `0x82` OFF and `0x83` ON memory-card
  progress blocks: from-scratch unified v2 pair (full-bleed opaque 64×32 tiles)
  with OFF junk cleanup/neutral grey polish; verified in simulated 8-block
  `MemCard_DrawProgress` row. Group 11 now has 5 pending
  (`0x63, 0x64, 0x65, 0x84, 0x85`).
- `11a_option_command_buttons_v3` — glyphs `0x60` ALL, `0x61` SEL., `0x62` END,
  `0x66` BS, `0x67` DEF: from-scratch unified buttons5 v3 selected;
  END uses hollow 0x60 box, BS has left-pointing black/gray triangle, DEF
  uppercase staircase baseline in group black/white style. Group 11 now
  has 7 pending.
- `10a_menu_tab_letter_icons_r2` — rev 2 polish of locked lettered tab
  icons: `0x5B` SYS text replaced with clear-Y SYS (fixes SVS-like read)
  and olive-green leftover backing lines between SYS and the controller
  removed. Counts unchanged (5 glyphs, same subgroup slot).
- `10d_items_armor_ctx_v2` — glyphs `0x56` Items tab (v1 hard case with
  open lid + floating inventory material, sample v2) and `0x59` Armor tab
  (female-cut armored suit, sample v2). Group 10 complete (0 pending).
- `10c_stacked_sheets_ctx_v3` — glyphs `0x5F` stacked-sheets icon and its
  duplicate `0x86`: selected in-game-context trio sample v3 (records/files
  tray), unified HD metallic style; both duplicate cells byte-identical.
  Group 10 now has 2 pending (`0x56, 0x59`).
- `10b_tab_pistol_pair_scratch_v3` — glyphs `0x58` Weapon tab and `0x5D`
  Tune-up tab: from-scratch unified pair v3 generated together in one Boogu
  pass (identical pistol in both; `0x5D` adds full wrench behind), bilinear
  resampled into original 64×64 footprints, neutral silver-grey/cool slate
  palette. Group 10 now has 4 pending (`0x56, 0x59, 0x5F, 0x86`).
- `10a_menu_tab_letter_icons` — glyphs `0x57` P.E, `0x5A` ESC, `0x5B` SYS,
  `0x5C` SORT, `0x5E` B.P: retained V3AI bottom icon layers (bars, arrow,
  gamepad, toggle, gauge), replaced text with a unified single-line Boogu
  lettering pass cut into five labels with shared palette ramp
  `#312121 → #9C9C94 → #C6C6BD`, uniform scale/alignment, and text layer
  composited on top of the bottom icons. Group 10 now has 6 pending
  (pictogram/non-lettered icons).
- `09e_full_ammo_f_svg_white_black_rework` — glyph `0x69` full-ammo F
  rebuilt with Python/rsvg-convert from the exact original SVG vector glyph
  (original SVG ×4 scale shown at 128×112, final 32×28 cell): flat white
  `#FFFFFF` inner letter, flat black `#000000` outer outline, transparent
  background, geometry pixel-identical to original native 4× (0 mask diffs).
  Group 09 complete (0 pending).
- `09d_round_label_v3ai` — glyph `0x96` save-slot Round label approved as
  V3AI unchanged (128×32). Group 09 now has 1 pending (`0x69`).
- `09c_base_plus_pts_single_line_rework` — glyphs `0x87` BASE, `0x88` PLUS and
  `0x8A` pts. unified with the single-line Boogu v3 workaround: one generated
  transparent line `BASE PLUS pts.` cut into three pieces and rebuilt into the
  original 4× cells, giving identical typography, weight, outline and bevel
  across all three with shared ramp `#101010 → #948C8C → #ADADAD → #D6D6D6`.
  Group 09 now has 2 pending (`0x96`, `0x69`).
- `09b_ex_badge_v3ai` — glyph `0x95` save-slot EX badge approved as V3AI
  unchanged. Group 09 now has 5 pending.
- `09a_save_slot_labels_rework` — glyphs `0x53` Level, `0x54` HP, `0x55` Time
  unified in v4: shared ramp `#080808 → #7B8494 → #CEDEFF` with smooth
  V3AI bevel gradients, Level/Time vertically aligned to face `y0..27`,
  HP geometry unchanged.
- `08a_small_stat_labels_green_rework` — glyphs `0x7C–0x81` small stat labels
  unified in v7: shared sampled palettes, clean ribbons derived from `0x7E`
  BULLETS / `0x7F` DEFENSE removing horizontal/vertical blend lines and artifacts,
  RANGE spacing tightened around A, ATTACK TT gap reduced to 2px with dark-green
  outline/plate cleanup. Group 08 complete (0 pending).
- `06d_panel_tiles_v3ai` — glyphs `0x68` blank slot tile, `0x78` solid grey
  square, `0x7A` pale horizontal divider bar approved as V3AI unchanged.
  `06_panels_frames_slots` complete (0 pending).
- `06c_panel_barfill_0x48_rework` — glyph `0x48` stat/level bar gradient
  fill slices reconstructed as Sample A native-grid faithful HD: exact 6×7
  column grid (3 gold/olive empty cols, 3 green filled cols), flat 4px columns
  for stretchable fill, sampled original ramps.
- `06b_panel_statbar_0x49_rework_r2` — rev 2 polish of locked `0x49`
  stat/level bar track/frame: removed the faint inner-bottom horizontal
  hairline (residual cavity AA rows y29..30) and 3 stray slant-bottom pixels,
  keeping the sampled dark upper-right panel and right-side geometry fixes.
- `06b_panel_statbar_0x49_rework` — glyph `0x49` stat/level bar track/frame:
  V3AI smooth HD cell with the upper-right panel restored to the original sampled
  dark olive ramp and right-side geometry fixed (right opening y24..31 8px, top
  rail 4px, bottom rail 4px, right cap preserved). Group 06 now has 4 pending.
- `06a_panel_slot_0x46_rework` — glyph `0x46` empty modification/effect slot
  placeholder reworked from scratch with Qwen-Image-2.1 HD V2: smooth beveled
  beige-olive frame, dark mauve recessed slot, diagonal beige wedge.
- `05b_directional_arrow_0x7b_rework` — glyph `0x7B` screen-adjust up/down
  triangle arrow reworked with the Qwen-Image-2.1 V3 smooth HD redraw (clean
  chevron roof + complete centered gold triangle) plus a final halo-free
  defringe matte pass at the original footprint. `05_directional_arrows` is now
  complete (0 pending).
- `05a_directional_arrows_v3ai` — glyphs `0x22`, `0x4A`, `0x4B`, `0x4D`,
  `0x4E` approved as V3AI unchanged.
- `03i_gun_effects_0x32_0x33_steal_rework` — glyphs `0x32` Steal, half attack
  and `0x33` Steal on Attack: `0x32` kept V3AI unchanged; the exact V3AI `0x32`
  green bag was reused on `0x33` (left region `x4..39` spliced, `0x33` burst,
  sword and right plate unchanged). `03_equipment_effect_badges` complete.
- `03h_armor_effects_active_time_rework` — glyphs `0x43` Slower Active Time and
  `0x44` PE Burden Down unified on the standard locked badge plate: `0x43` keeps
  the Boogu V1 half-arrow + outer gauge and V3AI inner bar, with Boogu V3 AT
  given a girthy dark outline and moved to the outer edge (`x4..48, y9..42`);
  `0x44` keeps the full PE outline and reuses the new `0x43` rounded bar design
  recolored to the `0x44` green/red/purple palette (Boogu V2). The V3AI `0x44`
  orange arrow is applied to both.
- `03g_armor_effects_bag_rework` — glyphs `0x3E`, `0x3F`, `0x40` Bag +1/+2/+4
  reworked with Boogu Variant 2 bolder dark-outline `+`/numbers plus unified
  size/color pass and 0x40 crate applied to 0x3E/0x3F.
- `03f_armor_effect_0x3a_rework` — glyph `0x3A` Less Stolen reworked with Boogu
  Variant 2 smooth HD `STEAL` lettering and proper evenly spaced letters, retaining
  gold/yellow + dark red palette; prohibition symbol and badge plate unchanged.
- `03e_armor_effect_0x39_rework` — glyph `0x39` Resist Darkness reworked with the
  Boogu 1 smooth HD glasses design: smooth curved glasses replacing the pixelated
  bottom half, original gold/orange + dark navy/purple palette retained;
  prohibition symbol and badge plate unchanged.
- `03d_armor_effect_badges_v3ai` — armor effect badges `0x37`, `0x38`, `0x3B`,
  `0x3C`, `0x3D`, `0x41` approved as V3AI unchanged.
- `03c_gun_effect_0x30_rework` — glyph `0x30` Counterattack reworked with the
  Qwen-Image-2.1 v1 smooth HD arrow design: anti-aliased gold/orange left-pointing
  arrow + smooth blue stepped shadow tail from the isolated original SVG arrow
  base, composited on the standard badge plate with the locked unified red flash.
- `03b_gun_effect_0x29_rework` — glyph `0x29` Burst Spray reworked: kept the V3AI
  yellow blast asset at exact scale/position, replaced the non-conforming thick
  picture-frame box with the standard locked Group 03 badge plate
  (`bg_badge_plate_hd_128x48`).
- `02a_ammo_markers_v3ai` — glyphs `0x1F`, `0x20`, `0x21` (normal, rocket and
  special/Maeda ammo markers) approved as V3AI unchanged; transparent 64×20 cells.
  `02_ammo_markers` is now complete (0 pending).
- `01h_item_icons_0x1e_rework` — glyph `0x1E` Ammo/stack reuses the locked V3AI
  cell unchanged in layout/lid/tray/stack/tile, with only subtle sharpening pass A
  applied; alpha preserved. `01_item_icons` is now complete (0 pending).
- `01g_item_icons_0x19_rework` — glyph `0x19` Gold object reworked as the superior
  tool glow: locked V3AI `0x0A` Tool wrench geometry/position used as the base,
  recolored gold with a balanced warm aura and top-left rim light, no sparkles
  (variant B minus 2 stars), standard 64×48 beige tile preserved.
- `01f_item_icons_0x05_rework` — glyph `0x05` Grenade-launcher replaced with the
  selected Boogu RG-6 straight-horizontal iteration #2. The gun-only sprite is
  transparent, neutral charcoal grayscale (zero blue), 64×32 (original SVG gun
  bbox 16×8 ×4), centered on the standard 64×48 beige item tile at `(0,8)`.

## Compatibility

- PsyZ keeps one HD texture page active at a time. HD Menu Atlas stands down during
  battles so `pe_hud_hd` can show the battle HUD; the menu page resumes on the next
  field frame. Both mods also draw different pages in the field menu (menu glyphs vs
  the HP/PE status panel), so they cannot both be active there at once until multi-page
  support exists.
- Texture-windowed page draws (the game's `Draw_AllocColorGradient` popup/scrollbar
  tiled swatch) stay on the native page path so the 32×32 texture window is respected
  instead of showing the whole HD page behind popup panels.
- The title overlay's initial Continue/Load memory-card screens are covered by the
  `PE_HOOK_TITLE_FRAME` path, so slots, labels and dialogs use the HD menu glyphs too.
- Language packs still replace menu/dialogue text through `pe_lang`; this atlas only
  redraws the baked menu glyphs, icons and portrait.
- Built from the USA disc layout; Japanese discs are untested.

## Credits

- Parasite Eve and its original menu artwork belong to Square Enix.
