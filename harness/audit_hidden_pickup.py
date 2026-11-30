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


def _apply_pre_vars(session: Session, pre_vars: list | None) -> None:
    if not pre_vars:
        return
    for spec in pre_vars:
        if len(spec) == 2:
            word, value = int(spec[0]), int(spec[1])
            places.set_var(session, word, value)
        elif len(spec) == 3:
            word, mask, mode = int(spec[0]), int(spec[1]), str(spec[2])
            cur = places.get_var(session, word)
            if mode == "set":
                places.set_var(session, word, cur | mask)
            elif mode == "clear":
                places.set_var(session, word, cur & ~mask)
            else:
                raise ValueError(f"Unknown pre_vars mode {mode!r}")


def _flag_triggered(session: Session, word: int | None, mask: int,
                    before_val: int, expect_clear: bool) -> bool:
    if word is None or not mask:
        return False
    now_val = places.get_var(session, word)
    if expect_clear:
        return ((before_val & ~now_val) & mask) == mask
    return ((now_val & ~before_val) & mask) == mask


def capture(args: argparse.Namespace) -> tuple[Path, dict]:
    args.output.mkdir(parents=True, exist_ok=True)
    run = Path(tempfile.mkdtemp(prefix="hidden-pickup-", dir=args.output))
    ini = "Manage mods/All mods=1\nPE Enhancements/Combat/Battle frequency=3\n"
    save_path = Path(getattr(args, "save", None))
    pre_vars = getattr(args, "pre_vars", None)
    pre_give = getattr(args, "pre_give", None)
    watch_word = getattr(args, "watch_word", None)
    watch_mask = getattr(args, "watch_mask", 0)
    expect_clear = bool(getattr(args, "expect_clear", False))
    expected_item = getattr(args, "item", None)
    with Session(args.exe.resolve(), run / "session", cards=[save_path],
                 disc1=args.disc1.resolve(), disc2=args.disc2.resolve(), mods_ini=ini) as session:
        flows.load_save(session, flows.slot_of(save_path))
        session.command(f"set-day {args.day}")
        _apply_pre_vars(session, pre_vars)
        if places.room(session)["map"] == args.room:
            # Warp out and back so room init scripts observe clean pre_vars.
            places.warp(session, 61 if args.room != 61 else 60, args.story)
            _apply_pre_vars(session, pre_vars)
        here = places.warp(session, args.room, args.story)
        _apply_pre_vars(session, pre_vars)
        for item_id in (pre_give or ()):
            session.command(f"give {int(item_id):X}")
        places.place(session, args.x << 16, args.z << 16)
        before = script_bank(session)
        initial_bag = bag(session)
        watch_before = places.get_var(session, watch_word) if watch_word is not None else 0
        approach = session.state.player["position"]
        session.shot("before")
        for _ in range(24):
            session.press(args.move, hold=4, after=1)
            session.press("cross", hold=3, after=6)
            if places.room(session)["map"] != args.room:
                raise RuntimeError("The approach exited the source room.")
            got_item = expected_item is not None and bag(session)[expected_item] > initial_bag[expected_item]
            got_flag = _flag_triggered(session, watch_word, watch_mask, watch_before, expect_clear)
            if got_item or got_flag:
                break
        else:
            raise RuntimeError("The expected item/flag never changed.")
        inspect = session.state.player["position"]
        for step in range(24):
            if places.room(session)["free"]:
                break
            btn = "cross" if step % 3 != 2 else "circle"
            session.press(btn, hold=2, after=10)
        session.shot("after")
        after = script_bank(session)
        changes = [{"word": i, "before": f"0x{a:08X}", "after": f"0x{b:08X}",
                    "set_mask": f"0x{b & ~a:08X}", "cleared_mask": f"0x{a & ~b:08X}"}
                   for i, (a, b) in enumerate(zip(before, after)) if a != b]
        report = {"status": "needs-review", "room": here,
                  "expected_slot_value": hex(expected_item) if expected_item is not None else None,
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
    parser.add_argument("--item", type=lambda value: int(value, 0), default=None,
                        help="Expected inventory slot value (optional for stack-merging pickups)")
    args = parser.parse_args()
    path, _ = capture(args)
    print(path)


if __name__ == "__main__":
    main()
