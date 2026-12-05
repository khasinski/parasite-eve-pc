# Pools, Packs & Testing Tools

[← Back to Phone Calls README](../README.md)

A single `.txt` file in `pe_calls/` works great for a handful of calls. When you're building a larger collection, put your files in a **pack folder** and use **pools** to control random odds, limits, and F1 switches.

---

## Pack Folders (`pe_calls/<pack>/`)

Organize a pack as a folder inside `pe_calls/`:

```text
pe_calls/
  my_pack/
    pack.txt       # [pack my_pack], [defaults] for the whole pack, [caller], [pool]
    places.txt     # custom [phone] / [area] definitions (optional)
    day1.txt       # calls for Day 1
    day2.txt       # calls for Day 2
    chatter.txt    # random calls
```

Inside a pack folder:
- Call keys can omit the pack prefix: `[park_chat]` inside `my_pack/` becomes `my_pack/park_chat`.
- `[defaults]` inside `pack.txt` applies to **every** file in the pack (a file's own `[defaults]` or a call's own setting overrides it).
- Folders named `lang`, or starting with `.` or `_` (like `.base` or `.backup`), are reserved and ignored as call packs.

### Example `pack.txt`

```ini
format = 2

[defaults]
tone = serious

[pack my_pack]
title = Night Shift Calls
author = Your Name
version = 1.0
enabled = yes
updates = yes
retired = old_removed_key
```

- `enabled = no` disables the entire pack cleanly without deleting files.
- `updates = no` tells the game never to auto-update a shipped pack's files.
- `retired = ...` reserves removed keys so they are never accidentally reused (since old saves remember keys).

---

## Pools (`[pool <name>]`)

Pools group `chatter` calls so you can control how often a theme comes up, put a cap on it, or give players an F1 toggle switch.

### Example: A Character Pool with a Daily Limit & F1 Switch

```ini
format = 2

[pool daniel_chat]
share = 2
limit = 1 per day
cooldown = 2
switch = Daniel chatter
switch_default = on
switch_help = Extra casual calls with Daniel.

[my_pack/daniel_coffee]
caller = daniel
pool = daniel_chat
kind = chatter
them: Dollis. You eat anything since last night?
aya: Coffee counts, right?
them: Not even a little.
```

### Pool Settings

| Setting | Example | What it does |
|---|---|---|
| `parent` | `parent = crossover` | Nests this pool inside another pool (default: `general`). |
| `share` | `share = 3` | Relative weight against sibling pools (`1`–`100`). Default: `1`. |
| `limit` | `1 per day`, `2 per visit`, `1 per phone`, `3 per playthrough`, `none` | Caps how many calls from this pool can play in that window. |
| `cooldown` | `cooldown = 2` | Requires at least `N` other calls between two calls from this pool. |
| `fallback` | `fallback = yes` | Only plays when no other pool has a fitting call. |
| `switch` | `switch = Funny extras` | Creates an F1 on/off toggle under **F1 → Phone Calls** (also creates condition `pool.<name>`). |
| `switch_default` | `on` or `off` | Default state for the F1 switch (`on`). |
| `switch_help` | `switch_help = ...` | Description shown for the F1 toggle. |

> **Pool gates:** If you put scope settings (`day`, `disc`, `story`, `phones`, `areas`, `rooms`, `tone`, `needs`, `game`) on a `[pool]`, they act as a **gate** — every call in the pool must fit inside the pool's scope (calls can narrow it, never widen it).

### Preferring Local Calls (`[pool general]`)

In `[pool general]`, you can control how strongly narrower calls (phone-specific > area-specific > day-specific > disc-specific > everywhere) beat generic chatter:

```ini
[pool general]
prefer = boost
boost = phone 4, area 3, day 2, disc 1, everywhere 1
```
- `prefer = mixed` (default) — pure `share` weights only.
- `prefer = nearest` — the narrowest scope with at least one fitting call always wins.
- `prefer = boost` — multiplies each pool/call's share by its `boost` factor.

---

## Release Updates & Safe Editing

For shipped packs (`pe1/` and mod packs added via `add_file`):
- The game keeps a hidden copy of the shipped version in `pe_calls/.base/<pack>/`.
- When a new version of the game ships, **untouched calls update automatically**, while **your edits and custom calls are preserved**.
- If both you and a new release edited the same call, your version stays and the release's version is written to `<file>.new` (with backups kept in `pe_calls/.backup/` and a summary in `update-report.txt`).
- **Broken edit safety:** If you make a syntax mistake while editing one of the game's built-in calls, the game logs the line number in `pe_mods.log` and temporarily falls back to the shipped call until you fix your edit.

---

## Testing & Debugging Tools (F1 → Writing calls)

| Button | What it does |
|---|---|
| **Reload calls** | Re-reads all call files in `pe_calls/` without restarting the game. |
| **Try call** + **Play it now** | Plays any specific call (or `Any`) on the next free field frame without needing to save. |
| **Check calls** | Checks every call against the game's font for box overflow, plus unknown `needs` conditions, unknown `does` actions, unreachable `after`/`until` chains, non-phone rooms (`271`, `351`, `352`), and stale translations. Details go to `pe_mods.log`. |
| **Write report** | Generates `pe_calls/report.txt` showing every Day (1–6) and every Phone, with set calls in exact priority order and chatter calls with their exact `%` chance. |
| **Upgrade call files** | Converts older format 1 call files to format 2 (keeping `.v1.bak` backups and writing `upgrade-report.txt`). |

> **Next:** See [Translating Calls](translating-calls.md) to translate or culturally adapt calls into other languages.
