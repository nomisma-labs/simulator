# Simulator table of contents

<!-- SPDX-FileCopyrightText: 2026 Alexey Tkachenko -->
<!-- SPDX-License-Identifier: LicenseRef-Sustainable-Use-1.0 -->

## Getting started

### [README.md](README.md)

- [Licensing](README.md#licensing)
- [Build](README.md#build)
- [Docs](README.md#docs)

### [docs/README.md](docs/README.md)

## Multi-exchange replay

### [docs/simulator/sim_feed_handler_proposal.md](docs/simulator/sim_feed_handler_proposal.md)

- [Run the example](docs/simulator/sim_feed_handler_proposal.md#run-the-example)
- [Routing designs](docs/simulator/sim_feed_handler_proposal.md#routing-designs)
  - [Option 1 — Route by type in one assembly](docs/simulator/sim_feed_handler_proposal.md#option-1--route-by-type-in-one-assembly)
  - [Option 2 — Register child feeds with one replay source](docs/simulator/sim_feed_handler_proposal.md#option-2--register-child-feeds-with-one-replay-source)
- [Replay configuration and timing](docs/simulator/sim_feed_handler_proposal.md#replay-configuration-and-timing)
- [Delayed delivery](docs/simulator/sim_feed_handler_proposal.md#delayed-delivery)

## Market data delivery

### [docs/simulator/md_delay_channel.md](docs/simulator/md_delay_channel.md)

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

## Orders and executions

### [docs/simulator/paper_trading.md](docs/simulator/paper_trading.md)

- [Run](docs/simulator/paper_trading.md#run)
- [Event flow](docs/simulator/paper_trading.md#event-flow)
- [Model limits](docs/simulator/paper_trading.md#model-limits)

## Working notes

### [example_strategy.md](example_strategy.md)

- [2026-12-26 — Account manager and replay logging](example_strategy.md#2026-12-26--account-manager-and-replay-logging)
  - [Orders and balances](example_strategy.md#orders-and-balances)
  - [Logging and closing report](example_strategy.md#logging-and-closing-report)
  - [Valuation](example_strategy.md#valuation)
  - [Examples to review](example_strategy.md#examples-to-review)
  - [After review](example_strategy.md#after-review)

## Repository reference

### [CHANGELOG.md](CHANGELOG.md)

- [Unreleased](CHANGELOG.md#unreleased)

### [AGENTS.md](AGENTS.md)

### [CLAUDE.md](CLAUDE.md)

## Shared kit

### [docs/kit/README.md](docs/kit/README.md)

### [docs/kit/build.md](docs/kit/build.md)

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

### [docs/kit/conventions.md](docs/kit/conventions.md)

- [C++ identifiers](docs/kit/conventions.md#c-identifiers)
- [Files, directories, includes, modules, tests](docs/kit/conventions.md#files-directories-includes-modules-tests)
- [CMake names](docs/kit/conventions.md#cmake-names)
- [Enforcement](docs/kit/conventions.md#enforcement)

### [docs/kit/howto.md](docs/kit/howto.md)

- [A library](docs/kit/howto.md#a-library)
- [A module](docs/kit/howto.md#a-module)
- [An app](docs/kit/howto.md#an-app)
- [A unit test suite](docs/kit/howto.md#a-unit-test-suite)
- [Library usage integration tests](docs/kit/howto.md#library-usage-integration-tests)
- [A Python package](docs/kit/howto.md#a-python-package)
- [A dependency](docs/kit/howto.md#a-dependency)
- [An experiment](docs/kit/howto.md#an-experiment)
- [A release](docs/kit/howto.md#a-release)

### [cmake/kit/README.md](cmake/kit/README.md)

### [tools/kit/README.md](tools/kit/README.md)

### [docs/kit/agents.md](docs/kit/agents.md)

- [Build and test](docs/kit/agents.md#build-and-test)
- [Layout](docs/kit/agents.md#layout)
- [Adding code](docs/kit/agents.md#adding-code)
- [Rules](docs/kit/agents.md#rules)

### [docs/kit/new_repo.md](docs/kit/new_repo.md)

- [How the feature works](docs/kit/new_repo.md#how-the-feature-works)
- [One-time setup](docs/kit/new_repo.md#one-time-setup)
- [Creating a repo](docs/kit/new_repo.md#creating-a-repo)
- [Licensing](docs/kit/new_repo.md#licensing)
  - [Test creation locally](docs/kit/new_repo.md#test-creation-locally)
- [Per-repo settings](docs/kit/new_repo.md#per-repo-settings)
- [Keeping repos in sync](docs/kit/new_repo.md#keeping-repos-in-sync)

### [tools/kit/licenses/README.md](tools/kit/licenses/README.md)

## Summary

The simulated exchange and the strategy can see different books at the same
instant. The `sim_feeder` application in
[apps/sim_feeder/main.cpp](apps/sim_feeder/main.cpp) merges captures from
multiple exchanges in receive-time order. The delay channel in
[src/simulator/feed_delay_channel.cppm](src/simulator/feed_delay_channel.cppm)
delivers updates to the strategy at their recorded receive times. The paper
trading example in [apps/example_strategy/main.cpp](apps/example_strategy/main.cpp)
adds a separate delay for orders traveling back to the exchange.

### Document summaries

- [README.md](README.md)
  explains how to initialize the dependencies and run a build. Use it to prepare a checkout
  before trying a replay.
- [docs/README.md](docs/README.md)
  links to the guides on multi-exchange replay, delayed market data, paper
  trading and shared development tools.
- [docs/simulator/sim_feed_handler_proposal.md](docs/simulator/sim_feed_handler_proposal.md)
  compares routing records by type in a single assembly with registering a
  callback for each exchange. It explains how `nom::sim::feed_handler` matches
  streams to child feeds and how the simulator delays delivery.
- [docs/simulator/md_delay_channel.md](docs/simulator/md_delay_channel.md)
  explains why a complete book update travels as a batch and how pending events retain their
  instrument. The BTC and ETH example shows what happens when a different instrument advances
  the clock.
- [docs/simulator/paper_trading.md](docs/simulator/paper_trading.md)
  runs a limit order through the strategy, order manager, gateway and simulated exchange. Use
  the worked timing example to interpret a fill or cancellation and the model limits to
  understand what the replay can establish.
- [example_strategy.md](example_strategy.md)
  records pending changes to the paper trading guide. It covers balance
  reservations, replay logging and the closing profit and loss report.
- [CHANGELOG.md](CHANGELOG.md)
  lists unreleased changes to the simulator.
- [AGENTS.md](AGENTS.md)
  identifies the simulator’s direct dependency on the feed handler module and points
  contributors to the shared development rules.
- [CLAUDE.md](CLAUDE.md)
  directs Claude to the same repository instructions so contributors maintain one set of
  rules.
- [docs/kit/README.md](docs/kit/README.md)
  indexes the guides shared across Nomisma projects. Start here for questions about the build
  system or repository layout.
- [docs/kit/build.md](docs/kit/build.md)
  explains the toolchain, presets, tests and installation steps. Use it to reproduce a build
  or investigate a failed check.
- [docs/kit/conventions.md](docs/kit/conventions.md)
  sets the names and locations of C++ declarations, source files, modules and CMake targets.
- [docs/kit/howto.md](docs/kit/howto.md)
  gives step-by-step instructions for adding code, dependencies and tests, then preparing a
  release.
- [cmake/kit/README.md](cmake/kit/README.md)
  documents the CMake helpers and their arguments. Consult it when declaring targets or
  exporting a package.
- [tools/kit/README.md](tools/kit/README.md)
  lists the checks, Git hooks and maintenance scripts and explains when to run each one.
- [docs/kit/agents.md](docs/kit/agents.md)
  defines the common build, editing and verification rules that each repository imports into
  its agent instructions.
- [docs/kit/new_repo.md](docs/kit/new_repo.md)
  walks maintainers through creating a project, choosing its license and synchronizing shared
  files with the template.
- [tools/kit/licenses/README.md](tools/kit/licenses/README.md)
  explains which notices apply to the shared kit and project code. See
  [project_license.json](project_license.json) and [LICENSE](LICENSE) for this checkout.

## Proposed reading order

| Topic | Question to answer | Starting points |
| --- | --- | --- |
| [Getting started](#getting-started) | Where can I build the simulator and choose a replay example? | [README.md](README.md), [docs/README.md](docs/README.md) |
| [Multi-exchange replay](#multi-exchange-replay) | How does `sim_feeder` route records to the right exchange while preserving replay order? | [docs/simulator/sim_feed_handler_proposal.md](docs/simulator/sim_feed_handler_proposal.md) |
| [Market data delivery](#market-data-delivery) | Which instrument and book can a strategy see when a delayed update arrives? | [docs/simulator/md_delay_channel.md](docs/simulator/md_delay_channel.md) |
| [Orders and executions](#orders-and-executions) | Which book determines the fill price, and when does the strategy learn the result? | [docs/simulator/paper_trading.md](docs/simulator/paper_trading.md) |

The [working notes](#working-notes) cover pending updates to the paper trading guide.
For release notes and contributor instructions, see
[Repository reference](#repository-reference). The [shared kit](#shared-kit) covers
building, testing and maintaining a Nomisma project.

## Proposed changes to the structure

- Add a short comparison of the replay examples to [docs/README.md](docs/README.md).
  Show when the single-exchange pipeline in
  [apps/okx/sim_okx_feeder/main.cpp](apps/okx/sim_okx_feeder/main.cpp) is enough
  and how [apps/sim_feeder/main.cpp](apps/sim_feeder/main.cpp) uses
  [nom::sim::feed_handler](https://github.com/nomisma-labs/feed_handler/blob/master/src/feed_handler/sim/sim_feed_handler.cppm)
  to route several markets through one delay channel.
