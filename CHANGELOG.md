# Changelog

## 0.19.1-beta

- Quick save works with stacked items on Android, and where the game is started from a folder it can't write to. It said the game can't be saved right now.
- Saves from 0.18 where Aya lost stat points at level 99, or stopped at level 97 or 98 although she had the EXP for 99, are put right when you load them. Save once to keep it.
- Randomizer: the officer outside Carnegie Hall gives his random item once. He handed it out ten times, as he does with his ammo in the normal game.
- Better AI: Parrots on Day 1 land somewhere new after each swoop instead of going back to the same spot. The menu now says that Better AI mainly affects groups.
- The F1 menu holds twice as many rows, so the last options no longer go missing when several mods, such as RE-Play, add their own.

## 0.19-beta

- The Bestiary's and Wardrobe's 3D model no longer blinks after turning it by hand, or disappears while paused, with Picture detail at 2x or higher.
- Widescreen: the 3D model in the Wardrobe, Bestiary and workshops keeps its shape and stays inside its frame.
- Long questions, such as buying an outfit with a long name, go on two lines, and long names in the Bestiary end in "..." instead of being cut off.
- Saving works again with stacked items when the save folder is on a drive without hard links, such as exFAT or FAT.
- Names with a note in brackets, such as "Police officer (light uniform)", read "Police officer, light uniform" in the menus: the North American font has no brackets.
- Quick save is refused during a battle. Loading such a save could skip a story fight, as with Eve on the opera stage.
- The plates behind the icons stay visible in the menu when the bag is full.
- Fixed the game closing without a word during the ending when the credits music could not be read from Disc 2 (an incomplete image, or a drive that stopped answering). The credits now play on in silence and the Clear Data save is offered as usual.
- When the game has to stop because a disc image can't be read, it now says so and keeps that run's log as `logs/error-<date>.txt`.
- **Escape > Graphics > Pause in background** (on by default) can be turned off to keep the game and its sound running while you use another window.
- Randomizer: your other mods now run beside it, so costumes, languages, shops, stacked items and the rest stay on in a randomized game. **Randomize new games** reaches the next New Game without a restart.
- Optional **HD menu** (off by default): **F1 → HD menu** draws the Triangle menu's letters, icons and portraits in high resolution, smoothed or with the text redrawn. It is made from your disc's own pictures while the game runs. Needs an internal resolution of 2x or more.
- **F1 → Manage mods → Install & update** (desktop) installs, updates and removes mods from a GitHub page or a direct link you paste. Mods with native code still have to be copied by hand.
- Fewer wrong pixels on small one-colour details, such as Aya's hand, above 1x with geometry correction on.
- For mod authors: a hook on the menu's draw list.

## 0.18.1-beta

- Fixed Wayne's storage: weapons, armor and items can be moved in and out again. In 0.18 every transfer was refused.
- Fixed Aya dropping from level 99 to 98 in 0.18 when she had between 995,158 and 999,998 EXP.
- Full HP with an "HP max up" armor stays full when a save or quick save is loaded right after starting the game.
- Optional **Movement / Fast-forward scenes** (off by default): holding the skip dialogue button also speeds up the scene around the dialogue. A label shows while it runs.
- Portable mode keeps disc paths relative to the game folder, so the folder can be moved with its discs.
- Android: saves from the Japanese release can be imported and exported.
- Import add-ons scan discs in about half the time.
- For mod authors: HD pictures for models in texture memory, a hook to hide the game's shot for a weapon the mod draws, a shared import service, and two-handed imported guns only on long guns.
- Randomizer: a run keeps its items and enemies when a later version changes what its seed gives. For a run from 0.17.3 or 0.18, load it in this version and save once.
- Randomizer: **F1 → Randomizer** has a tracker for the game being played: which keys it has found and where, and how many items were taken in each place. It never tells where an unfound key is, and also works in games already begun.
- Randomizer: **F1 → Randomizer → Hints** helps when you're stuck. The first hint for a key tells its day and place, the second its exact spot and whether it's in the room you're in.
- Randomizer: a nine-digit **Share code** in F1 holds the seed and the enemy setting. Send it to a friend with the same version to play the same run; a mistyped code is refused.
- Randomizer: **Randomize enemies** now shuffles nearly every ordinary enemy, with Blackbirds, the Museum's Dinosaurs, Spawn and the Giant Slime among the new ones. Bosses stay where they are. Runs already started keep the enemies they had.
- Randomizer: finishing a randomized game shows its seed, play time, keys and items found, hints used and share code after the credits.

## 0.18-beta

- Tune-Up counts every stacked Tool and Super Tool, visible field weapons stay in Aya's hands through conversations, menus and room changes, and **All** on the rewards screen no longer leaves Junk behind.
- Costumes, swapped enemies and imported enemies share one texture memory: this fixes scrambled rooms with imported enemies and missing textures after a scene ends. Aya can hold her equipped long gun in the opera scene.
- The Mod Catalog can learn a mod when you move it with a Tool, and has a new option to work without the Junk economy.
- Optional Left / Right jumps of 10 floors in the Chrysler Building elevator. The minimap shows the floor, important places and nearby corridors.
- Added an optional restoration of cut NYPD precinct rooms with a shooting drill and an officer ranking (off by default).
- Added options to skip the intro and start at the title screen, and to keep the Android Settings button hidden while a controller is in use. The mouse cursor hides while you play with a controller.
- HD movies are read ahead on a separate thread. HD backgrounds shimmer less when the camera scrolls.
- Android: the game starts on phones whose graphics chip lacks optional Vulkan features.
- Import Final Fantasy VII and VIII characters from your own discs as costumes, and their weapons as looks for Aya's own weapon. Your own `.glb` model can be a costume too, and the costume builder has more controls. Discs are read when needed, with nothing unpacked.
- Import add-ons: a `.pemod` file in the `mods` folder brings readers for more games to F1 > Import. Add-ons run in a sandbox.
- Native mods for desktop: game mods built as `.dll`, `.so` or `.dylib` can be loaded from the `mods` folder. They run with your own rights and are not sandboxed, so this is off until you turn on **F1 > Manage mods > Allow native mods**. Only use mods you trust.
- Added the missing storeroom sparkles.
- Safer room, texture and table loading from the disc. An interrupted costume change is restored on the next start.

## 0.17.3-beta

- Fixed Tune-Up with stacked Tools and Super Tools: the counter no longer drops to zero and falls through to Super Tools. With Item Stacking on, **All** on the battle rewards screen folds drops onto existing stacks instead of stopping when the free slots run out.
- The Mod Catalog now allows upgrading, downgrading and removing the Bag +1/+2/+4 armor mods when the bag has room for the change.
- Visible field weapons keep Aya's two-handed carry stance while standing, after interacting, after closing the menu and after a room change. A new **Unarmed** mode hides the weapon on the field.
- Android: translations picked through the system file picker (`content://` documents) are imported and load after a restart.
- Saves imported from an older storage folder bring their mod companion files along, so they no longer show "Data is unreadable". Already imported saves are repaired on the next start.
- Updated PsyZ and SDL 3.4.20, including Metal fixes, extra texture banks and safer GPU readback.

## 0.17.2-beta

- Fixed overlapping nested menus and clipped EX option text in Wayne's Workshop.

- Fixed desktop save import, export and history using a different memory-card folder than gameplay. Saves stranded by 0.17/0.17.1 imports are recovered into empty slots automatically; occupied saves are kept intact.
- Fixed card-store path separators for Windows extended-length paths.
- Bestiary and Wardrobe previews can play every available model animation. Use L2/R2 to switch animations (Bestiary: in full screen), Square to pause, Start for front view, and Triangle for full screen.
- Unified preview controls and improved viewer stability, text fitting and validation of translated format strings.

## 0.17.1-beta

- Fixed the crash when buying Daniel in Wardrobe and corrected native costume generation for the North American and Japanese discs, including skeleton fitting, textures and room animations.
- Costume writes now stage all files, close each file once and restore the previous costume if replacement fails.
- Downloaded HD backgrounds remain available after moving or renaming a portable installation. Older absolute paths migrate automatically without downloading a duplicate pack.
- Wardrobe weapon previews show supported guns level with their grip down.

## 0.17-beta

- Fixed Acid Bullets freezing or crashing combat, including weapons combined with Tranquilizer and Burst Spray.
- New Chrysler Building saves retain the exact floor, shuffled layout and door selection across quick loads, restarts and game over. Quick loads from the title no longer leave the field locked. Older Chrysler checkpoints without floor data are refused instead of loading the wrong floor; use a regular save or make a new quick save while the correct floor is running.
- Phone Calls v2 adds story-aware call packs, conditions, pools, translations, a call log and optional rewards. Granted rewards remain once per playthrough even when the call history fills up.
- Added optional Better AI movement, attack coordination and weapon-aware tactics, plus Mitochondrial Mutation enemy traits and optional EX Mode Balance settings. Mutations default to EX playthroughs.
- Added discoverable minimaps for the Chinatown sewers and Chrysler Building, including a revealed-floor view and scripted boss/elevator connections.
- Added optional glints for verified hidden items and secret entrances, and optional passive effects for Maeda's Good Luck Charms.
- Wardrobe previews follow the game's graphics settings. Native PE1 outfits are prepared on demand instead of during startup; outfit, language and font support now use game adapters.
- Improved Android controller defaults, controller settings shortcuts and save export snapshots.
- Improved save/import safety and fixed EX Game reward scope, Wayne's archive-capacity checks, city-map widescreen jitter and stale effect callbacks.
- Expanded the PE Enhancements and Phone Calls player guides.

- Started from RecompLauncher, the game now keeps settings, saves, mods and logs in the launcher's `recompdata` folder. Existing users should copy their old preferences folder there before playing, including `memory-cards`, `quicksave_*.mcd` and `quicksave_*.pec`; older launcher backups also need copying by hand. The old folder is left intact. See the [storage and migration instructions](README.md).

## 0.16-beta

- Set a six-digit seed under **F1 → Randomizer** before starting a New Game to shuffle items and keys. Enemy randomization has its own toggle. Loading a save restores its seed and layout.
- EX Game now preserves the quantities of stacked items in storage when it resets the starting bag.
- The experimental Android ARM64 build can import both game discs into private app storage and transfer saves through the system file picker. See the [Android setup guide](android/README.md).

- Enable **Quick Send** under **PE Enhancements → Inventory** to transfer one item between panes or move a whole storage stack when it fits. Quick Send starts off.
- Bestiary progress can appear above a defeated enemy. The counter turns gold when the kill reaches the next unlock. Toggle it under **Collection → Bestiary**.
- Choose **Original** or **Enhanced** under **PE Enhancements → Combat → Combat preset** to apply settings across enabled combat mods. Adjusting those settings individually shows **Custom** when they differ from both presets.

## 0.15

- Added **Hold to skip dialogue** under Movement: hold Square, R1 or L1 to turn dialogue pages quickly. Questions still wait for your answer. Off by default.
- Added **Auto Medicine order** under Combat: the Auto Medicine armor effect can use the weakest medicine first instead of Full Recover.
- Added **Departure Mono** and **Plain Sans** to **F1 → Font**, beside Original and Pixel Sans.
- Fixed the warehouse Crab's bubbles and eye beams doing no damage to Aya.
- Fixed a save whose mods' data another build partly overwrote being refused as unreadable. It now loads, and only the lost mod records start over.
- An update to the optional HD background pack fixes the restaurant and hanging signs in Chinatown, which were drawn over the street with black dots along their edges. Update the pack through **Escape → Mods → Background pack**.
- Added more diagnostics to the opt-in debug controls and a headless test harness for automated gameplay checks.

## 0.14

- Fixed opened chest interiors shifting out of sync with the rest of the chest at 60 Hz.
- Added **Quick hand-in** under Economy: Wayne can count Junk in batches of 100. Turn it off for the original pace.
- Added opt-in headless debug controls for automated gameplay tests, save export, RNG and battle tracing.
- An update to the optional HD background pack fixes the open passage and landing upstairs at the NYPD. Update the pack through **Escape → Mods → Background pack**.

## 0.13

- Improved HD widescreen layer alignment and filtering. Adding side artwork no longer changes the scale of the original picture. Coverage still depends on the installed background pack.

- Added the **Japanese release**: select your own Japanese discs (SLPS-01230/01231) and the game plays as it does there, in Japanese with its own font, kana name entry and balance (its weapon, enemy and boss numbers come from the disc), Circle to confirm, and its own memory card files. Disc 1 and Disc 2 must come from the same release. Language packs are for the USA discs and stay off with the Japanese ones.
- Fixed **Always run** (`pe_qol`) making Aya walk while the action button (Cross / A) is held, which slowed her down whenever **Repeat interact** was used. Only the run button walks now, with the d-pad and the stick, and examining works while running. With the stick, holding the run button now also walks on diagonals, and with Always run off the stick is left exactly as the original reads it.

- Improved HD background layer edges and widescreen sampling, keeping the original 4:3 picture stable and preserving foreground depth. Newer background packs are offered only to clients that support their layer format.
- Reduced vertical camera jitter with widescreen and 60 Hz interpolation.
- Fixed missing or displaced parts of Aya's dress when Wardrobe animations use a different skeleton.
- Fixed dropped armor upgrades and stacked Tools / Mod Permits being counted incorrectly by economy mods.
- Added optional mouse controls, a VSync setting and an Original / Pixel Sans font choice.
- Expanded optional costume styles, challenge settings and the BP overhaul; improved Bestiary details and phone-call cancellation.
- Added the Translator desktop tool, with headless batch editing and automated checks that do not open windows.

## 0.12

- Added **language packs**: put a `.pelang` file in the new `lang` folder beside the game, or pick one with **F1 → Language → Add a translation**. The first start that finds a pack asks which language to use; to change it later, pick another under F1 → Language and restart. A pack can replace the game's text, letters and pictures with words, and works with All mods off. Releases contain no translations: packs made from fan translations (German, French, Spanish, Italian, Simplified Chinese) are shared separately.
- Widescreen: HD packs can now give the side art depth, so things like cars at the screen edge hide characters walking behind them, as they do in the 4:3 picture.
- Fixed a thin dark line where the widescreen side art meets the right edge of the 4:3 picture.
- Fixed critical hits and long-range grazes never happening: every gun hit landed as a normal hit with base damage, which also left the rebalance mod's **Critical** effect with nothing to do.
- Added a first-launch **setup wizard** (storage, discs, settings and mods), available again from **Escape → Discs**.
- **Quick save** and **quick load** now work at any moment of a running game, including battles, events and movies, and quick load also works from the title screen.
- Added optional controller shortcuts for the Settings menu (a two-button combo) and the Mods menu in **Escape → Controls**; both start unbound.
- Added CHD disc images (Disc 1 and Disc 2) next to CUE/BIN, read with libchdr.
- Added `--game <path>`: Disc 1 for this run, keeping a saved Disc 2. Releases include a `recomplauncher.json` for RecompLauncher.
- Added an optional **Phone Calls** mod (`pe_phone`): after saving at a phone, "Stay on the line?" plays a short call. Calls are plain text files players can edit or add to.
- Reworked the economy mods: rewards, Mod Catalog, shops and Wardrobe are separate mods, with Workshop, Requisition, Rebuild and Mod Permit screens from Wayne's menu, opt-in Economy playstyles, and mod data kept in a companion file beside each save (also carried by the save editor).
- Added the **Challenges** mod (`pe_challenges`) for custom builds: harder per-run rules such as No PE, Glass cannon and Hardcore. It is not in the default mod list.
- Fixed every **pe_qol** feature (Always run, speeds, key item pocket, repeat interact) silently turning off after loading a save made from a fresh New Game.
- Fixed Warner opening the item storage for equipment and the reverse.
- Wardrobe character skins keep Aya's own movement clearance, so wider NPC bodies no longer get stuck in narrow passages.
- Rebalance: Club 1 gets a +8 attack bonus, and weapons held as plain item ids now receive their bonuses.
- Fixed builds with GCC 14 and newer, and builds without the desktop download services.

## 0.11

- Improved model rendering, polygon edges, texture gradients and frame pacing across graphics backends.
- Fixed distorted Wardrobe skins during Aya’s long-dress scenes.
- Fixed several crashes involving missing animation poses and targets that have already disappeared.
- Fixed save errors leaving the save screen waiting, and cleaned up interrupted movie playback.
- Corrected Bestiary species and boss records.
- Added portable storage, clearer fast-forward controls, a refined Mods menu and optional held-button interaction retries.
- Improved HD background layer edges and pack compatibility checks. Background pack 0.2 provides reviewed artwork corrections.
- Parked experimental language packs and translation tools for further development.

## 0.10

- Added an optional **Screenshot** binding in **Escape → Controls** for keyboard and controller, opening an in-game modal with issue tags, a note field (with an on-screen controller keyboard), PNG + JSON metadata export (including exact background and widescreen IDs) and optional automatic webhook upload.
- Added an optional **Quick save** mod (`pe_quicksave`): ten save slots in the game's own card format. **F10** saves to the current slot, **F11** loads it, **F12** cycles the slot (also **F1 → Quick save**). Saves are kept beside the preferences as `quicksave_<slot>.mcd` and include every mod's records; loading restarts the saved room the way a loaded save does. Works in the free field, outside battles, movies and room changes.
- Added an optional **Cheats** mod (`pe_cheats`): **F1 → Cheats** — God mode, Infinite ammo and PE, Win this battle, and Learn all / Restore PE powers. Every cheat is off until chosen; while they are off the mod writes nothing to the game state.
- Added a **Hold / Toggle** mode for the speed-up button in **Escape → Controls**.
- Fixed the **Combine** item action and `F1` recipe shortcut when item stacking (`pe_stacks`) is enabled so stacked ingredients in a single slot can be combined and results merge onto existing stacks.
- Fixed Tool and Super Tool parameter transfers, Mod Catalog installs, Wayne's Mod Permits and Requisition purchases consuming or miscounting entire stacks when item stacking (`pe_stacks`) is enabled.
- Integrated open-source PS5 payload build support (`-DPE_PS5_GAME=ON`), native GPU presentation/upscaling options (`-DPE_PS5_GPU_NATIVE=ON`), state snapshots (`src/main/state/`), particle mesh augmentation and `pe_assists` mod support (contributed by @GUMMIBRI in #42).

## 0.9

- Keep the last working graphics resolution when a GPU allocation fails, and show the actual settings in the menu.
- Recreate Direct3D 12 window buffers safely when switching fullscreen or resizing the window.
- Added optional 60 Hz interpolated gameplay presentation, dynamic actor lighting and effect geometry PGXP in **Escape → Graphics**.
- Fixed 1px vertical seams on HD widescreen backgrounds and removed odd internal resolution multipliers (`3x`, `5x`, `7x`) that produced tile seam artifacts.
- Fixed widescreen background edge detection past black cutouts and straightened Aya's mirror line in the rehearsal room (`M319`).
- Fixed a battle crash when a delayed hit lands on an already released target.
- Memory cards: import saves copied beside the game after the first launch, and automatically open the active memory card in the save editor.
- Redesigned Mod Catalog with native Tune Up panels and independent scrolling, and upgraded the Wardrobe menu with a Bestiary-style browser and 3D previews.
- Added optional stacked consumables (`pe_stacks`) and story checkpoint Warp menu (`pe_warp`) mods.
- Added optional language pack support (`pe_lang`) with multilingual fonts, localization build tools and a Latin American Spanish interface pilot.

## 0.8

- Added optional HD backgrounds, including the title screen. Download or update them in **Escape → Mods**, with progress, cancellation and file verification. Failed updates keep the previous copy; installation and on/off apply immediately.
- Fixed HD installation and settings paths containing accented or non-Latin characters on Windows.
- Reduced the background pack to about 327 MB using high-quality WebP and lossless reference data. Original backgrounds remain available with the mod off.
- Added reviewed widescreen side artwork for the first two views; other scenes retain their existing framing.
- Fixed native pointer and callback errors affecting field effects, inventory menus and late-game effects.
- Hardened effect allocation failures and validated saved equipment slot counts.

- Handle effect allocation failures without leaving incomplete effects active.

- Improved inventory menu safety and corrected 64-bit game/SDK call signatures, including Windows crashes in Liberty Island effects.

- Fixed a Windows x64 crash while drawing the beacon effect in the NYPD boss fight.
- Added optional Junk economy, equipment dismantling/rebuilding and workshop services.
- Added optional Bestiary and Wardrobe menus.
- The save editor can inspect mod records and edit supported mod data while preserving unknown records.

## 0.7

- Fixed crashes when repeated or status-effect shots hit an enemy that has already been defeated.
- Improved Windows Direct3D 12 stability during demanding rendering, including high resolutions and fast-forward.
- Made GPU uploads, VRAM readback and device resets safer when an operation fails.
- Reset mod save data correctly when starting New Game, Tutorial or EX Game, while preserving data when an EX Game command is cancelled.
- Improved preservation of saved mod data and added optional combat and Parasite Energy rebalance settings, weapon DPS display and half-bar turns. Mods remain off by default.

## 0.6

- Added optional widescreen in **Escape → Graphics → Aspect ratio**, with centred menus and smoother camera movement. Narrow scenes and movies keep their original framing.
- Fixed a possible audio-related freeze during movie playback and transitions.
- Fixed movement mods interfering with scripted movement and battle positioning.
- Added local crash reports with information to help investigate problems.
- Fixed save editor equipment icons, weapon types and inventory capacity; added disc-based item data and safer validation.
- Added the optional key-item pocket and remembered inventory sorting.

- Keep memory cards in the user data directory on every desktop platform; import old cards without deleting or overwriting saves.
- Reset speed hold when a controller disconnects and handle keyboard and controller holds independently.
- Preserve mod settings if writing the settings file fails.

- Show keyboard bindings using the active keyboard layout.
- Keep smooth color gradients when dithering is disabled.

- Preserve the previous save if writing a new save fails.
- Reject malformed inventory data when loading and prevent invalid equipment from crashing sorting.
- Check room task data before resolving its offsets into native pointers.

## 0.5

- Added analog movement with a configurable field walk/run threshold in Controls settings.
- Added a configurable 2x–4x speed hold.
- Added the optional F1 Mods menu with movement, encounter and inventory conveniences. Mods are off by default.

## 0.4

- Press Start during a story movie to pause it and choose whether to skip. Skipping also stops music started for that movie.
- Added optional 4x SSAA antialiasing and bilinear filtering for model textures in Graphics settings. Both are off by default.
- Fixed text and image shimmering when the game switches framebuffers, at all internal resolutions.
- Fixed geometry correction and model filtering having no visible effect during gameplay.

## 0.3-alpha

- Moved the settings menu (`Esc`) to an in-window overlay rendered directly over the main game window instead of opening a separate window.
- Added 3D Geometry Correction (`PGXP`) for higher internal resolutions (`2x`–`8x`), eliminating PS1 vertex snapping and polygon wobbling while preserving seamless animated character models without jitter or seams.
- Fixed 2D sprite UV sampling at higher internal resolutions (`2x`–`8x`) so small menu fonts, save/load screen digits (`Level`, `HP`, `Time`), and HUD elements render cleanly without texel artifacts.

## 0.2-alpha

- Fixed streamed effects selecting the wrong instrument samples.
- Fixed the sound of music, footsteps, gunfire and other effects: corrected PS1 sample interpolation and the timing of sound playback.
- Restored the PS1 reverb filter for more faithful ambience and instrument sound.
- Fixed sound envelopes, pitch modulation, noise and mixing at high volumes.
- Fixed a menu selection bug.

## 0.1-alpha

- First public desktop release for macOS, Linux and Windows.
- Disc image selection, automatic disc switching, graphics, sound and control settings.
- Save editor included with the Mac download and available separately for Windows and Linux ARM64.
