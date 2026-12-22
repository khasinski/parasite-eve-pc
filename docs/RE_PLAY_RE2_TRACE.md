# RE-Play: comparing RE2's scripts with the standalone RE2 port

`tools/re2_trace_diff.py` checks RE-Play's RE2 room scripts against the standalone Resident Evil 2 port's own
code, frame by frame, over a whole story run. It needs your RE2 disc and a checkout of the port, so it isn't
part of the CTest set or CI. Nothing from the disc or the port goes in the repository, and the port's checkout is
only read.

## Running it

1. Record a run with the route test. A trace is 16 MB (HUNK) to several hundred MB, so keep it out of the repository.

   ```sh
   PE_TEST_RE2_DISC="<RE2 disc 1>.cue" PE_TEST_RE_TRACE=leon-a.bin build/mods/test-mod-re-route
   ```

   `PE_TEST_RE_SCENARIO_B=1` with `PE_TEST_RE_PLAYER=0` or `1` and `PE_TEST_RE_HUNK=1` choose the other runs, as
   usual. The recording changes nothing in the run.

2. Compare. The port needs its submodules (`git submodule update --init` there). The first run builds its script
   code, which takes a minute or two. Add `:2` to a trace made with disc 2 (Claire).

   ```sh
   python3 tools/re2_trace_diff.py --port <port checkout> leon-a.bin claire-a.bin:2
   ```

It ends with exit code 0 when every difference has a known reason, 1 when there is something to look into, and 2
when it couldn't run.

## How it works

- `tests/pe_re_route_trace.c` writes the state of RE-Play's scripts before and after each script frame: flags,
  work variables, actors and objects, tasks and zones (`tools/re2_trace/re2_trace.h`). A frame that starts from
  the same state (the random number aside) is kept four times at most, because a run repeats millions of them.
- `tools/re2_trace/oracle.c` links the port's own script code without its window, disc and sound. For each frame it
  loads RE-Play's "before" state, runs the port's scheduler once and compares the result with RE-Play's "after".
  Each frame starts afresh, so one difference doesn't cause the next.
- Differences with a known reason are in `KNOWN` in `tools/re2_trace_diff.py`, each with its reason. They're kept
  narrow: add one only when you know why the two differ and that it's meant.

## What it doesn't cover

- Only the scripts. Enemy moves, fights, zones the player steps on, menus and drawing are not compared; the
  functions that load, draw or play sound are answered with nothing.
- The state of a run without sound, walls or pictures. Voices end at once, and nothing blocks a line of sight.
- Actors and objects riding on another (`Super_on` and the like): the trace doesn't hold the parents' matrices.
- The pocket is taken at the first frame of each state only, and commands a story run never reaches aren't tried.
