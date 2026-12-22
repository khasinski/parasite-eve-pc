#!/usr/bin/env python3
"""Run named mandatory CTest scenarios, rejecting missing, skipped or failed tests."""
import argparse
import json
from pathlib import Path
import re
import subprocess
import sys
import xml.etree.ElementTree as ET


def run(build, manifest, *, compile_targets=False, config=None, parallel=4):
    suite = json.loads(manifest.read_text(encoding="utf-8"))
    names = suite["tests"]
    if not names or any(not isinstance(n, str) or not n for n in names) or len(set(names)) != len(names):
        raise ValueError("Suite must contain unique, nonempty test names")
    targets = suite["targets"]
    if any(not isinstance(n, str) or not n or n.startswith('-') for n in targets):
        raise ValueError("Invalid build target")
    config_args = ["-C", config] if config else []
    listing = subprocess.run(["ctest", "--test-dir", str(build), *config_args,
                              "--show-only=json-v1"], check=True, capture_output=True, text=True)
    available = {t["name"] for t in json.loads(listing.stdout)["tests"]}
    missing = set(names) - available
    if missing:
        raise ValueError("Required tests not registered: " + ", ".join(sorted(missing)))
    if compile_targets and targets:
        command = ["cmake", "--build", str(build), "--parallel", str(parallel)]
        if config:
            command += ["--config", config]
        subprocess.run(command + ["--target", *targets], check=True)
    report = build / (manifest.stem + ".junit.xml")
    report.unlink(missing_ok=True)  # A previous successful run cannot satisfy this run.
    result = subprocess.run(["ctest", "--test-dir", str(build), *config_args,
                             "--output-on-failure", "--no-tests=error", "--output-junit", str(report),
                             "-R", "^(" + "|".join(re.escape(n) for n in names) + ")$"])
    cases = ET.parse(report).getroot().findall(".//testcase")
    observed = [c.attrib["name"] for c in cases]
    if sorted(observed) != sorted(names):
        raise ValueError("CTest report does not contain exactly the required scenarios")
    rejected = [c.attrib["name"] for c in cases if c.find("skipped") is not None or
                c.find("failure") is not None or c.find("error") is not None or
                c.get("status") in ("notrun", "disabled")]
    if result.returncode or rejected:
        raise ValueError("Required suite failed or skipped: " + ", ".join(rejected))
    print(f"Required suite passed: {len(names)} scenarios, zero skips", flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("build", type=Path)
    parser.add_argument("manifest", type=Path)
    parser.add_argument("--build", action="store_true", dest="compile_targets")
    parser.add_argument("--config")
    parser.add_argument("--parallel", type=int, default=4)
    args = parser.parse_args()
    try:
        run(args.build.resolve(), args.manifest.resolve(), compile_targets=args.compile_targets,
            config=args.config, parallel=args.parallel)
    except (ValueError, KeyError, OSError, ET.ParseError, subprocess.CalledProcessError) as error:
        print(f"Required suite rejected: {error}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
