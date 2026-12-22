"""RE2 enemies hitting Aya in real battles, with God mode off: each blow plays its clip, sound, shake and
blood (T1-2). She stands still and takes it; pe_re_play logs one line per hold, blow or death
("player struck by 0x22 (move 7, front): CLIP; sounds 1, silent 0, shakes 3, blood 0").

    python3 tests/re2_aya_hits.py EXE WORK [licker leap crow g death crowd]

Set PE_TEST_DISC (PE1 USA disc 1) and PE_TEST_RE2_DISC (Leon's); otherwise skipped (77).
The disc is read once; each case is then a headless game in its own folder, and they run at the same time.
"""

import argparse
import os
import re
import shutil
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

from enemy_import_fights import Failed, Game, check, imported_store, start_fight
from re2_adult_g_offspring import release_placements
from re2_alligator_canister import TESTING, encounter_log, room_state

LINE = re.compile(r"player (?P<state>[a-z ]+) by 0x(?P<kind>[0-9A-F]{2}) \(move (?P<move>-?\d+), (?P<side>front|behind)\): "
                  r"(?P<clip>.+?); sounds (?P<sounds>\d+), silent (?P<silent>\d+), shakes (?P<shakes>\d+), blood (?P<blood>\d+)")
OWN = "re2:player/pl00/moves move "
# (kind, RE2 move): the clip from the front and from behind (None: RE2 gives her none), then the least
# sounds, shakes and blood that go with it (pe_re_reaction.c and pe_re_feedback.c, from the decomp).
BLOWS = {
    (0x22, 7): ((OWN + "5", OWN + "5"), 0, 3, 0),        # the tongue
    (0x22, 32): ((OWN + "3", OWN + "4"), 1, 3, 0),       # the leap
    (0x22, 21): ((None, None), 0, 2, 1),                 # the claw
    (0x21, 5): ((None, None), 1, 2, 0),                  # a crow's peck
}
G_STRIKE = ((None, None), 1, 2, 0)                       # the adult G's: any of its moves
CASES = {                                                # stage, room, the enemy, what must be seen
    "licker": (2, 4, 0x22), "crow": (1, 9, 0x21), "g": (3, 3, 0x28), "death": (2, 4, 0x22),
    "leap": (2, 4, 0x22), "crowd": (2, 9, 0x1F),
}
INI = "Manage mods/Play imported games=1\n"
UP, RIGHT, DOWN, LEFT = 16, 32, 64, 128
GAP = 24                                                 # RE2's rule for ticks between two enemies' attacks
IMPACT = re.compile(r"battle: EM\S+ impact .*battle frame (\d+), slot (\d+)")


def new_game(exe, disc, store, work):
    return Game(exe, str(disc), work, setup=lambda config: shutil.copytree(store, config / "import"), ini=INI)


def reactions(game):
    return [m.groupdict() for m in LINE.finditer(encounter_log(game))]


class NoLeap(Failed):
    pass


def dead(game):                                          # by anyone: the picker is gone after a Game Over
    return any(r["state"].startswith("killed") for r in reactions(game))


def run_leap(exe, disc, re2_disc, store, work):
    """Whether it leaps is a roll: it does so early in a fight or hardly at all. Up to three ways to run."""
    for attempt, away in enumerate((LEFT, RIGHT, DOWN)):
        try:
            return run_case("leap", exe, disc, re2_disc, store, work / f"leap-{attempt}", away)
        except NoLeap as error:
            last = error
    raise last


def run_case(name, exe, disc, re2_disc, store, work, away=LEFT):
    stage, room, kind = CASES[name]
    game = new_game(exe, disc, store, work / name)
    try:
        if name == "g":
            release_placements(game.config, re2_disc)
        game.ask("mod-action Play imported games/Refresh the list")
        game.ask("set-stat level 99")
        game.ask("set-stat hp-rank 99")
        if name == "death":
            game.ask("set-stat hp 1")
        game.ask("mod-action Play imported games/Start")
        game.ask(f"ini-set {TESTING}/Stage {stage}")
        game.ask(f"ini-set {TESTING}/Room {room}")
        game.ask(f"mod-action {TESTING}/Go to that room")
        game.adv(200 if name == "leap" else 250)
        before = room_state(game)
        check(before["Status"].startswith((f"Room {stage}-{room:02X}", "Paused for battle")), before)
        if name in ("licker", "leap", "death"):                  # the third live event zone lets the Licker in
            for _ in range(3):
                game.ask(f"mod-action {TESTING}/Go to the next event zone")
            for _ in range(40):
                game.adv(50)
                if "0 tasks running" in room_state(game)["Scripts"]:
                    break
        # a fight she walked into, or the picker's (at once for the leap, while the Licker is still far)
        for _ in range(0 if name == "leap" else 12):
            if game.battle()["active"]:
                break
            game.adv(50)
        else:
            check(name != "crowd", "crowd: the zombies beside her did not start a fight")
            start_fight(game, 0, 1)
        end = game.vblank + 4000
        while game.vblank < end and not any(e["type"] == 0xEE for e in game.battle()["enemies"]):
            game.adv(20)
        check(f"battle: EM{kind:02X}" in encounter_log(game), f"{name}: 0x{kind:02X} never joined: {game.picker()}")

        if name == "leap":                               # it leaps from afar: she runs about until one lands
            end, step = game.vblank + 1500, 0
            leaps = 0
            while game.vblank < end and not any(r["move"] == "32" for r in reactions(game)) and not dead(game):
                if encounter_log(game).count("leaps") > leaps:   # ... and lets it land
                    leaps += 1
                    game.adv(150)
                    continue
                game.adv(60, away if step // 5 % 2 == 0 else UP if step % 10 < 8 else DOWN)
                step += 1
        if name == "crowd":
            game.adv(3000)
            crowd(encounter_log(game))
            return

        # She stands still. Enough blows of its own to judge by, or her death.
        end = game.vblank + (300 if name == "leap" else 9000)
        while game.vblank < end:
            seen = [r for r in reactions(game) if int(r["kind"], 16) == kind]
            if dead(game) or (name != "death" and len(seen) >= 8) or (
                    name == "leap" and any(r["move"] == "32" for r in seen)):
                break
            game.adv(60)
        log, seen = encounter_log(game), reactions(game)
        print(f"{name}: " + "; ".join(sorted({f"{r['state']} by 0x{r['kind']} move {r['move']} {r['side']}: {r['clip']}, "
              f"sounds {r['sounds']} silent {r['silent']} shakes {r['shakes']} blood {r['blood']}" for r in seen})))
        judge(name, kind, seen, len(re.findall(r"battle: EM\S+ impact ", log)))
    finally:
        game.quit()


def crowd(log):
    """A fight she walked into: the enemies take turns (the fight picker's have no spacing)."""
    check("encounter with enemy slot" in log, "crowd: the fight did not start by itself")
    hits = [(int(frame), slot) for frame, slot in IMPACT.findall(log)]
    check(len({slot for _, slot in hits}) >= 2, f"crowd: fewer than two enemies attacked: {hits}")
    close = [(a, b) for a, b in zip(hits, hits[1:]) if a[1] != b[1] and b[0] - a[0] < GAP]
    check(not close, f"crowd: two enemies hit within {GAP} ticks: {close}")


def judge(name, kind, seen, impacts):
    mine = [r for r in seen if int(r["kind"], 16) == kind]
    check(mine, f"{name}: 0x{kind:02X} never touched Aya ({impacts} impacts in the log)")
    for r in seen:
        check(int(r["silent"]) == 0, f"{name}: a sound had no waves: {r}")
    for r in (r for r in mine if r["state"] == "struck"):
        want = G_STRIKE if kind == 0x28 else BLOWS.get((kind, int(r["move"])))
        check(want is not None, f"{name}: a blow with no rule: {r}")
        clip, sounds, shakes, blood = want
        check(r["clip"] == (clip[r["side"] == "behind"] or "no clip"), f"{name}: the wrong clip: {r}")
        check(int(r["sounds"]) >= sounds and int(r["shakes"]) >= shakes and int(r["blood"]) >= blood,
              f"{name}: a cue is missing: {r}")
    if name == "leap":
        if not any(r["move"] == "32" for r in mine):
            raise NoLeap(f"leap: it never landed one: {mine}")
    if name == "death":
        killed = [r for r in seen if r["state"].startswith("killed")]
        check(len(killed) == 1 and killed[0]["clip"] == OWN + "2" and int(killed[0]["shakes"]) == 3,
              f"her death: {killed}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("exe", type=Path)
    parser.add_argument("work", type=Path)
    parser.add_argument("cases", nargs="*", default=list(CASES))
    args = parser.parse_args()
    discs = []
    for name in ("PE_TEST_DISC", "PE_TEST_RE2_DISC"):
        path = os.getenv(name)
        if not path or not Path(path).is_file():
            print(f"{name} is not set to a disc: skipped")
            return 77
        discs.append(Path(path).resolve())
    failed = 0
    store = imported_store(args.exe.resolve(), str(discs[0]), args.work.resolve(), discs[1])
    with ThreadPoolExecutor(4) as pool:
        where = (args.exe.resolve(), *discs, store, args.work.resolve())
        runs = {case: pool.submit(run_leap, *where) if case == "leap" else pool.submit(run_case, case, *where)
                for case in args.cases}
    for case, run in runs.items():
        error = run.exception()
        print(f"{case}: " + (f"FAILED: {error}" if error else "ok"))
        failed += error is not None
    return 1 if failed else 0


if __name__ == "__main__":
    raise SystemExit(main())
