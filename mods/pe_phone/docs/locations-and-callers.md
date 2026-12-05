# Locations, Phones, Days & Callers

[Home](../README.md) · [Writing Calls](writing-calls.md) · **Locations & Callers** · [Conditions, Actions & Items](conditions-actions-items.md) · [Pools & Packs](pools-and-packs.md) · [Other Games & Mods](other-games-and-mods.md) · [Translating](translating-calls.md)

---

You never have to memorize room numbers — just use the friendly **phone** and **area** names below in `phones =` or `areas =`.

> [!TIP]
> Not sure which phone you're standing next to in-game? Save (or use the phone) and open **F1 → Phone Calls → Last phone** to see its exact room number, day, and story value!

---

## Every Phone in Parasite Eve (`phones = ...`)

| Phone name | Where it is | Room number(s) | Typical Day |
|---|---|---|---|
| `carnegie_hall` | Carnegie Hall | `20` | Day 1 |
| `sewer_emergency` | Sewer emergency phone | `32` | Day 1 |
| `precinct` | 17th Precinct | `42` | Day 2 |
| `museum_first` | Museum of Natural History (1st visit) | `195` | Day 2 |
| `central_park` | Central Park & the zoo | `59`, `64`, `75`, `87` | Day 2 |
| `street_day3` | Blocked-off street (morning) | `97` | Day 3 |
| `precinct_attack` | 17th Precinct (after the attack) | `99`, `112` | Day 3 |
| `hospital` | St. Francis Hospital | `126`, `138`, `154`, `325` | Day 4 |
| `warehouse` | The warehouse | `266` | Day 5 |
| `chinatown` | Chinatown | `163` | Day 5 |
| `under_city` | Sewer & subway under the city | `176`, `184` | Day 5 |
| `museum_second` | Museum of Natural History (2nd visit) | `196`, `237`, `238`, `340` | Day 5 |
| `cruiser` | The Navy cruiser | `276` | Day 6 |

**Example:** Make a call play at either the Hospital or the Precinct:
```ini
phones = hospital precinct
```

> [!WARNING]
> **Avoid rooms `271`, `351`, and `352`:** These are automatic story save screens with no actual phone in the room. Calls targeting them can never trigger, and **Check calls** will warn you if you use them.

---

## Areas (`areas = ...`)

Areas let you target a whole group of phones with one word:

| Area name | Phones included |
|---|---|
| `carnegie` | `carnegie_hall`, `sewer_emergency` |
| `precinct` | `precinct`, `precinct_attack` |
| `central_park` | `central_park` |
| `museum` | `museum_first`, `museum_second` |
| `hospital` | `hospital` |
| `chinatown` | `chinatown` |
| `under_city` | `under_city` |
| `cruiser` | `cruiser` |
| `manhattan` | Everywhere on Manhattan (every phone **except** `cruiser`) |

**Example:** Make a call play on *either* visit to the Museum:
```ini
areas = museum
```

---

## Story Days & Discs (`day = ...`, `disc = ...`, `story = ...`)

| Day | Disc | Story range (`story =`) | Where Aya is |
|---|---|---|---|
| `1` | `1` | `0x00` – `0x7F` | Carnegie Hall & Sewers |
| `2` | `1` | `0x80` – `0x137` | 17th Precinct, Museum (1st visit), Central Park |
| `3` | `1` | `0x138` – `0x1AF` | Street barricade, 17th Precinct (after attack) |
| `4` | `2` | `0x1B0` – `0x217` | St. Francis Hospital |
| `5` | `2` | `0x218` – `0x2D2` | Warehouse, Chinatown, Sewers/Subway, Museum (2nd visit) |
| `6` | `2` | `0x2D3`+ | Navy Cruiser (and Chrysler Building in EX Game) |

**Examples:**
- `day = 2` → Only Day 2.
- `day = 2-5` → Days 2, 3, 4, or 5.
- `disc = 2` → Any time on Disc 2 (Days 4–6).
- `story = 0x80-0xE8` → Only during the early part of Day 2.

---

## Built-in Character Names (`caller = ...`)

These shared character IDs are already defined for you (using them also means translators only have to translate each character's name once!):

| Caller ID | Name shown in-game |
|---|---|
| `chief_baker` | **Chief Baker** |
| `daniel` | **Daniel** |
| `desk_sergeant` | **Desk Sergeant** |
| `dispatch` | **Dispatch** |
| `emergency_line` | **Emergency Line** |
| `maeda` | **Maeda** |
| `wayne` | **Wayne** |

You can also type any custom name directly (like `caller = Zoo Hotline`) or define your own reusable `[caller]` section:
```ini
[caller torres]
name = Sergeant Torres
```

---

## Adding Custom Phones or Save Points

You can add your own `[phone]` / `[point]` sections (or even add rooms to an existing phone by reusing its name):

```ini
format = 2

# A point that tries radio messages first, then phone calls, up to 2 messages per save:
[point rooftop_radio]
place = Precinct Rooftop Radio
rooms = 42
accepts = radio call
per_save = 2
```

*(For Resident Evil 2, Metal Gear Solid, and other imported games, see [Other Games & Mods](other-games-and-mods.md).)*

---

**Next:** [Conditions, Actions & Items →](conditions-actions-items.md)
