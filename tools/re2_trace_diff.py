#!/usr/bin/env python3
"""Compare RE-Play's RE2 room scripts with the standalone RE2 port's, frame by frame.

  1. Record a story run (the route test, with PE_TEST_RE_TRACE=<file>; see docs/RE_PLAY_RE2_TRACE.md).
  2. python3 tools/re2_trace_diff.py --port <checkout of the port> <trace> [<trace>:2 ...]

":2" after a trace says it was made with disc 2 (Claire's program); without it, disc 1 (Leon's).
Each recorded frame is run once by the port's own code from RE-Play's state, and what the two leave is
compared. Differences with a known reason (KNOWN below) are only counted; any other fails the run.

Exit code: 0 nothing unexplained, 1 differences to look into, 2 it couldn't run.
"""
import argparse
import collections
import os
import re
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor

HERE = os.path.dirname(os.path.abspath(__file__))

EM_SET = {0x44, 0x8E}
SUPER, TURNED = {0x48, 0x49, 0x72}, {11, 12, 13, 14, 15, 16}


def member(field):
    m = re.fullmatch(r"work \d+ member (\d+)", field)
    return int(m.group(1)) if m else -1


# (name, why, test(field, before, ours, port, codes run, the last commands)). The first that fits counts it.
KNOWN = [
    ("message busy", "Message_on makes the player busy (STAT_PL_BUSY); RE-Play's session holds the player itself",
     lambda f, b, o, p, ran, last: f == "flag 1:19" and 0x2B in ran and not o and p),
    ("voice flag", "Xa_on: a run without sound has no voice playing, so nothing waits for one",
     lambda f, b, o, p, ran, last: f == "flag 1:1A" and 0x59 in ran and not o and p),
    ("voice wait", "the same: Wsleep ends at once where the port waits for the voice",
     lambda f, b, o, p, ran, last: 0x59 in ran and (
         (re.fullmatch(r"task \d+ position", f) and o == p + 1 and f"0C@{p:X}" in last)
         or (re.fullmatch(r"task \d+ loops", f) and o == p - 1))),
    ("map hint", "St_map_hint opens the status screen; RE-Play shows its own map",
     lambda f, b, o, p, ran, last: f == "flag 1:10" and 0x84 in ran),
    ("actor started", "Sce_em_set: RE2 leaves an actor's first routine to its first move; RE-Play sets it as it is placed",
     lambda f, b, o, p, ran, last: bool(ran & EM_SET) and member(f) in (2, 3) and not p),
    ("parent's matrix", "Super_set, Super_on and Super_reset use the parent's matrix, which a trace doesn't hold",
     lambda f, b, o, p, ran, last: bool(ran & SUPER) and member(f) in TURNED),
    ("walk without a routine", "Plc_dest: RE-Play puts the actor at the point for a walk it hasn't",
     lambda f, b, o, p, ran, last: 0x40 in ran and member(f) in (11, 13) and b == p),
    ("walls", "Sce_em_pos_ck: the route test has no walls, so no line is blocked",
     lambda f, b, o, p, ran, last: 0x85 in ran and f == "flag 5:06"),
]


def build(port, folder, disc):
    if not os.path.isfile(os.path.join(port, "CMakeLists.txt")):
        sys.exit(f"re2_trace_diff: no checkout of the RE2 port at {port}")
    out = os.path.join(folder, f"disc{disc}")
    for cmd in (["cmake", "-S", os.path.join(HERE, "re2_trace"), "-B", out, "-G", "Ninja", "-DCMAKE_BUILD_TYPE=Release",
                 f"-DRE2_PORT={os.path.abspath(port)}", f"-DBIO2_DISC={disc}"],
                ["cmake", "--build", out, "--target", "re2-trace-oracle"]):
        r = subprocess.run(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
        if r.returncode:
            print(r.stdout[-4000:], file=sys.stderr)
            print("re2_trace_diff: the port's script code didn't build", file=sys.stderr)
            sys.exit(2)
    return os.path.join(out, "re2-trace-oracle" + (".exe" if os.name == "nt" else ""))


class Result:
    def __init__(self, trace):
        self.trace, self.done, self.error = trace, None, None
        self.known, self.ran = collections.Counter(), {}
        self.new, self.failed = collections.OrderedDict(), collections.Counter()


def compare(oracle, trace):
    res = Result(trace)
    p = subprocess.Popen([oracle, trace], stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, text=True)
    for line in p.stdout:
        a = line.rstrip("\n").split("\t")
        if a[0] == "diff" and len(a) == 9:
            room, tick, field, codes, last = a[1], int(a[2]), a[3], {int(c, 16) for c in a[7].split()}, a[8]
            before, ours, port = map(int, a[4:7])
            for name, _, fits in KNOWN:
                if fits(field, before, ours, port, codes, last):
                    res.known[name] += 1
                    break
            else:
                res.new.setdefault((room, field), []).append((tick, before, ours, port, last))
        elif a[0] == "fail":
            res.failed[(a[1], a[3], a[4])] += 1
        elif a[0] == "ran":
            res.ran[int(a[1], 16)] = int(a[2])
        elif a[0] == "done":
            res.done = tuple(map(int, a[1:4]))
        elif a[0] == "broken":
            res.error = a[1]
    p.wait()
    if not res.done and not res.error:
        res.error = f"the reference program stopped (exit code {p.returncode})"
    return res


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("traces", nargs="+", metavar="trace[:disc]")
    ap.add_argument("--port", default=os.environ.get("RE2_PORT"), help="the RE2 port's checkout, with its submodules "
                    "(or RE2_PORT); it is only read")
    ap.add_argument("--build", default="build-re2-trace", help="where to build the reference program (default: %(default)s)")
    ap.add_argument("--show", type=int, default=40, help="how many unexplained differences to print")
    args = ap.parse_args()
    if not args.port:
        ap.error("--port (or RE2_PORT) is needed")
    jobs = []
    for t in args.traces:
        m = re.fullmatch(r"(.+):([12])", t)
        jobs.append((m.group(1), m.group(2)) if m else (t, "1"))
        if not os.path.isfile(jobs[-1][0]):
            ap.error(f"no trace at {jobs[-1][0]}")
    oracles = {d: build(args.port, args.build, d) for d in sorted({d for _, d in jobs})}
    with ThreadPoolExecutor(min(len(jobs), os.cpu_count() or 1)) as pool:
        results = list(pool.map(lambda j: compare(oracles[j[1]], j[0]), jobs))

    known, commands, bad, broken = collections.Counter(), set(), 0, False
    for r in results:
        if r.error:
            print(f"{r.trace}: {r.error}")
            broken = True
            continue
        known.update(r.known)
        commands |= set(r.ran)
        bad += len(r.new) + len(r.failed)
        print(f"{r.trace}: {r.done[0]} frames, {len(r.new)} unexplained differences, {r.done[2]} frames the port couldn't run")
        for (room, what, at), n in r.failed.items():
            print(f"  {room}  the port stopped on {what} at {at} ({n} frames)")
        for (room, field), seen in list(r.new.items())[:args.show]:
            tick, before, ours, port, last = seen[0]
            print(f"  {room} tick {tick}  {field}: {before} -> RE-Play {ours}, RE2 {port}  ({len(seen)} frames)\n      {last[-150:]}")
        if len(r.new) > args.show:
            print(f"  ... and {len(r.new) - args.show} more (--show)")
    print(f"{len(commands)} different commands run")
    if known:
        print("differences with a known reason:")
        for name, why, _ in KNOWN:
            if known[name]:
                print(f"  {known[name]:7}  {name}: {why}")
    return 2 if broken else 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
