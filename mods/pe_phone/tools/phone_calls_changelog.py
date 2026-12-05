#!/usr/bin/env python3
"""Phone Calls changelog: what a release changed in the game's own calls, call by call.

Compares the pe1 pack (mods/pe_phone/calls/pe1/*.txt) at two git refs and prints, as Markdown for
the release notes, the calls added, removed, moved to another file and changed (with the lines
that changed). Translators work from the same list later. A ref from before the pack folder reads
the old single file, mods/pe_phone/calls/pe1.txt.

    python mods/pe_phone/tools/phone_calls_changelog.py re-play-0.3            # that tag against the working tree
    python mods/pe_phone/tools/phone_calls_changelog.py re-play-0.3 HEAD

Blocks are cut the way the game cuts them (mods/pe_phone/pe_phone_update.c): a section's [header]
line, its settings and lines, and the comments and blank lines just above it. Only calls are
listed; [phone], [pool] and other sections are listed when their text changed.
"""
import difflib
import os
import re
import subprocess
import sys

PACK_DIR = "mods/pe_phone/calls/pe1"
OLD_FILE = "mods/pe_phone/calls/pe1.txt"
ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))))


def git(*args):
    return subprocess.run(["git", *args], cwd=ROOT, capture_output=True, check=False).stdout


def files_at(ref):
    """{file name: text} of the pe1 pack at a ref (None: the working tree)."""
    out = {}
    if ref is None:
        folder = os.path.join(ROOT, PACK_DIR)
        if os.path.isdir(folder):
            for name in sorted(os.listdir(folder)):
                if name.endswith(".txt"):
                    with open(os.path.join(folder, name), encoding="utf-8") as f:
                        out[name] = f.read()
        return out
    listing = git("ls-tree", "--name-only", f"{ref}:{PACK_DIR}").decode("utf-8", "replace").split()
    for name in listing:
        if name.endswith(".txt"):
            out[name] = git("show", f"{ref}:{PACK_DIR}/{name}").decode("utf-8", "replace")
    if not out:
        text = git("show", f"{ref}:{OLD_FILE}").decode("utf-8", "replace")
        if text:
            out["pe1.txt"] = text
    return out


def block_id(header):
    inside = re.sub(r"\s+", " ", header.strip()[1:header.strip().index("]")].strip().lower())
    if inside.startswith("point "):
        inside = "phone " + inside[6:]
    if " " in inside or inside == "defaults" or "/" in inside:
        return inside
    return "pe1/" + inside


def blocks(text):
    """[(id, text)] in file order; the header block has id ""."""
    lines = text.replace("\r\n", "\n").split("\n")
    out, cur_id, start, quiet_from = [], "", 0, None
    for i, line in enumerate(lines):
        s = line.strip()
        if s.startswith("["):
            cut = quiet_from if quiet_from is not None else i
            out.append((cur_id, "\n".join(lines[start:cut])))
            cur_id, start, quiet_from = block_id(s), cut, None
        elif s == "" or s.startswith("#"):
            if quiet_from is None:
                quiet_from = i
        else:
            quiet_from = None
    out.append((cur_id, "\n".join(lines[start:])))
    return out


def body(text):
    """The block without the comments above it, for comparing."""
    lines = [l.rstrip() for l in text.split("\n")]
    while lines and (not lines[0] or lines[0].startswith("#")):
        lines.pop(0)
    while lines and not lines[-1]:
        lines.pop()
    return lines


def index(files):
    calls, others = {}, {}
    for name, text in files.items():
        for bid, btext in blocks(text):
            if not bid:
                continue
            if "/" in bid and " " not in bid:
                calls[bid] = (name, body(btext))
            else:
                others[(name, bid)] = body(btext)
    return calls, others


def main():
    if len(sys.argv) < 2:
        print(__doc__)
        return 2
    old_ref = sys.argv[1]
    new_ref = sys.argv[2] if len(sys.argv) > 2 else None
    old_files, new_files = files_at(old_ref), files_at(new_ref)
    if not old_files:
        print(f"No calls found at {old_ref}.", file=sys.stderr)
        return 1
    old_calls, old_other = index(old_files)
    new_calls, new_other = index(new_files)
    added = sorted(k for k in new_calls if k not in old_calls)
    removed = sorted(k for k in old_calls if k not in new_calls)
    changed, moved = [], []
    for k in sorted(set(old_calls) & set(new_calls)):
        (of, ob), (nf, nb) = old_calls[k], new_calls[k]
        if ob != nb:
            changed.append(k)
        if of != nf and of != "pe1.txt":
            moved.append((k, of, nf))
    sections = sorted(k for k in set(old_other) | set(new_other) if old_other.get(k) != new_other.get(k))

    title = f"{old_ref} to {new_ref or 'the working tree'}"
    print(f"## Phone calls: {title}\n")
    print(f"{len(added)} added, {len(removed)} removed, {len(changed)} changed, {len(moved)} moved.\n")
    if added:
        print("### Added\n")
        for k in added:
            print(f"- `{k}` ({new_calls[k][0]})")
        print()
    if removed:
        print("### Removed\n")
        print("Removed keys must be listed in `retired = ...` in pe1/pack.txt: saves remember them.\n")
        for k in removed:
            print(f"- `{k}`")
        print()
    if moved:
        print("### Moved\n")
        for k, of, nf in moved:
            print(f"- `{k}`: {of} to {nf}")
        print()
    if changed:
        print("### Changed\n")
        for k in changed:
            print(f"- `{k}`\n")
            print("```diff")
            for line in difflib.unified_diff(old_calls[k][1], new_calls[k][1], lineterm="", n=0):
                if line.startswith(("---", "+++", "@@")):
                    continue
                print(line)
            print("```\n")
    if sections:
        print("### Phones, areas, pools and other sections\n")
        for name, bid in sections:
            state = "added" if (name, bid) not in old_other else "removed" if (name, bid) not in new_other else "changed"
            print(f"- [{bid}] in {name}: {state}")
        print()
    return 0


if __name__ == "__main__":
    sys.exit(main())
