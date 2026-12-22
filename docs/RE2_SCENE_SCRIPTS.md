# Imported RE2 scene scripts

## Implementation plan

1. **Keep the room VM authoritative.** Decode the original instruction, resolve the actor selected by the current task, and record its pending action against its room slot. Keep authored writes to position, facing, scratch words, camera and foreground flags in the VM. The host consumes the resulting state. It does not decide which story branch runs.
2. **Use one actor command path across rooms.** Start with direct playback and the ordinary destination modes. Make the commands replace each other, suspend and resume, and relinquish control on return. Clear pending work when the room initializes or a new actor replaces the slot. Keep arrival flags tied to reaching the destination, including walks that end at world origin. Suppress field pursuit while a script owns a placement so an actor cannot fight its authored direction.
3. **Resolve clips by actor slot.** Use the actor's stock bank and the room binding for the active scenario. Allow the renderer to draw an actor selected by the script even when its ID is above the normal enemy range. Reuse the same world pose and fixed-camera renderer. Check model compatibility and frame bounds before sampling. Keep the camera, mask groups, and effect paths independent of animation state.
4. **Make scene state inspectable.** Extend the existing enemy movement readout with the selected clip, elapsed frame, destination and pause state. Keep unsupported instructions visible in the existing VM counters. A later parity pass can identify where a scene breaks by looking for the first command that fails to affect state.
5. **Finish specialized commands in groups.** Wire neck targets and attachments once the imported renderer can apply them consistently. Add weapon pose, muzzle and sound handling through the shared effect path. Add explicit loop, hold, completion and root-motion semantics using the original sequence data, then send completion back to the VM for scripts that wait on it. Connect player and partner pose commands through the host's rig adapters.
6. **Verify by opcode across scenes.** Use the existing import store and a separate profile. For each scene, record the procedure, actor slot, command, selected asset, first and last pose, arrival flag, camera, and frame at which player control returns. Compare matched renders for mask coverage and retain captures only for useful regressions.

## Movement and animation parity

### Scenario walks (implemented)

`plc_dest` modes 4, 5, 7, 8 and 9 now follow RE2's scenario routine for the player and for people (Id 0x40 up). Zombies keep the shared step.

- **Speeds and turns.** Each actor has a row in RE2's walk tables: Id - 0x40 for people, Id + 0x10 for the players. Mode 4 uses the walk row, 5 the run row, 7 the backward row, 8 the sidestep row and 9 the turn-only row. Kendo walks 0x3C units a tick with a 0x30 turn step; Leon walks 0x4B.
- **Phases.** The actor first turns toward the point until it is within 0x15E of facing it. Mode 9 arrives there and does not move: in Kendo's intro, Aya turns to face Kendo instead of walking to his counter. Modes 4 and 5 then step the table speed along the facing while steering, and arrive within 100 units without snapping. Modes 7 and 8 step backward or sideways from the start.
- **Clips.** People play their own bank's walk (move 0) while turning and walking, the run (move 1) once a mode 5 run starts, and loop the idle (move 2) after arriving. The player shows Aya's walk or run pose.
- **Kendo.** RE2 has no separate death routine for Kendo. His only per-character step swaps parts 0–3, 5, 6, 9, 10, 12 and 13 to his third texture page and palette when his Type has bit 0x100. Room 1-01 sets that bit when it places him after the window attack, so he appears blood-soaked on re-entry. His death in the attack itself is the scripted struggle and the zombies' feeding.
- **Verified.** In 1-01 for Leon and Claire, Aya stays in place and turns during the intro while Kendo walks to her, gestures, and walks back with his walk clip. The window attack still plays moves 11 and 12. After the attack, re-entering shows Kendo's alternate texture. The five story routes still reach their endings. Kendo's and the zombies' poses on re-entry still need a retail comparison.

1. Audit each disc and scenario for actor movement and motion commands. Group uses by opcode, routine, selected work slot, actor class and bank. Cover playable actors, partners such as Ada and Sherry, scenario NPCs such as Kendo and Marvin, scripted enemies and scene objects. Record which scripts write destination operands after issuing the command and which wait for room flags, pose completion or player input.
2. Use the RE2 actor routine as the contract for each movement mode. Decode the operands, then reproduce its turning, translation, tolerances and completion at script tick rate. Use Kendo's intro and window attack as the first traces. Preserve script writes, camera cuts and control ownership as the routines advance. Keep unrelated modes on their existing behavior until their contract is verified.
3. Resolve the original animation sequence on the same clock. Carry per-frame root displacement through room coordinates, including rotation, reverse playback, looping and holds. Separate the RE2 world transform and completion from pose rendering. Match arrival flags and pose completion to retail before switching further room scripts onto the new routines.
4. Map original clips to Aya's rig by bank and move, using equivalent PE poses where they match and retargeting joints for the remaining actions. Use imported clips directly on compatible RE2 actors. Give each actor slot independent command, pose and completion state. Suspend partner following or enemy AI while an authored routine owns that actor, then restore its normal behavior when the script releases it. Route scene objects through their own routine and animation contracts. Keep the visual mapping independent of position, facing and script timing.
5. Trace comparable retail and imported frames through Kendo, the Marvin scene, the Licker reveal and boss entrances. Compare room, camera, procedure, actor, clip/frame, X/Y/Z, facing, room flags and input release. Add headless coverage by movement family and rerun the five story routes for progression. Include Ada and Sherry following and handoff cases, Kendo and Marvin as scenario NPCs, a scripted enemy, and an animated scene object. Use rendered captures for pose and choreography acceptance.

A first static pass over 372 installed room-logic records found 145 uses of mode 9, 123 of mode 5, 116 of mode 4 and 89 of mode 0x15. These are instruction sites across the imported room variants. The audit has not resolved the selected actor at every site or measured which instructions execute. Mode 0x15 appears in both Kendo variants and in scripts for the crow corridor, Marvin and the Tyrant lab. Prioritize modes 9, 5 and 4 for the next movement pass.

The first shared correction handles mode 0x15 from the RE2 scenario dispatcher. The first operand is a heading and the second is its turn increment. Kendo procedure 30 selects Kendo in enemy slot 0 and asks him to turn toward 440 in steps of 64. The old NPC fallback placed him at room coordinates (440, 64). The new handler applies the original 128-unit angular arrival window for player and scenario NPC turns. Player destinations read the current script operands, and their heading goes back to the session. Native clip displacement and the turning pose are still pending. Leon's walk in procedure 9 uses modes 4 and 9 and still needs the native walk routines and animation sampler. The retail dispatcher initializes turn rates from actor-specific tables, including the player and NPC rows in `SPL_TBL.H`. Use those tables, the `SPL_SCE.C` routines and the shared steering helpers in `EM_SUB.C` when porting those modes.

## First implementation

| Area | Connected | Follow-up |
| --- | --- | --- |
| Direct clips | Mode-zero `PLC_MOTION` for imported enemy and NPC slots, room and stock animation banks, elapsed time and reverse playback | Other motion modes, loop flags and completion callbacks |
| Destinations | `PLC_DEST` has a shared position step for Aya and imported actors. The actor publishes arrival at the destination. `PLC_RET` releases it and `PLC_STOP` pauses and resumes it. | Exact per-actor speeds, authored root motion and special destination modes. The partner still uses its existing path. |
| Script fields | `PLC_FLG` supports set, OR and XOR. `PLC_ROT` writes the selected scratch word. `PLC_CNT` sets the starting sample for a direct clip. | Playback flags beyond bank selection and reverse. `PLC_STOP` currently pauses playback and movement without exposing the native routine-word transition. |
| Renderer | A scene actor can draw through the shared field renderer regardless of its enemy ID range. Room animation banks resolve by scenario and actor slot and cache per slot. Existing dedicated actor routines remain in place. | Skinned meshes, character-specific walk clips, aiming, equipment, and partner and player pose retargeting. |
| Camera and foreground | Room scripts continue to own camera cuts, input locks, and per-camera mask group visibility. These remain separate from actor animation. | Compare matched actor and camera captures on both sides of a foreground edge. |

## Kendo window attack presentation audit

The imported 1-01 variants both run procedure 10, which stages four EM1F zombies, launches the glass procedure and starts Kendo's procedure 30. Procedure 30 selects EM48 in enemy slot 0, turns it, issues direct moves 11 and 12, and starts the variant-specific procedure 31. The window regression measures the zombies' entrance, feeding and release. It does not measure Kendo's pose, texture residency or effects drawn.

- **Death pose.** The VM schedules Kendo's moves in mode 0 with flag 0x08. The stage asks for one generic stock animation per model kind and one room binding per actor slot. The stock bank wins for a non-room clip when the move index fits. The renderer otherwise only accepts a compatible room bank and silently draws the static pose if there is no usable move. A valid move index alone cannot establish that the correct source bank was selected. The catalog contains EM48 stock and CDEMD variants. Trace the resolved asset, move, frame count, pose and root position for moves 11 and 12 before changing their mapping. Add an end-to-end test that observes the selected visible clip through the feeding shot.
- **Window zombie textures.** The field renderer uploads an atlas for one model kind, then renders every other kind using a flat color sampled per face. EM48 and EM1F have separate imported model records. Selection depends on the eligible placement order rather than camera visibility. When Kendo owns the atlas, all four zombies are affected. Allocate independently resident pages and palettes per visible kind and verify texture packets for both kinds in the same shot. Check restoration when switching between field and battle VRAM.
- **Blood and gunfire.** Both imported rooms list effects 09, 08, 11, 12, 13, 14, 0A and 18 in their local bank. Procedure 13 uses local effects 11–13 for glass. The attack also requests low effect IDs 00–03 and different attachment targets. The VM looks up every effect in the local bank and rejects attachment kinds above four. The stage repeats the same room-only lookup and resolves attachments at actor origins, without part matrices. The Leon variant also uses opcodes 0x7A and 0x7B in an attack helper. Port the common effect bank and trace each cue's bank, attachment and opcode alongside the existing room sound cues. Verify the exact flash, blood and smoke assets against retail frames before assigning labels to effect IDs.

The turn fix changes procedure 30's heading and arrival. The single-model atlas and room-only effect lookup are independent of that change. Compare logs for procedure 30's arrival and the first frame of move 11 before attributing a death-pose timing defect to the turn fix.

### Implementation status

- The field renderer now keeps multiple model kinds resident and reserves each texture and palette rectangle during battle allocation. Wider imported atlases are retained. EM48's 384-pixel source texture needs three 128-pixel columns.
- The room pose renderer uses the selected room bank and its authored root offset. The installed Leon and Claire variants contain 15- and 34-frame moves 11 and 12 in their EM48 room bindings. The session regression starts procedure 30 and checks that both commands select the room bank. Frame comparison from the natural trigger remains open.
- The retail Leon disc has eight common effects in `COMMON/DATA/CORE00.ESP`, including IDs 00–03. The file has a reverse footer of block offsets. It carries animation data and native CLUT/TPage references. The companion `CORE01.TIM` is a 65536-byte raw image. Retail loads the matching palettes from `COMMON/DATA/TEX.TIM`. The portable decoder resolves the sequence, raw page and palette using their native TPage and CLUT coordinates. The importer publishes the common bank and its palette as separate records. Existing stores need a disc rescan to get those records. On a room-bank miss, the session resolves common 2D effects and the stage uploads each sprite crop with its original palette. Enemy-part selectors resolve against the current rendered pose. Leon's procedure 31 is covered through common cue 01 and its enemy-part attachment. Rendered comparison, player and partner part transforms, and the separate 3D effect commands remain open.

### Rendered window attack

Both variants were run from the room trigger in a separate profile, with the store rescanned from both retail discs. `PE_TEST_RE_SCENE=1` logs each effect as it starts (bank, attachment, drawn position) and each sampled frame of a scripted clip.

- **Texture residency.** The atlas allocator needed one contiguous strip at y=64. The 1-01 zombie atlas has four columns and took the only free run, so Kendo found no 96-word gap and drew flat face colours in every shot. Each 128-pixel atlas column now addresses its own texture page region and is placed independently where VRAM is free, inside one 256-row band. The first pass keeps clear of the effect bank's columns. Uploaded texels can be zero, so the picture, columns and palettes are checked as owned areas rather than read back as empty, and the effect bank checks them too. Battle allocation receives one reservation per column. In 1-01, Kendo and the four zombies are textured in the window, struggle and feeding shots for Leon and Claire.
- **Clip rate.** The scripts tick at 30 Hz and advance a direct clip by one sequence frame a tick at normal speed. The renderer halved that. Moves 11 and 12 now play at the authored rate. Leon's procedure 30 samples move 0 frames 0–12 and move 11 frames 0–12 at double speed, then move 12 frames 1–33, holding the last frame through the feeding shot. Claire's variant has no move 0 and plays moves 11 and 12 the same way. The intro in procedure 22 exercises the same sampler differently: reversed moves 1, 3 and 4 count down to frame 0, move 5 advances one frame every two ticks and loops at 20, and move 10 loops at 40. Whether move 12's final frame matches retail still needs a retail capture.
- **Effects drawn.** In Leon's attack, these cues start and project on screen: room glass effects 11–13 across the window, room effect 18 and common effects 01, 02 and 03 on Kendo's part 11 (muzzle flash, shell case and smoke), and common effect 00 on zombie 4's parts 0 and 12 (blood). Claire's procedure 31 issues no gun effects. Labels: "Effect labels" below.
- **Battle return.** In Leon's 1-01 fight, the imported zombie pack used palette (0,471), away from Kendo's (640,496). VRAM capture showed a different Kendo palette during combat. On leaving the backdrop, the field renderer compares cached atlas columns and palettes and re-uploads only the changed regions. The field-return VRAM captures match the original Kendo and zombie palette bytes after both victory and escape. The escape preserved the battle lead and recorded zero defeats. The ordinary return camera does not frame the attack. A local capture-only camera 12 override showed textured Kendo and surviving zombies after victory. A follow-up native escape kept the survivors and used the next event zone and ordinary walking to reach camera 7. The capture window-leon-natural-escape-no-reentry/return-zone-2-dir-2.png shows textured Kendo and the surviving zombies together. No camera override was used in the escape follow-up. Marvin in 1-13 is gated on later progress flags; a room jump or the 1-13 route checkpoint stages zombies instead.

- **Effect pages after battle.** The affected common effect 03 used a 63×169-word pixel rectangle at (832,280) and a 16-word palette at (832,500). Both changed during the window fight. The renderer then retained the exact upload data and restored occupied rectangles alongside the actor atlases. (Since 2026-12-16 effects and actor atlases live in the host's texture memory, which the game's battle can't overwrite, so nothing is restored.) Byte comparisons after victory and native escape match the pre-battle values for all eight loaded effects on x=640, 704 and 832. The 896 column had no loaded effect in this scene.

### Effect labels

Every effect picture on the disc, labelled from its own frames (all 38 room effects of the 125 Leon A
rooms, and the eight of the common bank, drawn out frame by frame) on 2026-12-22. "Rooms" counts the rooms
whose own bank holds it. "Backed by" names what else says so: the decompilation routine that starts it, or
a frame of RE-Play showing it in place. No retail footage was available, so colour, blend and timing are
still unchecked against the original game. Rows with only a picture behind them say what it shows.

| ID | What it is | Rooms | Backed by |
| --- | --- | --- | --- |
| 00 | Blood spray | common | Kendo's shot: on the zombie's chest |
| 01 | Muzzle flash | common | `playerGunAction`, `updateWeaponEffects2`; at Kendo's muzzle |
| 02 | Ejected shell case, spinning | common | `updateWeaponEffects2`, `espFanBurstUpdate` |
| 03, 04 | Smoke puff | common | `espEffectUpdate`, `espBlastEffectUpdate` |
| 05 | Small flame | common | `setupRoomObjectEsp`, `espShotCollisionUpdate` |
| 06 | Electric arc | common | `updateEspGunSpark`, `espSpawnColumnBurst` |
| 07 | Cracked glass around a bullet hole | common | picture |
| 08 | Flesh and blood bursting apart | 53 | picture |
| 09 | Lump of flesh, tumbling | 58 | picture |
| 0A | Amber sparks or grit, scattering | 53 | picture |
| 0B | Pale spatter | 22 | picture |
| 0C | Black feathers | 2 | picture (1-09 is the crow corridor) |
| 0D, 0E | Fire: a tall flame, a wide one | 8 | 1-00: stands on the burning street |
| 0F | Green bubble that bursts | 3 | picture |
| 10 to 13 | Falling glass shards | 3, 4 | 1-01 (11 to 13): falls from the shop window |
| 14 | Glass breaking up on the floor | 4 | 1-01, started where a shard lands |
| 15 | Pale screen or lamp flicker, **flat** | 13 | 6-0A |
| 16 | Panel lamp, **flat** (its palettes give red and green) | 37 | 4-0A, 6-0A: inside the lamp's housing |
| 17 | Scorched hole that glows and cools, **flat** | 2 | picture |
| 18 | Muzzle flash (a room's own copy of 01) | 12 | 1-01, on Kendo's part 11 |
| 19 | Small chips flying | 19 | picture |
| 1A | Water splash | 16 | `plMoveWalkCommon`, `plWalkMotionUpdate` |
| 1C | Mist or steam | 11 | picture |
| 1D | Dust cloud (type 2 is **flat**) | 11 | picture |
| 1E | Candle or torch flame | 2 | picture |
| 1F, 26 | Blood spray | 2, 1 | picture |
| 20, 21, 2B | Faint smoke, brown smoke, pale spray | 2 | picture |
| 22 | Drips | 3 | picture |
| 23, 24 | Falling water: a thin jet, a wide one | 1 | picture |
| 27 | Shell case (a room's own copy of 02) | 3 | picture |
| 28 | Foaming water | 1 | picture |
| 29, 2A, 2F | Broken bits: boards, bricks, stones | 1 | picture |
| 2C | "EMERGENCY ELEVATOR" sign, blinking | 1 | picture |
| 2D | Green readout on the lift's monitor | 1 | 6-01: inside the screen |
| 30 | Red warning sign, blinking | 1 | picture |

How they are drawn was compared with `EspDrawEffects.c`, `drawEspEffectSprites.c` and `espDrawSprites.c`:

- **Flat effects (Be_flg 0x200)** lie in the scene, turned by their Cdir and their matrix, each corner seen
  for itself. RE-Play stood them up facing the camera, so a panel lamp stuck out of its housing.
- **The camera's area.** One whose place is outside the zone of the camera in use isn't drawn. RE-Play drew it.
  In a battle RE-Play draws enemies wherever they are, so it keeps their effects too (our rule).
- **Near ones** (depth under 512) aren't drawn, and a picture shown over twice its size, or flat, uses one
  texel fewer at its far edges. A sprite at the edge of its sheet was shrunk by a texel; it keeps its size now.
- **Hotx and Hoty** in the animation frames are read by nothing in RE2, and are 0 in all 373 room entries.
- **Not done:** RE2 draws effects a second time in a mirror. RE-Play's mirrors show only people.

### Part effect opcode audit

The retail dispatch table identifies 0x7A and 0x7B as actor-part commands. 0x7A bursts the selected mesh part, and 0x7B detaches a part with an initial trajectory. The 3D sprite commands are 0x54 and 0x75. The local room scan found 0x7B in Leon 5-00 procedure 5, targeting enemy slot 0 part 7, in addition to the two window attack variants. Use 5-00 as the second rendered verification case. The VM now records both commands by enemy slot and part, preserving the burst colour and velocity parameters and the fall velocity, signed gravity and spin. Room initialization and slot replacement clear this state. The session regression checks the Leon attack operands and slot replacement. Detached geometry and rendered checks are still pending.

## Scripted enemy and boss audit

Enemy work slots already accept the shared destination step and compatible direct clips. Several entrances also depend on the enemy's own routine to animate, update a scratch field, change the camera or acknowledge defeat. Those transitions currently use encounter-specific stand-ins. The boss readiness check reads their results before handing the same room slot to battle.

| Scene | Current runtime | Retail comparison still needed |
| --- | --- | --- |
| 1-01 window zombies and Licker reveals | Room-script staging and Licker release rules keep scripted variants out of proximity combat until eligible. A window cameo stays scripted. | Capture each actor's cue, traversal and first combat frame. |
| Mr. X (EM2A) | Type 0x4000 picks his scene routine by Type & 0xF, as Em2a_init does, and it runs frame by frame from his swapped-in move set: 117 (the ceiling, ten frames rising on frame 0x32, Sce_free1, the landing), 30a, 602 (the drop and Sce_free1 release), 507, 20d, 612, and 604l and 604c, which walk the room's moves. Moves carry him by their travel (Spd_get, Add_speedXZ). | Play each room and compare the clip, landing, walk and release. 604l and 604c read Spd_get across a move change as the game does, so watch for a jump there. |
| 4-0A Alligator (EM23) | Em23_ent: move 6 with camera 0 at frame 0x46 and camera 1 at its end, move 3, then the letterbox and camera lock go and it turns a quarter. Battle waits for procedure 2 and the entrance. Procedure 10 releases the canister, and victory signals the grab and explosion flags. | Compare the approach (move 6 now carries it forward), both defeat paths, and camera and input restoration. |
| 5-00 and 5-09 G forms (EM31/EM33) | Timers simulate pod exit, shell break and unfolding acknowledgments. The sewer battle waits on the form-specific command or response bit. | Sample each form's entrance clip and fire its acknowledgment at the corresponding sequence event. Check repeated pod exits and the alternate sewer entrance. |
| 6-17 lift G (EM34) | The entrance timer marks the boss ready. Defeat is returned from battle as a scratch bit the lift script waits for. | Match the entrance, release, death and passage reopening. |
| 7-02 Super Tyrant (EM2B) | Live slot 0, command 3 and completion of procedure 7 gate the launcher battle. | Start at the plugs, trace activation through the entrance and launcher, then check the exit and native reload. |
| 7-04 final G (EM36) | A live, unparked placement with the entrance bit set gates battle. Victory supplies the bit the train script waits for. | Verify the reveal, dependent tentacles, defeat shot and transition into the ending. |
| Other scripted models | EM2C, EM3E and EM3F have dedicated clip behavior. Scene-only G appearances and dependent parts have separate encounter eligibility. | Compare authored poses, model parts and visibility, keeping independent combat eligibility explicit. |

Port the enemy-owned routines alongside the shared clip sampler. Give each variant a command, clip and completion event, and keep camera or flag side effects at the transition that owns them. Use the room procedure, actor slot, type bits, command and acknowledgment, clip frame, position, camera and encounter eligibility in each trace. For bosses, also verify that the battle result reaches the same actor and wakes the waiting script exactly once. Keep montage and cameo variants separate from combat-eligible placements.

## Replay coverage

- **1-01, Kendo.** Enter through the street door and run the introduction and window trigger. Check poses, forward and reverse clips, destinations, arrivals, and both releases of player control.
- **1-09, crow corridor.** Check the script commands that toggle camera 1 and 2 mask groups while the corridor event runs. Use a still actor and identical camera for mask-on and mask-off captures. The crows' flight logic needs a separate implementation.
- **2-04, Licker reveal.** Confirm script-owned actors render and the dedicated release handshake still executes. Check that field pursuit waits for release.
- **4-0A and 7-02, boss entrance.** Confirm script-specific acknowledgments, camera cuts and encounter launches survive the shared change.
- **3-02 and 6-13, enemy variants.** Exercise a grounded spider and a wall-mounted actor. Mounting, drop and takeoff behavior stay separate from the ordinary destination code.

The Windows target and session test executable were built. Runtime replays and test execution are deferred for the next pass.
