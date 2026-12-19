# RE-Play alpha: tester guide

RE-Play lets Aya play through Resident Evil 2's rooms, scripts and story inside
Parasite Eve, with Parasite Eve's fights. This is an alpha: we want to know
where it breaks, not how polished it looks. One page; the full checklist is
[RE_PLAY_PLAYTEST.md](RE_PLAY_PLAYTEST.md).

## What you need

- The mod build of the game you were given (the regular build has no mods).
- Your own Parasite Eve disc images (as for the base game).
- Your own **Resident Evil 2 (USA)** disc images: Disc 1 for Leon, Disc 2 for
  Claire. Nothing from RE2 ships with the build; it is read from your discs.
- A controller is best (pad shakes are part of what we test).

## Set up (once)

1. Start the game. Press **F1 → Manage mods**, turn on **All mods**, and
   restart.
2. **F1 → Import → Add a folder**: pick the folder with your RE2 discs, then
   **Scan RE2**. Wait until it says it's finished.
3. Load or start a Parasite Eve game, so Aya is standing in a room.
4. **F1 → Play imported games**: set **Game** to Resident Evil 2 (use
   **Refresh the list** if it isn't there), then **Title menu**.

## Playing

- The title menu offers **New Game** for Leon A, Claire A, Leon B and Claire B,
  **Continue current save**, **Continue from last room** and **Load saved game**.
- **Cross**: examine, pick up, go through a door. **Start**: items.
  **Select**: pause menu.
- Enemies start Parasite Eve fights, in the room or nearby. Dying ends in Game
  Over, as in Parasite Eve.
- Save at typewriters with an Ink Ribbon, as in RE2. The game also keeps a
  checkpoint every time you enter a room (**Continue from last room**).
- Stuck? **Select → Unstick scene** ends a scene that won't let go;
  **Back to last room** reloads the room's checkpoint. **F1 → Play imported
  games → Testing → Stage / Room / Go to that room** jumps ahead, keeping
  your items.

## What to try

- **Play a whole scenario.** Leon A or Claire A first, then a B scenario. Tell
  us how far you got and what stopped you.
- **Fights:** every fight should end, by winning, escaping or dying. Tell us
  about any that can't, and any that feel unfair.
- **Saves:** save at a typewriter, quit to the title, and load it. Do the same
  with **Continue from last room**, and after a boss fight. Anything missing
  after loading (items, opened doors, a beaten boss) is a bug.
- **Rooms and scenes:** a room that doesn't open, a scene that freezes, a door
  that leads nowhere, an event that doesn't happen.

## Already known (no need to report)

- Aya floats in room 4-0A, and some of her fight poses are wrong.
- Some scripted moments in 1-03, 3-05, 4-04 and 6-05 only partly play.
- Music a scene changes may go back to the room's own music after loading a save.
- Combat balance hasn't been tuned. Tell us when it blocks you, not that it's off.
- RE2's mirrors, background scrolls and some effects aren't fully drawn yet.

## Reporting a bug

1. Right when it happens: **Select → Write a bug report** (or **F1 → Play
   imported games → Write a bug report**). It saves a folder with a screenshot,
   the room, your save and what the room's scripts were doing.
2. Open `report.txt` in that folder and write what you did and what went wrong.
   The folder is under `bug-reports` in the game's settings folder; right
   after the report, the **Status** line in F1 → Play imported games shows
   the exact path.
3. Send us the whole folder, with `pe_mods.log` from the settings folder.

One bug per report. The room (shown as stage-room, like 2-0B) and what you
did just before matter most.
