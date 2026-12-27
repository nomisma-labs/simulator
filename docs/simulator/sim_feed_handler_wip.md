# Simulated feed handler work journal

<!-- SPDX-FileCopyrightText: 2026 Alexey Tkachenko -->
<!-- SPDX-License-Identifier: LicenseRef-Sustainable-Use-1.0 -->

## 2026-12-28 — Prototype paused

The `sim_feed_handler_wip` branch preserves the app and node for replay
with subscriptions grouped by exchange. The [prototype app][app] uses one
`nom::sim_feed_handler` node for capture replay, exchange parsers and native
order books. The existing `sim_feeder` app and `example_strategy` still use
the two-node assembly.

### Open design question

The prototype uses a [local `feed_holder`][children] to store exchange relays.
The [existing `feeds_holder`][holder] in `nom.feed_handler` is internal to
that module. It expects a `feed_handler<ParentTraits>*` owner and a
`feed_handler_config`. The prototype has a `sim_feed_handler` owner and
a `sim_feed_handler_config` containing the capture paths.

Can both parents use the existing holder while keeping replay and routing
separate? The local holder remains in this snapshot for comparison.

### Verification

All 11 CTest tests passed with Clang 22. A one-minute replay of 11 symbols
across five exchanges produced 15,054 updates. The output matched
`sim_feeder` byte for byte.

## Run the example

From the simulator repository with submodules initialized, run

```sh
cmake --preset clang
cmake --build --preset clang --target sim_feed_handler_app
export NOM_MD_DATA_DIR="$PWD/external/feed_handler/external/example_data"
build/clang/bin/sim_feed_handler --config build/clang/config/sim_feed_handler/sim_feed_handler.json
```

The executable prints one minute of delayed updates for two OKX spot symbols
and a Deribit perpetual. Add `--check-config` to validate subscriptions without
opening capture files. The CMake target for the app ends in `_app` because
the library already owns the `sim_feed_handler` target.

## Subscriptions and replay

In the [example configuration][config], `instruments` provides tick sizes,
lot sizes and stable IDs in array order. A subset of these instruments can
subscribe. Under `sim_feed_handler`, each exchange section maps qualified
symbols to capture folders containing `meta/index.json`. For example,
`/sim_feed_handler/okx_spot/okx_spot.BTC-USDT` names the folder for BTC-USDT.
Each symbol must match its exchange section and appear in `instruments`.
Symbols on one exchange share a parser and can share a capture folder.
Each instrument keeps its own book.

Set `/sim_feed_handler/run_speed` to `1` for real time or `2` for double speed.
Omitting it or setting it to `null` runs at full speed. The optional
`/sim_feed_handler/stop_after` accepts whole minutes or hours, such as `5m`
or `1h`. The cutoff includes records exactly that far from the first receive
timestamp. Use `--set /sim_feed_handler/stop_after=null` to replay all records.

## Event flow

The [handler][handler] owns a private `sim_feeder` and a [feed holder][children].
The holder constructs one `sim_exchange_feed_handler` relay per configured
exchange. On `app_start` the feeder reads the first record of every stream.
After startup, `ctx.run_feeder()` merges streams by receive timestamp and
breaks ties by instrument ID.

For each record the feeder calls `parent_->on_market_data(instr, record)`.
The parent selects the relay by the instrument's exchange, sets the child
context and passes the record to its parser. The parser consumes the
borrowed payload before the feeder reads the next record. This path
requires no callback registration or `sim_feed_input` node.

The child advances exchange time before publishing the new instrument and
receive time. Timers firing during that advance still see the previous feed
context. The [delay channel][delay] delivers normalized updates at their
recorded receive times. The final `feed_finished` flushes the last delivery.

[app]: ../../apps/sim_feed_handler/main.cpp
[config]: ../../apps/sim_feed_handler/config/sim_feed_handler.json
[handler]: ../../src/sim_feed_handler/sim_feed_handler_node.cppm
[children]: ../../src/sim_feed_handler/replay_feeds.cppm
[holder]: ../../external/feed_handler/src/feed_handler/detail/feeds_holder.cppm
[delay]: md_delay_channel.md
