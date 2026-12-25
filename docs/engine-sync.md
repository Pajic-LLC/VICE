# Shared VICE ownership and project synchronization

VICE owns reusable runtime code, rendering, shaders, common authoring and cook tooling, and shared content formats. Consumer repositories own their shipped scene, project assets, scripts, game modules, camera routes, tuning and project acceptance. A game can prototype engine changes on a named VICE development branch through an exact temporary pin. Move reusable changes upstream with a VICE regression test before accepting the game change on its stable branch. Do not vendor or silently patch an engine fork in a game.

## Publish a validated target

1. Open a VICE pull request on `main`. Keep engine defaults stable unless the change is independently validated; experimental branches and runtime modes are not release channels.
2. Record one candidate commit, green [VICE CI](../.github/workflows/ci.yml) and explicit consumer compatibility on that exact commit. Each project verifies its existing build, cook/package and smoke/replay gates and records a read-only Actions run. Record real-device visual approval separately when required; a green package does not establish image quality or GPU cadence. A failed or unavailable check does not count as validation.
3. Merge without dropping the tested candidate's ancestry. Only a full SHA reachable from `main` can be published as a target. A later `main` commit is discovery, not evidence. Stage games against this exact SHA, not a moving branch or tag, and land their separate pin PRs only when the applicable checks pass.
4. In a separate VICE PR, edit [validated-engine.json](../release/validated-engine.json) to publish the new `revision`, the upstream `engine_run_id`, and each registered public consumer's tested commit `revision` and Actions `run_id`. A consumer receipt refers to the change that baked or tested the pin, not necessarily to the eventual default-branch commit. Check the upstream and downstream evidence before approving the publication; the new channel workflow checks its schema, VICE ancestry, full upstream CI and public candidate receipts on the exact SHA.
5. Verify the live consumer's `vice.lock.json` matches the published target. If a game cannot advance, leave its last known-good SHA pinned and report the blocker. A green candidate receipt is not proof the live pin changed. Roll back independently with an explicit SHA and rerun checks; never silently move old refs.

The initial channel intentionally has a null revision until there is validated evidence. It does not instruct projects to change pins. Keep the existing lock schema: version 1, `repository: https://github.com/Pajic-LLC/VICE.git`, and a full `revision`.

### Compatibility gates for the vehicle-import and rendering-tool updates

- **Authoring and cooking:** ordinary untagged vehicle imports stay on the existing path. Authored roles and optics are opt-in; they do not create World placements or enable controls. Cook the exact engine's imported thin-glass shader and descriptor together on each native target before selecting that material. Old or untagged materials stay on their existing shader path. See [vehicle authoring](../tools/blender_export/VEHICLE_AUTHORING.md) and [vehicle optics](../tools/blender_export/VEHICLE_OPTICS.md).
- **Lighting:** the HDR cooker preserves small bright sources in reduced sharp panorama levels. Existing environment binaries remain readable. Re-cook HDR environments to pick up the changed pixels; compare matched reference frames before accepting a visual change. The settled final-frame capture option is independent of this cooker change, is opt-in, and is not compatible with a camera list.
- **Consumer admission:** CRASHOUT must pass its engine-pin, presentation, macOS ARM64 and Windows x64 jobs. Hialeah must pass metadata and both OS/architecture fixture jobs. For each, confirm the tested commit's exact lock and inspect native job results; a skipped or canceled native job is not evidence. Do not publish either project as aligned until both their stable locks and the new engine's evidence match. Keep downstream game assets and gameplay out of the reusable engine change.

## Registrations and drift audit

[consumers.json](../release/consumers.json) lists public stable acceptance branches. Active production branches used to stage engine changes are not a second stable channel; verify their exact pin when testing, then promote through the project PR. If a project supports two distinct stable channels, register them separately in the release process before treating both as shipping targets. Add future VICE games to the registry at onboarding. Keep private repository, branch, lock and CI details out of public VICE, including PR comments and logs. Record those approvals in the private project surfaces. Missing private evidence is a rollout blocker, not permission to publish its details.

From an authorized clone with an up-to-date `origin/main` and existing read-only GitHub access:

```sh
python3 scripts/check_engine_channel.py --check-engine
python3 scripts/check_engine_channel.py --audit-consumers
```

The audit checks each candidate's exact workflow and revision lock, then independently reads the recorded stable branch to flag missing, invalid, inaccessible or out-of-date pins. It does not change repos. For private consumers, pass both `--private-registry PATH` and `--private-evidence PATH` in a private environment with existing read access. Use the same versioned shapes as the public files, with disjoint repository sets and the same VICE target and upstream run. Do not upload those inputs or the audit output to public CI. The public workflow verifies public candidate receipts without cross-repository credentials. Private consumer verification remains an explicit publication review gate in the private project surfaces. Do not create a broad token to bypass an access failure.
