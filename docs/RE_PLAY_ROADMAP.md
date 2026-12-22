# RE-Play roadmap

The big items left to build, in the order we plan to take them. Each has a short
checklist to start from; when we pick one up, we break it down further (in its
own doc, or here) before building. Tick a box with the commit that closes it.

RE2 rooms are playable in PE. Scripted runs still report skipped commands. PE-style fights happen in
RE rooms through battle phases 0-5. The shared RE code is kept apart from the
PE1 adapter.

Battle checkpoint (2026-12-17)

Rebuild RE2 enemy packs for version 22. Alligator, crow, Mr. X and Super Tyrant
defeats and lethal attacks on Aya need visual review. Battle size uses 100%
independently of field size. Both Alligator defeat paths passed headless tests.
Leon reached the ending. Claire still needs a continuous run past 4-0A.

---

## 1. RE2 playtest and fixes

Play through RE2 in PE and fix what turns up. Everything below this item is
easier to judge after it.

- [x] The scripted run works for any RE-Play game: what only one game knows
      (its disc, starts, story items, how its scripts ask and wait, its
      ending) is that game's entry (tests/pe_re_route_game.h, RE2 first), and
      the run notes which commands ran and what was drawn in each room, then
      picks the few rooms that show all of it (RE_PLAY_PLAYTEST.md, Which
      rooms to play first).
- [x] Run the scripted run on both RE2 discs for the first rooms to play.
- [ ] Run [RE_PLAY_PLAYTEST.md](RE_PLAY_PLAYTEST.md) end to end: Scripts line,
      fades, shake, vibration, weapon change, effects volume, heal and poison.
- [ ] Note which effects that aren't drawn are actually missed (this sets the
      order of item 4).
- [ ] Fix what the playtest finds; re-run the failed lines.

## 2. Finish RE2 battles

Close the open exit checks in [RE_PLAY_BATTLES.md](RE_PLAY_BATTLES.md).

- [x] Phase 4 full wave: `PeTripResult` tracks up to 16 room slots across a
      wave (`pe_trip_add_slot`), `pe_enemy_battle.c` recycles freed dead foe
      slots once their native death animation releases `g_BattleEnemySlots`, and
      `pe_enemy_import.c` reports `battle_foe_died` once the slot is free so
      >7 enemies roll in through the waiting list.
- [x] Phase 4 floor check: verified via disc-backed `pe_re_battle_begin` floor
      isolation test (`test-mod-re-session` on Disc 1 & Disc 2); in-game `1-03`
      verification remains part of Item 1 playtesting.
- [x] Phase 6: live boss roster integration (`pe_re_battle_begin` /
      `pe_re_battle_step` accept `rules->boss` / `rules->joins_boss`, and
      `pe_enemy_import.c` runs `PE_SCRIPTED_FIGHT` through the director so G
      embryos join G while Alligator canister and Tyrant launcher stay armed).
- [ ] S5 / D16: decide between a fixed battle scale and scaled weapon ranges,
      based on how it plays. *(Code currently fixes battle size at 100%
      independently of field size; playtest feel call still open.)*
- [x] The off-screen target arrow: clamped vertically above PE's bottom battle
      HUD (`y <= FIELD_H - 42`) in `pe_re_stage.c` (`draw_marks`).
- [x] G4: positional sound at the off-map anchor — `backdrop_on()` in
      `pe_re_stage.c` immediately publishes the anchored RE2 view matrix,
      projection distance, and PE's standard `Akao_Calc3DPan` depth range
      (`0x100..0x800`) from frame 0 and restores them in `backdrop_off()`.
- [x] G5: place first-frame enemy packs with a fixed map of PE's battle VRAM —
      `pe_vram_reserved()` in `pe_enemy_battle.c` hard-reserves PE1's display
      buffers `(0,0,320,448)`, battle HUD & CLUT band `(0,448,320,64)`, font
      pages `(320,0,192,256)`, and FieldFX pages `(832,256,192,256)`.
      (2026-12-15: no longer needed. Packs moved to the shared texture memory's extra
      pages, and that code is gone.)
- [ ] Check Aya passing behind a foreground object in battle. (T0-7: shared depth rule and `mod-re-depth` added; the look itself is a disc row in `RE_PLAY_PLAYTEST.md`.)

## 3. Scripted enemies and bosses to match retail

Replace the encounter-specific stand-ins with the enemies' own routines. Detail:
"Scripted enemy and boss audit" in [RE2_SCENE_SCRIPTS.md](RE2_SCENE_SCRIPTS.md).

- [x] Port the enemy-owned routines alongside the shared clip sampler: a
      command, clip and completion event for each variant (`start_enemy_routine`
      in `pe_re_scd.c`, exposed through `pe_re_scd_scene_actors`).
- [x] Mr. X entrances (1-17, 2-0C, 2-0D, 5-07, 6-02).
- [x] 4-0A Alligator: the approach clip (move 6), both defeat paths, and the
      camera and input restoration.
- [x] G forms: 5-00 and 5-09 (pods, shell, unfolding), 6-17 (lift), 7-04 (the
      final form and the train).
- [x] 7-02 Super Tyrant: entrance clip through the launcher to the exit.
- [x] Window zombies and the Licker reveals (1-01, 1-0B, 2-04, 2-0E).
- [x] Crows' flight (1-09), spiders mounting and dropping (3-02, 6-13).
- [x] The replay coverage list in RE2_SCENE_SCRIPTS.md (`1-01` Kendo, `1-09`
      crows, `2-04` Licker, `4-0A` Alligator, `7-02` Super Tyrant), verified
      passing with 0 skipped opcodes on both RE2 discs in `test-mod-re-session`.
- [x] Scripted zombie scenes follow RE2's own steps (Routine_0 8, orders 0-4): stand,
      walk to a point, lunge and grab, feed, die. The grab hands the victim the zombie's
      second move set (Kendo's death in 1-01), and spawns borrow move sets the way RE2's
      Model_type 0x80 rule does (`clip_kind`, `pe_re_scd_clip_model`). Not yet: grab
      sounds, blood, the dead body fade, RE2's random walk style and random order.
- [x] Aya held, struggling, let go and killed in fights plays Leon's and Claire's own
      clips (zombie holds front and behind, death while held, her own death),
      by per-game rules (`pe_re_reaction.c`, battle_player_state; RE_PLAY_BATTLES.md
      D37). Lying zombies' holds, the roaches clinging and the plants' catch follow
      (D38; the plants' catch is now a hold in the fight). Knock-downs and throws
      (staggers, pushes to the side, Mr. X's and the Tyrant's throws, G's knock-down
      with getting up by key presses, a dog's kill) and the grabs' and blows' blood,
      sounds and pad shakes follow (D39; `pe_re_feedback.c`). Not yet: the knocked
      player's slide and walls, the alligator, Mr. X's and the Tyrant's kills, crows.

## 4. Draw what the scripts set (PE1 renderer)

The scripts already keep all of this in `PeReScdRun.looks`. PE1 draws none of
it yet. Take them in the order the playtest showed they're missed.

- [x] Per-line screen moves (`pe_re_scd_line`): the picture in strips, each mask
      moved as its middle line (ReHost `screen_lines`). Not seen in game yet.
- [x] Background scroll (Sce_scr_move), as MAIN.C Swap_Cbuff draws it: the
      picture moved down Scrl_y lines and the bottom of the room's scroll
      picture (RDT section 15, pScrl) above it, the masks moving with the
      picture (`pe_re_scd_scroll`, ReHost `screen_scroll`). Not seen in game yet.
- [x] Cut_chg with 0x80: the camera number moves on (the zones and scripts go by
      it) while the picture and view stay, as SCE1.C clears Bg_chg_flg.
- [x] Movie skip and end rules from MOVIE.C (`pe_re_movie.c`): Movie_tbl's
      Cancel 0 movies (R700, R703 and both endings) can't be skipped; others
      take START (or Cross) once 61 movie frames, about two seconds, have
      played, and the opening's second clip (Attribute 0x02) at once. A skipped
      first clip takes the second with it (Init_movie_work). After a movie
      without Attribute 0x08 that ends black (0x40, or any skip), the room's
      picture stays black, actors still drawn, until the next room load or a
      0x08 movie (Movie_end, Set_door); ReHost `screen_scroll` draws it with
      240 black rows. RE-Play counts movie frames by its own 30 Hz frames, and
      RE2 also puts the picture back when the status screen closes, which isn't
      followed here.
- [x] Actor shadows (Kage_set).
- [x] Room lights per camera (Light_*_set and the *2 forms) on actors.
- [x] 3D sprite effects (Sce_espr3d_on / on2): started as Sce_espr_on's sprites
      (now ESP.C's own Esp_call3D in `pe_re_esp.c`), so the existing effect renderer draws
      them and Sce_espr_task ends them. The renderer's sprites face the camera,
      so the 3D direction isn't used. (2026-12-16: the size now follows TRANS.C:
      the record's 16-bit Bit is the effect's Mag, times the first move step's
      Transx and Transy, and effects whose step sets Be_flg 0x200 are sized as
      Esp_trans_3d does, by the projection distance. See item 10.)
- [x] Esp_ctrl (Sce_espr_control): sets the routine on matching effects, which
      the ported ESP_R.C routines then run (`pe_re_esp.c`).
- [x] Player and partner part transforms for attached effects: an effect on
      the player's (0x80 | part) or partner's (0xA0 | part) body, as SCE2.C
      Get_matrix reads it, names the RE2 part's joint on the person's own side
      (part 11, the weapon hand, is the right hand: PL_WEP.C) in
      `PeReEffect.body_joint`; the PE1 stage puts it on Aya's
      bone for that joint (`g_pe1_skeleton`, her last drawn pose). The partner's
      go on the partner part's drawn pose (`pe_re_stage.c`, slot 0xFF), with the
      0xA0 offset in the part's own frame.
- [x] Head turns (Plc_neck) and part edits (Parts_set) on imported actors
      (`pe_re_scd_neck`, `pe_re_scd_part_edits`, `PeReSceneActor.neck_*` /
      `edit` / `part_hidden`, drawn in `pe_re_stage.c`). Aya is PE's own model and
      the partner isn't drawn, so theirs are kept, not shown. Parts_set's fields are
      read as the works' member numbers (0 Be_flg, 11-13 offset, 14-16 angles):
      check that against the game. (2026-12-16: checked against the decompilation.
      Parts_set has its own field numbers, PARTS_* in SCENARIO.H: 0-1 colour, 2-3
      Be_flg, 4-6 angles. RE-Play now reads those; see item 10. Head turns now
      step each frame as EM_SUB.C Rot_neck does: `pe_re_scd_neck_step`,
      `pe_re_scd_neck_turn`.)
- [x] Colour cycles (`Col_chg_set`: stepped in `pe_re_scd_tick`, exposed via
      `pe_re_scd_color_tint` and `PeReSceneActor.color_tint`, applied in
      `pe_re_stage.c`).
- [x] The mirror (Mirror_set: dimmed actor reflections across `mirror.pos` via
      `ReHost.set_mirror` in `pe_re_stage.c`). Mizu_div_set's guessed screen
      ripples are gone (2026-12-17): its count limits the water cells wading
      bodies part, drawn as scene objects.
- [x] Door models (Door_model_set): run where RE2 runs them, in the door files'
      own scenes (item 10, `pe_re_door`). A room's script that runs one draws
      nothing in the room any more. Obj_model_set's scene objects are drawn (2026-12-17).
- [x] `Super_on` / `Super_set` full 3D rotation (pitch and roll as well as yaw
      via PS1 `RotMatrix` order in `pe_re_scd.c`, `PeReSceneActor.dir_x/dir_z`,
      and `pe_re_stage.c`).

## 5. RE2 game features RE-Play doesn't have yet

- [x] A map screen (`pe_re_session_format_map`, `open_map` in `pe_re_play.c`),
      accessible from **Start (Status)** and opened automatically when a room
      script fires `St_map_hint` (`PeReSession.map_hint`), showing visited rooms
      from `Map_flg` and live exits (`visited` / `new`).
- [x] Footstep sounds by floor (`pe_re_scd_floor_surface` reads RDT section 11
      `FLR` zones + `Flr_set` switches; `pe_re_scd_walk_sound` plays the room
      bank's own sound for that floor, walking or running, as SND.C's
      `Snd_se_walk` does). Still approximate: steps are timed by distance walked,
      not by the animation, and standing on an object keeps the floor's sound.
- [x] Partner life (Evt_next2): kept in work words 0xFE/0xFF (SaveData
      Dummy[0] and Dummy1[1] are past the 256 kept), 200 at most
      (`pe_re_scd_partner_life`). Nothing damages the partner yet: battles are
      PE's, and RE2's friendly fire and spits aren't there.
- [x] Map_flg (rooms visited), which also lets Extreme Battle roll its
      placements (`first_visit`).
- [x] Save screen file rows (MEM_CARD.C): the save count (`Save_cnt`, raised
      before the write and taken back on a back-out), the typewriter's area
      (`Save_area` from the SAVE zone's first data byte) and the LeonA /
      ClaireA / LeonB / ClaireB names, drawn as `name/NN/area` from save v4.
      Older saves keep the old row. The screen's look is RE2's too:
      MOJIDISP.C's `msg_space` letter spacing, the cursor (Print14's "&",
      which is the message font's glyph 2) blinking 16 frames on and 16 off
      and starting over on a move, the file names in Mess_print's colours
      (CLUT rows 0x1E0 + 2 x colour from the font TIM: Claire 2, Leon 4,
      colour 0 for an Easy game, "No Data" in 3 on a full card), the panel
      behind the files brightened by fade 3 (additive, Bg_kido up 3 a frame
      to 0x1E, so 3 in 15-bit colour) and Card_blink_head's bobbing
      "Original" / "Arrange" mark while saving. Not done: the mark on the
      load screen (RE2 picks a disc's files on its identity screen; RE-Play
      lists both kinds together), and HUNK, TOFU and Extreme Battle names
      (RE-Play saves only Leon and Claire). A font TIM whose CLUT doesn't
      reach those rows draws every name in colour 0.
      The letters are the left 256 columns of COMMON/DATA/TEX.TIM
      (`re2:effects/core-palette`): ST<n>_FONT.TIM (`re2:font/st1`) is only
      the kanji page, and drew garbled text. A sheet without letters is
      refused and the host's font used. A save from this screen loads and
      resumes: the host compares a section's `min_reader` with the mod's own
      version (docs/SAVE_FORMATS.md), not with 1.
- [x] RE2's load screen on the title (Load from card 1 or 2, Do not load, Now
      loading..., MEM_CARD.C messages 6, 1 and 16): PE's card dialog still runs
      the load, with RE-Play's picture in place of the title's still picture.
      PE's menu uploads that picture 204 lines tall, so the screen's top 11 and
      bottom 9 lines stay black where RE2 shows its background.
- [x] RE2's option screen on the title's Option row (`pe_re_config.c`, after
      CONFIG.C): the list and its five pages (key config, vibration, sound,
      monitor adjust, reset) with CONFIG.TIM's letters at CONFIG.C's places
      (`pe_re2_config.h`, from `tools/re2_config_tables.py`), the cursor's
      pulse, held-key steps (12 frames, then every 4; volume steps of 10 after
      ten), the menu sounds (bank 4: 4, 6, 5) and the moving picture bands.
      The settings are kept in `re_play_config.bin` beside the checkpoint and
      the volumes apply at start. The fades are CONFIG.C's (Fade_set and
      MAIN.C System_trans: a subtracting tile, in from 0x6800 by 0x1800 on
      opening, 0xC00 out and in between the list and a page over the page's
      rows 48 to 190, the whole picture to or from KEY CONFIG and MONITOR
      ADJUST, 0x1800 out on closing), with presses taken only between them.
      KEY CONFIG stands on PADDDSU (a PC pad is analog, Pad_device_now 7;
      PADDU without it) and MONITOR ADJUST on COLOR (Config_lrgb), imported as
      "re2:config/pad", "config/pad_ds" and "config/color" (raw 320 x 240
      15-bit pictures despite the .TIM name). Not yet: the control type,
      vibration and monaural setting changing anything (PE has no rumble or
      panning to give them); Yes to reset on the title closes it, where RE2
      sets SYS_RESET and starts over from the Capcom logo, which RE-Play's
      title doesn't have. Needs a re-import for CONFIG.TIM ("re2:config/ui")
      and the page pictures; without them the words are drawn in the font at
      the same places and the picture pages are black.
- [x] The arrange game's guns (STATUS.C's new game): the SMG in hand with 0xFF
      rounds, and the Gatling Gun and Rocket Launcher in the box, all endless
      as `Tama_ck_i` treats them (0x0F and 0x11 at 0xFF, 0x12 always). Taken
      from the box they mount as real guns: the Gatling on PE's P90 and the
      rocket launcher on the AT4, so their damage is PE's. A gun can't go back
      into the box yet.
- [x] Continue on RE2's title menu: RE-Play's own fifth row under Option, there
      only while a room checkpoint can be resumed. RE2 has no such row, so its
      word is drawn in the font.
- [x] Field ailments: PE clears every ailment and immunity when a fight starts
      and on every way it ends (`Battle_ResetEnemyStats`), so RE2's `Poison_ck`
      sees Aya unpoisoned in RE2 rooms. We keep PE's rule
      ([RE_PLAY_BATTLES.md](RE_PLAY_BATTLES.md), Engine facts).

## 6. Disc-backed verification

Needs a machine with the RE2 discs (the Windows setup). Nothing here is new code.

- [x] Gated `PE_TEST_RE2_DISC` sweeps: the five story routes (Leon A 84 rooms →
      7-00, Leon B 74 rooms → 7-03, Claire A 86 rooms → 7-00, Claire B 97 rooms
      → 7-03, HUNK 30 rooms → 1-1C) and the new-game sweep (`test-mod-re-session`
      on Disc 1 & Disc 2, `test-mod-rdt` on RE1/RE2/RE3, `test-mod-import` on
      Disc 2) verified passing on Windows.
- [x] Audio cue coverage over every room and player variant
      ([RE2_AUDIO.md](RE2_AUDIO.md), plan step 6), on both discs: 252 room
      variants scanned (`4043` room sounds, `96` core sounds, `294` Leon + `609`
      Claire XA voices, `3` core effect banks), `33/33` fired SE cues and `4/4`
      disc-player XA cues resolved with 0 missing on both Disc 1 and Disc 2.
- [x] Common and room effects labelled from their pictures and the decompilation (RE2_SCENE_SCRIPTS.md,
      "Effect labels").
- [ ] Their colour, blend and timing compared with retail footage (none available yet).
- [ ] Aya's grab, knock-down and death clips, and their sounds, blood and shakes
      (RE_PLAY_BATTLES.md D37, D38, D39). What the tests cover:
      `test-mod-re-session` (`test_player_reaction`) checks the game-neutral rules: which
      move set and moves each state picks for standing and lying zombies, front and
      behind, the roaches and the plants, a borrowed move set, her own death, and that
      a missing clip, an enemy with no rules or a game with no rules shows nothing;
      `test_player_struck` checks each knock and throw, the steps played twice as fast,
      G's down time by life and presses, the dog's kill and a battle built before the
      later fields; `test_battle_feedback` checks which sounds, shakes and blood each
      state and blow starts, once each, and the pad's motors stepping.
      What no test covers yet: the fight's side (`pe_enemy_battle.c`: when she counts
      as held, let go, struck or killed, her facing, keeping her in place while struck,
      the plants' hold timer and squeezes) runs
      only inside Parasite Eve, and nothing here has an automated check for it; and
      whether the clips show at all needs the RE2 move sets imported and the room shown
      behind the fight. Check on the disc with the playtest lines in RE_PLAY_PLAYTEST.md
      ("Held by a zombie", "Killed", "Held by roaches or a plant", "Knocked about",
      "Grab and hit feedback"). The enemy sound sets' tables (`soundtable/enemyNN`) now have
      synthetic and real-disc importer coverage in `mod-import` (`test_enemy_sound_tables`).

## 7. Portability clean-up

Keep the shared code usable with any host game. The host and guest model is in
[CROSS_GAME_HOSTING.md](CROSS_GAME_HOSTING.md).

- [x] Source readers and the import menu use only the neutral mod API. The
      guard covers every `pe_src_*` reader and rejects `pe_mod_host.h`.
- [x] The shared and guest layers link with no host (`test-host-free-link`).
- [x] Rename the RE2-specific names in shared code ("RE2 title menu",
      `open_re2_load_screen`, the RE2 new-game actions in the title).
- [x] Keep the portability guard and `CheckRePortability.cmake` passing.
- [x] A second host adapter, or a stub one, to prove the `ReHost` boundary
      ([RE_HOST_ADAPTERS.md](RE_HOST_ADAPTERS.md)).

## 8. Disc-backed on-demand loading (replace bulk extraction)

Move the importer store (`mods/import/core/pe_imp_store.c`) from bulk
extract-once unpacking to on-demand reads directly from the player's mounted
disc images / folders, keeping the neutral in-memory types and existing
`pe_src_*` / `pe_re_play` interfaces intact
([CROSS_GAME_HOSTING.md](CROSS_GAME_HOSTING.md)).

- [x] Index-only disc scan: `pe_imp_scan()` writes only `discs.json`,
      `sources.json`, and `catalog.json` (zero unpacked `<sha>/<dir>/*` files
      on disk), records `(disc label, file path, reader format)` per asset, and
      probes `.STR` movies in at most 64 sectors (`pe_imp_disc_probe_str`)
      instead of reading multi-megabyte video files during scan.
- [x] Pooled `PeImpDisc*` handle cache (`mods/import/core/pe_imp_disc_pool.{h,c}`):
      per-thread 8-slot LRU pool with `stat()` size/mtime and catalog-save
      invalidation for fast on-demand reads across multi-disc games and paired
      files (`.RDT`/`.BSS`, `.EMD`/`.TIM`, `.VH`/`.VB`).
- [x] Disc-backed `pe_imp_catalog_*` resolution in `pe_imp_store.c`: decode the
      requested item on demand through its `PeImpReader` with a bounded
      per-thread hot-file cache (4 slots, up to 2 MB each), falling back
      transparently to legacy extracted store folders when `discs.json` or the
      disc image is unavailable (`mod-import`, `mod-rdt`).
- [x] Lazy build-on-first-use for expensive host-format packs (costumes and PE1
      battle enemy packs via `enemy_ensure()`) and updated `F1 > Import`
      (`mods/pe_import`) descriptions, signature bump (`store disc-backed-1`),
      and handle-pool cleanup (`pe_imp_catalog_release()`).
- [x] Incremental sector-by-sector playback streaming for `.STR` movies and
      interleaved CD-XA audio (`PeImpMovieStream`, `pe_imp_catalog_movie_open`,
      `pe_imp_disc_read_str_sector`): `pe_re_stage.c` streams video frames and
      XA PCM directly from the disc image in a bounded ~75-sector lookahead
      window without buffering the full `.STR` file in RAM, falling back
      transparently to legacy extracted `movie.bin` stores (`mod-rdt`).

## 9. Keep hosts and guests apart

One relationship, host and guest ([CROSS_GAME_HOSTING.md](CROSS_GAME_HOSTING.md)).
A new host, such as the RE2 PC port, writes only adapters. A new guest, such as
PE1, writes only a reader. On our side, done: the host-free link and the mod
framework's core (`pe_mod_core.c`, `pe_mod_menu.c`, `pe_mod_panel_core.c`,
`pe_save_core.c`). Shared code needs no host mod (checked by the portability
guard and the link test). Guest rigs name joints and the host supplies its
skeleton; enemy sizes come from the guest's frame and the host's person height;
neutral move picking (`pe_imp_enemy_pick_moves`) and custom host balance
(`pe_imp_enemy_guess_with`) are split from PE1's defaults; and
`CheckRePortability.cmake` accepts per-host forbidden lists (`-DHOST_RULES`).
PE1's SDL3/PsyZ renderer (`pe_mod_panel.c`) and card-tail wrapper (`pe_save.c`)
remain PE1's backend; the remaining open checklists in `CROSS_GAME_HOSTING.md`
belong to a future second native port or a new guest reader.

## 10. Match the decompiled game

RE2's decompilation (khasinski/resident-evil-2-pc, used with permission) settles what
RE-Play used to guess. `tools/re2_decomp_tables.py` reads it and writes
`mods/pe_re_play/pe_re2_decomp.h` (opcodes, record sizes, SCENARIO.H constants) and
[RE2_SCRIPT_COMMANDS.md](RE2_SCRIPT_COMMANDS.md) (every command, its decompiled function,
and whether RE-Play's handler was checked). `test-re2-decomp` keeps RE-Play's sizes and
citations in line with it. The game itself is still Capcom's.

- [x] Generate the opcode numbers, record sizes and constants; RE-Play's opcode and
      member numbers come from the generated header. Endif's size was 1, the game's 2.
- [x] Parts_set reads PARTS_* fields (it read MEMBER_* numbers).
- [x] Doors play RE2's door files' own scenes (the 3D door as you pass through):
      `pe_re_door` runs the file's script (DoorScene SCN0) on the script
      interpreter as tasks 10-13 at 60 frames a second (`pe_re_scd_door_start` /
      `pe_re_scd_door_tick`), with DSce_work as Door_init sets it; its
      Door_model_set places the file's models (`re2:doormodel/<nn>`), its Se_on
      plays the file's sounds, and `ReHost.door_scene` draws them from the door's
      fixed camera with its three lights (`pe_re_stage.c`, after DOOR.C Door_Trans
      and DoorSort). Door_type 6 (no door), a door with no scene imported, another
      game or a host without `door_scene` still fade through black. To check in
      game (RE_PLAY_PLAYTEST.md): the picture, the camera, the timing, which sound
      plays (sound n is taken as wave n + 1, a guess), and the locked-door message
      (Dtex 0x32 and 0x34), which isn't drawn. Not copied: attr2 0x2000's z scale
      and 0x20's subdivision.
- [x] People's scripted walks (Plc_dest) play the clips Spl_sce04-09 play: the walk,
      run and idle from sub bank 0, the back steps (modes 7 and 8) from the actor's own
      bank (moves 0 and 1), forward. The scene told the host only a move number, which
      it read from the start of all three of the model's move sets run together, so a
      walk could play the back step (people walking backwards, as in Kendo's scene).
      Scene actors now carry the bank, and the enemy reader also catalogs each set as
      `re2:enemy/emNN/own`, `/sub0` and `/sub1`; a Model_type 0x40 person's own bank is
      the player's moves (EM_SET.C). Not copied: HOLD_STEP repeating a back step.
- [x] Every case in `pe_re_scd.c` names its decompiled file and function, and every
      command RE-Play handles is marked matched or approximate in
      `tools/re2_command_status.tsv` (44 matched, 92 approximate on 2026-12-16);
      `test-re2-decomp` fails when either is missing. Fixed on the way: Set only
      clears, sets or flips (0, 1, 7), and Work_set clears the work's speeds.
- [x] 3D effect size (Sce_espr3d_on / on2, and Sce_espr_on's): Mag is the record's
      16-bit Bit (0 draws nothing, as in the game), scaled by the first move step's
      Transx / Transy (`pe_imp_re2_effect_motion`); a step with Be_flg 0x200 draws
      at the projection distance's scale (TRANS.C Esp_trans_3d). The move routines
      and child effects now run (see the adapter item below).
- [x] Head turns (Plc_neck): each mode sets Neck_flg as the game does, and the head
      turns toward its aim at the record's speed each frame, within 0x200 aside and
      0x138 up or down (EM_SUB.C Rot_neck); nods (mode 3) and shakes (mode 4) play,
      and Plc_ret lets the head come back. Not copied: mode 6 picking a target.
- [x] Which arm an attached effect sits on (SCE2.C Get_matrix).
- [x] Mr. X's and the Alligator's entrances, checked against the decompilation:
      Mr. X runs the scene routine his Type picks (EM2A.C Em2a_117, 30a, 602,
      507, 20d and 612) frame by frame, and the Alligator runs Em23_ent (its cuts,
      letterbox and hand-off). Clip lengths come from the host (clip_frames).
- [x] Moves that carry the body: the importer keeps each RE2 move's travel
      (Animation v2, PeImpMove.speed) and the stand-ins move enemies by it as
      Spd_get and Add_speedXZ do (clip_speed). Mr. X's Em2a_604l and Em2a_604c
      (Type 4 and 5) now walk the room's moves, and Mot_play_sp carries Mr. X
      and the Alligator through their own moves.
- [x] The partner as a work: Sce_em_set's Em_no 0xFF (Ada, Sherry, Ben...) fills
      work 1, as SCE2.C does (Em_no + 2), and a zone on G.pEnemy[n] goes with work
      n. Plc_dest walks the partner as a person (Subpl rows, Spl_sce04-09) and
      Plc_motion plays its clip; it is drawn, as its placement's slot 0xFF, while
      a script moves it (`partner_dest`, `pl_motion[1]`).
- [x] The partner idle and following (2026-12-16): Spl_Init's routine by Type
      0x400 (follow, Spl_auto) or not (Spl_sce06 idle on sub bank move 2), with
      STAT_SUB_PLAYER cleared for 0x41, 0x43, 0x45 and 0x4F; Plc_ret, Splc_ret and
      Splc_sce reset it. `pe_re_scd_partner_follow` runs SPL_AUTO.C's Aida and
      Sherry routines (idle, walk, run, face the player, step back, turn to the
      goal) with their distances, turn speeds and timers, the goal at the nearer
      of Spl_r_pos's two points beside the player, and a third off in deep water.
      RE-Play's own: speeds from the Subpl rows rather than the clip's root
      motion, no enemy-aware routines or routine 3 (her enemies are in PE's
      battles, where she isn't), and no Sca_info wall turns or Sherry's far
      crouch.
- [x] The partner's routes (2026-12-17): the room's walking areas (RDT section
      12, pBlock) steer her walk, run and back steps as ROOT_CK.C's Guide_check,
      Root_ck and kara_rootck2 do (read for behaviour): in the goal's own area
      straight at it; in another, the shortest route through the areas' doorways
      looked at every seventh frame (a doorway's middle, with RE2's mixed measure:
      the steps to each doorway along x and z kept to 16 bits, the last two legs
      straight at an eighth), eased 800 back when she meets the doorway side-on,
      and on to the next doorway when the line there passes inside this one less
      800 at each end. A goal outside every area becomes the player's own spot
      (Spl_Root_ck_sys). Kept as RE2 has them: a better route found mid-search
      measures that depth's next doorways from the route's second area. Not
      taken: the sight line to the player (Status_flg 0x800, nothing reads it
      here) and Type 0x1000 / 0x4000's skips; the cross product is in full
      precision where the GTE's may clip.
- [x] Wading (2026-12-16): the water zone's surface (Sce_Water, G.Player.Water)
      goes to the host each frame (`ReHost.set_player_water`), and her walk, run
      and back steps lose a third while Water < Ground - 500, as PLAYER.C
      pl_mv01-03 (and SPL_AUTO.C for the partner). PE's step stands in for Spd_x.
      The walk's ripples were already there (`player_wade`).
- [x] Route the seven remaining approximate commands through the command table (the notes in
      RE2_SCRIPT_COMMANDS.md say how each differs).
- [x] Run the decompiled handlers behind an adapter (2026-12-17): `pe_re_play/pe_re_sce.c`
      holds SCE0.C's Sce_scheduler_main (and DOOR.C's Door_scheduler_main for tasks
      10-13), SCE1.C's Event_init / Event_exec and 48 command functions as
      decompiled, in RE2's Sce_jmp_tbl: control flow (if/else, sleep, for, while,
      do, switch, goto, gosub, break, events), flags (Ck, Set, Cmp), work (Save,
      Copy, Calc, Calc2, Work_copy) and SCE2.C's Sce_espr_* effects. Commands not in
      the table run RE-Play's own case in `pe_re_scd.c` (`PeReSceHost.step`); door
      Aot and model sets stay there. HOST lines mark the differences: Wsleeping asks
      the host about voice, division by zero gives 0, loops and switches can't run
      off the script, and a command too short to fit does what RE-Play's reader did.
      Adding a command: paste its function and add its line to Sce_jmp_tbl;
      `test-re2-decomp` checks the table against the names and statuses.
- [x] Second pass (2026-12-17): 30 more commands run as decompiled, 78 in all. The
      work commands (Work_set, Speed_set, Add_speed, Add_aspeed, Pos_set, Dir_set,
      Member_set/set2/copy/cmp/calc/calc2) work on RE2's ENEMY_WORK fields: a work's
      fields are loaded from `PeReScdRun.works` into a view laid out as EM_SUB.H when
      a command touches it and written back after, so byte fields and the carry into
      the next byte are RE2's own. Also Sce_rnd, Cut_auto, Plc_flg, Plc_rot, Plc_gun,
      Plc_gun_eff, Sce_key_ck, Sce_trg_ck, Sce_fade_set, Sce_fade_adjust,
      Sce_line_start/main/end, Sce_scr_move, Mirror_set and Vib_set0/1/fade_set, with
      HOST callees for MAIN.C Fade_set/Fade_adjust, LINE_SCR.C and PAD.C that write
      RE-Play's looks. G.Status_flg is the status flag group's word, with
      STAT_CAM_LOCK as RE-Play's camera lock.
- [x] Third pass (2026-12-17): 13 more, 91 in all. The six light commands run on
      LIGHT_CUT_DATA loaded from the room's light table (RDT section 9) with the run's
      edits laid over it, and a change is kept as an edit; Col[3] is the ambient colour.
      Cut_chg, Cut_old and Cut_be_set run on Sce.Cut_old (now the run's `cut_old`) and
      the room's VCUT table (section 8), with a HOST Cut_change into RE-Play's camera.
      Aot_set, Door_aot_set and their four-corner forms run on G.Sce_aot, a view of the
      run's zone slots that goes back through zone_set. Cut_replace, the Item sets,
      Aot_reset and Aot_on stay RE-Play's: they rewrite the zone and camera records in
      the script itself, which RE-Play's zone code reads from the importer instead.
- [x] Fourth pass (2026-12-17): the eight player motion commands, 99 in all. Plc_motion,
      Plc_dest, Plc_neck, Plc_ret, Plc_cnt, Plc_stop, Splc_ret and Splc_sce run as SCE2.C on
      the work view, which now carries Life, the neck (Neck_flg, Neck_point, part 8's speeds
      kept in the run's looks) and Set_flg_no. A new host hook, `motion`, then lets RE-Play's
      own motion follow the fields they set: the clip, the walk to Dest_x/Dest_z with
      Spl_sce04-09's steps, the stop, and the partner's idle. RE2 now writes an enemy's
      Routine word on Plc_motion and the Type bits on Plc_ret, as the game does. The model set
      commands stay RE-Play's for now: they need RE2's model memory (TMD, matrices, shadow work),
      which RE-Play keeps in its own look tables.
- [x] Item sets (2026-12-17), written as RE-Play's own code to RE2's behaviour rather than
      copied: Item_aot_set, Item_aot_set_4p and Item_aot_set2 now put a taken item's object
      model away and give an untaken one its action byte (bit 2 puts it away until picked up).
      The model set commands stay as they are: matching them needs RE2's model data, part
      matrices and colour tables, which RE-Play's looks don't hold yet.
- [x] Sound (2026-12-17), RE-Play's own code: a script's music fade out (Sce_bgm_control
      command 5) now lowers the song over 90 frames and then stops it, as the game does,
      instead of stopping at once. Se_on stays as it was: the tone's pitch, volume and 3D
      position need per-voice controls that RE-Play's effect player doesn't offer yet.
- [x] Enemy sets (RE-Play's own code, written to SCE2.C Sce_em_set and SPL.C Spl_Init): a new work starts with no neck turn from the one it replaces; a scene enemy (Type 0x4000) holds its head still and the partner's eases back straight at 0x60 a frame; the partner's route count starts at her work number, so her first route frame looks the route up. Mr. X's and the alligator's scene routines were already followed step by step.
- [x] Model sets (RE-Play's own code, written to SCE1.C Obj_model_set, Super_set and Super_on): a scene object rides the parent its record names; an object on an object follows that one's world matrix, while a person or enemy parent hands over only its own place and turn, as RE2's matrices do; an object with no mesh in the room's object model table stays off. Part parents (Sup_no bit 7) still ride the whole body until the host gives part matrices.
- [x] Body-part parents (RE-Play's own code, written to SCE1.C Super_set and Super_on): a work put on a part of a person's or an enemy's body (Sup_no bit 7) takes that part's world matrix from the host's new `part_matrix` hook, asked again each frame (and by `pe_re_scd_refresh_parts`, for a renderer once its poses are set). Where the host can't place the part, or no host fills the hook yet, it rides the whole body as before.
- [x] Body parts in the game: the PE1 host answers `part_matrix` (ReHost.part_matrix) from what it last drew. The partner and the enemies are RE2's own meshes posed part by part, so their parts give a whole matrix; the player is Aya's own rig, so her joint for that RE2 part gives the place and the body keeps its turn. Super_set and Super_on now match.
- [x] Floor switches (RE-Play's own code, written to SCE2.C Flr_set and SCE_AT.C Floor_check): Flr_set switches the floor word's 0x80 of a record the room has, and the footstep floor is found as Floor_check does it, last record first, with switched-off records passed over and the box's far edges included. Evt_next2 already matched (the partner's life words are her only life here).
- [x] Script timing (RE-Play's own code, written to SCE1.C Aot_on, Cut_replace and Item_aot_set and SCE2.C Movie_on): Aot_on runs an event, flag or water zone inside the command, so the next command sees the flag and the event's task runs that frame; doors, items, messages, saves and the screens still act after the frame's scripts. Movie_on lets the script go on, and the movie plays once every task has had its turn. Cut_replace looks the camera's switch zones up again only as RE2 does, so swapping away the camera it's on leaves no switch zones until the next camera change. An item zone whose item was taken when its Item_aot_set ran is Nothing from then on, whatever the flag does later. Cut_replace, Movie_on and both item zone forms now match.
- [x] Items, map hint and room moves (RE-Play's own code, written to STATUS.C Set_item and Search_item_id, SCE2.C St_map_hint with GAME.C's status screen steps, and ROOM.C Replace_rdt): a script's Item_get always takes a new slot, keeps the count as a byte and puts the two-slot weapons first; Keep_Item_ck finds an item whatever its count; St_map_hint waits for messages and the fade, fades out, holds black while the map shows, and fades back in with the stops RE2 keeps; Rbj_reset drops the room moves Rbj_set_flg names. Weapon_chg sets Type as RE2 does. Item_get, Keep_Item_ck, St_map_hint and Rbj_reset now match.
- [x] Poison and script-set doors (RE-Play's own code, written to PLAYER.C Player_move, SCE2.C Plc_heal, Poison_ck and Poison_clr, and SCE_AT.C Sce_Door and Sce_Save): RE-Play keeps RE2's poison itself, set by the host's poison and kept after PE clears it at a fight's end, draining a point of RE2's life every 31 frames until a heal. Aot_on on a door that opens or a typewriter stops the game inside the command, as RE2 does. Plc_heal, Poison_ck, Poison_clr and Aot_on now match. Still approximate: sound, music, colour, door model, water strips and weapon draw need the host; Goto00_ck needs libgte catan; Sce_em_set and the Extreme Battle rolls need RE2's enemy routines and their random draws.
- [x] The approximate ones (RE-Play's own code, written to SCE2.C Weapon_chg and Se_on, DOOR.C DoorSort, OM.C's colour and texture change and SND.C Snd_se_stad and Snd_se_call): Weapon_chg with a weapon the player doesn't carry, or Id 0, leaves the equipped weapon with no pocket slot, so Item_cmp counts 0 until the player picks one (only the hand's model differs now). A door model with attr2 0x2000 is squeezed each frame by Sce_work[0], a corner as many times as its triangles share it, and with 0x20 each textured triangle is cut into an 8x8 grid drawn at the parent's depth. Col_chg_set and Obj_model_set slots step as RE2's colour and texture change (block, once, round, up and down), not while Stop_flg bit 27 holds the objects, and a texture slot starts as Tex_chg_init does; the block is kept for the host, since scene objects aren't drawn yet. A flat sound plays at its tone's VAB volume and each tone at its lowest note, through a new pitch option on the field audio service. Still approximate: a 3D sound's volumes, water strips, the music fade's sequencer ticks, Goto00_ck's angle (libgte catan), Sce_em_set and the two Extreme Battle rolls.
- [x] Placed sounds and the game's own tables (RE-Play's own code, written to SND.C Snd_se_3D and Snd_se_call, SCE2.C Se_on and EM_SUB.C Direction_ck): Capcom's LRVT, PANVT and Div_prim_coord are found in the player's own RE2 program at import time by length, byte sum and FNV-1a 64 hash (the importer's exe-tables reader keeps only those fingerprints, never the data) and handed to RE-Play as the room logic `re2:tables/exe`. A 3D sound now takes its two sides from the camera the host shows (the new `ReHost.camera_view`), the sound's place, the distance and any sound wall in the way, and plays in stereo at its tone's pitch through the field audio's new `play_clip_voice`. Direction_ck now cuts its slope towards zero as RE2 does. Still approximate: libgte catan's rounding (Sony's code), the music fade (libsnd's decrescendo, Sony's code), the water strips (RE-Play doesn't draw scene objects), the weapon in hand (the PE1 host shows only weapons Aya carries), Sce_em_set and the Extreme Battle rolls (RE2's enemy routines and their random draws, while RE-Play's enemies are fought in Parasite Eve's battles). With PE_TEST_RE2_DISC, the session test says whether each of the three tables was found on that disc.
- [x] Show RE2's own weapon model in the player's hand for RE2 weapons (Weapon_chg, carried or set by a script): RE-Play names the model as Pl_weapon_ch loads it and asks the host to hold that look; the PE1 host passes it to the Wardrobe's new weapon look service, which draws it in place of the chosen look and lets go for Parasite Eve weapons or when RE-Play stops. Needs the RE2 weapon models imported and the Wardrobe mod on.
- [x] Empty the player's hand for a script's Weapon_chg 0 until the player picks a weapon: the host's new hand_empty and hide_weapon hooks; the PE1 host asks the Wardrobe's weapon look service to draw no weapon in the field (battles keep it).
- [x] Show RE2's model in the field whatever kind of weapon the player holds, so a script's knife shows while Aya has a gun (the Wardrobe holds a look of another use as its own kind): Weapon_chg matched. The menu's "RE2's knife" switch (on at first) keeps Aya's own weapon in place of the knife while it's undecided which she keeps.
- [x] A "Skip doors" switch in RE-Play's menu (off at first, not RE2's own): a door cuts to black, the next room goes up and fades in, with no door scene and no door sounds.
- [x] Draw scene objects for any game (RE-Play's own code, written to OM.C Om_trans, SCE1.C Obj_model_set, MIZU_SYS.C and SCE2.C Mizu_div_set): the core builds a game-neutral list each frame (`pe_re_scene_object.h`: each object's model, matrix, place, light point, look, hidden faces, and finer surface pieces) by the rules of the game being played (`pe_re_objects.c`, one `PeReObjectRules` per game, RE2's first; a game with no rules sends nothing), and the host draws it through the new `ReHost.set_scene_objects`. RE2's rules: placed objects show while their place is in the shown camera's area (or always with Be_flg 0x10), Id 2 objects 900 higher, see-through and unlit by their attribute; a water object's quads show cell by cell, and a body standing in a shown cell (player, partner, Id 2 objects, enemies, up to Mizu_div_set's count a frame) swaps that cell for RE2's 13 see-through pieces from Div_prim_coord, found in the player's own program. The PE1 host draws them with the room's light at each object's light point. Mizu_div_set stays approximate (libgte's sine table).
- [x] Scene objects' colour and texture changes (RE-Play's own code, written to OM.C Tex_ctr, Col_chg and Tex_chg): the list now says when an object's colours swap (every face on a palette row whose first 16 colours come from block n of the row its first quad, else first triangle, uses) and when a block of its texture swaps (a face inside the first page's top-left 64 by 64 texels reads the block n steps on, four down then to the right). The PE1 host holds the object's texture once more with a palette row per block, as many as fit, and moves the texels of the faces in the block. A texture change from VRAM's own corner (step 0's first form) isn't drawn, since it reads the screen.
- [x] Two scrambled-picture risks in those changes fixed: a colour change now counts its blocks from where the object's palette starts on its VRAM row (the face's palette word), and a block outside the palette keeps the object's own colours that frame instead of drawing the wrong ones; a texture change now shows on every object that shares the changing object's picture, as RE2's one VRAM page does (Sce_model_init gives back-to-back models naming one picture the same page), even when the changing object isn't drawn. Shared pictures are found by matching the models' texels and palettes, which isn't checked against a disc.
- [x] Memory leak check (game-neutral): every RE-Play test run under AddressSanitizer/LeakSanitizer left nothing behind. Reading every allocation found three: a 4th Survivor start that failed after loading kept the room's script and item names (now ends the session); the script copy that Work_copy writes into stayed after the session ended (now let go in pe_re_session_end); the PE1 host's climb down kept a too-short jump row and could read as still climbing (now cleared before the fallback and on failure). `-DPE_SANITIZE=ON` builds with the leak checker; the scripted run (mod-re-route) now reports rooms that keep more memory on every visit and memory still in use after the session ends, which a leak checker can't see. (2026-12-17: RE2 Disc 1 Leon A reached 7-00 in 765 moves, 108 commands across 85 rooms; the earlier 414 KB session-end and per-room notes were traced to `pe_imp_store.c`'s bounded thread-local catalog/disc-pool and 4-slot LRU raw-file cache. Releasing the catalog cache around the session and subtracting `pe_imp_catalog_cache_bytes()` per room yields `no room kept more each time it was played` and `nothing kept after the session ended` on both HUNK and full Leon A.)
- [x] Safe game-data reads (game-neutral): the undefined-behaviour checker found script records read through structs at odd addresses (RE2 places records at any byte) and sorts given an empty list. One shared header, `import/core/pe_bytes.h`, now reads numbers byte by byte at any address and makes script records byte-aligned views, checked for size at build time; empty sorts are skipped; about 40 copies of byte readers across the importer, RE-Play and the game readers now use the header. `CheckRawReads.cmake` (test `mod-re-raw-reads`, with its own test) fails the build on a new raw cast read, a new local byte reader or an unchecked record. Script records keep every field at the same offset. All RE-Play tests clean under the checker. See CROSS_GAME_HOSTING.md "Reading game bytes safely".
- [ ] Move the rest of the commands to RE2's own functions, Mr. X and the Alligator last.
      *(Status 2026-12-19: `tools/re2_command_status.tsv` has 139 `decompiled`,
      0 `matched`, 0 `approximate` — all 139 handled RE2 script commands now run
      in `pe_re_sce.c` `Sce_jmp_tbl`.)*
      Doors already run their own scripts (DOOR.C). Effects (2026-12-16): ESP.C's
      pool of 96 and all 96 ESP_R.C move routines are ported in
      `pe_re_play/pe_re_esp.c`, from the decompilation's text, behind
      `PeReEspHost` (the effect data, Get_matrix, the ground, water, sounds, a
      flag). `pe_re_scd.c` starts and ends them as Sce_espr_* do and runs Esp_move
      once a script tick; the PE1 stage draws the frame the routines chose (Anm_cnt),
      opaque or semi-transparent with the Tpage's blend as TRANS.C does. Still
      differing: the player's, partner's and body parts' effects follow that work
      each frame (the game copies the matrix at the start; the session sets the
      player's place only after the first scripts), the ground is the floor level
      (no collision boxes), hits, water, banks 1 and 3 sounds and the Spark Shot's
      flashes aren't run, and flat effects aren't turned by Cdir when drawn. Next:
      Mr. X and the Alligator, piece by piece.
- [ ] Compare state traces with the RE2 port once it plays past the street.

