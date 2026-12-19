"""Offline checks for imported battle captures."""
import tempfile
import unittest
from pathlib import Path

from re_battle_capture import capture_sequence, compare_frames


class CaptureTests(unittest.TestCase):
    def setUp(self):
        directory = tempfile.TemporaryDirectory()
        self.addCleanup(directory.cleanup)
        self.work = Path(directory.name)
        self.a = self.work / "a.ppm"
        self.b = self.work / "b.ppm"
        self.a.write_bytes(b"P6\n2 2\n255\n" + bytes(12))
        self.b.write_bytes(b"P6\n2 2\n255\n" + bytes(6) + bytes([1, 0, 0, 0, 5, 9]))

    def test_crop_and_noise(self):
        self.assertEqual(compare_frames(self.a, self.b), dict(changed=2, pixels=4))
        self.assertEqual(compare_frames(self.a, self.b, (0, 1, 2, 1), 1), dict(changed=1, pixels=2))
        self.assertEqual(compare_frames(self.a, self.b, (1, 0, 1, 1))["changed"], 0)
        self.assertEqual(compare_frames(self.a, self.b, threshold=9)["changed"], 0)

    def test_bad_inputs(self):
        for region in [(-1, 0, 1, 1), (1, 1, 2, 1), (0, 0, 0, 1)]:
            with self.assertRaises(ValueError):
                compare_frames(self.a, self.b, region)
        for data in [b"P6\n1 1\n255\nabc", b"P6\n2 2\n255\nabc"]:
            self.b.write_bytes(data)
            with self.assertRaises(ValueError):
                compare_frames(self.a, self.b)

    def test_capture_timing(self):
        self.vblank = 100
        self.adv = lambda ticks: setattr(self, "vblank", self.vblank + ticks)
        self.raw = lambda command: Path(command.split(" ", 1)[1] + ".ppm").write_bytes(self.a.read_bytes())
        capture_sequence(self, "opening", (0, 8, 30))
        self.assertEqual(self.vblank, 130)
        self.assertEqual(len((self.work / "battle-frames.jsonl").read_text().splitlines()), 3)
