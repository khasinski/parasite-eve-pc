# RE-Play playtest checklist (RE2)

What to try in the game after the December 2026 script work (PR #283), and what
each result should look like. Mark a line with what you saw and the room it was
in. Anything that looks wrong: note the room (stage-room, e.g. 1-00), the camera,
and the F1 **Scripts** line (below) at the time.

Setup: PE's title, into RE-Play with the RE2 store, a controller with rumble
connected.

First time, or handing this to a tester: start with the one-page
[tester guide](RE_PLAY_TESTER_GUIDE.md).

## Tests waiting on a disc

One running list of checks that couldn't be run where the change was made (no RE2 disc there).
Whoever makes such a change adds a row here in the same commit; whoever runs one ticks it and notes
what they saw (or opens an issue line under it). In-game checks further down this page are part of it
too: the last column points to their section.

Set `PE_TEST_RE2_DISC` to Leon's disc image and `PE_TEST_RE2_DISC2` to Claire's for the runs.

| Done | Checks | Run or do | Looks right when | From |
| --- | --- | --- | --- | --- |
| [x] | Sound audit (T0-4) | Re-import both discs, then `build/mods/pe-re-audio-audit <store folder> re2` | Exit 0: 0 broken or partial effects, 0 missing waves, 0 end spikes or held loud runs. Send the output if not. | `59f6077f` Result 2026-12-22, Claude, both discs freshly imported: the tool found nothing until fixed (catalog ids carry `re2:`; it registered no reader, names or room asset types). Now: 6,078 clips, 0 unreadable, 0 missing waves, 0 partial, 0 end spikes. 421 silent filler slots no effect plays (each bank's wave 1, mostly) are counted apart. Left, all RE2's own data (identical in every copy of the same wave): 45 silent waves an effect keys, 15 clipped and 12 DC-offset loud effects (weapons, enemies), 4 end steps on long room loops, 56 effects that key no wave in their bank (enemy67/68/63 most). Exit 1 for those. |
| [ ] | Waves no longer end in a burst (T0-4 decoder fix) | Play doors, footsteps and a looping room sound (rain, machinery) after re-importing | No loud click or buzz at the end of any effect | `59f6077f`, section "Doors" |
| [x] | RE2 tables found in the player's own program (LRVT, PANVT, Div_prim_coord) | `build/mods/test-mod-re-session` with `PE_TEST_RE2_DISC` set | Each table reported found | `210f0868` Result 2026-12-22, Claude, both discs freshly imported: LRVT, PANVT and Div_prim_coord all found, on both discs. The run failed at the status-screen check: since 7c67da69e the title is the room's name ("Status - RPD Darkroom"); test updated, `test-mod-re-session` passes on both discs (before T0-6's change). |
| [ ] | Rooms to play first, and what each room runs and draws | `PE_TEST_RE_COVERAGE=first-rooms.txt build/mods/test-mod-re-route` (also with `PE_TEST_RE_SCENARIO_B=1`, `PE_TEST_RE_HUNK=1`) | A short room list; send it so this page can name the rooms | `d2e58895`, section "Which rooms to play first" |
| [ ] | Memory over a whole run | Configure with `-DPE_SANITIZE=ON`, then run `test-mod-re-route` as above | No room keeps growing; little left after the session ends | `9825d3cf`, section "Memory" |
| [x] | Every room's scripts run until they yield (T0-6), with 1-03, 3-05, 4-04, 6-05 named | `PE_TEST_RE2_DISC=<Leon disc> build/mods/test-mod-re-session`, then the same with Claire's disc and its scenario; then `test-mod-re-route`, all scenarios | "RE2 scripts" and "Claire's scripts" lines: 0 tasks never yielded, longest run between yields far below 65,536; the four rooms skip nothing; the route run's "scripts:" line says 0 rooms | T0-6 commit, Gemini's Se_on change **Result 2026-12-22, Claude:** Leon's disc 125 of 125 rooms ran, Claire's 126, 0 never yielded, longest run 4,633 (1-03); the four named rooms skip nothing on Claire's disc; "scripts: 0 room(s)" on all five routes. 7-05 on Claire's disc is a leftover file with no scripts and no way there; the test now says so instead of failing |
| [ ] | 1-03 plays as in RE2 (T0-6) | Enter 1-03 as Claire and watch what its script sets up as you come in | Everything its two 255-step loops set up is there on the first frame, not filled in over several frames | T0-6 commit |
| [x] | Stop then Continue after a battle (T0-3) | In a room with enemies, start a fight. (a) While Aya is still in the battle, press Select, Stop, then Continue. (b) Win or run, and once back in the room, Stop then Continue. (c) After each, start another fight and finish it. Do (a) to (c) three times in a row | No crash; Continue waits until Aya is back, then the room shows with her standing, no battle pose, no shaking pad, music playing; the next fight starts and ends as usual | this commit, `mod-re-host-stub` Result 2026-12-22, Claude, both discs freshly imported: scripted (scratch harness on the fight picker in 1-00): (a) Stop and Continue mid-battle, then win; another fight; (b) win, Stop and Continue in the room; another fight; three rounds: no crash, back in Room 1-00 each time and every next fight started and ended. Not checked headless: the pad shake and the music. |
| [x] | Attack-clip audit after T0-1 | Re-import both discs (enemies builder 26), then `python3 tests/re_play_animation_audit.py` | `em34` move 14 and `em3a` move 4 no longer flagged (G4's 6 and 14 aren't attacks any more; the moth's 4 reads `body_touch`); no new high-priority rows | this commit Result 2026-12-22, Claude, both discs freshly imported: `em34` moves 6/14 read `named_blow` (source window), `em3a` move 4 reads `body_touch`; 0 high-priority rows. |
| [ ] | G4 jumps (T0-1) | Fight G's fourth form; stay more than about 3 m away in front of it | It crouches, leaps toward Aya, comes down and lands, then rests a few seconds before jumping again; standing at its head as it takes off or as it falls hurts her (15, then 30), each once a jump; no instant 30 the moment an attack starts. Its head bite reaches out from the head the right way (not behind it) | this commit, `mod-enemy-jump` |
| [ ] | Moths hit by touch (T0-1) | Fight a giant moth and let it fly into Aya, then step aside as it passes | It hurts her (20) only when it flies into her from the front, once a pass; flying past to her side does nothing | this commit |
| [ ] | Late-looking hits and the roaches' cling (T0-1, from the audit) | Fight the giant spider (`em25` move 7), a G young (`em27` move 7), roaches (`em29` move 2) and Mr. X | Each hit shows when the claw or body visibly reaches her; the roaches' cling starts cleanly; Mr. X's punches land as his fist arrives | the attack-clip audit |
| [x] | Special clips in the audit (T0-2) | After the re-import, `python3 tests/re_play_animation_audit.py`, then look at rows whose status starts `named_` or `runtime_` | No `named_blow_outside` or `named_unsaid` rows; every RE2 leap, grab and finisher clip has a row; a `named_missing` row only for a model variant that lacks that move | this commit Result 2026-12-22, Claude, both discs freshly imported: no `named_blow_outside`, `named_unsaid` or `named_missing` rows (named rows: 24 travel, 20 blow, 20 after kill, 4 death). |
| [ ] | Grabs, leaps and finishers in fights (T0-2) | Let each of these catch Aya once: a zombie (front and behind), a dog, a licker (its leap), Ivy or a plant, Mr. X (his swing when Aya is weak), the Super Tyrant, the crows and the Alligator; let one of them kill her | Each hold or bite shows on the frame the body reaches her, her held or hurt clip starts with it, the damage is as the T0-1 and T0-2 rows say; a kill plays the enemy's finisher with Aya held at its hand or head, the crows land and feed, then Game Over | this commit |
| [ ] | G's arms on G in the train fight (T0-8) | Re-import the RE2 disc with that fight (enemies builder 27), then fight G's last form in 7-04 (the train) | Four arms stand on G's upper body, where RE2 seats them, and move with it as it turns and walks; their swings reach Aya at that height and hurt her (15) | this commit |
| [ ] | G's arms can't be hurt and go with G (T0-8) | Same fight: shoot the arms, then kill G | Shots at the arms do nothing and the aim goes to G first; when G dies the arms go too, and the fight ends as won with no arm left standing | this commit |
| [x] | Attack-clip audit after T0-8 | After the re-import, `python3 tests/re_play_animation_audit.py` | `em37` rows read "Mounted: seat N on em36" for seats 0 to 3 and move 8 is no longer high priority; a `mount_unplaced` row means G's pack is missing or wasn't re-imported | this commit Result 2026-12-22, Claude, both discs freshly imported: first all 16 `em37` seats read `mount_unplaced`: G5's EMR links only 2 of its 7 parts and EM36.C links the rest at start (so 5 parts were never drawn and part 2, the arms' seat, didn't exist). The EMS reader (v7) now gives those parts their joints; after a re-import (enemies builder 28) all seats read "Mounted: seat N on EM36" (427, 139, 135, 462 up) and move 8 is ok. |
| [ ] | G5 whole (T0-8 follow-up, EMS reader 7) | Re-import, then fight G's last form in 7-04 | G5 shows all of its body (seven parts: before, two drew and five were missing); parts 2 to 6 stand where RE2 puts them on its body and turn with it; its arms sit on part 2 | this commit |
| [ ] | G's arms not matched yet (T0-8) | Watch the same fight closely | Known gaps to note, not fix: RE2 has G pick which arm swings, grows the arms from nothing, has rooted arms (type 1) and a lower seat set later in the fight; RE-Play seats all four from the start and lets each swing by itself | this commit |
| [x] | Battle texture map (T0-7) | Fight in at least three RE2 rooms (one with a foreground object, one in the sewers), then search `pe_mods.log` | No line starting "game texture memory:". One "battle texture map:" line per battle; note each map in this row so it can become a fixed check | this commit, `mod-vram-host` Result 2026-12-22, Claude, both discs freshly imported: no map line was logged in any battle: PE loads the battle's images while the battle is entered, before it is marked running, so the ledger's map stayed empty. It now counts from the entry flag (`pe_battle_entering`). 1-00: "battle texture map: 2 image(s) the game loaded: 896,256 64x256 832,448 64x64", no "game texture memory:" line. Still to do: a room with a foreground object and a sewer room. Result 2026-12-22 (later), Claude, Leon's disc: fights won in `1-00`, `1-01`, `2-04`, `4-01` (sewers), `4-0A` and `6-05` each logged one map, the same in all: `896,256 64x256` and `832,448 64x64`, and no "game texture memory:" line. Left open: I didn't confirm which of these rooms has a foreground object. Seen besides: starting a Fights-page fight from a room with no enemies (`5-04`, `7-04`) logs the game's images loaded over the room picture's part at `320,256`; whether the picture is right on return wasn't looked at **2026-12-22, Claude:** `4-01` (sewers) and `6-05` are rooms with a foreground object (captures, next row), so every kind is covered. **2026-12-22 (later), Claude:** after a won Fights-page fight in `5-04` and `7-04` the room picture is the same as before it, pixel for pixel (71,680 of 71,680) |
| [x] | Aya behind and in front of a room's foreground (T0-7) | In a battle in a room with a foreground object (a pillar, a counter, a car), walk Aya behind it and then in front of it; do the same with an enemy; then do it outside battle | Behind it she is hidden by it, in front she covers it, with no flicker at the edge; same for the enemy and in the field | this commit, `mod-re-depth` **Part seen 2026-12-22, Claude (still captures in battle, Leon's disc):** `6-05`'s railings cover Aya and the creature, `4-01`'s table and chairs cover Aya and a zombie, and in `1-01` and `2-04` she shows in front of the room. Those captures had her at 0.8 size, and off the floor in `6-05` (two faults the user spotted, fixed since); taken again after the fixes, `6-05`'s railings and `4-01`'s table still cover her. Still to do: watch it moving for flicker, and the same outside battle. The Foreground switch is read while walking, so changing it mid-fight shows after the fight **2026-12-22 (later), Claude, Leon's disc, moving:** Aya walked a square (45 frames each way) captured every frame in `6-05` and `4-01`, in battle and in the field, with Foreground on and off. Pixels that flip and flip back over three frames: `6-05` battle 36,161 on / 37,066 off, field 5,517 / 6,216; `4-01` battle 11,152 / 13,052, field 3,942 / 5,129. The foreground adds no flicker (the counts are the rooms' own animation). In the frames, `6-05`'s railings cross her as she passes behind them, `4-01`'s table covers her and the zombie from behind in battle, and in the field she walks behind the table and comes out in front of it, clean at the edge |
| [ ] | Aya's size in RE rooms | Start RE-Play from a new game (the Carnegie Hall front) and stand beside a zombie; then Stop | She is as tall as the zombie, in the field and in the fight, and walks at her usual pace (before: a fifth smaller and slower); after Stop she is back to her size in PE's room | this commit. Seen in captures 2026-12-22, Claude: `4-01`, `6-05`, `2-04`, `3-0A`, and PE's room after Stop |
| [ ] | The lift into 6-05 | Take the lift down into 6-05 the usual way, walk about, fight there, then ride it back up | She rides down smoothly with the platform and steps off on the walkway, on the ground, not in the air; the ride up works | this commit, `mod-re-session`. Ride down and walking seen in captures after a test jump 2026-12-22, Claude; the ride up not seen |
| [ ] | Item icons in the menus (T2-1) | Re-import RE2, then open the status screen, Combine, the item box, a locked door's key picker and the battle recovery list | Each item has its own picture, two-slot guns a wide one; before the re-import the WEP/MED tags show instead | this commit, `mod-re-ui-draw` (drawn from the disc without a window: right) |
| [ ] | The map picture (T2-2) | Re-import RE2, then open the status screen's Map tab in several rooms, before and after finding a map; Up and Down where there are floors, X for the room list. Also load a save made before this | RE2's own map: this room red with an arrow where the player stands and faces, visited rooms blue, the others as outlines once the map is found; an old save's visited rooms are still blue | this commit, `mod-re-ui-draw` (all pages right from the disc), `mod-re-save` |
| [ ] | Items left (F1 > RE-Play, off at first) | Turn it on, walk into rooms with items, take some, leave some and look at the map (an old save marks a room once it's been entered again) | "2 items still here" at the prompt's place when there is nothing else to press, gone after the last one; rooms left with items are orange on the map. Note any room that says there is an item nobody can get | this commit, `mod-re-ui-draw` |
| [ ] | Locked doors on the map (T2-2b) | Re-import RE2 (again, if you did before this), find the police station's map, open the Map tab, then unlock one of the marked doors and look again | A small bright bar (light blue, purple, green or red, by key) on each key-locked door; the one you unlocked is gone. Nothing before the floor's map is found | this commit, `mod-re-ui-draw` (all marks sit on their doors) |
| [ ] | Keys on the map (F1 > RE-Play, on at first) | Re-import RE2, try a door that needs a key you don't have, then open the Map tab. Save, load and look again. Then unlock it | The key's name beside that door's bar, and no name beside doors you haven't tried; still there after loading; gone with the bar once unlocked. Also: the map picture shows the first time the Map tab is opened after starting | this commit, `mod-re-ui-draw` |
| [ ] | Reading files (T2-3) | Pick up a file with all eight slots full; open the status screen's Files tab, choose it, turn its pages with Left, Right and X, go back with O. Also start an Easy game and open its hint file now and again after a few rooms | The file is taken and uses no slot; its cover and text as in RE2; only files you have are listed; the hint file starts with 3 pages and gets more | this commit, `mod-re-menu`, `mod-re-ui-draw` (every page right from the disc) |
| [ ] | Ask before taking, and Button prompts (T2-4) | In the mod menu turn "Ask before taking" on; press Cross at an item, answer No, then again and Yes; try a locked drawer with a Small Key, and an item a scene gives you. Turn "Button prompts" off and walk to a door and an item. Restart the game and look at both options | No leaves the item where it is, Yes takes it once; the scene's item comes without a question; no prompt shows with the option off; both options are as you left them after the restart | this commit, `mod-re-session` |
| [ ] | Sherry follows in 4-0A, the partner in 5-01, and scenes with walks | As Claire (scenario A) with Sherry following, go from 4-10 into 4-0A and walk about. Also watch a few scenes where people walk to a place and then do something (2-02, 1-0E, 4-00), and enter 5-01 with either player | Sherry comes in with the player and follows (before: she stood still by the scene's spot); in 5-01 the partner isn't standing at a wrong spot as the room opens; in the scenes nobody waits for good or acts before arriving | this commit, `mod-re-session`; scripts compared with the RE2 port's (T2-5), not seen in the game |
| [ ] | Every mod's texture memory writes in the log (T0-12) | With the randomizer, a custom font (F1 > Font) and a language pack on, play a PE room with a randomized enemy and fight it, then enter RE-Play, open the save card, watch a movie and fight once; then search `pe_mods.log` | No "game texture memory:" line naming `randomizer`, `fonts`, `pe_lang` or `re_play`. Send any that appear: an "over" line means the game loaded onto a mod's part, a "meets" line two mods on one part | this commit, `mod-vram-host`, `mod-vram-writes` |
| [ ] | Custom font with a Chinese or Japanese pack (T0-12) | Pick a custom font and a pack that uses the glyph cache, read a few text boxes with new glyphs, then switch the font back to Original | Glyphs stay right after the switch. If the log has "pe_lang's glyph cache ... meets fonts's part", say whether any glyph came out wrong: both edit the same font page | this commit |
| [ ] | The game still builds and starts on Windows and on a Mac (T0-14) | Build as usual (MSYS2 UCRT on Windows, Xcode's Clang on a Mac), then start the game | It builds with no new error, and the title screen comes up; a build error naming `_DEFAULT_SOURCE` or a missing function points at the T0-14 change | T0-14 commit |
| [ ] | Room questions take the answer (T0-15) | In RE2 rooms that ask (for example a lever, a button or a key use that says "Will you...?"), answer No once, then ask again and answer Yes | The question shows its own words with no code like `@00` and a list of answers; No leaves the room as it was, Yes does the thing, as in RE2; pressing back doesn't close the question | this commit |
| [ ] | Computers by their zone (T0-16) | Use the door lock computer with and without the Blue Card; in the lab, use the staff registry computer, type a wrong name, then GUEST, and go on as the room leads (the fingerprint scanner) | The door computer works as before. The registry asks for a user name, refuses the wrong one, takes GUEST, then the next step registers the guest and the lab's door or scene that waits on it goes on; nothing says the computer doesn't respond. Send which zone the second step was if it never finishes | this commit |
| [ ] | Move and damage zones (T0-17) | Walk where RE2 carries or hurts the player (a moving floor or slope, fire, steam or electricity in a room), and stay in a hurting spot | A carrying spot moves Aya the way RE2 moves Leon or Claire; a hurting spot takes life once, the pad shakes, and it hurts again only after a short pause, not every frame. Note which room had each. `test-mod-re-route` on both discs prints `zones: 0 room(s)` | this commit |
| [ ] | Mr. X breaks through the walls (T0-18) | Play a second scenario (B, Leon's or Claire's) to where Mr. X comes through the Press Room wall on 1F, and to the Conference Room (`2-06`) if he breaks through there too. Note the Press Room's room code | The wall piece flies apart in its own colours and is gone about a second later, and the wall looks broken from then on, as in RE2. If the wall stays whole, or vanishes with no pieces, note the room and paste the `skipped (parts)` line from `test-mod-re-route` | this commit |
| [x] | Every skipped command named (T0-18) | Run `test-mod-re-route` on both discs | It prints a `skipped (...)` line for each reason with its rooms, and no check fails. Paste the lines: they are the list of what RE-Play still leaves out, room by room | this commit **2026-12-22, Claude, all five routes pass:** skipped (sound): 5-00 (Leon A, B), 1-14, 3-00, 6-14 (Claire A), 1-14, 4-00 (Claire B); skipped (motion): 1-14, 1-0E (Claire A, B); HUNK none |
| [ ] | Hands through the walls and windows (T0-19) | In the police station, walk past the places where arms come out of the boarded windows and walls (the 1F hallways in either scenario). Stand in front of one, then let one grab Aya and press buttons | Each arm is out of sight until she comes near, then breaks out or reaches out with its sound, swings, holds her in place while the pad shakes, lets go sooner when buttons are pressed, then pulls back for good. Only one arm holds her at a time. Note any arm seen before it comes out, any with two arms showing, or one that never lets go | this commit |
| [ ] | Zombies climbing in and reaching through windows (T0-19) | Play to rooms where zombies come in through a window or reach through one (the 1F police station hallways, and the first street rooms) | A zombie coming in waits at the window until its moment, then climbs in on the room's own move and walks after her. A reaching zombie faces the window and claws at it for a few seconds before turning to her. Note the room code if one stands still, slides, or walks before climbing in | this commit |
| [ ] | Walking through camera cuts (T0-20) | In rooms with many camera angles (the police station's main hall and its 1F hallways), walk and run across each cut with the stick and with the pad's buttons, then steer round corners just after a cut | She keeps walking the way she was going through every cut, even while you steer a little; she never turns round on her own and walks back into the last picture. Letting go and pressing again walks by the picture on screen. Note any room and cut where she turns round, or where the new picture takes too long to apply after steering hard | this commit |
| [ ] | Tank controls (T0-21) | Turn on Play imported games > Tank controls. In a few rooms, walk, run, step back and turn on the spot with the pad's buttons and with the stick, across camera cuts; then once with Aya badly hurt | Up walks her the way she faces and left and right turn her, whatever the camera; down steps her back slower than a walk. A full turn on the spot takes a little under 2 seconds when unhurt and is slower when badly hurt. The stick turns her slowly when pushed a little and quickly when pushed all the way. Note how stepping back and turning on the spot look (she plays her own walk there), whether the step back feels too fast or too slow, and whether turning off the switch gives the screen-relative walk back | this commit |
| [ ] | RE2 plays as before after the game pack change (T0-22) | Start RE2 from the title as Leon and as Claire; start a new game on Easy and on Arrange; mix the Jaguar Stone halves and make C4 from its two parts; open the locked drawer as Claire; start The 4th Survivor; walk a few rooms with music, door scenes and an encounter; open the map after picking up a key; load a save made before this change | Everything behaves as it did before: the Easy and Arrange kits are in the box, both mixes work, Claire picks the drawer's lock, HUNK starts, music changes by room, door scenes and fights still come, the map marks the key's doors, and the old save loads in the right room with its items. Note anything that differs | this commit |
| [ ] | RE2 plays as before after the rest of RE2's code moved into its own files (T0-22 follow-up) | From the title, check the New Game entries for Leon and Claire and the Continue line on a save; save at a typewriter with an Ink Ribbon; watch the opening movie and an ending; walk the street with zombies and a room with a dog or Licker; pick up handgun and shotgun ammo; load the launcher with flame rounds; play The 4th Survivor's first room | Same as before: the title reads "New Game: Leon A" and "LEON A - <room>", saving takes a ribbon, the right movies play, music changes by room, zombies and dogs notice and follow Aya as before (street zombies stand up and walk out of walls), ammo lands on the right PE guns, the launcher's rounds switch, and HUNK has his own model. Note anything that differs | this commit |
| [ ] | One-click RE-Play packages (T2-8) | On GitHub, open Actions, pick native-c, press Run workflow on `feat/re-play` (or a `re-play-...` tag) | After the Linux, Android and Windows jobs pass, a `re-play-package` job uploads one download holding the Windows, Linux x86_64 and arm64, and Android packages and a `SHA256SUMS` file that `sha256sum -c` accepts. The Android package is signed with the release key only if the fork has the signing secrets | this commit |
| [x] | Story route and session test go on past messages again (T0-15 fix) | With both RE2 discs set, run `ctest -R "mod-re-route|mod-re-session" --output-on-failure` | Both pass: the route runs past 2-0B and the 6-0D boss part of the session test passes. If the route still stops in 2-0B, note the room, the waiting tasks and their offsets in the handoff log | this commit **2026-12-22, Claude:** both pass, all five routes reach their endings (after the 3-0A lift fix) |
| [x] | Frame cost in heavy rooms (T0-5) | Play through `1-01` (Kendo's shop), `1-00` (the street), `2-04` (the licker), `4-0A` (the alligator), `6-05` and `7-04` (the train), with a fight in each where there is one, then search `pe_mods.log` | No line starting "frame cost:" (each is a cost repeated every frame). One "frame cost in ROOM" line per room: note each room's worst frame here, so the numbers can become a fixed check | this commit, `mod-frame-cost` Result 2026-12-22, Claude, Leon's disc: no "frame cost:" line in any. A fight each in `1-00`, `1-01`, `2-04`, `4-01`, `4-0A` and `6-05`, and a walk into `7-04` (it had no enemies). Worst frame, all alike: 2 texture uploads, 3 draw waits, 2 to 3 texture holds (`4-01`: 8), 3 to 4 drops, 1 to 4 audio opens, 8 to 12 log writes; churn none |
| [x] | Scripted run's frame cost (T0-5) | `test-mod-re-route` on both discs, all scenarios | "frame cost: 0 room(s) wrote the log every frame" and the run passes. **2026-12-22: 0 rooms on all five (Leon A/B, Claire A/B, HUNK), all pass** | this commit |
| [ ] | How hard RPG Balanced is late on (T1-6) | Preset RPG Balanced, a normal run into the lab: note her level at the end of stages 4, 5 and 6, then fight in `6-05`; also `1-00` and `1-03` at the start | Level about 23, 28 and 33, and Liberate usable before the last bosses; `6-05` is hard but not a wall; the first crowds can be beaten or got away from | this commit |
| [ ] | Effects in place (T1-1) | Look at the panel lamps in 4-0A and 6-0A, watch the window break in 1-01, then shoot a Licker (2-04), a crow and a G young | Lamps sit inside their housings, tilted with the panel; glass falls from the window; blood comes out of the body and the aim marker is on it, not in the air above it; no effect goes missing while you can see where it should be | this commit, `mod-re-session`, `mod-enemy-pack` |
| [ ] | Rooms start with nothing frozen | As Claire, go between 3-09 and 3-0A by the way that asks first, pressing the button again as you answer, then ride 3-0A's lift. Then save the game while an RE2 question is on screen in a room with enemies, and load it | Her partner walks onto the lift and it goes to 4-00; after the load the enemies move | this commit |
| [ ] | Aya hit by the Licker, the crows and the adult G (T1-2) | God mode off. `2-04` (Licker), `1-09` (crows), `3-03` (adult G and its young) | She staggers from the tongue and is thrown by the leap, with sound and shake on the same moment; crow pecks sound; the adult G walks through its young and strikes, and it isn't too hard now that it does; the young it gives birth to is as tough as the first one | this commit |
| [ ] | Boss kills on Aya (T1-2) | God mode off, a low life. Let each kill her once: the Alligator (its bite, and once by walking into it), Mr. X's grab, the Tyrant's lift, G's first form, second (its grab), third, fourth (its bite and its claws) and fifth | Each plays the enemy's own kill on her, starting on the right frame and in step with the enemy; Mr. X's has its long pause in the middle; each has its own pad shakes and not the ordinary death shakes as well; G's fifth form has none. Note any kill that shows her own death instead. G1's catch, G2's grab and G4's bite and claws need the re-import in the next row first | this commit |
| [ ] | G's catch, grab, bite and claws land (T1-2) | Import RE2's enemies again first (the enemies builder is now 29: it keeps RE2's hit frames and the clips "catch", "grab" and "bite"). God mode off. G's first form: let it hit her once so she reels, then stay close in front; second form: stand within reach in front; fourth form: stand close in front, and once at its middle distance | G1 lunges at her while she reels and its catch kills her with its own kill; G2's grab takes 15, or kills her below about a tenth of her life; G4's claws take 15 each and land as the hand comes through, its bite takes 70 (leaving her at 100 from full life) after a few of its other attacks, and kills her when she's low. Each kill plays G's own kill on her, not her own death. Note a blow that lands too early, too late, from too far away or never | this commit |
| [ ] | G's blows on an old pack (T1-2) | Before re-importing RE2's enemies, fight G's first, second and fourth forms | The fights are as before: no catch, grab or bite, and G4's claws aren't used. The battle log names no missing clip | this commit |
| [ ] | The Alligator's bites she lives through (T1-2) | God mode off, full life, the sewer room with the Alligator. Be bitten from the front and from behind | From the front she plays the room's own bitten moves (a short one, then one at twice the speed), from behind two room moves and then gets up on her own move. Shows nothing if the room's moves for her weren't imported. Checks that the room's player moves are found for that room | this commit |
| [ ] | Crows the room sends in (T1-2) | Rooms whose script places crows for a scene (type with 0x4000): find them with the route test's per-room list. Walk in and trigger each | A perched one sits still until the script lets it go; a rushing one flies off toward two set spots with its wing sound, then comes for her; one that crashes in is out of sight until then, then flies straight in, slowing, and comes for her. Ordinary crows now wake only within 1800 (they woke at 7500 before), so note if they feel too quiet; also whether the rush's two spots are in the room you saw | this commit |
| [ ] | Enemies going round furniture, and how fair a crowd feels (T1-5) | `1-00` and `2-09` or any room with desks: keep a desk between Aya and a zombie, then a dog or Licker; let three or more close in; escape and walk off | They come round the desk without swinging back and forth or stopping at a corner; a slow turner pausing to face a corner looks natural; you can see the first hit coming, hits come one at a time, and escaping gives time to get clear | this commit |
| [ ] | Battle camera change in a room with an undrawable camera (T0-5) | Fight in a room where the log once showed "battle camera N: ..." and walk Aya across camera zones | That line shows once per camera, not every frame; the picture follows when the camera can be drawn | this commit |
| [ ] | Scripted zombies and Kendo's death | Play 1-01 (gun shop) | Section "Zombies grabbing people in scenes" | `cde15478` |
| [ ] | Aya held, struck, knocked down and killed; blood, sounds and pad shakes | Fight zombies, a licker, dogs, Mr. X, G | Section "Fights" | `6c5e1573`, `389a34c1`, `46b209b7` |
| [ ] | Scene objects, water and changing props | Play the sewers and a room with a flashing panel | Section "Fights", scene object lines | `16cf91a4`, `e3a9e1fb`, `4955a39b` |
| [ ] | RE2 knife and weapon models, Skip doors | Turn on the switches in the menu | Sections "Weapon change and effects volume" and "Doors" | `811a579a`, `ed3834cf` |
| [ ] | Where Leon's gun parts lie (balance sim's guess) | On Leon's disc, note the room and story point where Handgun Parts, Magnum Parts and Shotgun Parts are picked up, and that Leon's handgun is in the first item box | `tools/re2_design_check.py` guesses stage 2, 4 and 6 (`PARTS_STAGE`). Right if the stages match; if not, fix `PARTS_STAGE` and re-run the sim | balance sim, inventory design |
| [ ] | How much BP RE2 kills pay (balance sim) | Play Leon A on RPG Balanced, clearing every room; note Aya's BP and bag size at the end of each stage (street, police station, sewers, factory, lab) and what one zombie, one licker and one dog pay | `tools/re2_design_check.py --bp-attack` can then use the real BP; right when each stage's BP is written down | balance sim, inventory design |
| [ ] | Story packs: RE1's Barry as Kendo (R1) | Import RE1 and RE2. Copy `docs/re_story_example/barry_at_kendos` into the `re_story` folder beside `import`, start RE2 and go into the gun shop (1-01). Then turn **Story packs** off and choose **Start** again | Barry stands where Kendo did, empty-handed (this part was checked without a window). Kendo's lines are silent with a subtitle at the bottom; Leon's or Claire's are heard. The scene waits as long as before and nothing asks for a button. The gun cases have a new message. Watch the zombies break in later: Barry takes the fall. Off: Kendo is back, voice and all | Story packs commit |
| [ ] | Story packs: a note in new words (R2) | With the same example pack (copy it again), pick up the Memo to Leon, or have it already. Open **Files** and read it. Then turn **Story packs** off and open it again | It is called Barry's Memo when picked up and in the list, and has two pages over the memo's own picture. Every other note is as before. Off: the original name and pages | Story packs commit (R2) |
| [ ] | Side Pack makes the case 10 (inventory build, step 0) | On Leon's disc, at the Machine Gun / Side Pack choice pick the Side Pack, then pick up items until the case is full; save, load, and fill it again | The case takes a 9th and 10th item after the Side Pack and still holds 10 after loading. Picking the Machine Gun instead keeps 8 | inventory build, `re2_pocket_slots` |
| [ ] | RE2's herbs and spray heal as in RE2 (inventory build, step 0) | Take a few hits, then use a First Aid Spray from the first item box, a Green Herb, and a Green+Red mix; try to use a Red Herb alone and Handgun Parts | Spray and Green+Red heal fully, Green a quarter of Aya's max HP; Red alone and the parts can't be used; Green+Red mixes into Mixed Herb (G+R) | inventory build, `re2_heal_spec` |
| [ ] | Ammo carry cap (inventory build, step 1) | With per-type ammo on (F1 > Ammo), play Classic RE2 and pick up handgun bullets until Aya holds close to 250; try one more pickup, leave, come back with fewer. Repeat on RPG Balanced (cap 500) | Over the cap the bullets stay on the floor whole with "Can't carry any more"; after firing some, the same pickup is taken. Shared Bullets (ammo off) still goes to 999 | inventory build, `pe_re_ammo_fits` |
| [ ] | HD room pictures show (HD packs) | Dump with `PE_HD_DUMP=<folder>`, visit a few rooms, upscale two of the dumped pictures (any tool), put them in `hd-packs/test/background/room/<room>/camera-<NN>.png` with an `hd-pack.json` for `re2` (`docs/HD_PACKS.md`), run at internal resolution 2x or more | Those two cameras look sharp, the rest look as before; the log names the pack and each picture used | HD packs commit, `docs/HD_PACKS.md` |
| [ ] | HD room pictures line up with masks, shakes and battles | In an HD room, walk Aya behind a mask (a desk, a doorway), trigger a shake if the room has one, start a battle there | Masks cover Aya at the same edges as before, no seams or gaps at the picture's middle, the battle backdrop is HD too; a room with a scrolling background or line moves shows the original | HD packs commit, `docs/HD_PACKS.md` |
| [ ] | Original shows where it should (HD packs) | Same pack at 1x; then with a picture of the wrong shape; then with the pack folder renamed | 1x: originals, one log line; wrong shape: original, log says why; no pack: originals, no errors | HD packs commit, `docs/HD_PACKS.md` |
| [ ] | Another program's HD mod mapped (HD packs) | Dump the rooms, then `tools/hd_pack_map.py --originals <dump>/re2 --pack <an HD mod's folder you own> --out hd-packs/overlay --id overlay` | `report.txt` matches most rooms with small differences; in game the matched rooms are HD; nothing was copied into `hd-packs/overlay` | HD packs commit, `docs/HD_PACKS.md` |
| [ ] | Baton in its own slot (inventory build, step 2) | Start a new RE-Play game on each preset and open Aya's equip screen and item menu; fill the bag to its size; try to drop the baton and to put it in storage; fight a lone zombie with it; save, load, and stop | One baton, Attack 22 on Classic and RPG Balanced, 18 on Survival Hard; the header doesn't count it (5/10, not 6/11) and a full bag still takes its size in other items; drop and storage refuse it; it's still there after a load; after Stop, Aya's PE bag has no baton | inventory build, `pe_re_melee_plan`, `g_InvExtraSlotCount` |
| [ ] | Baton with a full bag (inventory build, step 2) | Load a save where Aya's bag is full, then start RE-Play | The baton is made in the extra slot; nothing is pushed out of the bag and no 11/10 overflow shows | inventory build, `melee_keep` |
| [ ] | Story packs: your own recording (R3) | Record a few seconds as a WAV and put it in the `barry_at_kendos` folder as `hold_it.wav`. In its `pack.txt`, under `[voice both/1/0]`, change `play = off` to `play = hold_it.wav`. Choose **Your story packs > Read story packs again**, then go into the gun shop. Then rename the file and read the packs again | Your recording plays where Kendo's first line was, with the subtitle, and the scene waits for it. With the file gone, Kendo's own voice plays and **Your story packs > Found** counts a mistake | Story packs commit (R3) |
| [ ] | Story packs: switch in the middle of a scene (R3) | In the gun shop scene, open F1 and turn **Story packs** off, then on | Kendo and Barry change places at once, in the same pose | Story packs commit (R3) |
| [ ] | Story packs: the menu page (R4) | Open **F1 > Play imported games > Your story packs**. Choose **Open the packs folder**, **Write the lists of names** and **Check the packs**. Pick the example pack and set **Use this pack** to Off, then On, in the gun shop | The folder opens. The lists appear in it after a few seconds, and the check says there are no mistakes. Barry and Kendo change places. The rows read well: nothing important is cut off | Story packs commit (R4) |
| [ ] | Story packs: the guide (R4) | Follow `docs/RE_STORY_GUIDE.md` from the start to make a pack of your own. Better still, give it to someone who has never made one | The pack works without help from anyone. Note every place where you had to guess | Story packs commit (R4) |
| [ ] | Doors a script opens (5-03 to 5-08) | As Claire, **Testing > Stage** 5, **Room** 3, **Go to that room**. Choose **Go to the next event zone** and press Cross, a few times over, until she leaves the room | The door plays, then 5-08 is on the screen with its zombies, as through any other door. A fight there starts and ends normally | Scripted doors commit |
| [ ] | BP screen prices (inventory build, step 3) | With some BP on hand, open PE's Bonus Point screen on each preset; buy and take back one point of a gun's Attack, the baton's Attack, a gun's Range or Bullets, and Item Capacity | RPG Balanced: 100 BP a gun point, 50 a baton point, 100 for the rest; Survival Hard: 150, 75 and 150; taking a point back returns what it cost; the BP shown never goes below 0 | inventory build, `PE_HOOK_BP_PRICE`, `pe_re_shop_price` |
| [ ] | Classic has no BP shop (inventory build, step 3) | Start RE-Play on Classic RE2, earn or load some BP, open the Bonus Point screen | The screen opens but every step is refused (error sound) and BP stays as it was; kills give no BP. If the open-but-refusing screen feels wrong, note it: hiding the menu entry is a later step | inventory build, `pe_re_shop_open` |
| [ ] | Item Capacity stops at the bag cap (inventory build, step 3) | On RPG Balanced, buy Item Capacity until it stops; repeat on Survival Hard; then gain a level | Buying stops once the bag would pass 20 slots on RPG Balanced and 16 on Survival Hard (error sound); a level-up can still grow the bag past that | inventory build, `pe_re_shop_bag_ok`, `bag_cap` |
| [ ] | BP per kill, and no double pay (inventory build, step 3) | On RPG Balanced note Aya's BP, kill one zombie, check BP; then a dog, a licker and a boss if you reach one; watch the log for "shop: kill paid" | A zombie adds 12, a dog 15, a licker 40 (RE-Play's guesses); each kill pays once; PE's own battle reward doesn't add its own BP on top. If PE adds BP too, note how much | inventory build, `pe_re_kill_points`, `add_points` |
| [ ] | Rough BP over a real run (inventory build, step 3) | Play the first stage on RPG Balanced, killing what you meet, and note BP at the end; note what you could buy with it | Roughly in line with the guess (a full RPG clear ~4,750 BP); if far off, note the BP and kills so the prices in doc 13.3 can be adjusted | inventory build, doc 13.3 |
| [ ] | Enemy HP cut (inventory build, step 4) | On RPG Balanced and on Survival Hard, fight a lone zombie in stage 1 and a licker in a later stage with the same gun as before this change; compare shots to kill | A few percent fewer shots: enemy HP is 0.94 of what it was in stage 1, down to 0.81 from stage 6 (doc 13.4); Classic RE2 is unchanged | inventory build, `hp_cut` |
| [ ] | Level band, lower half (inventory build, step 4) | With a low-level Aya (level 7), use **Testing > Stage** to go to stage 3 on RPG Balanced and start a fight; then the same at level 16; repeat on Survival Hard and Classic RE2 | At level 7 the log says "band: level 7 in stage 3, under the band: enemy HP x0.75" (Survival Hard x0.85) and enemies die sooner; at level 16 no band line and nothing changes; EXP is the same either way; Classic RE2 never logs a band line | inventory build, `pe_re_tuning_band_scale` |
| [ ] | Rare bullet drop (inventory build, step 5) | On RPG Balanced, carry only the handgun and kill about 60 enemies (zombies in the RPD halls are quickest); count the "drop:" lines in the log and the toasts after each win; repeat about 60 kills on Survival Hard, then on Classic RE2 | RPG: about 2 drops (1 in 30 kills), Hard about 1 (1 in 60), Classic none; each win with a drop toasts "Found Handgun Bullets xN" with N 4 to 8, and the bullets are in her reserve at once | inventory build, `pe_re_drop_roll` |
| [ ] | Drop only for a carried gun, cap holds (inventory build, step 5) | Carry only the shotgun (handgun in the box) and kill about 60 on RPG; then fill handgun bullets to the carry cap, carry the handgun and kill until a handgun drop shows | No handgun bullets drop while only the shotgun is carried (drops are shotgun shells 2 to 3, or none); at the cap the log says "drop: ... (refused: ...)" and no bullets are added | inventory build, `pe_re_ammo_drop` |
| [ ] | No PE rewards in RE-Play (inventory build, step 5) | Play 5 fights on RPG Balanced with the Rewards and Economy mods on, then 5 in a normal PE game | RE-Play: the items-found list after each win is empty except a bullet drop, no Junk, Tool or booster, and the Junk count doesn't change; the log says "rewards: N of PE's items found taken off the list" when PE would have given some; PE: rewards as before | inventory build, `reward_rules` |
| [ ] | Requisition hidden in RE-Play (inventory build, step 5) | During RE-Play open F1 and look under Economy; then load a PE save and look again | No Requisition page or link during RE-Play (a panel left on it opens at the top); in PE it is back and buying works | inventory build, `pe_menu_page_shown_if` |
| [ ] | Leon's handgun waits in the first box (inventory build, step 5) | New game as Leon on Normal, then on Easy, then as Claire; open the first Item Box | Leon's handgun is in the box with 18 loaded (Claire: her handgun with 13), once; Aya still holds her own handgun; on Arrange it's there once, not twice; the log says "new game: Normal" | inventory build, `re2_new_game_kit` |
| [ ] | Gun parts make RE2's custom guns (inventory build, step 5) | Take Leon's handgun from the box; get the Handgun Parts, open the case, Combine the parts with the handgun, then the handgun with the parts; same for the Magnum and Shotgun Parts | Each combine says "Made the Custom ..."; the part is gone; the custom gun is full (18, 8, 7) and still in hand if the plain one was; the log says "parts: weapon 0x.. made 0x.."; fighting a zombie, the custom gun takes fewer shots than the plain one | inventory build, `pe_re_inv_upgrade`, `pe_re_weapon_upgrade` |
| [ ] | Parts refuse the wrong gun (inventory build, step 5) | As Claire, carry her handgun and pick up Handgun Parts (or put a Magnum in the box and carry Magnum Parts) | Combine lists the gun but doesn't mark it; choosing it says "Those can't be combined." and nothing changes | inventory build, `weapon_recipe` |
| [ ] | A custom gun keeps its rounds through a save (inventory build, step 5) | Fire 3 rounds from the Custom Handgun, save at a typewriter, quit to the title, load | The Custom Handgun comes back in hand with 15 loaded, still stronger than the plain handgun | inventory build, save v6 weapons |

## Which rooms to play first

The scripted run (`mod-re-route`, tests/pe_re_route_test.c) plays the game
from its first room without PE, and notes room by room which script commands
ran and what was drawn (scene objects, see-through ones, water and water
parted by wading, colour and texture changes, a mirror). At the end it picks
the few rooms that between them show all of it, in the order the run reached
them, and says what each adds. Play those rooms first.

    PE_TEST_RE2_DISC=<RE2 disc image> PE_TEST_RE_COVERAGE=first-rooms.txt \
        build/mods/test-mod-re-route

Claire's disc, `PE_TEST_RE_SCENARIO_B=1` and `PE_TEST_RE_HUNK=1` give their
own lists. The run works game by game: each game has one entry
(tests/pe_re_route_game.h; RE2's is tests/pe_re_route_re2.c), and
`PE_TEST_RE_GAME` picks one when more than one disc is set.

## Sound audit (T0-4)

After importing a disc, check every imported sound and effect table in one go, without playing:

    build/mods/pe-re-audio-audit <store folder> re2

It prints one line per problem (a clip that's empty, offset, held loud, or spikes or clicks at its end; an
effect that keys no wave, or only some; a wave a table plays that the import didn't keep), then the counts.
Exit 0 means clean. Send the output if it isn't; T0-4 wants 0 broken effects and 0 end spikes on both discs.
Re-import first: the importer now stops each wave at its loop end.

## Memory

The same run ends with what it kept in memory: any room that held more on
every one of its visits (three or more), and anything still in use after the
session ended. Both are notes to look into, not failures. To check for leaks
and memory errors outright, build with the leak checker and run the tests:

    cmake -S . -B build-asan -DPE_SANITIZE=ON -DPE_MODS=ON -DBUILD_TESTING=ON
    cmake --build build-asan
    ASAN_OPTIONS=detect_leaks=1 build-asan/mods/test-mod-re-session

The memory notes are blank in that build, since the leak checker takes over
the memory counts the run reads.


- [x] Running **F1 > Import > Scan again** (or **Scan RE2**) on a clean store
      folder creates only `discs.json`, `sources.json`, and `catalog.json`
      under `<store>/re2/` — no bulk unpacked `<sha>/0/*` folders.
      *(Verified 2026-12-17 in headless `parasite-eve-pc` on RE1/RE2/RE3/DC1/FF7/FF8 and `mod-import-flow`.)*
- [x] Entering RE2 rooms, opening doors, playing sounds/music, and triggering
      an `.STR` movie all load cleanly on demand straight from the RE2 disc
      images (keep the disc images in place).
      *(Verified 2026-12-17 via `test-mod-re-session`, `re2_alligator_canister.py`, `re2_rpd_licker.py`, and Disc 2 room walk.)*
- [x] An existing extracted store (without `discs.json`) still loads as before.
      *(Verified 2026-12-17 via `mod-import` and `mod-rdt` legacy fallback tests.)*

## Every room: the Scripts line

F1 > RE-Play > **Scripts** shows what the room's scripts did:
`N tasks running; N instructions, N skipped (first 0xNN), N never yielded (at 0xNN), longest run N; ...`

- [ ] **skipped is 0** in every room you enter. Every RE2 opcode is handled
      now, so a nonzero count (and its first opcode) is a bug to report.
- [ ] **never yielded stays 0**. Scripts run until they yield, as RE2 runs
      them, so a count there means a script looped forever without yielding
      (RE2 itself would hang); the position after "at" names the loop.
- [ ] **longest run stays far below 65,536**. That is a quarter of the guard
      (`pe_re_run_guard.h`); a room near it is worth reporting.

## Fades (Sce_fade_set / Sce_fade_adjust)

- [ ] Story scenes that fade to black fade smoothly, not with a cut.
- [ ] A white or red flash (shots in cutscenes, the G / Tyrant scenes) shows and
      clears by itself.
- [ ] Leaving the room mid-fade leaves no tint on the next room or on PE.

## Shake (Sce_shake_on)

- [ ] Quakes and impacts shake the room picture and its foreground together
      (they must not come apart).
- [ ] Aya, the enemies and the collision don't move with the shake (by design:
      only the picture and masks shift).
- [ ] The picture is back in place once the shake stops.

## Wavy and sliding lines (Sce_line_main)

- [ ] Scenes that ripple or slide the screen line by line show it on the room
      picture; the foreground moves with it (each piece as its middle line).
- [ ] No gaps or torn strips once the effect ends.

## Actor shadows (Kage_set)

- [ ] Rooms whose scripts call `Kage_set` draw soft dark oval shadows under
      the actor's feet on the floor, following Aya and live enemies cleanly.
- [ ] Shadows fade with room transitions and clear when leaving the room.

## Room lights per camera (Light_*_set)

- [ ] Walking between camera cuts and through lit/dark areas tints Aya and
      imported enemies/NPCs to match the room's per-camera lighting and script
      light changes (`Light_pos_set`, `Light_kido_set`, `Light_color_set` and
      their `*2` forms).
- [ ] Returning to PE restores PE's own room lighting cleanly.

## Head turns and part edits (Plc_neck, Parts_set)

- [ ] In scenes where an RE2 character (Ada, Ben, Marvin, Annette, a zombie)
      turns their head to look at Aya, another character or a spot, the head
      turns that way smoothly over a few frames, not in one jump, and no further
      than RE2 lets a neck turn (45 degrees aside, about 27 up or down). A nod
      or a head shake plays as a few dips or turns and then the head rests.
- [ ] Parts a scene hides or turns (Parts_set) disappear or turn. If a part
      vanishes, jumps or twists where it shouldn't, note the room. The fields
      now follow the decompiled game (colour changes no longer hide a part).
- [ ] Aya's own head doesn't turn: she is PE's model, not RE2's (by design for now).

## Doors (RE2's door scenes)

Going through a door now plays the door file's own scene, as RE2 does: black in
place of the room, the door opening in 3D, its sounds, then the next room fades in.

- [ ] Each kind of door (wooden, double, metal, shutters, stairs up and down,
      ladders) shows a door, not an empty black screen, and it opens the way it
      does in RE2. Note the room and the door if not. A log line "door: no scene
      for ..." means that door file wasn't imported; "Door model N: no ..." means
      its model wasn't found.
- [ ] The door fills the screen about as it does in RE2: not tiny, off to one
      side, upside down or mirrored (the camera is the game's: x 10000 looking at
      the origin, 290 pixels).
- [ ] It's lit, not black or washed out, and doors that fade in (attr2 0x100)
      brighten and dim smoothly.
- [ ] The timing feels like RE2's: the scene runs at the game's 60 frames a
      second. A scene that ran on for 30 seconds is cut off (log line "cut off").
- [ ] The sounds: the opening sound as the door moves, and the closing sound at
      the end for doors that have one. A wrong or missing sound means the guess
      that the script's sound n is the bank's wave n + 1 is wrong: note the door.
- [ ] Locked doors that RE2 shows with a message over the door (the door files
      0x32 and 0x34): the message isn't drawn yet.
- [ ] Rooms whose own scripts used to show a door model in the room (a door that
      swung in place) no longer do: Door_model_set belongs to the door scenes.
- [ ] With **F1 > RE-Play > Skip doors** on, a door goes to black and the next
      room fades in within half a second: no door scene and no door sounds.
      Turned off again, the next door plays its scene. Either way Aya comes in
      at the right place in the next room.

## People walking in scenes (Plc_dest)

People in cutscenes take their walk, run and idle from their model's second move set and their
back steps from its first, as RE2 does (SPL_SCE.C Spl_sce04-09). Before, the clip came from the
wrong set, so legs could walk one way while the body went the other. The disc has to be scanned
again once for the new move sets (the enemy reader's version went up).

- [ ] Kendo's gun shop scene (Leon, room 101): whenever Kendo walks, his legs step the way he
      moves, and he goes to his idle pose when he stops.
- [ ] Anyone who backs away in a scene steps backward with a back step, facing away from where
      they're going, not a forward walk played in reverse.
- [ ] Aya, when a scene backs her up, plays her walk in reverse for both back step kinds.

## Zombies grabbing people in scenes (gun shop, Leon, room 101)

The zombies in Kendo's scene now run RE2's own scripted zombie steps, and the grab is handed to
Kendo with the zombie's own grab moves, as RE2 does. Before, the zombies played guessed moves
and Kendo never got the grab, so his death didn't play.

- [ ] The zombies walk in, lunge with their arms out and grab Kendo.
- [ ] Kendo plays his death while held, lined up with the zombie, and ends lying still.
- [ ] Kendo's legs and arms move like a person, not stretched or broken (if they look like
      Kendo's own idle instead, the zombie's moves didn't fit his model: tell me).
- [ ] After the grab the zombies kneel and feed on him.
- Not expected yet: the grab's sounds, blood, and a killed zombie fading out.

## 3D sprite effects (Sce_espr3d_on)

- [ ] Scenes with 3D sprite effects (sparks, splashes, smoke set as 3D
      sprites) now show them, where the scene puts them, and they end on
      their own. Their size now follows the game's own sizing: note any that
      look far too big or too small, or any you expect that don't show at all
      (an effect whose size is 0 stays hidden, as in the game, though a move
      RE-Play doesn't run yet may grow it).

## Effects on Aya's body

- [ ] An effect a scene attaches to the player's hand, head or another part
      (a muzzle flash, blood, a glow) shows on Aya's matching part and
      follows it as she moves. Note the room if it sits on the wrong side
      (her arms' left and right are a guess) or floats off her.

## Controller vibration (Vib_set0 / Vib_set1 / Vib_fade_set)

- [ ] Scenes that rumbled on the PlayStation rumble the pad: short bumps (the
      small motor) and longer, stronger or ramping ones (the large motor).
- [ ] The rumble stops when the scene ends, on leaving the room, and on
      returning to PE. It never keeps going.

## Weapon change and effects volume (Weapon_chg, Se_vol)

- [ ] Where a scene hands the player a weapon, Aya ends up with it equipped
      (or her own weapon, for "none").

RE2's own weapon models in her hand need the RE2 weapon models imported (F1 >
Import) and the Wardrobe mod on. In the field they show where her gun is out,
and while she walks about with **Wardrobe > Weapon looks while walking** on.

- [ ] Holding an RE2 gun she picked up in the game, the model in her
      hand is RE2's for Leon's or Claire's scenario, not Parasite Eve's. It sits
      in her grip, points the way she aims, and is about life size.
- [ ] The grenade launcher's model changes with the rounds loaded (explosive,
      flame, acid): use **Testing > Load the next rounds**.
- [ ] A scene that hands her a weapon she doesn't carry shows that weapon in
      her hand until she picks another in the menu.
- [ ] A scene that empties her hand (Weapon_chg 0) shows no weapon in the field
      until she picks one; in a fight she still has hers.
- [ ] With **RE-Play > RE2's knife** on, a scene that gives her the knife shows
      RE2's knife in her hand even while her weapon is a gun. Off, she keeps her
      own weapon there.
- [ ] Switching to a Parasite Eve weapon, or **Stop**, brings back her own look.
- [ ] In a battle she shows the look of the weapon she fires, never the knife.
- [ ] Without the RE2 weapon models imported, she keeps Parasite Eve's weapon
      (log line "hand: ... isn't imported").
- [ ] Sound effects dip during the scenes that turn them down and come back.

## Footstep sounds by floor (Flr_set)

- [ ] Walking across different floor materials (e.g. concrete, puddles, metal
      grates, stairs) plays the room's own footstep for that floor, a different
      one when running, and never an unrelated sound. `pe_mods.log` names each
      sound once per room ("sound re2:...: playing"). Floors follow the room's FLR zones and `Flr_set` overrides, respecting `Se_vol`.

## Healing and poison (Plc_heal, Poison_ck, Poison_clr)

- [ ] Where an RE2 scene restores the player (Plc_heal), Aya's HP goes to full,
      on the field and on the status screen, and any poison is gone.
- [ ] Poison from a PE fight is gone once the fight ends (PE clears ailments
      then), so Aya walks RE2 rooms unpoisoned and the status screen shows no
      poison icon. A scene that checks for poison takes its "not poisoned" path.

## Map screen (Map_flg, St_map_hint)

- [ ] Pressing **Start** opens Status with a **Map (Stage N)** option even when
      pockets are empty, listing visited rooms (`*` for current room), live
      exits (`visited` vs `new`), and other visited stages.
- [ ] Picking up a map or triggering a script `St_map_hint` opens the map
      screen on that area once any pickup message closes.

## Fights (docs/RE_PLAY_BATTLES.md, open exit checks)

- [ ] **Full wave:** a room with more than seven zombies (Claire B 1-1D has
      seven, 1-03 nine): every one in view joins over the fight, past the cap
      of seven by the waiting list.
- [ ] **Floor check:** in 1-03, only enemies on Aya's floor take part.
- [ ] **Bosses:** G's embryos join the G fight; the Alligator canister and the
      Tyrant launcher finishes still work.
- [ ] **Escape grace:** after Escape, no fight starts during the grace period;
      the survivors stand where the fight left them.
- [ ] The off-screen target arrow: note whether it still sits about 30 px low.
- [ ] **Scene objects:** props the scripts place (boxes, a raised statue, the
      sewer's water) show in the room, in place, lit like the room, and only
      from the cameras that should see them; see-through ones are see-through.
- [ ] **Flashing props:** a prop whose colours or picture change (a blinking
      panel, a screen) steps through its looks as in RE2; note one that shows
      wrong colours or stays still. Props drawn from the same picture as a
      changing one change with it (as RE2's shared texture page does); note a
      prop that changes alone when its twin should too, or one that changes
      when it shouldn't.
- [ ] **Water:** in a room with water (the sewers), wading Aya, the partner
      and enemies break the surface into finer pieces around them; note any
      gaps or water drawn where the room shows none.
- [ ] **Held by a zombie:** in a fight, a zombie that grabs Aya from the front
      plays Leon's (or Claire's) grab and then the struggle over and over, and
      she faces it; from behind, the behind grab, facing away. When it lets go
      she plays the push-off, then her own pose again. Note how far from the
      zombie she stands (RE2 puts her against it; she stays at arm's length).
- [ ] **Held by roaches or a plant:** with roaches on her, she plays the
      shaking-off clip over and over until the last one drops, without turning.
      A plant's catch pulls her in and holds her: two squeezes, then it lets her
      go with the push-off unless she struggles free first (keep pressing keys).
      A zombie lying on the floor grabs her with its low grab clips.
- [ ] **Killed:** killed while a zombie holds her, she plays the death in its
      arms over and over (in a plant's catch, its own kill clip);
      killed any other way, Leon's or Claire's own death,
      lying still at its end. Note whether PE's game over cuts it short.
- [ ] **Knocked about:** a dog, a spider or a moth pushes her to the side (the
      other side from behind); a small spider, a licker's tongue, Mr. X's swing
      or the Tyrant's single swing staggers her; Mr. X's punches and the Tyrant's
      dash throw her, getting up after from behind; G's first form knocks her
      down, and pressing keys gets her up sooner. She stays where she stood while
      it plays (RE2 slides her; note how much that is missed). A dog that kills
      her from the front plays its own kill.
- [ ] **Grab and hit feedback:** a zombie's grab and each bite make their
      sounds and shake the pad (none with VIBRATION OFF on the option screen);
      killed as it feeds, blood comes from her neck; a licker's claw draws blood
      and shakes the pad; Mr. X's swing and the Tyrant's dash make their sounds.
      Needs the RE2 sounds imported again.

## Not expected to show yet

Everything the scripts set up is now drawn by PE1, though not all of it matches
RE2 exactly (docs/RE2_SCRIPT_COMMANDS.md lists what is close but not exact).
Note anything the scripts clearly do that doesn't show:

- [ ] **Mirror:** in a room with a mirror, Aya and the people near her show in
      it, dimmed, and only while they stand in front of it.
- [ ] **Background scroll:** a scene that slides the background (a lift, a
      long corridor shot) moves it smoothly, with no tear at the edge.
- [ ] **Changed sprites:** a scene that changes a running effect part way (a
      spark that drifts off, smoke that turns) shows the change.
