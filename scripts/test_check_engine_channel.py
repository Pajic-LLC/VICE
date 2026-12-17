import base64
import copy
import json
from pathlib import Path
import unittest
from unittest.mock import patch

from check_engine_channel import (
    ENGINE, ENGINE_JOBS, ENGINE_URL, ENGINE_WORKFLOW, Invalid, audit, check_channel,
    check_engine, check_registry, lock_revision, parse_json,
)


ENGINE_SHA = "a" * 40
CONSUMER_SHA = "b" * 40
OLD_SHA = "c" * 40
REPO = "leonpajicc/ProjectHialeah"
REGISTRY = {
    "version": 1, "repository": ENGINE,
    "consumers": [{
        "repository": REPO, "branch": "main", "lock_path": "vice.lock.json",
        "workflow": ".github/workflows/foundation.yml",
    }],
}
PUBLISHED = {
    "version": 1, "revision": ENGINE_SHA, "engine_run_id": 1234,
    "consumers": {REPO: {"revision": CONSUMER_SHA, "run_id": 5678}},
}
EMPTY = {"version": 1, "revision": None, "engine_run_id": None, "consumers": {}}


def run_record(run_id, sha, path, result="success"):
    return {"id": run_id, "head_sha": sha, "path": path, "status": "completed", "conclusion": result}


def locked(sha, url=ENGINE_URL):
    content = json.dumps({"version": 1, "repository": url, "revision": sha}).encode()
    return {"encoding": "base64", "content": base64.b64encode(content).decode()}


class RegistryTests(unittest.TestCase):
    def test_published_or_unpublished(self):
        consumers = check_registry(REGISTRY)
        self.assertEqual(check_channel(PUBLISHED, consumers), ENGINE_SHA)
        self.assertIsNone(check_channel(EMPTY, consumers))

    def test_manifest_requires_immutable_sha_exact_receipts_and_valid_run(self):
        for field, invalid in (
            ("revision", "main"), ("revision", "a" * 7), ("revision", "A" * 40),
            ("revision", None), ("engine_run_id", True), ("engine_run_id", 0), ("consumers", {}),
        ):
            with self.subTest(field=field, value=invalid), self.assertRaises(Invalid):
                check_channel({**PUBLISHED, field: invalid}, check_registry(REGISTRY))

    def test_registry_forbids_unsupported_origins_paths_and_duplicate_consumers(self):
        for field, invalid in (
            ("repository", "someone/repo"), ("repository", "Pajic-LLC/VICE"),
            ("repository", "leonpajicc/../../"), ("repository", "-X"),
            ("branch", "../../topic"), ("branch", "main?field=1"), ("lock_path", "/another.json"),
            ("workflow", ".github/workflows/../../README.yml"), ("workflow", "scripts/task.yml"),
        ):
            with self.subTest(field=field, value=invalid), self.assertRaises(Invalid):
                check_registry({**REGISTRY, "consumers": [{**REGISTRY["consumers"][0], field: invalid}]})
        duplicate = copy.deepcopy(REGISTRY["consumers"][0])
        duplicate["repository"] = duplicate["repository"].lower()
        with self.assertRaisesRegex(Invalid, "duplicate"):
            check_registry({**REGISTRY, "consumers": [REGISTRY["consumers"][0], duplicate]})

    def test_duplicate_json_rejected(self):
        with self.assertRaises(Invalid):
            parse_json('{"revision": "a", "revision": "b"}')


class EvidenceTests(unittest.TestCase):
    def setUp(self):
        self.consumers = check_registry(REGISTRY)
        self.evidence = PUBLISHED["consumers"]
        self.candidate = f"repos/{REPO}/contents/vice.lock.json?ref={CONSUMER_SHA}"
        self.live = f"repos/{REPO}/contents/vice.lock.json?ref=main"
        self.run = f"repos/{REPO}/actions/runs/5678"
        self.responses = {
            self.candidate: locked(ENGINE_SHA), self.live: locked(ENGINE_SHA),
            self.run: run_record(5678, CONSUMER_SHA, self.consumers[REPO]["workflow"]),
        }

    def test_audit_checks_both_candidate_and_live(self):
        self.assertEqual(audit(self.responses.__getitem__, ENGINE_SHA, self.consumers, self.evidence), [])
        self.responses[self.live] = locked(OLD_SHA)
        self.responses[self.candidate] = locked(OLD_SHA)
        errors = audit(self.responses.__getitem__, ENGINE_SHA, self.consumers, self.evidence)
        self.assertEqual(len(errors), 2)
        self.assertIn("tested commit did not pin", errors[0])
        self.assertIn("current pin not aligned", errors[1])

    def test_audit_does_not_hide_read_permission_failures(self):
        del self.responses[self.live]
        def get(path):
            if path not in self.responses:
                raise Invalid("check existing GitHub read access")
            return self.responses[path]
        errors = audit(get, ENGINE_SHA, self.consumers, self.evidence)
        self.assertIn("check existing GitHub read access", errors[0])

    def test_run_requires_exact_commit_workflow_and_success(self):
        for field, invalid in (("head_sha", OLD_SHA), ("path", ENGINE_WORKFLOW), ("conclusion", "skipped")):
            with self.subTest(field=field):
                original = self.responses[self.run]
                self.responses[self.run] = {**original, field: invalid}
                errors = audit(self.responses.__getitem__, ENGINE_SHA, self.consumers, self.evidence)
                self.assertEqual(len(errors), 1)
                self.assertIn("invalid candidate evidence", errors[0])
                self.responses[self.run] = original

    def test_lock_rejects_fork_and_branch_alias(self):
        for data in (locked(ENGINE_SHA, "https://github.com/fork/VICE.git"), locked("main")):
            self.responses[self.live] = data
            with self.assertRaises(Invalid):
                lock_revision(self.responses.__getitem__, self.consumers[REPO], "main")

    @patch("check_engine_channel.subprocess.run")
    def test_engine_requires_main_ancestry_and_green_platform_jobs(self, process):
        process.return_value.returncode = 0
        path = f"repos/{ENGINE}/actions/runs/1234"
        jobs = f"{path}/jobs?filter=latest&per_page=100"
        responses = {
            path: run_record(1234, ENGINE_SHA, ENGINE_WORKFLOW),
            jobs: {"jobs": [{"name": job, "conclusion": "success"} for job in sorted(ENGINE_JOBS)]},
        }
        check_engine(Path("."), PUBLISHED, responses.__getitem__)
        responses[jobs]["jobs"][0]["conclusion"] = "skipped"
        with self.assertRaisesRegex(Invalid, "missing successful jobs"):
            check_engine(Path("."), PUBLISHED, responses.__getitem__)
        process.return_value.returncode = 1
        with self.assertRaisesRegex(Invalid, "not reachable"):
            check_engine(Path("."), PUBLISHED, responses.__getitem__)


if __name__ == "__main__":
    unittest.main()
