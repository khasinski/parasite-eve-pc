# Writing Calls — Step-by-Step Examples & Cheat Sheet

[Home](../README.md) · **Writing Calls** · [Locations & Callers](locations-and-callers.md) · [Conditions, Actions & Items](conditions-actions-items.md) · [Pools & Packs](pools-and-packs.md) · [Other Games & Mods](other-games-and-mods.md) · [Translating](translating-calls.md)

---

Every call file is a plain `.txt` file. Always put **`format = 2`** on the first line. Any line starting with `#` is a note for humans (the game ignores it).

---

## Anatomy of a Call

```ini
format = 2

[mine/first_call]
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

| Part | Plain-English Meaning |
|---|---|
| **`[mine/first_call]`** | The call's unique ID. Saves remember heard calls by this ID, so pick a clear name and keep it. *(Inside a pack folder like `pe_calls/mine/day2.txt`, you can write just `[first_call]`.)* |
| **`caller = Daniel`** | The name shown at the top of the other person's dialogue box. **Required.** |
| **`them: ...`** | A line spoken by the person Aya called (shown in a window near the top of the screen). |
| **`aya: ...`** | A line spoken by Aya (shown in the dialogue box at the bottom, prefixed with Aya's name). |
| **`{name}`** | Automatically replaced with whatever name the player gave Aya. |

> [!IMPORTANT]
> **Characters allowed in English calls:** Letters `A-Z`, `a-z`, numbers `0-9`, spaces, `{name}`, and `. , : ! ? ' - + * % /`.
> Avoid quotation marks (`"`) and semicolons (`;`) — the original PS1 English font doesn't have them. *(For accented letters, Cyrillic, or CJK in other languages, see [Translating Calls](translating-calls.md).)*

> [!TIP]
> **Keeping dialogue boxes neat:** Each box fits up to **3 lines** (about **80–95 characters** per `them:` or `aya:` line). Longer lines automatically continue into a second box. Keep lines short and punchy, and press **F1 → Writing calls → Check calls** to check them against the real in-game font.

---

## Quick Recipe Finder ("I want a call that...")

| What you want | Settings to add |
|---|---|
| Random background call anywhere | `kind = chatter` and `weight = 1` |
| One-time story call on Day 2 at Central Park | `kind = story`, `day = 2`, `phones = central_park`, `priority = 10`, `once = yes` |
| Urgent gameplay call (skips *"Stay on the line?"*) | `kind = gameplay`, `ask = no`, `priority = 15`, `once = yes` |
| Part 2 of a conversation | `after = mine/part_1` |
| Disappears once a later call has played | `until = mine/part_2` |
| Only plays on Disc 2 (Days 4–6) | `disc = 2` |
| Only plays in EX Game (New Game+) | `needs = playthrough.ex` |
| Gives Aya Junk when finished | `does = economy.junk 50` *(requires `pe_shops`)* |
| Only 1 of several variants plays per playthrough | `group = my_group_name` on every variant |
| Radio transmission (`*static*` instead of ringing) | `medium = radio` *(at a point with `accepts = radio ...`)* |

---

## Copy-Paste Examples for Every Type of Call

### 1. Random Funny Chatter (Plays Anywhere)
*What happens in-game:* Whenever no story or gameplay calls are waiting, this can come up at random at any phone when *Call tone* allows Funny calls.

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

---

### 2. One-Time Story Call (Specific Day & Phone)
*What happens in-game:* Plays once on Day 2 at any Central Park phone, before any random chatter.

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

---

### 3. Two-Part Story Chain (`after` and `until`)
*What happens in-game:* `lead_part1` plays at the Precinct first. Once the player hears it, `lead_part2` unlocks at the Museum.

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

### 4. Urgent Gameplay Reward Call (`kind = gameplay`, `ask = no`, `does`)
*What happens in-game:* As soon as Aya saves on Disc 2 (Day 4+), this call plays immediately without asking *"Stay on the line?"* (unless Phone calls is set to *Off*). When the last box closes, Aya receives **100 Junk** once per playthrough. If she hangs up early with Circle, she gets no Junk and the call comes back next time.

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

### 5. Mutually Exclusive Variants (`group`)
*What happens in-game:* If Aya is low on HP, Daniel gives her the hurt check-up; otherwise he gives her the normal one. Because both share `group = day4_checkup`, **only one** will ever play in a playthrough.

```ini
format = 2

[mine/checkup_hurt]
caller = daniel
kind = story
day = 4
priority = 13
group = day4_checkup
needs = aya.hp.low
them: Dollis. You sound exhausted, {name}. Patch yourself up.
aya: I'll use a Medicine at the next corner.

[mine/checkup_fine]
caller = daniel
kind = story
day = 4
priority = 10
group = day4_checkup
them: Dollis. Sounds like you're holding up fine over there.
aya: So far, so good.
```

---

### 6. Radio Transmission (`medium = radio`)
*What happens in-game:* Instead of phone ringing and `*click*`, the box opens with `*static...*` and ends with `*static*` (with no phone sound effects).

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

### 7. Saving Typing with `[defaults]` and `[caller]`
Put `[defaults]` as the **very first section** in your file to apply shared settings to every call below it. Any call can override a default (or clear it with `any` / `none`).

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

## Full Settings Cheat Sheet

| Setting | Example | Plain-English Meaning |
|---|---|---|
| `caller` | `caller = wayne` or `caller = Zoo Hotline` | Name shown for the other speaker. **Required.** |
| `kind` | `gameplay`, `story`, `chatter` | Order of importance: `gameplay` > `story` > `chatter`. |
| `tone` | `serious` or `funny` | Filtered by *F1 → Call tone* (`gameplay` calls ignore this). Default: `serious`. |
| `day` | `2`, `2-5`, `any` | Story day(s) when the call can play (1–6). |
| `disc` | `1`, `2`, `any` | Disc 1 (Days 1–3) or Disc 2 (Days 4–6). |
| `story` | `0x80-0xE8`, `any` | Exact story progress range (finer than `day`). |
| `progress` | `pe1.story 0x80-0xE8` | General progress range (works for Parasite Eve and other games). |
| `phones` | `central_park hospital` | Named phones where the call can play. |
| `areas` | `museum manhattan` | Named areas (groups of phones) where the call can play. |
| `rooms` | `59 64 75 87` | Exact room numbers (or room names for other games). |
| `priority` | `0` to `1000` | Higher numbers play first among `gameplay` or `story` calls. Default: `0`. |
| `weight` | `1` to `1000` | Higher numbers come up more often in random `chatter`. Default: `1`. |
| `once` | `yes` or `no` | `yes` = plays at most once per playthrough. Default: `no`. |
| `after` | `pe1/park_wayne` | Only plays after this call has been heard. |
| `until` | `pe1/park_wall` | Stops playing once this call has been heard. |
| `needs` | `warner.supplies !aya.hp.low` | Conditions that must be true (`!name` = must be false). |
| `does` | `economy.junk 50` | Actions to run once when the call finishes. |
| `ask` | `yes` or `no` | `no` = `gameplay` call skips *"Stay on the line?"* in Ask mode. Default: `yes`. |
| `group` | `park_intro` | At most one call in this group plays per playthrough. |
| `pool` | `crossover` | Puts the call in a named `[pool]` (default: `general`). |
| `medium` | `call` or `radio` | Phone call (`call`) or radio (`radio`). Default: `call`. |
| `game` | `pe1`, `re2`, `mgs`, `any` | Which game the call belongs to. Default: `pe1`. |

---

**Next:** [Locations, Phones & Callers →](locations-and-callers.md)
