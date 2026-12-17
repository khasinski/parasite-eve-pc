"""Optional visual checkpoints for imported-game battle tests.

The game's control channel writes the PPM and VRAM dump in the run's
temporary directory. No source artwork is needed in the test repository.
"""
import json
from pathlib import Path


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
        with path.with_suffix(".ppm").open("rb") as stream:
            if stream.readline().strip() != b"P6":
                raise ValueError(f"Invalid frame at {path}")
            width, height = map(int, stream.readline().split())
            if width <= 0 or height <= 0 or stream.readline().strip() != b"255":
                raise ValueError(f"Invalid framebuffer dimensions at {path}")
            if len(stream.read()) != width * height * 3:
                raise ValueError(f"Incomplete frame at {path}")
        with (Path(game.work) / "battle-frames.jsonl").open("a", encoding="utf-8") as log:
            print(json.dumps(dict(frame=path.name, vblank=game.vblank, start=start)), file=log)
