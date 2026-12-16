# Aya's body parts

Aya has four bodies, and a part number means something different on each. Part 18 (`0x12`), which the
game ties every weapon to, is the grip in her right hand on two of them, her **left foot** in the
opening's long dress and her **right forearm** when transformed.

In code, use the names in `mods/pe_wardrobe/adapters/pe1/pe1_bodies.h`, never a bare number:
`pe1_body_of` says which body a model is, and `hand_r`, `foot_l` and the rest give the part.

- Left and right are hers, not the viewer's.
- A joint or grip is never drawn. It only turns or places what hangs from it.
- Costumes built on her, and the T-shirt, use the usual body.
- The grip never moves in her hand (one move, `0x0D`, turns it 10 degrees), so where a body has no
  grip, `pe1_body_grip_to_hand` gives the same place from the hand.

`test-mod-aya-bodies` checks these names against the models on the disc (`PE_TEST_DISC`).

| Part | Usual | Evening dress | Long dress | Transformed |
| --- | --- | --- | --- | --- |
| Outfit bank | 12, 13 | 10 | 11 | 14 |
| `PE.IMG` entry | 20 | 18 | 19 | 22 |
| 0 | root | root | root | root |
| 1 | chest | chest | chest | chest |
| 2 | left shoulder joint | left shoulder joint | left shoulder joint | left shoulder joint |
| 3 | left shoulder | left shoulder | left shoulder | left shoulder |
| 4 | left upper arm | left upper arm | left upper arm | left upper arm |
| 5 | left forearm | left forearm | left forearm | left forearm |
| 6 | left hand | left hand | left hand | left hand |
| 7 | left grip joint | left grip joint | neck | left wing joint |
| 8 | left grip | left grip | head | left wing |
| 9 | left grip end | left grip end | right shoulder joint | neck |
| 10 | neck | neck | right shoulder | head |
| 11 | head | head | right upper arm | left hair |
| 12 | right shoulder joint | right shoulder joint | right forearm | left hair end |
| 13 | right shoulder | right shoulder | right hand | right hair |
| 14 | right upper arm | right upper arm | hips | right hair end |
| 15 | right forearm | right forearm | left hip joint | right shoulder joint |
| 16 | right hand | right hand | left thigh | right shoulder |
| 17 | right grip joint | right grip joint | left shin | right upper arm |
| **18** | **right grip** | **right grip** | **left foot** | **right forearm** |
| 19 | right grip end | right grip end | right hip joint | right hand |
| 20 | hips | hips | right thigh | right wing joint |
| 21 | left hip joint | left hip joint | right shin | right wing |
| 22 | left thigh | left thigh | right foot | hips |
| 23 | left shin | left shin |  | left hip joint |
| 24 | left foot | left foot |  | left thigh |
| 25 | right hip joint | right hip joint |  | left shin |
| 26 | right thigh | right thigh |  | left foot |
| 27 | right shin | right shin |  | right hip joint |
| 28 | right foot | right foot |  | right thigh |
| 29 |  | skirt joint |  | right shin |
| 30 |  | skirt panel |  | right foot |
