# Conditions, Actions & Item Reference

[← Back to Phone Calls README](../README.md)

Use `needs = ...` to control **when** a call can play based on game state or active mods, and `does = ...` to make something **happen** once the call finishes.

---

## Conditions (`needs = ...`)

All listed conditions must hold (space- or comma-separated). Put `!` in front of a name to require that it does **not** hold (for example, `needs = warner.supplies !aya.hp.low`).

### Built-in Game-State Conditions

| Condition | True when... | Example |
|---|---|---|
| `aya.hp.low` | Aya's current HP is under 1/3 of her max HP. | `needs = aya.hp.low` |
| `aya.ammo.low` | Equipped gun's loaded + reserve ammo is 1/4 or less of its capacity (false for melee clubs). | `needs = aya.ammo.low` |
| `aya.has.<item>` | Aya's bag holds `<item>` — by lowercase item name slug or numeric item ID (see Item Reference below). | `needs = aya.has.medicine_1` or `needs = aya.has.0xD1` |
| `bp.over.<n>` | Aya's unspent Bonus Points are greater than `<n>`. | `needs = bp.over.500` |
| `heard.<pack/name>` | That call has already been heard this playthrough (works with `!` too). | `needs = !heard.pe1/park_wall` |
| `playthrough.first` | First playthrough (`new_game_count == 0`). | `needs = playthrough.first` |
| `playthrough.ex` | EX Game / New Game+ playthrough (`new_game_count > 0`). | `needs = playthrough.ex` |

### Pool & Mod Conditions

| Condition | True when... | Example |
|---|---|---|
| `pool.<name>` | The named pool's F1 switch is turned on (always true if the pool has no switch). | `needs = pool.crossover` |
| `mod.<id>` | That mod is enabled and running (every mod gets this automatically). | `needs = mod.pe_shops` |
| `warner.supplies` | *PE Enhancements → Economy → Warner helps out* is on (with Junk economy on). | `needs = warner.supplies` |
| `wardrobe.wearing` | Aya is wearing a custom outfit from the Wardrobe mod (`pe_wardrobe`). | `needs = wardrobe.wearing` |
| `bestiary.studied` | Aya has encountered at least 3 creatures in the Bestiary (`pe_collection`). | `needs = bestiary.studied` |
| `phone.crossovers` | Alias for `pool.crossover` (the *Crossover calls* switch). | `needs = phone.crossovers` |

> **Safety rule:** If a call names a condition that no running mod offers, that condition evaluates to **false** (so the call stays quiet rather than firing at the wrong time). Run **F1 → Writing calls → Check calls** to spot typos.

---

## Actions (`does = ...`)

A call can ask a mod to perform one or more actions (comma-separated) **after the last dialogue box closes**:

```ini
does = economy.junk 50
does = warner.arrive, economy.junk 100
```

### Rules for Actions
- **Only when finished:** If the player hangs up early (Circle), changes rooms, or loads a save, the action does **not** run.
- **Once per playthrough per call:** The save records that the call's actions ran (`pe_phone/kept`), so reloading or replaying the call won't double-grant rewards.
- **Unknown action = call stays quiet:** If a call asks for an action no active mod offers, the call won't play (so it never promises a reward the game can't deliver).

### Available Actions

| Action | Provider Mod | What it does |
|---|---|---|
| `economy.junk <n>` | `pe_shops` | Grants `<n>` Junk (`1`–`500`) to Aya's Junk wallet and shows a toast. Requires Junk economy enabled. |
| `warner.arrive` | `pe_shops` | Acknowledges Warner's supply dispatch with a toast. Requires `warner.supplies`. |

---

## Parasite Eve Item Reference (`aya.has.<item>`)

`aya.has.<item>` matches either:
1. A **lowercase slug** of the item's in-game English name (spaces/punctuation become `_`, e.g. `Medicine 1` → `medicine_1`, `Autopsy Key` → `autopsy_key`), **or**
2. Its **numeric item ID** in decimal or hex (e.g. `aya.has.6` or `aya.has.0x06` for Medicine 1).

### Consumables, Cures & Tools

| Item | Slug (`aya.has.<slug>`) | Hex ID | Decimal |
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

### Key Items & Special Items

| Item | Hex ID | Decimal | Notes |
|---|---|---|---|
| Maeda's Bullets (DNA Bullets) | `0x04` | `4` | Special ammo from Maeda |
| Hamaya (Good Luck Charm) | `0xCD` | `205` | Given by Maeda |
| Fuse 1 / 2 / 3 | `0xCE`–`0xD0` | `206`–`208` | Hospital basement |
| Autopsy Key | `0xD1` | `209` | St. Francis Hospital |
| Blue / Green Cardkey | `0xD2` / `0xD3` | `210` / `211` | Hospital |
| Pump Key | `0xD4` | `212` | Sewer pumping station |
| Klamp Key | `0xD5` | `213` | Museum lab |
| Storage Key | `0xD6` | `214` | NYPD Weapons Storage |
| Locker Key | `0xD7` | `215` | NYPD Locker |
| Weapon Memo | `0xD8` | `216` | NYPD |
| Elevator Key | `0xDA` | `218` | — |
| Gate Key | `0xDB` | `219` | Subway gate |
| Warehouse Key | `0xDC` | `220` | Port storage |
| Chrysler Elevator Keys 1–7 | `0x38`–`0x3E` | `56`–`62` | EX Game Chrysler Building |

### Built-in Pools (`pool.<name>`)

| Pool | Parent | Notes |
|---|---|---|
| `general` | *(top)* | Default pool for all calls. |
| `crossover` | `general` | Has the built-in F1 switch **Crossover calls** (`pool.crossover` / `phone.crossovers`). |
| `raccoon` | `crossover` | Resident Evil crossover calls. |
| `ff` | `crossover` | Final Fantasy crossover calls. |
| `dino` | `crossover` | Dino Crisis crossover calls. |

### Stat Boosters, Crates & Equipment Ranges

| Category | Hex ID Range | Decimal Range | Examples (`aya.has.<slug>` or ID) |
|---|---|---|---|
| Ammo & Crates | `0x01`–`0x05`, `0x1A`–`0x1C` | `1`–`5`, `26`–`28` | `0x04` (Maeda's Bullets), `0x05` (Rocket), `0x1A` (Ammo Crate) |
| Parameter Boosters (+1 to +4) | `0x1D`–`0x34` | `29`–`52` | Offense `0x1D`–`0x20`, Range `0x21`–`0x24`, Bullet Cap `0x25`–`0x28`, Defense `0x29`–`0x2C`, Cr Evade `0x2D`–`0x30`, PE `0x31`–`0x34` |
| Clubs (Melee) | `0x3F`–`0x43` | `63`–`67` | `aya.has.club_1` (`0x3F`) – `aya.has.club_5` (`0x43`) |
| Guns | `0x44`–`0x94` | `68`–`148` | `aya.has.m84f` (`0x44`), `aya.has.m9` (`0x45`), `aya.has.m8000` (`0x48`), `aya.has.m96` (`0x49`), `aya.has.p220` (`0x4B`) |
| Armor | `0x95`–`0xC7` | `149`–`199` | Any vest/armor slug or hex ID `0x95`–`0xC7` |
| Gun Trading Cards | `0xDD`–`0xEB` | `221`–`235` | `0xDD` (GSP T-Card) – `0xEB` (Eagle T-Card) |

---

## For C Mod Authors (`phonecalls` v2)

Mods can integrate with Phone Calls without depending on `pe_phone` headers by fetching the `"phonecalls"` v2 service (`mods/host/pe_services.h`):

```c
const PePhoneCallsApiV2 *v2 = (const PePhoneCallsApiV2 *)pe_service_get("phonecalls", 2);
if (v2) {
    v2->add_condition("mymod.ready", my_ready_fn);
    v2->add_action("mymod.reward", my_reward_fn);
    v2->add_file("mymod", "calls.txt", k_my_calls_text);
}
```
- `add_file` writes an editable `pe_calls/<pack>/<file>` with automatic call-by-call release updates (preserving player edits).
- `offer_spot` triggers a call from another game's save point (such as a Resident Evil typewriter).

> **Next:** See [Pools, Packs & Testing Tools](pools-and-packs.md) to organize larger packs and tune random call odds.
