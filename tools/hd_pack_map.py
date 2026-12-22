#!/usr/bin/env python3
"""Map another program's HD pictures onto the names this mod's HD packs use (docs/HD_PACKS.md).

HD mods made for something else (a PC mod's folder, an emulator's texture replacements) name their
files their own way: by the PC game's paths, or by a hash of the texture as that emulator saw it. This
tool doesn't need to know any of those schemes. It compares pictures: the originals the game dumped
(PE_HD_DUMP=<folder>, one PNG per room camera, named by key) against every picture in the other pack,
and writes a small "map" pack that points each key at the matching file, where it already is.

    python3 tools/hd_pack_map.py --originals <dump>/re2 --pack "<the other mod's folder>" \\
        --out "<hd-packs>/my-overlay" --id my-overlay --name "RE:ENHANCE backgrounds"

Nothing is copied: the map pack holds hd-pack.json, map.tsv and a report, and its "base" is the other
pack's folder. Remove the other pack and the map pack serves nothing (the originals show).

Matching: same shape (within 1%), at least as large as the original; a 64-bit difference hash picks
candidates, then the mean colour difference of small thumbnails decides; each original takes its
closest picture under --max-difference, and a picture serves at most one original unless --reuse.
Needs Pillow (pip install pillow).
"""
from __future__ import annotations

import argparse
import json
import os
import sys
from dataclasses import dataclass, field

PICTURE_KINDS = ("background", "texture", "model_texture", "picture", "icon", "font")
# What the game reads (pe_hd_host.c): PNG, BMP, WebP. Other files in the pack are left out.
GAME_READS = (".png", ".bmp", ".webp")
THUMB = (32, 24)
HASH_BITS_MAX = 14


def _need_pillow():
    try:
        from PIL import Image  # noqa: F401
    except ImportError:
        sys.exit("hd_pack_map: needs Pillow (pip install pillow)")


@dataclass(eq=False)
class Picture:
    path: str              # absolute
    rel: str               # under its root, '/'-separated
    size: tuple
    dhash: int = 0
    thumb: bytes = b""
    kind: str = ""
    key: str = ""
    matched: list = field(default_factory=list)


def _fingerprint(img, ref_size):
    """dHash and RGB thumbnail of img, first brought to ref_size (the original's size) by area average."""
    from PIL import Image
    rgb = img.convert("RGB")
    if rgb.size != ref_size:
        rgb = rgb.resize(ref_size, Image.BOX)
    gray = rgb.convert("L").resize((9, 8), Image.BOX)
    px = gray.tobytes()
    bits = 0
    for y in range(8):
        for x in range(8):
            bits = (bits << 1) | (1 if px[y * 9 + x] > px[y * 9 + x + 1] else 0)
    thumb = rgb.resize(THUMB, Image.BOX).tobytes()
    return bits, thumb


def _walk(root, exts):
    for base, dirs, files in os.walk(root):
        dirs.sort()
        for name in sorted(files):
            if name.startswith("."):
                continue
            if os.path.splitext(name)[1].lower() in exts:
                full = os.path.join(base, name)
                yield full, os.path.relpath(full, root).replace(os.sep, "/")


def load_originals(root):
    from PIL import Image
    out = []
    for full, rel in _walk(root, (".png",)):
        parts = rel.split("/")
        if len(parts) < 2 or parts[0] not in PICTURE_KINDS:
            continue
        with Image.open(full) as img:
            p = Picture(full, rel, img.size)
            p.dhash, p.thumb = _fingerprint(img, img.size)
        p.kind = parts[0]
        p.key = "/".join(parts[1:])[: -len(".png")]
        out.append(p)
    return out


def _same_shape(a, b):
    return abs(a[0] * b[1] - b[0] * a[1]) * 100 <= max(a[0] * b[1], b[0] * a[1])


def _difference(a, b):
    return sum(abs(x - y) for x, y in zip(a, b)) / len(a)


def match(originals, pack_root, max_difference=16.0, reuse=False, log=print):
    """Each original's best picture in pack_root: {original: (Picture, difference)}, unused pictures,
    left-out files (formats the game doesn't read)."""
    from PIL import Image
    shapes = {}
    for o in originals:
        shapes.setdefault(o.size, []).append(o)
    candidates = []
    left_out = []
    for full, rel in _walk(pack_root, _AllExts()):
        ext = os.path.splitext(rel)[1].lower()
        if ext not in GAME_READS:
            if ext in (".dds", ".tga", ".jpg", ".jpeg", ".tif", ".tiff"):
                left_out.append(rel)
            continue
        try:
            with Image.open(full) as img:
                img.load()
                size = img.size
                for osize, group in shapes.items():
                    if not _same_shape(size, osize) or size[0] < osize[0]:
                        continue
                    pic = Picture(full, rel, size)
                    pic.dhash, pic.thumb = _fingerprint(img, osize)
                    candidates.append((osize, pic))
        except (OSError, ValueError) as err:
            log(f"skipped {rel}: {err}")
    best = {}
    for osize, pic in candidates:
        for o in shapes[osize]:
            if bin(o.dhash ^ pic.dhash).count("1") > HASH_BITS_MAX:
                continue
            d = _difference(o.thumb, pic.thumb)
            if d <= max_difference and (o.rel not in best or d < best[o.rel][1]):
                best[o.rel] = (pic, d)
    if not reuse:
        # a picture serves the original it is closest to
        owner = {}
        for rel, (pic, d) in best.items():
            if pic.path not in owner or d < owner[pic.path][1]:
                owner[pic.path] = (rel, d)
        best = {rel: v for rel, v in best.items() if owner[v[0].path][0] == rel}
    by_rel = {o.rel: o for o in originals}
    result = {by_rel[rel]: v for rel, v in best.items()}
    used = {v[0].path for v in result.values()}
    unused = sorted({pic.rel for _, pic in candidates if pic.path not in used})
    return result, unused, left_out


class _AllExts:
    def __contains__(self, item):
        return True


def write_pack(out_dir, pack_root, game, pack_id, name, author, version, priority, result, unmatched, unused,
               left_out):
    os.makedirs(out_dir, exist_ok=True)
    manifest = {
        "format": 1,
        "id": pack_id,
        "name": name or pack_id,
        "author": author,
        "version": version,
        "games": [game],
        "priority": priority,
        "layout": "map",
        "map": "map.tsv",
        "base": os.path.abspath(pack_root).replace(os.sep, "/"),
        "made_by": "tools/hd_pack_map.py",
    }
    with open(os.path.join(out_dir, "hd-pack.json"), "w", encoding="utf-8") as f:
        json.dump(manifest, f, indent=2)
        f.write("\n")
    rows = sorted((o.kind, o.key, pic.rel, d) for o, (pic, d) in result.items())
    with open(os.path.join(out_dir, "map.tsv"), "w", encoding="utf-8", newline="\n") as f:
        f.write("# kind\tkey\tpath under base (written by tools/hd_pack_map.py)\n")
        for kind, key, rel, _ in rows:
            f.write(f"{kind}\t{key}\t{rel}\n")
    with open(os.path.join(out_dir, "report.txt"), "w", encoding="utf-8", newline="\n") as f:
        f.write(f"matched {len(rows)}, originals without a match {len(unmatched)}, "
                f"pack pictures not used {len(unused)}, files the game can't read {len(left_out)}\n")
        f.write("\n# matched (difference: mean colour difference of thumbnails, 0..255)\n")
        for kind, key, rel, d in rows:
            f.write(f"{kind}/{key}\t{rel}\t{d:.1f}\n")
        f.write("\n# originals without a match\n")
        for o in sorted(unmatched, key=lambda o: o.rel):
            f.write(f"{o.kind}/{o.key}\n")
        f.write("\n# pack pictures not used\n")
        for rel in unused:
            f.write(rel + "\n")
        f.write("\n# files the game can't read (convert to PNG to use them)\n")
        for rel in left_out:
            f.write(rel + "\n")
    return rows


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--originals", required=True, help="the dump's folder for one game: <PE_HD_DUMP>/<game>")
    ap.add_argument("--pack", required=True, help="the other program's HD folder (used in place, never copied)")
    ap.add_argument("--out", required=True, help="the map pack's folder to write (put it in hd-packs/)")
    ap.add_argument("--id", required=True, help="the map pack's id")
    ap.add_argument("--name", default="")
    ap.add_argument("--author", default="")
    ap.add_argument("--version", default="")
    ap.add_argument("--game", default="", help="the store's game id (default: the originals folder's name)")
    ap.add_argument("--priority", type=int, default=0)
    ap.add_argument("--max-difference", type=float, default=16.0)
    ap.add_argument("--reuse", action="store_true", help="let one picture serve several originals")
    args = ap.parse_args(argv)
    _need_pillow()
    game = args.game or os.path.basename(os.path.normpath(args.originals))
    originals = load_originals(args.originals)
    if not originals:
        sys.exit(f"hd_pack_map: no originals under {args.originals} (run the game with PE_HD_DUMP set first)")
    result, unused, left_out = match(originals, args.pack, args.max_difference, args.reuse)
    unmatched = [o for o in originals if o not in result]
    rows = write_pack(args.out, args.pack, game, args.id, args.name, args.author, args.version, args.priority,
                      result, unmatched, unused, left_out)
    print(f"hd_pack_map: {len(rows)} of {len(originals)} originals matched; map pack in {args.out} "
          f"(report.txt lists the rest)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
