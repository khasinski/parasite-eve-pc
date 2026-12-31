#!/usr/bin/env python3
"""tools/ci_unacquired_runners.py: only runs GitHub never gave a runner are started again."""
from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from ci_unacquired_runners import decide

LOST = "The job was not acquired by Runner of type hosted even after multiple attempts"
QUEUE = "Due to capacity constraints, jobs targeting macOS arm64 runners may experience longer queue times."


def job(conclusion, steps=0, *messages):
    return {"name": "job", "conclusion": conclusion, "steps": [{}] * steps, "messages": messages}


class DecideTest(unittest.TestCase):
    def check(self, expected, *jobs):
        self.assertEqual(decide(jobs, lambda j: j["messages"]), expected)

    def test_only_unacquired_jobs(self):
        self.check("rerun", job("success", 8), job("skipped"), job("cancelled", 0, LOST, QUEUE))
        self.check("rerun", job("cancelled", 0, LOST), job("cancelled", 0, LOST))

    def test_real_failure_stays_red(self):
        self.check("keep", job("failure", 8), job("success", 8))
        self.check("keep", job("failure", 8), job("cancelled", 0, LOST))

    def test_cancelled_by_someone_or_superseded(self):
        self.check("keep", job("cancelled"), job("success", 8))
        self.check("keep", job("cancelled", 0, QUEUE))
        self.check("keep", job("cancelled", 3, LOST))

    def test_timeout_and_success(self):
        self.check("keep", job("timed_out", 5))
        self.check("keep", job("success", 8))
        self.check("keep")


if __name__ == "__main__":
    unittest.main()
