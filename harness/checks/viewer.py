"""The model viewer (mods/host/pe_viewer.c) on the Bestiary and the Wardrobe: switching animations.
The viewer logs each switch to the play log ("viewer animation 3 / 8 (row 5)"); the checks read
those lines, compare pictures, and read the screens' live state (mod-state: pe_collection's
bestiary_screen, pe_wardrobe's wardrobe_screen)."""
from __future__ import annotations

import hashlib
import re

from pedebug import flows, game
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
    live = s.live("pe_collection", "bestiary_screen") or {}
    view = live.get("viewer") or {}
    ctx.fact("bestiary live state", live)
    ctx.expect(live.get("open") and live.get("name") == "Rat" and live.get("met"),
               f"live state: the screen is open on the Rat ({live.get('name')})")
    ctx.expect(view.get("fullscreen") and view.get("paused") and view.get("has_model"),
               f"live state: full screen, paused, a model ({view})")
    ctx.expect((view.get("anim"), view.get("anim_count"), view.get("anim_row")) == (first[0] - 1, first[1], first[2]),
               f"live state: the animation the log names ({view.get('anim')}, {view.get('anim_count')}, {view.get('anim_row')})")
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
    view = (s.live("pe_collection", "bestiary_screen") or {}).get("viewer") or {}
    ctx.expect(view.get("fullscreen") is False and view.get("anim") == 3,
               f"live state: back in the box, still animation 4 ({view})")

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


# Wardrobe costumes owned (pe_wardrobe.ini). In a fresh session no skin is built yet (pe_skins/), so
# a costume previews as its character in their own room (PE_MODEL_ROOM): that model's animations.
WARDROBE = b"format 1\ncostume pe1/harlequin\ncostume pe1/baker\n"
MENU_WARDROBE = 10         # Downs to the Wardrobe row (after the Bestiary's)


@check("wardrobe-anims", tags=("viewer", "menus"), needs=("card:C",), timeout_s=600)
def wardrobe_anims(ctx):
    """The Wardrobe's viewer: the outfit Aya wears has her bundle's animations (her idle, row
    0x15, first), and two costumes not built yet (Harlequin, Chief Baker) their characters'. R2
    steps through them all and wraps, each looks different, and the next outfit starts at its idle."""
    card = ctx.card("C")
    s = ctx.session(cards=[card], name="wardrobe",
                    extra_files={"pe_collection.ini": PROFILE, "pe_wardrobe.ini": WARDROBE})
    flows.load_save(s, flows.slot_of(card))
    _press(s, "triangle", 30)
    for _ in range(MENU_WARDROBE):
        _press(s, "down")
    _press(s, "cross", 40)
    _press(s, "triangle", 40)
    counts = []
    for outfit in range(3):
        if outfit:
            _press(s, "down", 30)
        _press(s, "square")                  # paused: each picture is a first frame, same angle
        first = _switch(s, "r2")
        ctx.require(first is not None, f"outfit {outfit}: R2 in the Wardrobe switches the animation")
        count = first[1]
        counts.append(count)
        live = s.live("pe_wardrobe", "wardrobe_screen") or {}
        view = live.get("viewer") or {}
        ctx.expect(live.get("open") and live.get("mode") == "outfits" and live.get("row") == outfit
                   and view.get("anim_row") == first[2] and view.get("paused") and view.get("fullscreen"),
                   f"outfit {outfit}: live state matches ({live})")
        ctx.expect(first[0] == 2, f"outfit {outfit}: the first R2 goes from the idle to animation 2 ({first})")
        seen, pictures = [first], {2: _picture(s)}
        s.shot(f"outfit{outfit}-anim-2")
        for _ in range(count - 1):
            got = _switch(s, "r2")
            seen.append(got)
            if got:
                pictures.setdefault(got[0], _picture(s))
                s.shot(f"outfit{outfit}-anim-{got[0]}")
        order = [g[0] if g else None for g in seen]
        ctx.expect(order == list(range(2, count + 1)) + [1], f"outfit {outfit}: R2 steps 2..{count}, then 1: {order}")
        rows = [g[2] for g in seen if g]
        if outfit == 0:
            ctx.expect(rows[-1] == 0x15, f"Aya's outfit: animation 1 is her idle, row 0x15 ({rows[-1]})")
        distinct = len(set(pictures.values()))
        ctx.expect(distinct == count, f"outfit {outfit}: each animation's first frame looks different ({distinct} of {count})")
        ctx.fact(f"outfit {outfit}", f"{count} animations, rows {rows}, {distinct} different pictures")
        _press(s, "square")
    ctx.expect(all(c >= 2 for c in counts), f"every outfit has several animations: {counts}")
    unhandled = [l for l in _log(s) if "(unhandled)" in l]
    ctx.expect(not unhandled, f"no unhandled buttons: {unhandled[:3]}")


MASH = ("up", "down", "left", "right", "l1", "r1", "l2", "r2", "square", "triangle", "select", "start", "cross")


def _to_field(s, ctx, what):
    """Circle until no menu is up (a Yes / No, full screen, the screen, Aya's menu)."""
    for _ in range(8):
        if not s.state.menu:
            return
        _press(s, "circle", 10)
    ctx.require(not s.state.menu, f"{what}: back in the field ({s.state.short()})")


@check("bestiary-steady", tags=("viewer", "menus", "gpu"), needs=("card:C",), timeout_s=300)
def bestiary_steady(ctx):
    """The Bestiary's model at 2x picture detail, on the real renderer (needs a graphics card): it is in
    every frame while it turns by itself, after a turn by hand and while paused. The two frame buffers
    are drawn in turn, so a picture put into one only flashes."""
    card = ctx.card("C")
    s = ctx.session(cards=[card], name="steady", extra_files={"pe_collection.ini": PROFILE},
                    gpu=True, extra_args=("--internal-resolution", "2"))
    flows.load_save(s, flows.slot_of(card))
    _press(s, "triangle", 30)
    for _ in range(MENU_BESTIARY):
        _press(s, "down")
    _press(s, "cross", 40)
    _press(s, "down")

    def missing(name):
        """Frames of 10 whose model box has lost its plain background (0x101828)."""
        gone = 0
        for _ in range(10):
            s.advance(1)
            head, size, _, pixels = s.frame_ppm.read_bytes().split(b"\n", 3)
            w, h = map(int, size.split())
            x, y = 175 * w // 320, 40 * h // 224     # the box's top left corner, clear of the model
            r, g, b = pixels[(y * w + x) * 3:(y * w + x) * 3 + 3]
            gone += not (abs(r - 0x10) < 9 and abs(g - 0x18) < 9 and abs(b - 0x28) < 9)
        s.shot(name)
        return gone

    ctx.expect(missing("auto") == 0, "turning by itself: in every frame")
    s.advance(12, game.RIGHT)
    s.advance(8)
    ctx.expect(missing("by-hand") == 0, "turned by hand: in every frame")
    _press(s, "square")
    ctx.expect(missing("paused") == 0, "paused: in every frame")


@check("viewer-mash", tags=("viewer", "menus"), needs=("card:C",), timeout_s=900)
def viewer_mash(ctx):
    """Hardening: random buttons, alone and together, held for one frame or several, on both
    screens, box and full screen, in a fixed (seeded) order. The game must still answer and both
    screens must open again afterwards; any crash, hang or sanitizer stop fails the check."""
    import random
    rng = random.Random(20261206)
    card = ctx.card("C")
    s = ctx.session(cards=[card], name="mash",
                    extra_files={"pe_collection.ini": PROFILE, "pe_wardrobe.ini": WARDROBE})
    flows.load_save(s, flows.slot_of(card))
    presses = 0
    for rnd in range(8):
        screen = "bestiary" if rnd % 2 == 0 else "wardrobe"
        _to_field(s, ctx, f"round {rnd}")
        _press(s, "triangle", 30)
        for _ in range(MENU_BESTIARY if screen == "bestiary" else MENU_WARDROBE):
            _press(s, "down")
        mark = len(_log(s))
        _press(s, "cross", 40)
        if screen == "bestiary":
            ctx.require(any(l.startswith("bestiary screen:") for l in _log(s)[mark:]), f"round {rnd}: the Bestiary opened")
        for _ in range(60):
            mask = 0
            for b in rng.sample(MASH, rng.choice((1, 1, 1, 2, 3))):
                mask |= game.BUTTONS[b]
            s.advance(rng.choice((1, 1, 2, 4, 8)), mask)
            s.advance(rng.choice((0, 1, 2, 6, 20)) or 1)
            presses += 1
        s.advance(60)
        s.shot(f"round{rnd}-{screen}")
    _to_field(s, ctx, "the end")
    _press(s, "triangle", 30)                 # the Bestiary still opens and still switches animations
    for _ in range(MENU_BESTIARY):
        _press(s, "down")
    _press(s, "cross", 40)
    switched = None                           # it opens where the mash left it: find a creature with a picture
    for _ in range(12):
        _press(s, "triangle", 40)             # full screen, or an error sound on "???"
        switched = _switch(s, "r2")
        if switched:
            break
        _press(s, "down")
    ctx.expect(switched is not None, "after the mash, a creature still goes full screen and R2 switches its animation")
    stderr = (s.dir / "stderr.txt").read_text(errors="replace")
    bad = [l for l in stderr.splitlines() if any(w in l for w in ("Assertion", "Sanitizer", "runtime error", "fatal"))]
    ctx.expect(not bad, f"nothing alarming on stderr: {bad[:3]}")
    ctx.fact("presses", presses)
