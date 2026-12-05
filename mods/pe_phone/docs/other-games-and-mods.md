# Other Games & Mod Integration (RE2, Imported Games, Custom Mods)

[← Back to Phone Calls README](../README.md)

Phone Calls is not limited to Parasite Eve's phones. You can write calls that play in **other games running inside the engine** (like Resident Evil 2 typewriters in RE play), calls that play across **every game** (`game = any`), or calls that react to **any installed mod**.

---

## 1. Writing Calls for Another Game (e.g. Resident Evil 2)

Every `[phone]` / `[point]` and call belongs to a game (`game = pe1` by default). Other games use **their own room names** (like `1-03` or `rpd_hall`) instead of Parasite Eve map numbers.

### Step 1: Define the Game's Save Points (`pe_calls/re2/places.txt`)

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

- **`game = re2`** keeps RE2's room IDs completely separate from Parasite Eve's room numbers.
- **`via = typewriter`** describes what Aya/the player uses at that save point.
- **`accepts = call radio`** lists which mediums can play there, in priority order (`call` is checked before `radio`).
- **`per_save = 2`** (optional, default `1`) lets up to 2 messages play back-to-back after one save.

### Step 2: Write Calls for Those Points (`pe_calls/re2/rpd.txt`)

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

- **Game-specific progress:** Instead of PE1's `day` or `story`, use `progress = <counter> <from>-<to>` (for example, `progress = re2.stage 1-3`).
- **Calls that play in EVERY game:** Set `game = any` on a call (with no PE1-only rooms/phones) so it can come up in both Parasite Eve and imported games:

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

### Example: Metal Gear Solid (`game = mgs` / Codec Radio)

Games that use a radio/Codec instead of a phone can set `via = radio`, `accepts = radio call`, and `medium = radio` (which uses `*static...*` / `*static*` without phone ringing or hang-up sounds):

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

## 2. Writing Calls That React to Other Mods (`mod.<id>`)

Every mod gets a free **`mod.<id>`** condition automatically — no code needed. If that mod is turned off or not installed, the call stays quiet.

### Common Mod IDs

| Condition | True when... |
|---|---|
| `mod.pe_economy` | PE Enhancements: Economy (Junk wallet) is running |
| `mod.pe_shops` | PE Enhancements: Shops (Requisition, Workshop, Warner) is running |
| `mod.pe_rewards` | PE Enhancements: Battle Rewards is running |
| `mod.pe_wardrobe` | Wardrobe (costumes / skins) is running |
| `mod.pe_collection` | Bestiary / Collection is running |
| `mod.pe_mutation` | Mitochondrial Mutation is running |
| `mod.pe_randomizer` | Randomizer is running |
| `mod.pe_rooms` | RE rooms / imported rooms mod is running |

### Example: A Call That Only Plays When Wardrobe Is Active

```ini
format = 2

[mine/wardrobe_comment]
caller = daniel
kind = story
day = 2-5
priority = 8
once = yes
needs = mod.pe_wardrobe
them: Dollis. Half the precinct's asking where you got that outfit.
aya: Long story, Daniel.
```

---

## 3. For C Mod Authors: Hooking Another Game or Mod Into `phonecalls` v2

Any C mod can ship its own editable call pack, add conditions/actions, and trigger calls from its own save points (like RE2 typewriters) using only `mods/host/pe_services.h` — no dependency on `pe_phone` headers.

### Shipping a Pack, Conditions & Actions

```c
#include "pe_mod_host.h"
#include "pe_services.h"

static int my_flag_holds(void) { return g_my_flag != 0; }
static int my_give_reward(const char *arg) { /* parse arg, grant reward */ return 0; }

/* Call on your first frame (pe_phone may initialize after your mod): */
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
```

- Files added with `add_file("re2", ...)` automatically appear in `pe_calls/re2/` so players and translators can read, edit, and translate them (with call-by-call release updates and `.base/` protection).

### Triggering a Call From Another Game's Save Point (`offer_spot`)

When a save finishes at a typewriter (or any non-PE1 save point), call `offer_spot`:

```c
static void on_typewriter_saved(const char *room_name) {
    const PePhoneCallsApiV2 *v2 = (const PePhoneCallsApiV2 *)pe_service_get("phonecalls", 2);
    PePhoneSpotOffer spot;
    if (!v2 || !v2->offer_spot) return;
    memset(&spot, 0, sizeof spot);
    spot.struct_size = (uint32_t)sizeof spot;
    spot.game = "re2";
    spot.room = room_name;   /* e.g. "1-03", matching [point ...] rooms = 1-03 */
    (void)v2->offer_spot(&spot);
}
```

Once the field settles, Phone Calls automatically respects the player's **Phone calls** setting (*Ask after saving* / *Always call* / *Off*), picks a fitting `game = re2` (or `game = any`) call for that room using the point's `accepts` and `per_save` rules, displays it using the plain adapter (dialogue box + field lock, no PE1 phone sounds or receiver pose), and emits `"phone.call_ended"` when finished!
