# Changelog

Notable changes to this repo. The format follows [Keep a Changelog][format],
and versions follow [Semantic Versioning][semver]; how to release:
[docs/kit/build.md][versioning].

## [Unreleased]

- Resolve ambiguous allocation functions in the event scheduler on macOS with Clang 22.
- Pin `feed_handler` v0.16.0 and require `nom_core` v0.9.1.
- Use `nom::sim::feed_handler` from `nom.feed_handler` in `sim_feeder` and
  `example_strategy`. Both apps keep delayed delivery and now read exchange
  captures, `stop_after` and `run_speed` from one `sim_feed_handler` section.
- Remove the local `nom.sim_feed_handler` module and the raw `sync_sim_feeder` example.

[format]: https://keepachangelog.com/en/1.1.0/
[semver]: https://semver.org
[versioning]: docs/kit/build.md#versioning
