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


def run_id(value):
    require(type(value) is int and value > 0, "expected a positive GitHub Actions run ID")
    return value


def check_registry(data):
    schema(data, "version repository consumers", "consumer registry")
    require(type(data["version"]) is int and data["version"] == 1 and data["repository"] == ENGINE,
            "unsupported VICE consumer registry")
    require(isinstance(data["consumers"], list), "expected a consumer list")
    consumers = {}
    for item in data["consumers"]:
        schema(item, "repository branch lock_path workflow", "consumer")
        repo, branch, workflow = item["repository"], item["branch"], item["workflow"]
        require(isinstance(repo, str) and re.fullmatch(r"[A-Za-z0-9-]+/[A-Za-z0-9][A-Za-z0-9_.-]*", repo)
                and repo.lower().split("/")[0] in OWNER_ALLOWLIST and repo.lower() != ENGINE.lower(), "repository not allowed")
        require(isinstance(branch, str) and re.fullmatch(r"[A-Za-z0-9][A-Za-z0-9_/-]*", branch)
                and "//" not in branch and not branch.endswith("/"), "unsupported consumer branch")
        require(item["lock_path"] == "vice.lock.json", "unsupported consumer lock path")
        require(isinstance(workflow, str) and re.fullmatch(r"\.github/workflows/[A-Za-z0-9_.-]+\.ya?ml", workflow),
                "unsupported consumer workflow path")
        require(repo.lower() not in {key.lower() for key in consumers}, "duplicate consumer repository")
        consumers[repo] = item
    return consumers


def check_receipts(data, consumers):
    require(isinstance(data, dict) and set(data) == set(consumers), "evidence must exactly cover registered consumers")
    for receipt in data.values():
        schema(receipt, "revision run_id", "consumer evidence")
        revision(receipt["revision"])
        run_id(receipt["run_id"])


def check_channel(data, consumers):
    schema(data, "version revision engine_run_id consumers", "validated engine")
    require(type(data["version"]) is int and data["version"] == 1, "unsupported validated-engine version")
    if data["revision"] is None:
        require(data["engine_run_id"] is None and data["consumers"] == {}, "unpublished channel cannot contain receipts")
    else:
        revision(data["revision"])
        run_id(data["engine_run_id"])
        check_receipts(data["consumers"], consumers)
    return data["revision"]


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
        passed = {job.get("name") for job in response.get("jobs", []) if job.get("conclusion") == "success"}
        require(jobs <= passed, f"{repo}: run {receipt} is missing successful jobs: {', '.join(sorted(jobs - passed))}")


def lock_revision(get, item, ref):
    repo = item["repository"]
    route = f"repos/{repo}/contents/{quote(item['lock_path'], safe='/')}?{urlencode({'ref': ref})}"
    data = get(route)
    require(data.get("encoding") == "base64", f"{repo}: lock unavailable at selected ref")
    lock = parse_json(base64.b64decode("".join(data["content"].split()), validate=True))
    require(type(lock.get("version")) is int and lock["version"] == 1 and lock.get("repository") == ENGINE_URL,
            f"{repo}: lock must pin the official VICE repository")
    return revision(lock.get("revision"))


def check_consumer(get, item, receipt, target):
    repo = item["repository"]
    check_run(get, repo, receipt["revision"], receipt["run_id"], item["workflow"])
    require(lock_revision(get, item, receipt["revision"]) == target,
            f"{repo}: tested commit did not pin {target}")


def audit(get, channel_revision, consumers, receipts):
    problems = []
    for repo, item in consumers.items():
        receipt = receipts[repo]
        try:
            check_consumer(get, item, receipt, channel_revision)
        except (Invalid, ValueError, KeyError, TypeError) as error:
            problems.append(f"{repo}: invalid candidate evidence: {error}")
        try:
            live = lock_revision(get, item, item["branch"])
            require(live == channel_revision,
                    f"{repo}:{item['branch']} is at {live}, expected {channel_revision}")
        except (Invalid, ValueError, KeyError, TypeError) as error:
            problems.append(f"{repo}: current pin not aligned: {error}")
    return problems


def check_engine(root, data, get):
    sha = data["revision"]
    result = subprocess.run(["git", "-C", str(root), "merge-base", "--is-ancestor",
                             sha, "refs/remotes/origin/main"], check=False, capture_output=True)
    require(result.returncode == 0, "engine revision is not reachable from origin/main; fetch main or promote the candidate first")
    check_run(get, ENGINE, sha, data["engine_run_id"], ENGINE_WORKFLOW, ENGINE_JOBS)


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--check-engine", action="store_true", help="check published SHA ancestry and VICE CI")
    parser.add_argument("--check-public-evidence", action="store_true", help="verify public consumer candidate CI and locks")
    parser.add_argument("--audit-consumers", action="store_true", help="verify consumer CI and flag live pin drift (read-only)")
    parser.add_argument("--private-registry", type=Path, help="authorized private consumer registry, never commit to public VICE")
    parser.add_argument("--private-evidence", type=Path, help="authorized private validated-engine receipt file")
    args = parser.parse_args(argv)
    root = Path(__file__).resolve().parents[1]
    try:
        consumers = check_registry(read_json(root / "release/consumers.json"))
        data = read_json(root / "release/validated-engine.json")
        sha = check_channel(data, consumers)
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
                check_consumer(public_api, item, data["consumers"][repo], sha)
        if args.audit_consumers:
            receipts = data["consumers"]
            if args.private_registry:
                private = check_registry(read_json(args.private_registry))
                evidence = read_json(args.private_evidence)
                require(check_channel(evidence, private) == sha and evidence["engine_run_id"] == data["engine_run_id"],
                        "private evidence must attest the exact public VICE target and upstream CI")
                require(not {repo.lower() for repo in private} & {repo.lower() for repo in consumers},
                        "private registry cannot override a public consumer")
                consumers = {**consumers, **private}
                receipts = {**receipts, **evidence["consumers"]}
            problems = audit(api, sha, consumers, receipts)
            require(not problems, "\n".join(problems))
            print(f"Verified candidate checks and live locks for {len(consumers)} registered consumers at {sha}.")
        else:
            print(f"Validated engine channel revision: {sha}")
        return 0
    except (ValueError, OSError, KeyError, TypeError) as error:
        print(f"VICE channel: {error}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    raise SystemExit(main())
