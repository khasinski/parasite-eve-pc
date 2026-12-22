#!/usr/bin/env python3
"""RE-Play's checks before a push, in one command (docs/RE_PLAY_SYSTEMATIC_QUALITY.md, T0-10).

    python3 tools/re_play_preflight.py [--build build] [--fix-manifest] [--no-fetch] [--skip-tests]
                                       [--skip-build]

Five checks, each printing PASS or FAIL with what to do about a failure:

  build     every target in the build directory builds (T0-13): a test that doesn't link never runs,
            and CTest only says "Not Run" for it, so it is named here, apart from targets listed in
            tools/re_play_known_failures.txt as build:<target>
  tests     every RE-Play CTest in the build (mod-re-*, mod-re2-*, mod-hd-*, mod-host-free-link, and the shared
            mechanisms RE-Play stands on: texture memory, frame cost, enemy import, rooms, stage)
            passes, apart from the ones listed in tools/re_play_known_failures.txt, which must still
            fail (a listed test that passes is reported too, so the list stays true)
  manifest  every compatibilitySources entry of platform/ps5/native-gpu/manifest.json carries its
            file's SHA-256, in the working tree and at the tips of both RE-Play branches (CI's
            mod-ps5-compatibility-export fails on a stale one; --fix-manifest rewrites the working
            tree's)
  symbols   no RE-Play object (the shared core, and RE-Play's sources in any target) defines a global
            with a Windows API name (a global Sleep broke the Windows build once); make it static or prefix it
  branches  every commit on the feature branch is on the split branch (--feat, --split, --remote)

Exit 0 when all pass, 1 otherwise. Checks that can't run here (no build, no nm, no git remote) say
so and count as skipped, not passed. Game-neutral: nothing here knows about RE2.
"""
import argparse
import hashlib
import json
import os
import re
import shutil
import subprocess
import sys

MANIFEST = "platform/ps5/native-gpu/manifest.json"
KNOWN_FAILURES = "tools/re_play_known_failures.txt"
RE_PLAY_TESTS = re.compile(r"^(mod-re-.*|mod-re2-.*|mod-host-free-link|mod-vram-.*|mod-frame-cost|mod-tex-.*|"
                           r"mod-enemy-.*|mod-rdt|mod-stage|mod-present|mod-hd-.*)$")
OBJECT_DIRS = ("pe-re-play-core.dir", os.sep + "pe_re_play")   # the core library, and RE-Play sources in any target

# Names the Windows headers declare (kernel32, user32, gdi32, winmm, the C runtime's Windows extras).
# A global of one of these names in code that a Windows build compiles with <windows.h>, or links
# with the system libraries, clashes. The common ones, not every export: add a name when one bites.
WIN32_NAMES = frozenset("""
Sleep SleepEx Beep GetTickCount GetTickCount64 QueryPerformanceCounter QueryPerformanceFrequency
GetLastError SetLastError CloseHandle CreateFileA CreateFileW CreateFile ReadFile WriteFile DeleteFileA
DeleteFileW DeleteFile CopyFileA CopyFileW CopyFile MoveFileA MoveFileW MoveFile CreateDirectoryA
CreateDirectoryW CreateDirectory RemoveDirectory FindFirstFile FindNextFile FindClose GetFileSize
SetFilePointer FlushFileBuffers GetFileAttributes SetFileAttributes CreateThread ExitThread
TerminateThread GetCurrentThread GetCurrentThreadId GetCurrentProcess GetCurrentProcessId ExitProcess
TerminateProcess CreateProcess CreateEventA CreateEventW CreateEvent SetEvent ResetEvent CreateMutex
ReleaseMutex CreateSemaphore ReleaseSemaphore WaitForSingleObject WaitForMultipleObjects
InitializeCriticalSection EnterCriticalSection LeaveCriticalSection DeleteCriticalSection
InterlockedIncrement InterlockedDecrement InterlockedExchange InterlockedCompareExchange
GlobalAlloc GlobalFree GlobalLock GlobalUnlock LocalAlloc LocalFree HeapAlloc HeapFree HeapCreate
HeapDestroy GetProcessHeap VirtualAlloc VirtualFree VirtualProtect LoadLibrary LoadLibraryA
LoadLibraryW FreeLibrary GetProcAddress GetModuleHandle GetModuleFileName OutputDebugString
OutputDebugStringA OutputDebugStringW GetSystemTime GetLocalTime GetSystemTimeAsFileTime FileTimeToSystemTime
GetEnvironmentVariable SetEnvironmentVariable GetCommandLine GetVersion GetVersionEx GetSystemInfo
MessageBox MessageBoxA MessageBoxW CreateWindow CreateWindowEx DestroyWindow ShowWindow UpdateWindow
GetMessage PeekMessage TranslateMessage DispatchMessage PostMessage SendMessage PostQuitMessage
DefWindowProc RegisterClass RegisterClassEx GetDC ReleaseDC BeginPaint EndPaint InvalidateRect
GetClientRect GetWindowRect SetWindowPos MoveWindow SetWindowText GetWindowText LoadImage LoadIcon
LoadCursor LoadBitmap LoadString SetCursor ShowCursor GetCursorPos SetCursorPos GetKeyState
GetAsyncKeyState GetKeyboardState SetTimer KillTimer SetFocus GetFocus CreateFont SelectObject
DeleteObject GetStockObject CreatePen CreateSolidBrush BitBlt StretchBlt TextOut DrawText SetPixel
GetPixel Rectangle Ellipse LineTo MoveToEx Polygon Polyline SwapBuffers ChoosePixelFormat
SetPixelFormat timeGetTime timeBeginPeriod timeEndPeriod PlaySound sndPlaySound
ZeroMemory CopyMemory FillMemory MoveMemory RtlZeroMemory RtlCopyMemory RtlFillMemory RtlMoveMemory
""".split())


def say(state, name, text):
    print("%-4s %-9s %s" % (state, name, text))


def run(cmd, cwd=None):
    return subprocess.run(cmd, cwd=cwd, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)


# --- manifest -------------------------------------------------------------------------------------

def stale_manifest_entries(read, manifest_text):
    """(path, recorded, actual) for each entry whose file's hash differs. `read(path)` gives a file's
    bytes, or None when the file isn't there (such entries are skipped, as CI does)."""
    stale = []
    for entry in json.loads(manifest_text).get("compatibilitySources", []):
        data = read(entry["path"])
        if data is None:
            continue
        actual = hashlib.sha256(data).hexdigest()
        if actual != entry.get("sha256"):
            stale.append((entry["path"], entry.get("sha256"), actual))
    return stale


def fix_manifest(root, stale):
    path = os.path.join(root, MANIFEST)
    with open(path, encoding="utf-8") as f:
        text = f.read()
    for file, old, new in stale:
        before = '"path": "%s",\n      "sha256": "%s"' % (file, old)
        if text.count(before) != 1:
            raise SystemExit("can't find %s's entry in %s to fix it" % (file, MANIFEST))
        text = text.replace(before, '"path": "%s",\n      "sha256": "%s"' % (file, new))
    with open(path, "w", encoding="utf-8", newline="") as f:
        f.write(text)


def git_reader(root, ref):
    def read(path):
        r = subprocess.run(["git", "show", "%s:%s" % (ref, path)], cwd=root, stdout=subprocess.PIPE,
                           stderr=subprocess.DEVNULL)
        return r.stdout if r.returncode == 0 else None
    return read


def check_manifest(root, refs, fix):
    ok = True

    def read_tree(path):
        p = os.path.join(root, path)
        if not os.path.isfile(p):
            return None
        with open(p, "rb") as f:
            return f.read()

    manifest = read_tree(MANIFEST)
    if manifest is None:
        say("SKIP", "manifest", "no %s here" % MANIFEST)
        return True
    stale = stale_manifest_entries(read_tree, manifest.decode("utf-8"))
    if stale and fix:
        fix_manifest(root, stale)
        say("FIX", "manifest", "rewrote %d hash(es) in the working tree: %s" % (len(stale), ", ".join(s[0] for s in stale)))
    elif stale:
        ok = False
        say("FAIL", "manifest", "stale in the working tree: %s. Run with --fix-manifest and commit %s"
            % (", ".join(s[0] for s in stale), MANIFEST))
    else:
        say("PASS", "manifest", "working tree: every hash matches")
    for ref in refs:
        read = git_reader(root, ref)
        text = read(MANIFEST)
        if text is None:
            say("SKIP", "manifest", "%s: not found" % ref)
            continue
        stale = stale_manifest_entries(read, text.decode("utf-8"))
        if stale:
            ok = False
            say("FAIL", "manifest", "%s is stale for %s. Check out that branch, run this with --fix-manifest "
                "and push the manifest" % (ref, ", ".join(s[0] for s in stale)))
        else:
            say("PASS", "manifest", "%s: every hash matches" % ref)
    return ok


# --- symbols --------------------------------------------------------------------------------------

def defined_globals(nm, obj):
    r = run([nm, "-g", "--defined-only", obj])
    if r.returncode:
        return None
    names = set()
    for line in r.stdout.splitlines():
        parts = line.split()
        if len(parts) >= 3 and parts[1] in "TDBRCVW" and parts[1].isupper():
            name = parts[2]
            names.add(name[1:] if name.startswith("_") and name[1:] in WIN32_NAMES else name)
    return names


def windows_clashes(nm, objects):
    """{object: [names]} for each object that defines a global with a Windows API name."""
    found = {}
    for obj in objects:
        names = defined_globals(nm, obj)
        if names is None:
            continue
        hit = sorted(names & WIN32_NAMES)
        if hit:
            found[obj] = hit
    return found


def core_objects(build):
    out = []
    for top, _dirs, files in os.walk(build):
        if not any(d in top for d in OBJECT_DIRS):
            continue
        out += [os.path.join(top, f) for f in files if f.endswith((".o", ".obj"))]
    return sorted(out)


def check_symbols(build):
    nm = shutil.which("nm") or shutil.which("llvm-nm")
    if not nm:
        say("SKIP", "symbols", "no nm on this machine")
        return True
    objects = core_objects(build)
    if not objects:
        say("SKIP", "symbols", "no RE-Play objects under %s (build first)" % build)
        return True
    found = windows_clashes(nm, objects)
    if not found:
        say("PASS", "symbols", "%d RE-Play objects, no global with a Windows API name" % len(objects))
        return True
    for obj, names in found.items():
        say("FAIL", "symbols", "%s defines %s: make it static or give it a pe_re_ prefix"
            % (os.path.relpath(obj, build), ", ".join(names)))
    return False


# --- build ----------------------------------------------------------------------------------------

def failed_targets(output):
    """Targets a keep-going build couldn't make: Ninja's "FAILED: <target>", Make's "*** [<target>]"."""
    names = set()
    for m in re.finditer(r"^FAILED: (\S+)", output, re.M):
        names.add(os.path.basename(m.group(1)))
    for m in re.finditer(r"\*\*\* \[(?:[^\]]*: )?([^\]\s]+)\] Error", output):
        target = os.path.basename(m.group(1))
        if not target.endswith((".o", ".obj", ".make")) and target not in ("all", "Makefile2"):   # rules, not targets
            names.add(target)
    return names


def judge_build(failed, known):
    """failed: target names. Returns (ok, lines); known holds build:<target> entries."""
    ok, lines = True, []
    for name in sorted(failed):
        if "build:" + name in known:
            lines.append(("KNOWN", "%s doesn't build, as listed (%s)" % (name, known["build:" + name] or "no reason given")))
        else:
            ok = False
            lines.append(("FAIL", "%s doesn't build: its tests never run" % name))
    for key in sorted(k for k in known if k.startswith("build:")):
        if key[6:] not in failed:
            ok = False
            lines.append(("FAIL", "%s builds now: take %s off %s" % (key[6:], key, KNOWN_FAILURES)))
    if ok:
        lines.append(("PASS", "every target builds" + (" but the listed ones" if any(s == "KNOWN" for s, _ in lines) else "")))
    return ok, lines


def check_build(root, build, jobs):
    cmake = shutil.which("cmake")
    cache = os.path.join(build, "CMakeCache.txt")
    if not cmake or not os.path.isfile(cache):
        say("SKIP", "build", "no cmake or no configured build directory %s" % build)
        return True
    with open(cache, encoding="utf-8", errors="replace") as f:
        ninja = "CMAKE_GENERATOR:INTERNAL=Ninja" in f.read()
    keep_going = ["-k", "0"] if ninja else ["-k"]
    r = run([cmake, "--build", build, "-j%d" % jobs, "--"] + keep_going)
    failed = failed_targets(r.stdout + r.stderr)
    if r.returncode and not failed:
        say("FAIL", "build", "the build failed before any target (exit %d): run cmake --build %s" % (r.returncode, build))
        return False
    ok, lines = judge_build(failed, read_known_failures(root))
    for state, text in lines:
        say(state, "build", text)
    return ok


# --- tests ----------------------------------------------------------------------------------------

def read_known_failures(root):
    known = {}
    path = os.path.join(root, KNOWN_FAILURES)
    if os.path.isfile(path):
        with open(path, encoding="utf-8") as f:
            for line in f:
                line = line.split("#", 1)[0].strip()
                if line:
                    name, _, why = line.partition(" ")
                    known[name] = why.strip()
    return known


def judge_tests(results, known):
    """results: {test: 'pass' | 'fail' | 'skip'}. Returns (ok, lines)."""
    ok, lines = True, []
    for name in sorted(results):
        state = results[name]
        if state == "fail" and name not in known:
            ok = False
            lines.append(("FAIL", "%s fails" % name))
        elif state == "pass" and name in known:
            ok = False
            lines.append(("FAIL", "%s now passes: take it off %s" % (name, KNOWN_FAILURES)))
        elif state == "fail":
            lines.append(("KNOWN", "%s fails, as listed (%s)" % (name, known[name] or "no reason given")))
    passed = sum(1 for s in results.values() if s == "pass")
    skipped = sum(1 for s in results.values() if s == "skip")
    lines.append(("PASS" if ok else "FAIL", "%d passed, %d skipped (need a disc or a tool), %d known failures"
                  % (passed, skipped, sum(1 for n, s in results.items() if s == "fail" and n in known))))
    return ok, lines


def check_tests(root, build, jobs):
    ctest = shutil.which("ctest")
    if not ctest or not os.path.isdir(build):
        say("SKIP", "tests", "no ctest or no build directory %s" % build)
        return True
    listing = run([ctest, "--test-dir", build, "-N"])
    names = [m.group(1) for m in re.finditer(r"Test\s+#\d+:\s+(\S+)", listing.stdout)]
    names = [n for n in names if RE_PLAY_TESTS.match(n)]
    if not names:
        say("SKIP", "tests", "no RE-Play tests in %s" % build)
        return True
    regex = "^(%s)$" % "|".join(re.escape(n) for n in names)
    r = run([ctest, "--test-dir", build, "-j%d" % jobs, "-R", regex])
    results = {}
    for m in re.finditer(r"Test\s+#\d+:\s+(\S+)\s+\.+\s*(\*{3})?(Passed|Failed|Skipped|Not Run|Subprocess aborted|"
                         r"Exception|Timeout|\w+)", r.stdout):
        word = m.group(3)
        results[m.group(1)] = "pass" if word == "Passed" else "skip" if word in ("Skipped",) else "fail"
    for n in names:
        results.setdefault(n, "fail")
    ok, lines = judge_tests(results, read_known_failures(root))
    for state, text in lines:
        say(state, "tests", text)
    return ok


# --- branches -------------------------------------------------------------------------------------

def missing_commits(root, feat, split):
    r = run(["git", "rev-list", "--count", "%s..%s" % (split, feat)], cwd=root)
    return int(r.stdout.strip()) if r.returncode == 0 else None


def check_branches(root, remote, feat, split, fetch):
    if fetch and remote:
        run(["git", "fetch", "-q", remote, feat, split], cwd=root)
    f = "%s/%s" % (remote, feat) if remote else feat
    s = "%s/%s" % (remote, split) if remote else split
    n = missing_commits(root, f, s)
    if n is None:
        say("SKIP", "branches", "can't compare %s with %s here" % (f, s))
        return True, []
    if n:
        say("FAIL", "branches", "%d commit(s) on %s aren't on %s: merge %s into %s and push" % (n, f, s, f, s))
        return False, [f, s]
    say("PASS", "branches", "everything on %s is on %s" % (f, s))
    return True, [f, s]


def main(argv=None):
    here = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("--root", default=here)
    ap.add_argument("--build", default=None, help="build directory (default: <root>/build)")
    ap.add_argument("--remote", default="origin")
    ap.add_argument("--feat", default="feat/re-play")
    ap.add_argument("--split", default="split/4-re-play")
    ap.add_argument("--fix-manifest", action="store_true")
    ap.add_argument("--no-fetch", action="store_true")
    ap.add_argument("--skip-tests", action="store_true")
    ap.add_argument("--skip-build", action="store_true", help="don't build first (also skipped with --skip-tests)")
    ap.add_argument("-j", "--jobs", type=int, default=os.cpu_count() or 4)
    a = ap.parse_args(argv)
    build = a.build or os.path.join(a.root, "build")
    ok = True
    if not a.skip_tests and not a.skip_build:
        ok &= check_build(a.root, build, a.jobs)
    if not a.skip_tests:
        ok &= check_tests(a.root, build, a.jobs)
    ok &= check_symbols(build)
    branches_ok, refs = check_branches(a.root, a.remote, a.feat, a.split, not a.no_fetch)
    ok &= branches_ok
    ok &= check_manifest(a.root, refs, a.fix_manifest)
    print("preflight: %s" % ("all clear" if ok else "fix the FAIL lines above before pushing"))
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
