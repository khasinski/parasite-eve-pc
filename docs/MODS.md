# Mod directory

Mod-enabled downloads include built-in mods. Use the **F1** panel to turn them on and change their
settings. This directory also links to guides for optional packs and custom builds.

To write your own mod, see the [developer guide](../mods/README.md) instead.

## Why the `mods` folder is empty

The `mods` folder in the Windows download holds only `README.md`, which is the developer guide.
The game never loads anything from that folder. The mods are part of `parasite-eve-pc.exe`, so
there is nothing to copy there.

Anything you add yourself goes in your **preferences folder**. That is the folder holding
`parasite-eve.toml`: `%APPDATA%\Parasite Eve` on Windows,
`~/Library/Application Support/Parasite Eve` on macOS, and `~/.config/parasite-eve` on Linux. In
portable mode it is the `userdata` folder beside the game. The game creates these items there:

| Item | What it is |
|---|---|
| `pe_mods.ini` | Your F1 settings. Saved when you close the panel. |
| `pe_mods.log` | Mod messages, such as mistakes found in your own phone calls. |
| `mods/upscale/` | The HD background pack. Use **Escape → Mods → Background pack** rather than copying files here. |
| `pe_calls/` | Phone Calls text files, which you can edit (see [Phone Calls](PHONE_CALLS.md)). |
| `pe_skins/`, `packs/` | Wardrobe character skins and character packs (see [Wardrobe](pe-enhancements/README.md#wardrobe)). |
| `lang/` | Language packs added with **F1 → Language → Add a translation**. |
| `quicksave_<slot>.pec` | Quick save slots. The Japanese release uses `quicksave_jp_<slot>.pec`. |
| `pe_collection.ini`, `pe_wardrobe.ini` | Bestiary and Wardrobe unlocks, kept across every game. |

Downloaded HD background packs use paths relative to `mods/upscale`, so moving or renaming
the portable game folder keeps the existing pack. Older absolute paths are migrated
automatically when the matching pack is present in that folder; no download is needed.

Language packs can also go in the `lang` folder beside the game.

## Using a manually downloaded HD background pack

On desktop, extract the ZIP to a folder you want to keep. Find the extracted
folder containing `manifest.json`. Point `PE_HD_BACKGROUNDS` at that folder
and launch the game from the same terminal. For example, if the manifest is
in a folder named `PE-HD` under Downloads:

**Windows PowerShell**, from the folder containing the game:

```powershell
$env:PE_HD_BACKGROUNDS = "$HOME/Downloads/PE-HD"
.\parasite-eve-pc.exe
```

**macOS or Linux**, from the folder containing the executable:

```sh
PE_HD_BACKGROUNDS="$HOME/Downloads/PE-HD" ./parasite-eve-pc
```

Open **Escape → Mods → Background pack** and look for **Local preview**.
Choose an internal resolution of **2×** or higher under **Graphics**.
Use the same launch command each time you want to use the extracted pack.
The in-game downloader manages its own version and integrity checks.

## Turning mods on

1. Press **F1** and open **Manage mods**.
2. Turn on **All mods**. It is off by default.
3. Restart the game.

While **All mods** is off, no mod runs and the game plays as the original. The exceptions are
**Language packs**, **Font** and **HD menu**: what you picked there still applies.

Under **All mods** there is one switch for each mod, and every one is on by default. A mod turned
off doesn't start, and neither do the mods that need it. Changes in Manage mods apply the next time
the game starts. Most other F1 settings apply straight away.

On Windows, Linux and macOS, **Allow native mods** is also on this page. It is off by default.
When it's on, the game also loads mods that come as programs (`.dll`, `.so` or `.dylib` files in the
`mods` folder). Those can do anything on your computer, so turn it on only for mods you trust. See
[native plugins](NATIVE_PLUGINS.md).

### Install and update mods

On desktop builds with mod downloads enabled, open **F1 → Manage mods → Install & update**.
PE starts with no source selected and remembers the last URL you chose.

1. Copy a GitHub repository URL or a direct HTTPS link to a ZIP or .pemod file.
   Choose **Paste mod URL** to check it. For a GitHub repository, PE looks at the latest
   release and prefers a ZIP ending in -windows.zip, -macos.zip, -linux.zip or -linux-arm64.zip
   for your platform. If several packages match, paste the exact download link.
2. Compare **Installed** and **Available**. GitHub repositories show release tags. Direct links
   show the first 16 characters of the SHA-256 checksum. Use **Check for updates** to refresh.
   **Check at startup** is off by default.
3. Choose **Install / Update** and confirm. PE compares the download with SHA256SUMS
   in the release or beside the linked file. This shows that the download is intact, not who made
   the mod or what it does, so only install mods you trust. PE asks before enabling mods.
4. Restart PE to apply the changes. An update also removes files the new release no longer has,
   unless another installed mod uses them. To remove a mod installed through this menu, select its
   source, choose **Uninstall mod**, confirm and restart. PE removes the recorded files, except
   those another installed mod uses.

PE refuses a mod with native code (`.dll`, `.so` or `.dylib` files). Copy those into the `mods` folder
by hand. It also refuses a mod if one of its files is already in `mods` and didn't come from that mod.

Some rows are marked "press twice", such as **Buy** and **Dismantle**. The first press asks, the
second press does it. Rows on **F1 → PE Enhancements → Debug** are tuning and test tools. They
change the balance and are not needed for normal play.

## Gameplay

- Open **F1 → PE Enhancements** in a mod-enabled build for movement, combat, inventory, the Junk economy, shops, and collection features. The guide covers menu paths and defaults for the minimap, exploration assists, EX combat, and more. [PE Enhancements player guide](pe-enhancements/README.md)

## Visuals and language

- [HD backgrounds](HD_BACKGROUNDS.md). Download and manage the optional background pack through **Escape → Mods → Background pack**.
- **Fonts.** Use **F1 → Font** on desktop mod builds to choose a shipped font or keep Original, the default.

### Language packs

Manage mods name: **Language packs**. Page: **F1 → Language**.

This mod runs even while **All mods** is off. The game ships with no translations, only the
original English text.
- **Adding a pack**: put a `.pelang` file in the `lang` folder beside the game, or use **Add a
  translation**, which checks the file and copies it into your preferences folder.
- **First start**: the first start that finds packs asks which language to use.
- **Changing language**: choose it under **Language**, then restart.

Text missing from a pack is shown in English. See [Translating](TRANSLATING.md) to make a pack.

## Extra content

- [Phone Calls](PHONE_CALLS.md). Built in. Open **F1 → Phone Calls** to configure optional conversations after saves or to write your own calls.

### Enemy import (Fights)

Manage mods name: **Enemy import**. Page: **F1 → PE Enhancements → Debug → Fights**. Off until you turn it on.

**Area** and **Fight** pick one of the game's own random battles (Day 1 sewer to Day 4 hospital).
**Start fight** takes Aya to that room after the panel closes and the battle starts there. After a
win or running away she comes back to where she stood, with the story as it was; rewards are kept.
Losing is the game's normal Game Over. **Last fight** shows how the last one ended.

**Imported enemy** adds an enemy you made from another game with the enemy importer tool (folders
in `pe_enemies` beside the settings), or **None**. It joins the fight as an extra enemy with its own
model, texture, moves and fight behaviour: it walks up to Aya, attacks when its time bar is full,
flinches when shot and falls when beaten, giving its own EXP. **How many** adds 1 to 3 of it.
**Room's enemies** chooses whether the room's own foes **Fight too** or are **Sent away**.
**Imported status** shows how the last one did. Packs are built on your own PC from your own game
files and are for your own use only. A mod can give an imported enemy the fight it had in its own
game (`enemy_control`, see `MOD_API.md`).

To make one in the game: turn on **Enemy import**, add your Resident Evil 3 PC folder (the one with
`rofs1.dat`) under **F1 → Import**, and Nemesis is built by himself, with his own moves and sounds.
Every other monster from a game you've imported (Resident Evil 1, 2 or 3) shows in Import's list
with **Build as an enemy** too. Its moves are picked for it from how they look (standing still,
walking, being hit, falling down, reaching out), and its size, HP and strength from how big it is.
The picks are saved in its folder as `profile.json`: change a move number there (moves count from 0)
and press **Build as an enemy** again to use your change.

## Tools and cheats

### Quick save

Manage mods name: **Quick save**. Page: **F1 → Quick save**.

There are ten slots, 0 to 9.
- With **Hotkeys** on (the default), **F10** saves to the current slot, **F11** loads it and
  **F12** picks the next slot.
- The page also has **Save** and **Load** buttons and shows whether the slot is used.
- Quick load also works from the title screen. Loading restarts the saved room. Quick save and quick load wait for room transfers to finish. A save captures the same game progress as a memory card save.
- Quick save is refused during a battle: a save holds the room, not the fight, and loading it could skip a story fight.
- Older `quicksave_<slot>.mcd` files still load.

### Cheats

Manage mods name: **Cheats**. Page: **F1 → Cheats**.

The page has **God mode**, **Infinite ammo and PE**, **Win this battle**, **Learn all PE powers**
and **Restore PE powers**. Every cheat is off until you choose it. While they are off, the mod
changes nothing in the game.

### HD menu

Manage mods name: **HD menu**. Page: **F1 → HD menu**. Works with **All mods** off; desktop only.

**Letters and icons** draws the Triangle menu and the name entry in high resolution:

- **Original** (default): the game's own pixels.
- **Smooth**: the game's own letters, icons and portraits with smooth edges.
- **Redrawn**: the same icons, with the text and the stat labels written anew in the port's built-in font. Text it doesn't recognize (another font from **F1 → Font**, a language pack) is smoothed instead.

Everything is made while the game runs, from the pictures on your disc; no artwork comes with the mod. It needs an internal resolution of 2x or more. The HP and PE display outside the menu stays as it is.

### Warp

Manage mods name: **Warp**. Page: **F1 → Warp**.

**Warp to** picks one of 41 story checkpoints, from Day 1 at Carnegie Hall to the finale. **Warp**
jumps there after the panel closes, in the field. It never warps during a battle, an event, a room
change or a movie.

Warping sets the story to that point, so keep a normal save if you want to go back.

## Optional builds

Custom builds can include additional mods with `PE_EXTRA_MODS`. The [developer guide](../mods/README.md) covers build options.

- **Challenges** adds a **New Game** picker and an **F1 → Challenges** menu for restrictions such as Club only, No Parasite Energy, and Hardcore. Build with `-DPE_EXTRA_MODS=pe_challenges`. [Challenge rules and presets](../mods/README.md#challenges-pe_challenges)
- **BP Overhaul** adds optional ways to spend Bonus Points on Resistance, Fortitude, and PE Mastery, plus a reset service and EX carryover. Build with `-DPE_EXTRA_MODS=pe_bp`. [BP Overhaul preview](../mods/pe_bp/README.md)
