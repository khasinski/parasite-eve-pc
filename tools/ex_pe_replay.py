"""Replay native PE attack commands on an isolated USA save copy."""

from __future__ import annotations

import argparse
from concurrent.futures import ThreadPoolExecutor
import hashlib
import json
from pathlib import Path
import struct
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "harness"))
from pedebug import card, flows, places
from pedebug.game import Session

FIGHTS = "PE Enhancements/Debug/Fights"
HIGH_DEFENSE_ROOM = 413
HIGH_DEFENSE_FLOOR = 55
SQUIRREL_ID = 0x35
AYA_IN_CARD = 0x100 + 0x20  # SaveRuntimeState.ayaStats
ROUND_AT = AYA_IN_CARD + 0x0B
SPELLS_AT = AYA_IN_CARD + 0x24
PE_FLAGS = {"energy-shot": 0x100000, "liberate": 0x80000}
# Known powers only, leaving unused indices out of the two-column list.
SPELL_MASK = ((1 << 13) - 1) | (1 << 18) | (1 << 19)


def fixture_card(source: Path, target: Path, ex: bool) -> None:
    block = bytearray(source.read_bytes())
    if len(block) != card.BLOCK_SIZE or struct.unpack_from("<I", block, card.CRC_AT)[0] != card.game_crc(block):
        raise ValueError("expected a valid 8 KiB game card block")
    block[ROUND_AT] = 1 if ex else 0
    struct.pack_into("<I", block, SPELLS_AT, SPELL_MASK)
    struct.pack_into("<I", block, card.CRC_AT, card.game_crc(block))
    target.parent.mkdir(parents=True, exist_ok=True)
    target.write_bytes(block)


def battle_ready(battle: dict) -> bool:
    return (battle["active"] and battle["mode"] == 0 and battle["enemies"]
            and battle["player"]["atb"] >= 9000)


def start_fight(session: Session, scenario: str) -> dict:
    if scenario == "plants":
        session.command(f"ini-set {FIGHTS}/Area 1")
        session.command(f"ini-set {FIGHTS}/Fight 16")
        session.command(f"mod-action {FIGHTS}/Start fight")
        expected_room = 85
    elif scenario == "high-defense":
        expected_room = HIGH_DEFENSE_ROOM
        session.command("set-var 8 1")
        session.command(f"set-chrysler-floor {HIGH_DEFENSE_FLOOR}")
        places.warp(session, expected_room, 0x220)
        floor = int(session.command("chrysler-floor").split()[-1])
        if floor != HIGH_DEFENSE_FLOOR:
            raise RuntimeError(f"native floor index {floor} after warp, expected {HIGH_DEFENSE_FLOOR}")
        session.command("set-var 78 0")
        session.command("place 78643200 -29491200")
        for i in range(60):
            if session.battle()["active"]:
                break
            session.press(("up", "down", "left", "right")[i % 4], hold=8, after=2)
    else:
        expected_room = 308
        session.command("set-var 8 1")
        session.command("warp 308 220")
        for _ in range(50):
            session.advance(30)
            if places.room(session)["map"] == expected_room:
                break
        places.actors(session)
        session.battle()
        for direction in ("up", "down", "left", "right"):
            if session.battle()["active"]:
                break
            session.press(direction, hold=90, after=5)

    for _ in range(120):
        session.advance(12)
        battle = session.battle()
        if battle_ready(battle):
            if places.room(session)["map"] != expected_room:
                raise RuntimeError(f"expected to fight in M{expected_room:03}")
            if scenario == "high-defense" and not any(enemy["id"] == SQUIRREL_ID
                                                       for enemy in battle["enemies"]):
                raise RuntimeError("M413 ready combat did not include the expected Squirrel")
            return battle
    raise RuntimeError(f"M{expected_room:03} did not reach a ready ATB gauge")


def tap(session: Session, key: str) -> None:
    session.press(key, hold=2, after=8)


def open_power_list(session: Session) -> None:
    for key in ("triangle", "down", "cross"):
        tap(session, key)


def spend_pe_before_shot(session: Session) -> dict:
    """Spend PE through the native Heal 1 command, then wait for the next ATB."""
    open_power_list(session)
    before = session.battle()
    for _ in range(2):
        tap(session, "cross")
    for _ in range(100):
        session.advance(8)
        current = session.battle()
        pe = current["player"]["pe_raw"]
        if not current["active"]:
            break
        if battle_ready(current) and 0 < pe < before["player"]["pe_raw"]:
            return {"power": "heal-1", "before_raw": before["player"]["pe_raw"], "after_wait_raw": pe}
    raise RuntimeError("Heal 1 did not produce a second turn with a partial PE gauge")


def position_melee_control(session: Session, battle: dict) -> dict:
    aya_x, _, aya_z = session.state.player["position"]
    target = min((enemy for enemy in battle["enemies"] if enemy["hp"] > 0),
                 key=lambda enemy: (enemy["position"][0] - aya_x) ** 2
                                   + (enemy["position"][2] - aya_z) ** 2)
    session.command(f'place-near {target["actor"]} 0x80000')
    return {"kind": "melee range fixture", "target_type": target["type"],
            "target_sub": target["sub"], "requested_distance": 8}


def position_high_defense_control(session: Session, battle: dict) -> dict:
    target = min((enemy for enemy in battle["enemies"]
                  if enemy["id"] == SQUIRREL_ID and enemy["hp"] > 0),
                 key=lambda enemy: enemy["sub"])
    distance = 8 if battle["weapon"]["kind"] == 8 else 48
    session.command(f'place-near {target["actor"]} {distance << 16}')
    return {"kind": "Squirrel range fixture", "target_type": target["type"],
            "target_sub": target["sub"], "requested_distance": distance}


def fire_weapon(session: Session) -> dict:
    """Queue the equipped weapon's default command against the selected enemy."""
    tap(session, "cross")
    session.shot("aim-before-command")
    for _ in range(12):
        tap(session, "cross")
        battle = session.battle()
        if battle["mode"] == 0 and battle["queue_count"] > 0:
            return battle
    raise RuntimeError("weapon command did not start")


def equip_weapon(session: Session, item: int) -> None:
    before = session.command("bag").split()[2].split(",")
    session.command(f"give {item:X}")
    after = session.command("bag").split()[2].split(",")
    slots = [i for i, (old, new) in enumerate(zip(before, after))
             if old == "0" and 0x100 <= int(new, 16) < 0x180]
    if len(slots) != 1:
        raise RuntimeError(f"expected one new equipment slot for weapon 0x{item:02X}")
    session.command(f"equip {slots[0]}")


def capture_post_command_ammo(session: Session) -> str | None:
    """Reopen the native aiming HUD after one command to show its live bullet total."""
    for _ in range(120):
        current = session.battle()
        if not current["active"] or current["player"]["hp"] <= 0:
            break
        if battle_ready(current):
            tap(session, "cross")
            return session.shot("aim-after-command").name
        session.advance(10)
    return None


def cast(args: argparse.Namespace, source: Path, power: str) -> dict:
    settings = "Manage mods/All mods=1\n"
    if args.scenario == "high-defense":
        settings += "PE Enhancements/Combat/Battle frequency=3\n"
    if args.ex_balance:
        settings += "PE Enhancements/Combat/EX Mode Balance/Enabled=1\n"
    output = args.output / power
    with Session(args.exe, output, cards=[source], mods_ini=settings,
                 disc1=args.disc1, disc2=args.disc2) as session:
        flows.load_save(session, flows.slot_of(source))
        session.command(f"set-stat level {args.level}")
        if args.weapon_id is not None:
            equip_weapon(session, args.weapon_id)
        if args.weapon_bonus_atk is not None:
            session.command(f"set-stat weapon-atk {args.weapon_bonus_atk}")
        if args.scenario == "high-defense":
            session.command("set-stat hp-rank 55")
        if args.partial_energy and args.scenario == "plants":
            session.command("set-stat hp 80")
        session.command("trace on")
        ready = start_fight(session, args.scenario)
        if args.weapon_id is not None and ready["weapon"]["id"] != args.weapon_id:
            raise RuntimeError(f"requested weapon 0x{args.weapon_id:02X} was not equipped in combat")

        pe_preparation = spend_pe_before_shot(session) if args.partial_energy else None
        preparation = pe_preparation
        if args.scenario == "high-defense":
            preparation = position_high_defense_control(session, ready)
        if power == "weapon":
            if args.scenario != "high-defense" and ready["weapon"]["kind"] == 8:
                preparation = position_melee_control(session, ready)
            before = session.battle()
            started = fire_weapon(session)
        else:
            open_power_list(session)
            for _ in range(3 if power == "energy-shot" else 7):
                tap(session, "down")
            before = session.battle()
            if before["mode"] != 1 or before["player"]["pe_raw"] <= 0:
                raise RuntimeError(f"{power}: power menu or PE gauge unavailable")
            session.shot("selected-power")
            for _ in range(3 if power == "energy-shot" else 2):
                tap(session, "cross")
            started = session.battle()
            if not started["player"]["status"] & PE_FLAGS[power]:
                raise RuntimeError(f"{power}: native command did not start")

        for _ in range(200):
            session.advance(20)
            after = session.battle()
            if power == "weapon":
                if after["queue_count"] == 0:
                    break
            elif not after["player"]["status"] & PE_FLAGS[power]:
                break
        else:
            raise RuntimeError(f"{power}: native command did not finish")
        session.command("trace off")
        ammo_hud = capture_post_command_ammo(session) if args.ammo_hud else None
        events = [json.loads(line) for line in
                  (session.ctl / "battle.jsonl").read_text(encoding="utf-8").splitlines()]
        hits = [event for event in events if event["event"] == "enemy_hp_commit"
                and event["battle_frame"] >= before["frame"]]
        if not hits:
            raise RuntimeError(f"{power}: no committed enemy damage")
        target_hits = [hit for hit in hits if preparation and
                       (hit["type"], hit["sub"]) ==
                       (preparation.get("target_type"), preparation.get("target_sub"))]
        pre_pe = before["player"]["pe_raw"]
        post_pe = after["player"]["pe_raw"]
        if power != "weapon" and post_pe >= pre_pe:
            raise RuntimeError(f"{power}: missing PE debit")
        return {
            "power": power,
            "preparation": preparation,
            "pe_preparation": pe_preparation,
            "post_command_ammo_hud": ammo_hud,
            "initial_battle": before,
            "started_battle": started,
            "final_battle": after,
            "pe_before_raw": pre_pe,
            "pe_after_raw": post_pe,
            "pe_spent_raw": pre_pe - post_pe,
            "committed_hits": len(hits),
            "fixture_target_hits": len(target_hits),
            "fixture_target_damage": sum(hit["loss"] for hit in target_hits),
            "damage_applied": sum(hit["loss"] for hit in hits),
            "live_hp_removed": sum(max(0, min(hit["before"], hit["loss"])) for hit in hits),
            "hits": hits,
        }


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("exe", "save", "disc1", "disc2", "output"):
        parser.add_argument(f"--{name}", required=True, type=lambda value: Path(value).resolve())
    parser.add_argument("--scenario", choices=("plants", "chrysler", "high-defense"), default="plants")
    parser.add_argument("--level", type=int, default=37, choices=range(1, 100), metavar="1..99")
    modes = parser.add_mutually_exclusive_group()
    modes.add_argument("--weapon-control", action="store_true",
                       help="measure the equipped weapon instead of casting PE")
    modes.add_argument("--partial-energy", action="store_true",
                        help="spend PE on Heal 1 before measuring Energy Shot")
    parser.add_argument("--weapon-id", type=lambda value: int(value, 0), metavar="0xID",
                        help="add and equip a native weapon in the copied test save")
    parser.add_argument("--weapon-bonus-atk", type=int, default=None, metavar="0..500",
                        help="set the equipped weapon's bonus ATK in the copied test save")
    parser.add_argument("--ammo-hud", action="store_true",
                        help="capture the aiming HUD again after the weapon command")
    parser.add_argument("--ex-balance", action="store_true",
                        help="enable PE Enhancements/Combat/EX Mode Balance/Enabled in the test run")
    args = parser.parse_args()
    if args.ammo_hud and not args.weapon_control:
        parser.error("--ammo-hud requires --weapon-control")
    if args.weapon_id is not None and not 1 <= args.weapon_id <= 255:
        parser.error("--weapon-id must be a native item ID between 1 and 255")
    if args.weapon_bonus_atk is not None and not 0 <= args.weapon_bonus_atk <= 500:
        parser.error("--weapon-bonus-atk must be between 0 and 500")
    if args.output.exists():
        parser.error("--output must be a new directory")
    source = args.output / "fixture" / args.save.name
    fixture_card(args.save, source, args.scenario != "plants")
    with ThreadPoolExecutor(max_workers=2) as pool:
        powers = ("weapon",) if args.weapon_control else ("energy-shot",) if args.partial_energy else PE_FLAGS
        results = list(pool.map(lambda power: cast(args, source, power), powers))
    variant = "weapon control" if args.weapon_control else ("partial gauge" if args.partial_energy else "full gauge")
    report = {"scenario": args.scenario, "variant": variant, "ex_round": int(args.scenario != "plants"),
              "fixture_floor": HIGH_DEFENSE_FLOOR if args.scenario == "high-defense" else None,
              "exe_sha256": hashlib.sha256(args.exe.read_bytes()).hexdigest(), "commands": results}
    report_path = args.output / "report.json"
    report_path.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    for result in results:
        print(f'{result["power"]}: {result["committed_hits"]} hits, {result["damage_applied"]} damage, '
              f'{result["live_hp_removed"]} live HP removed, {result["pe_spent_raw"] / 65536:g} PE spent')
    print(report_path)


if __name__ == "__main__":
    main()
