# To do: weapon looks and shared texture memory

What is left to finish weapon looks from other games, and to move the mods onto
the shared texture memory manager. Tick a box with the commit that closes it.

**The new place.** A mod asks the host's `"texture_memory"` service
([pe_tex_api.h](../mods/host/pe_tex_api.h)) for space and gets back the page
and palette numbers to draw with. It never picks an address. Models go to extra
texture pages that the game doesn't use, so they can't overwrite its art. The
pages need PsyZ `7be68d526` or later, which came with 0.17.3.

**Where things stand (2026-12-15):** weapon looks, imported
enemies and the randomizer are on it.

## 1. Finish weapon looks

- [x] Read FF8's weapons and show them in the Wardrobe (`1a46ee07d`).
- [ ] Check FF7's weapons on a disc. The reader (`pe_src_ff7_weapon.c`) works on
      made-up data; where they sit, how they point and their names are still guesses
      (docs/IMPORT_FF7_FF8.md, "FF7 weapons").
- [x] Size and place them in Aya's hand (`1a46ee07d`).
- [x] Draw them in the field and in battle, chosen by `PE_WEAPON_LOOK_GUN` and
      `PE_WEAPON_LOOK_MELEE` (`1a46ee07d`).
- [ ] Try those looks by hand in a normal game window.
- [ ] Pick a look on the Weapons page, and save it. "Game's own" takes it off.
      Done when it survives a room change, a battle, a reload and a weapon
      change.
- [ ] Check size and grip in the game for the 11 FF8 looks not tried yet (only
      Valiant and Revolver have been), and on Aya's transformed body.
- [ ] Wear one Resident Evil 2 weapon the same way, with no change to shared
      code.

## 2. Get the manager ready for more mods

- [x] Never borrow the game's own memory. The manager did unless a mod asked it
      not to, and didn't notice when the game loaded over it. Extra pages only
      now; with none free, the mod keeps the game's art.
- [x] One helper for holding a texture (`PeTexHold`) and for pointing faces at it,
      in place of five copies.
- [x] End a room's textures when the old room stops, not after the new one has
      loaded (`PE_HOOK_SCENE_END`). A mod can now load a texture during the room
      load and hold it with `PE_TEX_SCOPE_ROOM`.
- [x] Pack large textures more tightly. A bank holds 7 of the largest enemies
      now, up from 4, and all the banks together hold 48, up from 27.
- [ ] Show in F1 who is using texture memory and how much is left (the manager
      already lists it: `pe_tex_mgr_each`).
- [x] Write a short how-to for mod makers: "Model textures" in
      [MOD_API.md](MOD_API.md).
- [ ] Measure memory use above normal resolution with the new PsyZ, with a
      memory limit set.

## 3. Move the mods over

All of them move except the two under "Staying as they are". One mod at a time,
imported enemies first. RE-Play is next, but while it waits the ones after it can
go ahead. Each is done when its own save, restore and
free-space code is gone, its textures still look right through a battle, a room
change, the menu and a reload, and the game's own art shows if nothing fits.

### Imported enemies

[pe_enemy_battle.c](../mods/pe_enemy_import/hosts/pe1/pe_enemy_battle.c)

- [x] Ask the manager for each enemy's texture and palettes, for the length of
      the battle (`PE_TEX_SCOPE_BATTLE`).
- [x] Draw with the page and palette numbers it returns.
- [x] Remove `pe_vram`, the search for a free block and the saved copies.
- [x] Keep the room's own enemies when an imported one can't be loaded.
- [x] Test a battle with several imported enemies and a weapon look at once.
- [ ] Test two different kinds in one RE-Play fight. `enemy_import_fights.py
      --imported-room` should do this, but it stops earlier: the zombie on the
      ground never gets up. It stops there without this change too.

### RE-Play

[pe_re_stage.c](../mods/pe_re_play/hosts/pe1/pe_re_stage.c). Wait for imported
enemies, and for
[PR 372](https://github.com/khasinski/parasite-eve-pc/pull/372) to be settled
(still open on 2026-12-16; it changes none of the files this move does, but check
again before merging).

- [x] Actors, props and doors (`upload_model_texture`): ask for space for the
      length of the room (`PE_TEX_SCOPE_ROOM`). The atlas's columns now lie side
      by side in one texture. When PE's room ends the host takes it back, and
      it is held again the next time it is drawn (`field_texture_ready`).
- [x] Effects: each is a 4-bit texture of its own, sharing pages
      (`PE_TEX_FLAG_ALLOW_SUBPAGE`), held for the room the same way.
- [x] Remove the free-space search, the fixed effect pages and the code that
      checks and repairs them after a battle.
- [x] Remove `vram_reserved`. Imported enemies were its only user. The slot
      stays in `ReHost` and the RE-Play API for their layout, and always gives 0.
- [x] Leave room pictures and movies where they are. They are drawn in the
      game's own background area.
- [ ] Play it: Leon A's street (the fires, a zombie fight with its backdrop),
      a room with doors and props, and Kendo's shop. Check that actors, doors
      and effects keep their textures through a battle, a PE room change and a
      reload.
- [ ] Without extra pages (PS5, PSP today) RE-Play's actors and doors are drawn
      in flat colours and its effects not at all. Decide whether that's fine
      until PS5 gets the newer PsyZ.

### Randomizer

[pe_rand_model.c](../mods/pe_randomizer/pe_rand_model.c)

- [x] Let one enemy draw from its own page and palettes. Its model says which,
      so the game's code and the room's record didn't need a new way.
- [x] Ask the manager for a swapped enemy's texture. It is held for the length
      of the room (`PE_TEX_SCOPE_ROOM`).
- [x] Check that a swap refused today with "doesn't fit" now works.
- [x] Keep the old place, the game's enemy area, for renderers without extra
      pages. A seed must give the same enemies everywhere.
- [ ] Decide whether seeds may use swaps that only fit in the extra pages. Today
      1.4% of pairs don't fit, and a seed never picks them. Allowing them changes
      what each seed gives, so it needs a new plan version.

### Costumes

[pe1_skin_loader.c](../mods/pe_wardrobe/adapters/pe1/pe1_skin_loader.c) and
[pe1_skin_texture.h](../mods/pe_wardrobe/adapters/pe1/pe1_skin_texture.h).

- [x] Ask the manager for the worn costume's texture, and draw Aya with it. Her
      own texture stays loaded, so taking a costume off doesn't load it again.
      Without extra pages the costume goes over hers, as before.
- [x] Check everything else that uses Aya's texture: mirrors, battles, fades,
      and loading a save.
- [x] Turn "Instant swap" on by default. It crashed when the new model was bigger
      than the one Aya's actor was made with; `Entity_FitModelAllocation` now gives
      her a bigger drawing buffer first, here and in the room load.
- [x] Let a costume use more than one 256 x 255 page
      ([pe_skin_pages.h](../mods/host/pe_skin_pages.h)), and build the four RE2
      outfits that were too big. Without extra pages they can't be worn.
- [x] Add disc tests for the four outfits, a viewer test for a second page, and
      a check that no vertex is on a hidden body part.
- [x] Build and wear every person on the Resident Evil 1 and 2, Dino Crisis,
      Final Fantasy VII and VIII discs, in both fits.
- [ ] Wear two that aren't built like the others: the mayor's daughter (one
      solid piece) and Red XIII and Cait Sith (not human shapes).

### Opera scene weapon

[pe_field_weapon.c](../mods/pe_qol/pe_field_weapon.c). A prototype that is
switched off.

- [x] Ask the manager for its texture in place of its fixed spot and saved
      copies. It uses extra pages only; without them the game's own prop shows.
- [x] Leave the rest of the mod, and the switch, as they are.
- [x] She holds each kind of gun as she aims it in battle. Handguns keep the
      scene's own pose.
- [x] The same in any costume. A character costume uses its own poses, through
      `weapon_move` in the `costumes` service.
- [ ] Try it with a weapon look worn.
- [ ] Decide whether to switch it on.

### Staying as they are

- **Fonts and languages** change the game's own font page, and the text is flat
  sprites, which can't use extra pages.
- **Full-screen pictures** (`pe_present.c`) are pasted into the finished frame.

## 4. Get it into the main game

- [ ] Bring `feat/re-play`, `refactor/import-split`, `feat/costume-fit` and
      `feat/shared-tex-mgr` up to 0.17.3. Each has one conflict with it.
- [ ] Merge them in that order, then `feat/weapon-looks`, which is built on them.
- [ ] Test on Windows.
- [ ] PS5's native graphics package is pinned to an older PsyZ with no extra
      pages, and its file list lacks the manager's files (`mods/host/pe_tex_*`).
      Update both, or imported enemies and weapon looks won't show there.
