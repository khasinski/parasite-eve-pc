#!/usr/bin/env python3
"""Audit imported enemy attack poses using the same C loader/skinning as RE-Play.

Run from any directory. By default rebuilds the RE1/2/3 enemy models from
existing import catalogs in memory and checks installed packs, writing a CSV.
It neither installs packs nor modifies profiles/disc data. Flags are review
candidates: source hit windows, projectiles, grabs and boss scripts can have
legitimate differences from a standing melee contact.
"""
from __future__ import annotations

import argparse
from collections import Counter
import csv
import io
import json
from pathlib import Path
import re
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]
GAMES = ("re1", "re2", "re3")
COLUMNS = ("asset name clip move frames fps hit marked marks contact front best_frame best_contact "
           "top bottom range radius advance role_overlap status detail").split()


def native_rows(binary: Path, *args: str) -> list[dict]:
    result = subprocess.run([str(binary), *args], text=True, capture_output=True, check=True)
    if result.stderr:
        print(result.stderr.rstrip(), file=sys.stderr)
    reader = csv.DictReader(io.StringIO(result.stdout), delimiter="\t")
    if reader.fieldnames != COLUMNS:
        raise ValueError(f"Unexpected audit output from {binary}: {result.stdout[:200]}")
    rows = list(reader)
    if any(None in row or any(value is None for value in row.values()) for row in rows):
        raise ValueError(f"Incomplete audit output for {' '.join(args)}")
    return rows


def classify(row: dict) -> tuple[str, list[str]]:
    if row["status"] == "body_touch":
        # The source's own code lands it when the body touches the player, on whichever frame
        # (a flier's pass): its pose has no contact frame to check, so it is not a no-windup row.
        return "ok", ["source_body_touch"]
    named = {
        # What the source's own code plays the clip for (PeImpEnemyMoveHints.named): moving only, after
        # a kill, or its own death, so no contact frame to check; a blow on the source's own frames.
        "named_travel": "source_travel", "named_after_kill": "source_after_kill", "named_death": "source_death",
        "named_blow": "source_window", "runtime_spawn": "room_spawn",
    }
    if row["status"] in named:
        return "ok", [named[row["status"]]]
    if row["status"] == "named_blow_outside":
        # its frames lie past the clip's end: the blow can never land
        return "high", ["window_outside_clip"]
    if row["status"] in {"named_unsaid", "named_missing"}:
        return "review", [row["status"]]
    if row["status"] != "attack":
        if row["status"] == "wrong_bank":
            return "high", [row["status"]]
        # mount_unplaced: a rider (PeImpEnemyMount) whose parent's pack isn't here or has no source scale,
        # so where its seats hold it can't be checked
        return ("review" if row["status"] in {"runtime_clip", "no_attacks", "bank_unverified", "mount_unplaced"}
                else row["status"], [row["status"]])
    n = {key: int(row[key]) for key in COLUMNS[3:19]}
    contact = max(0, n["contact"])
    best = max(0, n["best_contact"])
    reasons = []
    priority = "ok"
    # Model coordinates are in PE units; 120 is the standing player's half-width
    # already included by the pack builder. The thresholds screen substantial
    # pose differences, rather than reporting tiny sampling/rounding changes.
    if n["contact"] < 0 or (n["front"] - contact >= 100 and contact < n["front"] * 0.4):
        reasons.append("outside_standing_contact")
        priority = "high"
    if best - contact >= 80 and contact < best * 0.75:
        reasons.append("stronger_contact_at_other_frame")
        priority = "high"
    if n["range"] > max(n["radius"], contact) + 120 + 80:
        reasons.append("range_exceeds_pose")
        if priority == "ok":
            priority = "review"
    if n["marks"] and not n["marked"]:
        reasons.append("hit_differs_from_source_marker")
        if priority == "ok":
            priority = "review"
    if not n["marked"] and n["hit"] in (0, n["frames"] - 1):
        reasons.append("unmarked_boundary_hit")
        if priority == "ok":
            priority = "review"
    if n["role_overlap"]:
        reasons.append("attack_reuses_base_role")
        if priority == "ok":
            priority = "review"
    return priority, reasons


def pack_dirs(paths: list[Path]) -> list[Path]:
    found = set()
    for path in paths:
        if path.is_file() and path.name == "enemy.json":
            found.add(path.parent.resolve())
        elif path.is_dir():
            found.update(file.parent.resolve() for file in path.rglob("enemy.json"))
        else:
            raise ValueError(f"Pack path does not exist: {path}")
    return sorted(found)


def annotate(rows: list[dict], origin: str, path: Path) -> list[dict]:
    for row in rows:
        priority, reasons = classify(row)
        row.update(origin=origin, location=str(path), priority=priority, flags=";".join(reasons))
    return rows


def check_trace(directory: Path) -> int:
    """Match one battle's existing impact log to native HP and Aya action events."""
    log = directory / "config" / "pe_mods.log"
    trace = directory / "ctl" / "battle.jsonl"
    impacts = re.findall(r"battle: (.+?) impact (\S+) frame (\d+) \(battle frame (\d+)(?:, slot (-?\d+))?\)",
                         log.read_text(encoding="utf-8", errors="replace"))
    events = [json.loads(line) for line in trace.read_text(encoding="utf-8").splitlines() if line.strip()]
    native = [event for event in events if event.get("event") == "hp_loss_admitted" and event.get("source") == 1]
    hurt = {(e.get("frame"), e.get("battle_frame")) for e in events if e.get("event") == "action_mode"
            and e.get("type") == 0 and 0 <= e.get("mode", 99) < 4}
    # The impact log records battle-relative frames. Multiple battles reuse
    # those numbers, and cannot be safely paired without separate traces.
    if any(int(b[3]) < int(a[3]) for a, b in zip(impacts, impacts[1:])):
        raise ValueError(f"{directory}: multiple battles detected; audit one battle per trace")
    counts = Counter()
    for enemy, clip, frame, battle_frame, slot in impacts:
        matches = [e for e in native if e.get("battle_frame") == int(battle_frame)
                   and (not slot or int(slot) < 0 or e.get("attacker_slot") == int(slot))]
        if len(matches) != 1:
            result = "ambiguous_or_unresolved"
        elif matches[0]["loss"] >= matches[0]["before"]:
            result = "lethal_review"
        elif (matches[0]["frame"], int(battle_frame)) in hurt:
            result = "matched"
        else:
            result = "hurt_missing_or_guarded"
        counts[result] += 1
        if result != "matched":
            print(f"  {enemy}/{clip} pose {frame}, battle frame {battle_frame}: {result}")
    if not impacts:
        print(f"Trace {directory}: no imported attack impacts recorded")
    else:
        print(f"Trace {directory}: {len(impacts)} impacts, {dict(counts)}")
    return len(impacts)


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--build-dir", type=Path, default=ROOT / "build-linux")
    parser.add_argument("--catalog", type=Path, help="import/store directory; default is build-dir/userdata/import/store")
    parser.add_argument("--no-catalog", action="store_true", help="only inspect installed packs and/or traces")
    parser.add_argument("--games", nargs="+", choices=GAMES, default=GAMES)
    parser.add_argument("--packs", type=Path, action="append", default=[], help="pack or directory tree; repeat as needed")
    parser.add_argument("--no-default-packs", action="store_true")
    parser.add_argument("--trace-dir", type=Path, action="append", default=[], help="one-battle Game harness run directory")
    parser.add_argument("--output", type=Path, help="CSV path; default is build-dir/enemy-animation-audit.csv")
    parser.add_argument("--no-build", action="store_true", help="use an already-built test executable")
    parser.add_argument("--top", type=int, default=20, help="maximum high-priority rows printed")
    args = parser.parse_args()
    build = args.build_dir.resolve()
    binary = build / "mods" / ("test-mod-enemy-guess.exe" if sys.platform == "win32" else "test-mod-enemy-guess")
    catalog = (args.catalog or build / "userdata" / "import" / "store").resolve()
    paths = list(args.packs)
    default_packs = build / "userdata" / "pe_enemies"
    if not args.no_default_packs and default_packs.is_dir():
        paths.append(default_packs)
    packs = pack_dirs(paths)
    games = [game for game in args.games if (catalog / game / "catalog.json").is_file()] if not args.no_catalog else []
    if not args.no_catalog:
        missing = sorted(set(args.games) - set(games))
        if missing:
            print(f"Catalogs unavailable: {', '.join(missing)}", file=sys.stderr)
    if not (games or packs or args.trace_dir):
        parser.error("No catalogs, packs, or traces available; specify --catalog or --packs")
    if games or packs:
        if not args.no_build:
            subprocess.run(["cmake", "--build", str(build), "--target", "test-mod-enemy-guess"], check=True)
        if not binary.is_file():
            parser.error(f"Audit executable not found: {binary}")
    rows = []
    for game in games:
        print(f"Auditing {game} source catalog...", flush=True)
        batch = annotate(native_rows(binary, "--audit-catalog", str(catalog), game), "catalog", catalog)
        rows.extend(batch)
        print(f"  {len({r['asset'] for r in batch})} assets, {sum(r['status'] == 'attack' for r in batch)} attack clips", flush=True)
    for pack in packs:
        rows.extend(annotate(native_rows(binary, "--audit-pack", str(pack)), "installed", pack))
    if rows:
        output = (args.output or build / "enemy-animation-audit.csv").resolve()
        output.parent.mkdir(parents=True, exist_ok=True)
        rows.sort(key=lambda r: ({"high": 0, "review": 1, "error": 2, "ok": 3, "scene": 4}.get(r["priority"], 5), r["asset"], r["clip"], r["location"]))
        with output.open("w", encoding="utf-8", newline="") as file:
            writer = csv.DictWriter(file, fieldnames=["priority", "flags", "origin", "location", *COLUMNS])
            writer.writeheader()
            writer.writerows(rows)
        print(f"Audited {len({(r['origin'], r['location'], r['asset']) for r in rows})} assets; "
              f"{sum(r['status'] == 'attack' for r in rows)} attacks. Results: {dict(Counter(r['priority'] for r in rows))}")
        print(f"Report: {output}")
        for row in [r for r in rows if r["priority"] == "high"][:max(0, args.top)]:
            if row["status"] != "attack":
                print(f"  {row['asset']}: {row['detail']}")
            else:
                print(f"  {row['asset']} {row['clip']} move {row['move']}: hit {row['hit']}, best contact {row['best_frame']} "
                      f"({row['contact']} -> {row['best_contact']} units): {row['flags']}")
    for directory in args.trace_dir:
        check_trace(directory.resolve())
    return 0


if __name__ == "__main__":
    try:
        raise SystemExit(main())
    except (OSError, ValueError, subprocess.CalledProcessError) as error:
        print(f"Audit failed: {error}", file=sys.stderr)
        raise SystemExit(1)
