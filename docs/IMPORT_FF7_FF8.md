# Importing Final Fantasy VII and VIII models (design note)

**Status (2026-12-08).** Colour option A agreed and built. First pass done: FF7 battle and field
readers (`mods/pe_src_ff7/pe_src_ff7_model.c`), Model v3 colours, the colour bake
(`mods/import/core/pe_imp_bake.c`), tests in `tests/pe_mod_ff7_model_test.c`. The party's battle
and field models (Cloud, Barret, Tifa, Aerith, Yuffie, Vincent, Cid, and Cloud's detailed battle
model HICLOUD: 15 costumes) fit and build as costumes that pass the game's skin check and draw in
the Wardrobe's preview code. Red XIII and Cait Sith (a moogle carrying a cat) are left out: not
shaped like a person (a Cait Sith table was tried; the moogle comes out a shapeless lump). The
faces are drawn: battle eyes and mouths from each model's own TIM, field ones from FIELD.TDB. Not
yet worn in the running game.

**FF7 weapons (2026-12-16).** Read by `mods/pe_src_ff7/pe_src_ff7_weapon.c` from the same battle
files, on made-up data only so far: nothing about them has been checked on a disc yet (see "FF7
weapons" below for what to check).

Scope of this pass: FF7 battle models, FF7 field ("chibi") models, FF7 weapons; FF8 one model per
character plus weapons. Done for the first pass: one FF7 battle model and one field model import
and preview in the Wardrobe, with tests under `tests/`.

Everything below was checked against the user's own FF7 disc 1 (NTSC-U) unless marked
*from the docs*. Sources consulted for FF7 (credited in THIRD_PARTY_NOTICES.md as Consulted):
the Qhimm/FFRTT wiki pages "FF7/Battle model format (PSX)" and "FF7/Field/BCX", and
Xeeynamo/ff7-decomp (AGPL-3.0: read, never copied). For FF8, still to be used and credited when
it is: the wiki's "FF8/FileFormat_DAT", "FF8/FileFormat_MCH", "FF8/FileFormat_ONE", OpenVIII's
battle .dat loader (MaKiPL/OpenVIII-monogame) and roengstrom/ff8-decomp (CC0).

## 1. The formats

### FF7 battle: `ENEMY6/<NAME>.LZS` (players), `ENEMY?/ENEMYnnn.LZS` (enemies)
LZS (the decoder in `pe_src_ff7_music.c` already handles it), then a section table: u32 count,
u32 offsets. For a player (Cloud: 113 sections):

| section | holds |
|---|---|
| 0 | skeleton + meshes |
| 1 .. k | animations (95 for Cloud; 1 is the battle idle) |
| k+1 | one TIM (4-bit, the face) |
| the rest | weapons, one each (16 for Cloud), colour-only meshes in the hand bone's frame |

Skeleton: u32 bones, 8 zero bytes, then per bone `u16 parent (1-based, 0 = root)`, `s16 length`
(always negative: y down), `u32 mesh offset` (0 = a joint with no mesh). Mesh: u32 vertex bytes,
8-byte vertices (s16 x y z, pad), then four lists, each `u16 count, u16 flags`: textured
triangles (16 B: 4 u16 indices, uv0, CLUT, uv1, uv2), textured quads (20 B), **colour triangles
(20 B: indices, 3 RGBx), colour quads (24 B)**.

Measured on Cloud: 23 bones, 17 with meshes, **every face is Gouraud colour except 11 textured
triangles on the head** (eyes, mouth). Weapons have no textured faces at all.

### FF7 weapons: the same `ENEMY6/<NAME>.LZS`
The game takes weapon w (0-15) from the last 16 sections (ff7-decomp, BattleLoadPlayerModel), so
the reader takes the sections after the face TIM that are also among the last 16. *From the docs*:
each is laid out as section 0 (a skeleton with its meshes; ff7-decomp starts the weapon data with
a bone count), colour faces only. The reader takes either a skeleton (u32 bones 1..8, then as
section 0, bones chained straight along z) or a lone mesh, and passes over empty sections, ones
with no faces, and a slot that repeats an earlier one byte for byte. Owners by file: CLOUD,
BARRETT, TIFA, EARITH, YUFI, VINSENT, CID (HICLOUD, BARRETT2-4 and VINSENT2-3 repeat them).

Ids are by slot, `ff7:weapon/cloud/01` to `/16`, named "Weapon 1 (Cloud)": the disc names none and
the slot order isn't known, so no naming table yet. Each is one bone, one part, colour faces, a
1 x 1 picture (the fit layer bakes the colours), sized so its owner stands 1900 (its describe's
`owner_height`, as FF8's). Describe: Cloud, Aerith, Yuffie and Cid melee; Vincent gun; Barret's
gun-arms (gun) and Tifa's gloves (melee) worn, so Aya doesn't hold them.

The neutral frame is guessed from the shape, since the disc says only that a weapon's origin is
the hand bone's: forward is its longest way through (principal axis), toward the end farther from
the hand; guns and worn weapons are held at the hand bone's origin, the rest where the axis passes
the hand; up is the side its bulk lies to across the axis (a gun's is FF7's own up,
as all of Vincent's are modelled), else its second longest way through.
To check on the disc (`PE_TEST_FF7_DISC` with the weapon-view and ff7-model tests): that the
sections are where the reader looks and in one of the two forms; how many each person has; that
blades point ahead and guns' barrels run level from the fist (the handle of a gun tilts the axis
a few degrees in the made-up test); Yuffie's shuriken (flat, so "forward" is a guess); and the
real names in slot order, for a naming table.

### FF7 field: `FIELD/<NAME>.BCX` (9 party members), per-room `*.BSX`
LZS; u32 size, u32 offset of the models header (36 B: bones, parts, animations, scale, offsets).
Bones are 4 B: `s16 length, s8 parent (-1 root), u8 has-mesh`. Parts are 32 B headers naming
their bone and counting eight polygon kinds (textured Gouraud/flat quads and triangles, flat and
Gouraud triangles and quads) with u8 vertex indices. Cloud: 22 bones, 15 parts, 3 animations;
again only the head has textured faces (6). The BCX carries **no texture**: the face texture
is in `FIELD/FIELD.TDB` (confirmed on CD1).

**FIELD.TDB** (LZS): u32 size, u16 textures (127), u16 palettes (34), u32 offset of the textures,
u32 offset of the palettes. A texture is 32 x 32 at 4 bits (512 B), a palette 16 colours. Each
party member has a face number (the BCX names in order: CLOUD 0, EARITH 1, BALLET 2, TIFA 3, RED 4,
CID 5, YUFI 6, KETCY 7, VINCENT 8) picking palette `face` and, standing still, eye texture
`face * 8` for both eyes and texture 126 (closed, blank) for the mouth. In the BCX part header,
+3 counts texture coordinates, +12 texture words, +16/+18/+20 give the offsets (from the part's
data) of the texture coordinates, the texture words and one flag byte per textured face; the flag
picks a word whose low 6 bits say eyes (0), mouth (1) or the room's own (2). The reader pairs each
BCX with FIELD.TDB and builds a 64 x 192 picture: both eyes at the top, the mouth at v 160.

**See-through colour.** Colour 0 (0x0000) of the face palettes, battle and field, is see-through
on the PS1: the head's own colour shows round the eyes. The reader fills it with the skin: the
colour the head's colour faces give the corners they share with the textured faces (field: the
mouth's; battle: those whose texel is see-through, so not where the eyes meet hair or a headband).

### FF8 (all discs): one `FF8DISCn.IMG` archive
The ISO holds only `FF8DISC1.IMG` (636 MB) and the executable: no file names. The importer needs
a file table for it, read like `pe_imp_rofs` reads RE3 PC's archives: a listing source that
`pe_imp_disc_open` recognises, so readers still match on paths. The file table and the model
loaders will be taken from **roengstrom/ff8-decomp** (the decompiled PS1 executable: where it
looks files up, how it loads battle and field models), credited as Consulted or Adapted
according to what is used. Then (*from the docs*, to be checked against the decomp):
- battle characters `dXcNNN.dat`, weapons `dXwNNN.dat`: 11 sections (skeleton with real rest
  rotations, geometry as vertex groups per bone, bit-packed animations, 128x128 8-bit TIMs);
- field characters: MCH models in `chara.one` (LZS on PS1): textured, Gouraud-lit, vertices
  bound to bones in skin groups.

Per your call: **one model per FF8 character**. Plan is the field model by default; I'll render
Squall both ways first and show you, since FF8's battle models are the higher-poly ones.

## 2. The rigs

The fit layer only dresses Aya in models on RE2's 15-bone human tree (0 torso, 1 waist, 2-4 and
5-7 legs, 8 head, 9-11 and 12-14 arms). Dino Crisis's reader already remaps Regina into that
order and registers its own `PeImpRig`; FF7 and FF8 do the same.

**FF7 battle (23 bones) to RE (15):**

| RE | FF7 bones (mesh-less joints fold into the next bone) |
|---|---|
| 1 waist | 0 |
| 0 torso | 1 |
| 8 head | 2 |
| 9-11 arm | 3+4 (shoulder offsets) -> 5 upper, 6 fore, 7 hand |
| 12-14 arm | 8+9 -> 10, 11, 12 |
| 2-4 leg | 13 (hip offset) -> 14 thigh, 15 shin, 16+17 foot+toe |
| 5-7 leg | 18 -> 19, 20, 21+22 |

**FF7 field (22 bones)**: the same shape one bone shorter (no toe; bone 1 is the waist,
2 chest, 3 head, 4+5/9+10 shoulder offsets, 6-8/11-13 arms, 14/18 hip offsets, 15-17/19-21 legs).
Sides are confirmed by posing, not assumed.

**The rest pose is the hard part.** FF7 skeletons store only bone lengths: every bone points
straight down its own axis, and the shape of the body comes from the animation's rotations. The
reader poses the skeleton at **frame 0 of the first animation** (battle idle; field "stand"),
bakes each bone's rotation into its part's vertices, and stores the joints as translations, which
is what `PeImpModel` expects. That needs the animation decoders (battle: bit-packed, same as PC;
field: BCX's own frames). Fallback if a decoder fights back: a hand-kept standing pose per rig (a
table of angles, a person's call, kept as data).

FF7's fighting stance stands side on, so after posing, the reader turns the chest and arms square with the
hips, and the head so its eyes and mouth look straight ahead. FF7 lists a face's corners the other way
round from the RE games; the reader's normals allow for that.

FF8 battle skeletons carry rest rotations; FF8 field vertices are already in a model frame.
Both remap to RE's order the same way, each face going to the bone most of its corners follow
(as Dino Crisis does).

**Units**: Cloud's battle skeleton is about 1,000 units tall, the field one about 700; the fit
wants 1,200-3,200. Each reader scales by one constant per format (not per model, so Barret stays
bigger than Yuffie), as Dino Crisis's reader turns its axes: battle x3, field x4 (Cloud: 1,795
and 2,404 high). Recorded in the reader's comment.

## 3. Vertex colour (the one change to the Model type)

`PeImpFace` has no colour, and FF7 is drawn in colour, not texture. Options:

- **A. (recommended)** Model v3: an optional per-corner colour array per part, alongside the
  skin arrays (`tri_rgb`, `quad_rgb`, NULL when absent; untextured faces flagged by `page =
  0xFFFF`). The reader stays faithful. The **costume builder** bakes each colour face into the
  costume texture: identical flat colours share one small tile, Gouraud faces get a small
  rasterised gradient tile, packed by the existing shelf packer next to the face TIM, then
  quantised by `pe_skin_quant` as today. The viewer (`pe_model_from_imp`) draws colours directly.
- B. Bake in the reader (a colour atlas in the Model's texture). Smaller change, but it breaks
  "readers stay faithful" and every consumer gets the lossy version.

Either way FF7's smooth shading becomes 16 colours per texture group on Aya; expect a slightly
banded look. Fine for chibi models; worth judging on Cloud's battle model.

**As built (A).** The colours live in the Model (v3: `PeImpFace.rgb`, `page = PE_IMP_PAGE_COLOUR`;
v3 is written only when a model has colour faces). The bake is shared, `pe_imp_bake_colour`, and
runs on a copy in the fit layer (so every builder target gets textured faces) and in
`pe_model_from_imp` (the viewer). One 4 x 4 tile per flat colour, one gradient tile per shaded
face, faces with the same corners sharing; tiles clustered by colour (24 clusters, a gap between
them) so the costume builder's 16-colour groups get like colours. A model with more than half a
page of shaded tiles (HICLOUD: 2,561 colour faces) is baked flat instead, each face its corners'
average, so it still fits a costume's 256 x 255.

## 4. Ids and targets

| asset | id | use |
|---|---|---|
| battle player | `ff7:battle/cloud` (naming table for BARRETT2-4, VINSENT2-3, HICLOUD) | costume (people), prop/enemy (Red XIII, Cait Sith) |
| field player | `ff7:field/cloud` | costume (chibi proportions: the rig fit scales limbs to Aya's, so it reads as "chibi Cloud on Aya's frame" — a preview will tell) |
| weapon | `ff7:weapon/cloud/01` (by slot, "Weapon 1 (Cloud)"; real names once a disc shows the order) | Wardrobe Weapons view, weapon looks |
| FF8 | `ff8:player/squall`, `ff8:weapon/...` | as above |

FF8's 32 weapons (`D<owner>W<nnn>.DAT`) are read: `pe_src_ff8_weapon.c` makes each a Model of the
weapon alone in the neutral frame (docs/IMPORT_MODELS.md), sized with its owner, and registers what
each one is (a gunblade is a gun and a melee weapon). FF7's do the same (above). Barret's gun-arms replace his forearm+hand, so they are described as worn. Non-human party members are
refused as costumes by the existing person check (with a reason), not special-cased.

Registered by `pe_src_ff7` (`pe_src_ff7_model.c`: both readers, the frame-0 pose, the remap; the
rig `ff7:battle/` and `ff7:field/` reuse Dino Crisis's values) and later a new `pe_src_ff8`.
Skeletons are matched by their parent list, one hand-made table each (battle: Cloud and HICLOUD,
Barret, Tifa, Aerith, Yuffie, Vincent, Cid; field: Cloud/Barret/Cid share one, Tifa, Aerith,
Yuffie, Vincent). A table entry is a bone, or the far end of a bone where a part has none of its
own (Barret's and Tifa's left hands). Bones no table lists (hair, ribbons, Vincent's cape strips,
Aerith's skirt) go with their nearest listed ancestor, or the waist. BARRETT2-4 and VINSENT2-3 are
byte-identical bodies to BARRETT and VINSENT (only animations differ) and are passed over. Other
layouts (enemies) are passed over quietly.

## 5. Tests

- `tests/pe_mod_ff7_model_test.c` (`mod-ff7-model`): made-up byte buffers (no disc data) for the battle section table,
  bone remap, mesh lists, the bounds refusals, the field part headers, and the pose bake.
- Model v3 save/load round trip and the costume builder's colour bake (fixture model).
- Weapons (`mod-ff7-model`): made-up weapon sections after the face in both forms, read through a
  made-up disc image, their ids, the repeated and faceless slots passed over, the frame (a turn,
  never a mirror: the faces still face out), describe, and a prop fit. `mod-weapon-hold` holds and
  packs a made-up one as Aya's handgun; `mod-weapon-view` checks describe and, with
  `PE_TEST_FF7_DISC`, lists and draws them.
- Disc tests gated on `PE_TEST_FF7_DISC` (Cloud battle and field import, fit as a costume), and
  with `PE_TEST_DISC` too, the costume builds (`PE_TEST_FF7_SKINS` keeps them somewhere).

## 6. Order of work

1. FF7 battle Cloud: reader, pose, remap, Model v3 colours, builder bake, Wardrobe preview. Done.
2. FF7 field Cloud: done; the FIELD.TDB face texture too.
3. The rest of FF7's party and naming tables: done (not Red XIII or Cait Sith). Weapons: read
   on made-up data, still to check on a disc.
4. FF8: IMG file table, the one-model-per-character pick, weapons.

Decided: colour option A. Still open: whether chibi field models should keep their proportions
(a prop-like costume) rather than being fitted onto Aya's skeleton, as they are now.
