# Changelog

Notable changes to this repo. The format follows [Keep a Changelog][format],
and versions follow [Semantic Versioning][semver]; how to release:
[docs/kit/build.md][versioning].

## [Unreleased]

- Resolve ambiguous allocation functions in the event scheduler on macOS with Clang 22.
- Require `nom_core` v0.9.1 for macOS builds.
- Pin `feed_handler` v0.14.2 and enable level updates in assemblies that use
  `sim_ob_builder`.

[format]: https://keepachangelog.com/en/1.1.0/
[semver]: https://semver.org
[versioning]: docs/kit/build.md#versioning
