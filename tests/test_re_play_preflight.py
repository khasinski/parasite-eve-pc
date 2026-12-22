"""tools/re_play_preflight.py catches each problem it is for, on made-up cases (no build or disc)."""
import hashlib
import json
import os
import shutil
import subprocess
import sys
import tempfile
import unittest

sys.path.insert(0, os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "tools"))
import re_play_preflight as pf  # noqa: E402


def sha(data):
    return hashlib.sha256(data).hexdigest()


class Manifest(unittest.TestCase):
    def setUp(self):
        self.root = tempfile.mkdtemp()
        os.makedirs(os.path.join(self.root, os.path.dirname(pf.MANIFEST)))
        for name, data in (("a.c", b"int a;\n"), ("CMakeLists.txt", b"project(x)\n")):
            with open(os.path.join(self.root, name), "wb") as f:
                f.write(data)
        entries = [{"path": "a.c", "sha256": sha(b"int a;\n")},
                   {"path": "CMakeLists.txt", "sha256": sha(b"project(old)\n")},
                   {"path": "gone.c", "sha256": "0" * 64}]
        text = json.dumps({"compatibilitySources": entries}, indent=2)
        text = text.replace('"path": ', '"path": ').replace(',\n      "sha256"', ',\n      "sha256"')
        with open(os.path.join(self.root, pf.MANIFEST), "w") as f:
            f.write(text)

    def tearDown(self):
        shutil.rmtree(self.root)

    def test_stale_hash_found_and_fixed(self):
        self.assertFalse(pf.check_manifest(self.root, [], fix=False))
        self.assertTrue(pf.check_manifest(self.root, [], fix=True))
        self.assertTrue(pf.check_manifest(self.root, [], fix=False))
        with open(os.path.join(self.root, pf.MANIFEST)) as f:
            self.assertIn(sha(b"project(x)\n"), f.read())

    def test_missing_files_are_skipped(self):
        read = lambda p: b"int a;\n" if p == "a.c" else None
        manifest = json.dumps({"compatibilitySources": [{"path": "a.c", "sha256": sha(b"int a;\n")},
                                                        {"path": "gone.c", "sha256": "x"}]})
        self.assertEqual(pf.stale_manifest_entries(read, manifest), [])


class Symbols(unittest.TestCase):
    @unittest.skipUnless(shutil.which(os.environ.get("CC", "cc")) and shutil.which("nm"), "needs a C compiler and nm")
    def test_windows_name_found(self):
        d = tempfile.mkdtemp()
        try:
            objs = {}
            for name, src in (("bad", "void Sleep(unsigned ms) { (void)ms; }\nint GetTickCount;\n"),
                              ("good", "static void Sleep(unsigned ms) { (void)ms; }\nvoid pe_re_sleep(void) { Sleep(1); }\n")):
                c, o = os.path.join(d, name + ".c"), os.path.join(d, name + ".o")
                with open(c, "w") as f:
                    f.write(src)
                subprocess.check_call([os.environ.get("CC", "cc"), "-c", c, "-o", o])
                objs[name] = o
            found = pf.windows_clashes(shutil.which("nm"), [objs["bad"], objs["good"]])
            self.assertEqual(found, {objs["bad"]: ["GetTickCount", "Sleep"]})
        finally:
            shutil.rmtree(d)


class Tests(unittest.TestCase):
    def test_unknown_failure_fails(self):
        ok, _ = pf.judge_tests({"mod-re-a": "pass", "mod-re-b": "fail"}, {})
        self.assertFalse(ok)

    def test_known_failure_allowed(self):
        ok, lines = pf.judge_tests({"mod-re-a": "pass", "mod-re-b": "fail", "mod-re-c": "skip"}, {"mod-re-b": "why"})
        self.assertTrue(ok)
        self.assertIn("1 skipped", lines[-1][1])

    def test_listed_test_that_passes_fails(self):
        ok, lines = pf.judge_tests({"mod-re-b": "pass"}, {"mod-re-b": "why"})
        self.assertFalse(ok)
        self.assertIn("now passes", lines[0][1])

    def test_known_failures_file(self):
        root = tempfile.mkdtemp()
        try:
            os.makedirs(os.path.join(root, "tools"))
            with open(os.path.join(root, pf.KNOWN_FAILURES), "w") as f:
                f.write("# a comment\nmod-re-card letters off by one\n\nmod-re-x\n")
            self.assertEqual(pf.read_known_failures(root), {"mod-re-card": "letters off by one", "mod-re-x": ""})
        finally:
            shutil.rmtree(root)


@unittest.skipUnless(shutil.which("git"), "needs git")
class Branches(unittest.TestCase):
    def test_commit_missing_from_split(self):
        root = tempfile.mkdtemp()
        try:
            git = lambda *a: subprocess.check_call(["git", "-c", "user.name=t", "-c", "user.email=t@t", *a], cwd=root,
                                                   stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
            git("init", "-q", "-b", "feat")
            git("commit", "-q", "--allow-empty", "-m", "one")
            git("branch", "split")
            self.assertEqual(pf.missing_commits(root, "feat", "split"), 0)
            git("commit", "-q", "--allow-empty", "-m", "two")
            self.assertEqual(pf.missing_commits(root, "feat", "split"), 1)
            ok, refs = pf.check_branches(root, "", "feat", "split", fetch=False)
            self.assertFalse(ok)
            self.assertEqual(refs, ["feat", "split"])
        finally:
            shutil.rmtree(root)


if __name__ == "__main__":
    unittest.main()
