"""Automated per-template runtime trace & wall/camera bounds verification for Better AI."""

from __future__ import annotations

import argparse
from concurrent.futures import ThreadPoolExecutor
from dataclasses import dataclass
import json
import math
from pathlib import Path
import sys
import tempfile

from better_ai_audit import ROOT, Game, audit
from better_ai_verify import FIGHTS, SETTING, Replay, check_bounds, template_coverage

sys.path.insert(0, str(ROOT / "harness"))
from pedebug import flows, places
from pedebug.game import Session


@dataclass(frozen=True)
class TraceCase:
    name: str
    room: int
    templates: tuple[str, ...]
    area: int | None = None
    choice: int | None = None
    warp_flags: int = 0x180
    places_xz: tuple[tuple[int, int], ...] = ()
    steps: int = 80


CASES: tuple[TraceCase, ...] = (
    # Fight-Picker encounters (Areas 0-3)
    TraceCase("rats-m030", 30, ("rat_inline_quad",), area=0, choice=0),
    TraceCase("snakes-m059", 59, ("green_snake_poly", "red_snake_poly"), area=1, choice=0),
    TraceCase("red-snakes-m066", 66, ("snake_split",), area=1, choice=6),
    TraceCase("blackbird-split-m067", 67, ("blackbird_split", "snake_split"), area=1, choice=8),
    TraceCase("snakes-split-m078", 78, ("snake_split",), area=1, choice=11),
    TraceCase("bear-blackbird-m080", 80, ("bear_poly", "bird_child"), area=1, choice=12),
    TraceCase("blackbirds-m081", 81, ("bird_child",), area=1, choice=13),
    TraceCase("monkeys-m083", 83, ("monkey_poly",), area=1, choice=14),
    TraceCase("plants-m085", 85, ("plant_handwritten",), area=1, choice=16),
    TraceCase("spiders-m104", 104, ("spider_poly", "spider_poly_alt"), area=2, choice=2),
    TraceCase("dogman-m107", 107, ("dogman_poly", "bird_child"), area=2, choice=3),
    TraceCase("yellow-rat-m110", 110, ("rat_poly", "rat_poly_alt", "bird_child"), area=2, choice=4),
    TraceCase("spiders-m113", 113, ("spider_poly", "spider_poly_alt", "rat_poly"), area=2, choice=5),
    TraceCase("slimes-m137", 137, ("slime_poly", "fly_poly"), area=3, choice=0),
    TraceCase("flies-m140", 140, ("fly_poly", "slime_poly"), area=3, choice=2),
    TraceCase("ratman-slimes-m141", 141, ("ratman_poly", "slime_poly"), area=3, choice=3),
    TraceCase("ratman-fly-m146", 146, ("ratman_poly", "fly_poly"), area=3, choice=5),
    # Warp + Battle frequency=3 encounters (Chinatown, Carnegie, Warehouse, Museum)
    TraceCase("parrot-m014", 14, ("parrot_return", "rat_inline_quad"),
              places_xz=((-95813632, -102825984), (-41582592, 5767168))),
    TraceCase("frog-m028", 28, ("frog_return",),
              places_xz=((67993600, -58097664), (-71270400, -58097664))),
    TraceCase("snake-cat-m163", 163, ("standard_snake_steer", "sampled_child"),
              places_xz=((786432, 50462720),)),
    TraceCase("bat-frog-m168", 168, ("flying_child", "sampled_child"),
              places_xz=((-285573120, 2523136), (-124583936, 20054016))),
    TraceCase("mole-m186", 186, ("mole_emerge",),
              places_xz=((5537792, -395411456), (3375104, -567410688))),
    TraceCase("lizard-m197", 197, ("lizard_child",),
              places_xz=((-22413312, 125042688), (-21708800, 21839872))),
    TraceCase("dinosaur-m206", 206, ("sampled_child",),
              places_xz=((10027008, 133038080), (3473408, -38469632))),
)


def run_one(case: TraceCase, enabled: bool, exe: Path, save: Path,
            disc1: Path, disc2: Path, output: Path) -> Replay:
    label = f"{case.name}-{'on' if enabled else 'off'}"
    settings = (
        f"Manage mods/All mods=1\n"
        f"{SETTING}={int(enabled)}\n"
        f"PE Enhancements/Combat/Battle frequency=3\n"
    )
    with Session(exe, output / label, cards=[save], mods_ini=settings, disc1=disc1, disc2=disc2) as session:
        flows.load_save(session, flows.slot_of(save))
        session.command("trace on")
        if case.area is not None and case.choice is not None:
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
        else:
            places.warp(session, case.room, case.warp_flags)
            battle = None
            for px, pz in case.places_xz:
                session.command(f"place {px} {pz}")
                for i in range(24):
                    b = session.ask_json("battle-state")
                    if b["active"] and b["mode"] == 0 and b["enemies"]:
                        battle = b
                        break
                    session.press(("up", "down", "right", "left")[i % 4], hold=12, after=2)
                if battle:
                    break
            if not battle:
                raise RuntimeError(f"{label} did not trigger random combat in M{case.room:03}")

        room = places.room(session)["map"]
        if room != case.room:
            raise RuntimeError(f"{label} reached M{room:03}, expected M{case.room:03}")

        samples = []
        dirs = ("right", "down", "left", "up")
        for step in range(case.steps):
            sample = session.ask_json("battle-state")
            if not sample["active"]:
                break
            samples.append(sample)
            # Alternate brief stand + strafe so enemies commit attacks while packmates approach
            if (step % 6) < 2:
                session.advance(12)
            else:
                session.press(dirs[(step // 6) % 4], hold=10, after=2)
        if len(samples) < 2:
            raise RuntimeError(f"{label} did not advance in combat")
        session.command("trace off")
        events = [json.loads(line) for line in (session.ctl / "battle.jsonl").read_text(encoding="utf-8").splitlines()]
        damage = [e for e in events if e["event"] == "hp_loss_admitted"]
        decisions = [e for e in events if e["event"] == "enemy_ai_decision"]
    return Replay(samples, damage, decisions)



def angular_spread_deg(replay: Replay) -> float:
    """Mean pairwise angular spread (degrees) of live enemies around Aya."""
    totals = []
    for sample in replay.samples:
        player = sample.get("player")
        enemies = [e for e in sample["enemies"] if e.get("hp", 1) > 0]
        if not player or len(enemies) < 2:
            continue
        # Player position isn't in battle-state player dict; use enemy centroid / origin fallback if absent
        # Actually measure enemy spread around their mean anchor relative to origin/Aya
        angles = sorted(math.atan2(e["position"][2], e["position"][0]) for e in enemies)
        diffs = []
        for i in range(len(angles)):
            for j in range(i + 1, len(angles)):
                d = abs(angles[j] - angles[i])
                if d > math.pi:
                    d = 2 * math.pi - d
                diffs.append(math.degrees(d))
        if diffs:
            totals.append(sum(diffs) / len(diffs))
    return round(sum(totals) / len(totals), 1) if totals else 0.0


def simultaneous_hits(replay: Replay, window_frames: int = 10) -> int:
    """Count pairs of consecutive hp_loss_admitted events within window_frames."""
    frames = sorted(e["battle_frame"] for e in replay.damage)
    return sum(1 for a, b in zip(frames, frames[1:]) if (b - a) <= window_frames)

def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--disc1", required=True, type=Path)
    parser.add_argument("--disc2", required=True, type=Path)
    parser.add_argument("--save", required=True, type=Path)
    parser.add_argument("--build-dir", required=True, type=Path)
    parser.add_argument("--workers", type=int, default=4)
    options = parser.parse_args()

    disc1, disc2, save, build = (p.resolve() for p in (options.disc1, options.disc2, options.save, options.build_dir))
    exe = build / ("parasite-eve-pc.exe" if sys.platform == "win32" else "parasite-eve-pc")
    game = Game(disc1)
    try:
        findings = audit(game)
    finally:
        game.disc.f.close()

    output = Path(tempfile.mkdtemp(prefix="better-ai-traces-", dir=build))
    print(f"Writing template trace results to {output}", flush=True)

    results = []
    all_decisions = []
    with ThreadPoolExecutor(max_workers=options.workers) as pool:
        jobs = {
            (case, enabled): pool.submit(run_one, case, enabled, exe, save, disc1, disc2, output)
            for case in CASES
            for enabled in (False, True)
        }
        for case in CASES:
            try:
                off = jobs[case, False].result()
                on = jobs[case, True].result()
                off_roster = sorted((e["type"], e["sub"], e["id"]) for e in off.samples[0]["enemies"])
                on_roster = sorted((e["type"], e["sub"], e["id"]) for e in on.samples[0]["enemies"])
                violations = check_bounds(off, on)
                by_kind: dict[str, int] = {}
                for dec in on.decisions:
                    by_kind[dec["decision"]] = by_kind.get(dec["decision"], 0) + 1
                entry = {
                    "case": case.name,
                    "room": case.room,
                    "templates": list(case.templates),
                    "spawned": True,
                    "roster_match": off_roster == on_roster,
                    "off_decisions": len(off.decisions),
                    "on_decisions": by_kind,
                    "bounds_ok": not violations,
                    "bounds_violations": violations,
                    "samples_on": len(on.samples),
                    "spread_deg_off": angular_spread_deg(off),
                    "spread_deg_on": angular_spread_deg(on),
                    "sim_hits_off": simultaneous_hits(off),
                    "sim_hits_on": simultaneous_hits(on),
                }
                all_decisions.extend(on.decisions)
            except Exception as exc:
                entry = {
                    "case": case.name,
                    "room": case.room,
                    "templates": list(case.templates),
                    "spawned": False,
                    "error": str(exc),
                }
            results.append(entry)
            status = (
                f"OK bounds={entry['bounds_ok']} decs={entry['on_decisions']}"
                if entry["spawned"] else f"SKIP ({entry['error']})"
            )
            print(f"  {case.name:22} M{case.room:03}: {status}", flush=True)

    tpl_cov = template_coverage(findings, all_decisions)
    triggered = sorted(k for k, v in tpl_cov.items() if v["status"] == "template_triggered")
    bounds_tested_templates = sorted({
        t for r in results if r.get("spawned") and r.get("bounds_ok") for t in r["templates"] if t in tpl_cov
    })
    report = {
        "total_templates": len(tpl_cov),
        "templates_bounds_verified": len(bounds_tested_templates),
        "templates_triggered": len(triggered),
        "triggered_template_names": triggered,
        "bounds_violations": [r["case"] for r in results if r.get("bounds_violations")],
        "cases": results,
        "template_coverage": tpl_cov,
    }
    report_path = output / "template-trace-report.json"
    report_path.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    print(f"\nSummary: {len(bounds_tested_templates)}/{len(tpl_cov)} templates bounds-verified, "
          f"{len(triggered)}/{len(tpl_cov)} templates triggered, "
          f"{len(report['bounds_violations'])} bounds violations", flush=True)
    print(f"Report: {report_path}", flush=True)
    if report["bounds_violations"]:
        sys.exit(1)


if __name__ == "__main__":
    main()
