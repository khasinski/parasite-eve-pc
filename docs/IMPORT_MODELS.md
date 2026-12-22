# Fixing imported models

How to make an imported model usable by a mod (costumes, enemies, held weapons, props), and
where each kind of fix belongs. Read this before changing a model reader, the costume builder,
the enemy builder, or any mod that shows imported models.

Baseline: feat/pe-import after the fit layer (see `git log -- mods/import/core/pe_imp_fit.c`). The model audit covered RE1 (Director's Cut Dual
Shock), RE2 disc 1 and RE3: 2,360 models, none failing to load. Results are in
`PE_Model_Audit_2026-11-19.md` (kept beside the repo; it lists ids and measurements only).

## The rule

An imported model is **never patched in place**, and a mod **never fixes a model itself**.
Readers record what the disc says. Fixes happen in one of four places (below), always on a copy,
always versioned, always with a reason when something is refused.

## Where a fix goes

| The problem | Example | Fix it in |
|---|---|---|
| **The reader reads the disc wrong** | a wrong texture/skeleton pairing, a wrong control code, the wrong section | **The reader** (`mods/pe_src_reN/`). Bump the reader's `.version` so stores re-read. Never work around a reading bug downstream. |
| **The data is true to the game but awkward to use** | placeholder (stub) parts, degenerate faces, faces outside the texture, scale, facing (RE models face −z) | **The fit layer** (`mods/import/core/pe_imp_fit.c`, see below). Applied per use, on a copy. |
| **One consumer can't take it** | a costume texture holds 2 pages and 16 colours per group; the costume builder is rigid-only | **That consumer's builder** (`pe_wardrobe/pe_skin_build.c`, `pe_enemy_import/`). Convert it, or refuse with a reason. |
| **One asset needs a person's call** | "this 15-bone model isn't a person", a height or name override | **A data table** in the game module, like the naming tables (`g_re2_naming`, `pe_imp_set_naming`). Not code. |

When unsure, **refuse with a reason**. A refused model is safe; a model built wrong (wrong texels,
wrong bones) is a bug players see.

## Every fix, step by step

1. **Measure it.** Add the check to the model audit (`tests/pe_model_audit.c`) and run it, so you
   know how many models are affected before changing anything:

   ```bash
   cmake --build build-mods --target test-mod-model-audit
   ```

   Then run `build-mods/mods/test-mod-model-audit.exe` with `PE_TEST_RE1_DISC`,
   `PE_TEST_RE2_DISC`, `PE_TEST_RE3_DISC` set to your own disc images (any subset) and
   `PE_AUDIT_OUT` to where the CSV should go.
2. **Decide:** fix it or refuse it. Write the reason down in the code comment.
3. **Implement it in the right layer** (table above).
4. **Test it.**
   - A fixture: a made-up model (or a copy of a real one with one thing changed, as the costume
     builder test moves one face two pages over) that triggers the problem.
   - The disc tests, run locally with your own discs (`tests/pe_mod_rdt_test.c`, the skin-build test).
   - The audit's counts: usable models per category must not drop.
5. **Version it.** Bump the version of what changed (reader, fit layer, builder) so stored results
   refresh.
6. **Document it** in `mods/README.md` (the section for that game or builder): what was wrong, the
   rule now, and the counts.

Never commit anything from a game disc: no extracted models, textures, CSVs of disc files beyond
ids and measurements, or fixtures cut from real files.

## Known facts from the audit

- **Texture pages.** A face's texel is `x = (page − first page the model uses) × 128 + u`, `y = v`
  (8-bit textures; a page is 128 texels). The costume builder used `(page & 1) × 128`, which reads
  the wrong page for a model on a third page (RE2 `pl0a`, `pl0d`); fixed in `555f242d4`. A costume's
  texture holds two pages' worth; the builder repacks a model on three (see the fit layer section).
- **Bone count isn't a body type.** RE1 `em100d/em1012/em110d/em1112` and `em2d` have 15 bones and
  aren't standing people. Decide "wearable" by skeleton shape (the tree and limb proportions of the
  RE human), not by count.
- **Stub parts** (one face) are placeholders: RE3's skinned enemies use them by design; RE2 `pl0d`
  and its weapons have 12–13. A costume drops them; an enemy keeps the bone.
- **Skinned models** are only RE3's enemies (45). The costume builder is rigid-only: refuse them as
  costumes, accept them as enemies.
- **Size.** Standing people are about 2,700–3,200 units in all three games. Take scale from the
  skeleton (head to foot in the rest pose), not the mesh's bounding box, which posed or prone
  models distort.
- **Props** carry most texture faults (faces past the picture's height in RE2/RE3 objects) and many
  are flat (decals, paper). Clamp or drop those faces for props; never block a level on them.

## The fit layer

`mods/import/core/pe_imp_fit.h` / `.c`. Mods ask for a model fitted for a use instead of loading it raw:

```c
int pe_imp_fit(const char *root, const char *asset_id, PeImpUse use,   /* COSTUME, ENEMY, WEAPON, PROP */
               PeImpModel *out, PeImpFitInfo *info, char *why, size_t n);
int pe_imp_fit_model(const PeImpModel *src, const char *asset_id, PeImpUse use, PeImpModel *out,
                     PeImpFitInfo *info, char *why, size_t n);            /* a Model already loaded */
int pe_imp_fit_deny(const char *asset_id, unsigned uses, const char *reason);   /* a person's call */
```

- **Classify.** A costume or held weapon needs:
  - the RE human skeleton: RE2's 15-bone tree, which RE1's and RE3's players are read into;
  - a joint height of 1,200–3,200 units;
  - rigid parts;
  - every face inside its texture.

  An enemy or a prop takes any model with faces. A refusal says why: "bone 5 hangs from 3: not the RE
  human skeleton", "a face of part 4 points outside its 256x200 texture". A model on three texture
  pages is the costume builder's to repack (below).
- **Normalize, on a copy, for that use only:**
  - zero-area faces are dropped for every use;
  - placeholder parts (one face in a 16-unit box) are emptied for costumes and weapons, keeping their bones;
  - faces outside the texture are dropped for props.

  The stored Model is never changed.
- **Report** (`PeImpFitInfo`):
  - is it a person, is it skinned;
  - its skeleton height and facing (−z for the RE games);
  - its texture pages;
  - faces kept and dropped.

  Height and facing are measured, not applied: each builder fits size and direction its own way.
- **No cache.** Fitting reads an already-stored Model (no disc) and takes milliseconds, so a rule
  change applies to the next build. Bump `PE_IMP_FIT_VERSION` and the consumer targets' versions
  when a rule changes what gets built.

Consumers:
- The costume target (`pe_wardrobe/pe_skin_target.c`) fits for `PE_IMP_USE_COSTUME`. It uses the
  rig registered for the asset's id, else the game's human rig (`pe_imp_rig_for_game`) when the fit
  finds a person; that brings RE2's people among its enemies to the Wardrobe. F1 > Import > Build by
  hand only lists models with a registered rig, so `pe_src_re2` registers RE2's human rig for each
  of those people's ids (`enemy/em40` to `enemy/em5a`, not the one-bone `em4b`) and names them in its
  naming table (ids kept). Kendo (`em48`), Chief Irons (`em40`) and Marvin (`em4a`) are built
  automatically, as are Ada and Sherry (`player/ada`, `player/sherry`) and RE1's Rebecca.
- The enemy target (`pe_enemy_import/pe_enemy_target.c`) fits for `PE_IMP_USE_ENEMY`.

Consumers keep their own last checks (as `texture_fits` in the costume builder) and don't trust the
fit layer blindly. A model that fails to load at runtime falls back to Aya's default; it never
blocks a save or a room.

Tests: `test-mod-fit` (made-up models: every rule and refusal, no disc). The model audit has a
`wearable` column with each refusal's reason.

On the discs (RE1 DC, RE2 disc 1, RE3), wearable:

| | RE1 | RE2 | RE3 |
|---|---|---|---|
| players | 24 of 24 | 10 of 10 | 12 of 12 |
| weapons | 32 of 32 | 35 of 35 | 84 of 84 |
| people among the enemies | 0 | 39 | 0 |

Repacked for the first time:
- RE2 `pl0a`, `pl0d` and `pl0d`'s weapons;
- the RE2 people em40 (Irons), em44/em46 (Ben), em4a (Marvin) and em59/em5a (Claire and Leon outfits).

The costume builder repacks them (below). Marvin and Chief Irons are built through the repack by the
automatic import (mod-import-flow); before that, only Marvin had been, in the
skin-build test; the others pass the fit and should repack the same way.

Still refused:
- **Skeleton in the wrong order:** RE1's and RE3's enemy-folder people are in their own game's bone order.
  Reading them into RE2's order, as the player readers do, would make them candidates (RE3's are also skinned).
- **Not a person:** RE2 `em2d`.

### Texture repacking (costume builder)

A costume's texture is 256 x 255 at 4 bits. A model's faces keep their texel positions (pages
counted from the first one used) when they fit, as every two-page model does, so those costumes keep
the source's layout. A model on three pages is repacked:
- faces whose texels may touch (their boxes, with the builder's 1-texel pad, overlap) stay together;
- those pieces are shelf-packed into 256 x 255, tallest first, ties in face order;
- each face's UVs move with its piece, and colours are read at the original position.

A texture that doesn't fit even repacked is spread over as few pages as it needs, up to 8
([pe_skin_pages.h](../mods/host/pe_skin_pages.h)). Only a single piece wider than a page is refused.

A source texel of colour 0, which the PS1 doesn't draw, stays see-through in the costume. In the thin
edge added round a piece it takes the colour beside it instead, so no dark dots show along the joins.
A reader marks a face the source draws half see-through with `PE_IMP_FACE_BLEND` in `PeImpFace.page`,
and the costume draws it that way too.

The builder learns which way a person faces from their feet. A model whose foot points nowhere (a block
of tofu) needs `PeImpRig.faces`; without it the build is refused with that reason.

Every costume a disc test builds is checked by `tests/pe_costume_check.h`: no vertex on a body part the
game hides, a body with some depth, and a texture that reads back.

### Colour faces (Model v3)

Some games draw people in colour polygons rather than texture: Final Fantasy VII's are almost all
Gouraud-shaded colour faces. A Model keeps them as they are (`PeImpFace.rgb`, one colour per corner,
`page = PE_IMP_PAGE_COLOUR`), saved as Model version 3 (`PE_IMP_MODEL_COLOUR_VERSION`; models
without colour faces are still written as before). Every builder draws from a texture, so
`pe_imp_bake_colour` (`import/core/pe_imp_bake.c`) turns them into textured faces, on a copy:
- the fit layer bakes before it measures pages (`PeImpFitInfo.baked_colour`), and
  `pe_model_from_imp` bakes for the viewer;
- a 4 x 4 tile per flat colour and per shaded face (faces with the same corner colours share one),
  on the pages after the model's own, in palette rows after its own;
- tiles are grouped by colour (24 clusters, an empty row between them) so the costume builder's
  16-colour groups hold like colours;
- more than half a page of shaded tiles and every face is baked flat, the average of its corners,
  so a dense model still fits a costume's 256 x 255.

Tests: `test-mod-ff7-model` (the bake on a fixture, v3 save and load, FF7 Cloud on the disc).

## Showing an imported model

A screen that only shows a model (no wearing, no fighting) doesn't need a builder:
- `pe_model_from_imp` (host/pe_model_imp.h) turns a Model into the viewer's PeModel. The rest pose is
  baked into one part, and the texture goes to a private VRAM addressed the way the import stores it.
  Pass a part number to show only that part.
- A source game says what its `<game>:weapon/...` Models are by registering a `PeImpWeaponSource`
  (pe_imp_weapon.h, `pe_imp_add_weapons`): gun, melee or both, and either the weapon's part in a Model
  of somebody holding it (to look at only) or `PE_IMP_WEAPON_GRIPPED`, a Model of the weapon
  alone in the neutral frame: origin at the grip, the barrel or blade toward -Z, its top toward -Y, one
  part per hand. Shared code asks `pe_imp_weapon_info` and never names a game.
  A GRIPPED weapon also says where the middle of its handle is (`grip`) and how far its barrel points
  below -Z (`droop`), so another character can hold it.
- A game that models the hand and the weapon as one part (RE1, RE2, RE3) has its reader take the weapon
  out with `pe_imp_weapon_take_emit` (pe_imp_weapon_take.c), given which way that game's hands close:
  `<game>:weapon/<name>` stays the player holding it, `<game>:weapon/<name>/held` is the weapon alone.
  RE3 is untested: no disc was at hand.
- Parasite Eve's side of holding one is `pe_wardrobe/adapters/pe1/pe1_weapon_fit.c`: for each of her 8
  kinds of weapon, where the points go in her fist, and how big. Worn, jointed and paired weapons are
  refused with the reason. `test-mod-weapon-hold` draws every look in her own battle poses.
- In the game, `pe1_weapon_pack.c` writes a look as one of her own weapon models and `pe1_weapon_worn.c`
  puts it in her hand: `PE_HOOK_HELD_WEAPON` swaps the model as a scene sets her weapon up, and the
  muzzle flash moves out with the barrel. Only the look changes; damage, range, sounds and moves stay
  the equipped weapon's. Its picture goes to extra texture pages (`pe_tex_api.h`); without
  them, or if anything else fails, the game's own weapon stays and pe_mods.log says why.
  Which part of her holds it depends on her outfit: see [AYA_BODIES.md](AYA_BODIES.md).
  `pe_weapon_look.c` holds the choice, one for guns and one for melee. The player makes it on the
  Wardrobe's Weapons page with Cross (a gunblade is used for both), and it is kept in the profile
  (`worn aya gun_look ff8:weapon/valiant`). `PE_WEAPON_LOOK_GUN` and `PE_WEAPON_LOOK_MELEE` choose one
  for a test run.
- Hand the result to a model stage through a `PE_MODEL_CALLBACK` source. The provider owns what it
  returns; before freeing it, call `pe_model_forget` so the model cache drops its pointer.

The Wardrobe's Weapons view (Select on its screen, `pe_wardrobe/pe_weapon_list.c`) works
this way: it lists the host's own weapon (`pe_ward_weapons_host`), then every registered game's. It
fits each for `PE_IMP_USE_PROP`, which drops faces outside the texture, then shows the weapon alone. Parasite Eve's own held gun is listed beside the imports; the game draws one model
for every weapon (`pe_model_decode_held_gun`).
