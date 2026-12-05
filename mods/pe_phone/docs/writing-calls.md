# Writing Calls — Examples & Settings Reference

[← Back to Phone Calls README](../README.md)

Every call file starts with `format = 2` at the top. Lines starting with `#` are comments (ignored by the game).

---

## The Basic Anatomy of a Call

```ini
format = 2

[my_pack/first_call]
caller = Daniel
kind = story
tone = serious
day = 2
phones = central_park
priority = 10
once = yes
them: Dollis. Everything all right over there?
aya: So far. {name} out.
```

- **`[my_pack/first_call]`** — A unique key for this call. Saves remember heard calls by key, so **never rename a key** once players have heard it. *(If the file is inside a pack folder like `pe_calls/my_pack/day2.txt`, you can write just `[first_call]` and the game adds `my_pack/` automatically.)*
- **`them:`** — A line spoken by the person Aya called (shown in a window near the top).
- **`aya:`** — A line spoken by Aya (shown in the dialogue band at the bottom, prefixed with Aya's name).
- **`{name}`** — Replaced with Aya's name (default `"Aya"`, or whatever the player named her).

> **Allowed characters (English):** Letters `A-Z`, `a-z`, digits `0-9`, spaces, `{name}`, and `. , : ! ? ' - + * % /`. Quotes (`"`), semicolons (`;`), and other symbols aren't in the PS1 English font. *(For other languages with accented letters, Cyrillic, or CJK, see [Translating Calls](translating-calls.md).)*

### Line Length & Dialogue Box Tips
- Each dialogue box holds up to **3 lines** (~272 pixels wide — roughly **80–95 characters total** per `them:`/`aya:` line, including the caller name).
- Longer lines automatically spill into a second box with the speaker's name repeated. To keep calls snappy and well-paced, keep each `them:`/`aya:` line to 1–2 short sentences and run **F1 → Writing calls → Check calls** to spot any lines that spill over.

### Quick Recipe Finder ("I want a call that...")

| Goal | Settings to use |
|---|---|
| Plays at random anywhere | `kind = chatter`, `weight = 1` (no `phones`/`day`) |
| Plays once at a specific phone on Day 2 | `kind = story`, `day = 2`, `phones = central_park`, `priority = 10`, `once = yes` |
| Plays immediately without *"Stay on the line?"* | `kind = gameplay`, `ask = no`, `priority = 15`, `once = yes` |
| Unlocks only after another call is heard | `after = pe1/park_wayne` |
| Stops playing once another call is heard | `until = pe1/park_wall` |
| Only plays on Disc 2 (Days 4–6) | `disc = 2` |
| Only plays in EX Game (New Game+) | `needs = playthrough.ex` |
| Gives Junk when finished | `does = economy.junk 50` (requires `pe_shops`) |
| Picks only 1 of several variants per playthrough | `group = my_group_name` on every variant |
| Plays as a radio transmission (`*static*`) | `medium = radio` (at a `[point]` with `accepts = radio ...`) |

---

## Copy-Paste Examples for Every Type of Call

### 1. Random Chatter Call (Repeatable Background Flavor)
Plays at random whenever no gameplay or story calls are waiting.

```ini
format = 2

[mine/late_night_diner]
caller = Westway Diner
kind = chatter
tone = funny
weight = 2
them: Westway Diner, we're open twenty-four hours.
aya: Wrong number. Sorry.
them: If you're the cop from earlier, your coffee's getting cold.
```
- Higher `weight` (default `1`) makes it come up more often than `weight = 1` calls in the same pool.

---

### 2. Story Call (Plays Once at a Specific Place & Day)
Plays before any random chatter on Day 2 at any Central Park phone.

```ini
format = 2

[mine/park_wind]
caller = Cathy
kind = story
tone = serious
day = 2
phones = central_park
priority = 12
once = yes
them: 17th Precinct, Cathy speaking.
aya: It's {name}. The wind's picking up inside the park.
them: Stay out of the trees if you can. Radio if you need backup.
```
- Higher `priority` plays first when multiple story calls fit the same phone.

---

### 3. Chained Calls (`after` and `until`)
Make one call unlock a follow-up call — or retire an earlier call once a later one has played.

```ini
format = 2

[mine/lead_part1]
caller = Crime Lab
kind = story
day = 2-3
phones = precinct
priority = 12
once = yes
until = mine/lead_part2
them: Crime lab. We found a sample from the stage.
aya: Keep it cold. I'll call back once I check the museum.

[mine/lead_part2]
caller = Crime Lab
kind = story
day = 2-5
areas = museum
priority = 12
once = yes
after = mine/lead_part1
them: Crime lab. We finished running that sample.
aya: Tell me it's something normal.
them: Not even close.
```

---

### 4. Gameplay Call with Reward Action & No Prompt (`kind = gameplay`, `ask = no`, `does`)
Gameplay calls **always play before story and chatter**, ignore the player's *Call tone* filter, and only count as heard if the player reads to the last box.
- `ask = no` skips *"Stay on the line?"* when the player's mode is *Ask after saving* (*Off* still disables calls).
- `does = ...` runs an action once the last box closes (at most once per playthrough).

```ini
format = 2

[mine/disc2_bonus]
caller = wayne
kind = gameplay
disc = 2
priority = 16
once = yes
ask = no
needs = warner.supplies
does = economy.junk 100
them: Armory, Wayne. Heard you made it out of the 17th in one piece.
aya: Barely.
them: I put 100 Junk on your requisition tab. Don't spend it all at once.
```

---

### 5. Mutually Exclusive Variant Calls (`group`)
Put two or more calls in the same `group = <name>` so **at most one** of them plays per playthrough (whichever fits first wins).

```ini
format = 2

[mine/checkup_hurt]
caller = daniel
kind = story
priority = 13
group = day4_checkup
needs = aya.hp.low
them: Dollis. You sound exhausted, {name}. Patch yourself up.
aya: I'll use a Medicine at the next corner.

[mine/checkup_fine]
caller = daniel
kind = story
priority = 10
group = day4_checkup
them: Dollis. Sounds like you're holding up fine over there.
aya: So far, so good.
```

---

### 6. Radio Transmission (`medium = radio`)
Uses `*static...*` / `*static*` instead of phone ringing/hang-up audio. Only plays at points that list `radio` in their `accepts =` setting.

```ini
format = 2

[point precinct_radio]
place = 17th Precinct Radio
rooms = 42
accepts = radio call

[mine/radio_alert]
caller = Dispatch
medium = radio
kind = story
day = 2
phones = precinct_radio
priority = 10
once = yes
them: All units, keep clear of the Central Park perimeter.
aya: Copy that, Dispatch.
```

---

### 7. Using `[defaults]` and `[caller]` to Avoid Repetition
Put shared settings in `[defaults]` at the **very top** of a file (before any call), and define reusable character names in `[caller <id>]`. Any call can override a default with its own setting (use `any` or `none` to clear a default).

```ini
format = 2

[defaults]
day = 4
phones = hospital
tone = serious
kind = story
once = yes

[caller dr_smith]
name = Dr. Smith

[mine/hosp_note_1]
caller = dr_smith
priority = 11
them: St. Francis third floor. Who is this?
aya: Officer Brea. Are the elevators still running?
them: Only the service shaft.

[mine/hosp_note_2]
caller = dr_smith
priority = 10
tone = funny
them: Still here, Officer?
aya: Still here.
```

---

## Complete Settings Cheat Sheet

| Setting | Example | What it does |
|---|---|---|
| `caller` | `caller = wayne` or `caller = Zoo Hotline` | Name shown for the other speaker (a `[caller]` id or display name). **Required.** |
| `kind` | `gameplay`, `story`, `chatter` | Priority tier: `gameplay` > `story` > `chatter`. Defaults to `story` if `priority > 0`, else `chatter`. |
| `tone` | `serious` or `funny` | Filtered by *F1 → Call tone* (gameplay calls ignore this filter). Default: `serious`. |
| `day` | `2`, `2-5`, `any` | Story day(s) the call can play on (1–6). |
| `disc` | `1`, `2`, `any` | Only plays on Disc 1 (Days 1–3) or Disc 2 (Days 4–6). |
| `story` | `0x80-0xE8`, `any` | Finer than `day`: Parasite Eve's script variable 74 range. |
| `progress` | `pe1.story 0x80-0xE8` | General progress counter + range (also supports other games' counters). |
| `phones` | `central_park hospital` | Only plays at these named `[phone]`/`[point]` locations. |
| `areas` | `museum manhattan` | Only plays at phones inside these `[area]` groups. |
| `rooms` | `59 64 75 87` | Only plays in these exact room numbers (or room names for other games). |
| `priority` | `0` to `1000` | Orders `gameplay` and `story` calls (higher plays first). Default: `0`. |
| `weight` | `1` to `1000` | Relative chance in the random `chatter` draw. Default: `1`. |
| `once` | `yes` or `no` | `yes` = plays at most once per playthrough. Default: `no`. |
| `after` | `pe1/park_wayne` | Only fits after this call key has been heard. |
| `until` | `pe1/park_wall` | Stops fitting once this call key has been heard. |
| `needs` | `warner.supplies !aya.hp.low` | All listed conditions must hold (`!name` = must NOT hold). |
| `does` | `economy.junk 50` | Comma-separated actions to run once when the call finishes. |
| `ask` | `yes` or `no` | `no` = gameplay call skips *"Stay on the line?"* in Ask mode. Default: `yes`. |
| `group` | `park_intro` | At most one call with this group name plays per playthrough. |
| `pool` | `crossover` | Places the call in a named `[pool]` (default: `general`). |
| `medium` | `call` or `radio` | Presentation style. Default: `call`. |
| `game` | `pe1`, `re2`, `any` | Which game the call belongs to. Default: `pe1`. |

> **Next:** See [Locations, Phones & Callers](locations-and-callers.md) for every phone and area name you can use.
