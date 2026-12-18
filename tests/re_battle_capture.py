"""Optional visual checkpoints for imported-game battle tests.

The game's control channel writes the PPM and VRAM dump in the run's
temporary directory. No source artwork is needed in the test repository.
"""
import json
from pathlib import Path


def read_frame(path):
    """Read the control channel's 8-bit RGB output."""
    with Path(path).open("rb") as stream:
        if stream.readline().strip() != b"P6":
            raise ValueError(f"Invalid frame at {path}")
        width, height = map(int, stream.readline().split())
        if width <= 0 or height <= 0 or stream.readline().strip() != b"255":
            raise ValueError(f"Invalid framebuffer dimensions at {path}")
        pixels = stream.read()
        if len(pixels) != width * height * 3:
            raise ValueError(f"Incomplete frame at {path}")
        return width, height, pixels


def compare_frames(before, after, region=None, threshold=0):
    """Count pixels whose largest channel difference exceeds the threshold."""
    width, height, a = read_frame(before)
    w, h, b = read_frame(after)
    if (w, h) != (width, height):
        raise ValueError("Frame sizes differ")
    x, y, w, h = region if region is not None else (0, 0, width, height)
    if min(x, y) < 0 or min(w, h) <= 0 or x+w > width or y+h > height:
        raise ValueError("Region must fit inside the frame")
    if not 0 <= threshold <= 255:
        raise ValueError("Threshold must be in [0, 255]")
    changed = 0
    for row in range(y, y+h):
        start = 3 * (row * width + x)
        for i in range(start, start + 3*w, 3):
            if any(abs(a[j] - b[j]) > threshold for j in range(i, i+3)):
                changed += 1
    return dict(changed=changed, pixels=w*h)


def capture_sequence(game, label, offsets):
    """Sample at increasing vblank offsets relative to the current control point."""
    start = game.vblank
    previous = -1
    for offset in offsets:
        if not isinstance(offset, int) or offset <= previous:
            raise ValueError("capture offsets must be increasing nonnegative integers")
        previous = offset
        remaining = start + offset - game.vblank
        if remaining > 0:
            game.adv(remaining)
        path = Path(game.work) / f"{label}-{offset:04d}"
        game.raw(f"capture {path}")
        read_frame(path.with_suffix(".ppm"))
        with (Path(game.work) / "battle-frames.jsonl").open("a", encoding="utf-8") as log:
            print(json.dumps(dict(frame=path.name, vblank=game.vblank, start=start)), file=log)


if __name__ == "__main__":
    import argparse

    parser = argparse.ArgumentParser(description="Compare two control-channel PPM captures")
    parser.add_argument("before")
    parser.add_argument("after")
    parser.add_argument("--region", nargs=4, type=int, metavar=("X", "Y", "WIDTH", "HEIGHT"))
    parser.add_argument("--threshold", type=int, default=0)
    args = parser.parse_args()
    print(json.dumps(compare_frames(args.before, args.after, args.region, args.threshold)))
