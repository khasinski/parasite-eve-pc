# Custom models

Your own 3D model of a person, as a `.glb` file, becomes a costume.

## Adding one

1. Open **F1 > Import > Open the folder** and put the `.glb` there, loose or one folder deep.
2. Choose **Scan again** (the first scan also runs by itself when you open Import).
3. The costume appears in the Wardrobe under **Custom**, named after the file.

The file stays where you put it. Change it and scan again to rebuild the costume. Take it out, and the
costume it made stays. A file that can't be used is reported on the page (**Last scan**) and in the log,
with the reason. Two files with the same name, in two folders, would be one model: only one of them
is read, and the page asks you to rename the other.

## What the model needs

| | |
|---|---|
| File | glTF 2.0 binary (`.glb`), textures inside, no Draco or meshopt compression |
| Pose | Standing, arms out (a T or A pose), any size, facing any way |
| Skeleton | Rigged: hips, head, and upper arm, forearm, hand, thigh, shin and foot on each side |
| Faces | For Parasite Eve, about 4,500 triangles or fewer. The game says how many it has room for when a model has too many |
| Textures | PNG or JPEG, base colour only |

Joints are found by name (Mixamo, Blender and Rigify, Unreal, Biped, VRM, Character Creator, Meshy), and
by where they are when the names say nothing. Fingers, toes, hair and skirt bones go with the nearest joint
above them. A model straight from an AI generator usually has no skeleton and hundreds of thousands of
triangles: reduce it and rig it first (Blender's Decimate, then Mixamo, for example).

## What to expect

- **Rigid parts.** The body is 15 solid pieces, as the game's own characters are. Each triangle belongs to
  one joint; only the edges between pieces stretch when it bends, and a long skirt is split between the legs.
- **Small textures.** All of a model's pictures share at most 1024 x 256 texels, so a 2048 x 2048 texture
  comes out several times coarser. Less unused picture and mirrored halves leave more for the rest.
- **Few colours.** Parasite Eve's costumes have 16 colours per piece of texture.
- **Base colour only.** Normal, roughness and glow maps are not used, nor are animations, shape keys or
  double-sided materials (give thin cloth a back of its own).
- **The neck joint** belongs to the head, and the shoulders to the chest.

Check the terms a model came with before you share a pack made from it.

## How it is put together

```
 .glb ──> reader ──> PeImpMesh ──> person ──> PeImpModel ──> fit layer ──> costume builder ──> pack
          (format)   (neutral)     (15 bones,  (what every    (one use)     (the game's)
                                    one atlas)  source makes)
```

Everything up to the costume builder is free of any game. It lives in `mods/import/model/` (the build
checks that no game is named there), and `mods/pe_src_glb/` registers it with the importer as it would
another game's discs. Leave `pe_src_glb` out of `PE_MOD_LIST` and none of it is linked. `mod-glb`
builds it with the importer core alone, no game.

| To add | Write |
|---|---|
| **A file format** (FBX, VRM...) | A reader that fills a `PeImpMesh` (`pe_imp_mesh.h`, checked by `pe_imp_mesh_check`), and a source mod like `pe_src_glb.c`: `pe_imp_add_loose("*.ext")` and a `PeImpReader` |
| **A picture format** | `pe_imp_add_picture_decoder` |
| **A tool's bone names** | `pe_imp_bones_add_name("cabeza", PE_BONE_HEAD)` |
| **A game to wear them** | Its costume builder, the same one it needs for any imported character: a `PeWardrobeSkinPacker` for the Wardrobe, or an importer target (`pe_imp_add_target`) of its own. It gets a checked `PeImpModel` on the person rig |
| **A game that draws full models** | A target that reads the `PeImpMesh` itself: smooth weights, full-colour pictures and every joint are in it |
| **Something other than a person** (a weapon, a monster) | A converter beside `pe_imp_person.c` from `PeImpMesh` to `PeImpModel` |

Limits are the caller's to set: `PeImpPersonOptions` has the height, the pages to fill and the widest piece
of texture. A game whose costumes have 256 colours can ask for larger pieces.

An automatic entry may end in `*` (`custom:player/*`): it means every catalogued model that starts so.

## Tests

- `mod-glb`: made-up models, no disc. Names, placement, colours at the seams, refusals, thousands of broken
  files. `PE_TEST_GLB=<file>` also reports on a file of yours.
- `mod-glb-costume`: a file to a finished costume, measured in the game's own animations, its colours read
  back from the finished files. Needs
  `PE_TEST_DISC`; `PE_TEST_GLB=<file>` builds and measures yours too.
