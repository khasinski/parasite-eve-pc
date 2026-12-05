# Phone Calls

**F1 menu:** `F1 → Phone Calls` &nbsp;|&nbsp; **Mod name:** `Phone Calls`

After Aya saves at a phone, she can stay on the line for a short conversation with characters like Daniel, Wayne, Cathy, Chief Baker, or Dr. Maeda — right inside the game's own dialogue boxes.

> [!TIP]
> **Want to write your own calls?** You don't need to know how to code! Every call is just a plain text file you can edit in Notepad. Jump straight to the **[Phone Calls Writer's Guide](../mods/pe_phone/README.md)**.

---

## In-Game Settings (`F1 → Phone Calls`)

| Setting | Options | Default | What it does |
|---|---|---|---|
| **Phone calls** | `Ask after saving`, `Always call`, `Off` | `Ask after saving` | Choose whether the game asks *"Stay on the line?"*, plays a call right away, or turns calls off. |
| **Ask without saving too** | `Off`, `On` | `On` | Also offer a call if you use a phone and choose **No** to saving (or back out of the save screen). |
| **Call tone** | `Mixed`, `Serious only`, `Funny only` | `Mixed` | Filter casual and story calls by mood. *(Important gameplay calls always play either way.)* |
| **Phone sounds** | `Off`, `On` | `On` | Play the phone's pick-up, dialing, and hang-up sounds during calls. |
| **Crossover calls** | `Off`, `On` | `On` | Allow fun crossover calls referencing other classic games (Resident Evil, Final Fantasy, Dino Crisis). |

### Helpful Features in the F1 Menu
- **Call log** (`F1 → Phone Calls → Call log`) — View and replay calls you've already heard on this save.
- **Forget heard calls** — Resets which calls your save remembers hearing, so one-time calls can play again.
- **Last phone** — Shows the exact room number, day, and story progress of the last phone you used (handy when writing your own calls).
- **Important calls come back if you hang up early** — If you press **Circle** to hang up early during a gameplay call (like Wayne's call at Central Park), it won't count as heard, so you can catch it next time you save.

---

## Editing & Writing Your Own Calls (`pe_calls/`)

Every call in the game lives as a plain `.txt` file inside the **`pe_calls/`** folder in your preferences folder. Press **F1 → Writing calls → Open calls folder** to open it in one click!

- **`pe_calls/pe1/`** — The game's own calls, split neatly by day (`day1.txt`–`day6.txt`), plus `chatter.txt`, `crossover.txt`, `places.txt`, and `pack.txt`. You can browse all of them right here on GitHub in **[`mods/pe_phone/calls/pe1/`](../mods/pe_phone/calls/pe1/)**.
- **`pe_calls/shops/`, `wardrobe/`, `collection/`** — Bonus call packs added by other mods when those mods are turned on.
- **`pe_calls/README.txt`** — A quick reference automatically kept up to date by the game.
- **Your own calls** — Drop any `.txt` file directly in `pe_calls/`, or create your own folder like `pe_calls/my_calls/`.

> [!NOTE]
> **Safe updates & mistake protection:**
> - When a new version of the game releases, untouched calls update automatically while **your edits are kept** (backups are saved in `.backup/`, and any conflicts go into `<file>.new`).
> - If you accidentally make a typo while editing a built-in call, the game logs the exact line number in `pe_mods.log` and temporarily plays the original call until you fix your typo.
> - To turn off automatic updates for `pe1/`, add `updates = no` under `[pack pe1]` in `pe1/pack.txt`.

### Testing Tools (`F1 → Writing calls`)
- **Reload calls** — Loads your text edits immediately without restarting the game.
- **Try call** + **Play it now** — Preview any call right away without needing to save at a phone.
- **Check calls** — Checks every call for lines that are too wide, typos in conditions/actions, or broken links, and writes a clear list to `pe_mods.log`.
- **Write report** — Creates `pe_calls/report.txt` showing every day and every phone, with exact call order and random odds.
- **Upgrade call files** — Safely upgrades older format 1 call files to format 2 (keeping `.v1.bak` backups).

---

## Complete Writer & Modder Guides

Browse the modular guides below — each one is written in plain English with ready-to-copy examples:

| Guide | What you'll learn |
|---|---|
| **[Phone Calls Guide Home](../mods/pe_phone/README.md)** | 60-second quickstart, how the game picks calls, and troubleshooting tips. |
| **[Writing Calls](../mods/pe_phone/docs/writing-calls.md)** | Copy-paste examples for every type of call (funny chatter, story chains, rewards, radio, groups, Disc 2) + full settings table. |
| **[Locations, Phones & Callers](../mods/pe_phone/docs/locations-and-callers.md)** | Every phone name, room number, area, story day, disc, and character name in Parasite Eve. |
| **[Conditions, Actions & Items](../mods/pe_phone/docs/conditions-actions-items.md)** | Make calls react to Aya's HP, ammo, BP, items, EX Game, or mods — plus rewards and a full item list. |
| **[Pools, Packs & Testing](../mods/pe_phone/docs/pools-and-packs.md)** | Organize multi-file packs, control random chances, set daily limits, and add your own F1 on/off switches. |
| **[Other Games & Mods](../mods/pe_phone/docs/other-games-and-mods.md)** | Write calls for Resident Evil 2, Metal Gear Solid (Codec), or any installed mod. |
| **[Translating Calls](../mods/pe_phone/docs/translating-calls.md)** | Translate and culturally adapt calls into any language (you can freely change jokes, phrasing, and line count!). |

See the [Mod Directory](MODS.md) to find where your preferences folder lives on Windows, macOS, and Linux.
