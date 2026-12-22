#!/usr/bin/env python3
"""Generate RE-Play's RE2 script tables from the RE2 decompilation (bio2-ds).

RE-Play reads RE2's room scripts with its own interpreter (mods/pe_re_play/pe_re_scd.c). Its opcode
numbers, record sizes, member numbers and field numbers used to be typed in by hand. This script takes
them from the decompiled game instead, so they can't drift from what RE2 does:

  mods/pe_re_play/pe_re2_decomp.h   opcodes (from SCE0.C's Sce_jmp_tbl), the record size each
                                    handler moves past (where the handler says so plainly), the
                                    constants of def/SCENARIO.H (MEMBER_*, PARTS_*, WORK_TYPE_* ...),
                                    and ST_SUB04.C's item table (Item_max per item, every mix)
  docs/RE2_SCRIPT_COMMANDS.md       every RE2 script command: its decompiled function and file, its
                                    record size here and in RE-Play, and whether RE-Play handles it

Usage:
  python3 tools/re2_decomp_tables.py --decomp <resident-evil-2-pc checkout> [--check]

--check writes nothing and exits 1 when the generated files are out of date.

The decompilation is khasinski/resident-evil-2-pc (Bio2/prog), used with permission. Only names,
numbers and sizes are taken from it; no game code is copied. The status column of the command list
comes from tools/re2_command_status.tsv, kept by hand: every command RE-Play handles is *decompiled*
(RE2's own function runs it, from pe_re_sce.c's Sce_jmp_tbl), *matched* (RE-Play's own case was
compared with the decompiled handler and does the same) or *approximate* (does something close, with a
note saying how it differs). tests/pe_re2_decomp_test.c fails when a handled command has
no row there, or when a case in pe_re_scd.c doesn't name the decompiled file and function it follows.
"""
import argparse
import os
import re
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
HEADER = os.path.join(ROOT, "mods", "pe_re_play", "pe_re2_decomp.h")
LIST = os.path.join(ROOT, "docs", "RE2_SCRIPT_COMMANDS.md")
STATUS = os.path.join(ROOT, "tools", "re2_command_status.tsv")
SCD = os.path.join(ROOT, "mods", "pe_re_play", "pe_re_scd.c")
SCE = os.path.join(ROOT, "mods", "pe_re_play", "pe_re_sce.c")
RDT = os.path.join(ROOT, "mods", "import", "world", "pe_imp_rdt.c")

SCALAR = {"UCHAR": 1, "SCHAR": 1, "CHAR": 1, "char": 1, "BYTE": 1,
          "SHORT": 2, "USHORT": 2, "short": 2,
          "LONG": 4, "ULONG": 4, "INT": 4, "UINT": 4, "int": 4, "SVECTOR": 8, "CVECTOR": 4}


def read(path):
    with open(path, encoding="utf-8", errors="replace") as f:
        return f.read()


def strip_comments(text):
    text = re.sub(r"/\*.*?\*/", " ", text, flags=re.S)
    return re.sub(r"//[^\n]*", "", text)


def jump_table(prog):
    text = read(os.path.join(prog, "SCE0.C"))
    m = re.search(r"Sce_jmp_tbl\[(\d+)\]\s*=\s*\{(.*?)\};", text, re.S)
    if not m:
        sys.exit("SCE0.C: Sce_jmp_tbl not found")
    names = re.findall(r"\(SCE_JMP_FUNC\)\s*(\w+)", m.group(2))
    if len(names) != int(m.group(1)):
        sys.exit("SCE0.C: Sce_jmp_tbl has %d entries, declared %s" % (len(names), m.group(1)))
    return names


def struct_sizes(texts):
    """sizeof of the simple record typedefs (scalars and arrays of them, natural alignment)."""
    sizes = {}
    for text in texts:
        for m in re.finditer(r"typedef\s+struct\s*\w*\s*\{([^{}]*)\}\s*(\w+)\s*;", strip_comments(text)):
            off, align, ok = 0, 1, True
            for field in m.group(1).split(";"):
                field = field.strip()
                if not field:
                    continue
                f = re.match(r"(\w+)\s+(\w+)\s*((?:\[\s*\w+\s*\])*)$", field)
                if not f or f.group(1) not in SCALAR:
                    ok = False
                    break
                size = SCALAR[f.group(1)]
                a = 4 if f.group(1) in ("SVECTOR", "CVECTOR") else size
                count = 1
                for dim in re.findall(r"\[\s*(\w+)\s*\]", f.group(3)):
                    if not dim.isdigit():
                        ok = False
                    count *= int(dim) if dim.isdigit() else 1
                off = (off + a - 1) // a * a + size * count
                align = max(align, a)
            if ok:
                sizes[m.group(2)] = (off + align - 1) // align * align
    return sizes


def functions(prog):
    """name -> (file, line, body) for every `ULONG Name(SCE_TASK* ...)` handler."""
    found = {}
    for name in sorted(os.listdir(prog)):
        if not name.upper().endswith(".C"):
            continue
        text = read(os.path.join(prog, name))
        for m in re.finditer(r"^ULONG\s+(\w+)\s*\(\s*(?:register\s+)?SCE_TASK\s*\*\s*\w+\s*\)\s*\n\{", text, re.M):
            depth, i = 1, m.end()
            while depth and i < len(text):
                depth += {"{": 1, "}": -1}.get(text[i], 0)
                i += 1
            found.setdefault(m.group(1), (name, text.count("\n", 0, m.start()) + 1, text[m.end():i]))
    return found


def record_size(body, sizes):
    """The record size a handler moves past, when every way out says the same; 0 when it doesn't say."""
    body = strip_comments(body)
    seen = set()
    types = dict((v, t) for t, v in re.findall(r"\b(\w+)\s*\*\s*(\w+)\s*;", body))
    for m in re.finditer(r"pSce->Data\s*\+=\s*(0x[0-9A-Fa-f]+|\d+|sizeof\s*\(\s*(\w+)\s*\))", body):
        if m.group(2):
            if m.group(2) not in sizes:
                return 0
            seen.add(sizes[m.group(2)])
        else:
            seen.add(int(m.group(1), 0))
    for m in re.finditer(r"pSce->Data\s*=\s*\(UCHAR\s*\*\)\s*\(\s*(\w+)\s*\+\s*(\d+)\s*\)", body):
        t = types.get(m.group(1))
        if t not in sizes:
            return 0
        seen.add(sizes[t] * int(m.group(2)))
    if re.search(r"pSce->Data\s*=(?!=)", re.sub(r"pSce->Data\s*=\s*\(UCHAR\s*\*\)\s*\(\s*\w+\s*\+\s*\d+\s*\)", "", body)):
        return 0                                   # moves the cursor some other way (jumps, task stack)
    return seen.pop() if len(seen) == 1 else 0


DEFINE_FILES = ((("def", "SCENARIO.H"), ""), (("JOINT.H",), "PARTS_BE_"))


def scenario_defines(prog):
    """The constants of def/SCENARIO.H, and the part flags of JOINT.H that Parts_set writes."""
    out = []
    lines = []
    for path, prefix in DEFINE_FILES:
        lines += [(l, prefix) for l in read(os.path.join(prog, *path)).splitlines()]
    for line, prefix in lines:
        m = re.match(r"#define\s+(\w+)\s+(.+?)\s*(?://\s*(.*))?$", line)
        if not m or not m.group(1).startswith(prefix):
            continue
        expr = m.group(2).replace("UL", "").replace("U", "")
        if not re.fullmatch(r"[\s()0-9xA-Fa-f<|+-]+", expr):
            continue
        try:
            value = eval(expr, {"__builtins__": {}})
        except Exception:
            continue
        out.append((m.group(1), value, (m.group(3) or "").strip()))
    return out


def re_play_ops(enums):
    """RE-Play's own opcode names and values, which it handles, and the function each case names."""
    text = read(SCD)
    value = dict((e, op) for op, e in enumerate(enums))
    enum = {}
    for n, v in re.findall(r"\b(OP_\w+)\s*=\s*(PE_RE2_OP_\w+|0x[0-9A-Fa-f]+|\d+)", text):
        enum[n] = value[v] if v in value else int(v, 0)
    handled, cited = {}, {}
    for line in text.splitlines():
        cases = re.findall(r"case\s+(OP_\w+)\s*:", line)
        if not cases:
            continue
        comment = line[line.index("/*"):] if "/*" in line else ""
        for c in cases:
            if c in enum:
                handled[enum[c]] = c
                cited[enum[c]] = comment
    return handled, cited


def decompiled_ops(enums):
    """The commands RE2's own function runs: pe_re_sce.c's Sce_jmp_tbl, "[PE_RE2_OP_X] = Function,"."""
    if not os.path.exists(SCE):
        return {}
    m = re.search(r"Sce_jmp_tbl\[PE_RE2_OP_COUNT\]\s*=\s*\{(.*?)\};", read(SCE), re.S)
    value = dict((e, op) for op, e in enumerate(enums))
    return dict((value[e], f) for e, f in re.findall(r"\[(PE_RE2_OP_\w+)\]\s*=\s*(\w+)", m.group(1)) if e in value) if m else {}


def re_play_sizes():
    m = re.search(r"k_re2_sizes\[\]\s*=\s*\{(.*?)\};", read(RDT), re.S)
    return [int(v) for v in re.findall(r"\d+", m.group(1))] if m else []


def statuses():
    out = {}
    if os.path.exists(STATUS):
        for line in read(STATUS).splitlines():
            if line.strip() and not line.startswith("#"):
                parts = line.split("\t")
                out[int(parts[0], 0)] = (parts[1], parts[2] if len(parts) > 2 else "")
    return out


def enum_names(names):
    out, used = [], {}
    for op, name in enumerate(names):
        base = "PE_RE2_OP_" + name.upper()
        used[base] = used.get(base, 0) + 1
        out.append(base if names.count(name) == 1 else "%s_%02X" % (base, op))
    return out


def item_tables(prog):
    """ST_SUB04.C's Item_data_tbl and its ITEM_MIX_DATA tables (GAME.H tagITEM_DATA, tagITEM_MIX_DATA):
    each item's Item_max (how many one case slot holds) and every mix, flattened to
    (item, with, mix type, result). Numbers only."""
    text = strip_comments(read(os.path.join(prog, "ST_SUB04.C")))
    num = r"(-?0x[0-9A-Fa-f]+|-?\d+)"
    row = re.compile(r"\{\s*%s\s*,\s*%s\s*,\s*%s\s*,\s*%s\s*\}" % (num, num, num, num))
    mixes = {}
    for m in re.finditer(r"ITEM_MIX_DATA\s+(\w+)\s*(\[\s*\d*\s*\])?\s*=\s*(\{.*?\})\s*;", text, re.S):
        body = m.group(3)
        rows = [tuple(int(v, 0) for v in r.groups()) for r in row.finditer(body)]
        if not rows:
            rows = [tuple(int(v, 0) for v in re.findall(num, body)[:4])]
        mixes[m.group(1)] = rows
    tbl = re.search(r"ITEM_DATA\s+Item_data_tbl\s*\[\s*(\d+)\s*\]\s*=\s*\{(.*?)\}\s*;", text, re.S)
    if not tbl:
        raise SystemExit("ST_SUB04.C: no Item_data_tbl")
    item_max, flat = [], []
    entry = re.compile(r"\{\s*%s\s*,\s*%s\s*,\s*%s\s*,\s*%s\s*,\s*&?\s*(\w+)\s*\}" % (num, num, num, num))
    for item, e in enumerate(entry.finditer(tbl.group(2))):
        mx, _attr, _col, mix_num, mix = e.groups()
        item_max.append(int(mx, 0))
        for obj, kind, result, _pix in mixes.get(mix, [])[:int(mix_num, 0)]:
            flat.append((item, obj, kind, result))
    if len(item_max) != int(tbl.group(1)):
        raise SystemExit("ST_SUB04.C: Item_data_tbl has %d rows, not %s" % (len(item_max), tbl.group(1)))
    return item_max, flat


def generate(decomp):
    prog = os.path.join(decomp, "Bio2", "prog")
    try:
        commit = subprocess.run(["git", "-C", decomp, "rev-parse", "HEAD"], capture_output=True, text=True,
                                check=True).stdout.strip()
    except Exception:
        commit = "unknown"
    names = jump_table(prog)
    texts = [read(os.path.join(prog, f)) for f in sorted(os.listdir(prog)) if f.upper().endswith((".C", ".H"))]
    sizes = struct_sizes(texts)
    funcs = functions(prog)
    rec = [record_size(funcs[n][2], sizes) if n in funcs else 0 for n in names]
    defines = scenario_defines(prog)
    enums = enum_names(names)

    h = ["/* Generated by tools/re2_decomp_tables.py from the RE2 decompilation (khasinski/resident-evil-2-pc",
         " * %s, Bio2/prog). Do not edit: change the script or the decompilation and run it again." % commit,
         " * Names, numbers and sizes only; no game code. */",
         "#ifndef PE_RE2_DECOMP_H", "#define PE_RE2_DECOMP_H", "",
         '#define PE_RE2_DECOMP_COMMIT "%s"' % commit, "",
         "/* Script opcodes: SCE0.C Sce_jmp_tbl, named for the function that runs each. */",
         "enum {"]
    for op, e in enumerate(enums):
        h.append("    %s = 0x%02X,%s" % (e, op, "" if names[op] in funcs else "  /* not a scene handler */"))
    h += ["    PE_RE2_OP_COUNT = %d" % len(names), "};", "",
          "/* The decompiled function behind each opcode (for tests and logs). */",
          "#define PE_RE2_OP_NAMES { \\"]
    for i in range(0, len(names), 6):
        h.append("    " + " ".join('"%s",' % n for n in names[i:i + 6]) + " \\")
    h += ["}", "",
          "/* The decompiled file each opcode's function is in (\"-\" for the jump table's stand-ins). */",
          "#define PE_RE2_OP_FILES { \\"]
    files = [funcs[n][0] if n in funcs else "-" for n in names]
    for i in range(0, len(files), 8):
        h.append("    " + " ".join('"%s",' % f for f in files[i:i + 8]) + " \\")
    h += ["}", "",
          "/* The record size each handler moves past; 0 where the handler doesn't say it plainly",
          " * (jumps, loops, a cursor kept elsewhere). */",
          "#define PE_RE2_OP_SIZES { \\"]
    for i in range(0, len(rec), 16):
        h.append("    " + " ".join("%d," % v for v in rec[i:i + 16]) + " \\")
    h += ["}", "", "/* def/SCENARIO.H, and JOINT.H's PARTS_BE_* */"]
    width = max(len(n) for n, _, _ in defines) + 8
    for n, v, c in defines:
        val = ("0x%X" % v) if v > 255 else str(v)
        line = ("#define PE_RE2_%s" % n).ljust(width) + (" %su" % val if v > 0x7FFFFFFF else " " + val)
        h.append(line + ("  /* %s */" % c.replace("*/", "* /") if c else ""))
    item_max, mixes = item_tables(prog)
    h += ["", "/* ST_SUB04.C Item_data_tbl: how many of each item one case slot holds (Item_max), by item id. */",
          "#define PE_RE2_ITEM_COUNT %d" % len(item_max),
          "#define PE_RE2_ITEM_MAX { \\"]
    for i in range(0, len(item_max), 16):
        h.append("    " + " ".join("%d," % v for v in item_max[i:i + 16]) + " \\")
    h += ["}", "",
          "/* Item_data_tbl's mix tables, flattened: {item, with, mix type, result}. The mix type is what",
          " * STATUS.C Check_item_mix answers, ST_SUB00.C St_com_mix's next step: COMBINE puts the two",
          " * together into the result (keys, gun parts), HERB mixes herbs. Others load or stack ammo. */",
          "#define PE_RE2_MIX_COMBINE 4",
          "#define PE_RE2_MIX_HERB 11",
          "#define PE_RE2_ITEM_MIX_COUNT %d" % len(mixes),
          "#define PE_RE2_ITEM_MIXES { \\"]
    for i in range(0, len(mixes), 4):
        h.append("    " + " ".join("{0x%02X, 0x%02X, %d, 0x%02X}," % m for m in mixes[i:i + 4]) + " \\")
    h += ["}", "", "#endif", ""]

    handled, cited = re_play_ops(enums)
    own = decompiled_ops(enums)
    mine = re_play_sizes()
    status = statuses()
    rows = ["# RE2 script commands", "",
            "Generated by `tools/re2_decomp_tables.py` from the RE2 decompilation",
            "(khasinski/resident-evil-2-pc `%s`). Do not edit by hand: the status column comes from" % commit[:12],
            "`tools/re2_command_status.tsv`.", "",
            "- **Size:** the record size the decompiled handler moves past (`-` where it doesn't say",
            "  plainly) and the size RE-Play's reader uses (`pe_imp_rdt.c`). They have to agree.",
            "- **RE-Play:** *RE2's own* when the decompiled function itself runs the command",
            "  (`pe_re_sce.c` Sce_jmp_tbl, behind RE2's own scheduler); else the case that handles it in",
            "  `pe_re_scd.c`, or *size only* when RE-Play only steps over it.",
            "- **Status:** *decompiled* means RE2's own function runs, and the note says what RE-Play",
            "  supplies to it or guards; *matched* means RE-Play's own case was compared with the",
            "  decompiled one and does the same; *approximate* means it does something close, and the note",
            "  says how it differs or what hasn't been compared yet. Every command RE-Play handles has one",
            "  of the three. Each case in `pe_re_scd.c` names the decompiled file and function it follows.",
            "- Around RE2's own functions, a command that would take a task's counters past RE2's arrays,",
            "  or read past the script, ends that task instead.", "",
            "| Op | Decompiled function | File | Size | RE-Play | Status |",
            "| --- | --- | --- | --- | --- | --- |"]
    counts = {"handled": 0, "decompiled": 0, "matched": 0, "approximate": 0, "mismatch": 0}
    for op, name in enumerate(names):
        where = "%s:%d" % funcs[name][:2] if name in funcs else "-"
        mine_size = mine[op] if op < len(mine) else 0
        size = "%s / %d" % (rec[op] or "-", mine_size)
        if rec[op] and rec[op] != mine_size:
            size += " **mismatch**"
            counts["mismatch"] += 1
        case = handled.get(op)
        if op in own:
            case = None
        if case or op in own:
            counts["handled"] += 1
        state, note = status.get(op, ("missing" if case else "", ""))
        if state in counts:
            counts[state] += 1
        rows.append("| 0x%02X | %s | %s | %s | %s | %s |" % (
            op, name, where, size,
            "RE2's own `%s`" % own[op] if op in own else "`%s`" % case if case else "*size only*",
            (state + (": " + note if note else "")) or "-"))
    rows[6:6] = ["RE-Play handles %d of the %d commands: %d run by RE2's own function, %d matched with the"
                 % (counts["handled"], len(names), counts["decompiled"], counts["matched"]),
                 "decompiled handler and %d approximate. %d record sizes disagree."
                 % (counts["approximate"], counts["mismatch"]), ""]
    return "\n".join(h), "\n".join(rows) + "\n", rec, mine, cited, names


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--decomp", required=True, help="a resident-evil-2-pc checkout")
    ap.add_argument("--check", action="store_true", help="write nothing; exit 1 if out of date")
    args = ap.parse_args()
    header, listing, rec, mine, cited, names = generate(os.path.abspath(args.decomp))
    stale = [p for p, t in ((HEADER, header), (LIST, listing)) if not os.path.exists(p) or read(p) != t]
    if args.check:
        for p in stale:
            print("out of date: " + os.path.relpath(p, ROOT))
        return 1 if stale else 0
    for p, t in ((HEADER, header), (LIST, listing)):
        with open(p, "w", encoding="utf-8", newline="\n") as f:
            f.write(t)
    bad = [op for op in range(len(names)) if rec[op] and op < len(mine) and rec[op] != mine[op]]
    files = {n: f for n, (f, _, _) in functions(os.path.join(os.path.abspath(args.decomp), "Bio2", "prog")).items()}
    wrong = [(op, c) for op, c in sorted(cited.items())
             if not re.search(r"\b%s\b" % re.escape(names[op]), c) or files.get(names[op], "-") not in c]
    print("wrote %s and %s" % (os.path.relpath(HEADER, ROOT), os.path.relpath(LIST, ROOT)))
    print("sizes known from the decompilation: %d of %d; disagreeing with RE-Play: %s"
          % (sum(1 for v in rec if v), len(names), ", ".join("0x%02X" % op for op in bad) or "none"))
    print("RE-Play cases not naming their decompiled function: %s"
          % (", ".join("0x%02X (%s)" % (op, names[op]) for op, _ in wrong) or "none"))
    return 0


if __name__ == "__main__":
    sys.exit(main())
