"""tools/hd_pack_map.py: another program's HD pictures mapped onto the originals' keys, nothing copied."""
import json
import os
import random
import sys
import tempfile
import unittest

sys.path.insert(0, os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "tools"))
import hd_pack_map as m  # noqa: E402

try:
    from PIL import Image, ImageDraw
except ImportError:  # the check needs Pillow, as the tool does
    Image = None


def scene(seed, size=(320, 240)):
    """A picture with large shapes, so the 4x version and the original agree after averaging."""
    rnd = random.Random(seed)
    img = Image.new("RGB", size, tuple(rnd.randrange(256) for _ in range(3)))
    d = ImageDraw.Draw(img)
    for _ in range(12):
        x0, y0 = rnd.randrange(size[0]), rnd.randrange(size[1])
        x1, y1 = x0 + rnd.randrange(20, 160), y0 + rnd.randrange(20, 120)
        d.rectangle((x0, y0, x1, y1), fill=tuple(rnd.randrange(256) for _ in range(3)))
    return img


@unittest.skipIf(Image is None, "Pillow is not installed")
class MapTest(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        root = self.tmp.name
        self.originals = os.path.join(root, "dump", "game")
        self.pack = os.path.join(root, "other mod")
        self.out = os.path.join(root, "hd-packs", "overlay")
        for key, seed in (("room/100/camera-00", 1), ("room/100/camera-01", 2), ("room/20b/camera-03", 3),
                          ("room/300/camera-00", 4)):
            path = os.path.join(self.originals, "background", key + ".png")
            os.makedirs(os.path.dirname(path), exist_ok=True)
            scene(seed).save(path)
        os.makedirs(os.path.join(self.pack, "bg", "deep"), exist_ok=True)
        # the other mod names its files its own way; the pictures are 4x and slightly changed
        for name, seed in (("bg/aa11.png", 1), ("bg/deep/x.png", 2), ("bg/zz.webp", 3)):
            hd = scene(seed).resize((1280, 960), Image.BICUBIC)
            ImageDraw.Draw(hd).line((0, 0, 1279, 959), fill=(255, 255, 255), width=2)
            hd.save(os.path.join(self.pack, name))
        scene(99).resize((1280, 960)).save(os.path.join(self.pack, "bg/unrelated.png"))
        scene(1, (400, 240)).save(os.path.join(self.pack, "bg/wide.png"))           # other shape
        scene(1).resize((160, 120)).save(os.path.join(self.pack, "bg/small.png"))   # smaller than the original
        scene(4).resize((1280, 960)).save(os.path.join(self.pack, "bg/room300.jpg"))  # the game reads no JPEG

    def tearDown(self):
        self.tmp.cleanup()

    def run_tool(self, *extra):
        return m.main(["--originals", self.originals, "--pack", self.pack, "--out", self.out,
                       "--id", "overlay", "--name", "Overlay", *extra])

    def read_map(self):
        rows = {}
        with open(os.path.join(self.out, "map.tsv"), encoding="utf-8") as f:
            for line in f:
                if line.startswith("#"):
                    continue
                kind, key, path = line.rstrip("\n").split("\t")
                rows[(kind, key)] = path
        return rows

    def test_maps_by_picture(self):
        self.assertEqual(self.run_tool(), 0)
        self.assertEqual(self.read_map(), {
            ("background", "room/100/camera-00"): "bg/aa11.png",
            ("background", "room/100/camera-01"): "bg/deep/x.png",
            ("background", "room/20b/camera-03"): "bg/zz.webp",
        })

    def test_manifest_points_at_the_pack_in_place(self):
        self.run_tool()
        with open(os.path.join(self.out, "hd-pack.json"), encoding="utf-8") as f:
            man = json.load(f)
        self.assertEqual(man["format"], 1)
        self.assertEqual(man["layout"], "map")
        self.assertEqual(man["games"], ["game"])
        self.assertEqual(man["base"], os.path.abspath(self.pack).replace(os.sep, "/"))
        # nothing copied: the map pack holds only its own three files
        self.assertEqual(sorted(os.listdir(self.out)), ["hd-pack.json", "map.tsv", "report.txt"])

    def test_report_names_the_rest(self):
        self.run_tool()
        with open(os.path.join(self.out, "report.txt"), encoding="utf-8") as f:
            report = f.read()
        self.assertIn("background/room/300/camera-00", report.split("# originals without a match")[1])
        self.assertIn("bg/room300.jpg", report.split("# files the game can't read")[1])
        self.assertIn("bg/unrelated.png", report.split("# pack pictures not used")[1])
        self.assertNotIn("bg/wide.png", report)       # other shape: never a candidate
        self.assertNotIn("bg/small.png", report)      # smaller than the original: never a candidate

    def test_one_picture_serves_one_original_unless_reuse(self):
        twin = os.path.join(self.originals, "background", "room/100/camera-09.png")
        scene(1).save(twin)
        self.run_tool()
        served = [k for k, p in self.read_map().items() if p == "bg/aa11.png"]
        self.assertEqual(len(served), 1)
        self.run_tool("--reuse")
        served = [k for k, p in self.read_map().items() if p == "bg/aa11.png"]
        self.assertEqual(len(served), 2)

    def test_strict_difference_matches_nothing(self):
        self.run_tool("--max-difference", "0")
        self.assertEqual(self.read_map(), {})

    def test_no_originals_is_an_error(self):
        with self.assertRaises(SystemExit):
            m.main(["--originals", os.path.join(self.tmp.name, "none"), "--pack", self.pack, "--out", self.out,
                    "--id", "x"])


if __name__ == "__main__":
    unittest.main()
