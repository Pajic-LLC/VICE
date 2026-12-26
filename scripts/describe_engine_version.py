"""Describe committed VICE development source; does not certify a binary/release."""

import argparse
import json
from pathlib import Path
import re
import subprocess
import sys

SHA = re.compile(r"[0-9a-f]{40}")
SEMVER = re.compile(r"(?:0|[1-9][0-9]*)\.(?:0|[1-9][0-9]*)\.(?:0|[1-9][0-9]*)")


def git(*args, cwd, optional=False):
    run = subprocess.run(["git", *args], cwd=cwd, text=True,
                         stdout=subprocess.PIPE, stderr=subprocess.PIPE, check=False)
    if run.returncode:
        if optional:
            return None
        raise ValueError(f"git {' '.join(args)} failed")
    return run.stdout.strip()


def unique_object(pairs):
    result = {}
    for key, value in pairs:
        if key in result:
            raise ValueError(f"duplicate release metadata key: {key}")
        result[key] = value
    return result


def describe(cwd):
    cwd = Path(git("rev-parse", "--show-toplevel", cwd=cwd))
    revision = git("rev-parse", "--verify", "HEAD^{commit}", cwd=cwd)
    if not SHA.fullmatch(revision):
        raise ValueError("invalid source revision")
    project = git("show", "HEAD:CMakeLists.txt", cwd=cwd)
    matches = re.findall(r"(?im)^\s*project\s*\(\s*VICE\s+VERSION\s+([0-9.]+)\b", project)
    if len(matches) != 1 or not SEMVER.fullmatch(matches[0]):
        raise ValueError("missing or invalid committed VICE base version")
    dirty = bool(git("status", "--porcelain", "--untracked-files=normal", cwd=cwd))
    branch = git("symbolic-ref", "--quiet", "--short", "HEAD", cwd=cwd, optional=True)
    fetched = git("rev-parse", "--verify", "refs/remotes/origin/main^{commit}",
                  cwd=cwd, optional=True)
    relation = "unknown"
    ahead = behind = None
    if fetched is not None:
        if not SHA.fullmatch(fetched):
            raise ValueError("invalid fetched origin/main revision")
        counts = git("rev-list", "--left-right", "--count", f"{revision}...{fetched}",
                     cwd=cwd).split()
        ahead, behind = map(int, counts)
        relation = ("diverged" if ahead and behind else "ahead" if ahead else
                    "behind" if behind else "matches_fetched")
    release = json.loads(git("show", "HEAD:release/validated-engine.json", cwd=cwd),
                         object_pairs_hook=unique_object)
    if not isinstance(release, dict) or release.get("version") != 2:
        raise ValueError("unsupported committed release metadata schema")
    if "engine_version" not in release or "revision" not in release:
        raise ValueError("missing committed release metadata identity")
    validated_version, validated_revision = release["engine_version"], release["revision"]
    if (validated_version is None) != (validated_revision is None):
        raise ValueError("incomplete committed validated release identity")
    if validated_version is not None and (
        not isinstance(validated_version, str) or not SEMVER.fullmatch(validated_version)
        or not isinstance(validated_revision, str) or not SHA.fullmatch(validated_revision)
    ):
        raise ValueError("invalid committed validated release identity")
    return {
        "development_version": f"{matches[0]}-dev+g{revision[:12]}" + (".dirty" if dirty else ""),
        "revision": revision,
        "dirty": dirty,
        "branch": branch,
        "fetched_origin_main": fetched,
        "relation_to_fetched_origin_main": relation,
        "ahead": ahead,
        "behind": behind,
        "recorded_validated_release": {
            "engine_version": validated_version, "revision": validated_revision,
        },
    }


def main(argv=None, cwd=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--json", action="store_true", help="emit machine-readable source identity")
    parser.add_argument("--require-main", action="store_true",
                        help="fail if dirty or not at the local fetched origin/main; fetch first")
    args = parser.parse_args(argv)
    try:
        record = describe(cwd or Path.cwd())
    except (ValueError, OSError) as error:
        print(f"Cannot describe VICE source: {error}", file=sys.stderr)
        return 2
    if args.json:
        print(json.dumps(record, sort_keys=True))
    else:
        print(f"{record['development_version']}  {record['revision']}")
        print(f"Checkout: {record['branch'] or 'detached'}; "
              f"{'dirty' if record['dirty'] else 'clean'}; "
              f"{record['relation_to_fetched_origin_main']}")
        print(f"Fetched origin/main: {record['fetched_origin_main'] or 'unknown'}")
        release = record["recorded_validated_release"]
        print(f"Recorded validated release: {release['engine_version'] or 'unpublished'}"
              + (f"  {release['revision']}" if release["revision"] else ""))
        print("Source identity only. Fetch canonical origin before judging freshness.")
    if args.require_main and (record["dirty"] or
                              record["relation_to_fetched_origin_main"] != "matches_fetched"):
        print("Not a clean checkout of the fetched origin/main.", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
