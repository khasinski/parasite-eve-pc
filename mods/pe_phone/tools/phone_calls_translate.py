#!/usr/bin/env python3
"""Phone Calls translation template & merge helper (Phase 3, design section 9).

Generates a translation file for a call file (or pack folder) with `english = <fp8>` fingerprints
and `# en:` reference lines. Translators may freely adapt content, speaker order, and line counts
when a literal translation does not make sense in the target language.

Usage:
    python -I mods/pe_phone/tools/phone_calls_translate.py mods/pe_phone/calls/pe1/day2.txt -o fr/pe1/day2.txt
    python -I mods/pe_phone/tools/phone_calls_translate.py mods/pe_phone/calls/pe1/day2.txt --merge fr/pe1/day2.txt -o fr/pe1/day2.txt
"""
from __future__ import annotations

import argparse
from pathlib import Path


def fingerprint(lines: list[tuple[int, str]]) -> int:
    """Exact match for pe_phone_fingerprint() in mods/pe_phone/pe_phone_record.c."""
    h = 2166136261
    for speaker, text in lines:
        for b in (ord("0") + speaker, 0x1F):
            h = ((h ^ b) * 16777619) & 0xFFFFFFFF
        s = text.lstrip(" ")
        space = False
        for ch in s:
            if ch in (" ", "\t"):
                space = True
                continue
            if space:
                h = ((h ^ 0x20) * 16777619) & 0xFFFFFFFF
                space = False
            for b in ch.encode("utf-8"):
                h = ((h ^ b) * 16777619) & 0xFFFFFFFF
        h = ((h ^ 0x1E) * 16777619) & 0xFFFFFFFF
    return h


def parse_sections(text: str) -> list[dict]:
    """Parse sections from a call file or translation file."""
    sections: list[dict] = []
    cur: dict | None = None
    for raw in text.splitlines():
        s = raw.strip()
        if not s or s.startswith("#"):
            continue
        if s.startswith("[") and "]" in s:
            hdr = s[1:s.index("]")].strip()
            parts = hdr.split(None, 1)
            if len(parts) == 2 and parts[0].lower() in ("caller", "phone", "point", "area", "pool", "pack"):
                cur = {"kind": parts[0].lower(), "name": parts[1].strip(), "kv": {}, "lines": []}
            elif hdr.lower() == "defaults":
                cur = {"kind": "defaults", "name": "", "kv": {}, "lines": []}
            else:
                cur = {"kind": "call", "name": hdr, "kv": {}, "lines": []}
            sections.append(cur)
            continue
        if cur is None:
            continue
        low = s.lower()
        if cur["kind"] == "call" and (low.startswith("them:") or low.startswith("aya:")):
            aya = low.startswith("aya:")
            body = s[4 if aya else 5:].strip()
            cur["lines"].append((0 if aya else 1, body))
        elif "=" in s:
            k, v = s.split("=", 1)
            cur["kv"][k.strip().lower()] = v.strip()
    return sections


def build_template(src_sections: list[dict], existing: dict[tuple[str, str], dict] | None = None) -> str:
    existing = existing or {}
    out: list[str] = [
        "# Phone Calls translation file",
        "# You may freely adapt jokes, idioms, speaker order, and line count so calls sound natural.",
        "# Keep the [key] headers; leave a call out (or remove its lines) to keep English.",
        "",
    ]
    for sec in src_sections:
        kind, name = sec["kind"], sec["name"]
        if kind == "caller" and "name" in sec["kv"]:
            prev = existing.get(("caller", name))
            val = prev["kv"].get("name", "") if prev else ""
            out.append(f"[caller {name}]")
            out.append(f"# en: {sec['kv']['name']}")
            out.append(f"name = {val or sec['kv']['name']}")
            out.append("")
        elif kind in ("phone", "point", "area") and "place" in sec["kv"]:
            prev = existing.get((kind, name))
            val = prev["kv"].get("place", "") if prev else ""
            out.append(f"[{kind} {name}]")
            out.append(f"# en: {sec['kv']['place']}")
            out.append(f"place = {val or sec['kv']['place']}")
            out.append("")
        elif kind == "pool" and ("switch" in sec["kv"] or "switch_help" in sec["kv"]):
            prev = existing.get(("pool", name))
            out.append(f"[pool {name}]")
            if "switch" in sec["kv"]:
                val = prev["kv"].get("switch", "") if prev else ""
                out.append(f"# en: {sec['kv']['switch']}")
                out.append(f"switch = {val or sec['kv']['switch']}")
            if "switch_help" in sec["kv"]:
                val = prev["kv"].get("switch_help", "") if prev else ""
                out.append(f"# en: {sec['kv']['switch_help']}")
                out.append(f"switch_help = {val or sec['kv']['switch_help']}")
            out.append("")
        elif kind == "call" and sec["lines"]:
            fp = f"{fingerprint(sec['lines']):08x}"
            prev = existing.get(("call", name))
            out.append(f"[{name}]")
            if prev and prev["lines"]:
                prev_fp = prev["kv"].get("english", "").lower()
                if prev_fp and prev_fp != fp:
                    out.append(f"# NOTE: English changed since translated (was {prev_fp}, now {fp})")
                out.append(f"english = {prev_fp or fp}")
                if "caller" in prev["kv"]:
                    out.append(f"caller = {prev['kv']['caller']}")
                for spk, txt in sec["lines"]:
                    out.append(f"# en: {'aya' if spk == 0 else 'them'}: {txt}")
                for spk, txt in prev["lines"]:
                    out.append(f"{'aya' if spk == 0 else 'them'}: {txt}")
            else:
                out.append(f"english = {fp}")
                if "caller" in sec["kv"]:
                    out.append(f"# en caller: {sec['kv']['caller']}")
                for spk, txt in sec["lines"]:
                    tag = "aya" if spk == 0 else "them"
                    out.append(f"# en: {tag}: {txt}")
                    out.append(f"{tag}: ")
            out.append("")
    return "\n".join(out)


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("source", type=Path, help="English call file (.txt)")
    ap.add_argument("--merge", type=Path, default=None, help="Existing translation file to carry forward")
    ap.add_argument("-o", "--out", type=Path, required=True, help="Output translation file")
    a = ap.parse_args()
    src_secs = parse_sections(a.source.read_text(encoding="utf-8"))
    existing = {}
    if a.merge and a.merge.is_file():
        for sec in parse_sections(a.merge.read_text(encoding="utf-8")):
            existing[(sec["kind"], sec["name"])] = sec
    a.out.parent.mkdir(parents=True, exist_ok=True)
    a.out.write_text(build_template(src_secs, existing), encoding="utf-8")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
