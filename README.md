# VICE

VICE is Pajic Studios' proprietary game engine project, developed by Pajic LLC.

The source is temporarily public during early foundation development so the project can use public continuous integration and be inspected as it takes shape. Public visibility does not make VICE open source. See `LICENSE` for the terms that apply to this repository.

The goal is broad on purpose: developers should be able to build any kind of game without inheriting one genre, one simulation model, or one visual style from the engine.

VICE starts with macOS ARM64 and Windows x64 as first-class platforms.

## Current status

VICE is an early-alpha, game-agnostic engine with a standalone project/module workflow. Active games supply requirements; VICE owns reusable capabilities, neutral regression coverage and portable tooling. Prioritize demonstrated playable blockers across consumers over speculative expansion. See [project playback and game-driven development](docs/architecture/project-playback.md).

The first executable is `vice_lab`. It is an integration target for engine systems, not a game template.

The [vehicle playground](examples/vehicle-playground/README.md) demonstrates authored
ray-suspension chassis, shared-material traction, SDK controls and checkpoint resume.
See [authored vehicles](docs/architecture/authored-vehicles.md) for the engine contract.
The [interaction playground](examples/interaction-playground/README.md) adds walking,
carrier attachment, safe exit, gameplay camera controls and mounted restart.

## Active game consumers and current source

CRASHOUT, Project Hialeah and Project Palmetto are peer development consumers.
No one game defines VICE's default world, controls, rendering, configuration,
simulation, or art direction. A demonstrated game requirement becomes a generic
engine capability where reusable; keep the game's project assets, tuning,
specific behavior and acceptance in its own repository.

Always start from the canonical GitHub `main`, after fetching and verifying its
full commit SHA. Reviewed reusable engine changes belong on development main
promptly, through normal review and repository checks. Do not reconstruct the
current engine from old prototypes, milestone documents, screenshots, archived
builds, or a consumer's local engine copy. Historical milestone records remain
for provenance only; they are not current requirements or sample defaults.

Run `python3 scripts/describe_engine_version.py` in a fetched source checkout to
see its development version, exact SHA and status. This source identity is not
an official validated release. Read [engine sync](docs/engine-sync.md) for the
separate stable publication and consumer pin procedures. Project Palmetto is an
active development peer; stable registration must use its verified workflow and
lock, not guessed jobs.

## Build

VICE requires CMake 3.28 or newer and a C++23 compiler.

With Ninja installed:

```sh
cmake --preset dev
cmake --build --preset dev
ctest --preset dev
```

Without presets:

```sh
cmake -S . -B build -DVICE_BUILD_TESTS=ON -DVICE_BUILD_LAB=ON
cmake --build build --config Debug --parallel
ctest --test-dir build -C Debug --output-on-failure
```

## Project rules

- VICE models interactions, not genres.
- Gameplay has final authority over simulation.
- Rendering, simulation, audio, AI, and gameplay share an authoritative world model.
- Expensive systems need lower-fidelity paths or an off state where practical.
- macOS and Windows stay first-class targets.
- Platform-specific code stays behind platform interfaces.
- Game-specific assumptions stay outside engine core.
- Third-party implementations do not define public VICE APIs without a documented reason.
- Documentation uses direct human language. No em dashes and no filler.

Read `docs/constitution.md` before making architecture changes.
