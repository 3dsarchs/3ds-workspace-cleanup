import hashlib
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import patch

from workspace_cleanup import compare, duplicate_report, snapshot

SCRIPT = Path(__file__).resolve().parents[1] / "workspace_cleanup.py"


class WorkspaceTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name).resolve() / "workspace"
        self.root.mkdir()

    def put(self, name, data):
        path = self.root / name
        path.parent.mkdir(exist_ok=True, parents=True)
        path.write_bytes(data)
        return path

    def test_delta_with_added_removed_resized_and_top_folders(self):
        self.put("outputs/a.bin", b"x")
        self.put("cache/old.bin", b"123")
        before = snapshot(self.root)
        self.put("outputs/a.bin", b"xxxx")
        self.put("outputs/b.bin", b"xx")
        (self.root / "cache/old.bin").unlink()
        result = compare(before, snapshot(self.root))
        self.assertEqual(result["net_logical_bytes"], 2)
        self.assertEqual(result["by_folder"], [
            {"path": "outputs", "delta_bytes": 5}, {"path": "cache", "delta_bytes": -3},
        ])
        self.assertEqual({r["status"] for r in result["changes"]}, {"added", "removed", "resized"})

    def test_timestamp_is_not_storage_growth(self):
        path = self.put("file", b"same")
        before = snapshot(self.root)
        info = path.stat()
        os.utime(path, ns=(info.st_atime_ns, info.st_mtime_ns + 2_000_000_000))
        change = compare(before, snapshot(self.root))["changes"][0]
        self.assertEqual((change["status"], change["delta_bytes"]), ("timestamp-changed", 0))

    def test_refuses_incomplete_or_different_scope(self):
        baseline = snapshot(self.root)
        with self.assertRaisesRegex(ValueError, "Incomplete"):
            compare(baseline, dict(baseline, complete=False))
        with self.assertRaisesRegex(ValueError, "different"):
            compare(baseline, dict(baseline, scope_id="mismatch"))

    def test_same_size_not_same_content(self):
        self.put("a.bin", b"ABCD")
        self.put("b.bin", b"WXYZ")
        self.assertFalse(duplicate_report(self.root, 1)["groups"])

    def test_protected_first_even_when_sorted_later(self):
        a = self.put("a/copy.bin", b"same")
        z = self.put("master/z.bin", b"same")
        r = duplicate_report(self.root, 1, ["master"])
        self.assertEqual(r["groups"][0]["keep_for_review"], ["master/z.bin"])
        self.assertEqual(r["groups"][0]["sha256"], hashlib.sha256(b"same").hexdigest())
        self.assertEqual(r["groups"][0]["candidates_for_review"], ["a/copy.bin"])
        self.assertEqual(r["potential_logical_bytes"], 4)
        self.assertEqual((a.read_bytes(), z.read_bytes()), (b"same", b"same"))

    def test_default_size_skips_small_files(self):
        self.put("x", b"a")
        self.put("y", b"a")
        self.assertFalse(duplicate_report(self.root)["groups"])

    def test_multiple_protected_never_count_as_candidates(self):
        for p in "abc":
            self.put(f"{p}/x.bin", b"same")
        g = duplicate_report(self.root, 1, ["a", "c"])["groups"][0]
        self.assertEqual(g["keep_for_review"], ["a/x.bin", "c/x.bin"])
        self.assertEqual(g["candidates_for_review"], ["b/x.bin"])

    def test_linked_paths_not_traversed(self):
        outside = self.root.parent / "elsewhere"
        outside.mkdir()
        (outside / "test.bin").write_bytes(b"outside")
        target = self.root / "pointer"
        try:
            target.symlink_to(outside, target_is_directory=True)
        except (OSError, NotImplementedError):
            self.skipTest("Symlink creation unavailable")
        s = snapshot(self.root)
        self.assertNotIn("pointer/test.bin", s["files"])
        self.assertEqual(s["skipped"][0]["path"], "pointer")
        with self.assertRaisesRegex(ValueError, "reparse point"):
            snapshot(target)

    def test_hardlinked_files_not_candidates(self):
        a = self.put("master.bin", b"same")
        try:
            os.link(a, self.root / "link.bin")
        except (OSError, NotImplementedError):
            self.skipTest("Hardlink creation unavailable")
        self.put("third.bin", b"same")
        r = duplicate_report(self.root, 1)
        self.assertEqual(r["hardlinks_or_unknown_identity"], ["link.bin", "master.bin"])
        self.assertFalse(r["groups"])

    def test_hash_error_does_not_report_false_duplicates(self):
        self.put("a", b"same")
        self.put("b", b"same")
        with patch("workspace_cleanup.stable_hash", side_effect=ValueError):
            r = duplicate_report(self.root, 1)
        self.assertFalse(r["complete"])
        self.assertFalse(r["groups"])

    def test_cli_rejects_absolute_protection(self):
        r = subprocess.run([sys.executable, SCRIPT, "duplicates", self.root, "--protect",
                            str(self.root)], capture_output=True)
        self.assertEqual(r.returncode, 2)

    def test_cli_output_uses_relative_paths_and_is_read_only(self):
        path = self.put("renders/01.bin", b"example")
        r = subprocess.run([sys.executable, SCRIPT, "snapshot", self.root], check=True,
                           text=True, capture_output=True)
        data = json.loads(r.stdout)
        self.assertNotIn(str(self.root), r.stdout)
        self.assertEqual(set(data["files"]), {"renders/01.bin"})
        self.assertEqual(path.read_bytes(), b"example")


if __name__ == "__main__":
    unittest.main()
