# simulator

<!-- repo-description:begin -->
This demo replays recorded market data and simulates orders against the exchange book.
The [strategy API demo](apps/strategy_api/README.md#start-the-demo) shows the strategy's
book, orders, balances and P&L in a browser.
<!-- repo-description:end -->

## Licensing

The project's license is in [LICENSE][license], with its default for new files recorded in
[project_license.json][policy]. Copied toolchain and scaffold material retains
MIT; its notice is in [cmake/kit/LICENSE][mit]. Third-party dependencies retain
their own licenses. See [license selection][licensing].

## Build

Install the tools listed in [docs/kit/build.md][toolchain], then:

```bash
git submodule update --init --recursive
./bootstrap.sh                   # fresh builds, tests and checks for every preset but release
cmake --workflow --preset dev    # configure, build and test one preset
```

Everyday commands, the presets and what bootstrap checks: [docs/kit/build.md][build].

## Docs

Agents start at [AGENTS.md][agents], people at [docs/][docs]. Adding a library, an
app, tests or a dependency: [docs/kit/howto.md][guide]. Releases: [CHANGELOG.md][changelog].

[license]: LICENSE
[policy]: project_license.json
[mit]: cmake/kit/LICENSE
[licensing]: docs/kit/new_repo.md#licensing
[toolchain]: docs/kit/build.md#toolchain
[build]: docs/kit/build.md
[agents]: AGENTS.md
[docs]: docs/README.md
[guide]: docs/kit/howto.md
[changelog]: CHANGELOG.md
