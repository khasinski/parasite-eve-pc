"""The restored precinct rooms (pe_qol/restored/precinct), from a New Game: through the hatch in
Wayne's Weapons Storage, to the garage and back out, on Day 1 and on Day 3."""
from __future__ import annotations

from pedebug import debugroom, flows, places
from pedebug.runner import check

from ._common import ALL_MODS, through_dialogue

ROOMS_ON = ALL_MODS + "PE Enhancements/Restored/Cut NYPD Police HQ Rooms=1\n"
HATCH = (-120, 417)


def _at(s, x: int, z: int) -> None:
    places.place(s, x << 16, z << 16)


def _arrive(s, mark: int, to: int) -> int:
    e = s.events.wait("scene_loaded", since=mark, timeout=1800)
    flows.in_field(s, what=f"map {to}")
    return e["map"]


def _exit(s, to: int) -> int:
    """Turn Aya about where she stands, pressing Cross, until a door takes her."""
    mark = s.events.mark()
    x, _, z = s.state.player["position"]
    for d in flows.DIRECTIONS:
        for frames in (3, 30):
            s.advance(frames, d)
            s.press("cross", hold=4, after=40)
            if s.state.dialogue:
                s.press("circle", hold=4, after=30)
            s.wait(flows.free_field, timeout=1800, what="the field after a door")
            if s.events.find("scene_loaded", since=mark):
                return _arrive(s, mark, to)
            places.place(s, x, z)
    return -1


@check("restored-precinct", tags=("restored",), needs=("mod:pe_qol",), timeout_s=600)
def restored_precinct(ctx):
    """Every door of the restored rooms leads to its own day's room: M052 - M054 - M053 and back on
    Day 1 (rooms the disc has crossed, with exits to Day 3), M108 - M109 - M110 on Day 3."""
    for day, story, office, armory, garage in ((1, 0xA0, 52, 54, 53), (3, 0x178, 108, 109, 110)):
        s = ctx.session(ini=ROOMS_ON, name=f"day{day}")
        flows.new_game(s)
        through_dialogue(s)
        debugroom.strengthen(s)
        s.command("set-stat hp-rank 99")
        s.command(f"set-day {day}")
        places.warp(s, office, story=story)
        through_dialogue(s)
        _at(s, *HATCH)
        mark = s.events.mark()
        s.press("cross", hold=4, after=20)
        s.press("cross", hold=4, after=10)                      # Go down the hatch? Yes is first
        ctx.require(_arrive(s, mark, armory) == armory, f"day {day}: the hatch leads to M{armory}")
        s.shot("armory")
        _at(s, 19, -2393)
        ctx.require(_exit(s, garage) == garage, f"day {day}: the roll-up door leads to M{garage}")
        s.shot("garage")
        if day == 3:
            continue                                            # its garage has fights
        ctx.require(_exit(s, armory) == armory, f"day {day}: the garage leads back to M{armory}")
        _at(s, 19, -3299)
        ctx.require(_exit(s, office) == office, f"day {day}: the armory leads back to M{office}")
