# Trading simulation documentation

<!-- SPDX-FileCopyrightText: 2026 Alexey Tkachenko -->
<!-- SPDX-License-Identifier: LicenseRef-Sustainable-Use-1.0 -->

The simulated exchange and the strategy can see different books at the same instant. A
[market data delay channel](src/simulator/feed_delay_channel.cppm) delivers updates to the
strategy at their recorded receive times. In the
[paper trading example](apps/example_strategy/main.cpp), orders travel back to the
exchange with a separate delay.

## Proposed reading order

| Topic | Question to answer | Starting points |
| --- | --- | --- |
| [Getting started](#getting-started) | Where can I build the simulator and choose a replay example? | [Build and setup](README.md), [Documentation index](docs/README.md) |
| [Market data delivery](#market-data-delivery) | Which instrument and book can a strategy see when a delayed update arrives? | [Market data delay channel](docs/simulator/md_delay_channel.md) |
| [Orders and executions](#orders-and-executions) | Which book determines the fill price, and when does the strategy learn the result? | [Multi-exchange paper trading](docs/simulator/paper_trading.md) |

For release notes and contributor instructions, see
[Repository reference](#repository-reference). The [shared kit](#shared-kit) covers
building, testing and maintaining a Nomisma project.

## Proposed changes to the structure

- Introduce [sim_feeder](apps/sim_feeder/main.cpp) in the
  [documentation index](docs/README.md) alongside the other examples. Explain how a shared
  [replay source](src/sim_feed_handler/sim_feeder.cppm) routes several markets into the same
  delay channel, and when a single-market example is enough.

## Current table of contents

Each document appears under one topic. Its section links follow the original order and
nesting.

### Getting started

#### [simulator](README.md)

Explains how to initialize the dependencies and run a build. Use it to prepare a checkout
before trying a replay.

- [Licensing](README.md#licensing)
- [Build](README.md#build)
- [Docs](README.md#docs)

#### [Documentation](docs/README.md)

Points to the two sides of the simulation. Follow delayed market data first, then follow a
strategy order back to the exchange.

### Market data delivery

#### [Market data delay channel](docs/simulator/md_delay_channel.md)

Explains why a complete book update travels as a batch and how pending events retain their
instrument. The BTC and ETH example shows what happens when a different instrument advances
the clock.

- [Purpose](docs/simulator/md_delay_channel.md#purpose)
- [Example pipeline in sim_okx_feeder](docs/simulator/md_delay_channel.md#example-pipeline-in-sim_okx_feeder)
- [Batch one logical update](docs/simulator/md_delay_channel.md#batch-one-logical-update)
- [Two circular buffers, one delivery order](docs/simulator/md_delay_channel.md#two-circular-buffers-one-delivery-order)
  - [Why capacity grows independently](docs/simulator/md_delay_channel.md#why-capacity-grows-independently)
- [Delivery and instrument context](docs/simulator/md_delay_channel.md#delivery-and-instrument-context)
  - [Who advances time](docs/simulator/md_delay_channel.md#who-advances-time)
- [Worked example with BTC and ETH](docs/simulator/md_delay_channel.md#worked-example-with-btc-and-eth)
  - [Reading consistent books](docs/simulator/md_delay_channel.md#reading-consistent-books)
- [Verification](docs/simulator/md_delay_channel.md#verification)

### Orders and executions

#### [Multi-exchange paper trading](docs/simulator/paper_trading.md)

Runs a limit order through the strategy, order manager, gateway and simulated exchange. Use
the worked timing example to interpret a fill or cancellation and the model limits to
understand what the replay can establish.

- [Run](docs/simulator/paper_trading.md#run)
- [Event flow](docs/simulator/paper_trading.md#event-flow)
- [Model limits](docs/simulator/paper_trading.md#model-limits)

### Repository reference

#### [Changelog](CHANGELOG.md)

Reserves a section for changes awaiting the first recorded release.

- [Unreleased](CHANGELOG.md#unreleased)

#### [AGENTS.md](AGENTS.md)

Identifies the simulator’s direct dependency on the feed handler module and points
contributors to the shared development rules.

#### [CLAUDE.md](CLAUDE.md)

Directs Claude to the same repository instructions so contributors maintain one set of
rules.

### Shared kit

#### [Shared docs](docs/kit/README.md)

Indexes the guides shared across Nomisma projects. Start here for questions about the build
system or repository layout.

#### [Build](docs/kit/build.md)

Explains the toolchain, presets, tests and installation steps. Use it to reproduce a build
or investigate a failed check.

- [Commands](docs/kit/build.md#commands)
- [Toolchain](docs/kit/build.md#toolchain)
- [Python environment](docs/kit/build.md#python-environment)
  - [Native Python wheels](docs/kit/build.md#native-python-wheels)
- [Presets](docs/kit/build.md#presets)
- [Selecting apps by preset](docs/kit/build.md#selecting-apps-by-preset)
- [compile_commands.json](docs/kit/build.md#compile_commandsjson)
- [The CMake kit](docs/kit/build.md#the-cmake-kit)
- [Dependencies](docs/kit/build.md#dependencies)
- [App configuration collection](docs/kit/build.md#app-configuration-collection)
- [Modules](docs/kit/build.md#modules)
- [Tests](docs/kit/build.md#tests)
- [Install and use](docs/kit/build.md#install-and-use)
- [Versioning](docs/kit/build.md#versioning)
- [Checks and CI](docs/kit/build.md#checks-and-ci)
- [Git hooks](docs/kit/build.md#git-hooks)

#### [Conventions](docs/kit/conventions.md)

Sets the names and locations of C++ declarations, source files, modules and CMake targets.

- [C++ identifiers](docs/kit/conventions.md#c-identifiers)
- [Files, directories, includes, modules, tests](docs/kit/conventions.md#files-directories-includes-modules-tests)
- [CMake names](docs/kit/conventions.md#cmake-names)
- [Enforcement](docs/kit/conventions.md#enforcement)

#### [How to add code](docs/kit/howto.md)

Gives step-by-step instructions for adding code, dependencies and tests, then preparing a
release.

- [A library](docs/kit/howto.md#a-library)
- [A module](docs/kit/howto.md#a-module)
- [An app](docs/kit/howto.md#an-app)
- [A unit test suite](docs/kit/howto.md#a-unit-test-suite)
- [Library usage integration tests](docs/kit/howto.md#library-usage-integration-tests)
- [A Python package](docs/kit/howto.md#a-python-package)
- [A dependency](docs/kit/howto.md#a-dependency)
- [An experiment](docs/kit/howto.md#an-experiment)
- [A release](docs/kit/howto.md#a-release)

#### [CMake kit](cmake/kit/README.md)

Documents the CMake helpers and their arguments. Consult it when declaring targets or
exporting a package.

#### [tools/kit](tools/kit/README.md)

Lists the checks, Git hooks and maintenance scripts and explains when to run each one.

#### [Agent rules](docs/kit/agents.md)

Defines the common build, editing and verification rules that each repository imports into
its agent instructions.

- [Build and test](docs/kit/agents.md#build-and-test)
- [Layout](docs/kit/agents.md#layout)
- [Adding code](docs/kit/agents.md#adding-code)
- [Rules](docs/kit/agents.md#rules)

#### [New repos from the template](docs/kit/new_repo.md)

Walks maintainers through creating a project, choosing its license and synchronizing shared
files with the template.

- [How the feature works](docs/kit/new_repo.md#how-the-feature-works)
- [One-time setup](docs/kit/new_repo.md#one-time-setup)
- [Creating a repo](docs/kit/new_repo.md#creating-a-repo)
- [Licensing](docs/kit/new_repo.md#licensing)
  - [Test creation locally](docs/kit/new_repo.md#test-creation-locally)
- [Per-repo settings](docs/kit/new_repo.md#per-repo-settings)
- [Keeping repos in sync](docs/kit/new_repo.md#keeping-repos-in-sync)

#### [License choices](tools/kit/licenses/README.md)

Explains which notices apply to the shared kit and project code. Check the
[project policy](project_license.json) and [repository license](LICENSE) for this checkout.
