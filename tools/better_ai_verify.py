"""Regenerate or check Better AI registrations, build, and replay stock encounters."""

from __future__ import annotations

import argparse
from concurrent.futures import ThreadPoolExecutor
from dataclasses import dataclass
import json
from pathlib import Path
import subprocess
import sys
import tempfile

from better_ai_audit import ROOT, Game, audit, waypoint_header

sys.path.insert(0, str(ROOT / "harness"))
from pedebug import flows, places
from pedebug.game import Session

HEADER = ROOT / "mods/pe_better_ai/pe_ai_generated_waypoints.h"
FIGHTS = "PE Enhancements/Debug/Fights"
SETTING = "PE Enhancements/Combat/Better AI/Enabled"


@dataclass(frozen=True)
class Encounter:
    name: str
    area: int
    choice: int
    room: int
    expected_count: tuple[int, ...]
    observed_type: int | None = None
    kite: bool = False


@dataclass
class Replay:
    samples: list[dict]
    damage: list[dict]
    decisions: list[dict]


ENCOUNTERS = (
    Encounter("slimes-m137", 3, 0, 137, (3,), 4),
    Encounter("slimes-m141", 3, 3, 141, (3,), 7),
    Encounter("blackbirds-m081", 1, 13, 81, (4, 5)),
    Encounter("plants-m085", 1, 16, 85, (3,)),
    Encounter("rats-m030", 0, 0, 30, (2,)),
    Encounter("snakes-m059", 1, 0, 59, (2,)),
    Encounter("spiders-m104", 2, 2, 104, (2,)),
    Encounter("dogman-m107", 2, 3, 107, (2,)),
    Encounter("yellow-rat-m110", 2, 4, 110, (3, 4)),
    Encounter("boss-m149", 3, 6, 149, (1,)),
)

TEMPLATE_ENCOUNTERS = (
    Encounter("red-snakes-m066", 1, 6, 66, (2,), kite=True),
    Encounter("blackbird-split-m067", 1, 8, 67, (3,), kite=True),
    Encounter("snakes-split-m078", 1, 11, 78, (2,), kite=True),
    Encounter("bear-blackbird-m080", 1, 12, 80, (2, 3), kite=True),
    Encounter("monkeys-m083", 1, 14, 83, (2,), kite=True),
    Encounter("spiders-m113", 2, 5, 113, (4, 5), kite=True),
    Encounter("flies-m140", 3, 2, 140, (3,), kite=True),
    Encounter("ratman-fly-m146", 3, 5, 146, (2,), kite=True),
)


def replay(case: Encounter, enabled: bool, exe: Path, save: Path,
           disc1: Path, disc2: Path, output: Path) -> Replay:
    label = f"{case.name}-{'on' if enabled else 'off'}"
    settings = f"Manage mods/All mods=1\n{SETTING}={int(enabled)}\n"
    with Session(exe, output / label, cards=[save], mods_ini=settings, disc1=disc1, disc2=disc2) as session:
        flows.load_save(session, flows.slot_of(save))
        session.command("trace on")
        session.command(f"ini-set {FIGHTS}/Area {case.area}")
        session.command(f"ini-set {FIGHTS}/Fight {case.choice}")
        session.command(f"mod-action {FIGHTS}/Start fight")
        for _ in range(100):
            session.advance(20)
            battle = session.ask_json("battle-state")
            if battle["active"] and battle["mode"] == 0 and battle["enemies"]:
                break
        else:
            raise RuntimeError(f"{label} did not reach active combat")

        room = places.room(session)["map"]
        count = len(battle["enemies"])
        if room != case.room or count not in case.expected_count:
            raise RuntimeError(f"{label} reached M{room:03} with {count} enemies")
        actors = places.actors(session)

        samples = []
        dirs = ("right", "down", "left", "up")
        for step in range(48):
            sample = session.ask_json("battle-state")
            if not sample["active"]:
                break
            samples.append(sample)
            if case.kite:
                session.press(dirs[(step // 4) % 4], hold=10, after=2)
            else:
                session.advance(12)
        if len(samples) < 2 or samples[-1]["frame"] <= samples[0]["frame"]:
            raise RuntimeError(f"{label} did not advance in combat")
        session.command("trace off")
        events = [json.loads(line) for line in (session.ctl / "battle.jsonl").read_text(encoding="utf-8").splitlines()]
        damage = [event for event in events if event["event"] == "hp_loss_admitted"]
        decisions = [event for event in events if event["event"] == "enemy_ai_decision"]
    (output / f"{label}.json").write_text(
        json.dumps({"initial_actors": actors, "samples": samples,
                    "damage": damage, "decisions": decisions}, indent=2) + "\n",
        encoding="utf-8"
    )
    return Replay(samples, damage, decisions)


def check_bounds(off: Replay, on: Replay) -> list[str]:
    """Verify Better AI never pushes an enemy off the walkmesh or out of camera."""
    violations: list[str] = []
    off_always_on_floor: dict[tuple[int, int], bool] = {}
    off_always_in_camera: dict[tuple[int, int], bool] = {}
    for sample in off.samples:
        for e in sample["enemies"]:
            key = (e["type"], e["sub"])
            if e.get("hp", 1) <= 0:
                continue
            off_always_on_floor[key] = off_always_on_floor.get(key, True) and bool(e.get("on_floor", True))
            scr = e.get("screen")
            if scr and (scr[0] != 0 or scr[1] != 0):
                in_cam = -16 <= scr[0] <= 336 and -16 <= scr[1] <= 240
                off_always_in_camera[key] = off_always_in_camera.get(key, True) and in_cam

    for sample in on.samples:
        frame = sample["frame"]
        for e in sample["enemies"]:
            key = (e["type"], e["sub"])
            if e.get("hp", 1) <= 0:
                continue
            if off_always_on_floor.get(key) and not e.get("on_floor", True):
                violations.append(f"frame {frame} actor {key} left floor")
                break
            scr = e.get("screen")
            if off_always_in_camera.get(key) and scr and (scr[0] != 0 or scr[1] != 0):
                if not (-16 <= scr[0] <= 336 and -16 <= scr[1] <= 240):
                    violations.append(f"frame {frame} actor {key} left camera {scr}")
                    break
        if violations:
            break
    return violations


def compare(case: Encounter, off: Replay, on: Replay) -> dict:
    def initial_roster(replay: Replay) -> list[tuple[int, int, int]]:
        return sorted((enemy["type"], enemy["sub"], enemy["id"]) for enemy in replay.samples[0]["enemies"])

    if initial_roster(off) != initial_roster(on):
        return {"encounter": case.name, "check": "same starting roster", "passed": False}
    if off.decisions:
        return {"encounter": case.name, "check": "no AI decisions with toggle off", "passed": False}
    bounds_violations = check_bounds(off, on)
    if bounds_violations:
        return {"encounter": case.name, "check": "wall/floor and camera bounds",
                "passed": False, "violations": bounds_violations}
    if case.room in (30, 59, 66, 67, 78, 80, 83, 104, 107, 110, 113, 140, 146):
        return {"encounter": case.name, "check": "both runs reached and advanced in combat (bounds ok)",
                "passed": True, "decisions": len(on.decisions),
                "note": "Range and waypoint triggers require separate evidence."}
    if case.room == 81:
        original_damage = [(event["source"], event["loss"]) for event in off.damage]
        adjusted_damage = [(event["source"], event["loss"]) for event in on.damage]
        delays = [after["battle_frame"] - before["battle_frame"]
                  for before, after in zip(off.damage, on.damage)]
        return {
            "encounter": case.name,
            "check": "same damage with a later hit",
            "passed": original_damage == adjusted_damage and any(delay > 0 for delay in delays)
            and any(event["decision"] == "defer" for event in on.decisions),
            "hit_delays": delays,
        }
    if case.room == 85:
        return {"encounter": case.name, "check": "native return to approach was accepted",
                "passed": any(event["decision"] == "return_to_approach" for event in on.decisions)}
    if case.observed_type is None:
        return {"encounter": case.name, "check": "boss sample and damage equality", "passed": off == on}

    def positions(samples: list[dict]) -> dict:
        return {
            (sample["frame"], enemy["sub"]): enemy["position"]
            for sample in samples
            for enemy in sample["enemies"]
            if enemy["type"] == case.observed_type
        }

    original, adjusted = positions(off.samples), positions(on.samples)
    changed = sorted(key for key in original.keys() & adjusted.keys() if original[key] != adjusted[key])
    return {
        "encounter": case.name,
        "check": "accepted lateral waypoint and sampled position difference",
        "passed": bool(changed) and any(
            event["decision"] == "waypoint" and event["type"] == case.observed_type
            for event in on.decisions
        ),
        "first_changed_frame": changed[0][0] if changed else None,
    }


def adapter_coverage(findings: dict, decisions: list[dict]) -> list[dict]:
    observed = {(event["room"], event["model"], event["decision"], event["word"])
                for event in decisions}
    triggered_templates: set[str] = set()
    for actor in findings["actors"]:
        room, model = actor["room"], actor["model"]
        for waypoint in actor["approved_waypoints"]:
            word = waypoint["word"] + 2 * len(waypoint.get("signature", (0,) * 7))
            if (room, model, "waypoint", word) in observed and "template" in waypoint:
                triggered_templates.add(waypoint["template"])
    cases = []
    for actor in findings["actors"]:
        room, model = actor["room"], actor["model"]
        for item in actor["approved_ranges"]:
            word = item["fallback_word"]
            cases.append({
                "room": room, "model": model, "enemy": actor["enemy"], "decision": "range_fallback",
                "word": word, "status": "triggered" if (room, model, "range_fallback", word) in observed else "connected",
            })
        for waypoint in actor["approved_waypoints"]:
            word = waypoint["word"] + 2 * len(waypoint.get("signature", (0,) * 7))
            tpl = waypoint.get("template", "unknown")
            status = ("triggered" if (room, model, "waypoint", word) in observed
                      else "template_triggered" if tpl in triggered_templates else "connected")
            cases.append({
                "room": room, "model": model, "enemy": actor["enemy"], "decision": "waypoint",
                "template": tpl, "word": word, "status": status,
            })
    return cases


def template_coverage(findings: dict, decisions: list[dict]) -> dict[str, dict]:
    observed = {(event["room"], event["model"], event["decision"], event["word"])
                for event in decisions}
    summary = {tpl: {**info, "triggered_rooms": [], "status": "connected"}
               for tpl, info in findings.get("templates", {}).items()}
    for actor in findings["actors"]:
        room, model = actor["room"], actor["model"]
        for waypoint in actor["approved_waypoints"]:
            word = waypoint["word"] + 2 * len(waypoint.get("signature", (0,) * 7))
            tpl = waypoint.get("template")
            if tpl in summary and (room, model, "waypoint", word) in observed:
                if room not in summary[tpl]["triggered_rooms"]:
                    summary[tpl]["triggered_rooms"].append(room)
                summary[tpl]["status"] = "template_triggered"
    return summary


def shared_attack_coverage(findings: dict, decisions: list[dict]) -> list[dict]:
    observed = {(event["room"], event["model"]) for event in decisions
                if event["decision"] in ("defer", "return_to_approach")}
    return [
        {
            "room": actor["room"], "model": actor["model"], "enemy": actor["enemy"],
            "standard_attack_records": actor["standard_attack_records"],
            "spacing": "triggered" if (actor["room"], actor["model"]) in observed
            else "eligible" if actor["standard_attack_records"] else "needs review",
        }
        for actor in findings["actors"]
    ]


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--disc1", required=True, type=Path)
    parser.add_argument("--disc2", type=Path)
    parser.add_argument("--save", type=Path, help="A playable memory card save block")
    parser.add_argument("--build-dir", type=Path, help="Configured desktop CMake build with mods")
    parser.add_argument("--static-only", action="store_true", help="Check the generated header against Disc 1")
    parser.add_argument("--regenerate", action="store_true", help="Rewrite the checked-in generated header")
    parser.add_argument("--skip-build", action="store_true", help="Use the executable already in the build directory")
    parser.add_argument("--templates", action="store_true", help="Also run representative fights for additional script templates")
    options = parser.parse_args()
    if options.static_only and (options.regenerate or options.skip_build):
        parser.error("--static-only checks the existing header")
    if options.regenerate and options.skip_build:
        parser.error("regeneration requires a fresh build")
    if not options.static_only and not all((options.disc2, options.save, options.build_dir)):
        parser.error("replays require --disc2, --save and --build-dir")
    disc1 = options.disc1.resolve()

    game = Game(disc1)
    try:
        if game.exe_name != "SLUS_006.62":
            parser.error("verification uses the USA Disc 1 catalog")
        findings = audit(game)
        generated = waypoint_header(findings)
    finally:
        game.disc.f.close()
    current = HEADER.read_text(encoding="utf-8") if HEADER.is_file() else None
    if options.regenerate and current != generated:
        HEADER.write_text(generated, encoding="utf-8")
    if not options.regenerate and current != generated:
        parser.exit(1, "Generated adapter header is stale. Regenerate it with the audit tool.\n")
    if options.static_only:
        print(f'PASS: {findings["approved_waypoint_registrations"]} waypoint and '
              f'{findings["approved_range_registrations"]} range registrations match the disc')
        return

    disc2, save, build = (value.resolve() for value in (options.disc2, options.save, options.build_dir))
    if not (build / "CMakeCache.txt").is_file():
        parser.error("--build-dir must already be configured")
    if not options.skip_build:
        subprocess.run(["cmake", "--build", str(build), "--target", "parasite-eve-pc", "--parallel", "6"],
                       check=True)
    exe = build / ("parasite-eve-pc.exe" if sys.platform == "win32" else "parasite-eve-pc")
    output = Path(tempfile.mkdtemp(prefix="better-ai-verify-", dir=build))
    print(f"Writing verification results to {output}", flush=True)
    selected = ENCOUNTERS + (TEMPLATE_ENCOUNTERS if options.templates else ())
    with ThreadPoolExecutor(max_workers=3) as pool:
        jobs = {
            (case, enabled): pool.submit(replay, case, enabled, exe, save, disc1, disc2, output)
            for case in selected
            for enabled in (False, True)
        }
        checks = []
        decisions = []
        for case in selected:
            try:
                off, on = jobs[case, False].result(), jobs[case, True].result()
                checks.append(compare(case, off, on))
                decisions.extend(on.decisions)
            except (OSError, RuntimeError, ValueError) as error:
                checks.append({"encounter": case.name, "check": "replay", "passed": False, "error": str(error)})
    report = {
        "generated_header_matches": True,
        "registered_waypoints": findings["approved_waypoint_registrations"],
        "registered_ranges": findings["approved_range_registrations"],
        "checks": checks,
        "template_coverage": template_coverage(findings, decisions),
        "generated_adapter_coverage": adapter_coverage(findings, decisions),
        "shared_attack_coverage": shared_attack_coverage(findings, decisions),
        "pending": ["range fallback", "EX live encounters", "visual cue timing"],
    }
    (output / "report.json").write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    for check in checks:
        print(f'{check["encounter"]}: {"PASS" if check["passed"] else "FAIL"} ({check["check"]})')
    if not all(check["passed"] for check in checks):
        sys.exit(1)


if __name__ == "__main__":
    main()
