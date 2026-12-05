# Locations, Phones, Days & Callers

[← Back to Phone Calls README](../README.md)

Instead of memorizing map numbers, use the built-in **phone** and **area** names below in `phones =` and `areas =`. You can also check **F1 → Phone Calls → Last phone** in-game to see the exact room, story value, and day of the phone you just used.

---

## Parasite Eve Phones (`phones = ...`)

| Phone name | Place | Room number(s) | Typical Day(s) |
|---|---|---|---|
| `carnegie_hall` | Carnegie Hall | `20` | Day 1 |
| `sewer_emergency` | Sewer emergency phone | `32` | Day 1 |
| `precinct` | 17th Precinct | `42` | Day 2 |
| `museum_first` | Museum of Natural History (first visit) | `195` | Day 2 |
| `central_park` | Central Park and the zoo | `59`, `64`, `75`, `87` | Day 2 |
| `street_day3` | Blocked-off street (morning) | `97` | Day 3 |
| `precinct_attack` | 17th Precinct (after the attack) | `99`, `112` | Day 3 |
| `hospital` | St. Francis Hospital | `126`, `138`, `154`, `325` | Day 4 |
| `warehouse` | The warehouse | `266` | Day 5 |
| `chinatown` | Chinatown | `163` | Day 5 |
| `under_city` | Sewer and subway under the city | `176`, `184` | Day 5 |
| `museum_second` | Museum of Natural History (second visit) | `196`, `237`, `238`, `340` | Day 5 |
| `cruiser` | The Navy cruiser | `276` | Day 6 |

> **Non-phone save rooms (avoid):** Rooms `271`, `351`, and `352` are story/cutscene saves with no phone — calls targeting them cannot trigger, and **Check calls** will warn you if a call lists them.

---

## Parasite Eve Areas (`areas = ...`)

Areas group multiple phones (or other areas) under one name:

| Area name | Includes |
|---|---|
| `carnegie` | `carnegie_hall`, `sewer_emergency` |
| `precinct` | `precinct`, `precinct_attack` |
| `central_park` | `central_park` |
| `museum` | `museum_first`, `museum_second` |
| `hospital` | `hospital` |
| `chinatown` | `chinatown` |
| `under_city` | `under_city` |
| `cruiser` | `cruiser` |
| `manhattan` | `street_day3`, `warehouse`, plus `carnegie`, `precinct`, `central_park`, `museum`, `hospital`, `chinatown`, `under_city` (everywhere except the Navy cruiser) |

---

## Story Days, Discs & Story Values

| Day | Disc | Story value (`story =` / `pe1.story`) | Main Locations |
|---|---|---|---|
| `1` | `1` | `0x00` – `0x7F` | Carnegie Hall, Sewers |
| `2` | `1` | `0x80` – `0x137` | 17th Precinct, Museum (1st visit), Central Park |
| `3` | `1` | `0x138` – `0x1AF` | Street barricade, 17th Precinct (attack) |
| `4` | `2` | `0x1B0` – `0x217` | St. Francis Hospital |
| `5` | `2` | `0x218` – `0x2D2` | Warehouse, Chinatown, Sewers/Subway, Museum (2nd visit) |
| `6` | `2` | `0x2D3`+ | Navy Cruiser (and Chrysler Building in EX Game) |

Examples:
- `day = 2` — Day 2 only.
- `day = 2-4` — Days 2, 3, and 4.
- `disc = 2` — Days 4, 5, and 6.
- `story = 0x80-0xE8` — A narrow slice of Day 2.
- `progress = pe1.story 0x80-0xE8` — Same thing using the general `progress` syntax.

---

## Built-in Callers (`caller = ...`)

These `[caller]` IDs are defined in `pe1/pack.txt` so you can reference them in any pack (and translators only have to translate them once):

| Caller ID | Display Name |
|---|---|
| `chief_baker` | `Chief Baker` |
| `daniel` | `Daniel` |
| `desk_sergeant` | `Desk Sergeant` |
| `dispatch` | `Dispatch` |
| `emergency_line` | `Emergency Line` |
| `maeda` | `Maeda` |
| `wayne` | `Wayne` |

You can also write any plain name directly (e.g. `caller = Zoo Hotline`) or define your own `[caller my_char]` section.

---

## Adding Custom Phones, Areas & Other Games

Your own pack can add new rooms to an existing phone (just reuse its `[phone name]`), define brand-new `[phone]` / `[point]` / `[area]` sections, or target another game (`game = re2`, etc.):

```ini
format = 2

# Add a new point that accepts radio first, then phone calls, up to 2 messages per save:
[point rooftop_radio]
place = Precinct Rooftop Radio
rooms = 42
accepts = radio call
per_save = 2

# A save point in another game (named rooms instead of PE1 map numbers):
[point rpd_east_office]
game = re2
place = RPD East Office Typewriter
rooms = 1-03
via = typewriter
```

> **Next:** See [Conditions, Actions & Items](conditions-actions-items.md) to make calls react to Aya's health, ammo, BP, inventory, or mods.
