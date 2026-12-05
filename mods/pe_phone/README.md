# Phone Calls — Writer & Modder Guide

After Aya saves at a phone, she can stay on the line for a short call in the game's own dialogue boxes. Every call in the game is a plain `.txt` file that anyone can read, edit, translate, or expand — no programming required.

## Documentation Map

This guide is split into focused modules so you can jump straight to what you need:

| Guide | What's inside |
|---|---|
| **[Writing Calls](docs/writing-calls.md)** | Step-by-step examples for every call type (chatter, story, chained calls, gameplay/reward calls, radio, groups, disc-only) + full settings cheat sheet. |
| **[Locations, Phones & Callers](docs/locations-and-callers.md)** | Complete tables of every Parasite Eve phone, room number, area, story day, disc range, and built-in caller name — plus how to add new phones or other games. |
| **[Conditions, Actions & Items](docs/conditions-actions-items.md)** | Making calls react to Aya's HP, ammo, BP, inventory items, playthrough (EX Game), or active mods — plus `does` actions and a Parasite Eve item list for `aya.has.<item>`. |
| **[Pools, Packs & Testing Tools](docs/pools-and-packs.md)** | Building multi-file packs, controlling random odds with pools, limits, cooldowns, F1 on/off switches, release updates, and in-game testing tools (`Check calls`, `Write report`). |
| **[Other Games & Mod Integration](docs/other-games-and-mods.md)** | Writing calls for imported games like Resident Evil 2 (`game = re2`, typewriters, named rooms), reacting to any mod (`mod.<id>`), and C mod hooks (`offer_spot`, `add_file`, `add_action`). |
| **[Translating Calls](docs/translating-calls.md)** | Translating and adapting calls into other languages (`pe_calls/lang/<code>/`), including flexible whole-call adaptation when jokes or idioms don't translate literally. |

---

## 60-Second Quickstart: Write Your First Call

1. **Open your calls folder:** In the game, press **F1 → Writing calls → Open calls folder** (this opens `pe_calls/` beside your preferences).
2. **Create a new text file** in `pe_calls/`, for example `pe_calls/my_calls.txt`, and paste:

```ini
format = 2

[mine/hello_park]
caller = Daniel
kind = story
tone = serious
day = 2
phones = central_park
priority = 20
once = yes
them: Dollis. You make it into the park okay?
aya: I'm inside, Daniel. {name} out.
them: Keep your head down.
```

3. **Test it immediately (no restart needed):**
   - Press **F1 → Writing calls → Reload calls** — you'll see a toast confirming how many calls loaded.
   - Select your call under **Try call** and press **Play it now** to preview it right in the game.
   - Press **Check calls** to verify every line fits in the game's dialogue box with no typos.

> **Tip:** `{name}` is automatically replaced with whatever name the player gave Aya.

---

## How the Game Picks a Call

When Aya saves at a phone, the game checks every loaded call that fits the current **phone**, **day/disc**, **tone**, and **conditions**, then picks in this order:

1. **Gameplay calls** (`kind = gameplay`) — highest `priority` not heard yet. These ignore the player's *Call tone* filter, and only count as heard if finished to the last box (hanging up with Circle lets them come back later).
2. **Story calls** (`kind = story`) — highest `priority` not heard yet.
3. **Random chatter** (`kind = chatter`) — drawn randomly through the pools by `weight`, avoiding the last 5 calls played so you don't hear repeats back to back.

---

## In-Game Tools (F1 Menu)

- **F1 → Phone Calls:**
  - *Phone calls* (`Ask after saving` / `Always call` / `Off`), *Call tone* (`Mixed` / `Serious only` / `Funny only`), *Phone sounds*, and any pool switches (like *Crossover calls*).
  - **Call log** — browse and replay calls heard during the current playthrough.
  - *Last phone* — shows the exact room number, story value, and day of the last phone you used.
- **F1 → Writing calls:**
  - *Open calls folder*, *Reload calls*, *Try call* + *Play it now* / *Ask now*.
  - *Check calls* — measures every box with the game's font and flags unknown conditions/actions, broken `after` chains, non-phone save rooms, and stale translations in `pe_mods.log`.
  - *Write report* — writes `pe_calls/report.txt` listing every day and phone with its exact set-call order and random chatter percentages.
  - *Upgrade call files* — converts older format 1 files to format 2 (keeping `.v1.bak` backups).
