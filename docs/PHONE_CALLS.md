# Phone Calls

Manage mods name: **Phone Calls**. Page: **F1 → Phone Calls**.

After Aya saves at a phone, she can stay on the line for a short call.

| Setting | Choices | Default |
|---|---|---|
| **Phone calls** | Ask after saving, Always call, Off | Ask after saving |
| **Ask without saving too** | Off, On | On |
| **Call tone** | Mixed, Serious only, Funny only | Mixed |
| **Phone sounds** | Off, On | On |

- Calls you have heard are remembered in your save. **Forget heard calls** clears that list.
- A call that matters for play (like Wayne's at Central Park) only counts once you hear it to the
  end. If you hang up early or leave, it comes back. These calls are kept in the save's companion
  file (`.pe-ext`); if that file is full, the **Calls** row says so and they are only remembered
  until you quit.
- **Writing calls** page: write your own calls as text files in `pe_calls/` in your preferences
  folder. **Open calls folder** opens it.
- **`README.txt`**: how calls are written. The game writes it at start, so it always matches
  your version.
- **`pe1/`**: the game's own calls, one file per day plus `chatter.txt` and `crossover.txt`;
  `places.txt` names the phones and areas, `pack.txt` the pools and callers. Edit any of them.
  A call you break is left out and the game's own version plays until you fix it (the log says
  which).
- **New calls from an update**: a newer version of the game updates `pe1/` call by call. Calls you
  haven't changed take the new version; calls you changed are kept. If the update changed one of
  your calls too, its version goes beside the file as `<file>.new` (not loaded). What happened is
  in `update-report.txt` and on the **Call updates** row; the files from before the update are
  kept in `.backup/`. Put `updates = no` under `[pack pe1]` in `pe1/pack.txt` to stop updates,
  or delete the `pe1` folder to get the game's calls back.
- **Other files**: every other folder in `pe_calls/` is a pack of your own, and every loose `.txt`
  file adds more calls.
- **Old call files**: a `pe1.txt` from an older version still plays if you edited it.
  **Upgrade call files** moves it into `pe1/` and brings every older file to the new format
  (the old files are kept in `.backup/`, `upgrade-report.txt` lists the changes).
- **Call log**: **F1 → Phone Calls → Call log** lists calls heard this playthrough so you can replay them.
- **Testing**: **Reload calls** picks up your changes without restarting, **Try call** plays
  one, **Check calls** validates boxes/conditions/actions/chains, and **Write report** writes
  `pe_calls/report.txt` with exact call odds per day and phone. Mistakes are written to `pe_mods.log`.

## Full Writer & Modder Guide

For step-by-step examples, complete phone/room/area/item lists, pools, conditions, actions, other games (RE2, MGS), and translations, see the **[Phone Calls Writer & Modder Guide](../mods/pe_phone/README.md)**:

- [Writing Calls (examples & settings cheat sheet)](../mods/pe_phone/docs/writing-calls.md)
- [Locations, Phones, Days & Callers](../mods/pe_phone/docs/locations-and-callers.md)
- [Conditions, Actions & Item Reference](../mods/pe_phone/docs/conditions-actions-items.md)
- [Pools, Packs & Testing Tools](../mods/pe_phone/docs/pools-and-packs.md)
- [Other Games & Mod Integration (RE2, MGS, `mod.<id>`)](../mods/pe_phone/docs/other-games-and-mods.md)
- [Translating & Adapting Calls](../mods/pe_phone/docs/translating-calls.md)

See the [mod directory](MODS.md) for the preferences folder location.
