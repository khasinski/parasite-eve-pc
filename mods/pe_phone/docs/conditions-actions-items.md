# Conditions, Actions & Item Reference

[Home](../README.md) · [Writing Calls](writing-calls.md) · [Locations & Callers](locations-and-callers.md) · **Conditions, Actions & Items** · [Pools & Packs](pools-and-packs.md) · [Other Games & Mods](other-games-and-mods.md) · [Translating](translating-calls.md)

---

Want a call to play only when Aya is low on health, carrying a certain key item, playing EX Game, or using another mod? Use **`needs = ...`**.
Want a call to reward Aya when she finishes listening? Use **`does = ...`**.

---

## Conditions (`needs = ...`)

List one or more conditions separated by spaces or commas — **all** of them must be true for the call to play. Put **`!`** in front of a condition to mean **"NOT"** (for example, `!aya.hp.low` means Aya is *not* low on HP).

### Built-in Game Conditions (Always Available)

| Condition | True when... | Copy-paste example |
|---|---|---|
| `aya.hp.low` | Aya's current HP is below 1/3 of her max HP. | `needs = aya.hp.low` |
| `aya.ammo.low` | Equipped gun's loaded + reserve ammo is at most 1/4 of its capacity *(false for clubs)*. | `needs = aya.ammo.low` |
| `aya.has.<item>` | Aya's bag holds `<item>` (by lowercase name or item ID — see Item List below). | `needs = aya.has.medicine_1` |
| `bp.over.<n>` | Aya has more than `<n>` unspent Bonus Points. | `needs = bp.over.500` |
| `heard.<pack/name>` | That call has already been heard on this save (works with `!` too). | `needs = !heard.pe1/park_wall` |
| `playthrough.first` | This is a first playthrough (not EX Game). | `needs = playthrough.first` |
| `playthrough.ex` | This is an EX Game (New Game+) playthrough. | `needs = playthrough.ex` |

### Mod & Pool Conditions

| Condition | True when... | Example |
|---|---|---|
| `pool.<name>` | That pool's F1 switch is turned on (always true if the pool has no switch). | `needs = pool.crossover` |
| `mod.<id>` | That mod is turned on and running (every mod gets this automatically). | `needs = mod.pe_shops` |
| `warner.supplies` | *PE Enhancements → Economy → Warner helps out* is on (with Junk economy on). | `needs = warner.supplies` |
| `wardrobe.wearing` | Aya is wearing a custom outfit from the Wardrobe mod (`pe_wardrobe`). | `needs = wardrobe.wearing` |
| `bestiary.studied` | Aya has encountered at least 3 creatures in the Bestiary (`pe_collection`). | `needs = bestiary.studied` |
| `phone.crossovers` | Same as `pool.crossover` (the *Crossover calls* switch). | `needs = phone.crossovers` |

### Example: Reacting to Aya's Bag & Playthrough

```ini
format = 2

[mine/ex_medicine_check]
caller = maeda
kind = story
tone = serious
day = 2-5
priority = 10
once = yes
needs = playthrough.ex aya.has.medicine_1 !aya.hp.low
them: Maeda speaking. You look well prepared this time, {name}.
aya: Learned a few things the first time around.
```

> [!NOTE]
> If you misspell a condition name (or the mod that offers it is turned off), the condition counts as **false** so the call stays safely quiet. Use **F1 → Writing calls → Check calls** to catch typos!

---

## Actions (`does = ...`)

Actions let a call actually **do something in the game** right after the last dialogue box closes! Separate multiple actions with commas:

```ini
does = economy.junk 50
does = warner.arrive, economy.junk 100
```

> [!IMPORTANT]
> **How actions stay fair:**
> - **Must finish the call:** If the player hangs up early (Circle), the action does **not** run.
> - **Once per playthrough:** The save remembers that the call's actions ran, so reloading or replaying won't grant the reward twice.
> - **No broken promises:** If a call uses an action from a mod that isn't turned on, the call won't play at all.

### Available Actions

| Action | Mod required | What it does |
|---|---|---|
| `economy.junk <n>` | `pe_shops` | Gives Aya `<n>` Junk (`1`–`500`) and shows an on-screen toast *(requires Junk economy on)*. |
| `warner.arrive` | `pe_shops` | Shows a toast confirming Warner is on his way with supplies *(requires `warner.supplies`)*. |

---

## Built-in Pools (`pool.<name>`)

| Pool | Inside | Notes |
|---|---|---|
| `general` | *(top)* | Default pool for all calls. |
| `crossover` | `general` | Controlled by the **Crossover calls** toggle in F1 (`pool.crossover`). |
| `raccoon` | `crossover` | Resident Evil crossover calls. |
| `ff` | `crossover` | Final Fantasy crossover calls. |
| `dino` | `crossover` | Dino Crisis crossover calls. |

---

## Parasite Eve Item List (`aya.has.<item>`)

You can write either the **lowercase name** (replace spaces/dashes with `_`, like `aya.has.medicine_1`) **or** the **item ID** in decimal or hex (like `aya.has.6` or `aya.has.0x06`).

<details open>
<summary><strong>Consumables, Cures & Tools</strong></summary>

| Item | Name to use (`needs = ...`) | Hex ID | Decimal |
|---|---|---|---|
| Medicine 1 | `aya.has.medicine_1` | `0x06` | `6` |
| Medicine 2 | `aya.has.medicine_2` | `0x07` | `7` |
| Medicine 3 | `aya.has.medicine_3` | `0x08` | `8` |
| Medicine 4 | `aya.has.medicine_4` | `0x09` | `9` |
| Full Recover | `aya.has.full_recover` | `0x0A` | `10` |
| Cure-P (Poison) | `aya.has.cure_p` | `0x0D` | `13` |
| Cure-D (Darkness) | `aya.has.cure_d` | `0x0E` | `14` |
| Cure-C (Confusion) | `aya.has.cure_c` | `0x0F` | `15` |
| Cure-M (Stiffness) | `aya.has.cure_m` | `0x10` | `16` |
| Full Cure | `aya.has.full_cure` | `0x11` | `17` |
| Revive | `aya.has.revive` | `0x12` | `18` |
| Junk | `aya.has.junk` | `0x14` | `20` |
| Trading Card | `aya.has.trading_card` | `0x15` | `21` |
| Tool | `aya.has.tool` | `0x16` | `22` |
| Super Tool | `aya.has.super_tool` | `0x17` | `23` |
| Tool Kit | `aya.has.tool_kit` | `0x35` | `53` |
| Super Tool Kit | `aya.has.super_tool_kit` | `0x36` | `54` |
| Mod Permit | `aya.has.mod_permit` | `0x37` | `55` |

</details>

<details>
<summary><strong>Key Items & Special Items</strong></summary>

| Item | Hex ID | Decimal | Where it's used |
|---|---|---|---|
| Maeda's Bullets (DNA Bullets) | `0x04` | `4` | Special ammo from Maeda |
| Hamaya (Good Luck Charm) | `0xCD` | `205` | Given by Maeda |
| Fuse 1 / 2 / 3 | `0xCE`–`0xD0` | `206`–`208` | Hospital basement |
| Autopsy Key | `0xD1` | `209` | St. Francis Hospital |
| Blue / Green Cardkey | `0xD2` / `0xD3` | `210` / `211` | St. Francis Hospital |
| Pump Key | `0xD4` | `212` | Sewer pumping station |
| Klamp Key | `0xD5` | `213` | Museum lab |
| Storage Key | `0xD6` | `214` | NYPD Weapons Storage |
| Locker Key | `0xD7` | `215` | NYPD Locker |
| Weapon Memo | `0xD8` | `216` | NYPD |
| Elevator Key | `0xDA` | `218` | — |
| Gate Key | `0xDB` | `219` | Subway gate |
| Warehouse Key | `0xDC` | `220` | Port storage |
| Chrysler Elevator Keys 1–7 | `0x38`–`0x3E` | `56`–`62` | EX Game Chrysler Building |

</details>

<details>
<summary><strong>Ammo, Boosters, Weapons, Armor & Trading Cards</strong></summary>

| Category | Hex ID Range | Decimal Range | Examples |
|---|---|---|---|
| Ammo & Crates | `0x01`–`0x05`, `0x1A`–`0x1C` | `1`–`5`, `26`–`28` | `0x04` (Maeda's Bullets), `0x05` (Rocket), `0x1A` (Ammo Crate) |
| Stat Boosters (+1 to +4) | `0x1D`–`0x34` | `29`–`52` | Offense `0x1D`–`0x20`, Range `0x21`–`0x24`, Bullet Cap `0x25`–`0x28`, Defense `0x29`–`0x2C`, Cr Evade `0x2D`–`0x30`, PE `0x31`–`0x34` |
| Clubs (Melee) | `0x3F`–`0x43` | `63`–`67` | `aya.has.club_1` (`0x3F`) – `aya.has.club_5` (`0x43`) |
| Guns | `0x44`–`0x94` | `68`–`148` | `aya.has.m84f` (`0x44`), `aya.has.m9` (`0x45`), `aya.has.m8000` (`0x48`), `aya.has.m96` (`0x49`), `aya.has.p220` (`0x4B`) |
| Armor | `0x95`–`0xC7` | `149`–`199` | Any armor slug or hex ID `0x95`–`0xC7` |
| Gun Trading Cards | `0xDD`–`0xEB` | `221`–`235` | `0xDD` (GSP T-Card) – `0xEB` (Eagle T-Card) |

</details>

---

<details>
<summary><strong>For C Programmers: Registering Custom Conditions & Actions</strong></summary>

Mods can add their own conditions, actions, and editable call packs using `mods/host/pe_services.h`:

```c
const PePhoneCallsApiV2 *v2 = (const PePhoneCallsApiV2 *)pe_service_get("phonecalls", 2);
if (v2) {
    v2->add_condition("mymod.ready", my_ready_fn);
    v2->add_action("mymod.reward", my_reward_fn);
    v2->add_file("mymod", "calls.txt", k_my_calls_text);
}
```

</details>

---

**Next:** [Pools, Packs & Testing Tools →](pools-and-packs.md)

Reward calls require room for a persistent once-per-playthrough marker in the save companion. If the companion cannot be enabled or its reward history is full, the call is not offered; the log explains the refusal. Granted reward markers are never evicted by later calls.
