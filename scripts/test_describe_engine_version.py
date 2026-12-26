"""Neutral source-identity tests using synthetic local Git repositories."""

from contextlib import redirect_stderr, redirect_stdout
import io
from pathlib import Path
import subprocess
import tempfile
import unittest

import describe_engine_version as version


class IdentityTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.repo = Path(self.temp.name)
        self.git("init", "-q")
        self.git("config", "user.name", "VICE fixture")
        self.git("config", "user.email", "fixture@example.invalid")
        (self.repo / "release").mkdir()
        (self.repo / "CMakeLists.txt").write_text("project(\n  VICE\n  VERSION 0.1.0\n)\n")
        self.release = self.repo / "release/validated-engine.json"
        self.release.write_text('{"version":2,"engine_version":null,"revision":null}\n')
        self.commit()
        self.head = self.git("rev-parse", "HEAD")
        self.git("update-ref", "refs/remotes/origin/main", self.head)

    def git(self, *args):
        return subprocess.check_output(["git", *args], cwd=self.repo, text=True).strip()

    def commit(self):
        self.git("add", ".")
        self.git("commit", "-qm", "fixture")

    def check_main(self):
        with redirect_stdout(io.StringIO()), redirect_stderr(io.StringIO()):
            return version.main(["--require-main", "--json"], cwd=self.repo)

    def test_exact_main_and_unpublished(self):
        row = version.describe(self.repo)
        self.assertEqual(row["revision"], self.head)
        self.assertEqual(row["development_version"], "0.1.0-dev+g" + self.head[:12])
        self.assertEqual(row["relation_to_fetched_origin_main"], "matches_fetched")
        self.assertIsNone(row["recorded_validated_release"]["engine_version"])
        self.assertEqual(self.check_main(), 0)

    def test_dirty_and_committed_version(self):
        (self.repo / "CMakeLists.txt").write_text("project(VICE VERSION 9.9.9)")
        row = version.describe(self.repo)
        self.assertEqual(row["development_version"], "0.1.0-dev+g" + self.head[:12] + ".dirty")
        self.assertEqual(self.check_main(), 1)

    def test_ahead_and_behind(self):
        (self.repo / "extra").write_text("fixture")
        self.commit()
        newest = self.git("rev-parse", "HEAD")
        self.assertEqual(version.describe(self.repo)["relation_to_fetched_origin_main"], "ahead")
        self.assertEqual(self.check_main(), 1)
        self.git("update-ref", "refs/remotes/origin/main", newest)
        self.git("checkout", "--detach", self.head)
        self.assertEqual(version.describe(self.repo)["relation_to_fetched_origin_main"], "behind")
        self.assertEqual(self.check_main(), 1)

    def test_detached_exact_and_no_fetched_ref(self):
        self.git("checkout", "--detach", self.head)
        self.assertIsNone(version.describe(self.repo)["branch"])
        self.assertEqual(self.check_main(), 0)
        self.git("update-ref", "-d", "refs/remotes/origin/main")
        self.assertEqual(version.describe(self.repo)["relation_to_fetched_origin_main"], "unknown")
        self.assertEqual(self.check_main(), 1)

    def test_recorded_release_separate(self):
        self.release.write_text('{"version":2,"engine_version":"0.1.0","revision":"' + self.head + '"}')
        self.commit()
        row = version.describe(self.repo)
        self.assertEqual(row["recorded_validated_release"]["revision"], self.head)
        self.assertNotEqual(row["revision"], self.head)
        self.assertIn("-dev+", row["development_version"])

    def test_invalid_or_duplicate_release(self):
        self.release.write_text('{"version":2,"version":2,"engine_version":null,"revision":null}')
        self.commit()
        self.assertEqual(self.check_main(), 2)
        self.release.write_text('{"version":2,"engine_version":"0.1.0","revision":null}')
        self.commit()
        self.assertEqual(self.check_main(), 2)


if __name__ == "__main__":
    unittest.main()
