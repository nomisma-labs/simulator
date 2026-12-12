# Shared docs

The docs every Nomisma repo gets from `cmake_template`, which owns them;
`tools/kit/sync_template.py` keeps them in step. A repo's own docs go in `docs/<repo>/`,
outside the kit and without a layer directory.

- [agents.md][agents]: the rules for agents in every repo; each `AGENTS.md` imports it.
- [conventions.md][conventions]: naming, files, includes, modules, CMake names and how they are
  enforced.
- [build.md][build]: build commands, toolchain, presets, the CMake kit, dependencies, modules,
  optional native Python wheels, tests, install, versioning, checks and CI.
- [howto.md][guide]: recipes for adding a native module library, an app, importing tests, a
  Python package, a dependency or an experiment.
- [new_repo.md][new-repo]: creating a repo with an explicit license, testing creation locally,
  and keeping its shared kit in sync.

[agents]: agents.md
[conventions]: conventions.md
[build]: build.md
[guide]: howto.md
[new-repo]: new_repo.md
