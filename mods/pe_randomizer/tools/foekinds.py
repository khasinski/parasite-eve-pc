"""Every kind of enemy in every slot, in the game's own battle code. The seeds' real lines (mod-randomizer-realfights) are one
layout; here each slot of pe_rand_foes.h takes one foe of every kind (creature name) its row allows, and the room's fight
is played as those lines are (PE_RUN_REAL in the run test). Run in build-mods/mods (PE_TEST_DISC set), after
mod-randomizer-rooms and mod-randomizer-enemies:

  python -I foekinds.py <test-mod-randomizer-run> <pe_rand_foes.h> --survey  [--jobs 3]
  python -I foekinds.py <test-mod-randomizer-run> <pe_rand_foes.h> [--jobs 3] [--rooms M012,M013] [--sample N]

--survey: each room's own fight, with other dice (rng=) and stops while a slot of it hasn't fought, into foekinds-rooms.txt: the lines whose fight is won,
as few as have every slot of the room in them. Then the main run: those lines with ai= swaps, a round per kind; each slot
in turn takes its kinds, a different room's copy of a kind each time. foekinds-fails.txt lists the lines that fail, the
swaps of a line with more than one again each alone. --sample N: every Nth line. Jobs are processes of the run test, each
with its own files (foekinds-N*). Exit 1 on a failure, 77 when an input is missing."""
import os, re, subprocess, sys, threading
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import foeruns as FR

# A room picks its group by the spot Aya walks into and the play clock (op 210, its low five bits), now and then by dice:
# list of stops (its spawner's, every one), the stop it starts at, clock, dice.
TRIES = [(0, 0, 0, 0), (0, 0, 24, 0), (0, 1, 0, 0), (0, 1, 24, 0), (0, 2, 0, 0), (0, 2, 24, 0), (0, 0, 8, 1), (0, 0, 16, 2),
         (1, 0, 0, 0), (1, 1, 24, 0), (1, 2, 0, 1), (1, 3, 24, 0), (1, 4, 0, 0), (0, 1, 8, 3), (0, 2, 16, 4), (0, 0, 24, 5)]
MORE = [(0, first, clock, 6 + k) for k, (clock, first) in enumerate((c, f) for c in (4, 12, 20, 28, 8, 16) for f in (0, 1, 2))]


def foes(table):
    """[(room, entity, boss, name)], [allowed foe indexes]"""
    text = open(table).read()
    head, rows = text.split("g_pe_rand_foe_ok", 1)
    out = [(f"M{int(m[1]):03d}", int(m[2]), int(m[3]), m[4]) for m in
           re.finditer(r'^\s*\{ (\d+), (\d+), (\d+), [^"]*"([^"]*)"', head, re.M)]
    bits = [[int(w, 16) for w in re.findall(r"0x[0-9a-f]{8}", r)] for r in
            re.findall(r"^\s*\{ (0x[0-9a-f]{8}(?:, 0x[0-9a-f]{8})*) \},$", rows, re.M)]
    if not out or len(out) != len(bits): sys.exit(f"foekinds: {table}: {len(out)} foes, {len(bits)} rows")
    ok = [[b for b in range(len(out)) if r[b // 32] >> (b % 32) & 1 and not out[b][2] and not out[a][2]]
          for a, r in enumerate(bits)]
    return out, ok


def play(exe, name, lines):
    """Runs the lines in one process of the run test, on past a line that crashes or hangs: id -> (output fields, why)."""
    runs, out, got, start = f"{name}-runs.txt", f"{name}.txt", {}, 1
    with open(runs, "w") as f: f.writelines(lines)
    ids = [re.search(r"id=(\S+)", l)[1] for l in lines]
    env = dict(FR.ENV, PE_RUN_REAL="1")
    said = ""
    while start <= len(lines):
        p = subprocess.run([exe, out, runs] + ([str(start)] if start > 1 else []), env=env, capture_output=True, text=True)
        said += p.stderr
        if p.returncode == 77: sys.exit(77)
        done = [l for l in open(out) if l.startswith("real\t")] if os.path.exists(out) else []
        if p.returncode in (0, 1) and ("Randomizer runs:" in p.stdout or " failures" in p.stderr): break
        bad = ids[len(done)] if len(done) < len(ids) else "?"   # the one after the last line written
        why = "a frame that never ends" if p.returncode == 3 else f"crash {p.returncode & 0xFFFFFFFF:#x}"
        got[bad] = ({}, why + ": " + " ".join(p.stderr.strip().splitlines()[-1:])[:300])
        with open(out, "a") as f: f.write(f"real\t{bad}\tend=crash\tid={bad}\n")
        start = len(done) + 2
    for l in open(out):
        f = l.rstrip("\n").split("\t")
        if f[0] != "real": continue
        kv = dict(x.split("=", 1) for x in f[2:] if "=" in x)
        if kv.get("id") not in got: got[kv.get("id")] = (kv, "" if kv["end"] == "won" else kv["end"])
    for l in said.splitlines():   # what a line fails for besides its end (floor left, memory, a swap not done)
        m = re.search(r"M\d{3} (\S+): (.*)", l)
        if m and m[1] in got and "waits:" not in l: got[m[1]] = (got[m[1]][0], (got[m[1]][1] + "; " + m[2]).strip("; "))
    open(f"{name}-stderr.txt", "w").write(said)
    return got


def play_all(exe, name, lines, jobs):
    got, threads = {}, []
    for j in range(min(jobs, len(lines))):
        t = threading.Thread(target=lambda j=j: got.update(play(exe, f"{name}-{j}", lines[j::jobs])))
        t.start(); threads.append(t)
    for t in threads: t.join()
    if len(got) < len(lines): sys.exit(f"foekinds: {len(lines) - len(got)} lines gave no output (see {name}-*-stderr.txt)")
    return got


def fought(kv):
    """The room-script entities with an actor in the fight (copies=e5x1:2: one of e5); foes= names the battle's own slots."""
    return {int(m) for m in re.findall(r"e(\d+)x", kv.get("copies", ""))} - {0}


def survey(exe, table, jobs, more):
    todo, rooms = {}, {}
    out, ok = foes(table)
    for i, (room, ent, *_ ) in enumerate(out):
        if ok[i]: todo.setdefault(room, set()).add(ent)
    fight, zone = FR.fights("enemies.txt"), FR.zones("randomizer-rooms.txt", set(todo))
    setup, info, got, left = {}, {}, {}, {r: set(e) for r, e in todo.items()}
    for room, ents in todo.items():
        spawner, vals = next(((s, v) for e in sorted(ents) for s, c in fight.get((room, e), []) for v in [FR.solve(c)] if v is not None),
                             (None, {0x4a: 0}))
        every = [z for _, _, z in zone.get(room, [])][:8]
        own = [z for r, _, z in zone.get(room, []) if r == spawner] or every
        setup[room] = (vals, [own] + ([every] if every != own else []))
    kept = open("foekinds-rooms.txt").readlines() if more else []   # --more: only what the last survey left, added to its file
    for l in kept: left[l.split()[0]] -= {int(e) for e in re.search(r"slots=(\S+)", l)[1].split(",")}
    for s, first, clock, dice in MORE if more else TRIES:   # a room goes on only while a slot of it hasn't fought
        lines = []
        for room in [r for r in todo if left[r] and s < len(setup[r][1])]:
            stops = setup[room][1][s]
            if first and first >= len(stops): continue
            name = f"own-{room}-{s}{first}-{clock}-{dice}"
            l = FR.line(room, setup[room][0], stops[first:] + stops[:first], "", name).replace(" win stats gate ", " real gate ")
            lines.append(l.replace(f" id={name}", f" rng={dice} clock={clock} id={name}")); info[name] = (room, lines[-1])
        if not lines: continue
        now = play_all(exe, "foekinds-survey", lines, jobs); got.update(now)
        for n, (kv, why) in now.items():
            if not why: left[info[n][0]] -= fought(kv)
        print(f"  stops {s} from {first}, clock {clock}, dice {dice}: {len(lines)} fights, {sum(map(len, left.values()))} slots left", flush=True)
    with open("foekinds-rooms.txt", "w") as f:
        f.writelines(kept)
        had = {}
        for l in kept: had.setdefault(l.split()[0], set()).update(int(e) for e in re.search(r"slots=(\S+)", l)[1].split(","))
        missed, bad = [], []
        for room, ents in todo.items():
            tries = [(fought(got[n][0]) & ents, n) for n in info if info[n][0] == room and not got[n][1]]
            left = set(ents) - had.get(room, set())
            while left and tries:
                best = max(tries, key=lambda t: len(t[0] & left))
                if not best[0] & left: break
                f.write(info[best[1]][1].replace(" id=", " slots=" + ",".join(map(str, sorted(best[0]))) + " id=")); left -= best[0]
            missed += [f"{room} e{e}" for e in sorted(left)]
            ends = {got[n][1] for n in info if info[n][0] == room and got[n][1]} - {"nofight", "nofight; no battle started in"}
            ends = {e for e in ends if not e.startswith("nofight")}
            if ends: bad.append(f"{room}: {sorted(ends)[:2]}")
    print(f"Foe kinds: {len(todo)} rooms with {sum(map(len, todo.values()))} slots, {len(missed)} slots no own fight reaches: " + (", ".join(missed) or "-"))
    print("Own fights that end badly: " + ("; ".join(bad) or "-"))


def main():
    args = sys.argv[1:]
    def opt(name, default):
        if name in args: i = args.index(name); v = args[i + 1]; del args[i:i + 2]; return v
        return default
    jobs, sample, only = int(opt("--jobs", 3)), int(opt("--sample", 1)), opt("--rooms", "")
    want_survey, more = "--survey" in args or "--more" in args, "--more" in args
    exe, table = [a for a in args if a not in ("--survey", "--more")]
    for p in ("enemies.txt", "randomizer-rooms.txt", table) if want_survey else ("foekinds-rooms.txt", table):
        if not os.path.exists(p): print(f"foekinds: missing {p}"); sys.exit(77)
    if want_survey: return survey(exe, table, jobs, more)
    out, ok = foes(table)
    at = {f[:2]: i for i, f in enumerate(out)}
    lines, swaps, todo, base = [], {}, 0, {}
    for l in open("foekinds-rooms.txt"):
        room, ents = l.split()[0], [int(e) for e in re.search(r"slots=(\S+)", l)[1].split(",")]
        if only and room not in only.split(","): continue
        l, name = re.sub(r" slots=\S+", "", l), re.search(r"id=(\S+)", l)[1].replace("own-", "")
        base[name] = l
        kinds = {}
        for e in ents:
            i, by = at[room, e], {}
            for b in ok[i]: by.setdefault(kind(out[b][3]), []).append(b)
            kinds[e] = [bs[(i + k) % len(bs)] for k, bs in enumerate(by.values())]
        for k in range(max(map(len, kinds.values()), default=0)):
            ai = [f"{e}<{out[bs[k]][0]}:{out[bs[k]][1]}" for e, bs in kinds.items() if k < len(bs)]
            swaps[f"{name}-k{k}"] = ai
    def line(name, ai):
        l = base[re.sub(r"-k\d+(x\d+)?$", "", name)]
        return re.sub(r" id=\S+", "".join(f" ai={a}" for a in ai) + f" id={name}", l)
    names = list(swaps)[::sample]
    got = play_all(exe, "foekinds", [line(n, swaps[n]) for n in names], jobs)
    again = {f"{n}x{j}": [a] for n in names if got[n][1] and len(swaps[n]) > 1 for j, a in enumerate(swaps[n])}
    alone = play_all(exe, "foekinds-again", [line(n, a) for n, a in again.items()], jobs) if again else {}
    bad, ran = [], set()
    for n in names:
        room, kv = n.split("-")[0], got[n][0]
        for a in swaps[n]:
            if int(a.split("<")[0]) in fought(kv): ran.add((room, a))
        if not got[n][1]: continue
        each = [(a[0], alone[x][1]) for x, a in again.items() if x.startswith(n + "x") and alone[x][1]]
        bad += [f"{room}<{a.split('<')[1]}\te{a.split('<')[0]}\t{who(out, at, a)}\t{w}" for a, w in each] or \
               [f"{room}<{'+'.join(a.split('<')[1] for a in swaps[n])}\ttogether\t{'+'.join(who(out, at, a) for a in swaps[n])}\t{got[n][1]}"]
    with open("foekinds-fails.txt", "w") as f: f.write("".join(b + "\n" for b in bad))
    for b in bad[:60]: print("FAIL " + b)
    print(f"Foe kinds: {len(names)} fights, {len(ran)} swaps fought, {len(bad)} problems")
    sys.exit(1 if bad else 0)


def kind(name):
    """The census names a creature by all its room can hold when it can't tell; "Blackbird, Bear" is a Blackbird."""
    return "Blackbird" if name.startswith("Blackbird") else name


def who(out, at, ai):
    room, e = ai.split("<")[1].split(":")
    return out[at[room, int(e)]][3]


if __name__ == "__main__":
    main()
