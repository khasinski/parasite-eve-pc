"""Inventory Better AI adapter candidates from a player's own PE disc image."""

from __future__ import annotations

import argparse
from collections import defaultdict
import json
from pathlib import Path
import re
import sys

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "localization"))

from petext.disc import Game
from petext.script import Instr, opcodes, task_block, walk


def roster() -> dict[int, set[tuple[int, str, bool]]]:
    text = (ROOT / "mods/pe_collection/pe_collection_data.h").read_text(encoding="utf-8")
    entries = re.findall(r'\{ "([^"]+)", ([01]), ([01]),', text)
    result = defaultdict(set)
    for room, model, index in re.findall(r"\{\s*(\d+), 0x[\da-fA-F]+, (\d+), (\d+) \}", text):
        name, ex, boss = entries[int(index)]
        if boss == "0":
            result[int(room)].add((int(model), name, ex == "1"))
    return result


def standard_attack_count(script: list[Instr]) -> int:
    records = {
        op.imm(0)
        for op in script
        if op.op in (112, 183) and op.imm(2) in (6, 8, 10, 12, 14)
        and op.imm(3) == op.imm(2) + 1 and op.imm(0) is not None
    }
    return len({op.imm(0) for op in script if op.op == 100 and op.imm(0) in records})


def waypoint_candidates(script: list[Instr]) -> list[dict]:
    candidates = []
    base = script[0].at
    for index, op in enumerate(script):
        if op.op != 226 or len(op.args) != 5 or op.modes[:2] != (1, 1):
            continue
        # A polygon test of an actor's current position is not a waypoint.
        # A subsequent matching destination consumer is evidence for review.
        consumer = next(
            (later for later in script[index + 1:index + 14]
             if later.op in (68, 219) and later.modes[:2] == (1, 1)
             and later.args[:2] == op.args[:2]),
            None,
        )
        if consumer:
            candidates.append({
                "polygon_test_word": (op.at - base) // 2,
                "consumer_word": (consumer.at - base) // 2,
                "polygon_word": op.imm(3),
            })
    return candidates


def range_candidates(script: list[Instr]) -> list[dict]:
    candidates = []
    base = script[0].at
    by_word = {(op.at - base) // 2: index for index, op in enumerate(script)}
    for distance, compare, fallback, jump in zip(script, script[1:], script[2:], script[3:]):
        if (distance.op, compare.op, fallback.op, jump.op) != (84, 9, 5, 0):
            continue
        threshold = compare.imm(3)
        if (distance.imm(0) != 0 or compare.imm(0) != 10 or not threshold
                or distance.modes[2] != 1 or compare.modes[2] != 1
                or compare.args[2] != distance.args[2]
                or compare.modes[1] != fallback.modes[0] or compare.args[1] != fallback.args[0]):
            continue
        destination = by_word.get(jump.imm(0))
        if destination is None or fallback.imm(1) not in by_word:
            continue
        if not any(op.op == 100 and op.imm(0) is not None for op in script[destination:destination + 32]):
            continue
        candidates.append({
            "jump_word": (jump.at - base) // 2,
            "attack_branch_word": jump.imm(0),
            "fallback_word": fallback.imm(1),
            "native_threshold_fixed": threshold,
        })
    return candidates


def approved_waypoint(script: list[Instr], name: str, ex: bool) -> dict | None:
    """Match reviewed blocks from a polygon check through native steering."""
    if name == "Slime":
        start, polygon, retry = (2794, 3734, 1984) if ex else (2890, 3830, 2080)
        expected = [
            (226, (26, 27, 7, polygon, 28), (1, 1, 0, 0, 1)),
            (9, (11, 0, 28, 0), (0, 3, 1, 0)),
            (5, (0, start + 48), (3, 0)),
            (10, (29, 99), (1, 0)),
            (0, (retry,), (0,)),
            (40, (17, 6), (1, 0)),
            (203, (26, 27, 23), (1, 1, 1)),
            (9, (18, 0, 9, 2), (0, 3, 1, 0)),
            (219, (26, 27, 0), (1, 1, 3)),
        ]
    elif name in ("Rat", "Gold Rat") and ex:
        start = 3782
        expected = [
            (226, (22, 23, 7, 4104, 24), (1, 1, 0, 0, 1)),
            (9, (11, 0, 24, 0), (0, 3, 1, 0)),
            (5, (0, 3830), (3, 0)),
            (10, (25, 99), (1, 0)),
            (0, (2972,), (0,)),
            (40, (13, 6), (1, 0)),
            (203, (22, 23, 19), (1, 1, 1)),
            (46, (4,), (0,)),
            (219, (22, 23, 9), (1, 1, 1)),
        ]
    elif name == "Fly":
        start, polygon, retry = (4030, 4908, 3220) if ex else (4126, 5004, 3316)
        expected = [
            (226, (26, 27, 7, polygon, 28), (1, 1, 0, 0, 1)),
            (9, (11, 0, 28, 0), (0, 3, 1, 0)),
            (5, (0, start + 48), (3, 0)),
            (10, (29, 99), (1, 0)),
            (0, (retry,), (0,)),
            (40, (18, 6), (1, 0)),
            (203, (26, 27, 23), (1, 1, 1)),
            (219, (26, 27, 7), (1, 1, 1)),
        ]
    elif name == "Spider" and not ex:
        start = 5308
        expected = [
            (226, (23, 24, 7, 5440, 25), (1, 1, 0, 0, 1)),
            (9, (11, 0, 25, 0), (0, 3, 1, 0)),
            (5, (0, 5356), (3, 0)),
            (10, (30, 99), (1, 0)),
            (0, (4330,), (0,)),
            (40, (2, 6), (1, 0)),
            (203, (23, 24, 17), (1, 1, 1)),
            (46, (4,), (0,)),
            (219, (23, 24, 64), (1, 1, 0)),
        ]
    else:
        return None
    for index, op in enumerate(script):
        if (op.at - script[0].at) // 2 != start:
            continue
        block = script[index:index + len(expected)]
        if [(op.op, op.args, op.modes) for op in block] == expected:
            return {"word": start, "operands": list(expected[0][1])}
        break
    return None


def approved_range(script: list[Instr], name: str, ex: bool) -> dict | None:
    if name != "Spider" or not script:
        return None
    shift = 140 if ex else 0
    jump, attack, fallback = (word - shift for word in (1684, 2038, 1690))
    candidate = {
        "jump_word": jump,
        "attack_branch_word": attack,
        "fallback_word": fallback,
        "native_threshold_fixed": 330 * 65536,
    }
    if candidate not in range_candidates(script):
        return None
    base = script[0].at
    attack_ops = [op for op in script if attack <= (op.at - base) // 2 <= attack + 54]
    expected = [
        (101, ()), (40, (2, 9)), (40, (2, 1)), (40, (2, 2)),
        (24, (11,)), (24, (12,)), (75, (0, 0, 128)), (195, ()),
        (100, (0, 1)),
    ]
    return candidate if [(op.op, op.args) for op in attack_ops] == expected else None


def audit(game: Game) -> dict:
    valid = opcodes(ROOT)
    catalog = roster()
    rows = []
    for room, models in sorted(catalog.items()):
        data = game.room(room)
        if data is None:
            raise ValueError(f"M{room:03} has no room data")
        decoded, _ = walk(task_block(data.data), valid)
        scripts = defaultdict(list)
        for op in decoded:
            scripts[op.script].append(op)
        for model, name, ex in sorted(models):
            script = scripts.get(model, [])
            rows.append({
                "room": room,
                "model": model,
                "enemy": name,
                "ex": ex,
                "standard_attack_records": standard_attack_count(script),
                "waypoint_candidates": waypoint_candidates(script) if script else [],
                "range_candidates": range_candidates(script) if script else [],
                "approved_waypoint": approved_waypoint(script, name, ex) if script else None,
                "approved_range": approved_range(script, name, ex),
            })
    return {
        "rooms": len(catalog),
        "combinations": len(rows),
        "standard_attack_combinations": sum(row["standard_attack_records"] > 0 for row in rows),
        "waypoint_candidate_combinations": sum(bool(row["waypoint_candidates"]) for row in rows),
        "range_candidate_combinations": sum(bool(row["range_candidates"]) for row in rows),
        "approved_waypoint_combinations": sum(bool(row["approved_waypoint"]) for row in rows),
        "approved_range_combinations": sum(bool(row["approved_range"]) for row in rows),
        "note": "Only approved layout matches emit runtime registrations.",
        "actors": rows,
    }


def waypoint_header(report: dict) -> str:
    lines = ["/* Generated by tools/better_ai_audit.py from reviewed native decision points. */"]
    for actor in report["actors"]:
        profile = actor["approved_waypoint"]
        if profile:
            values = [actor["room"], actor["model"], profile["word"], *profile["operands"]]
            lines.append(f'PE_AI_WAYPOINT({", ".join(map(str, values))})')
        profile = actor["approved_range"]
        if profile:
            values = [actor["room"], actor["model"], profile["jump_word"] - 8,
                      profile["attack_branch_word"], profile["fallback_word"],
                      profile["native_threshold_fixed"] // 65536]
            lines.append(f'PE_AI_RANGE({", ".join(map(str, values))})')
    if len(lines) == 1:
        raise ValueError("no approved waypoints found")
    return "\n".join(lines) + "\n"


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("disc", type=Path, help="Parasite Eve USA Disc 1 image")
    parser.add_argument("--out", type=Path, help="Write JSON here instead of stdout")
    parser.add_argument("--waypoint-header", type=Path, help="Emit the reviewed waypoint registrations")
    options = parser.parse_args()
    game = Game(options.disc)
    try:
        if game.exe_name != "SLUS_006.62":
            parser.error("this audit uses the USA Disc 1 catalog")
        findings = audit(game)
    finally:
        game.disc.f.close()
    if options.waypoint_header:
        options.waypoint_header.write_text(waypoint_header(findings), encoding="utf-8")
    report = json.dumps(findings, indent=2) + "\n"
    if options.out:
        options.out.write_text(report, encoding="utf-8")
    else:
        print(report, end="")


if __name__ == "__main__":
    main()
