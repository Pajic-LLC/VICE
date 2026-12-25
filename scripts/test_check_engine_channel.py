import base64
import copy
import json
from pathlib import Path
import unittest
from unittest.mock import patch

from check_engine_channel import (
    ENGINE, ENGINE_JOBS, ENGINE_URL, ENGINE_WORKFLOW, Invalid, audit, check_channel,
    check_engine, check_prior_git_state, check_registry, check_registry_transition, check_transition, lock_revision, parse_json, semantic_version,
    KNOWN_CONSUMER_JOBS,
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


def locked(sha, url=ENGINE_URL, **fields):
    content = json.dumps({"version": 1, "repository": url, "revision": sha, **fields}).encode()
    return {"encoding": "base64", "content": base64.b64encode(content).decode()}


def versioned(channel, engine_version):
    return {**channel, "version": 2, "engine_version": engine_version}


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


    def test_known_job_floors_and_private_unknown_fail_closed(self):
        h = REGISTRY["consumers"][0]
        c = dict(repository="Pajic-LLC/CRASHOUT",branch="main",lock_path="vice.lock.json",workflow=".github/workflows/ci.yml")
        current = {**REGISTRY,"version":2,"consumers":[{**row,"required_jobs":sorted(KNOWN_CONSUMER_JOBS[row["repository"].lower()])} for row in [h,c]]}
        known = check_registry(current)
        self.assertEqual(set(known[c["repository"]]["required_jobs"]),KNOWN_CONSUMER_JOBS[c["repository"].lower()])
        previous = {**REGISTRY,"consumers":[h,c]}
        check_registry_transition(previous,current)
        for invalid in ([],["macOS ARM64"],["macOS ARM64","macOS ARM64"],[" x"],["a\nb"]):
            candidate = copy.deepcopy(current)
            candidate["consumers"][1]["required_jobs"] = invalid
            with self.subTest(invalid=invalid), self.assertRaises(Invalid):
                check_registry(candidate)
        with self.assertRaisesRegex(Invalid,"disappear"):
            check_registry_transition(current,{**current,"consumers":current["consumers"][:1]})
        with self.assertRaisesRegex(Invalid,"downgraded"):
            check_registry_transition(current,previous)
        for field,value in (("branch","other"),("workflow",".github/workflows/fake.yml")):
            moved = copy.deepcopy(current)
            moved["consumers"][0][field] = value
            with self.subTest(field=field), self.assertRaisesRegex(Invalid,"cannot silently change"):
                check_registry_transition(current,moved)
        private = {**h,"repository":"Pajic-LLC/PrivateTest"}
        with self.assertRaisesRegex(Invalid,"no known job contract"):
            check_registry({**REGISTRY,"consumers":[private]})
        v2 = {**REGISTRY,"version":2,"consumers":[{**private,"required_jobs":["Native check"]}]}
        self.assertEqual(check_registry(v2)[private["repository"]]["required_jobs"],["Native check"])
        stronger = copy.deepcopy(v2)
        stronger["consumers"][0]["required_jobs"].append("Independent smoke")
        with self.assertRaisesRegex(Invalid,"weakened"):
            check_registry_transition(stronger,v2)


class VersionTests(unittest.TestCase):
    def test_stable_semver_is_numeric_and_canonical(self):
        self.assertGreater(semantic_version("0.10.0"), semantic_version("0.9.99"))
        self.assertGreater(semantic_version("1.0.0"), semantic_version("0.999.4"))
        for value in ("v1.2.3", "1.02.3", "1.0", "1.2.3-alpha", "1.2.3+build", "１.2.3",
                      "1.2.3 ", "-1.2.3", "1.2.3.4", 1, True, None):
            with self.subTest(value=value), self.assertRaises(Invalid):
                semantic_version(value)

    def test_exact_channel_schema_with_version_once_published(self):
        consumers = check_registry(REGISTRY)
        self.assertIsNone(check_channel(versioned(EMPTY, None), consumers))
        self.assertEqual(check_channel(versioned(PUBLISHED, "0.1.0"), consumers), ENGINE_SHA)
        for document in (versioned(EMPTY, "0.1.0"), versioned(PUBLISHED, None),
                         {**EMPTY, "engine_version": None}, {**EMPTY, "version": 2},
                         {**versioned(PUBLISHED, "0.1.0"), "consumers": {}},
                         {**versioned(PUBLISHED, "0.1.0"), "version": True}):
            with self.subTest(document=document), self.assertRaises(Invalid):
                check_channel(document, consumers)

    def test_first_publication_and_grandfathered_input(self):
        check_transition(EMPTY, versioned(EMPTY, None), lambda *_: self.fail("no ancestry yet"))
        check_transition(versioned(EMPTY, None), versioned(PUBLISHED, "0.1.0"),
                         lambda *_: self.fail("no ancestry yet"))
        check_transition(PUBLISHED, versioned(PUBLISHED, "0.1.0"), lambda *_: self.fail("unchanged"))

    def test_requires_monotonic_semver_and_actual_descendant(self):
        before = versioned(PUBLISHED, "0.9.12")
        advanced = {**versioned(PUBLISHED, "0.10.0"), "revision": OLD_SHA}
        check_transition(before, advanced, lambda older, newer: (older, newer) == (ENGINE_SHA, OLD_SHA))
        check_transition(before, {**before, "engine_run_id": 999}, lambda *_: self.fail("unchanged"))
        for document, ancestor, expected in (
            (advanced, False, "descend"),
            ({**advanced, "engine_version": "0.9.12"}, True, "greater"),
            ({**advanced, "engine_version": "0.9.11"}, True, "greater"),
            ({**advanced, "revision": ENGINE_SHA}, True, "retain"),
            (versioned(EMPTY, None), True, "unpublished"),
            (PUBLISHED, True, "downgraded"),
        ):
            with self.subTest(document=document), self.assertRaisesRegex(Invalid, expected):
                check_transition(before, document, lambda *_: ancestor)

    @patch("check_engine_channel.subprocess.run")
    def test_prior_must_be_exact_git_commit_and_available(self, run):
        with self.assertRaisesRegex(Invalid, "full lowercase"):
            check_prior_git_state(Path("."), "main", versioned(EMPTY, None))
        with self.assertRaisesRegex(Invalid, "unavailable"):
            check_prior_git_state(Path("."), "0" * 40, versioned(EMPTY, None))
        run.assert_not_called()
        run.return_value.returncode = 128
        with self.assertRaisesRegex(Invalid, "consumers.json is unavailable"):
            check_prior_git_state(Path("."), OLD_SHA, versioned(EMPTY, None))


class EvidenceTests(unittest.TestCase):
    def setUp(self):
        self.consumers = check_registry(REGISTRY)
        self.evidence = PUBLISHED["consumers"]
        self.candidate = f"repos/{REPO}/contents/vice.lock.json?ref={CONSUMER_SHA}"
        self.live = f"repos/{REPO}/contents/vice.lock.json?ref=main"
        self.run = f"repos/{REPO}/actions/runs/5678"
        self.jobs = f"{self.run}/jobs?filter=latest&per_page=100"
        self.responses = {
            self.jobs: {"total_count": len(self.consumers[REPO]["required_jobs"]), "jobs": [{"name": name, "status": "completed", "conclusion": "success"}
                                 for name in self.consumers[REPO]["required_jobs"]]},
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

    def test_versioned_evidence_and_live_lock_require_exact_tuple(self):
        expect = "0.2.0"
        self.responses[self.candidate] = locked(ENGINE_SHA, engine_version=expect)
        self.responses[self.live] = locked(ENGINE_SHA, engine_version=expect)
        self.assertEqual(audit(self.responses.__getitem__, ENGINE_SHA, self.consumers, self.evidence, expect), [])
        self.responses[self.candidate] = locked(ENGINE_SHA, engine_version="0.3.0")
        self.responses[self.live] = locked(ENGINE_SHA)
        errors = audit(self.responses.__getitem__, ENGINE_SHA, self.consumers, self.evidence, expect)
        self.assertEqual(len(errors), 2)
        self.assertIn("tested lock has engine_version 0.3.0", errors[0])
        self.assertIn("current pin not aligned", errors[1])
        self.assertEqual(audit(self.responses.__getitem__, ENGINE_SHA, self.consumers, self.evidence), [])
        self.responses[self.candidate] = locked(OLD_SHA, engine_version=expect)
        self.responses[self.live] = locked(ENGINE_SHA, engine_version=None)
        errors = audit(self.responses.__getitem__, ENGINE_SHA, self.consumers, self.evidence, expect)
        self.assertIn("did not pin", errors[0])
        self.assertIn("without leading zeros", errors[1])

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

    def test_consumer_needs_each_actual_completed_latest_job(self):
        green = copy.deepcopy(self.responses[self.jobs])
        selected = green["jobs"][0]
        for scenario in (
            green["jobs"][1:],
            [{**selected,"conclusion":"skipped"},*green["jobs"][1:]],
            [{**selected,"conclusion":"cancelled"},*green["jobs"][1:]],
            [{**selected,"status":"queued"},*green["jobs"][1:]],
            [{**selected,"conclusion":"failure"},*green["jobs"][1:]],
            [selected,{**selected,"conclusion":"failure"},*green["jobs"][1:]],
        ):
            with self.subTest(scenario=scenario):
                self.responses[self.jobs] = {"total_count":len(scenario),"jobs":scenario}
                problems = audit(self.responses.__getitem__, ENGINE_SHA, self.consumers, self.evidence)
                self.assertIn("missing successful jobs",problems[0])
        self.responses[self.jobs] = green
        self.assertEqual(audit(self.responses.__getitem__, ENGINE_SHA, self.consumers, self.evidence),[])
        for bad_count in (None, True, len(green["jobs"])+1, len(green["jobs"])-1):
            self.responses[self.jobs] = {**green,"total_count":bad_count}
            self.assertIn("truncated latest job records",
                          audit(self.responses.__getitem__,ENGINE_SHA,self.consumers,self.evidence)[0])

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
            jobs: {"total_count":len(ENGINE_JOBS),"jobs": [{"name": job, "status": "completed", "conclusion": "success"} for job in sorted(ENGINE_JOBS)]},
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
