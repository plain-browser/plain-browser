import importlib.util, unittest
from pathlib import Path

spec = importlib.util.spec_from_file_location("check_patches", Path(__file__).resolve().parent / "check-patches.py")
cp = importlib.util.module_from_spec(spec)
spec.loader.exec_module(cp)

OLD, NEW = "159.0.8154.58-1.1", "159.0.8154.107-1.1"
BUILD_PY = "".join(f"line {i}\n" for i in range(20))


def fake(files):
    """fetch(tag, path) over a dict {(tag, path): text}; a missing key is a missing file."""
    calls = []

    def fetch(tag, path):
        calls.append((tag, path))
        return files.get((tag, path))
    fetch.calls = calls
    return fetch


def same(overrides=None):
    files = {(t, p): f"{p} content\n" for t in (OLD, NEW) for p in cp.UPSTREAM_BUILD_FILES}
    files.update(overrides or {})
    return files


class BuildFilesSection(unittest.TestCase):
    def test_unchanged(self):
        fetch = fake(same())
        self.assertEqual(cp.build_files_section(OLD, NEW, fetch), [
            f"Upstream build files (build.py, flags.windows.gn, .github/actions/prepare/action.yml): unchanged since {OLD}."])
        self.assertEqual(len(fetch.calls), 2 * len(cp.UPSTREAM_BUILD_FILES))

    def test_changed_file(self):
        new = BUILD_PY.replace("line 10\n", "")
        out = cp.build_files_section(OLD, NEW, fake(same({(OLD, "build.py"): BUILD_PY, (NEW, "build.py"): new})))
        self.assertEqual(out[0], f"### Upstream build files changed since {OLD}")
        text = "\n".join(out)
        for name in ("scripts/ci/prepare-tree.ps1", "scripts/ci/build-stage.ps1", "scripts/ci/install-tools.ps1"):
            self.assertIn(name, text)
        self.assertIn("```diff", out)
        self.assertIn(f"--- {OLD}/build.py", out)
        self.assertIn(f"+++ {NEW}/build.py", out)
        self.assertIn("-line 10", out)
        self.assertIn(" line 7", out)  # 3 lines of context
        self.assertNotIn(" line 6", out)
        self.assertNotIn("flags.windows.gn", text.split("\n", 3)[3])  # unchanged files get no block
        self.assertNotIn("(cut)", text)

    def test_missing_file(self):
        files = same()
        del files[(NEW, "flags.windows.gn")]
        out = cp.build_files_section(OLD, NEW, fake(files))
        self.assertEqual(out[0], f"### Upstream build files changed since {OLD}")
        self.assertIn(f"`flags.windows.gn`: not present at {NEW}.", out)
        self.assertNotIn("```diff", out)

    def test_long_diff_is_cut(self):
        old = "".join(f"old {i}\n" for i in range(300))
        new = "".join(f"new {i}\n" for i in range(300))
        out = cp.build_files_section(OLD, NEW, fake(same({(OLD, "build.py"): old, (NEW, "build.py"): new})))
        start, end = out.index("```diff"), out.index("```", out.index("```diff") + 1)
        self.assertEqual(end - start - 1, cp.BUILD_FILES_MAX_DIFF_LINES)
        self.assertTrue(any(l.startswith("(cut)") for l in out[end:]))


if __name__ == "__main__":
    unittest.main()
