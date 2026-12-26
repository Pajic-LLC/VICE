# Working on VICE

VICE's GitHub `main` is the source of truth for shared engine source. A local checkout, game worktree, build artifact or experimental branch is not canonical development main and is not a release. CRASHOUT, Project Hialeah and Project Palmetto are peer development consumers; none is the engine default. The newest engine commit and the newest engine commit safe for a game to ship can differ. See [engine sync](docs/engine-sync.md) and [contribution rules](CONTRIBUTING.md).

## Before changing code

1. Identify the repository, remote, branch, worktrees and uncommitted or untracked source (`git remote -v`, `git worktree list`, `git status --short --branch`). Preserve active work. Never clean, reset, force-push or pull over another person's edits.
2. Fetch the canonical remote. Compare the checkout with `origin/main` (`git rev-list --left-right --count HEAD...origin/main`). In a clean, non-diverged main checkout use a fast-forward only; otherwise start an isolated branch/worktree from the fetched main. If fetch is unavailable, say which revision was last verified.
3. Record the exact canonical fetched main SHA and development identity (`python3 scripts/describe_engine_version.py`); distinguish a dirty or non-main checkout from the verified baseline.
4. Inspect the active games' engine locks and candidate branches before reconstructing a feature. Use commit ancestry, actual diffs and tests, not timestamps or filenames, to distinguish missing changes from already upstreamed or superseded ones.

## No prototype assumptions

- Never use old game-specific executable or module logic, prototype scripts, screenshots, archived assets, historical configs, or sample defaults as current engine source. Historical milestones preserve provenance only. Do not copy a consumer's old private or local engine fork. Begin from verified canonical main, inspect the actual current generic APIs and build configuration, and reproduce the requested behavior with neutral fixtures.
- Shared policies such as general camera/control contracts are legitimate engine capabilities; they must be generic and opt-in where appropriate, not a default inherited from one game's prototype. Do not hardcode a specific game, character, map, vehicle, radio catalog, or development machine in engine core.
- Do not misread the historical CRASHOUT/Brickell milestone documents as active engine orientation. Use the current README, architecture contracts and engine-sync procedure for new work.

## Share fixes in both directions

- A reusable change first discovered in a game belongs here: isolate it from game assets, tuning and private content, give it a neutral regression fixture, and land it in VICE through normal review and CI. Open source PRs visibly and early; do not keep working, reviewed reusable changes in a long-lived private fork. Land reviewed development source promptly, recording the exact tested SHA and actual check results. Stable release/consumer qualification is separate: canceled, failed or unavailable checks are never a pass, and pending stable consumer evidence does not by itself justify withholding reviewed development source. Never bypass platform-required checks, force-update protected branches, or blindly merge drafts.
- When VICE changes, test every affected registered consumer against the exact same full engine SHA. Exercise the game's normal build, cook/package and smoke/replay. For a visual or performance change, record the applicable visual comparison or device measurement separately.
- Follow [the publication and consumer pin procedure](docs/engine-sync.md). Advance each game's `vice.lock.json` by its own reviewed change; do not replace a verified pin with a floating branch or the newest untested SHA. If a consumer cannot advance, retain the known-good pin and record why. Keep private consumer evidence in its own repository.
- Before calling work synced, verify upstream main contains the change and re-read each game's default-branch lock. Report the exact tested SHA, landed PRs, and any consumers or local-only candidates still outstanding. A successful local build or an open PR is not a landed update.
