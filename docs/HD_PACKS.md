# HD packs

HD packs replace a game's pictures with larger versions without changing the game. They are for the
games RE-Play brings into Parasite Eve (RE2 first) and for any game added later: nothing in the format
or the loader names a game. PE1's own rooms have their own HD path (`docs/HD_BACKGROUNDS.md`).

What works today: **room pictures** (the backgrounds behind every RE-Play room, in the field and as a
battle backdrop, with their masks). The format already has the other kinds (textures, model textures,
pictures, icons, fonts, movies) so packs can carry them now; the game uses each kind once a consumer
for it is written. A picture with no HD version, or one that can't be used, shows the original.

This repository never carries anyone's HD pictures. A pack lives in the player's own folder.

## Where packs go

- `hd-packs/` beside the mod settings file (the same folder as the other mod data).
- Any folders in `PE_HD_PACKS`, separated by `;` (also `:` outside Windows).

Each entry is either one pack (a folder with `hd-pack.json`) or a folder of packs (each subfolder that
has `hd-pack.json`, in name order). The log names every pack found, what it serves, and why a folder was
left out.

## A pack

```
my-pack/
  hd-pack.json
  background/
    room/100/camera-00.png
    room/100/camera-01.webp
```

`hd-pack.json`:

```json
{
  "format": 1,
  "id": "my-pack",
  "name": "My HD backgrounds",
  "author": "Someone",
  "version": "1.0",
  "games": ["re2"],
  "priority": 0
}
```

| Field | Meaning |
| --- | --- |
| `format` | Must be 1. A pack with another number is listed with a note and serves nothing. |
| `id` | Short name; defaults to the folder's name. |
| `name`, `author`, `version` | Shown in the log. |
| `games` | The store's game ids this pack is for (`re2`, ...); one string or a list. Required. |
| `priority` | Higher wins when two packs have the same picture. Equal priority: the order found. |
| `layout` | `folders` (default) or `map`; other layouts can be added in code (`pe_hd_layout_register`). |
| `base` | Where the pictures are: a folder inside the pack, or a full path anywhere (`/...`, `C:/...`). Default: the pack itself. |
| `map` | For `layout: map`: the map file's name in the pack. Default `map.tsv`. |

### Kinds and keys

Every picture has a kind and a key. The kind is the first folder; the key is the rest of the path,
lower case, without the extension.

| Kind | Key | Read as |
| --- | --- | --- |
| `background` | `room/<room>/camera-<NN>`: the store's room name (`101` is stage 1, room 01) and camera number | PNG, WebP, BMP |
| `texture`, `model_texture`, `picture`, `icon`, `font` | kept for later consumers | PNG, WebP, BMP |
| `movie` | kept for a later consumer | MP4, WebM, MKV, AVI |

When a folder has the same key in several formats, WebP wins, then PNG, then BMP. Files starting with
a dot and files whose key ends in `.ref` are ignored.

### Map layout

A pack can point at pictures it doesn't hold, so another mod's folder can be used where it is:

```
# kind <tab> key <tab> path under base
background	room/100/camera-00	bg/aa11.png
```

Paths must stay under `base` (no leading `/`, no `..`, no `\`). The first line for a key wins; lines
that break a rule are skipped and counted in the log.

## Lookup order

For a picture, the packs are asked in order: highest `priority` first, then the order they were found
(`PE_HD_PACKS` before `hd-packs/`, folders in name order). The first pack for that game that has the
key serves it. If none does, or the picture can't be read or doesn't fit, the original shows. A pack
can be turned off in code (`pe_hd_set_pack_enabled`) and the next one serves.

## Picture size

An HD picture must have the original's shape (within 1%). Any size works: it is brought to 4 times the
original (exact copy at 4x, averaged when larger, smoothed when smaller). Largest side 8192.

## What the game needs

- Internal resolution 2x or higher (`--internal-resolution 2` or the scale setting). At 1x the original
  shows (said once in the log).
- The GPU renderer. HD tiles are turned on while an HD room picture shows and back off after.
- Each HD pixel shows only where the original texel is still what it was when the picture loaded, so a
  room that changes part of its picture shows the original there. Line moves and scrolling backgrounds
  show the original for the whole frame.

## Using another program's HD mod

Packs made for other programs name their files their own way: a PC mod by its own paths (for example
RE:ENHANCE for Classic REbirth), an emulator by a hash of the texture as it saw it (DuckStation's
`textures/<serial>/replacements`, Dolphin's `Load/Textures`). These names can't be turned into ours
reliably, so the pictures are matched by look:

1. Dump the originals: run the game with `PE_HD_DUMP=<folder>` and visit the rooms. Each room picture
   is written once as `<folder>/<game>/background/room/<room>/camera-<NN>.png`.
2. Map the other mod's pictures:

   ```
   python3 tools/hd_pack_map.py --originals <folder>/re2 --pack "<the other mod's folder>" \
       --out "<hd-packs>/my-overlay" --id my-overlay --name "Overlay"
   ```

   It writes a map pack (`hd-pack.json`, `map.tsv`, `report.txt`) whose `base` is the other mod's
   folder. Nothing is copied. `report.txt` lists each match and its difference, the originals without a
   match, the pictures not used, and files the game can't read (DDS, TGA, JPEG: convert them to PNG
   and map again). Needs Pillow.

   Matching: same shape, at least as large as the original, a difference hash to find candidates,
   then the mean colour difference of small thumbnails (`--max-difference`, default 16 of 255). A
   picture serves one original unless `--reuse`.

A folder that looks like another program's pack (`replacements`, `dumps`, `vram-write-*`,
`texupload-*`, `texpage-*`, `tex1_*`) is named in the log with a pointer to this page.

## Code

| File | What |
| --- | --- |
| `mods/host/pe_hd_pack.{h,c}` | Format, layouts, lookup; no file reads during a lookup. Check: `mod-hd-pack`. |
| `mods/host/pe_hd_tiles.{h,c}` | An HD picture cut into the GPU's HD tiles over its native picture. Check: `mod-hd-tiles`. |
| `mods/host/pe_hd_host.{h,c}` | Folders, reading pictures (SDL; WebP when built in), dump mode. |
| `mods/pe_re_play/hosts/pe1/pe_re_hd.{h,c}` | RE-Play's room pictures on the PE1 host. |
| `tools/hd_pack_map.py` | Matching another mod's pictures. Check: `mod-hd-pack-map`. |

A new kind needs a consumer that asks `pe_hd_find(game, kind, key, &hit)` and reads `hit.path`. A new
layout needs `pe_hd_layout_register` with an `index` function that adds (kind, key, path) entries.

Not done yet: everything except room pictures; masks and room pictures are only checked in tests, not
yet on a disc (see `docs/RE_PLAY_PLAYTEST.md`, "Tests waiting on a disc").
