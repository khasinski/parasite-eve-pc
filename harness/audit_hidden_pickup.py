"""Capture a proposed hidden pickup with the PE headless harness.

Use a clean USA save and an already identified walkable approach. The report
is evidence for reviewing a catalog entry. Inspect the screenshots and confirm
which flag belongs to the pickup before authoring the entry.
"""
from __future__ import annotations

import argparse
from collections import Counter
import json
from pathlib import Path
import struct
import tempfile

from pedebug import flows, places
from pedebug.game import Session

SCRIPT_BANK_OFFSET = 0x13E4
SCRIPT_BANK_WORDS = 512


def script_bank(session: Session) -> tuple[int, ...]:
    _, block = session.save_block()
    return struct.unpack_from(f"<{SCRIPT_BANK_WORDS}I", block, SCRIPT_BANK_OFFSET)


def bag(session: Session) -> Counter[int]:
    return Counter(int(slot, 16) for slot in session.command("bag").split()[2].split(",")
                   if slot != "0")


def capture(args: argparse.Namespace) -> tuple[Path, dict]:
    args.output.mkdir(parents=True, exist_ok=True)
    run = Path(tempfile.mkdtemp(prefix="hidden-pickup-", dir=args.output))
    ini = "Manage mods/All mods=1\nPE Enhancements/Combat/Battle frequency=3\n"
    with Session(args.exe.resolve(), run / "session", cards=[args.save],
                 disc1=args.disc1.resolve(), disc2=args.disc2.resolve(), mods_ini=ini) as session:
        flows.load_save(session, flows.slot_of(args.save))
        session.command(f"set-day {args.day}")
        here = places.warp(session, args.room, args.story)
        places.place(session, args.x << 16, args.z << 16)
        before = script_bank(session)
        initial_bag = bag(session)
        approach = session.state.player["position"]
        session.shot("before")
        for _ in range(24):
            session.press(args.move, hold=4, after=1)
            session.press("cross", hold=3, after=6)
            if places.room(session)["map"] != args.room:
                raise RuntimeError("The approach exited the source room.")
            if bag(session)[args.item] > initial_bag[args.item]:
                break
        else:
            raise RuntimeError("The expected item never appeared in the bag.")
        inspect = session.state.player["position"]
        for _ in range(6):
            session.press("cross", hold=2, after=8)
        session.shot("after")
        after = script_bank(session)
        changes = [{"word": i, "before": f"0x{a:08X}", "after": f"0x{b:08X}",
                    "set_mask": f"0x{b & ~a:08X}", "cleared_mask": f"0x{a & ~b:08X}"}
                   for i, (a, b) in enumerate(zip(before, after)) if a != b]
        report = {"status": "needs-review", "room": here, "expected_slot_value": hex(args.item),
                  "approach_fixed": approach, "inspect_fixed": inspect,
                  "script_bank_changes": changes}
        session.save_inputs()
        path = run / "pickup.json"
        path.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
        return path, report



def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("exe", "save", "disc1", "disc2", "output"):
        parser.add_argument(name, type=Path)
    parser.add_argument("--room", type=int, required=True)
    parser.add_argument("--day", type=int, required=True)
    parser.add_argument("--story", type=lambda value: int(value, 0), required=True)
    parser.add_argument("--x", type=int, required=True, help="Approach X in native world units")
    parser.add_argument("--z", type=int, required=True, help="Approach Z in native world units")
    parser.add_argument("--move", choices=("up", "down", "left", "right"), required=True)
    parser.add_argument("--item", type=lambda value: int(value, 0), required=True,
                        help="Expected inventory slot value from the debug bag command")
    args = parser.parse_args()
    path, _ = capture(args)
    print(path)

if __name__ == "__main__":
    main()
