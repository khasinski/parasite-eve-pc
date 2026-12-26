"""Fast-forward scenes (pe_qol) plays the same scene, only sooner."""
from __future__ import annotations

import json

from pedebug import debugroom, flows, places
from pedebug.game import SQUARE
from pedebug.runner import check

from ._common import ALL_MODS

SKIP = ALL_MODS + ("PE Enhancements/Movement/Hold to skip dialogue=1\n"       # Square
                   "PE Enhancements/Movement/Fast-forward scenes={}\n")
STORY_POINT = "Central Park"       # its opening event: walks, camera moves and 17 lines


def _held(s, frames: int) -> dict | None:
    """Hold Square for `frames`, then on until the mod's live state is in: the scene and speed seen
    while it is held (Session.live lets go of the pad). None: the field isn't running."""
    s.advance(frames, SQUARE)
    out = s.ctl / "out"
    seen = len(out.read_text().splitlines())
    (s.ctl / "cmd.tmp").write_text("mod-state pe_qol\n")
    (s.ctl / "cmd.tmp").replace(s.ctl / "cmd")
    for _ in range(12):
        s.advance(5, SQUARE)
        for line in out.read_text().splitlines()[seen:]:
            if line.startswith("ok mod-state"):
                return json.loads(line.split(" ", 2)[2])["live"]["scene_forward"]
    return None


def _watch(ctx, choice: int) -> dict:
    """The scene with Square held throughout; what it left behind."""
    s = ctx.session(cards=[ctx.card("C")], ini=SKIP.format(choice))
    flows.load_save(s, flows.slot_of(ctx.card("C")))
    debugroom.strengthen(s)
    mark = s.events.mark()
    debugroom._pick(s, "story", STORY_POINT)
    speeds, start = set(), s.state.vblanks
    for _ in range(200):
        x = _held(s, 100)
        if x:
            speeds.add((x["scene"], x["speed"]))
            if x["speed"] > 1 and not s.shots:
                s.shot("label")            # "FAST-FORWARD 4x" at the top left
        if s.state.dialogue and debugroom._watch_prompt(s, s.state.dialogue):
            debugroom.choose(s, 0)
        elif x and x["scene"] == "none" and flows.free_field(s.state) and places.room(s)["map"] != debugroom.DEBUG_ROOM:
            break
    else:
        ctx.require(False, f"{STORY_POINT}'s scene gave control back: {s.state.short()}")
    return {"speeds": speeds, "frames": s.state.vblanks - start, "events": s.events.since(mark),
            "actors": s.command("actors"), "save": s.save_block(1)[1]}


@check("scene-forward-same", tags=("scenes",), needs=("card:C",), timeout_s=600)
def scene_forward_same(ctx):
    """A scene fast-forwarded at 4x and one at normal speed, with the same input: every event on
    the same frame, everyone in the same place and the same save; normal speed for its question
    and once Aya can move."""
    normal, fast = _watch(ctx, 0), _watch(ctx, 3)
    ctx.expect({v for _, v in normal["speeds"]} == {1}, f"Off never speeds up: {normal['speeds']}")
    ctx.expect(fast["speeds"] == {("asking", 1), ("playing", 4), ("none", 1)},
               f"4x while the scene plays, and only then: {fast['speeds']}")
    for what in ("frames", "events", "actors", "save"):
        ctx.expect(normal[what] == fast[what], f"the same {what}")
    ctx.fact("scene frames", fast["frames"])
    ctx.fact("lines", sum(e["event"] == "dialogue_opened" for e in fast["events"]))
