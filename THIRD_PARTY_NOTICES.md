# Third-Party Source Notices

## psy-q-decomp

`src/main/psyq/libspu/SPU_StartDmaRead.c` is adapted from
`src/spu/s_crwa.c` in [sozud/psy-q-decomp](https://github.com/sozud/psy-q-decomp),
revision `6edf9b24721ba02a53eb423b8a7497b82ba0768c`.
Local changes adapt symbols and types to the Parasite Eve codebase. This notice applies to
the adapted source, not to proprietary SDK archives or the game binary.

MIT License

Copyright (c) 2024 the psy-q-decomp contributors

Permission is hereby granted, free of charge, to any person obtaining a copy of this software and associated documentation files (the " Software"), to deal in the Software without restriction, including without limitation the rights to use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies of the Software, and to permit persons to whom the Software is furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice (including the next paragraph) shall be included in all copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.

## PsyZ and SDL

The application links our source fork of [PsyZ](https://github.com/khasinski/parasite-eve-psyz)
and its pinned SDL submodule. PsyZ platform/runtime source is under MPL 2.0;
its `decomp/` directory retains its MIT notice. PsyZ's top-level LICENSE also
identifies unlicensed headers and PSYQ source. These notices remain separate
from the original game's copyright and do not relicense it.

The matching PsyZ sources are available through this repository's pinned
`third_party/psyz` submodule. SDL uses the zlib license, with additional notices
for its bundled components. Desktop packages retain the corresponding license
texts; consult each source file for any additional attribution.

## IBM Plex Sans

`src/main/boot/fonts/ibm_plex_sans.ttf.inc` embeds a subset of IBM Plex Sans Regular,
Copyright (c) 2017 IBM Corp., licensed under the SIL Open Font License, Version 1.1.
The full license text is included at `src/main/boot/fonts/OFL-IBMPlex.txt`.

## Pixeloid Sans (Pixel Sans)

`mods/fonts/Pixel_Sans.png`, the F1 > Font choice "Pixel Sans", is Pixeloid Sans Bold
version 1.0 by GGBotNet ([ggbot.itch.io/pixeloid-font](https://ggbot.itch.io/pixeloid-font)),
drawn at its 9-pixel size into the game's font layout with a one-pixel drop shadow added.
Copyright (c) 2020-2025 GGBotNet (https://ggbot.net/fonts/), with Reserved Font Name
"Pixeloid". Licensed under the SIL Open Font License, Version 1.1; the full license text is
included at `mods/fonts/OFL.txt` and ships beside the picture. As a modified version it does
not use the Reserved Font Name.

## Departure Mono

`mods/fonts/Departure_Mono.png`, the F1 > Font choice "Departure Mono", is Departure Mono
version 1.500 by Helena Zhang ([departuremono.com](https://departuremono.com)), drawn at 11 pixels
into the game's font layout with `tools/fonts/font_sheet.py` and a one-pixel drop shadow added.
Copyright 2022-2024 Helena Zhang. Licensed under the SIL Open Font License, Version 1.1; the full
license text is included at `mods/fonts/OFL-DepartureMono.txt` and ships beside the picture.

## IBM Plex Sans (Plain Sans)

`mods/fonts/Plain_Sans.png`, the F1 > Font choice "Plain Sans", is IBM Plex Sans Regular drawn at
11 pixels into the game's font layout with `tools/fonts/font_sheet.py` and a one-pixel drop shadow
added. Copyright 2017 IBM Corp., with Reserved Font Name "Plex". Licensed under the SIL Open Font
License, Version 1.1; the full license text is included at `mods/fonts/OFL-IBMPlex.txt` and ships
beside the picture. As a modified version it does not use the Reserved Font Name.

## stb_truetype.h

`src/main/boot/stb_truetype.h` is from Sean Barrett's `stb` single-file public domain /
MIT dual-licensed libraries (`https://github.com/nothings/stb`).


## cJSON 1.7.19 — MIT

Copyright (c) 2009-2017 Dave Gamble and cJSON contributors

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in
all copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
THE SOFTWARE.




## miniz 3.1.1 — MIT

Copyright 2013-2014 RAD Game Tools and Valve Software
Copyright 2010-2014 Rich Geldreich and Tenacious Software LLC

All Rights Reserved.

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in
all copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
THE SOFTWARE.



## libwebp 1.6.0 — BSD

Copyright (c) 2010, Google Inc. All rights reserved.

Redistribution and use in source and binary forms, with or without
modification, are permitted provided that the following conditions are
met:

  * Redistributions of source code must retain the above copyright
    notice, this list of conditions and the following disclaimer.

  * Redistributions in binary form must reproduce the above copyright
    notice, this list of conditions and the following disclaimer in
    the documentation and/or other materials provided with the
    distribution.

  * Neither the name of Google nor the names of its contributors may
    be used to endorse or promote products derived from this software
    without specific prior written permission.

THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS
"AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT
LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR
A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT
HOLDER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL,
SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT
LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
(INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.




## libwebp patent grant

Additional IP Rights Grant (Patents)
------------------------------------

"These implementations" means the copyrightable works that implement the WebM
codecs distributed by Google as part of the WebM Project.

Google hereby grants to you a perpetual, worldwide, non-exclusive, no-charge,
royalty-free, irrevocable (except as stated in this section) patent license to
make, have made, use, offer to sell, sell, import, transfer, and otherwise
run, modify and propagate the contents of these implementations of WebM, where
such license applies only to those patent claims, both currently owned by
Google and acquired in the future, licensable by Google that are necessarily
infringed by these implementations of WebM. This grant does not include claims
that would be infringed only as a consequence of further modification of these
implementations. If you or your agent or exclusive licensee institute or order
or agree to the institution of patent litigation or any other patent
enforcement activity against any entity (including a cross-claim or
counterclaim in a lawsuit) alleging that any of these implementations of WebM
or any code incorporated within any of these implementations of WebM
constitute direct or contributory patent infringement, or inducement of
patent infringement, then any patent rights granted to you under this License
for these implementations of WebM shall terminate as of the date such
litigation is filed.



## libcurl

Mod downloads use the operating system libcurl on macOS/Linux, and a pinned static libcurl on Windows.

COPYRIGHT AND PERMISSION NOTICE

Copyright (c) 1996 - 2025, Daniel Stenberg, <daniel@haxx.se>, and many
contributors, see the THANKS file.

All rights reserved.

Permission to use, copy, modify, and distribute this software for any purpose
with or without fee is hereby granted, provided that the above copyright
notice and this permission notice appear in all copies.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT OF THIRD PARTY RIGHTS. IN
NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM,
DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR
OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE
OR OTHER DEALINGS IN THE SOFTWARE.

Except as contained in this notice, the name of a copyright holder shall not
be used in advertising or otherwise to promote the sale, use or other dealings
in this Software without prior written authorization of the copyright holder.

## libchdr

CHD disc images are read with [libchdr](https://github.com/rtissera/libchdr) (BSD-3-Clause,
copyright Romain Tisserand), vendored unmodified in `third_party/libchdr`. It builds
with its bundled LZMA SDK (public domain), Zstandard (BSD-3-Clause), miniz (MIT) and
dr_flac (public domain / MIT-0).

### libchdr license

```
Copyright Romain Tisserand
All rights reserved.

Redistribution and use in source and binary forms, with or without
modification, are permitted provided that the following conditions are met:
    * Redistributions of source code must retain the above copyright
      notice, this list of conditions and the following disclaimer.
    * Redistributions in binary form must reproduce the above copyright
      notice, this list of conditions and the following disclaimer in the
      documentation and/or other materials provided with the distribution.
    * Neither the name of the <organization> nor the
      names of its contributors may be used to endorse or promote products
      derived from this software without specific prior written permission.

THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS" AND
ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED
WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
DISCLAIMED. IN NO EVENT SHALL <COPYRIGHT HOLDER> BE LIABLE FOR ANY
DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES
(INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES;
LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND
ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
(INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS
SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
```

### Zstandard 1.5.7 license (bundled with libchdr)

```
BSD License

For Zstandard software

Copyright (c) Meta Platforms, Inc. and affiliates. All rights reserved.

Redistribution and use in source and binary forms, with or without modification,
are permitted provided that the following conditions are met:

 * Redistributions of source code must retain the above copyright notice, this
   list of conditions and the following disclaimer.

 * Redistributions in binary form must reproduce the above copyright notice,
   this list of conditions and the following disclaimer in the documentation
   and/or other materials provided with the distribution.

 * Neither the name Facebook, nor Meta, nor the names of its contributors may
   be used to endorse or promote products derived from this software without
   specific prior written permission.

THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS" AND
ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED
WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR CONTRIBUTORS BE LIABLE FOR
ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES
(INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES;
LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON
ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
(INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS
SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
```

## FreeType

The translation editor (`localization/editor`) compiles in FreeType 2.13.2 through the `freetype-sys` crate to rasterize translators' CJK fonts, under the FreeType License (FTL).
Portions of this software are copyright (c) 2024 The FreeType Project (www.freetype.org).
All rights reserved.

## zlib

`localization/editor/vendor/zlib` holds the zlib 1.3.2 headers, and the translation editor links zlib through the`libz-sys` crate, under the zlib License. Copyright (C) 1995-2026 Jean-loup Gailly and Mark Adler. The license is in that folder.

## Resident Evil formats and engine references (import and play)

The importer (`mods/import/core`, `mods/pe_src_re1`, `mods/pe_src_re2`, `mods/pe_src_re3`) and the room
runtime (`mods/pe_re_play`) read the player's own Resident Evil discs; the importer's Parasite Eve side
(`mods/import/targets/pe1`, ported from the project's own MIT-licensed
[psxrecomp-decomp-bridge](https://github.com/sirebacon/psxrecomp-decomp-bridge) `tools/pe_assets`)
reads the player's Parasite Eve discs. No game data is included. These projects were used:

**Adapted (tables and layouts ported, with these notices):**

- [biohazard-utils](https://github.com/biorand/biohazard-utils) (MIT, Copyright (c) 2022-2023 Ted John):
  script instruction sizes and signatures (`Bio2ConstantTable.cs`, `Bio3ConstantTable.cs`,
  `OpcodeV2.cs`), item names, message codes (`Room/Msg.cs`), and the model, animation and room layouts
  (`Rbj.cs`, `Edd1.cs`, `Emr.cs`, `Md2.cs`, `Rdt1.cs`, `Rdt2.cs`).
- [BioRand](https://github.com/biorand/classic) (MIT, Copyright (c) 2022-2026 Ted John): how weapons
  are composed onto players (emdui, `TimExtensions.WithWeaponTexture`), RE1 weapon numbers
  (`re1NpcHelper.cs`), RE2 weapon slots, room and door data used to check names.

MIT License: Permission is hereby granted, free of charge, to any person obtaining a copy of this
software and associated documentation files (the "Software"), to deal in the Software without
restriction, including without limitation the rights to use, copy, modify, merge, publish, distribute,
sublicense, and/or sell copies of the Software, and to permit persons to whom the Software is furnished to
do so, subject to the following conditions: The above copyright notice and this permission notice shall be
included in all copies or substantial portions of the Software. THE SOFTWARE IS PROVIDED "AS IS", WITHOUT
WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS
BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE,
ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.

**Used with permission:**

- [bio2-ds](https://github.com/MeganGrass/bio2-ds), a decompilation of Resident Evil 2 Dual Shock, used
  with the permission of its owner, Megan Grass (the repository itself states no licence): the
  script engine's if / else / endif and scheduler (`SCE0.C`, `SCE1.C`), the
  engine flags (`def/FLAG.H`), the zone checks and what each zone kind does (`SCE_AT.C`,
  `def/SCENARIO.H`), the pad's key bits for script key checks (`PAD.C`, `SCE2.C`), the frame's order
  and its every-frame handler (`GAME.C`, `SCE0.C` Sce_scheduler / Sce_work_clr), and item use, item
  scripts and item boxes (`ST_SUB00.C`, `SCE2.C`, `SCE_AT.C`), and enemy placements (`SCE2.C`
  Sce_em_set, `EM_SET.H`), camera cuts (`SCE1.C` Cut_chg / Cut_old / Cut_auto, and Cut_be_set with `MAIN.C` Cut_check), door-lock flags
  (`SCE_AT.C` Sce_Door, Key_flg) and the main hall's door-lock computer (`PC_EVENT.C`), the scripts'
  objects and their fields (`SCE1.C` Work_set / Member_* / Pos_set / Dir_set, `def/SCENARIO.H`
  MEMBER_* and WORK_TYPE_*), the zone the player last touched (`SCE_AT.C` At_sce_no) and the walk to
  a spot with its arrival flag (`SCE1.C` Plc_dest), a work value written into the script
  (`SCE1.C` Work_copy), and the scripts' wall switches and which walls stop the player (`SCE2.C`
  Sca_id_set, `SCA.H`, `SCA.C` Sca_ck_hit, `GAME.C`), the partner hand-over in scenes (`SCE2.C`
  Splc_sce / Splc_ret), the 4th Survivor's start (`TITLE.C` Title_game_init), and each enemy's
  starting life (the `EM*.C` Init functions), and the opening poses for RE2 zombie placements
  and their get-up moves (`EM10.C`, Em10_Init and Em10_mv07).
  The tables in `pe_src_re2_enemies.c` record those values. We also
  consulted `EM_SET.C` (Emd_load_file) for Leon's and Claire's enemy archive routing and
  `EM21.C`, `EM22.C`, `EM24.C`, `EM29.C`, `EM2F.C`, and `EM3A.C` for enemy locomotion.
  `EM10.C`, `SCE0.C`, and `SND.C` were also consulted for zombie sound cues and enemy bank layout.
  The script audit also used its PC port, [khasinski/resident-evil-2-pc](https://github.com/khasinski/resident-evil-2-pc),
  for the system flag the US game sets at boot (`MAIN.C` Init_system, SYS_ALT_DATA_SET), the voice
  flag and the voice wait (`SCE2.C` Xa_on, `SCE1.C` Wsleeping, STAT_XA_VOICE), and the script
  checks for an AND compare (`SCE1.C` Cmp), facing a point (`SCE1.C` Dir_ck, `EM_SUB.C` Goto00_ck /
  Direction_ck), the equipped item's count (`SCE2.C` Sce_Item_cmp), line of sight between two
  objects (`SCE2.C` Sce_em_pos_ck, `SCA.C` Sca_ck_line) and poison (`SCE2.C` Poison_ck), and the
  state commands for healing and poison (`SCE2.C` Plc_heal / Poison_clr), the partner's life
  (`SCE2.C` Evt_next2), the debugger stop (`SCE1.C` Break_point) and the work variables' shifts
  (`SCE1.C` Calc_branch), the script's weapon change (`SCE2.C` Weapon_chg) and effects volume (`SCE2.C` Se_vol,
  `SCE0.C` Sce_work_clr_set), and screen fades (`SCE2.C` Sce_fade_set / Sce_fade_adjust, `MAIN.C`
  Fade_set / Fade_adjust / System_trans) and shakes (`SCE2.C` Sce_shake_on, `LINE_SCR.C` line_trans).
  The rest of RE2's script set was read the same way: floor sounds (`SCE2.C` Flr_set), parenting
  (`SCE2.C` Super_set / Super_reset / Super_on), part fields (`SCE2.C` Parts_set), head turns and aiming
  (`SCE2.C` Plc_neck / Plc_gun / Plc_gun_eff), shadows and colour cycles (`SCE2.C` Kage_set /
  Col_chg_set), the lights, mirror, water, scroll and line moves (`SCE2.C` Light_*_set(2), Mirror_set,
  Mizu_div_set, Sce_scr_move, Sce_line_start / main / end, with `LINE_SCR.C`), door models (`DOOR.C`
  Door_model_set), sprites (`SCE2.C` Sce_espr_control / Sce_espr_task / Sce_espr3d_on(2)), Rbj_reset,
  the map hint (`SCE2.C` St_map_hint), pad vibration (`SCE2.C` Vib_set0 / Vib_set1 / Vib_fade_set with
  `PAD.C` Pad_vib_* / SetPadActData), and the Extreme Battle placements (`SCE2.C` Item_aot_set2 /
  Sce_em_set2).
  `EM20.C`, `EM22.C`, and `EM24.C` were consulted for dog and Licker sound cues.
  For the RE2 story runs we also consulted `SCE2.C` Plc_motion / Plc_dest / Plc_stop (scripted moves,
  and an arrival flag of 0 that still counts, with `SPL_SCE.C`), `SCE1.C` Cut_chg / Cut_old (the
  background-drawn status bit scenes wait on) and `SCE_AT.C` Sce_at / Sce_at_check with `GAME.C`
  (zones checked every frame, for the partner and enemies too). For scenes, `SCE0.C` Sce_rnd_set (the
  scripts' random value and its seed) and `SCE1.C` Sce_rnd / Cut_replace (camera swaps in the switch zones).
  For scripted clips, `SPL_SCE.C` Spl_Scenario and its handlers (which clip bank each plc_motion mode plays,
  looping, double and half speed) and `EM_SUB.H` (the SCE_FLG_* bits).
  `EM_SUB.C` and `EM10.C` were consulted for selecting feeding zombies' room animation.
  `EM10.C` and `EM20.C` were consulted for zombie walk and dog run animation selection in the field.
  `EM21.C`, `EM29.C`, `EM31.C`, `EM33.C`, `EM34.C`, `EM36.C`, and `EM3A.C` were consulted
  for crow, roach and G sound cues and the airborne attack moves.
  `EM23.C`, `EM25.C`, `EM27.C`, `EM2A.C`, `EM2B.C`, `EM2E.C`, `EM2F.C`, `EM30.C`,
  `EM37.C`, and `EM3B.C` were consulted for additional enemy sound events.
  `EM27.C`, `EM28.C`, `EM2B.C`, and `EM2D.C` were consulted for enemy movement
  and attacks. `SCE0.C`, `EM28.C`, and `EM2D.C` were consulted for cues in paired sound banks.
  `EM29.C` and `EM37.C` were consulted for the roach grab and G4 tentacle attack.
  `EM2F.C` and `EM36.C` were consulted for the Ivy appendage's battle moves and G4's final collapse.
  `EM26.C`, `EM27.C`, `EM29.C`, `EM2C.C`, `EM2D.C`, `EM2E.C`, `EM37.C`, `EM3B.C`,
  `EM3E.C`, and `EM3F.C` were consulted for procedural attacks, flinches, and scene-only actors.
  `EM2C.C`, `EM3E.C`, `EM3F.C`, and `JOINT.C` were consulted for scene actor commands,
  reverse playback, completion flags, and movable parts.
  `SCE2.C` was consulted for enemy slot replacement and the killed flags that suppress spawns.
  `EM23.C` was consulted for the Alligator's entrance command, entrance motion, and exit camera
  after a damage defeat, and for the canister's grab, shot, and explosion signals.
  `EM2B.C` was consulted for the final Tyrant's entrance command, damage-gated launcher
  sequence, and persistent defeat.
  `EM2A.C` was consulted for Mr. X's room-specific combat releases and knockdown.
  `EM22.C`, `EM27.C`, and `EM28.C` were consulted for Licker entrances and adult G offspring behaviour,
  including the adult G's summoning animation and the type of enemy it spawns.
  Tables taken from it include the voice tables in `mods/pe_src_re2/world/pe_re2_voice_tables.inc`
  (from `CD.C` and `STAGE1.C` through `STAGE7.C`) and the enemy starting life values in
  `mods/pe_src_re2/pe_src_re2_enemies.c`.

**Consulted for behaviour (no code taken):**

- [OpenBiohazard2](https://github.com/OpenBiohazard2/OpenBiohazard2) (MIT, Copyright (c) 2020 Samuel
  Yuan), a reimplementation of the Resident Evil 2 engine.
- [Bio2ScriptViewer](https://github.com/OpenBiohazard2/Bio2ScriptViewer) (MIT, Copyright (c) 2021 Samuel
  Yuan): RE2 script instruction layouts, used to cross-check ours.
- The reevengi notes (Patrice Mandin) on Resident Evil room files.

If code from a consulted MIT project is ported later, its notice moves to the list above.

## RE2 part effect behavior reference

The cutscene opcode audit consulted [MeganGrass/bio2-ds](https://github.com/MeganGrass/bio2-ds)
to identify the retail part and sprite commands, used with its owner's permission (see above).

## RE2 scenario walks and Kendo's routine

The scenario walk modes in `mods/pe_re_play/pe_re_scd.c` follow the behaviour of RE2's scenario
dispatcher, as studied in [MeganGrass/bio2-ds](https://github.com/MeganGrass/bio2-ds) (`SPL_SCE.C`,
`SCE2.C`, `EM_SUB.C`): turn toward the point, then step a per-actor speed while steering. The speed and
turn values per actor row are the numbers in its `SPL_TBL.H`. Kendo's alternate texture (`SPL.C`
`Spl_chenge02`) is reimplemented in `pe_re_stage.c`. bio2-ds is used with its owner's permission (see above).
## psxrecomp-decomp-bridge — MIT

Adapted: `mods/pe_wardrobe/adapters/pe1/pe1_npc_skin.c`, `pe1_aya_layout.c` and `pe1_disc_layout.c` port the bridge's `tools/pe_assets` costume builder (`build_skin.py`, with `render_models.py`'s `relocate` / `upload_tims` and `retarget.py`'s `to_yxz`) to C, byte for byte; `mods/host/import/pe_imp_pe*.c` port the same tools. https://github.com/sirebacon/psxrecomp-decomp-bridge, under the MIT License.

## Final Fantasy VII model formats — consulted, no code taken

Consulted: `mods/pe_src_ff7/pe_src_ff7_model.c` reads Final Fantasy VII's battle (`ENEMY6/*.LZS`) and field (`FIELD/*.BCX`) models from layouts written down by the Qhimm / FFRTT wiki ("FF7/Battle model format (PSX)", "FF7/Field/BCX"; https://wiki.ffrtt.ru) and by Xeeynamo's ff7-decomp (`BattleModelAnimReadBitStream`, the field model bone, part and animation structures, and the field face texture code that reads `FIELD.TDB`; https://github.com/Xeeynamo/ff7-decomp, AGPL-3.0). Every layout was checked against the game's own disc; no text or code from either was copied. `mods/pe_src_ff7/pe_src_ff7_weapon.c` reads the party's weapons from the same files, where the wiki's battle model page and ff7-decomp (`BattleLoadPlayerModel`, which section holds which weapon; `BattleGetWeaponBoneNumAndInitBones`, that weapon data starts with a bone count) say they are; not yet checked against the disc. No text or code from either was copied.

## Final Fantasy VIII battle models — OpenVIII (MIT)

Adapted: `mods/pe_src_ff8/pe_src_ff8_model.c` poses each FF8 party battle model (`FF8/BATTLE/D*C*.DAT`) in the first frame of its first animation with a decoder ported to C from OpenVIII's `Core/ExtapathyExtended.cs` (the bit reader) and `Core/Battle/Dat/AnimationFrame.cs` (the frame's position and rotation encoding and how each bone's matrix is built from its parent's). https://github.com/MaKiPL/OpenVIII-monogame, under the MIT License:

> Copyright (c) 2019 OpenVIII team
>
> Permission is hereby granted, free of charge, to any person obtaining a copy of this software and associated documentation files (the "Software"), to deal in the Software without restriction, including without limitation the rights to use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies of the Software, and to permit persons to whom the Software is furnished to do so, subject to the following conditions:
>
> The above copyright notice and this permission notice shall be included in all copies or substantial portions of the Software.
>
> THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.

Consulted: the Qhimm / FFRTT wiki's "FF8/FileFormat_DAT" (sections and the skeleton; https://wiki.ffrtt.ru) and roengstrom's ff8-decomp (CC0; https://github.com/roengstrom/ff8-decomp), whose battle posing routine is not yet decompiled. Every layout was checked against the game's own disc.
