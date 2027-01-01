"""Inventory Better AI adapter candidates from a player's own PE disc image."""

from __future__ import annotations

import argparse
from collections import defaultdict
import hashlib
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


def constant_locals(script: list[Instr]) -> dict[int, set[int]]:
    """Actor variables the script only ever sets to immediate values, and those values (with 0,
    which they start at). Any use not known to be a plain read may write, and rules one out."""
    reads = {5: (0,), 9: (2, 3), 10: (1,), 29: (0, 1)}
    values, unknown = defaultdict(lambda: {0}), set()
    for op in script:
        for index, (arg, mode) in enumerate(zip(op.args, op.modes)):
            if mode != 1:
                continue
            if op.op == 10 and index == 0 and op.imm(1) is not None:
                values[arg].add(op.imm(1))
            elif index not in reads.get(op.op, ()):
                unknown.add(arg)
    return {local: known for local, known in values.items() if local not in unknown}


def reachable_words(script: list[Instr]) -> set[int]:
    """Words of the script that can run. The engine only enters a script at its start or at a word
    one of its own opcodes names, so follow those, and skip a switch case whose variable never
    takes that value."""
    targets = {0: 0, 5: 1, 18: 0, 20: 1, 29: 2}  # opcode -> argument naming a script word
    ends = (0, 32)                               # jump, end of node
    base = script[0].at
    words = [(op.at - base) // 2 for op in script]
    by_word = {word: index for index, word in enumerate(words)}
    constants = constant_locals(script)
    pending, seen = [0], set()
    while pending:
        index = pending.pop()
        while index < len(script) and index not in seen:
            seen.add(index)
            op = script[index]
            if op.op in targets:
                target = op.imm(targets[op.op])
                if target is None:
                    return set(words)  # computed address: anything may run
                if target in by_word:
                    pending.append(by_word[target])
            if op.op in ends:
                break
            if op.op == 29 and op.modes[0] == 1 and op.imm(1) is not None and \
                    op.args[0] in constants and op.imm(1) not in constants[op.args[0]]:
                break  # this case never matches, so the branch is always taken
            index += 1
    return {words[index] for index in seen}


def standard_attack_count(script: list[Instr]) -> int:
    records = {
        op.imm(0)
        for op in script
        if op.op in (112, 183) and op.imm(2) in (6, 8, 10, 12, 14)
        and op.imm(3) == op.imm(2) + 1 and op.imm(0) is not None
    }
    return len({op.imm(0) for op in script if op.op == 100 and op.imm(0) in records})


def layout_fingerprint(instructions: list[Instr]) -> str:
    normalized = [(op.op, op.args, op.modes) for op in instructions]
    return hashlib.sha256(json.dumps(normalized, separators=(",", ":")).encode()).hexdigest()


def waypoint_candidates(script: list[Instr]) -> list[dict]:
    candidates = []
    base = script[0].at
    for index, op in enumerate(script):
        if op.op != 226 or len(op.args) != 5 or op.modes[:2] != (1, 1):
            continue
        # A polygon test of an actor's current position is not a waypoint.
        # A subsequent matching destination consumer is evidence for review.
        consumer = next(
            (later for later in script[index + 1:index + 18]
             if later.op in (68, 219) and later.modes[:2] == (1, 1)
             and later.args[:2] == op.args[:2]),
            None,
        )
        if consumer:
            candidates.append({
                "polygon_test_word": (op.at - base) // 2,
                "consumer_word": (consumer.at - base) // 2,
                "polygon_word": op.imm(3),
                "layout": layout_fingerprint([op] + [later for later in script[index + 1:index + 18]
                                                     if later.at <= consumer.at]),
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
            "layout": layout_fingerprint([distance, compare, fallback, jump] + script[destination:destination + 16]),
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
    elif (name in ("Rat", "Gold Rat") and ex) or name == "Yellow Rat":
        positions = ((3782, 4104, 2972),) if ex else ((3890, 4212, 3052), (3848, 4170, 3010))
        for start, polygon, retry in positions:
            profile = rat_waypoint(script, start, polygon, retry)
            if profile:
                return profile
        return None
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
    elif name == "Spider" and ex:
        # The second polygon route falls straight through to validation.
        start = 5224
        expected = [
            (226, (23, 24, 7, 5420, 25), (1, 1, 0, 0, 1)),
            (9, (11, 0, 25, 0), (0, 3, 1, 0)),
            (5, (0, 5272), (3, 0)),
            (10, (30, 99), (1, 0)),
            (0, (4218,), (0,)),
            (40, (2, 6), (1, 0)),
            (203, (23, 24, 17), (1, 1, 1)),
            (46, (4,), (0,)),
            (219, (23, 24, 64), (1, 1, 0)),
        ]
    elif name in ("Blackbird", "Bird"):
        layouts = ((7620, 24, 7942, 6810),) if ex else (
            (8028, 24, 8350, 7218), (7986, 23, 8308, 7176),
        )
        for start, x, polygon, retry in layouts:
            profile = bird_child_waypoint(script, start, x, polygon, retry)
            if profile:
                return profile
        return None
    elif name == "Giant Rat" and ex:
        start = 4422
        expected = [
            (226, (25, 26, 7, 5542, 27), (1, 1, 0, 0, 1)),
            (9, (11, 0, 27, 0), (0, 3, 1, 0)),
            (5, (0, 4470), (3, 0)),
            (10, (28, 99), (1, 0)),
            (0, (3612,), (0,)),
            (40, (17, 6), (1, 0)),
            (203, (25, 26, 22), (1, 1, 1)),
            (9, (11, 0, 12, 2), (0, 3, 1, 0)),
            (5, (0, 4678), (3, 0)),
            (203, (25, 26, 2), (1, 1, 1)),
            (9, (9, 0, 2, 1024), (0, 3, 1, 0)),
            (9, (10, 1, 2, 3072), (0, 3, 1, 0)),
            (9, (6, 2, 0, 1), (0, 3, 3, 3)),
            (5, (2, 4568), (3, 0)),
            (77, (4294901760,), (0,)),
            (77, (65536,), (0,)),
            (46, (4,), (0,)),
            (106, (75, 11), (0, 1)),
            *child_destination(11, 25, 26, 2, 7),
            (5, (8, 4664), (1, 0)),
            (2, (1,), (0,)),
            (0, (4644,), (0,)),
            (10, (11, 4294967295), (1, 0)),
            (0, (4750,), (0,)),
            (46, (4,), (0,)),
            (9, (11, 0, 12, 0), (0, 3, 1, 0)),
            (5, (0, 4740), (3, 0)),
            (18, (942,), (0,)),
            (68, (25, 26, 0), (1, 1, 0)),
            (24, (16,), (1,)),
            (40, (17, 7), (1, 0)),
            (0, (4750,), (0,)),
            (219, (25, 26, 7), (1, 1, 1)),
        ]
    elif name in ("Cat", "Dinosaur", "Scorpion", "Grey Rat", "Gold Spider", "Armadillo", "Squirrel", "Frog"):
        return sampled_child_waypoint(script, name)
    elif name == "Lizard":
        return lizard_waypoint(script, ex)
    elif name == "Bat" or (name == "Parrot" and ex):
        return flying_waypoint(script, name)
    elif name == "Green Snake" and not ex:
        return green_snake_waypoint(script, 0)
    elif name == "Monkey":
        shift = 96 if ex else 0
        start = 4032 - shift
        expected = [
            (226, (29, 30, 7, 4798 - shift, 31), (1, 1, 0, 0, 1)),
            (9, (11, 0, 31, 0), (0, 3, 1, 0)),
            (5, (0, 4080 - shift), (3, 0)),
            (10, (32, 99), (1, 0)),
            (0, (3222 - shift,), (0,)),
            (40, (21, 6), (1, 0)),
            (203, (29, 30, 7), (1, 1, 1)),
            (77, (131072,), (0,)),
            (9, (9, 0, 7, 1024), (0, 3, 1, 0)),
            (9, (10, 1, 7, 3072), (0, 3, 1, 0)),
            (9, (6, 2, 0, 1), (0, 3, 3, 3)),
            (5, (2, 4154 - shift), (3, 0)),
            (77, (4294836224,), (0,)),
            (46, (4,), (0,)),
            (203, (29, 30, 26), (1, 1, 1)),
            (18, (1010 - shift,), (0,)),
            (68, (29, 30, 0), (1, 1, 0)),
        ]
    elif name == "Dogman":
        shifts = (-124,) if ex else (0, 462)
        for shift in shifts:
            start = 4190 + shift
            expected = [
                (226, (24, 25, 7, 4600 + shift, 26), (1, 1, 0, 0, 1)),
                (9, (11, 0, 26, 0), (0, 3, 1, 0)),
                (5, (0, 4238 + shift), (3, 0)),
                (10, (27, 99), (1, 0)),
                (0, (3558 + shift,), (0,)),
                (40, (16, 6), (1, 0)),
                (203, (24, 25, 21), (1, 1, 1)),
                (93, (7,), (1,)),
                (77, (65536,), (0,)),
                (9, (9, 0, 3, 1024), (0, 3, 1, 0)),
                (9, (10, 1, 3, 3072), (0, 3, 1, 0)),
                (9, (6, 2, 0, 1), (0, 3, 3, 3)),
                (5, (2, 4318 + shift), (3, 0)),
                (77, (4294901760,), (0,)),
                (46, (4,), (0,)),
                (18, (1288 + shift,), (0,)),
                (68, (24, 25, 0), (1, 1, 0)),
            ]
            profile = match_waypoint(script, start, expected)
            if profile:
                profile["require_original_inside"] = True
                return profile
        return None
    elif name == "Red Snake" or (name == "Snake" and ex):
        if ex:
            profile = green_snake_waypoint(script, 96)
            if profile:
                return profile
        shift = 96 if ex else 0
        start = 4606 - shift
        expected = [
            (226, (27, 28, 7, 5154 - shift, 29), (1, 1, 0, 0, 1)),
            (9, (11, 0, 29, 0), (0, 3, 1, 0)),
            (5, (0, 4654 - shift), (3, 0)),
            (10, (30, 99), (1, 0)),
            (0, (3796 - shift,), (0,)),
            (40, (19, 6), (1, 0)),
            (203, (27, 28, 24), (1, 1, 1)),
            (9, (14, 0, 14, 1), (0, 3, 1, 0)),
            (5, (0, 4712 - shift), (3, 0)),
            (10, (14, 1), (1, 0)),
            (198, (17,), (0,)),
            (46, (4,), (0,)),
            (184, (27, 28, 7), (1, 1, 1)),
            (68, (27, 28, 0), (1, 1, 0)),
        ]
    elif name == "Bear":
        shift = 124 if ex else 0
        start = 4168 - shift
        expected = [
            (226, (26, 27, 7, 5148 - shift, 28), (1, 1, 0, 0, 1)),
            (9, (11, 0, 28, 0), (0, 3, 1, 0)),
            (5, (0, start + 48), (3, 0)),
        ]
    elif name == "Ratman":
        shift = 96 if ex else 0
        start = 4152 - shift
        expected = [
            (226, (25, 26, 7, 4990 - shift, 27), (1, 1, 0, 0, 1)),
            (9, (11, 0, 27, 0), (0, 3, 1, 0)),
            (5, (0, start + 48), (3, 0)),
        ]
    else:
        return None
    profile = match_waypoint(script, start, expected)
    if profile and name in ("Green Snake", "Monkey", "Dogman", "Giant Rat"):
        profile["require_original_inside"] = True
    return profile


def green_snake_waypoint(script: list[Instr], shift: int) -> dict | None:
    start = 4802 - shift
    expected = [
        (226, (27, 28, 7, 5370 - shift, 29), (1, 1, 0, 0, 1)),
        (9, (11, 0, 29, 0), (0, 3, 1, 0)),
        (5, (0, 4850 - shift), (3, 0)),
        (10, (30, 99), (1, 0)),
        (0, (3992 - shift,), (0,)),
        (40, (19, 6), (1, 0)),
        (203, (27, 28, 24), (1, 1, 1)),
        (9, (14, 0, 14, 1), (0, 3, 1, 0)),
        (5, (0, 4908 - shift), (3, 0)),
        (10, (14, 1), (1, 0)),
        (198, (17,), (0,)),
        (46, (4,), (0,)),
        (12, (0, 2, 3, 4), (0, 1, 1, 1)),
        (184, (27, 28, 7), (1, 1, 1)),
        (68, (27, 28, 0), (1, 1, 0)),
    ]
    profile = match_waypoint(script, start, expected)
    if profile:
        profile["require_original_inside"] = True
    return profile


def lizard_waypoint(script: list[Instr], ex: bool) -> dict | None:
    # The second candidate can replace the sampled point. Keep the original
    # outcome of that test so the script retains its fallback and facing mode.
    shift = 142 if ex else 0
    start = 5042 - shift
    base = script[0].at
    for index, check in enumerate(script):
        if (check.at - base) // 2 != start or check.op != 226 or len(check.args) != 5:
            continue
        _, _, count, polygon, _ = check.args
        if index + 7 >= len(script):
            continue
        z_flags = script[index + 7].args[0] if script[index + 7].op == 41 else None
        if z_flags not in (30, 31, 32):
            continue
        profile = match_waypoint(script, start, [
            (226, (23, 24, count, polygon, 25), (1, 1, 0, 0, 1)),
            (9, (14, 0, 25, 0), (0, 3, 1, 0)),
            (5, (0, 5100 - shift), (3, 0)),
            (10, (19, 23), (1, 1)),
            (10, (21, 24), (1, 1)),
            (10, (41, 16), (1, 0)),
            (41, (z_flags - 2, 41, 23), (4, 1, 1)),
            (41, (z_flags, 41, 24), (4, 1, 1)),
            (9, (14, 0, 41, 12), (0, 3, 1, 1)),
            (9, (0, 1, 23, 24), (0, 3, 1, 1)),
            (9, (11, 2, 1, 0), (0, 3, 3, 0)),
            (9, (6, 3, 0, 2), (0, 3, 3, 3)),
            (5, (3, 5446 - shift), (3, 0)),
            (40, (z_flags, 42), (4, 1)),
            (10, (42, 41), (1, 1)),
            (9, (14, 0, 41, 16), (0, 3, 1, 0)),
            (5, (0, 5220 - shift), (3, 0)),
            (42, (z_flags, 41), (4, 1)),
            (2, (3,), (0,)), (121, (), ()),
            (198, (16,), (0,)), (46, (17,), (0,)),
            (106, (75, 5), (0, 1)),
            (107, (5, 17, 19, 0, 21), (1, 0, 1, 0, 1)),
            (107, (5, 15, 12, 0, 0), (1, 0, 0, 0, 0)),
            (107, (5, 21, 0, 0, 320), (1, 0, 0, 0, 0)),
        ])
        if profile:
            profile["require_original_inside"] = True
            return profile
    return None


def flying_waypoint(script: list[Instr], name: str) -> dict | None:
    base = script[0].at
    for index, check in enumerate(script):
        if check.op != 226 or len(check.args) != 5 or check.args[:2] != (19, 21):
            continue
        start = (check.at - base) // 2
        _, _, count, polygon, _ = check.args
        retry, flight, speed = (5692, 1, 11534336) if name == "Bat" else (5618, 0, 9830400)
        if index + 10 >= len(script):
            continue
        height = script[index + 10].imm(3)
        if height not in (0, 4294770688, 4288086016, 4283826176):
            continue
        profile = match_waypoint(script, start, [
            (226, (19, 21, count, polygon, 23), (1, 1, 0, 0, 1)),
            (9, (1, 0, 25, 256), (0, 3, 1, 0)),
            (10, (25, 0), (1, 3)),
            (9, (10, 0, 25, 1024), (0, 3, 1, 0)),
            (5, (0, start + 62), (3, 0)),
            (10, (23, 4294967295), (1, 0)),
            (0, (retry,), (0,)),
            (106, (70, 5), (0, 1)),
            (107, (5, 11, 0, 0, 0), (1, 0, 0, 0, 0)),
            (107, (5, 10, 7, 4294967295, flight), (1, 0, 0, 0, 0)),
            (107, (5, 17, 19, height, 21), (1, 0, 1, 0, 1)),
            (107, (5, 4, speed, 0, 0), (1, 0, 0, 0, 0)),
        ])
        if profile:
            profile["require_original_inside"] = True
            return profile
    return None


def sampled_child_waypoint(script: list[Instr], name: str) -> dict | None:
    """Match a validated sampling loop whose accepted destination drives a child mover."""
    base = script[0].at
    for index, check in enumerate(script):
        if check.op != 226 or check.args[:2] != (23, 24) or len(check.args) != 5:
            continue
        if index < 8 or index + 20 >= len(script):
            continue
        start = (check.at - base) // 2
        _, _, count, polygon, _ = check.args
        # Dimensions vary by actor. Match the actual add/subtract and random
        # sampling operands as a unit, including the jump back on rejection.
        x_radius = script[index - 6].imm(3)
        z_radius = script[index - 3].imm(3)
        if not x_radius or not z_radius:
            continue
        # X flag address uses global-slot mode, so inspect its raw operand.
        x_flags = script[index + 4].args[0] if script[index + 4].op == 41 else None
        if x_flags not in (25, 26, 28, 29, 30, 36):
            continue
        z_flags = x_flags + 2
        retry = (script[index - 8].at - base) // 2
        target_index = index + (21 if name == "Frog" else 17 if name == "Dinosaur" else 18)
        height = script[target_index].imm(3) if target_index < len(script) else None
        if height not in (0, 4294901760, 4294770688, 4291821568, 4226744320):
            continue
        if not matches_layout(script, retry, [
            (9, (11, 0, 25, 0), (0, 3, 1, 0)),
            (5, (0, start + 20), (3, 0)),
            (9, (1, 1, 19, x_radius), (0, 3, 1, 0)),
            (9, (0, 2, 19, x_radius), (0, 3, 1, 0)),
            (26, (23, 1, 2), (1, 3, 3)),
            (9, (1, 0, 21, z_radius), (0, 3, 1, 0)),
            (9, (0, 1, 21, z_radius), (0, 3, 1, 0)),
            (26, (24, 0, 1), (1, 3, 3)),
            (226, (23, 24, count, polygon, 25), (1, 1, 0, 0, 1)),
            (0, (retry,), (0,)),
            (10, (19, 23), (1, 1)),
            (10, (21, 24), (1, 1)),
            (41, (x_flags, 41, 23), (4, 1, 1)),
            (41, (z_flags, 41, 24), (4, 1, 1)),
            (9, (14, 0, 41, 12), (0, 3, 1, 1)),
            (9, (0, 1, 23, 24), (0, 3, 1, 1)),
            (9, (11, 2, 1, 0), (0, 3, 3, 0)),
            (9, (6, 3, 0, 2), (0, 3, 3, 3)),
            (5, (3, script[index + 10].imm(1)), (3, 0)),
            (40, (z_flags, 42), (4, 1)),
            (10, (42, 41), (1, 1)),
            (9, (14, 0, 41, 16), (0, 3, 1, 0)),
            (5, (0, start + 156), (3, 0)),
            (42, (z_flags, 41), (4, 1)),
            *sampled_child_handoff(name, height),
        ]):
            continue
        return {"word": start, "operands": list(check.args), "require_original_inside": True}
    return None


def sampled_child_handoff(name: str, height: int) -> list[tuple]:
    target = (107, (5, 17, 19, height, 21), (1, 0, 1, 0, 1))
    if name == "Frog":
        return [
            (121, (), ()), (46, (4,), (0,)), (106, (73, 5), (0, 1)),
            (107, (5, 10, 4, 4294967295, 0), (1, 0, 0, 0, 0)),
            (107, (5, 11, 7, 0, 0), (1, 0, 0, 0, 0)), target,
        ]
    return ([] if name == "Dinosaur" else [(46, (4,), (0,))]) + [(106, (75, 5), (0, 1)), target]


def child_destination(child: int, x: int, z: int, angle: int, speed: int) -> list[tuple]:
    return [
        (108, (child, 25, speed + 1, angle, angle), (1, 0, 1, 1, 1)),
        (107, (child, 17, x, 4294967295, z), (1, 0, 1, 0, 1)),
        (107, (child, 4, speed - 1, 1, 0), (1, 0, 1, 0, 0)),
        (107, (child, 22, x, z, speed), (1, 0, 1, 1, 1)),
    ]


def bird_child_waypoint(script: list[Instr], start: int, x: int, polygon: int, retry: int) -> dict | None:
    z, result = x + 1, x + 2
    profile = match_waypoint(script, start, [
        (226, (x, z, 7, polygon, result), (1, 1, 0, 0, 1)),
        (9, (11, 0, result, 0), (0, 3, 1, 0)),
        (5, (0, start + 48), (3, 0)),
        (10, (result + 1, 99), (1, 0)),
        (0, (retry,), (0,)),
        *bird_steering(x, x - 12, x - 16, x - 21),
    ])
    if profile:
        profile["require_original_inside"] = True
    return profile


def bird_steering(x: int, child: int, speed: int, facing: int) -> list[tuple]:
    z = x + 1
    return [
        (40, (x - 9, 6), (1, 0)),
        (203, (x, z, facing), (1, 1, 1)),
        (46, (4,), (0,)),
        (75, (0, 0, speed), (0, 0, 1)),
        (203, (x, z, x - 4), (1, 1, 1)),
        (106, (75, child), (0, 1)),
        (107, (child, 23, 0, 1, 0), (1, 0, 0, 0, 0)),
        *child_destination(child, x, z, facing, speed),
    ]


def blackbird_split_waypoints(script: list[Instr]) -> list[dict]:
    # M067 retries the unchanged point in the other polygon after a failed test.
    first = (226, (25, 26, 7, 9024, 27), (1, 1, 0, 0, 1))
    second = (226, (25, 26, 7, 9056, 27), (1, 1, 0, 0, 1))
    compare = (9, (11, 0, 27, 0), (0, 3, 1, 0))
    expected = [
        (29, (44, 1, 8248), (1, 0, 0)),
        first,
        (0, (8450,), (0,)), (0, (8258,), (0,)),
        (29, (44, 2, 8284), (1, 0, 0)),
        second,
        (0, (8450,), (0,)), (0, (8294,), (0,)),
        (29, (44, 3, 8438), (1, 0, 0)),
        (26, (3, 0, 2), (1, 0, 0)),
        (9, (11, 0, 3, 0), (0, 3, 1, 0)),
        (5, (0, 8378), (3, 0)),
        first, compare, (5, (0, 8372), (3, 0)),
        second, (0, (8426,), (0,)),
        second, compare, (5, (0, 8426), (3, 0)),
        first,
        (0, (8450,), (0,)), (0, (8450,), (0,)),
        (0, (7402,), (0,)), (0, (8450,), (0,)),
        compare,
        (5, (0, 8484), (3, 0)),
        (10, (28, 99), (1, 0)),
        (0, (7402,), (0,)),
        *bird_steering(25, 12, 8, 3),
    ]
    if not matches_layout(script, 8212, expected):
        return []
    return [
        {"word": word, "operands": list(check[1]), "require_original_inside": True}
        for word, check in ((8222, first), (8258, second), (8324, first),
                            (8358, second), (8378, second), (8412, first))
    ]


def rat_waypoint(script: list[Instr], start: int, polygon: int, retry: int) -> dict | None:
    expected = [
        (226, (22, 23, 7, polygon, 24), (1, 1, 0, 0, 1)),
        (9, (11, 0, 24, 0), (0, 3, 1, 0)),
        (5, (0, start + 48), (3, 0)),
        (10, (25, 99), (1, 0)),
        (0, (retry,), (0,)),
        (40, (13, 6), (1, 0)),
        (203, (22, 23, 19), (1, 1, 1)),
        (46, (4,), (0,)),
        (219, (22, 23, 9), (1, 1, 1)),
    ]
    return match_waypoint(script, start, expected)


def match_waypoint(script: list[Instr], start: int, expected: list[tuple]) -> dict | None:
    if matches_layout(script, start, expected):
        return {"word": start, "operands": list(expected[0][1])}
    return None


def matches_layout(script: list[Instr], start: int, expected: list[tuple]) -> bool:
    for index, op in enumerate(script):
        if (op.at - script[0].at) // 2 == start:
            block = script[index:index + len(expected)]
            return [(op.op, op.args, op.modes) for op in block] == expected
    return False


def approved_waypoints(script: list[Instr], name: str, ex: bool) -> list[dict]:
    primary = approved_waypoint(script, name, ex)
    profiles = [primary] if primary else []
    if name == "Snake" and not ex:
        return standard_snake_waypoints(script)
    if name == "Rat" and not ex:
        return rat_inline_waypoints(script)
    if name == "Parrot" and not ex:
        return parrot_return_waypoints(script)
    if name == "Mole":
        return mole_waypoints(script, ex)
    if ex and name in ("Rat", "Gold Rat"):
        add_polygon_routes(profiles, script, 2800, (7, 8, 7, 4104, 24), rat_steering(2800))
    elif name == "Yellow Rat" and not ex:
        for start, polygon, primary_word in ((2880, 4212, 3890), (2838, 4170, 3848)):
            add_polygon_routes(profiles, script, start,
                               (7, 8, 7, polygon, 24), rat_steering(start), 20)
            if primary and primary["word"] == primary_word:
                add_alternate_polygon(profiles, script, primary_word, primary["operands"], 20)
    elif name == "Spider" and not ex:
        start = 4220
        operands = (3, 5, 7, 5440, 25)
        steering = [
            (9, (11, 0, 25, 0), (0, 3, 1, 0)),
            (5, (0, 4268), (3, 0)),
            (42, (2, 9), (1, 0)),
            (0, (3802,), (0,)),
            (219, (3, 5, 64), (1, 1, 0)),
            (0, (3794,), (0,)),
        ]
        add_polygon_routes(profiles, script, start, operands, steering)
        sec_tail = [
            (226, (3, 5, 7, 5472, 25), (1, 1, 0, 0, 1)),
            (0, (4214,), (0,)), (0, (4214,), (0,)),
            (0, (3802,), (0,)), (0, (4214,), (0,)), (0, (4234,), (0,)),
            (226, operands, (1, 1, 0, 0, 1)), *steering,
        ]
        for word, prefix in (
            (4142, [(226, operands, (1, 1, 0, 0, 1)), (9, (11, 0, 25, 0), (0, 3, 1, 0)), (5, (0, 4190), (3, 0))]),
            (4176, []),
        ):
            alt = match_waypoint(script, word, prefix + sec_tail)
            if alt:
                alt["require_original_inside"] = True
                profiles.append(alt)
        pri_tail = [
            (226, (23, 24, 7, 5472, 25), (1, 1, 0, 0, 1)),
            (0, (5302,), (0,)), (0, (5302,), (0,)),
            (0, (4330,), (0,)), (0, (5302,), (0,)), (0, (5322,), (0,)),
            (226, (23, 24, 7, 5440, 25), (1, 1, 0, 0, 1)),
        ]
        for word, prefix in (
            (5230, [(226, (23, 24, 7, 5440, 25), (1, 1, 0, 0, 1)), (9, (11, 0, 25, 0), (0, 3, 1, 0)), (5, (0, 5278), (3, 0))]),
            (5264, []),
        ):
            alt = match_waypoint(script, word, prefix + pri_tail)
            if alt:
                alt["require_original_inside"] = True
                profiles.append(alt)
    elif name == "Blackbird" and not ex and not primary:
        profiles.extend(blackbird_split_waypoints(script))
    elif name in ("Red Snake", "Green Snake") and not ex and not primary:
        profiles.extend(snake_split_waypoints(script, name))
    elif name == "Frog" and not ex and not primary:
        profiles.extend(frog_return_waypoints(script))
    elif ex and name == "Spider" and primary:
        add_alternate_polygon(profiles, script, primary["word"], primary["operands"], 20)
        ex_sec_tail = [
            (226, (3, 5, 7, 5388, 25), (1, 1, 0, 0, 1)),
            (0, (4074,), (0,)), (0, (4074,), (0,)),
            (0, (3662,), (0,)), (0, (4074,), (0,)), (0, (4122,), (0,)),
            (5, (0, 4108), (0, 0)),
            (226, (23, 24, 7, 5452, 25), (1, 1, 0, 0, 1)),
            (0, (4122,), (0,)),
            (226, (23, 24, 7, 5420, 25), (1, 1, 0, 0, 1)),
            (9, (11, 0, 25, 0), (0, 3, 1, 0)),
            (5, (0, 4156), (3, 0)),
            (42, (2, 9), (1, 0)),
            (0, (3662,), (0,)),
            (219, (3, 5, 64), (1, 1, 0)),
        ]
        for word, prefix in (
            (4002, [(226, (3, 5, 7, 5356, 25), (1, 1, 0, 0, 1)), (9, (11, 0, 25, 0), (0, 3, 1, 0)), (5, (0, 4050), (3, 0))]),
            (4036, []),
        ):
            alt = match_waypoint(script, word, prefix + ex_sec_tail)
            if alt:
                alt["require_original_inside"] = True
                profiles.append(alt)
        ex_pri_tail = [
            (226, (23, 24, 7, 5388, 25), (1, 1, 0, 0, 1)),
            (0, (5190,), (0,)), (0, (5190,), (0,)),
            (0, (4218,), (0,)), (0, (5190,), (0,)), (0, (5238,), (0,)),
            (5, (0, 5224), (0, 0)),
            (226, (23, 24, 7, 5452, 25), (1, 1, 0, 0, 1)),
            (0, (5238,), (0,)),
            (226, (23, 24, 7, 5420, 25), (1, 1, 0, 0, 1)),
        ]
        for word, prefix in (
            (5118, [(226, (23, 24, 7, 5356, 25), (1, 1, 0, 0, 1)), (9, (11, 0, 25, 0), (0, 3, 1, 0)), (5, (0, 5166), (3, 0))]),
            (5152, []),
        ):
            alt = match_waypoint(script, word, prefix + ex_pri_tail)
            if alt:
                alt["require_original_inside"] = True
                profiles.append(alt)
    return profiles


def snake_split_waypoints(script: list[Instr], name: str) -> list[dict]:
    # M066/M067/M078 Red Snake and M078 Green Snake split the arena across two polygons.
    if name == "Red Snake":
        shift, switch, x, z, result, poly1, poly2 = 0, 45, 28, 29, 30, 6120, 6152
        retry, speed, sec_x, sec_z, sec_flag, sec_ret, rand_var = 4370, 8, 11, 12, 1, 3876, 3
        flag_var, bit_var, state_var, yaw_var = 20, 15, 31, 25
        pos_vars = (0, 3, 4, 5)
    else:
        shift, switch, x, z, result, poly1, poly2 = 180, 44, 27, 28, 29, 6314, 6346
        retry, speed, sec_x, sec_z, sec_flag, sec_ret, rand_var = 4550, 7, 10, 11, 0, 4056, 2
        flag_var, bit_var, state_var, yaw_var = 19, 14, 30, 24
        pos_vars = (0, 2, 3, 4)

    first = (226, (x, z, 7, poly1, result), (1, 1, 0, 0, 1))
    second = (226, (x, z, 7, poly2, result), (1, 1, 0, 0, 1))
    compare = (9, (11, 0, result, 0), (0, 3, 1, 0))
    primary_expected = [
        (29, (switch, 1, 5354 + shift), (1, 0, 0)),
        first,
        (0, (5556 + shift,), (0,)), (0, (5364 + shift,), (0,)),
        (29, (switch, 2, 5390 + shift), (1, 0, 0)),
        second,
        (0, (5556 + shift,), (0,)), (0, (5400 + shift,), (0,)),
        (29, (switch, 3, 5544 + shift), (1, 0, 0)),
        (26, (rand_var, 0, 2), (1, 0, 0)),
        (9, (11, 0, rand_var, 0), (0, 3, 1, 0)),
        (5, (0, 5484 + shift), (3, 0)),
        first, compare, (5, (0, 5478 + shift), (3, 0)),
        second, (0, (5532 + shift,), (0,)),
        second, compare, (5, (0, 5532 + shift), (3, 0)),
        first,
        (0, (5556 + shift,), (0,)), (0, (5556 + shift,), (0,)),
        (0, (retry,), (0,)), (0, (5556 + shift,), (0,)),
        compare,
        (5, (0, 5590 + shift), (3, 0)),
        (10, (state_var, 99), (1, 0)),
        (0, (retry,), (0,)),
        (40, (flag_var, 6), (1, 0)),
        (203, (x, z, yaw_var), (1, 1, 1)),
        (9, (14, 0, bit_var, 1), (0, 3, 1, 0)),
        (5, (0, 5648 + shift), (3, 0)),
        (10, (bit_var, 1), (1, 0)),
        (198, (17,), (0,)),
        (46, (4,), (0,)),
        (12, pos_vars, (0, 1, 1, 1)),
        (184, (x, z, speed), (1, 1, 1)),
        (68, (x, z, 0), (1, 1, 0)),
    ]
    routes = []
    if matches_layout(script, 5318 + shift, primary_expected):
        for word, check in (
            (5328 + shift, first), (5364 + shift, second),
            (5430 + shift, first), (5464 + shift, second),
            (5484 + shift, second), (5518 + shift, first),
        ):
            routes.append({"word": word, "operands": list(check[1]), "require_original_inside": True})

    sec_first = (226, (sec_x, sec_z, 7, poly1, result), (1, 1, 0, 0, 1))
    sec_second = (226, (sec_x, sec_z, 7, poly2, result), (1, 1, 0, 0, 1))
    secondary_expected = [
        sec_first,
        (0, (4266 + shift,), (0,)), (0, (4196 + shift,), (0,)),
        (29, (switch, 2, 4222 + shift), (1, 0, 0)),
        sec_second,
        (0, (4266 + shift,), (0,)), (0, (4232 + shift,), (0,)),
        (29, (switch, 3, 4252 + shift), (1, 0, 0)),
        (10, (result, 1), (1, 0)),
        (0, (4266 + shift,), (0,)), (0, (4266 + shift,), (0,)),
        (10, (result, 1), (1, 0)),
        (0, (4266 + shift,), (0,)),
        compare,
        (5, (0, 4300 + shift), (3, 0)),
        (10, (sec_flag, 1), (1, 0)),
        (0, (4320 + shift,), (0,)),
        (184, (sec_x, sec_z, speed), (1, 1, 1)),
        (68, (sec_x, sec_z, 0), (1, 1, 0)),
        (0, (sec_ret,), (0,)),
    ]
    if matches_layout(script, 4160 + shift, secondary_expected):
        for word, check in ((4160 + shift, sec_first), (4196 + shift, sec_second)):
            routes.append({"word": word, "operands": list(check[1]), "require_original_inside": True})
    return routes


def frog_return_waypoints(script: list[Instr]) -> list[dict]:
    # M028/M032 Frog returns to its sampled point via opcode 68 after its jump attack.
    base = script[0].at
    routes = []
    for i, op in enumerate(script):
        if i < 3 or op.op != 68 or op.modes != (1, 1, 0) or op.imm(2) != 0:
            continue
        word = (op.at - base) // 2
        if matches_layout(script, (script[i - 3].at - base) // 2, [
            (93, (26214400,), (0,)), (121, (), ()), (46, (4,), (0,)),
            (68, op.args, (1, 1, 0)), (120, (), ()),
            (93, (65536,), (0,)), (57, (), ()), (46, (2,), (0,)),
        ]):
            routes.append(script_waypoint(op, word))
    return routes


def standard_snake_waypoints(script: list[Instr]) -> list[dict]:
    # The earlier polygon probe discards its coordinates. This assignment
    # completes the destination that the acceleration loop reads.
    if not matches_layout(script, 4280, [
        (9, (0, 0, 35, 24), (0, 3, 1, 1)),
        (9, (3, 1, 0, 4095), (0, 3, 3, 0)),
        (216, (1, 19), (3, 1)),
        (9, (15, 0, 19, 25), (0, 3, 1, 1)),
        (9, (0, 1, 14, 0), (0, 3, 1, 3)),
        (10, (19, 1), (1, 3)),
        (9, (0, 0, 35, 24), (0, 3, 1, 1)),
        (9, (3, 1, 0, 4095), (0, 3, 3, 0)),
        (215, (1, 21), (3, 1)),
        (9, (15, 0, 21, 25), (0, 3, 1, 1)),
        (9, (0, 1, 16, 0), (0, 3, 1, 3)),
        (10, (21, 1), (1, 3)),
        (9, (10, 0, 29, 19), (0, 3, 1, 1)),
        (5, (0, 4454), (3, 0)),
    ]) or not matches_layout(script, 4652, [
        (9, (1, 0, 19, 29), (0, 3, 1, 1)),
        (9, (16, 1, 0, 65536), (0, 3, 3, 0)),
        (10, (19, 1), (1, 3)),
        (9, (1, 0, 21, 31), (0, 3, 1, 1)),
        (9, (16, 1, 0, 65536), (0, 3, 3, 0)),
        (10, (21, 1), (1, 3)),
    ]):
        return []
    op = next(op for op in script if (op.at - script[0].at) // 2 == 4400)
    return [script_waypoint(op, 4400)]


def script_waypoint(op: Instr, word: int, max_offset: int = 0) -> dict:
    modes = [sum(mode << (3 * index) for index, mode in enumerate(group))
             for group in (op.modes[:5], op.modes[5:])]
    header = op.op | (len(op.args) << 13) | (modes[0] << 17)
    return {"word": word, "signature": [header, modes[1], *op.args],
            "require_original_inside": True, "max_offset": max_offset}


def rat_inline_waypoints(script: list[Instr]) -> list[dict]:
    base = script[0].at
    by_word = {(op.at - base) // 2: op for op in script}
    routes = []
    # All selected quads feed the same decision and steering block for each layout.
    # M016 rotates toward the checked destination before steering.
    for word, op in by_word.items():
        if op.op != 119 or op.modes != (0,) * 8 + (1, 1, 1) or not any(op.args[:8]):
            continue
        x, z, valid = op.args[8:]
        successor = word + 26
        while successor in by_word:
            jump = by_word[successor]
            target = jump.imm(0)
            if jump.op != 0 or target is None or target <= successor:
                break
            successor = target
        fallback = by_word.get(successor + 20)
        if fallback is None or not matches_layout(script, successor, [
            (9, (11, 0, valid, 0), (0, 3, 1, 0)),
            (5, (0, successor + 26), (3, 0)),
            (0, (fallback.imm(0),), (0,)),
            (46, (4,), (0,)),
            (121, (), ()),
        ]):
            continue
        steering = [(42, (x - 9, 3), (1, 0)), (219, (x, z, 6), (1, 1, 1))]
        if matches_layout(script, successor + 36, steering) or matches_layout(script, successor + 36, [
            (184, (x, z, 6), (1, 1, 1)), (120, (), ()),
            (9, (11, 0, 22, 1), (0, 3, 1, 0)), (5, (0, successor + 82), (3, 0)),
            (121, (), ()), (10, (22, 0), (1, 0)), *steering,
        ]):
            routes.append(script_waypoint(op, word))
    return routes


def parrot_return_waypoints(script: list[Instr]) -> list[dict]:
    base = script[0].at
    routes = []
    for i, op in enumerate(script):
        if i < 4 or op.op != 68 or op.modes != (1, 1, 0) or op.imm(2) != 0:
            continue
        record = script[i - 4]
        if record.op != 100 or record.imm(0) != 1:
            continue
        word = (op.at - base) // 2
        if matches_layout(script, (record.at - base) // 2, [
            (100, record.args, (0, 1)), (46, (4,), (0,)),
            (93, (13107200,), (0,)), (121, (), ()),
            (68, op.args, (1, 1, 0)), (46, (2,), (0,)), (120, (), ()),
        ]):
            routes.append(script_waypoint(op, word))
    return routes


def mole_waypoints(script: list[Instr], ex: bool) -> list[dict]:
    base = script[0].at
    for i, op in enumerate(script):
        if i < 8 or op.op != 226 or len(op.args) != 5 or op.args[:2] != (23, 24):
            continue
        word = (op.at - base) // 2
        retry = word - 88
        flags = 27 if ex else 22
        x_radius = script[i - 6].imm(3)
        z_radius = script[i - 3].imm(3)
        if not x_radius or not z_radius:
            continue
        if matches_layout(script, retry, [
            (9, (11, 0, 25, 0), (0, 3, 1, 0)), (5, (0, word + 20), (3, 0)),
            (9, (1, 1, 19, x_radius), (0, 3, 1, 0)),
            (9, (0, 2, 19, x_radius), (0, 3, 1, 0)), (26, (23, 1, 2), (1, 3, 3)),
            (9, (1, 0, 21, z_radius), (0, 3, 1, 0)),
            (9, (0, 1, 21, z_radius), (0, 3, 1, 0)), (26, (24, 0, 1), (1, 3, 3)),
            (226, op.args, (1, 1, 0, 0, 1)), (0, (retry,), (0,)),
            (10, (19, 23), (1, 1)), (10, (21, 24), (1, 1)),
            (10, (42, 41), (1, 1)), (42, (flags, 8), (4, 1)),
            (11, (0, 19, 0, 21), (0, 1, 0, 1)),
        ]) and op.args[-1] == 25:
            return [script_waypoint(op, word, max_offset=96)]
    return []


def rat_steering(start: int) -> list[tuple]:
    return [
        (9, (11, 0, 24, 0), (0, 3, 1, 0)),
        (5, (0, start + 48), (3, 0)),
        (42, (13, 9), (1, 0)),
        (0, (start + 56,), (0,)),
        (40, (13, 9), (1, 0)),
        (219, (7, 8, 9), (1, 1, 1)),
        (41, (13, 7, 3), (1, 0, 1)),
    ]


def add_polygon_routes(profiles: list[dict], script: list[Instr], start: int,
                       operands: tuple, steering: list[tuple], alternate_offset: int = 0) -> None:
    profile = match_waypoint(script, start, [(226, operands, (1, 1, 0, 0, 1)), *steering])
    if profile:
        profile["require_original_inside"] = True
        profiles.append(profile)
        if alternate_offset:
            add_alternate_polygon(profiles, script, start, operands, alternate_offset)


def add_alternate_polygon(profiles: list[dict], script: list[Instr], start: int,
                          operands: tuple | list, offset: int) -> None:
    # This entry checks the adjacent polygon, then skips the primary check.
    x, z, vertices, polygon, result = operands
    alternate = match_waypoint(script, start - offset, [
        (226, (x, z, vertices, polygon + 32, result), (1, 1, 0, 0, 1)),
        (0, (start + 14,), (0,)),
        (226, tuple(operands), (1, 1, 0, 0, 1)),
    ])
    if alternate:
        alternate["require_original_inside"] = True
        profiles.append(alternate)


def approved_ranges(script: list[Instr], name: str, ex: bool) -> list[dict]:
    if name == "Dogman" and script:
        return dogman_ranges(script, ex)
    if name == "Blackbird" and not ex and script:
        return [item for item in range_candidates(script) if (
            item["jump_word"], item["attack_branch_word"], item["fallback_word"], item["native_threshold_fixed"]
        ) in (
            (2860, 3328, 2866, 200 * 65536),
            (3094, 3626, 3100, 200 * 65536),
            (2818, 3286, 2824, 200 * 65536),
        )]
    if name == "Bird" and ex and script:
        base = script[0].at
        windup = [op for op in script if 3040 <= (op.at - base) // 2 <= 3060]
        if [(op.op, op.args, op.modes) for op in windup] != [
            (46, (4,), (0,)), (75, (0, 0, 8), (0, 0, 1)),
            (120, (), ()), (100, (0, 1), (0, 1)),
        ]:
            return []
        return [item for item in range_candidates(script) if (
            item["jump_word"], item["attack_branch_word"], item["fallback_word"], item["native_threshold_fixed"]
        ) == (2452, 2920, 2458, 200 * 65536)]
    if name != "Spider" or not script:
        return []
    shift = 140 if ex else 0
    jump, attack, fallback = (word - shift for word in (1684, 2038, 1690))
    candidate = {
        "jump_word": jump,
        "attack_branch_word": attack,
        "fallback_word": fallback,
        "native_threshold_fixed": 330 * 65536,
    }
    if not any(all(match[key] == value for key, value in candidate.items())
               for match in range_candidates(script)):
        return []
    base = script[0].at
    attack_ops = [op for op in script if attack <= (op.at - base) // 2 <= attack + 54]
    expected = [
        (101, ()), (40, (2, 9)), (40, (2, 1)), (40, (2, 2)),
        (24, (11,)), (24, (12,)), (75, (0, 0, 128)), (195, ()),
        (100, (0, 1)),
    ]
    return [candidate] if [(op.op, op.args) for op in attack_ops] == expected else []


def dogman_ranges(script: list[Instr], ex: bool) -> list[dict]:
    """Verify the native post-yield distance check and attack command."""
    base = script[0].at
    by_word = {(op.at - base) // 2: i for i, op in enumerate(script)}
    accepted = {(1456, 2146), (1548, 2146), (1750, 2146)} if ex else {
        (1580, 2270), (1672, 2270), (1874, 2270),
        (2042, 2732), (2134, 2732), (2336, 2732),
    }
    matches = []
    for candidate in range_candidates(script):
        jump = candidate["jump_word"]
        attack = candidate["attack_branch_word"]
        if (jump, attack) not in accepted or candidate["fallback_word"] != jump + 6:
            continue
        if candidate["native_threshold_fixed"] != 350 * 65536:
            continue
        index = by_word.get(attack + 102)
        if index is None:
            continue
        expected = [
            (84, (0, 0, 3), (0, 0, 1)),
            (9, (9, 0, 3, 350 * 65536), (0, 3, 1, 0)),
            (5, (0, attack + 202), (3, 0)),
            (106, (35, 17), (0, 1)),
            (100, (3, 1), (0, 1)),
        ]
        if [(op.op, op.args, op.modes) for op in script[index:index + len(expected)]] == expected:
            matches.append(candidate)
    return matches


def classify_waypoint_template(name: str, ex: bool, profile: dict) -> str:
    if "signature" in profile:
        op = profile["signature"][0] & 0x1FFF
        if op == 10:
            return "standard_snake_steer"
        if op == 119:
            return "rat_inline_quad"
        if op == 68:
            return "frog_return" if name == "Frog" else "parrot_return"
        if op == 226 and profile.get("max_offset"):
            return "mole_emerge"
        return f"script_op{op}"
    word = profile["word"]
    if name == "Slime":
        return "slime_poly"
    if (name in ("Rat", "Gold Rat") and ex) or name == "Yellow Rat":
        return "rat_poly_alt" if word < 3000 else "rat_poly"
    if name == "Fly":
        return "fly_poly"
    if name == "Spider":
        return "spider_poly_alt" if word < 4300 else "spider_poly"
    if name in ("Blackbird", "Bird"):
        return "blackbird_split" if word >= 8200 else "bird_child"
    if name == "Giant Rat":
        return "giant_rat_child"
    if name in ("Cat", "Dinosaur", "Scorpion", "Grey Rat", "Gold Spider", "Armadillo", "Squirrel", "Frog"):
        return "sampled_child"
    if name == "Lizard":
        return "lizard_child"
    if name == "Bat" or (name == "Parrot" and ex):
        return "flying_child"
    if name == "Monkey":
        return "monkey_poly"
    if name == "Dogman":
        return "dogman_poly"
    if name == "Bear":
        return "bear_poly"
    if name == "Ratman":
        return "ratman_poly"
    if name in ("Green Snake", "Red Snake", "Snake"):
        if word in (4160, 4196, 4340, 4376) or word >= 5300:
            return "snake_split"
        return "green_snake_poly" if (name == "Green Snake" or word == 4706) else "red_snake_poly"
    return "other"


def template_summary(actors: list[dict]) -> dict[str, dict]:
    groups: dict[str, dict] = {}
    for actor in actors:
        for wp in actor["approved_waypoints"]:
            tpl = wp["template"]
            entry = groups.setdefault(tpl, {"registrations": 0, "actors": set(), "enemies": set()})
            entry["registrations"] += 1
            entry["actors"].add((actor["room"], actor["model"]))
            entry["enemies"].add(actor["enemy"])
    return {
        tpl: {
            "registrations": info["registrations"],
            "layouts": len(info["actors"]),
            "enemies": sorted(info["enemies"]),
        }
        for tpl, info in sorted(groups.items())
    }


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
            wps = approved_waypoints(script, name, ex) if script else []
            for wp in wps:
                wp["template"] = classify_waypoint_template(name, ex, wp)
            ranges = approved_ranges(script, name, ex)
            live = reachable_words(script) if script else set()
            unreachable = [wp for wp in wps if wp["word"] not in live] + \
                          [item for item in ranges if item["jump_word"] not in live]
            rows.append({
                "room": room,
                "model": model,
                "enemy": name,
                "ex": ex,
                "standard_attack_records": standard_attack_count(script),
                "waypoint_candidates": waypoint_candidates(script) if script else [],
                "range_candidates": range_candidates(script) if script else [],
                "approved_waypoints": [wp for wp in wps if wp["word"] in live],
                "approved_ranges": [item for item in ranges if item["jump_word"] in live],
                "unreachable": unreachable,
            })
    return {
        "rooms": len(catalog),
        "combinations": len(rows),
        "standard_attack_combinations": sum(row["standard_attack_records"] > 0 for row in rows),
        "waypoint_candidate_combinations": sum(bool(row["waypoint_candidates"]) for row in rows),
        "range_candidate_combinations": sum(bool(row["range_candidates"]) for row in rows),
        "approved_waypoint_combinations": sum(bool(row["approved_waypoints"]) for row in rows),
        "approved_waypoint_registrations": sum(len(row["approved_waypoints"]) for row in rows),
        "approved_range_combinations": sum(bool(row["approved_ranges"]) for row in rows),
        "approved_range_registrations": sum(len(row["approved_ranges"]) for row in rows),
        "unreachable_registrations": sum(len(row["unreachable"]) for row in rows),
        "templates": template_summary(rows),
        "review_groups": review_groups(rows),
        "note": "Only approved layout matches that can run emit runtime registrations.",
        "actors": rows,
    }


def review_groups(actors: list[dict]) -> list[dict]:
    groups = defaultdict(list)
    for actor in actors:
        waypoint_words = {item["word"] for item in actor["approved_waypoints"]}
        range_words = {item["jump_word"] for item in actor["approved_ranges"]}
        for kind, candidates, key, accepted in (
            ("waypoint", actor["waypoint_candidates"], "polygon_test_word", waypoint_words),
            ("range", actor["range_candidates"], "jump_word", range_words),
        ):
            for candidate in candidates:
                word = candidate[key]
                if word not in accepted:
                    groups[kind, candidate["layout"]].append({
                        "room": actor["room"], "model": actor["model"], "enemy": actor["enemy"], "word": word,
                    })
    return [
        {"behavior": kind, "layout": fingerprint, "actors": matches}
        for (kind, fingerprint), matches in sorted(groups.items(), key=lambda entry: (-len(entry[1]), entry[0]))
    ]


def waypoint_header(report: dict) -> str:
    lines = ["/* Generated by tools/better_ai_audit.py from reviewed native decision points. */"]
    for actor in report["actors"]:
        for profile in actor["approved_waypoints"]:
            if "signature" in profile:
                values = [actor["room"], actor["model"], profile["word"], profile["max_offset"], *profile["signature"]]
                lines.append(f'PE_AI_SCRIPT_WAYPOINT({", ".join(map(str, values))})')
                continue
            values = [actor["room"], actor["model"], profile["word"], *profile["operands"],
                      int(profile.get("require_original_inside", False))]
            lines.append(f'PE_AI_WAYPOINT({", ".join(map(str, values))})')
        for profile in actor["approved_ranges"]:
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
