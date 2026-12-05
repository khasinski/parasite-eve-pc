# Other Games & Mod Integration (RE2, MGS, Custom Mods)

[Home](../README.md) · [Writing Calls](writing-calls.md) · [Locations & Callers](locations-and-callers.md) · [Conditions, Actions & Items](conditions-actions-items.md) · [Pools & Packs](pools-and-packs.md) · **Other Games & Mods** · [Translating](translating-calls.md)

---

Phone Calls works not only with Parasite Eve, but also with **other games running inside the engine** (like Resident Evil 2 typewriters or Metal Gear Solid Codec radios), calls that play across **every game** (`game = any`), and calls that react to **any installed mod**.

---

## 1. Resident Evil 2 (Typewriters & Named Rooms)

Each game keeps its own save points and room names completely separate from Parasite Eve by setting **`game = re2`** (instead of the default `pe1`).

### Step 1: Name the Typewriters (`pe_calls/re2/places.txt`)

```ini
format = 2

[point rpd_east_office]
game = re2
place = RPD East Office Typewriter
rooms = 1-03
via = typewriter
accepts = call radio
per_save = 1

[point rpd_darkroom]
game = re2
place = RPD Darkroom Typewriter
rooms = 1-09
via = typewriter
accepts = call radio

[area rpd]
place = Raccoon Police Department
phones = rpd_east_office rpd_darkroom
```

- **`rooms = 1-03`** — Other games can use text room names instead of numbers.
- **`accepts = call radio`** — Lists which styles can play here, in order of preference (`call` first, then `radio`).
- **`per_save = 2`** *(optional)* — Lets up to 2 messages play back-to-back after a single save.

### Step 2: Write Calls for Those Rooms (`pe_calls/re2/rpd.txt`)

```ini
format = 2

[defaults]
game = re2
areas = rpd
needs = mod.pe_rooms

[caller leon]
name = Leon

[rpd_welcome]
caller = leon
kind = story
tone = serious
priority = 12
once = yes
phones = rpd_east_office
them: Leon here. You found the east office?
aya: {name}. The typewriter's still working, at least.
them: Watch the hallway outside. The shutters didn't hold.

[rpd_radio_sweep]
caller = RPD Dispatch
medium = radio
kind = chatter
weight = 2
them: Any surviving officers in the station, check in on channel two.
aya: This channel's nothing but static.
```

> [!TIP]
> **Tracking progress in other games:** Instead of Parasite Eve's `day` or `story`, use `progress = <counter> <from>-<to>` (for example, `progress = re2.stage 1-3`).

---

## 2. Metal Gear Solid (Codec / Radio)

Games that use a Codec or radio instead of a phone can use **`via = radio`**, **`accepts = radio call`**, and **`medium = radio`** (which plays `*static...*` / `*static*` without phone ringing or hang-up sounds):

```ini
format = 2

[point shadow_moses_codec]
game = mgs
place = Shadow Moses Codec
rooms = helipad tank_hangar
via = radio
accepts = radio call

[pool mgs]
parent = crossover

[mgs/codec_check]
caller = Colonel
game = mgs
medium = radio
kind = story
phones = shadow_moses_codec
priority = 12
once = yes
them: Frequency 140.85. Can you read me?
aya: {name} here. Loud and clear.
them: Good. Keep your eyes open out there.
```

---

## 3. Universal Calls (Plays in Every Game)

Set **`game = any`** (with no PE1-only phones) to write a call that can come up in Parasite Eve **and** any imported game:

```ini
format = 2

[mine/universal_static]
caller = Unknown
game = any
kind = chatter
tone = serious
them: ...Can anyone hear me?
aya: Who is this?
them: ...
```

---

## 4. Reacting to Any Installed Mod (`mod.<id>`)

Every mod automatically gets a **`mod.<id>`** condition — if that mod is off or not installed, the call stays quietly out of the way.

| Condition | True when... |
|---|---|
| `mod.pe_economy` | Economy (Junk wallet) is running |
| `mod.pe_shops` | Shops (Requisition, Workshop, Warner) is running |
| `mod.pe_rewards` | Battle Rewards is running |
| `mod.pe_wardrobe` | Wardrobe (costumes / skins) is running |
| `mod.pe_collection` | Bestiary / Collection is running |
| `mod.pe_mutation` | Mitochondrial Mutation is running |
| `mod.pe_randomizer` | Randomizer is running |
| `mod.pe_rooms` | RE rooms / imported rooms mod is running |

**Example:**
```ini
format = 2

[mine/mutation_warning]
caller = maeda
kind = story
day = 2-5
priority = 8
once = yes
needs = mod.pe_mutation
them: Maeda speaking. The mitochondria here are adapting much faster than usual.
aya: I noticed. Every fight feels different.
```

---

<details>
<summary><strong>For C Programmers: Connecting Another Game or Mod via <code>phonecalls</code> v2</strong></summary>

Include only `mods/host/pe_services.h` (no dependency on `pe_phone` headers):

```c
#include "pe_mod_host.h"
#include "pe_services.h"

/* Register conditions, actions, and editable packs on your first frame: */
static void register_with_phone(void) {
    static int done;
    const PePhoneCallsApiV2 *v2;
    if (done) return;
    done = 1;
    v2 = (const PePhoneCallsApiV2 *)pe_service_get("phonecalls", 2);
    if (!v2) return;
    v2->add_condition("re2.power_on", my_flag_holds);
    v2->add_action("re2.unlock_door", my_give_reward);
    v2->add_file("re2", "places.txt", k_re2_places);
    v2->add_file("re2", "rpd.txt", k_re2_calls);
}

/* Trigger a call after saving at another game's save point (e.g. a typewriter): */
static void on_typewriter_saved(const char *room_name) {
    const PePhoneCallsApiV2 *v2 = (const PePhoneCallsApiV2 *)pe_service_get("phonecalls", 2);
    PePhoneSpotOffer spot;
    if (!v2 || !v2->offer_spot) return;
    memset(&spot, 0, sizeof spot);
    spot.struct_size = (uint32_t)sizeof spot;
    spot.game = "re2";
    spot.room = room_name;   /* e.g. "1-03" */
    (void)v2->offer_spot(&spot);
}
```

</details>

<details>
<summary><strong>For C Programmers: Porting Phone Calls v2 to Parasite Eve II (or Another Recomp)</strong></summary>

The core engine in `mods/pe_phone/*.c` is **100% game-agnostic** (zero `pe1/` includes). All PE1-specific glue lives in `mods/pe_phone/adapters/pe1/`. To port Phone Calls v2 to **Parasite Eve II** (or another game):

1. **Copy the core untouched:** `mods/pe_phone/*.c` and `mods/pe_phone/*.h`.
2. **Create `mods/pe_phone/adapters/pe2/`:** implement `pe_phone_game_register_builtin()` and register a `PePhoneGame` struct via `pe_phone_game_register(&k_pe2)`, plus:
   - `pe_phone_text_set_codec(...)` for PE2's font/glyph encoding (or omit for portable ASCII)
   - `pe_phone_progress_register("pe2.chapter", ...)` for PE2's progress counters
   - Save-phone spotting, dialogue box/input, and (optionally) phone SFX, pose, and game-state conditions (`aya.hp.low`, etc.)
3. **Add `mods/pe_phone/calls/pe2/`:** create `pack.txt` (`[pack pe2]`) and call `.txt` files using the same v2 format.
4. **Select the adapter in CMake:** configure with `-DPE_PHONE_GAME=pe2`.

Use [`mods/pe_phone/adapters/pe1/`](../adapters/pe1/) as the reference implementation.

</details>

---

**Next:** [Translating & Adapting Calls →](translating-calls.md)
