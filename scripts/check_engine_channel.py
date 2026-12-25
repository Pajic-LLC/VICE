#!/usr/bin/env python3
"""Validate the VICE channel and audit exact downstream pins without writing to GitHub."""

import argparse
import base64
import json
from pathlib import Path
import re
import subprocess
import sys
from urllib.parse import quote, urlencode
from urllib.request import Request, urlopen

ENGINE = "Pajic-LLC/VICE"
ENGINE_URL = f"https://github.com/{ENGINE}.git"
OWNER_ALLOWLIST = {"pajic-llc", "leonpajicc"}
ENGINE_WORKFLOW = ".github/workflows/ci.yml"
ENGINE_JOBS = {"macOS ARM64", "Windows x64", "Rendering reference fixtures and metrics"}
# Mandatory job floors also make historical schema-1 public registries auditable.
KNOWN_CONSUMER_JOBS = {
    "pajic-llc/crashout": {"Verify engine is on VICE main", "presentation-contract",
                          "macOS ARM64", "Windows x64"},
    "leonpajicc/projecthialeah": {"metadata", "native-fixture (macos-15, ARM64)",
                                "native-fixture (windows-2025, X64)"},
}


class Invalid(ValueError):
    """Invalid or unverifiable evidence."""


def require(condition, message):
    if not condition:
        raise Invalid(message)


def object_pairs(pairs):
    result = {}
    for key, value in pairs:
        require(key not in result, f"duplicate JSON key: {key}")
        result[key] = value
    return result


def parse_json(text):
    return json.loads(text, object_pairs_hook=object_pairs)


def read_json(path):
    return parse_json(path.read_text(encoding="utf-8"))


def schema(data, fields, label):
    require(isinstance(data, dict) and set(data) == set(fields.split()), f"invalid {label} fields")


def revision(value):
    require(isinstance(value, str) and re.fullmatch(r"[a-f0-9]{40}", value), "expected a full lowercase commit SHA")
    return value


def semantic_version(value):
    require(isinstance(value, str) and len(value) <= 80 and
            re.fullmatch(r"(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)", value),
            "expected stable engine_version MAJOR.MINOR.PATCH without leading zeros")
    return tuple(int(part) for part in value.split("."))


def run_id(value):
    require(type(value) is int and value > 0, "expected a positive GitHub Actions run ID")
    return value


def check_registry(data):
    schema(data, "version repository consumers", "consumer registry")
    require(type(data["version"]) is int and data["version"] in {1, 2} and data["repository"] == ENGINE,
            "unsupported VICE consumer registry")
    require(isinstance(data["consumers"], list), "expected a consumer list")
    consumers = {}
    for item in data["consumers"]:
        versioned = data["version"] == 2
        schema(item, "repository branch lock_path workflow" + (" required_jobs" if versioned else ""), "consumer")
        repo, branch, workflow = item["repository"], item["branch"], item["workflow"]
        require(isinstance(repo, str) and re.fullmatch(r"[A-Za-z0-9-]+/[A-Za-z0-9][A-Za-z0-9_.-]*", repo)
                and repo.lower().split("/")[0] in OWNER_ALLOWLIST and repo.lower() != ENGINE.lower(), "repository not allowed")
        require(isinstance(branch, str) and re.fullmatch(r"[A-Za-z0-9][A-Za-z0-9_/-]*", branch)
                and "//" not in branch and not branch.endswith("/"), "unsupported consumer branch")
        require(item["lock_path"] == "vice.lock.json", "unsupported consumer lock path")
        require(isinstance(workflow, str) and re.fullmatch(r"\.github/workflows/[A-Za-z0-9_.-]+\.ya?ml", workflow),
                "unsupported consumer workflow path")
        require(repo.lower() not in {key.lower() for key in consumers}, "duplicate consumer repository")
        floor = KNOWN_CONSUMER_JOBS.get(repo.lower(), set())
        if versioned:
            names = item["required_jobs"]
            require(isinstance(names, list) and bool(names), f"{repo}: required native jobs must be declared")
            require(all(isinstance(name, str) and 1 <= len(name) <= 200
                        and name == name.strip() and all(ord(c) >= 32 and ord(c) != 127 for c in name)
                        for name in names), f"{repo}: invalid required job name")
            require(len(set(names)) == len(names), f"{repo}: duplicate required job")
            required = set(names)
            require(floor <= required, f"{repo}: mandatory native jobs cannot be removed")
        else:
            require(bool(floor), f"{repo}: historical registry has no known job contract; use schema 2 with required_jobs")
            required = floor
        consumers[repo] = {**item, "required_jobs": sorted(required)}
    return consumers


def check_registry_transition(previous_data, current_data):
    previous = check_registry(previous_data)
    current = check_registry(current_data)
    require(current_data["version"] >= previous_data["version"], "consumer registry schema cannot be downgraded")
    current_by_lower = {name.lower(): item for name, item in current.items()}
    for name, item in previous.items():
        require(name.lower() in current_by_lower,
                f"{name}: registered consumer cannot silently disappear from release evidence")
        new = current_by_lower[name.lower()]
        require(all(item[scope] == new[scope] for scope in ("branch", "lock_path", "workflow")),
                f"{name}: existing registry branch, lock path and workflow cannot silently change")
        require(set(item["required_jobs"]) <= set(new["required_jobs"]),
                f"{name}: registered required jobs cannot be weakened")
    # Once the public versioned registry exists, both maintained targets are mandatory.
    if current_data["version"] == 2 and set(KNOWN_CONSUMER_JOBS) & set(current_by_lower):
        require(set(KNOWN_CONSUMER_JOBS) <= set(current_by_lower),
                "public versioned registry must include both maintained consumers")


def check_receipts(data, consumers):
    require(isinstance(data, dict) and set(data) == set(consumers), "evidence must exactly cover registered consumers")
    for receipt in data.values():
        schema(receipt, "revision run_id", "consumer evidence")
        revision(receipt["revision"])
        run_id(receipt["run_id"])


def check_channel(data, consumers):
    require(isinstance(data, dict) and type(data.get("version")) is int and data["version"] in {1, 2},
            "unsupported validated-engine version")
    versioned = data["version"] == 2
    fields = "version revision engine_run_id consumers" + (" engine_version" if versioned else "")
    schema(data, fields, "validated engine")
    if data["revision"] is None:
        require(data["engine_run_id"] is None and data["consumers"] == {} and data.get("engine_version") is None,
                "unpublished channel cannot contain a version or receipts")
    else:
        revision(data["revision"])
        if versioned:
            semantic_version(data["engine_version"])
        run_id(data["engine_run_id"])
        check_receipts(data["consumers"], consumers)
    return data["revision"]


def check_transition(previous, current, is_ancestor):
    # Both documents were schema/registry-validated from their own exact Git trees.
    require(current["version"] >= previous["version"], "validated-engine schema cannot be downgraded")
    old_sha = previous["revision"]
    if old_sha is None:
        return
    new_sha = current["revision"]
    require(new_sha is not None, "an existing validated engine cannot be silently unpublished")
    old_version = previous.get("engine_version")
    if old_version is not None:
        new_version = current["engine_version"]
        if new_sha == old_sha:
            require(new_version == old_version, "an unchanged engine revision must retain its version")
        else:
            require(semantic_version(new_version) > semantic_version(old_version),
                    "a new engine revision requires a greater semantic version")
    if new_sha != old_sha:
        require(is_ancestor(old_sha, new_sha), "the next validated engine must descend from the previous revision")


def git_is_ancestor(root, older, newer):
    return subprocess.run(["git", "-C", str(root), "merge-base", "--is-ancestor",
                           older, newer], check=False, capture_output=True).returncode == 0


def check_prior_git_state(root, prior_ref, current, current_registry_data=None):
    prior_ref = revision(prior_ref)
    require(prior_ref != "0" * 40, "previous channel Git commit is unavailable")
    def previous_file(name):
        result = subprocess.run(["git", "-C", str(root), "show", f"{prior_ref}:release/{name}"],
                                check=False, capture_output=True, text=True)
        require(result.returncode == 0, f"previous release/{name} is unavailable at {prior_ref}")
        return parse_json(result.stdout)

    previous_registry_data = previous_file("consumers.json")
    previous_consumers = check_registry(previous_registry_data)
    if current_registry_data is not None:
        check_registry_transition(previous_registry_data, current_registry_data)
    previous = previous_file("validated-engine.json")
    check_channel(previous, previous_consumers)
    check_transition(previous, current, lambda older, newer: git_is_ancestor(root, older, newer))


def api(path):
    try:
        result = subprocess.run(["gh", "api", "--hostname", "github.com", "--method", "GET", path],
                                check=False, capture_output=True, text=True, timeout=30)
    except (FileNotFoundError, subprocess.TimeoutExpired) as error:
        raise Invalid(f"GitHub CLI unavailable or timed out reading {path}") from error
    # Do not dump API output or credentials in CI. A private repo may deliberately return 404.
    require(result.returncode == 0, f"could not read {path}; check existing GitHub read access")
    return parse_json(result.stdout)


def public_api(path):
    # The public proof does not need a credential scoped to another repository.
    request = Request(f"https://api.github.com/{path}", headers={"Accept": "application/vnd.github+json"})
    try:
        with urlopen(request, timeout=20) as response:
            return parse_json(response.read(2_000_000))
    except (OSError, ValueError) as error:
        raise Invalid(f"could not read public evidence at {path}") from error


def check_run(get, repo, expected, receipt, workflow, jobs=None):
    path = f"repos/{repo}/actions/runs/{receipt}"
    run = get(path)
    require(run.get("id") == receipt and run.get("head_sha") == expected,
            f"{repo}: run {receipt} did not test the recorded commit")
    require(run.get("status") == "completed" and run.get("conclusion") == "success",
            f"{repo}: run {receipt} did not finish successfully")
    require(str(run.get("path", "")).split("@", 1)[0] == workflow,
            f"{repo}: run {receipt} is from the wrong workflow")
    if jobs:
        response = get(f"{path}/jobs?filter=latest&per_page=100")
        available = response.get("jobs")
        require(isinstance(available, list) and all(isinstance(job, dict) for job in available),
                f"{repo}: run {receipt} has unavailable job records")
        require(type(response.get("total_count")) is int and response["total_count"] == len(available),
                f"{repo}: run {receipt} has incomplete or truncated latest job records")
        # A repeated required name is ambiguous evidence, not an invitation to
        # choose one passing record or infer success from overall run status.
        passed = set()
        for name in jobs:
            found = [job for job in available if job.get("name") == name]
            if len(found) == 1 and found[0].get("status") == "completed" and found[0].get("conclusion") == "success":
                passed.add(name)
        require(jobs <= passed, f"{repo}: run {receipt} is missing successful jobs: {', '.join(sorted(jobs - passed))}")


def lock_identity(get, item, ref):
    repo = item["repository"]
    route = f"repos/{repo}/contents/{quote(item['lock_path'], safe='/')}?{urlencode({'ref': ref})}"
    data = get(route)
    require(data.get("encoding") == "base64", f"{repo}: lock unavailable at selected ref")
    lock = parse_json(base64.b64decode("".join(data["content"].split()), validate=True))
    require(type(lock.get("version")) is int and lock["version"] == 1 and lock.get("repository") == ENGINE_URL,
            f"{repo}: lock must pin the official VICE repository")
    lock_version = lock.get("engine_version")
    if "engine_version" in lock:
        semantic_version(lock_version)
    return revision(lock.get("revision")), lock_version


def lock_revision(get, item, ref):
    return lock_identity(get, item, ref)[0]


def check_consumer(get, item, receipt, target, engine_version=None):
    repo = item["repository"]
    jobs = item.get("required_jobs")
    require(isinstance(jobs, list) and bool(jobs), f"{repo}: required consumer job contract unavailable")
    check_run(get, repo, receipt["revision"], receipt["run_id"], item["workflow"], set(jobs))
    actual, actual_version = lock_identity(get, item, receipt["revision"])
    require(actual == target, f"{repo}: tested commit did not pin {target}")
    require(engine_version is None or actual_version == engine_version,
            f"{repo}: tested lock has engine_version {actual_version}, expected {engine_version}")


def audit(get, channel_revision, consumers, receipts, engine_version=None):
    problems = []
    for repo, item in consumers.items():
        receipt = receipts[repo]
        try:
            check_consumer(get, item, receipt, channel_revision, engine_version)
        except (Invalid, ValueError, KeyError, TypeError) as error:
            problems.append(f"{repo}: invalid candidate evidence: {error}")
        try:
            live, live_version = lock_identity(get, item, item["branch"])
            require(live == channel_revision,
                    f"{repo}:{item['branch']} is at {live}, expected {channel_revision}")
            require(engine_version is None or live_version == engine_version,
                    f"{repo}:{item['branch']} has engine_version {live_version}, expected {engine_version}")
        except (Invalid, ValueError, KeyError, TypeError) as error:
            problems.append(f"{repo}: current pin not aligned: {error}")
    return problems


def check_engine(root, data, get):
    sha = data["revision"]
    require(git_is_ancestor(root, sha, "refs/remotes/origin/main"),
            "engine revision is not reachable from origin/main; fetch main or promote the candidate first")
    check_run(get, ENGINE, sha, data["engine_run_id"], ENGINE_WORKFLOW, ENGINE_JOBS)


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--check-engine", action="store_true", help="check published SHA ancestry and VICE CI")
    parser.add_argument("--check-public-evidence", action="store_true", help="verify public consumer candidate CI and locks")
    parser.add_argument("--audit-consumers", action="store_true", help="verify consumer CI and flag live pin drift (read-only)")
    parser.add_argument("--private-registry", type=Path, help="authorized private consumer registry, never commit to public VICE")
    parser.add_argument("--private-evidence", type=Path, help="authorized private validated-engine receipt file")
    parser.add_argument("--previous-channel-ref", help="verify the release transition from this full Git commit")
    args = parser.parse_args(argv)
    root = Path(__file__).resolve().parents[1]
    try:
        registry_data = read_json(root / "release/consumers.json")
        consumers = check_registry(registry_data)
        if registry_data["version"] == 2:
            require(set(KNOWN_CONSUMER_JOBS) <= {name.lower() for name in consumers},
                    "public versioned registry must include both maintained consumers")
        data = read_json(root / "release/validated-engine.json")
        sha = check_channel(data, consumers)
        engine_version = data.get("engine_version")
        if args.previous_channel_ref is not None:
            check_prior_git_state(root, args.previous_channel_ref, data, registry_data)
        require(bool(args.private_registry) == bool(args.private_evidence),
                "private registry and private evidence must be supplied together")
        require(not args.private_registry or args.audit_consumers, "private receipts are only for a private consumer audit")
        if sha is None:
            require(not args.audit_consumers, "validated engine channel is unpublished; no target to audit")
            print("Validated engine channel is unpublished; existing project pins remain unchanged.")
            return 0
        if args.check_engine or args.audit_consumers:
            check_engine(root, data, api)
        if args.check_public_evidence:
            for repo, item in consumers.items():
                check_consumer(public_api, item, data["consumers"][repo], sha, engine_version)
        if args.audit_consumers:
            receipts = data["consumers"]
            if args.private_registry:
                private = check_registry(read_json(args.private_registry))
                evidence = read_json(args.private_evidence)
                require(check_channel(evidence, private) == sha and evidence["engine_run_id"] == data["engine_run_id"]
                        and evidence.get("engine_version") == engine_version,
                        "private evidence must attest the exact public VICE version, target and upstream CI")
                require(not {repo.lower() for repo in private} & {repo.lower() for repo in consumers},
                        "private registry cannot override a public consumer")
                consumers = {**consumers, **private}
                receipts = {**receipts, **evidence["consumers"]}
            problems = audit(api, sha, consumers, receipts, engine_version)
            require(not problems, "\n".join(problems))
            target = f"VICE {engine_version} ({sha})" if engine_version else sha
            print(f"Verified candidate checks and live locks for {len(consumers)} registered consumers at {target}.")
        else:
            target = f"{engine_version} ({sha})" if engine_version else sha
            print(f"Validated engine channel: {target}")
        return 0
    except (ValueError, OSError, KeyError, TypeError) as error:
        print(f"VICE channel: {error}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    raise SystemExit(main())
