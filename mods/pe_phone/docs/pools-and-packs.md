# Pools, Packs & Testing Tools

[Home](../README.md) · [Writing Calls](writing-calls.md) · [Locations & Callers](locations-and-callers.md) · [Conditions, Actions & Items](conditions-actions-items.md) · **Pools & Packs** · [Other Games & Mods](other-games-and-mods.md) · [Translating](translating-calls.md)

---

For a few calls, one `.txt` file in `pe_calls/` is all you need. Once you're writing a bigger set of calls, **pack folders** keep your files tidy and **pools** let you control random odds, daily limits, and F1 on/off switches.

---

## Organizing a Pack Folder (`pe_calls/<your_pack>/`)

Create a folder inside `pe_calls/` — for example `pe_calls/night_shift/`:

```text
pe_calls/
  night_shift/
    pack.txt       # pack title/author, shared [defaults], [caller], [pool]
    places.txt     # any new [phone] or [area] names (optional)
    day1.txt       # Day 1 calls
    day2.txt       # Day 2 calls
    chatter.txt    # random calls
```

### Why pack folders are nice
- **Shorter call IDs:** Inside `pe_calls/night_shift/`, `[park_chat]` automatically becomes `night_shift/park_chat`.
- **Pack-wide defaults:** A `[defaults]` section at the top of `pack.txt` applies to **every** file in the pack (and any file or call can still override it).
- **Easy on/off:** Put `enabled = no` in `pack.txt` to pause your whole pack without deleting anything.

### Example `pack.txt`

```ini
format = 2

[defaults]
tone = serious

[pack night_shift]
title = Night Shift Calls
author = Your Name
version = 1.0
enabled = yes
updates = yes
retired = old_removed_call
```

> [!IMPORTANT]
> Always put **`[defaults]` first** in any file that uses it — before `[pack]`, `[caller]`, `[pool]`, or any call.

> [!NOTE]
> Folders named `lang`, or starting with `.` or `_` (like `.base` or `.backup`), are reserved by the game and won't be read as call packs.

---

## Pools: Controlling Odds, Limits & F1 Switches

Think of a **pool** as a labeled bucket of random `chatter` calls. You can give a pool:
- A **share** of the random draw (so one theme doesn't drown out another).
- A **limit** (e.g. *at most 1 per day* or *2 per visit*).
- A **cooldown** (e.g. *wait at least 2 other calls before picking from this bucket again*).
- Its own **F1 on/off switch** — no coding required!

### Example: A Daniel Chatter Pool with a Daily Limit & F1 Toggle

```ini
format = 2

[pool daniel_chat]
share = 2
limit = 1 per day
cooldown = 2
switch = Daniel chatter
switch_default = on
switch_help = Extra casual calls with Daniel.

[night_shift/daniel_coffee]
caller = daniel
pool = daniel_chat
kind = chatter
them: Dollis. You eat anything since last night?
aya: Coffee counts, right?
them: Not even a little.
```

*What happens in-game:*
1. A new toggle called **Daniel chatter** appears in **F1 → Phone Calls** (after a restart if added via Reload calls).
2. Daniel's casual calls can play **at most once per story day**, with at least **2 other calls** in between.

### All Pool Settings

| Setting | Example | Plain-English Meaning |
|---|---|---|
| `parent` | `parent = crossover` | Nests this pool inside another pool (default: `general`). |
| `share` | `share = 3` | How often this pool is picked compared to sibling pools (`1`–`100`). Default: `1`. |
| `limit` | `1 per day`, `2 per visit`, `1 per phone`, `3 per playthrough`, `none` | Maximum number of calls from this pool in that window. |
| `cooldown` | `cooldown = 2` | Wait at least `N` other calls between two calls from this pool. |
| `fallback` | `fallback = yes` | Only plays if **nothing else** fits. |
| `switch` | `switch = Funny extras` | Adds an on/off toggle in **F1 → Phone Calls** (and creates `pool.<name>`). |
| `switch_default` | `on` or `off` | Whether the F1 toggle starts on or off (default: `on`). |
| `switch_help` | `switch_help = ...` | Short help line shown in the F1 menu. |

### Favoring Local Calls (`[pool general]`)

Want phone-specific calls to beat generic "anywhere" chatter more often? Put `prefer = boost` in `[pool general]`:

```ini
[pool general]
prefer = boost
boost = phone 4, area 3, day 2, disc 1, everywhere 1
```
- `mixed` *(default)* — pure `share` weights only.
- `nearest` — if a phone-specific call fits, it always beats a wider call.
- `boost` — gives narrower calls a weighted head start (e.g. `4×` more likely for phone-specific calls).

---

## Safe Editing & Automatic Updates

When you edit shipped packs (`pe1/`, `shops/`, `wardrobe/`, `collection/`):
- **Your edits are protected:** On a game update, untouched calls update automatically while your custom edits stay intact. If both you and the update changed the same call, your version wins and the update's version is saved next to it as `<file>.new` (with backups in `pe_calls/.backup/`).
- **Broken edits never crash the game:** If a typo breaks a built-in call, the game logs the line number in `pe_mods.log` and plays the original call until you fix your edit.

---

## In-Game Testing Tools (`F1 → Writing calls`)

| Button | What it does |
|---|---|
| **Open calls folder** | Opens `pe_calls/` in your file manager. |
| **Reload calls** | Re-reads all `.txt` files right away — no restart needed! |
| **Try call** + **Play it now** | Previews any call immediately without needing to save at a phone. |
| **Check calls** | Checks every call for lines that wrap too wide, unknown `needs`/`does`, broken `after` links, non-phone rooms (`271`/`351`/`352`), and stale translations. Results go to `pe_mods.log`. |
| **Write report** | Writes **`pe_calls/report.txt`** showing every day and phone, set-call order, and exact `%` odds for every random call. |
| **Upgrade call files** | Converts older format 1 files to format 2 (keeping `.v1.bak` backups). |

---

**Next:** [Other Games & Mods →](other-games-and-mods.md)
