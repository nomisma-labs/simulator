# Multi-exchange replay

<!-- SPDX-FileCopyrightText: 2026 Alexey Tkachenko -->
<!-- SPDX-License-Identifier: LicenseRef-Sustainable-Use-1.0 -->

The [sim_feeder application][app] uses [nom::sim::feed_handler][handler] from
`nom.feed_handler` to replay several exchanges on one clock. Both this app
and the [synchronous feeder][sync] use the same replay node. Here, a
[delay channel][delay] holds each update until its recorded receive time.

## Run the example

From the simulator repository, replay the first minute of the eight streams
in the [sample configuration][config].

```sh
cmake --preset dev
cmake --build --preset dev --target sim_feeder
export NOM_MD_DATA_DIR="$PWD/external/feed_handler/external/example_data"
build/dev/bin/sim_feeder --config build/dev/config/sim_feeder/sim_feeder.json \
    --set /sim_feed_handler/stop_after=1m
```

The printer shows book updates, tickers and trades in delivery order.
Append `--check-config=view` to inspect the resolved configuration without
opening the captures.

## Routing designs

The application uses [option 2](#option-2--register-child-feeds-with-one-replay-source).
The [OKX replay application][replay] connects one file feeder to one exchange's
parser and native order book builder. To replay OKX and Deribit together, we
need to route each record to the right parser while preserving the order of
records across both exchanges.

[sim::file_feeder][feeder] already merges streams by receive time, breaking ties
in favor of the lower instrument ID. It selects the instrument before delivering
each record. Both options keep one merge and one pair of `feed_started` and
`feed_finished` events for a successful, nonempty replay.

### Option 1 — Route by type in one assembly

```mermaid
flowchart TB
    accTitle: Exchange tags select a parser in a flat assembly
    feeder["sim::file_feeder"] --> router["market_data router"]
    router -->|okx_spot tag| op["okx::feed_parser"]
    router -->|deribit_perp tag| dp["deribit::feed_parser"]
    op --> ob["okx::ob_builder"]
    dp --> db["deribit::ob_builder"]
    ob --> out["Platform events"]
    db --> out
```

The router reads `ctx.feed_instrument()->symbol.exchange` and selects a
compile-time tag. The OKX spot branch passes that tag alongside the record.

```cpp
relay::pass_response(this, exchange_tag<exchange::okx_spot>{}, record);
```

The matching parser's tagged `on_response` calls its existing
`on_response(const nom::event::market_data&)`. Exchange-specific native events
then select the corresponding builder.

The assembly includes a parser and builder for each supported protocol.
One pair can handle both spot and perpetual tags when the parser supports both.
The application can replay any subset of the compiled protocols. Adding a
protocol requires changing the assembly and the router.

The main integration work is in the shared context. Each parser currently
exposes `feed_data()`, and each builder exposes `curr_native_ob()` and
`get_native_ob(id)`. Tags resolve event delivery, but these names would still
collide. Each builder needs access to its own parser's data, and one context
owner must expose the native book vector for all instruments.

### Option 2 — Register child feeds with one replay source

```mermaid
flowchart TB
    accTitle: One replay node feeds a shared delay channel
    subgraph handler["nom::sim::feed_handler"]
        source["Internal sim_feeder"] -->|okx_spot callback| okx["OKX child"]
        source -->|deribit_perp callback| deribit["Deribit child"]
        okx -->|via bridge| out["Normalized events"]
        deribit -->|via bridge| out
    end
    out --> channel["feed_delay_channel"]
    channel -->|Book start and levels| builder["sim::ob_builder"]
    channel -->|Book finish, ticker or trade| printer["ob_printer"]
    builder -.->|curr_sim_ob| printer
```

The assembly selects exchanges with [nom::sim::feed_handler_traits][traits]
and `nom::sim::supported_feeds`. Each selected exchange with a capture
configuration gets a [child assembly][child] with its own parser and
native book builder.

1. During construction, `nom::sim::feed_handler` looks up each active child with
   `get_feed<Exchange>()` and binds a callback to its internal feeder.
2. For each record, the callback sets the child's instrument and receive
   time and calls `feed->respond(record)`. The feeder can reuse the input
   buffer once that call returns.
3. The child updates the native books owned by `nom::sim::feed_handler`. Its
   [bridge][bridge] publishes the instrument and receive time with the
   first normalized event of each update.

## Replay configuration and timing

Under `sim_feed_handler`, map each exchange to its symbols and capture
folders. For example, `/sim_feed_handler/coinbase_spot/coinbase_spot.BTC-USD`
selects the folder for the Coinbase spot capture. Several symbols can share
a folder. [Validation][validation] checks that each symbol belongs to its
exchange and appears in `instruments`. Additional instruments can remain unused.

At `app_start` the handler forwards the request to its children and opens
the streams. Startup fails if all streams are empty. The application calls
`ctx.run_feeder()` once. The feeder sends `feed_started` before the first
record and `feed_finished` after the last.

- `stop_after` limits all streams to a single interval from the first receive
  time. With a first record at 09:00 and `5m`, replay includes records through
  09:05, even for a stream starting at 09:03. Use whole minutes or hours.
  Omit the field or set it to `null` to include all records.
- `run_speed` controls wall-clock pacing. Use `1` for real time, `2` for
  double speed or `null` for full speed. The delay channel uses the same
  recorded timestamps at every speed.

## Delayed delivery

Each child advances `nom::sim::time_service` to the exchange timestamp
before changing the native book. This can release a pending update from
another exchange. The channel saves the instrument and receive time with
each update, so the [simulation book builder][sim] and printer see the
correct `current_instrument()` when its timer fires.

The native book can already contain later changes when the printer reads
`curr_sim_ob()`. The synchronous feeder can compare the two books immediately
after every update. The [delayed replay test][test] checks delivery order
and book contents at the recorded receive times. At `feed_finished`, the
clock drains deliveries through the last receive time before the printer
reports completion.

[app]: ../../apps/sim_feeder/main.cpp
[handler]: https://github.com/nomisma-labs/feed_handler/blob/master/src/feed_handler/sim/sim_feed_handler.cppm
[sync]: https://github.com/nomisma-labs/feed_handler/blob/master/apps/sim_feeder/README.md
[delay]: md_delay_channel.md
[replay]: https://github.com/nomisma-labs/feed_handler/blob/master/apps/okx/okx_feed_replay/main.cpp
[feeder]: https://github.com/nomisma-labs/feed_handler/blob/master/docs/feed_handler/file_feeder.md
[traits]: https://github.com/nomisma-labs/feed_handler/blob/master/src/feed_handler/sim/sim_traits.cppm
[child]: https://github.com/nomisma-labs/feed_handler/blob/master/src/feed_handler/sim/sim_exchange_feed_handler.cppm
[bridge]: https://github.com/nomisma-labs/feed_handler/blob/master/src/feed_handler/sim/sim_feed_handler_bridge.cppm
[config]: ../../apps/sim_feeder/config/sim_feeder.json
[validation]: https://github.com/nomisma-labs/feed_handler/blob/master/src/feed_handler/sim/sim_feed_handler_config.cppm
[sim]: https://github.com/nomisma-labs/feed_handler/blob/master/docs/feed_handler/sim_ob_builder.md
[test]: ../../tests/integration/sim_feeder_test.py
