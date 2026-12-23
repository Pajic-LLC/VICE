# Working on VICE

VICE's GitHub `main` is the source of truth for shared engine source. A local checkout, game worktree, build artifact or experimental branch is not a release. The newest engine commit and the newest engine commit safe for a game to ship can differ. See [engine sync](docs/engine-sync.md) and [contribution rules](CONTRIBUTING.md).

## Before changing code

1. Identify the repository, remote, branch, worktrees and uncommitted or untracked source (`git remote -v`, `git worktree list`, `git status --short --branch`). Preserve active work. Never clean, reset, force-push or pull over another person's edits.
2. Fetch the canonical remote. Compare the checkout with `origin/main` (`git rev-list --left-right --count HEAD...origin/main`). In a clean, non-diverged main checkout use a fast-forward only; otherwise start an isolated branch/worktree from the fetched main. If fetch is unavailable, say which revision was last verified.
3. Inspect the active games' engine locks and candidate branches before reconstructing a feature. Use commit ancestry, actual diffs and tests, not timestamps or filenames, to distinguish missing changes from already upstreamed or superseded ones.

## Share fixes in both directions

- A reusable change first discovered in a game belongs here: isolate it from game assets, tuning and private content, give it a neutral regression fixture, and land it in VICE through normal review and CI. No blind draft merges, vendoring an engine fork or bypassing required checks.
- When VICE changes, test every affected registered consumer against the exact same full engine SHA. Exercise the game's normal build, cook/package and smoke/replay. For a visual or performance change, record the applicable visual comparison or device measurement separately.
- Follow [the publication and consumer pin procedure](docs/engine-sync.md). Advance each game's `vice.lock.json` by its own reviewed change; do not replace a verified pin with a floating branch or the newest untested SHA. If a consumer cannot advance, retain the known-good pin and record why. Keep private consumer evidence in its own repository.
- Before calling work synced, verify upstream main contains the change and re-read each game's default-branch lock. Report the exact tested SHA, landed PRs, and any consumers or local-only candidates still outstanding. A successful local build or an open PR is not a landed update.
