# PE Enhancements player guide

In a mod-enabled build, open **F1 → Manage mods**. Enable **All mods** to load the suite, or enable the individual **PE Enhancements** modules you want. Restart the game, then open **F1 → PE Enhancements**. Features with their own opt-in switches still need to be turned on from that menu. See the [mod directory](../MODS.md) for other mods and preferences.

**Manage mods** changes apply after a restart. Most feature controls apply immediately.
**Apply playstyle** commits economy settings to the current save, and a combat style change takes
effect in the next battle. Bestiary and Wardrobe unlocks are shared across saves in the same
preferences folder. Bag sort and **No random battles** belong to the current save.

| What you want to do | Where to look |
| --- | --- |
| Change movement, encounters, sorting, or key-item storage | [Quality of life](#quality-of-life) |
| Map the sewers or Chrysler Building, spot hidden pickups, or use Maeda's charms | [Minimap](#minimap), [optional assists](#optional-assists) |
| Adjust weapon effects, Parasite Energy, turn costs, or medicine | [Rebalance](#rebalance) |
| Switch combat rules or learn club follow-ups | [Combat presets](combat.md#combat-presets), [Melee Combat](combat.md#melee-combat) |
| Upgrade a weapon's stats or install new effects | [Equipment upgrades](economy.md#equipment-upgrades) |
| Pick an alternate combat style | [Combat styles](#combat-styles) |
| Change enemy tactics, add mutations, or tune EX combat | [Enemy tactics and EX combat](combat.md#enemy-tactics-and-ex-combat) |
| Free up space in the bag or storage | [Stacked items](#stacked-items) |
| Earn, spend, or hand in Junk | [Junk economy](economy.md#economy-junk) |
| Get and redeem Junk bundles | [Super Junk and Duper Junk](economy.md#super-junk-and-duper-junk) |
| Tune drops, shop for supplies, or transfer equipment effects | [Battle rewards](economy.md#battle-rewards), [shops](economy.md#shops-requisition-and-waynes-workshop), [Mod Catalog](economy.md#mod-catalog) |
| Rename gear or carry it into the next EX Game | [Wayne's equipment services](economy.md#waynes-equipment-services) |
| Look up enemies or unlock and wear outfits | [Bestiary](#bestiary), [Wardrobe](#wardrobe) |
| Find testing tools and balance controls | [Debug and tuning](#debug-and-tuning) |

## Quality of life

Enable **PE Enhancements: quality of life** in Manage mods. Its settings are spread across the **Movement**, **Combat**, **Inventory**, **Map**, and **QoL** pages of PE Enhancements.

### Movement and field presentation

Open **F1 → PE Enhancements → Movement**.
- **Always run**: on by default. Hold the run button to walk.
- **Visible field weapons**: on by default. Shows the equipped firearm's
  original battle model in compatible USA field scenes with Aya's stock outfit
  when the required textures are resident. Long guns use their original battle
  carry pose during supported walks and runs. Handguns keep the field animation.
  With Equipped, Aya also holds a long gun in the Carnegie Hall "Freeze! NYPD!" scene (USA discs),
  in its own battle aim and in any outfit. Off and Unarmed keep the scene's own handgun.
- **Walk speed** and **Run speed**: 1.75x by default. Choices go from Normal to 3x.
- **Combat speed**: Normal by default.
- **Battle start speed**: speeds up the battle-entry sequence. Normal by default, up to 4x.
- **Repeat interact**: off by default. When on, holding the action button keeps interacting.
- **Hold to skip dialogue**: Off by default, or Square, R1 or L1. Holding that button turns
  dialogue pages quickly. Pages with a question still wait for you to answer.
- **Fast-forward scenes**: Off by default, or 2x, 3x, 4x, 6x or 8x. Holding the Hold to skip
  dialogue button also speeds up the scene around the dialogue: walks, camera moves and pauses. It
  does nothing until you choose that button. The whole scene still plays, so items and story
  progress are the same. Questions, movies and fights stay at normal speed. Sound is higher pitched
  while it is fast, and a label at the top left shows the speed.
  **Speedruns:** keep this Off unless your category allows it. It shortens real time, by more at
  higher speeds, but not the game's own play time, which counts every frame. The label shows it in
  a recording. Hold to skip dialogue alone runs at normal game speed. The Fast forward button in
  the game's settings (Controls) also shortens real time, and shows no label.
- **Chrysler elevator +/-10**: on by default. On the elevator's floor display, Right goes up ten
  floors and Left goes down ten, once per press. It stops at 1F and at the highest floor your
  elevator keys reach. Up and Down still move one floor.

### Combat convenience

Open **F1 → PE Enhancements → Combat**.
- **Battle frequency**: Normal, More (2x), Lots (4x) or Every check. Story battles and room rules
  still apply. This changes how often fights happen, not how big they are.
- **No random battles**: overrides **Battle frequency** while enabled. Story fights still run.
  This switch is saved with your game.
- **Auto Medicine order**: Strongest first (the original) or Weakest first. Sets which medicine
  the Auto Medicine armor effect uses first when Aya drops below a fifth of her HP.

### Inventory

Open **F1 → PE Enhancements → Inventory**.
- **Key item pocket**: on by default. Story keys and the Chrysler elevator keys leave the bag but
  still count for the story. Browse them with the **Key Items** entry that appears in Aya's main
  menu. Turning the pocket off puts them back in the bag as space allows.
- **Bag sort**: Manual or Auto, saved with your game. Auto keeps the game's own sort order. Moving
  an item by hand switches back to Manual. Square in the Use Item list opens sorting.
- **Quick Send** is off by default. In storage and reward menus, **Send >** or **Send <** moves one item to the opposite pane. In storage, double arrows send the whole stack if it fits. **Move** lets you pick a slot.
- **Inventory tips**: on by default. The Items row and empty bag slots show the Square sorting
  shortcut and whether Auto sort is active. The first bag visit in a session explains both.

### Minimap

Open **F1 → PE Enhancements → Map → Minimap** or **Map** in Aya's **SYS** menu. Both controls toggle the same overlay, which is on by default. The map appears in the Chinatown sewers and the Chrysler Building. Discovery continues with the overlay off, and each save slot keeps its own exploration progress.

- **Chinatown sewers** reveal individual tunnel sections as you cross them and highlight Aya's current section. Saves from the earlier room-only minimap retain their room discoveries and fill in individual tunnels on return visits.
- **Chrysler Building** maps the layout loaded for the current EX Game floor. Discoveries are tracked floor by floor. Aya's current tile has a yellow border. Discovered stairs are green, elevators blue, storerooms purple, and boss rooms red. The [fully revealed Chrysler atlas](chrysler-minimap-atlas.html) shows floor layouts and connections.

### Optional assists

Open **F1 → PE Enhancements → QoL**. All three switches start off.

- **Hidden Item Sparkles** shows a small glint when Aya approaches a supported concealed pickup. The glint follows the pickup's story requirements and disappears after collection.
- **Secret Entrance Shine** uses a separate glint for supported concealed passages. Both glint settings apply during free exploration in supported non-Japanese builds.
- **Maeda's Good Luck Charms** gives each charm a passive effect while Aya carries it in her bag or Key Items pocket. The item help text shows the active effect.

| Charm | Effect while carried |
| --- | --- |
| Special Good Luck Charm (Hamaya) | Reduces Parasite Energy costs by 10%, subject to rounding. |
| Helpful Good Luck Charm (Mayoke) | Shortens the duration of poison, confusion, darkness, slow, and movement lock. |
| Good Luck Charm (Narita) | Adds 5% to battle EXP, rounded up. |

## Rebalance

Manage mods name: **PE Enhancements: rebalance**.

- **Combat → Mod effects**: how gun and armor effects behave in battle. **Rules** is Rebalanced by
  default. Vanilla is the original game, and changing any value below it makes it Custom. The
  effects covered include Heat/Frost, Rate of Fire, gun progression bonuses, Attack All crowd
  damage, status chances, Critical Up, Quickdraw and armor tradeoffs.
- **Combat → Parasite Energy**: Heal amounts and power costs. **Rules** is Rebalanced by default.
  - **Heal 1, 2, and 3** restore 15%, 30%, and 65% of maximum HP, with minimums of 30, 60, and
    280 HP respectively. **Detox** costs 60 PE and **Scan** costs 30 PE.
  - **Scan: weak & strong** adds an on-screen summary of weaknesses and resistances.
  - **Half-bar turns** is on by default. Items, quick PE powers and weapon changes need only half
    the turn bar, and a gauge mark shows when that is ready. Attacks and the other powers still
    need a full bar. Changing armor and escaping on half a bar are off by default.
    At half a bar, powers outside the quick list are dimmed. Backing out before committing an
    action restores the gauge. Choose **Vanilla** under **Rules** to turn off half-bar actions.
  - **Quick powers** chooses which powers count as quick. By default these are Heal 1, Heal 2,
    Detox, Medic, Scan, Slow and Confuse.
  - **Panacea** is on by default.
- **Combat → Combine items**: two of the same Medicine 1/2/3 become the next tier. Medicine 4 and
  Full Cure become Panacea, which restores 400 HP and cures ailments. Choose a recipe and confirm
  **Combine** outside battle. **Combine in item menu**, on by default, adds the shortcut when
  Aya carries both ingredients. Combining needs **Junk economy**.
- **Weapon power (DPS)**: on by default. Shows estimated sustained firearm damage per second in item help.
- [Combat settings reference](combat.md) lists the weapon and armor values for each preset.

## Stacked items

Manage mods name: **PE Enhancements: stacked items**.

**Inventory → Stacked items** is on by default. You can hold up to 99 of a consumable in one bag
or storage slot. **Stacked copies** counts the items above the first copy in each stack. Turning
stacking off unstacks items as space allows.

## Combat styles

Manage mods name: **PE Enhancements: combat styles**.

Choose a [combat style](combat.md#combat-styles) through **F1 → PE Enhancements → Combat styles**.
The New Game prompt offers the same styles. Change your choice outside battle to use it in the next encounter.

## Bestiary

Manage mods name: **PE Enhancements: collection**.

The Bestiary is a record of 75 creatures, kept across every game in `pe_collection.ini`. Open it
from **Bestiary** in Aya's main menu, which appears once you have met a creature, or from
**F1 → PE Enhancements → Collection → Bestiary**.
- **Basics**: revealed by the first kill.
- **Weaknesses**: revealed by casting Scan on the creature, or after 5 kills. For a boss, beating
  it.
- **Loot**: revealed after 15 kills. For a boss, only by buying it.
- **Kill progress popups** are on by default. Defeating an enemy shows the updated kill count and the next unlock threshold. The count turns gold when you reach it.
- **Buy next tier**: any tier can be bought with Junk, which needs Junk economy.
- **Area** and **Show** filter the list by location, creatures you have met, or incomplete entries.
  Revealed entries show stats and kills, elemental strengths and weaknesses, and drop and steal odds.

In the menu, Cross buys, Select shows the next form and L1/R1 change the area (in full screen,
to the next area with a creature to show). In the box, L2/R2 scroll the creature's details.

- **Looking at a model** works the same here and in the [Wardrobe](#wardrobe):

  | Button | Does |
  |---|---|
  | Left / Right | turn the model while held |
  | L2 / R2 | the previous or next animation ("Animation 3 / 8" in the title bar); in the Bestiary, in full screen |
  | Square | pause |
  | Start | face front again |
  | Triangle | full screen; Triangle, Cross or Circle go back |

  The title bar's help pages list the buttons that work on the screen. In full screen, Up / Down
  still browse and the title bar names what is on show.

The [Mitochondrial Mutation](combat.md#mitochondrial-mutation) mod adds a **Mutations** category for enemy traits and active casts.

## Wardrobe

Manage mods name: **PE Enhancements: wardrobe**.

The Wardrobe lets Aya wear other outfits. Unlocks are kept across every game in `pe_wardrobe.ini`.
- **Buying**: buy outfits once with Junk under **F1 → PE Enhancements → Collection → Wardrobe**,
  or in Wayne's Workshop.
- **Wearing**: once you own one, **Wardrobe** appears in Aya's main menu. Character
  costumes change in place; Aya's own outfits can reload the room.
- **Group** and **Costume** browse the collection. **Wear Aya's own** returns to her current story outfit.
- **In the Wardrobe menu**, L1/R1 change the group, Cross wears the outfit when the menu closes and
  Select switches between **Outfits** and **Weapons**; each keeps its own place. The model is
  looked at as in the [Bestiary](#bestiary): turn, animations (Aya's 16 moves; a costume not built
  yet shows its character's own), pause, front view, full screen.
- **Instant swap** is on by default: character costumes change in place. Turn it off to reload the room
  instead. Aya's own outfits can still reload it.
- **Costume unlock rules** controls which installed outfits require a purchase. See
  [the economy guide](economy.md#economy-junk) for how this affects ownership.
- **Outfits**: the evening dress and T-shirt use the game's own data, so they are always offered.
- **PE1 character skins** are sourced from your mounted Parasite Eve discs. Wardrobe can preview supported characters directly from disc and build missing skins as needed, storing them under `pe_skins/<character>/` in your preferences folder. If a skin fails to build, check **Result** and mount the disc it requests. Use **Rebuild selected skin** to retry one character or **Build all PE1 skins** to extract available characters ahead of time.
- **Preview quality** defaults to **Auto (match game)**. Choose **1x CPU (low)**, **2x max**, or **4x max** to control preview rendering.
- **Character packs**: these are zip files or folders with a `pack.json`, placed in `packs/` in
  your preferences folder. They are read when the game starts. The **Packs** page shows each pack
  and why one was refused.

## Debug and tuning

The **F1 → PE Enhancements → Debug** pages are for testing or deliberately changing the balance.
They can change your current save or collection progress.

| Page | What it contains |
| --- | --- |
| **Debug** | Fill bag stacks and inspect the measured DPS turn clock. |
| **Loot tuning** | Set or grant Junk, adjust empty-steal payout, and change Enhanced battle income, reward guarantees, prices, and Tool purchase scaling. |
| **Mod Catalog** | Unlock or clear the catalog, give test gear, and change effect prices and rebuild markup. |
| **Collection** | Grant Junk for purchases, add kills, unlock or reset Bestiary entries and their NEW marks, and unlock, lock, or reset Wardrobe costumes. |
