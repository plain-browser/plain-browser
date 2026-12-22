"""Dry run of scripts/ci/bump-release.py on a copy of the tree (checks.yml).

The pipeline runs bump-release.py when a new ungoogled-chromium-windows tag appears. It edits files by pattern; an
ordinary edit that moves one of those patterns makes it fail, and then no build starts until a person steps in. This
test runs the real script on a temporary copy of the files it touches, so such an edit fails here first.
No network; the repository itself is never written.
"""
import re, shutil, subprocess, sys, tempfile, unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent.parent
FILES = [
    "versions.toml",
    "CHANGELOG.md",
    "README.md",
    "docs/PRIVACY.md",
    "docs/PRIVACY.pl.md",
    "website/lib/site.ts",
    "src/plainbrowser/common/version.h",
    "src/plainbrowser/adblock/rs/Cargo.toml",
    "patches/30-adblock/0000-crate-config.patch",
    "scripts/sync-version.py",
    "scripts/ci/bump-release.py",
]
# The files bump-release.py must change, in the order it edits them (README.md is optional there).
EDITED = ["versions.toml", "src/plainbrowser/common/version.h", "website/lib/site.ts", "docs/PRIVACY.md",
          "docs/PRIVACY.pl.md", "CHANGELOG.md"]
COMMIT = "0123456789abcdef0123456789abcdef01234567"
DATE = "2027-01-01"


class BumpRelease(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory(prefix="bump-release-test-")
        self.addCleanup(tmp.cleanup)
        self.dir = Path(tmp.name)
        for rel in FILES:
            dst = self.dir / rel
            dst.parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(ROOT / rel, dst)
        self.before = {rel: self.read(rel) for rel in FILES}

    def read(self, rel):
        return (self.dir / rel).read_text(encoding="utf-8")

    def bump(self, tag, commit=COMMIT):
        return subprocess.run([sys.executable, "-I", str(self.dir / "scripts" / "ci" / "bump-release.py"),
                               "--ucw-tag", tag, "--ucw-commit", commit, "--date", DATE],
                              capture_output=True, text=True)

    def current(self):
        toml = self.read("versions.toml")
        tag = re.search(r'(?m)^ungoogled_chromium_windows\s*=\s*"([^"]+)"', toml)
        ver = re.search(r'(?ms)^\[product\].*?^version\s*=\s*"([^"]+)"', toml)
        self.assertTrue(tag and ver, "versions.toml: ungoogled_chromium_windows or [product] version not found")
        return tag.group(1), ver.group(1)

    def test_bump_on_current_tree(self):
        old_tag, old_ver = self.current()
        m = re.fullmatch(r"(\d+\.\d+\.\d+)\.(\d+)(-.+)", old_tag)
        self.assertTrue(m, "versions.toml: unexpected tag " + old_tag)
        new_chromium = f"{m.group(1)}.{int(m.group(2)) + 1}"
        new_tag = new_chromium + m.group(3)
        v = re.fullmatch(r"(\d+)\.(\d+)\.(\d+)-(alpha|beta)\.\d+", old_ver)
        self.assertTrue(v, "versions.toml: unexpected product version " + old_ver)
        new_ver = f"{v.group(1)}.{v.group(2)}.{int(v.group(3)) + 1}-{v.group(4)}.1"
        old_changelog = self.read("CHANGELOG.md")

        r = self.bump(new_tag)
        if r.returncode != 0:
            # The script edits the files in a fixed order; the first one still unchanged is where it stopped.
            stuck = next((rel for rel in EDITED if self.read(rel) == self.before[rel]), "unknown file")
            self.fail(f"bump-release.py failed (exit {r.returncode}) at {stuck}: {r.stderr.strip()}")
        self.assertEqual(r.stdout.strip().splitlines()[-1], new_ver, "bump-release.py: unexpected new version")

        toml = self.read("versions.toml")
        for want in (f'"{new_tag}"', f'"{COMMIT}"', f'"{new_ver}"'):
            self.assertIn(want, toml, "versions.toml")

        changelog = self.read("CHANGELOG.md")
        heading = f"## [{new_ver}] - {DATE} [Chromium {new_chromium}"
        lines = changelog.split("\n")
        at = next((i for i, l in enumerate(lines) if l.startswith(heading)), None)
        self.assertIsNotNone(at, "CHANGELOG.md: no entry " + heading)
        unreleased = lines.index("## [Unreleased]")
        prev = re.search(r"(?m)^## \[(?!Unreleased\])[^\]]+\]", old_changelog)
        self.assertIsNotNone(prev, "CHANGELOG.md: no previous entry")
        prev_at = lines.index(next(l for l in lines if l.startswith(prev.group(0))))
        self.assertLess(unreleased, at, "CHANGELOG.md: new entry not after ## [Unreleased]")
        self.assertLess(at, prev_at, "CHANGELOG.md: new entry not before " + prev.group(0))

        def check_line(rel, line):
            self.assertIn(new_ver, line, rel + ": new version missing")
            self.assertNotIn(old_ver, line, rel + ": old version still on the edited line")

        readme = self.read("README.md")
        self.assertIn(f"`{new_ver}`", readme, "README.md: new version missing")
        check_line("README.md", next(l for l in readme.split("\n") if f"`{new_ver}`" in l))
        site = self.read("website/lib/site.ts")
        check_line("website/lib/site.ts", next((l for l in site.split("\n") if f'"{new_ver}"' in l), ""))
        for rel in ("docs/PRIVACY.md", "docs/PRIVACY.pl.md"):
            check_line(rel, self.read(rel).split("\n")[5])
        self.assertIn(f'"{new_ver}"', self.read("src/plainbrowser/common/version.h"),
                      "src/plainbrowser/common/version.h: new version missing")

        s = subprocess.run([sys.executable, "-I", str(self.dir / "scripts" / "sync-version.py"), "--check"],
                           capture_output=True, text=True)
        self.assertEqual(s.returncode, 0, "sync-version.py --check: " + s.stderr.strip())

    def test_refuses_bad_input(self):
        old_tag, _ = self.current()
        for tag, commit in (("v1.2", COMMIT), (old_tag, "not-a-commit"), (old_tag, COMMIT[:39])):
            with self.subTest(tag=tag, commit=commit):
                r = self.bump(tag, commit)
                self.assertNotEqual(r.returncode, 0)
                self.assertEqual(self.read("versions.toml"), self.before["versions.toml"],
                                 "versions.toml changed on bad input")


if __name__ == "__main__":
    unittest.main()
