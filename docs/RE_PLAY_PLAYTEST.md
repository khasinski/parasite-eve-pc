# RE-Play playtest checklist (RE2)

What to try in the game after the December 2026 script work (PR #283), and what
each result should look like. Mark a line with what you saw and the room it was
in. Anything that looks wrong: note the room (stage-room, e.g. 1-00), the camera,
and the F1 **Scripts** line (below) at the time.

Setup: PE's title, into RE-Play with the RE2 store, a controller with rumble
connected.

## Disc-backed indexing & on-demand loading

- [ ] Running **F1 > Import > Scan again** (or **Scan RE2**) on a clean store
      folder creates only `discs.json`, `sources.json`, and `catalog.json`
      under `<store>/re2/` — no bulk unpacked `<sha>/0/*` folders.
- [ ] Entering RE2 rooms, opening doors, playing sounds/music, and triggering
      an `.STR` movie all load cleanly on demand straight from the RE2 disc
      images (keep the disc images in place).
- [ ] An existing extracted store (without `discs.json`) still loads as before.

## Every room: the Scripts line

F1 > RE-Play > **Scripts** shows what the room's scripts did:
`N tasks running; N instructions, N skipped (first 0xNN), N over budget; ...`

- [ ] **skipped is 0** in every room you enter. Every RE2 opcode is handled
      now, so a nonzero count (and its first opcode) is a bug to report.
- [ ] **over budget stays 0**. A count there means a script looped without
      yielding.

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
      turns that way, and no further than a neck can (about 65 degrees aside).
- [ ] Parts a scene hides or turns (Parts_set) disappear or turn. If a part
      vanishes, jumps or twists where it shouldn't, note the room. The fields
      now follow the decompiled game (colour changes no longer hide a part).
- [ ] Aya's own head doesn't turn: she is PE's model, not RE2's (by design for now).

## Door models (Door_model_set)

- [ ] Rooms whose scripts place a door model (a door that swings or slides in
      the room rather than through the door screen) show it where the door
      is, turning when the scene opens it.
- [ ] Wrong model, wrong place or wrong turn: note the room. The model number
      is read as one of the room's own objects, but the decompiled game takes
      it from the door file's models (RE_PLAY_ROADMAP.md item 10), so a wrong
      model here is expected for now. A log line "Door model N: no ..." means
      that object wasn't found.
- [ ] Doors are gone after leaving the room and on returning to PE.

## 3D sprite effects (Sce_espr3d_on)

- [ ] Scenes with 3D sprite effects (sparks, splashes, smoke set as 3D
      sprites) now show them, where the scene puts them, and they end on
      their own. Note any that look far too big or too small: their size is
      read by a guess.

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
- [ ] Sound effects dip during the scenes that turn them down and come back.

## Footstep sounds by floor (Flr_set)

- [ ] Walking across different floor materials (e.g. concrete, puddles, metal
      grates, stairs) plays alternating left/right footsteps matched to the
      room's FLR zones and `Flr_set` overrides, respecting `Se_vol`.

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

## Not expected to show yet

These are handled by the scripts (so nothing is skipped) but PE1 doesn't draw
them yet. Missing them is not a bug; note any scene where they're badly missed:

- The mirror, water ripples, the background scroll, and what Esp_ctrl does to
  a running sprite.
