# RE-Play Interaction Menus & Inventory Integration — Architecture & Roadmap

**Status:** Design Specification (Transition from Early Alpha → Production UX)  
**Scope:** Cross-game interaction menus, unified inventory bridge, item box, map/files UI, and host/guest contracts  
**First Pairing:** Resident Evil 2 (Guest) × Parasite Eve 1 (Host) — designed for RE1, RE3, and future hosts (PE2, standalone)

---

## 1. Executive Summary

RE-Play's core gameplay loop (rooms, scripts, cutscenes, encounters, combat, saves, audio, and visual grounding) is now playable end-to-end across all five RE2 scenarios. However, **interaction menus and inventory integration are still in early alpha**: every non-combat screen is currently driven by a single-line horizontal dialogue carousel (`pe_re_box_choose`), and the player must juggle **two disconnected inventories** (RE2's 8-slot pocket vs. PE1's 50-slot bag and ammo reserves).

This document defines:
1. **Where we are today** — an exact audit of the current implementation and every UX/architectural gap.
2. **Where we need to go** — a cohesive, intuitive player experience that respects both Resident Evil's spatial resource tension and Parasite Eve's RPG equipment/combat flow.
3. **A modular, scalable, and extendable C architecture** — cleanly separating **Source Game Catalogs** (RE1/RE2/RE3), **Shared Menu & Inventory Controllers** (`mods/pe_re_play/`), **Host Inventory Bridges** (`hosts/pe1/`), and **Presentation Renderers** (`ReUiHost`), preserving `CheckRePortability.cmake` and `test-host-free-link`.
4. **A phased delivery plan** with concrete interfaces, test coverage, and acceptance criteria.

---

## 2. Where We Are Today (Current-State Audit)

### 2.1 Current Code Inventory

| Subsystem | Current Files | Current Behavior |
|---|---|---|
| **Dialogue & Choice Band** | `mods/pe_re_play/hosts/pe1/pe_re_box.{h,c}` | 3-line bottom text box. `pe_re_box_choose()` displays **one choice at a time** on line 2 (`Left/Right` to cycle, `Cross` to confirm, `Circle/Triangle` to cancel). |
| **Menu State Machine** | `mods/pe_re_play/pe_re_play.c` (`L849–1220`) | Monolithic `s_pick` enum (`PICK_USE`, `PICK_STATUS`, `PICK_STATUS_ACT`, `PICK_ROUND_ACT`, `PICK_COMBINE`, `PICK_MAP`, `PICK_BOX`, `PICK_SAVE`, `PICK_COMPUTER`, `PICK_PAUSE`). All screens call `re_host()->choose(...)`. |
| **Guest Pocket & Box** | `mods/pe_re_play/pe_re_rules.{h,c}` | `PeReProgress.pocket[64]` (capped at `PE_RE_POCKET_SLOTS = 8`, two-slot items `0x0E..0x12`), `PeReProgress.box[64]`, `PeReProgress.weapons[24]`. |
| **Host Weapon Bridge** | `mods/pe_re_play/hosts/pe1/pe_re_weapons.c` | Mounts 8 RE2 weapons (`0x05`, `0x07`, `0x09`, `0x0C`, `0x0E`, `0x0F`, `0x11`, `0x12`) into PE1 `g_InventoryRuntime.equipment[]`. Supports Grenade Launcher round switching (`0x18`/`0x19`/`0x1A`) with PE1 Heat/Acid effects. |
| **Host Ammo Bridge** | `mods/pe_re_play/hosts/pe1/pe_re_ammo.c` | Registers 11 `re2.*` ammo types via `PE_AMMO_TYPES_SERVICE`, scaled by `pe_re_tuning_ammo_count()`. Falls back to PE1 `g_KeyItemRecords[0]` Bullets if per-type ammo is off. |
| **Room Pickup Flow** | `mods/pe_re_play/pe_re_session.c` (`take_pickup`) | Routes pickups through `pe_re_take_equipment_or_item()` → weapon router → ammo router → guest pocket. Immediately hides the 3D field model via `pe_re_scd_take_item()`. |

### 2.2 Critical Alpha Gaps (Player Experience & Engineering)

1. **Single-Line Carousel Bottleneck (`pe_re_box_choose`)**
   - Every menu—Status, Item Box, Combine, Map, Quick-Use, Pause—forces the player to scroll **one entry at a time** horizontally.
   - **Item Box** mixes `"Put in: X"` and `"Take out: Y"` into one flat carousel of up to 64+ items with no two-column layout, no icons, no counts summary, and no category filtering.
   - **Combine** requires 3 nested 1-line carousels (`Status → Action → Combine With`) with no visual preview of valid combinations.
2. **Split-Brain Inventory Friction (RE2 Pocket ↔ PE1 Bag)**
   - **No single source of truth for the player**: Pressing `Start` shows only RE2's pocket + launcher rounds + text Map; it hides Aya's equipped gun, armor, PE1 medicines, and ammo pools. Pressing PE1's menu shows PE1's bag/stats but hides RE2 key items, herbs, Ink Ribbons, and files.
   - **One-way Item Box for weapons**: `pe_re_box_take_routed()` can pull an RE2 weapon *out* of the Item Box into PE1's bag, but **mounted RE2 weapons cannot be stored back into the Item Box** (`RE_PLAY_ROADMAP.md` §5).
   - **Healing fragmentation**: RE2 herbs (`Green`, `Red`, `Blue`, mixed) and First Aid Spray live in RE2's pocket and can only be used from RE-Play's field menu—**they cannot be used during PE1 battles**, while PE1's `Medicine` items live in PE1's bag.
   - **Missing weapon/upgrade coverage**: Custom parts (`Handgun Parts`, `Shotgun Parts`, `Magnum Parts`) can be combined in RE2's pocket, or sit unbridged; `Flamethrower (0x10)` has `re2.fuel` registered in `pe_re_ammo.c` but no weapon mount entry in `pe_re_weapons.c`; `Handguns (0x02/0x03)` are unbridged.
3. **Weak Spatial / Context Interaction Feedback**
   - No subtle **on-screen context prompt** when standing near a pickup, door, puzzle zone, typewriter, or item box (players must press `Cross` blindly or memorize hotspots).
   - Standing at a puzzle / locked interaction (`PE_RE_ZONE_STATUS`) dumps the player into a flat `"Use which item?"` carousel rather than highlighting relevant key items.
   - **Files / Documents** (`re2:file/*`) and **Visual Maps** (`re2:map/*`) are imported in the catalog, yet Status has no Files tab and Map is a text list of `"Exit -> 2-04 (visited)"`.
4. **Architectural Coupling in `pe_re_play.c`**
   - Menu layout, label formatting, RE2-specific constants (`PE_RE2_INK_RIBBON`, `PE_RE2_WIDE_FIRST`, `pe_re2_stage_name`, `"for the Grenade Launcher"`), and state transitions are intermixed inside `pe_re_play.c` (`L849–1220`). Adding RE1 or RE3 would require branching directly inside `pe_re_play.c`.

---

## 3. Target Player Experience (Where We Need to Go)

### 3.1 Core UX Pillars

1. **One Mental Model, Clear Boundaries**
   - The player should never wonder *"Which menu is my herb/gun/key in?"*
   - Pressing **`Start`** opens a clean, multi-tab **RE-Play Status Overlay** that bridges both worlds in one cohesive interface:
     - **Tab 1 · Pocket & Gear**: RE2 Pocket grid (8 slots with real RE2 item icons, stack counts, 2-slot badges, and condition/ECG + Aya HP/MP/Level header) alongside a compact **Equipped Gear & Ammo Strip** (current gun, loaded rounds, reserve ammo by type, armor, and quick-switch to PE1 Equipment/PE Menu).
     - **Tab 2 · Map**: Rendered RE2 stage map image (`re2:map/*`) with current room highlight, visited/unvisited/cleared status, and live exit legend (falling back gracefully to the structured room/exit list if a source game lacks map art).
     - **Tab 3 · Files**: Readable collected documents (`re2:file/*`) with paging and unread badges.
     - **Tab 4 · System / Pause**: Resume, Combat Preset indicator, Audio/Display shortcuts, Unstick Scene, Last Room Checkpoint, Title Menu, Return to Host Game.
2. **Two-Column Item Box (Fast, Zero-Friction Storage)**
   - Left pane: **Pocket + Storable Weapons** (with `slots used / 8` bar).
   - Right pane: **Item Box** (scrollable grid/list with item icons, counts, and category sort: All / Weapons / Recovery / Key Items).
   - `L1/R1` or `Left/Right` switches panes; `Cross` transfers immediately; `Square` moves/sorts; mounted RE2 weapons can be **stowed back into the Item Box** (unmounting cleanly from PE1's bag and preserving loaded rounds/ammo type in `PeReProgress.weapons[]`).
3. **Unified Healing & Ammo Flow**
   - **Option A (Recommended — Unified Recovery Bridge)**: RE2 herbs/sprays stay in RE2's 8-slot pocket (preserving RE2's signature slot-management tension and herb mixing), **and** are surfaced in PE1's battle `Item` menu (or automatically mirrored as transient battle-usable recovery entries) so Aya can actually heal with Mixed Herbs mid-fight without losing RE2's inventory rules.
   - **Ammo Reserves**: All routed RE2 ammo types display in one clean **Ammo Strip** (e.g., `9mm: 45 | Shells: 14 | Magnum: 6 | Acid: 6`) inside Status and Item Box, and Grenade Launcher round switching is a 1-press action directly on the launcher or ammo strip.
   - **Weapon Upgrades**: Combining Custom Parts with a mounted RE2 weapon (e.g., `Shotgun + Shotgun Parts → Custom Shotgun`, `Magnum + Magnum Parts → Custom Magnum`) automatically upgrades the mounted PE1 weapon's stats/appearance/capacity in place.
4. **Context-Smart Field Interactions**
   - **Subtle Interaction Prompt Pill** (toggleable in F1 settings): when Aya enters an active interactable zone, show a compact, non-intrusive prompt at the bottom-center (`[×] Pick up Shotgun Shells`, `[×] Examine`, `[×] Open Item Box`, `[×] Save at Typewriter`, `[×] Use Item`).
   - **Smart Puzzle / Key-Item Picker**: When interacting with a `PE_RE_ZONE_STATUS` puzzle zone, open a compact horizontal/grid **Key-Item Strip** that puts **Key/Puzzle items first** (with icons and item names) instead of mixing them behind herbs and ribbons.
   - **Confirm-on-Pickup (Optional / Authentic Mode)**: Toggle between *Instant Pickup* (current fast RPG flow) and *RE Classic Inspect-and-Take* (`"Take the Green Herb? Yes / No"` with item icon).

---

## 4. Modular, Scalable & Extendable Architecture

To keep the codebase clean, testable headless, and ready for **RE1, RE3, and future hosts**, we split menus and inventory into **four strict layers** with one-way dependencies:

```mermaid
flowchart TD
    subgraph Guest["Layer 1 · Source Game Provider (per game: RE2, RE1, RE3)"]
        G1["PeReItemRules\n(categories, icons, combine recipes,\nwide slots, heal/cure effects, upgrades)"]
        G2["PeReInteractRules\n(zone prompts, typewriter item,\nmap/file asset resolvers)"]
    end

    subgraph Shared["Layer 2 · Portable Controllers (mods/pe_re_play/, zero host symbols)"]
        S1["pe_re_inv.{h,c}\nUnified Inventory Facade\n(Pocket + Box + Routed Gear + Ammo)"]
        S2["pe_re_menu.{h,c}\nDeclarative Menu & Modal Controller\n(Status, ItemBox, KeyPicker, Map, Files, Pause)"]
    end

    subgraph HostBridge["Layer 3 · Host Inventory Bridge (mods/pe_re_play/hosts/pe1/)"]
        H1["PeReInvHost (in ReHost)\nMount/Unmount weapons, Query/Spend ammo,\nHeal/Cure host HP/status, Battle recovery mirror"]
    end

    subgraph HostUI["Layer 4 · Host Presentation Renderer (mods/pe_re_play/hosts/pe1/)"]
        U1["ReUiHost (in ReHost)\nRenders declarative PeReUiFrame\n(Grid, Two-Pane Box, Icon Atlas, Map, Prompt Pill)"]
        U2["Fallback: pe_re_box_choose\n(Headless tests & minimal hosts)"]
    end

    S1 --> G1
    S2 --> G2
    S2 --> S1
    S1 --> H1
    S2 --> U1
    U1 -.->|"graceful fallback\nwhen absent"| U2
```

### 4.1 Layer 1 — Source Game Item & Interaction Provider (`pe_re_item_rules.h`)

Remove all hardcoded RE2 item numbers (`0x1E`, `0x0E..0x12`, `"Grenade Launcher"`, `pe_re2_stage_name`) from `pe_re_play.c` and `pe_re_rules.c`. Each source game registers a lightweight, data-driven rules struct:

```c
typedef enum {
    PE_RE_CAT_KEY = 0,
    PE_RE_CAT_WEAPON,
    PE_RE_CAT_AMMO,
    PE_RE_CAT_RECOVERY,
    PE_RE_CAT_UPGRADE,
    PE_RE_CAT_SAVE_TOKEN,
    PE_RE_CAT_MISC
} PeReItemCategory;

typedef struct {
    uint16_t item_a, item_b, result;
    uint8_t consumes_both;            /* 1 for herbs/parts, 0 for reload-style */
    uint8_t upgrades_mounted_weapon;  /* 1 for Shotgun/Magnum/Handgun Parts */
} PeReCombineRecipe;

typedef struct {
    int heal_pct;                     /* 0..100 (% of max HP) */
    int cure_poison;
    int full_heal;
} PeReHealSpec;

typedef struct PeReItemRules {
    const char *game;                 /* "re1", "re2", "re3" */
    int pocket_slots;                 /* RE2: 8, RE1 Jill: 8, RE1 Chris: 6, RE3: 8/10 */
    int box_slots;                    /* 64 */
    uint16_t save_token_item;         /* RE2/RE1/RE3: Ink Ribbon */

    PeReItemCategory (*category)(uint16_t item);
    int (*slot_width)(uint16_t item);                       /* 1 or 2 */
    int (*can_store_in_box)(uint16_t item);                 /* 0 for non-storable story items */
    int (*heal_spec)(uint16_t item, PeReHealSpec *out);     /* 1 if recovery item */
    const PeReCombineRecipe *(*combine_recipe)(uint16_t a, uint16_t b);
    int (*item_icon_asset)(uint16_t item, char *out, size_t n);
    int (*item_description)(const PeImpRoomLogic *items, uint16_t item, char *out, size_t n);
    const char *(*stage_name)(uint32_t stage);
    int (*map_asset)(uint32_t stage, char *out, size_t n);
} PeReItemRules;
```

**Why this scales:**
- Adding **RE1** (6-slot Chris vs. 8-slot Jill, different item IDs, Ink Ribbon ID, mansion map assets) or **RE3** (Gunpowder A/B/C mixing tool, Reloading Tool, Dodge/Ammo crafting) requires **zero changes** to `pe_re_inv.c`, `pe_re_menu.c`, or any host renderer.
- Every rule is pure data/functions → 100% unit-testable in headless `test-mod-re-session`.

### 4.2 Layer 2 — Unified Inventory Facade (`pe_re_inv.{h,c}`)

Centralize all inventory mutations behind one transactional API so **pocket, box, mounted host weapons, and host ammo pools can never drift out of sync**:

```c
typedef enum {
    PE_RE_INV_SRC_POCKET,     /* Guest pocket slot */
    PE_RE_INV_SRC_WEAPON,     /* Mounted guest weapon in host bag */
    PE_RE_INV_SRC_AMMO,       /* Host ammo reserve pool */
    PE_RE_INV_SRC_BOX         /* Shared item box */
} PeReInvSource;

typedef struct {
    PeReInvSource source;
    int slot;                 /* index within source */
    uint16_t item;            /* source-game item ID */
    uint16_t count;           /* stack count or loaded rounds (0xFF = endless) */
    uint16_t ammo_item;       /* for weapons with selectable rounds */
    uint8_t width;            /* 1 or 2 slots */
    uint8_t equipped;         /* 1 if currently equipped in host */
    uint8_t category;         /* PeReItemCategory */
    char name[48];
    char icon_asset[64];
} PeReInvEntry;

/* Query unified views for UI rendering */
int pe_re_inv_list_carried(const PeReSession *s, const PeReItemRules *r,
                           PeReInvEntry *out, int max);
int pe_re_inv_list_box(const PeReSession *s, const PeReItemRules *r,
                       PeReInvEntry *out, int max);

/* Transactional operations (return 0 on success, -1 with user-facing reason in `say`) */
int pe_re_inv_use(PeReSession *s, const PeReItemRules *r, const PeReInvEntry *e, char *say, size_t n);
int pe_re_inv_combine(PeReSession *s, const PeReItemRules *r,
                      const PeReInvEntry *a, const PeReInvEntry *b, char *say, size_t n);
int pe_re_inv_store(PeReSession *s, const PeReItemRules *r, const PeReInvEntry *e, char *say, size_t n);
int pe_re_inv_withdraw(PeReSession *s, const PeReItemRules *r, int box_slot, char *say, size_t n);
int pe_re_inv_equip(PeReSession *s, const PeReItemRules *r, const PeReInvEntry *e, char *say, size_t n);
```

**Key win — Bidirectional Weapon Storage (`pe_re_inv_store` / `pe_re_inv_withdraw`)**:
- When storing a mounted RE2 weapon (`PE_RE_INV_SRC_WEAPON`), `pe_re_inv_store()` calls `host->unmount_weapon(game, item, &loaded, &ammo_item)` (which removes it cleanly from PE1's bag, falls back to Aya's baton/handgun if it was equipped, and returns its exact `loaded` count), then inserts `{item, loaded}` into `PeReProgress.box[]`.
- When withdrawing it later, `pe_re_inv_withdraw()` mounts it back with its exact saved `loaded` rounds and `ammo_item`!

### 4.3 Layer 2B — Declarative Menu & Modal Controller (`pe_re_menu.{h,c}`)

Replace the tangled `s_pick` / `s_pick_slot` / `open_*` spaghetti in `pe_re_play.c` with a **clean, push/pop modal stack** that emits a **pure data snapshot (`PeReUiFrame`)** each frame:

```c
typedef enum {
    PE_RE_SCREEN_NONE = 0,
    PE_RE_SCREEN_STATUS,      /* Tabbed: Pocket+Gear | Map | Files | System */
    PE_RE_SCREEN_ITEM_BOX,    /* Two-column: Carried <-> Item Box */
    PE_RE_SCREEN_KEY_PICKER,  /* Context-sorted key/puzzle item selector */
    PE_RE_SCREEN_CONFIRM,     /* Modal Yes/No with optional item icon & description */
    PE_RE_SCREEN_FILE_VIEW,   /* Multi-page document reader */
    PE_RE_SCREEN_PAUSE        /* Quick Pause overlay */
} PeReScreenKind;

typedef struct {
    int visible;
    char verb[24];            /* "Pick up", "Examine", "Open", "Save", "Use Item" */
    char target[48];          /* "Shotgun Shells", "West Office", "Typewriter" */
    uint8_t button_glyph;     /* RE_BTN_CROSS, etc. */
} PeReInteractPrompt;

typedef struct {
    PeReScreenKind screen;
    int active_tab;           /* Status tabs: 0=Inventory, 1=Map, 2=Files, 3=System */
    int active_pane;          /* 0=Left/Main, 1=Right/Box, 2=Action submenu */
    int cursor;
    int scroll_offset;
    int combine_source;       /* >= 0 while selecting a combine partner */

    /* Header / Vitals (host-agnostic) */
    char actor_name[24];      /* "Aya (Leon A)" */
    int hp, max_hp, mp, max_mp, level;
    int poisoned;
    int slots_used, slots_max;

    /* Item panes */
    PeReInvEntry left[32];    int left_count;
    PeReInvEntry right[64];   int right_count;

    /* Action submenu for selected item */
    const char *actions[6];   int action_count, action_cursor;

    /* Footer description & toast */
    char description[160];
    char hint[96];            /* "[×] Select  [○] Back  [L1/R1] Tab" */

    /* Map / File payloads when active */
    char map_asset[64];
    uint32_t map_stage, map_room;
    char file_title[64];
    char file_body[512];
    int file_page, file_pages;
} PeReUiFrame;
```

**Why a declarative `PeReUiFrame` is transformative:**
- **Zero rendering code in `mods/pe_re_play/`**: `pe_re_menu.c` takes abstract pad input (`UP/DOWN/LEFT/RIGHT/L1/R1/CONFIRM/CANCEL/ALT`) and updates `PeReUiFrame`.
- **100% unit-testable without a GPU**: CTests can drive `pe_re_menu_step()` through Status → Combine → Item Box store/withdraw → Key Picker → Map → Files and assert every state transition.
- **Graceful degradation**: If a host implements `ReHost.draw_ui_frame(const PeReUiFrame *)`, the player gets the full rich icon-grid overlay; if a host is minimal/headless (`draw_ui_frame == NULL`), `pe_re_menu.c` automatically falls back to `re_host()->choose(...)`!

### 4.4 Layer 3 & 4 — Host Extensions (`re_host.h` — Append-Only, Backwards-Compatible)

Extend `ReHost` append-only (guarded by `RE_HOST_HAS(h, field)`):

| New `ReHost` Callback | Purpose | Host (PE1) Implementation |
|---|---|---|
| `unmount_weapon(game, item, *out_loaded, *out_ammo)` | Remove a mounted guest weapon from PE1's bag when storing into the Item Box | Removes slot from `g_AyaInventoryItems[]`, clears `mounted[i]`, re-equips fallback weapon if needed |
| `upgrade_weapon(game, old_item, new_item)` | In-place upgrade when combining Custom Parts (Shotgun/Magnum/Handgun Parts) | Swaps mounted PE1 base/stats/model while preserving loaded ammo & slot |
| `player_vitals(PeReHostVitals *out)` | Read HP, Max HP, MP, Max MP, Level, Poisoned, Equipped Gun/Armor names | Reads `g_AyaSaveState` + `pe_re_weapons` |
| `open_host_menu(int page)` | Jump directly to PE1's native Equipment/PE/Tune menu from Status and return cleanly | Opens PE1 menu overlay; restores RE-Play room when closed |
| `draw_interact_prompt(const PeReInteractPrompt *)` | Render compact field context prompt pill above the bottom edge | Draws translucent keylined pill + Cross glyph + verb/target in `pe_re_stage.c` |
| `draw_ui_frame(const PeReUiFrame *)` | Render the rich multi-tab Status, 2-column Item Box, Key Picker, Map, and Files UI | New `mods/pe_re_play/hosts/pe1/pe_re_ui.c` using PE1's 2D GPU primitives, font, and cached item-icon TIM textures (`re2:item/*`, `re2:map/*`) |

---

## 5. Phased Implementation Plan

Each phase is independently shippable, keeps all existing CTests green, and preserves `CheckRePortability.cmake` + `test-host-free-link`.

### Phase A · Data Contracts & Inventory Bridge Hardening (No Visual Risk)
- **Deliverables**:
  - Introduce `pe_re_item_rules.{h,c}` + RE2 provider (`pe_re2_item_rules.c`), moving hardcoded RE2 item IDs out of `pe_re_play.c` and `pe_re_rules.c`.
  - Introduce `pe_re_inv.{h,c}` unified inventory facade.
  - Implement `unmount_weapon` and `upgrade_weapon` in `hosts/pe1/pe_re_weapons.c` (enabling **two-way Item Box storage for RE2 weapons** and **Custom Parts upgrades** + **Flamethrower `0x10`** mounting on `re2.fuel`).
  - Add headless unit tests in `tests/pe_mod_re_session_test.c` for bidirectional weapon box storage, custom part upgrades, and full-pocket refusal.
- **Exit Criteria**: Players can store and withdraw RE2 weapons in the Item Box without losing loaded ammo; Custom Parts visibly upgrade mounted guns; 100% CTests pass.

### Phase B · Field Context Prompts & Smart Key-Item Picker
- **Deliverables**:
  - Add `pe_re_session_prompt()` returning a `PeReInteractPrompt` for the nearest live interactable zone (pickup name, door destination/lock state, item box, typewriter, puzzle zone).
  - Add `draw_interact_prompt()` in `hosts/pe1/pe_re_stage.c` (toggleable in `F1 → Play imported games → Interaction prompts`, ON by default).
  - Upgrade `PE_RE_ZONE_STATUS` (`open_pocket`) to sort **Key/Puzzle items first** and display item descriptions.
- **Exit Criteria**: Walking up to any door, pickup, typewriter, item box, or puzzle shows a crisp, accurate prompt; puzzle interactions never bury key items behind herbs/ribbons.

### Phase C · Declarative Menu Controller & Rich PE1 Overlay (`pe_re_menu` + `pe_re_ui`)
- **Deliverables**:
  - Implement `mods/pe_re_play/pe_re_menu.{h,c}` replacing `s_pick` in `pe_re_play.c` (with automatic `pe_re_box_choose` fallback for headless/minimal hosts).
  - Implement `mods/pe_re_play/hosts/pe1/pe_re_ui.{h,c}` rendering:
    1. **Two-Column Item Box** (Carried on left, Box on right, icons + counts + category filter).
    2. **Tabbed Status Screen** (Pocket 8-slot icon grid + Equipped Gear/Ammo strip + Aya HP/MP/Level header; Visual Map tab using `re2:map/*`; Files reader tab using `re2:file/*`; System/Pause tab).
    3. **Visual Combine Mode** (highlights valid combine partners in the grid, dims incompatible slots).
  - Load and cache RE2 item icons (`re2:item/*`) in the shared texture manager (`pe_tex_hold`, `PE_TEX_SCOPE_ROOM` or dedicated UI atlas slot).
- **Exit Criteria**: Navigating Status, Combine, Item Box, Map, and Files takes ≤3 button presses with zero 1-line horizontal scrolling; verified visually via headless PPM captures on 320×240 and widescreen.

### Phase D · Battle Recovery Integration & Host Equipment Polish
- **Deliverables**:
  - Mirror RE2 recovery items (Green/Red/Blue/Mixed Herbs, First Aid Spray) into PE1's battle `Item` list via `PeRePlayApi` so Aya can heal with RE2 herbs mid-combat (consuming them transactionally from `PeReProgress.pocket[]`).
  - Add a **Switch to PE1 Gear/PE Menu** action inside Status (and seamless return to the RE2 room) so players can tune weapons, swap armor, or inspect PE powers without leaving RE-Play.
  - Optional F1 toggle for *RE Classic Pickup Confirm* vs. *Instant Pickup*.
- **Exit Criteria**: Full Leon A / Claire A playtest feels like a single cohesive RE2×PE1 hybrid game rather than two bolted-together menus.

---

## 6. Design Guardrails & Non-Negotiables

1. **Zero Host Leakage**: `pe_re_item_rules.*`, `pe_re_inv.*`, and `pe_re_menu.*` must never `#include` PE1 headers or reference PE1 item IDs/strings (enforced automatically by `mod-re-portability` and `test-host-free-link`).
2. **Save-Format Stability**: `PeReProgress` already persists `pocket[]`, `box[]`, `weapons[]`, `equipped_weapon`, and `flags`. All Phase A–D features work on **save v5** without breaking existing saves.
3. **VRAM Budget Discipline**: Item icons and map pages must be allocated through `pe_tex_hold()` and released cleanly when the menu closes so battle packs and room textures never starve.
4. **Input Isolation**: While any `PE_RE_SCREEN_*` modal is open, field movement, room scripts (`Stop_flg`), and encounter timers pause cleanly—preventing unfair hits while managing inventory.
5. **Controller & Keyboard Parity**: Every screen must be effortless on a standard PS1 D-pad (`Up/Down/Left/Right`, `L1/R1` tabs/panes, `Cross` confirm, `Circle/Triangle` back, `Square` quick-action).
