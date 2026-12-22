"""RE-Play's own screens captured in a real room (T1-7): the status screen's four tabs, the item box,
the pause menu, each at the PS1's 320x240 (software) and in the GPU renderer at a high internal
resolution, widescreen. Then the status screen opened and closed again and again, the game's memory
read before and after. Writes PNGs and a report to the work folder; a person checks the pictures for
clipping. usage: re_play_ui_capture.py EXE WORK (PE_TEST_DISC, PE_TEST_RE2_DISC)"""

import argparse
import json
import os
import time
from pathlib import Path

from enemy_import_fights import CROSS, START, Failed, Game, check
from re2_alligator_canister import TESTING, encounter_log, room_state
from re_battle_capture import read_frame

INI = "Cheats/God mode=1\nManage mods/Play imported games=1\n"
SELECT, RIGHT, LEFT, CIRCLE = 1, 32, 128, 0x2000
ROOM = (2, 8)                      # 2-08: a typewriter and an item box
CYCLES = 30


def png(ppm, out):
    try:
        from PIL import Image
    except ImportError:
        return None
    w, h, pixels = read_frame(ppm)
    Image.frombytes("RGB", (w, h), pixels).save(out)
    return out


def rss_kb(game):
    for line in Path(f"/proc/{game.child.pid}/status").read_text().splitlines():
        if line.startswith("VmRSS:"):
            return int(line.split()[1])
    return -1


def shoot(game, name, shots):
    path = game.work / name
    game.raw(f"capture {path}")
    w, h, _ = read_frame(path.with_suffix(".ppm"))
    png(path.with_suffix(".ppm"), path.with_suffix(".png"))
    shots.append(dict(name=name, width=w, height=h, vblank=game.vblank))


def run(exe, disc, re2_disc, work, mode, extra):
    def import_disc(config):
        folders = config / "import" / "folders.txt"
        folders.parent.mkdir()
        folders.write_text(f"{re2_disc.parent}\n", encoding="utf-8")

    game = Game(exe, str(disc), work, setup=import_disc, ini=INI, headless=mode, extra_args=extra)
    shots, report = [], {}
    try:
        game.ask("mod-action Import/Scan RE2")
        for _ in range(240):
            if "automatic import:" in encounter_log(game):
                break
            time.sleep(0.5)
            game.adv(2)
        else:
            raise Failed("RE2 disc scan did not finish")
        game.ask("mod-action Play imported games/Refresh the list")
        game.ask("mod-action Play imported games/Start")
        game.ask(f"ini-set {TESTING}/Stage {ROOM[0]}")
        game.ask(f"ini-set {TESTING}/Room {ROOM[1]}")
        game.ask(f"mod-action {TESTING}/Go to that room")
        game.adv(250)
        check(room_state(game)["Status"].startswith("Room 2-08"), room_state(game))
        shoot(game, "field", shots)

        game.press(START, after=40)
        for tab in range(4):
            shoot(game, f"status-tab{tab}", shots)
            game.press(RIGHT, after=30)
        game.press(CIRCLE, after=40)
        shoot(game, "status-closed", shots)

        before = rss_kb(game)
        for _ in range(CYCLES):
            game.press(START, after=25)
            game.press(CIRCLE, after=25)
        after = rss_kb(game)
        shoot(game, "after-cycles", shots)

        game.press(SELECT, after=40)
        shoot(game, "pause", shots)
        game.press(CIRCLE, after=40)
        game.press(CIRCLE, after=40)

        game.ask(f"mod-action {TESTING}/Give an Ink Ribbon")
        game.ask(f"mod-action {TESTING}/Go to the next item box")
        game.adv(30)
        game.press(CROSS, after=60)
        shoot(game, "item-box", shots)
        game.press(RIGHT, after=30)
        shoot(game, "item-box-right", shots)
        for _ in range(4):
            game.press(CIRCLE, after=40)
        shoot(game, "item-box-closed", shots)
        report = dict(mode=mode, extra=list(extra), shots=shots, rss_before_kb=before, rss_after_kb=after,
                      cycles=CYCLES)
    finally:
        game.quit()
    (work / "report.json").write_text(json.dumps(report, indent=1))
    return report


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("exe", type=Path)
    parser.add_argument("work", type=Path)
    parser.add_argument("--only", choices=("sw", "hd"))
    args = parser.parse_args()
    discs = {}
    for name in ("PE_TEST_DISC", "PE_TEST_RE2_DISC"):
        path = os.getenv(name)
        if not path or not Path(path).is_file():
            print(f"{name} is not set to a disc: skipped")
            return 77
        discs[name] = Path(path).resolve()
    modes = {"sw": ("--headless", ()),
             "hd": ("--headless-gpu", ("--internal-resolution", "4", "--widescreen", "1"))}
    ok = True
    for key, (mode, extra) in modes.items():
        if args.only and key != args.only:
            continue
        try:
            r = run(args.exe.resolve(), discs["PE_TEST_DISC"], discs["PE_TEST_RE2_DISC"],
                    args.work.resolve() / key, mode, extra)
            sizes = sorted({(s["width"], s["height"]) for s in r["shots"]})
            print(f"{key}: {len(r['shots'])} captures at {sizes}; memory {r['rss_before_kb']} KB before "
                  f"{r['cycles']} open/close, {r['rss_after_kb']} KB after")
        except Failed as error:
            print(f"{key}: FAILED: {error}")
            ok = False
    return 0 if ok else 1


if __name__ == "__main__":
    raise SystemExit(main())
