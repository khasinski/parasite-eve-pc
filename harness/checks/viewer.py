"""The model viewer (mods/host/pe_viewer.c) on the Bestiary: switching a creature's animations.
The viewer logs each switch to the play log ("viewer animation 3 / 8 (row 5)"); the checks read
those lines and compare pictures."""
from __future__ import annotations

import hashlib
import re

from pedebug import flows
from pedebug.runner import check

# A collection profile (pe_collection.ini) that has met these creatures, all tiers shown.
PROFILE = b"format 1\ncreature pe1/rat 7 6 7\ncreature pe1/centipede 7 6 7\n"
MENU_BESTIARY = 9          # Downs from the top of Aya's menu to the Bestiary row (mods on)
ANIM = re.compile(r"^viewer animation (\d+) / (\d+) \(row (-?\d+)\)")


def _press(s, button, settle=10):
    s.press(button, hold=4, after=30)
    s.wait_stable(settle)


def _log(s):
    """The play log (pe_log lines, "tag text"), in the session's settings folder."""
    p = s.dir / "pe_play.log"
    return p.read_text(errors="replace").splitlines() if p.exists() else []


def _anims(s, since):
    """The animation switches logged after line `since`: [(index 1-based, count, row)]."""
    return [tuple(int(g) for g in m.groups())
            for line in _log(s)[since:] for m in [ANIM.search(line)] if m]


def _switch(s, button):
    """Press L2 / R2; the switch it logged (index, count, row), or None."""
    mark = len(_log(s))
    _press(s, button)
    got = _anims(s, mark)
    return got[-1] if got else None


def _picture(s):
    return hashlib.md5(s.frame_ppm.read_bytes()).hexdigest()


@check("bestiary-anims", tags=("viewer", "menus"), needs=("card:C",), timeout_s=600)
def bestiary_anims(ctx):
    """The Bestiary's full-screen viewer on a regular creature (the Rat): R2 steps through every
    animation and wraps, L2 wraps back, each animation looks different; browsing and Select (the
    Centipede's forms) start the next model at its idle; back in the box the chosen animation keeps
    playing."""
    card = ctx.card("C")
    s = ctx.session(cards=[card], name="bestiary", extra_files={"pe_collection.ini": PROFILE})
    flows.load_save(s, flows.slot_of(card))
    _press(s, "triangle", 30)
    for _ in range(MENU_BESTIARY):
        _press(s, "down")
    mark = len(_log(s))
    _press(s, "cross", 40)
    ctx.require(any(l.startswith("bestiary screen:") for l in _log(s)[mark:]), "the Bestiary opened")
    _press(s, "down")                        # Day 1: the list starts on its first row; the Rat is next
    _press(s, "triangle", 40)
    s.shot("rat-full")

    # R2 through every animation, paused so each picture is its first frame at the same angle.
    _press(s, "square")
    first = _switch(s, "r2")
    ctx.require(first is not None, "R2 in full screen switches the animation (a viewer log line)")
    count = first[1]
    ctx.fact("rat animations", count)
    ctx.expect(count == 8, f"the Rat has 8 animations on the USA disc ({count})")
    ctx.expect(first[0] == 2, f"the first R2 goes from the idle to animation 2 ({first})")
    seen, pictures = [first], {2: _picture(s)}
    s.shot("rat-anim-2")
    for _ in range(count - 1):
        got = _switch(s, "r2")
        seen.append(got)
        if got:
            pictures.setdefault(got[0], _picture(s))
            s.shot(f"rat-anim-{got[0]}")
    order = [g[0] if g else None for g in seen]
    ctx.expect(order == list(range(2, count + 1)) + [1], f"R2 steps 2..{count}, then wraps to 1: {order}")
    ctx.expect(all(g and g[1] == count for g in seen), "the count stays the same")
    rows = [g[2] for g in seen if g]
    ctx.expect(len(set(rows)) == count, f"every animation is a different row: {rows}")
    ctx.fact("rat rows", rows)
    distinct = len(set(pictures.values()))
    ctx.expect(distinct == count, f"each animation's first frame looks different ({distinct} of {count})")
    back = _switch(s, "l2")
    ctx.expect(back and back[0] == count, f"L2 from the idle wraps to the last ({back})")
    back = _switch(s, "l2")
    ctx.expect(back and back[0] == count - 1, f"L2 again goes back one ({back})")
    _press(s, "square")                      # playing again

    # Browsing starts the next model at its idle: Down, Up, then R2 says 2 again.
    _press(s, "down")
    _press(s, "up")
    again = _switch(s, "r2")
    ctx.expect(again and again[0] == 2 and again[1] == count,
               f"back on the Rat after browsing, R2 gives animation 2 / {count} ({again})")

    # Back in the box the chosen animation keeps playing, and stays chosen.
    _switch(s, "r2")                         # animation 3
    _press(s, "triangle", 40)
    box = []
    for k in range(3):
        s.advance(12)
        box.append(_picture(s))
        s.shot(f"rat-box-{k}")
    ctx.expect(len(set(box)) == 3, "in the box the model keeps moving")
    _press(s, "triangle", 40)
    kept = _switch(s, "r2")
    ctx.expect(kept and kept[0] == 4, f"full screen again: the box kept animation 3, R2 gives 4 ({kept})")
    _press(s, "triangle", 40)                # back to the box

    # Select (the Centipede's next form) starts the other form at its idle; with one form Select
    # changes nothing and the animation carries on. Day 4, each creature in full screen: R2 (2),
    # Select, R2: 2 again after a new form, else 3.
    for _ in range(3):
        _press(s, "r1", 30)
    forms, plain = [], []
    for i in range(8):
        _press(s, "down")
        _press(s, "triangle", 40)
        got = _switch(s, "r2")
        if got:
            _press(s, "select", 20)
            after = _switch(s, "r2")
            (forms if after and after[0] == 2 else plain).append((got[1], after))
            if after and after[0] == 2:
                s.shot(f"day4-{i}-form2")
            _press(s, "select", 20)
        _press(s, "triangle", 40)
    ctx.fact("day 4", f"{len(forms)} creature(s) with a second form, {len(plain)} without")
    ctx.expect(forms, "Select on a creature with two forms (the Centipede) starts the other form at its idle")
    ctx.expect(all(a and a[0] == 3 for _, a in plain),
               f"Select on a one-form creature leaves the animation alone: {plain}")
    unhandled = [l for l in _log(s) if "(unhandled)" in l]
    ctx.expect(not unhandled, f"no unhandled buttons: {unhandled[:3]}")
