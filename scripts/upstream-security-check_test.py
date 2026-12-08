import contextlib, importlib.util, io, re, sys, tempfile, unittest, urllib.parse
from pathlib import Path

spec = importlib.util.spec_from_file_location("upstream_security_check",
                                              Path(__file__).resolve().parent / "upstream-security-check.py")
usc = importlib.util.module_from_spec(spec)
spec.loader.exec_module(usc)

BASE, HEAD = "158.0.8127.88", "158.0.8127.107"
PATCHED = {"chrome/a.cc": ["10-a.patch"], "third_party/b c.json5": ["20-b.patch"], "chrome/quiet.cc": ["30-q.patch"]}


def commit(sha, message):
    return {"sha": sha, "commit": {"message": message}}


class FakeApi:
    """Serves canned compare pages and commits?path listings; records every call."""

    def __init__(self, range_commits, by_path, compare_page=100):
        self.range, self.by_path, self.compare_page, self.calls = range_commits, by_path, compare_page, []

    def __call__(self, path):
        self.calls.append(path)
        m = re.match(r"^repos/chromium/chromium/compare/%s\.\.\.%s\?per_page=100&page=(\d+)$"
                     % (re.escape(BASE), re.escape(HEAD)), path)
        if m:
            page = int(m.group(1))
            return {"status": "diverged", "total_commits": len(self.range),
                    "commits": self.range[(page - 1) * self.compare_page:page * self.compare_page]}
        m = re.match(r"^repos/chromium/chromium/commits\?sha=%s&path=([^&]+)&per_page=100&page=(\d+)$"
                     % re.escape(HEAD), path)
        if m:
            p, page = urllib.parse.unquote(m.group(1)), int(m.group(2))
            return self.by_path.get(p, [])[(page - 1) * 100:page * 100]
        raise AssertionError("unexpected API call: " + path)


class UpstreamSecurityCheck(unittest.TestCase):
    def setUp(self):
        # 250 commits in the range (3 compare pages), oldest first as the compare API returns them.
        self.range = [commit("r%03d" % i, "Roll something %d" % i) for i in range(250)]
        self.range[10] = commit("r010", "[M158] Fix use-after-free in Foo\n\nBug: 1")
        self.range[20] = commit("r020", "[M158] Rename a variable")
        self.range[30] = commit("r030", "[M158] Tweak b\n")
        old = [commit("old%03d" % i, "Old trunk change %d" % i) for i in range(150)]
        self.by_path = {
            # Newest first, as GitHub lists a path's history: the range's commits, then older trunk ones.
            "chrome/a.cc": [self.range[20], self.range[10], old[0], old[1]],
            # A full page of in-range commits, then a mixed page, then one that must never be requested.
            "third_party/b c.json5": [self.range[i] for i in range(249, 149, -1)] + [self.range[30]] + old,
            "chrome/quiet.cc": old[:100],
        }
        self.fake = FakeApi(self.range, self.by_path)
        self.orig_api, self.orig_files = usc.api, usc.patched_files
        usc.api = self.fake
        usc.patched_files = lambda: PATCHED

    def tearDown(self):
        usc.api, usc.patched_files = self.orig_api, self.orig_files

    def commits(self):
        return usc.upstream_commits(BASE, HEAD, PATCHED)

    def test_range_commits_carry_the_patched_files_they_touch(self):
        out = self.commits()
        self.assertEqual([c["sha"] for c in out], [c["sha"] for c in self.range])  # all of them, oldest first
        files = {c["sha"]: c["files"] for c in out}
        self.assertEqual(files["r010"], ["chrome/a.cc"])
        self.assertEqual(files["r020"], ["chrome/a.cc"])
        self.assertEqual(files["r030"], ["third_party/b c.json5"])
        self.assertEqual(files["r200"], ["third_party/b c.json5"])
        self.assertEqual(files["r005"], [])
        self.assertEqual(out[10]["message"], "[M158] Fix use-after-free in Foo\n\nBug: 1")

    def test_commits_outside_the_range_are_ignored(self):
        shas = {c["sha"] for c in self.commits()}
        self.assertFalse(any(s.startswith("old") for s in shas))

    def test_path_paging_stops_at_a_page_with_older_commits(self):
        self.commits()
        paths = [c for c in self.fake.calls if "/commits?" in c]
        quoted = urllib.parse.quote("third_party/b c.json5")
        self.assertIn("path=third_party/b%20c.json5&", " ".join(paths))
        for p, pages in (("chrome/a.cc", 1), (quoted, 2), ("chrome/quiet.cc", 1)):
            self.assertEqual(sum(1 for c in paths if "path=%s&" % p in c), pages, p)

    def test_path_paging_stops_at_a_short_page(self):
        self.by_path["chrome/a.cc"] = [self.range[20], self.range[10]]  # all in range, but not full
        self.commits()
        self.assertEqual(sum(1 for c in self.fake.calls if "path=chrome/a.cc&" in c), 1)

    def test_calls_are_per_compare_page_and_per_file_not_per_commit(self):
        self.commits()
        compare = [c for c in self.fake.calls if "/compare/" in c]
        per_path = [c for c in self.fake.calls if "/commits?" in c]
        self.assertEqual(len(compare), 3)
        self.assertGreaterEqual(len(per_path), len(PATCHED))
        self.assertEqual(len(self.fake.calls), len(compare) + len(per_path))
        self.assertFalse(any(re.search(r"/commits/[^?]", c) for c in self.fake.calls))
        self.assertLess(len(self.fake.calls), len(self.range))

    def test_report(self):
        with tempfile.TemporaryDirectory() as tmp:
            report = Path(tmp) / "security.md"
            argv = sys.argv
            sys.argv = ["upstream-security-check.py", "--from", BASE + "-1.1", "--to", HEAD, "--report", str(report)]
            try:
                with contextlib.redirect_stdout(io.StringIO()):
                    usc.main()
            finally:
                sys.argv = argv
            text = report.read_text(encoding="utf-8")
        self.assertIn("### Upstream commits in files our patches edit (%s → %s)" % (BASE, HEAD), text)
        self.assertIn("250 upstream commits, 3 files edited by our patches; 2 of those files changed upstream, "
                      "1 commit(s) marked as possibly security-related.", text)
        self.assertIn("- `chrome/a.cc` (ours: `10-a.patch`)", text)
        self.assertIn("[`r010`](https://github.com/chromium/chromium/commit/r010) [M158] Fix use-after-free in Foo "
                      "**[review: security?]**", text)
        self.assertIn("[`r020`](https://github.com/chromium/chromium/commit/r020) [M158] Rename a variable\n", text)
        self.assertNotIn("/commit/old", text)
        self.assertNotIn("chrome/quiet.cc", text)


if __name__ == "__main__":
    unittest.main()
