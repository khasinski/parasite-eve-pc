# Mod API reference

This is the starting point for writing a mod. It covers the API version `PE_MOD_API_VERSION` 1 and
lists what each part does and where it's declared. The headers stay the authority on exact
behaviour.

For more detail, see:

- [`mods/README.md`](../mods/README.md): conventions, the mods themselves and how they fit together.
- [`mods/host/EXTENSION_APIS.md`](../mods/host/EXTENSION_APIS.md): custom equipment, shops, payouts,
  purchases and the companion file format.

Mods are compiled into the game with `-DPE_MODS=ON`. On desktops, a mod can also come as a
[native plugin](NATIVE_PLUGINS.md), which the game loads only when the player allows it. A mod is
trusted native code either way, so these rules are a cooperation contract, not a sandbox.

## Headers

| Header | Covers |
| --- | --- |
| `include/pe_hooks.h` | Game hooks and their context structs |
| `mods/host/pe_mod_host.h` | `PeMod`, hooks, services, events, files, logs, toasts |
| `mods/host/pe_plugin.h` | Native plugins: `PeHostApi`, the table a plugin calls the game through |
| `mods/host/pe_mod_menu.h` | Rows and pages in the F1 Mods panel |
| `mods/host/pe_pages.h` | Shared PE Enhancements page paths |
| `mods/host/pe_game.h` | Shared game facts such as `pe_free_field()` |
| `mods/host/pe_scene.h` | Whether a scripted scene plays or waits for the player, and the open dialogue boxes |
| `mods/host/pe_speed.h` | Asking for the game to run faster for a while |
| `mods/host/pe_save.h` | Per-save records in the card's free tail |
| `mods/host/pe_extension_store.h` | Companion file sections |
| `mods/host/pe_registry.h` | Definitions shared between mods |
| `mods/host/pe_services.h` | Service tables: Junk, Bestiary, costumes and others |
| `mods/host/pe_shared_services.h` | The service tables any host may offer to shared code: assets, audio, enemy builds (included by `pe_services.h`) |
| `mods/host/pe_content_api.h`, `pe_inventory_api.h`, `pe_shop_api.h` | Custom equipment, effects, Catalog entries and shops |
| `mods/host/pe_economy_policy.h` | Payout modifiers, observers and Economy presets |

## A minimal mod

Create `mods/<folder>/` with a `.c` file that defines `const PeMod pe_mod_<folder>`, then add the
folder name to `PE_MOD_LIST` in `mods/CMakeLists.txt`.

```c
#include "pe_mod_host.h"
#include "pe_mod_menu.h"

#define MOD_ID "my_mod"

static int s_enabled = 1;

static int on_scene_start(void *ctx, void *user) {
    (void)ctx;
    (void)user;
    if (s_enabled) pe_mod_log(MOD_ID, "a scene started");
    return 0;
}

static int my_init(void) {
    if (pe_hook_add(PE_HOOK_SCENE_START, on_scene_start, NULL, PE_PRIORITY_NORMAL, MOD_ID) < 0)
        return -1;
    pe_menu_begin("My Mod");
    pe_menu_register_toggle(0, "Log scenes", "Write a line to pe_mods.log per scene.", &s_enabled, NULL);
    pe_menu_begin(0);
    return 0;
}

const PeMod pe_mod_my_mod = {MOD_ID, "My Mod", "0.1", NULL, my_init, NULL};
```

`mods/pe_hello/pe_hello.c` is a fuller example, with a service, an event and live rows.

### `PeMod`

| Field | Meaning |
| --- | --- |
| `id` | Short and unique. It's also your registry namespace. |
| `name`, `version` | Shown in the Mods panel. |
| `requires` | NULL-terminated mod IDs to start first, or `NULL`. |
| `init` | Registers everything. A non-zero return leaves the mod off. |
| `shutdown` | Optional. |

Every mod's `init` runs, so its F1 pages exist even when the mod is off. If a mod is off in Manage
mods, is under All mods off, or needs an inactive mod, the host skips its handlers, ticks, services
and main-menu rows. Check with `pe_mod_active()`.

## Hooks

```c
typedef int (*PeHookFn)(void *ctx, void *user);
int pe_hook_add(int id, PeHookFn fn, void *user, int priority, const char *mod_id);
```

- `PeHookId` in `pe_hooks.h` lists every hook and its context type.
- Handlers run in priority order, lowest first: `PE_PRIORITY_EARLY`, `NORMAL`, `LATE`. A handler
  that changes a value sees the previous handler's result.
- Return 0 normally. Only hooks documented as replaceable act on a non-zero result, which makes the
  game skip its own code.
- Every handler runs, even after one returned non-zero. A handler that replaces something which must
  not be replaced twice (a weapon drawn by two mods) returns `PE_HANDLED_STOP`: handled, and the
  handlers after it don't run.
- Context pointers are valid only during the call. Don't keep them.
- Registering a hook while one is dispatching is refused with -1. So are recursion into the same
  event and nesting beyond eight dispatches.

Upstream game files only get single-line `PE_HOOK` calls, which compile to nothing without
`PE_MODS`. Add a new hook only where a mod needs one.

### Hooks for game mods

A few hooks are for a mod that plays another game inside PE, or that changes how the game's own systems
behave. None is tied to one game:

| Hook | When | A handler may |
| --- | --- | --- |
| `PE_HOOK_TITLE_UI` | The title screen: before the opening movie, before the menu reads the pad, after it draws | Skip the movie, take the input, draw over the screen |
| `PE_HOOK_TITLE_FRAME` | Each title frame | Ask for a `PeTitleRequest`: Continue, start an imported game (a new game without its opening movie), or open the card's load screen for one |
| `PE_HOOK_SAVE_INVENTORY` | Just before and just after the game writes its card file (0, then 1) | Put its own inventory in place for the write, then take it back |
| `PE_HOOK_PLAYER_DEFEAT` | Aya fell and nothing revived her | Hold the defeat back a frame (a positive result) |
| `PE_HOOK_WEAPON_FIRED` | Aya's gun fired a live round | Read only |
| `PE_HOOK_VRAM_UPLOAD` | An image goes to texture memory by a path other than `Asset_LoadTimImage` | Read only: see what the game overwrites |
| `PE_HOOK_BP_PRICE` | A step on the Bonus Point screen | Change its price (100), or refuse it (0) |
| `PE_HOOK_AMMO_POOL` | The game picks a weapon's ammo pool | Pick another of the nine pool records |
| `PE_HOOK_WEAPON_SHOT` | A live round's flash and sound, then the effect on the enemies it hit, are about to be shown | Leave the effect or the sound out, for a weapon whose shot the mod draws itself |
| `PE_HOOK_MENU_DRAW` | The menu has put this frame's packets in the draw list | Follow the list and link packets of your own into it |

Two older hooks take more:

- `PE_HOOK_ENEMY_DAMAGE` has `spread`: up to two more enemies the hit carries, each with its own HP
  loss, applied before the aimed one's (a blast, a beam through a line of them).
- `PE_HOOK_EQUIPMENT_GUARD` is also asked with kind 3, before an equipped bag slot is swapped with
  the active list: a handler can keep a mod's weapon in place.

## Services and events

```c
int pe_service_publish(const char *name, int version, const void *api, const char *mod_id);
const void *pe_service_get(const char *name, int version);
int pe_event_id(const char *name);
int pe_event_emit(int id, void *ctx);
```

A service is a versioned table of functions. Always handle a `NULL` result and carry on without the
service. Put new service definitions in `pe_services.h`, so that no mod includes another mod's
headers.

| Service | Provider | Purpose |
| --- | --- | --- |
| `junk` | `pe_economy` | The Junk counter: read, spend, give, prices |
| `wallet` | `pe_economy` | Battle reward fields in the Junk record |
| `catalog` | `pe_catalog` | Armor effects unlocked in the Mod Catalog |
| `rebuild` | `pe_catalog` | Dismantled gear to buy back |
| `keys` | `pe_qol` | The key item pocket |
| `stacks` | `pe_stacks` | Stack counts, and stack-aware add and take |
| `wardrobe` | `pe_wardrobe` | Costumes that can be worn now |
| `costumes` | `pe_wardrobe` | Register costumes |
| `costume_rules` | `pe_economy` | Whether costumes must be owned before they're worn |
| `bestiary` | `pe_collection` | Register creatures, map enemies, unlock entries |

The host also publishes `content_registry`, `inventory_actions`, `equipment_effects`,
`catalog_entries`, `economy_shop`, `economy_policy`, `profile_transactions` and `equipment_guard`,
all described in `EXTENSION_APIS.md`.
`texture_memory` is the host's too: see [Model textures](#model-textures). So is `imported_saves`: see
[Imported games' saves](#imported-games-saves).
`main_menu_rows` (`mods/host/main_menu_rows_api.h`) leaves rows that mods add to Aya's menu, such as the Mod
Catalog's or Key Items', out of it while a mod plays something with no use for them. The mods behind the
rows keep working and no setting changes.

### Imported games' saves

A mod that plays another game keeps that game's progress in its own companion-file section, so the
game's saves are ordinary PE card saves. The host's `imported_saves` service
(`mods/host/pe_imported_saves.h`) lets the mod say which saves are its game's:

- `add_provider` takes a game id and a `describe` function. PE calls it for each save as it reads a
  card. It looks at the file, usually with the service's `peek` (`pe_extension_peek`) for the game's section, and returns the
  location text PE shows in that save's row, plus fields of the mod's own.
- `select` picks the game. Then `open_load` and `open_save` open PE's card dialog as that game's
  load or save dialog. On the title, return `PE_TITLE_LOAD_IMPORTED` from `PE_HOOK_TITLE_FRAME`
  instead. That dialog loads only the game's saves and won't write over PE's own.
- `dialog` and `set_art` are for a mod that draws the game's own save screen over the dialog.
  `dialog` gives where the cursor is, and `set_art` hides the dialog's own boxes.

### The PE1 kit

A mod built outside this repository can't call the game's functions by name. It gets them from six
host services, declared in `mods/host/pe_kit_pe1.h`, all at version `PE1_KIT_VERSION` (1):

| Service | Holds |
| --- | --- |
| `pe1.field` | The player and the actor list, the pads, the move lock, scrolling, the scene asked for and running, the game state, room script variables, field sounds, and muting the game's music |
| `pe1.render` | Drawing and transforming the game's models, the presented picture, the movie decoder's table, and the GPU calls (`DrawSync`, `LoadImage`, `StoreImage`, the video mode) |
| `pe1.ui` | Menu sounds, the text boxes and their glyphs, the choice cursor, the equip and skill screens, and card slots |
| `pe1.inventory` | Aya's state and bag, the ammo pools, the active list, slot limits, extra slots for gear that never counts, and the equipped weapon |
| `pe1.battle` | The saved battle state, the battle mode, target count and frame counter, and resetting enemies |
| `pe1.stats` | Aya's level tables |

Each field is the game's own function, or the address of the game's own variable, so the kit
copies nothing and adds no logic. The types are the game's: include the `include/pe1` headers for
them. Fields are only added at the end of a table; check `struct_size` before you use a later one.

PE's own helpers come the same way, from seven more services in `mods/host/pe_kit_host.h`, at version
`PE_HOST_KIT_VERSION` (1):

| Service | Holds |
| --- | --- |
| `pe.draw` | PE's drawing (`ui/pe_ui.h`): surfaces, rectangles, text, showing a picture, a HUD or a caption over the game, and its colours |
| `pe.hd` | HD versions of a mod's flat pictures (`pe_hd_pictures.h`): reading PNG, BMP and WebP, putting one on the GPU, and the command words that show a tile of it |
| `pe.game` | Aya's actor and stats, whether a game or a save is loaded, a battle or a free field is on, and the item table |
| `pe.model` | Loading the game's models and their size |
| `pe.extension` | A mod's sections in the save's companion store |
| `pe.menu` | The menu rows the plugin table lacks: live and dynamic choices, live numbers, and closing the panel |
| `pe.sdl` | The game's own SDL, for a plugin that calls SDL: `SDL_DYNAPI_entry`, which fills the plugin's SDL jump table (desktops only) |

Texture holds (`pe_tex_api.h`), the game's glyphs (`pe_gametext.h`) and byte reads
(`import/core/pe_bytes.h`) are header-only and need no table.
`texture_memory` is the host's too: see [Model textures](#model-textures). `pe_enemy_import` publishes
`enemy_control` and `enemy_battle`: see [Imported enemies' fights](#imported-enemies-fights).

Events let a mod announce something without knowing who listens. Existing events include
`bestiary.unlock`, `wardrobe.worn` and `play.log`.

### Model textures

The game fills the PS1's video memory, so a mod's model has no safe place for a texture there. The
renderer has extra texture banks beside it, and the `texture_memory` service shares them out. You
ask for room, get a place back, and point your model's faces at it. The service never hands out the
game's own video memory, so your texture and the game's can't overwrite each other.

`mods/host/pe_tex_api.h` has everything. A mod that gives a model its own 8-bit, 256x256 texture:

```c
#include "pe_tex_api.h"

static PeTexHold s_skin;                              /* all zeroes: holds nothing */

static int skin_ready(void) {
    if (pe_tex_held(&s_skin)) return 1;               /* still there */
    const PeTexRequest req = {
        .struct_size = sizeof req,
        .owner = MOD_ID, .tag = "skin",               /* for the log */
        .scope = PE_TEX_SCOPE_ROOM,
        .bpp = PE_TEX_8BPP, .tex_w = 128, .tex_h = 256,   /* width in halfwords: 2 texels each */
        .pixels = s_pixels, .clut_count = 1, .cluts = s_palette,
    };
    if (pe_tex_hold(&s_skin, &req)) return 1;
    pe_mod_log(MOD_ID, "no skin: %s", pe_tex_why_not());
    return 0;                                         /* draw the game's own */
}

/* For each face, once the texture is held: */
face->tpage = pe_tex_face_page(&s_skin.at, face->tpage, 0);   /* 1 for the next 64 halfwords, ... */
face->clut = pe_tex_face_clut(&s_skin.at, 0, 0);              /* palette row 0 */
```

- **The host takes it back for you**, at the end of its scope:

  | Scope | Released |
  | --- | --- |
  | `PE_TEX_SCOPE_BATTLE` | When the battle ends, or any of the below |
  | `PE_TEX_SCOPE_ROOM` | When the room ends, or the below. One made while a room loads belongs to that room |
  | `PE_TEX_SCOPE_SESSION` | When a save loads or a new game starts. The pixels stay until the old room ends, so its last frame still draws |

  Nothing is called when that happens. Ask `pe_tex_held` before you draw with it, and hold it again
  if it's gone. The new place may be another one, so point the faces at it again. `pe_tex_drop`
  gives it back early.
- **Always have a way out.** `pe_tex_hold` returns 0 when the banks are full or the build has none
  (PSP and PS5 today). Keep the game's own model or texture then. A refusal never disturbs a texture
  that another mod holds. `pe_mods.log` says what was refused, and who holds the room.
- **Size.** A texture is up to 1024 halfwords wide and 256 rows high, with up to 64 palettes. For one
  wider than a page (64 halfwords), pass each face's column to `pe_tex_face_page`. Textures that are
  only any use together go through `pe_tex_hold_all`: all of them, or none.
- **Small textures** can share a page with `PE_TEX_FLAG_ALLOW_SUBPAGE`. Add `at.u_offset` and
  `at.v_offset` to the model's texture coordinates.
- **HD.** `pe_tex_hd` gives part of a held texture a larger picture, for one of its palettes. It
  goes with the texture. Players see it when the internal resolution is above 1x; otherwise, or when
  it returns 0, the texture itself shows. Transparent texels stay transparent. A face has to lie
  wholly inside the part, so give each piece of the texture that has its own palette or picture a
  call of its own. `PE_TEX_HD_ANY_PALETTE` shows it whatever
  palette a face uses. A NULL picture lets go of them all. If `pe_tex_hd_count` drops below what you
  gave, give them again. For an imported model from the catalog, `pe_model_hd` (`pe_model_hd.h`)
  does all this with the pictures of whichever mod publishes `model_pictures`.
- **Models only.** Sprites and tiles can't read the extra banks.
- Call it from the main thread. The pixels are copied, so you can free yours after the call.

`PE_HOOK_SCENE_END` marks the end of a room, between its last frame and the next room's load.

### Imported enemies' fights

An imported enemy (Enemy import) fights by PE's own rules: it turns to Aya, walks up and attacks in
turn when its time bar is full. A mod that knows how the enemy fought in its own game can take over
with the `enemy_control` service (`mods/pe_enemy_import/pe_enemy_control.h`). List
`pe_enemy_import` in your mod's requires and add a controller in init:

- **`claim`** is asked as each imported enemy joins a battle, and again at each new form. Return 1
  to take it. Controllers are asked in the order they were added, and the first that says yes gets
  the enemy.
- **`think`** runs every battle frame while the enemy lives and the battle's time runs (and, after
  `think_after_aya`, on once Aya is down, for a finishing move). Its view
  has the enemy's clip and frame, place, facing, HP, the HP it lost since the last think, whether
  its time bar is full, and where Aya is and her HP. Return `PE_CONTROL_DONE` when you've acted, or
  `PE_CONTROL_OWN` to let PE's rules run that frame.
- **Actions**, during think only: `play` a clip, `set_frame`, `move` (the game's wall checks
  apply), `face`, `set_lift`, `bone_point` (where a body part reaches), `spend_turn`, `hold` her in
  front of it, `sound`, and `strike`. A strike lands through the game's enemy-hit path, for the
  game's damage or an exact HP loss, with an optional floor she's left at if she lives. It can end
  itself: `leave` (gone, unbeaten, no EXP: a part that goes with its body) or `defeat` (beaten now).
  `set_death` picks the clip its death plays, and works at any time, so a damage hook can choose it.
- **`release`** is called when the enemy dies, changes form, or the battle ends.

PE still advances the clip, plays its sounds, keeps the game's targets on the enemy, and runs its
death and next form.

A mod that brings its own fights (the enemies of a room it shows, one that comes in mid-fight) sets
who fights with `enemy_battle` (`mods/pe_enemy_import/pe_enemy_battle_api.h`):

- **Before the battle**, `begin_roster`, then `add` each enemy (up to 7, the game's enemy places):
  its pack, a slot number of the mod's own for it (0 to 31, such as its room's enemy slot), and
  where it starts beside Aya.
  `set_pace` gives a slot its own walking pace. The room's next battle has these enemies in place of
  the Fights page's pick. `add_clip` gives one's pack a move from the import store as a clip of its
  own, played in place (one it was busy at in its room). With no room battle, `start_here`, then `here_step` each field frame, runs
  the game's battle entry where she stands; the room's own actors aren't drawn while it lasts.
- **During it**, `join` brings one more in, `foes` lists them with their slots and places and whether
  each stands, is dying, is beaten and gone, or left unbeaten, `set_stats` sets one's HP and EXP, `order_targets` puts the game's target list in the
  mod's order (keeping the player's pick), and `chosen_target` is where the pick stands.
- **After it**, `defeated` says which of the roster were beaten.

A controller's view carries the enemy's slot, so one mod can do both.

A pack keeps what a controller needs. Version 3 clips carry the body's travel per frame, and each
attack records the source move it was made from (`move`). `source_scale` turns source units into
the pack's. An importer's move hints (`pe_imp_enemy.h`) can add the source's further attacks, side
flinches and named clips (a leap, a grab), a hit window per move, and the animation bank its moves
are in.

### Imported sound previews

On PC, get `PeAssetsApi` with `pe_service_get("assets", 1)` and `PeAudioApi` with
`pe_service_get("audio", 1)`. Both tables are declared in `mods/host/pe_shared_services.h` (included by `pe_services.h`).
Handle missing services and verify `struct_size` before calling them.

1. In a menu or setup action, pass a source game and a page offset to `list_sounds`.
   Save the selected catalog ID if the mod needs the selection across sessions.
2. Call `acquire_sound` with that ID on the main thread. A nonzero handle owns one
   reference while the clip loads on a worker. Duplicate requests share resident PCM.
3. Poll `status` on subsequent frames. When ready, call `preview_clip`. The service
   queues a one-shot audition. The newest audition replaces the previous one.
4. `release` each acquired reference on completion, cancellation, or shutdown.
   A missing or invalid clip reports unavailable. Callers may retain their default
   sound when an audition is unavailable.

The service reads the existing import catalog and works with the Import UI disabled.
Prepared pack entries, gameplay slots, and polyphonic mixing are future integration work.

### Imported song sources

The `assets` v1 table appends `list_songs`, `acquire_song`, and `song_view`.
Use `struct_size` to check that the provider includes these fields. List by source game
with the same paging contract as sounds. A song handle uses the same `status` and
`release` operations as a sound handle.

`song_view` returns a read-only view of the source representation. For
`PE_SONG_PSX_SEQ_VAB` it includes up to two PlayStation sequences, a VAB instrument
header, and the associated SPU sample bytes. For `PE_SONG_PSX_XA` (streamed music) the first
sequence is a 16-byte header and the samples are CD-XA sound groups (render them with
`mods/import/core/pe_imp_xa.h`). For `PE_SONG_AKAO` (Square's sequences, FF7) the first sequence
is the AKAO block, and the instruments, samples and `sample_base` come from the song's bank
(render them with `mods/import/core/pe_imp_akao.h`). Music lists leave instrument banks out. Keep the handle while using the view.
This interface serves import tooling and builders.

To play a song, the `audio` v1 table appends `play_song`, `stop_song` and `song_playing`
(check `struct_size`). Pass a song handle to `play_song` once its `status` is ready: it
returns 1 when the song is playing on its own stream, looping until `stop_song`, 0 while the
handle is still loading, and -1 when the song can't be played. The service keeps its own copy,
so release the handle once `play_song` returns 1. One song plays at a time; a new one replaces
it. To render a song yourself (offline, or on a platform without the service), use
`mods/import/core/pe_imp_seq.h`: `pe_imp_seq_open` on the view's main sequence, instruments and
samples, then `pe_imp_seq_render` for 44.1 kHz stereo PCM.

## F1 menu rows

Call `pe_menu_begin("Page")` first. Pass 0 to return to `PE Enhancements`. `sub` is a sub-page, which
may contain `/`, or 0 for the page itself. Suite features use the paths in `pe_pages.h`.

| Function | Row |
| --- | --- |
| `pe_menu_register_toggle` | Saved on/off, with an optional per-frame function |
| `pe_menu_register_choice` | Saved choice from a fixed list |
| `pe_menu_register_int` | Saved number with a range and step |
| `pe_menu_register_action` | Runs once with the game paused |
| `pe_menu_register_info` | Read-only text |
| `pe_menu_register_live_int`, `pe_menu_register_live_choice` | Reads and writes through `get` and `set`; not saved |
| `pe_menu_register_dynamic_choice`, `pe_menu_register_live_dynamic_choice` | A list whose length can change |
| `pe_menu_register_tick` | Runs a function every field frame |
| `pe_menu_page`, `pe_menu_top_page` | A page's description and order |

Saved rows live in `pe_mods.ini`. All of these return 0, or -1 if the registry is full or an argument
is bad.

## Scenes and game speed

For mods built with the game; native plugins' `PeHostApi` doesn't carry these.

| Function | Use |
| --- | --- |
| `pe_scene_watch` | From `init`, once, before using `pe_scene_state` |
| `pe_scene_state` | `PE_SCENE_NONE`, `PE_SCENE_PLAYING`, `PE_SCENE_ASKING` (a question, or a script reading the pad) or `PE_SCENE_MOVIE` |
| `pe_dialogue_state` | The open boxes together: none, opening, a page to turn, or a question |
| `pe_speed_open` | From `init`: a request's id, or -1 |
| `pe_speed_want` | Asks for a speed (2 to 8 times normal) for this field frame; 0 or 1 ends it |

```c
static int on_frame(void *ctx, void *user) {   /* PE_HOOK_FRAME */
    (void)ctx; (void)user;
    pe_speed_want(s_speed, s_enabled && pe_scene_state() == PE_SCENE_PLAYING ? 4 : 1);
    return 0;
}
```

Ask again every field frame: a request that isn't renewed ends by itself, and all of them end with the
scene. Only the pacing changes, so every game frame still runs. The highest request wins, the player's own Fast
forward included. While a mod's request runs, the host shows its speed on screen. PS5 builds have no speed control for mods, so requests do nothing there.

## Files and logs

| Function | Use |
| --- | --- |
| `pe_mod_path` | Builds a path beside the user's preferences |
| `pe_mod_log` | A line in `pe_mods.log` |
| `pe_log` | A `tag key=value` row in `pe_play.log`, also announced as `play.log` |
| `pe_toast` | A short on-screen message in interactive runs |

## Keeping data with a save

Pick one of the two stores:

| | Records (`pe_save.h`) | Companion sections (`pe_extension_store.h`) |
| --- | --- | --- |
| Where | Inside the 8 KB card block | `.pe-ext/` beside the card |
| Space | 744 bytes shared by all mods, including headers | 8,192 bytes in total, 16 sections, each up to 2,048 bytes |
| When a save uses it | Always, once registered | Only after the section is enabled |
| Use for | Small state every save needs | Larger or opt-in state |

### Records

```c
static struct { unsigned counter; } s_state;
static const PeSaveRecord s_record = {
    .name = "my_mod.state", .version = 1, .data = &s_state, .size = sizeof s_state,
};
/* In init: */
if (pe_save_register(&s_record) < 0) return -1;
```

The host saves and loads the memory at `data` for you. It resets the record on New Game, and it
carries the record unchanged when your mod is off.

- Never rename a record, because its name is its ID.
- Raise `version` when the layout changes, and provide `upgrade()` to read older layouts.
- Optional callbacks are `check`, `upgrade`, `reset` and `release`.
- A large conditional record (`pe_save_emission.h`) the game can do without may set `expendable`: a save
  it doesn't fit in is made without it instead of being refused.
- A record must stay valid while the game runs.

### Companion sections

```c
static unsigned char s_bytes[256];
static const PeExtensionSection s_section = {
    .key = "my_mod/state", .version = 1, .min_reader = 1, .size = sizeof s_bytes, .data = s_bytes,
};
/* In init: */
if (pe_extension_register(&s_section) < 0) return -1;
/* Before first changing the data: */
if (pe_extension_enable(&s_section) != PE_REG_OK) { /* refuse the change */ }
```

- A section stays dormant until it's enabled, so a save that never needs it doesn't get one.
- A refused enable changes nothing, so enable before you change the data.
- Sections from newer builds or absent mods keep their bytes.
- Fixed layouts should be encoded into bytes, not stored as raw C structs.
- A missing or corrupt required companion refuses the load.
- Save backups must include the matching `.pe-ext` files.

## Registry: definitions shared between mods

Use the registry for custom content, effects, Catalog entries and shop offers. It decides once per
start which definitions are ready, with the same result whatever order mods start in.

1. **Collect:** during `init`, call `pe_reg_batch()` and then submit entries. `PE_REG_PENDING` is a
   receipt, not a usable definition.
2. **Seal:** the host checks limits, duplicates and references once every mod has started.
3. **Run:** look up ready entries with `pe_reg_find()` or `pe_reg_find_typed()`. Later submissions get
   `PE_REG_WRONG_PHASE`, so changes need a restart.

- Keys are `<mod id>/<name>`, lowercase ASCII, at most 47 bytes.
- A key claimed twice fails every claimant. Nothing wins.
- Every entry in a batch becomes ready, or none does.
- Check how a batch came out with `pe_reg_batch_result()`.

## Economy presets and payouts

A provider can register a complete preset, a payout modifier or an observer through
`economy_policy`. Registering never applies anything. A preset takes effect only after an explicit
Apply, such as from the F1 playstyle picker, and Enhanced doesn't call contributors at all.

```c
#include "pe_economy_policy.h"

static int my_init(void) {
    const PeEconomyPolicyApi *policy = pe_service_get("economy_policy", 1);
    if (!policy) return 0;
    if (pe_reg_batch("presets", 0, NULL) != PE_REG_OK) return 0;
    PeEconomyPolicyDef def = {
        .api = {1, sizeof def},
        .key = "my_mod/generous",
        .name = "Generous",
        .kind = PE_POLICY_PRESET,
        .preset = {
            .api = {1, sizeof(PeEconomyPreset)},
            .battle_junk = 3, .boss_junk = 10, .payment_chance_10000 = 10000,
            .extra_junk = 1, .native_to_counter = 1, .algorithm = PE_ECON_ALGORITHM_1,
        },
    };
    policy->add("presets", &def);
    return 0;
}
```

- Presets are self-contained, not partial overlays. Extra income requires `native_to_counter`.
- Modifiers add 0 to 65,535 whole Junk and a factor of 0 to 40,000 basis points. Factors combine by
  additive deviation from 10,000, so two 1.5x contributors give 2x, in any order.
- Modifiers and observers can't change game state or start another typed operation from the
  callback.
- Observers hear about a committed award once. Repeated or out-of-order operation IDs are refused.
- Inside `pe_economy`, `pe_econ_preview()` is pure, and `pe_econ_store_apply()` works only in free
  field. A refused Apply leaves settings and progress as they were.

Balance numbers are provisional, so don't rely on the built-in presets' exact values.

## Threads and timing

- Gameplay APIs run on the game thread. Worker calls are refused.
- Registration belongs in `init`. Hooks, sections, records and registry entries can't be added later.
- Check `pe_free_field()` before changing game state outside a hook made for it.
- Use the game's globals and structs, or `pe_game.h`, and never PS1 addresses.

## Compatibility

`PE_MOD_API_VERSION` rises only when a change in `pe_mod_host.h`, `pe_hooks.h`, `pe_mod_menu.h` or
`pe_services.h` would break existing mods. Tables can gain fields at the end within a version, and a
field added that way may be `NULL` on older builds, so check before calling it.

Keep these stable once released: record names, section keys, registry keys and profile keys such as
`pe1/rat`.
