#!/usr/bin/env python3
"""Decide whether a finished CI run failed only because GitHub had no runner for it.

A job GitHub never started is reported as cancelled, with no steps and a "not acquired by Runner"
annotation, and it turns the whole run red. Prints "rerun" when every unsuccessful job is one of
those, otherwise "keep" (a real failure, or a run someone cancelled, stays as it is).
"""
import argparse
import json
import subprocess
import sys

NOT_ACQUIRED = "was not acquired by Runner"
PASSED = ("success", "skipped", "neutral")


def never_started(job, messages):
    return (job["conclusion"] in ("cancelled", "failure") and not job["steps"] and
            any(NOT_ACQUIRED in message for message in messages))


def decide(jobs, messages_of):
    unsuccessful = [job for job in jobs if job["conclusion"] not in PASSED]
    if unsuccessful and all(never_started(job, messages_of(job)) for job in unsuccessful):
        return "rerun"
    return "keep"


def api(path):
    """All pages of a GitHub API list, one JSON document per page."""
    text = subprocess.run(["gh", "api", "--paginate", path], check=True, capture_output=True, text=True).stdout
    decoder, pages, at = json.JSONDecoder(), [], 0
    while at < len(text):
        if text[at].isspace():
            at += 1
            continue
        page, at = decoder.raw_decode(text, at)
        pages.append(page)
    return pages


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("repository", help="owner/name")
    parser.add_argument("run", type=int)
    parser.add_argument("--attempt", type=int, help="default: the latest")
    args = parser.parse_args()
    root = f"repos/{args.repository}"
    attempt = f"/attempts/{args.attempt}" if args.attempt else ""
    jobs = [job for page in api(f"{root}/actions/runs/{args.run}{attempt}/jobs?per_page=100") for job in page["jobs"]]

    def messages_of(job):
        return [note["message"] or "" for page in api(f"{root}/check-runs/{job['id']}/annotations") for note in page]

    for job in jobs:
        if job["conclusion"] not in PASSED:
            print(f"{job['name']}: {job['conclusion']}, {len(job['steps'])} steps", file=sys.stderr)
    print(decide(jobs, messages_of))


if __name__ == "__main__":
    main()
