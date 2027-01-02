# Changelog

Notable changes to this repo. The format follows [Keep a Changelog][format],
and versions follow [Semantic Versioning][semver]; how to release:
[docs/kit/build.md][versioning].

## [Unreleased]

- Use `feed_handler` v0.18.0 for timed replay and its `sim_core` v0.1.0 dependency
  for scheduling, timers and simulation lifecycle events. Keep the `nom_core` v0.9.1 minimum.
- Use `nom::sim::feed_handler` in `example_strategy` for multi-exchange replay.
  Remove the local `nom.sim_feed_handler` module and the raw `sync_sim_feeder` example.
- Export order events from `nom.order_manager` and remove the local `nom.simulator` module.
- Keep `sim_okx_feeder` for single-exchange replay. The multi-exchange `sim_feeder`
  now lives in `feed_handler` and accepts the [eight-feed configuration](docs/simulator/multi_exchange_replay.json).

[format]: https://keepachangelog.com/en/1.1.0/
[semver]: https://semver.org
[versioning]: docs/kit/build.md#versioning
