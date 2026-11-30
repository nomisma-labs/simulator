# simulator

<!-- repo-description:begin -->
This repository is the starting point for Nomisma's trading simulation platform.
<!-- repo-description:end -->

## Licensing

The project's license is in [LICENSE](LICENSE), with its default for new files recorded in
[project_license.json](project_license.json). Copied toolchain and scaffold material retains
MIT; its notice is in [cmake/kit/LICENSE](cmake/kit/LICENSE). Third-party dependencies retain
their own licenses. See [license selection](docs/kit/new_repo.md#licensing).

## Build

Install the tools listed in [docs/kit/build.md](docs/kit/build.md#toolchain), then:

```bash
./bootstrap.sh                   # fresh builds, tests and checks for every preset but release
cmake --workflow --preset dev    # configure, build and test one preset
```

Everyday commands, the presets and what bootstrap checks: [docs/kit/build.md](docs/kit/build.md).

## Docs

Agents start at [AGENTS.md](AGENTS.md), people at [docs/](docs/README.md). Adding a library, an
app, tests or a dependency: [docs/kit/howto.md](docs/kit/howto.md). Releases: [CHANGELOG.md](CHANGELOG.md).
