# Proposal for replaying multiple exchanges in one simulation

<!-- SPDX-FileCopyrightText: 2026 Alexey Tkachenko -->
<!-- SPDX-License-Identifier: LicenseRef-Sustainable-Use-1.0 -->

The [sim_feeder application][app] implements [option 2](#option-2--register-child-feeds-with-one-replay-source).
One [replay source][source] merges captures by receive time and sends each
record to the child feed registered for its exchange.

The [OKX replay application][replay] connects one file feeder to one exchange's
parser and native order book builder. To replay OKX and Deribit together, we
need to route each record to the right parser while preserving the order of
records across both exchanges.

[file_feeder][feeder] already merges streams by receive time, breaking ties
in favor of the lower instrument ID. It selects the instrument before delivering
each record. Both options keep one merge and one pair of `feed_started` and
`feed_finished` events for a successful, nonempty replay.

## Option 1 — Route by type in one assembly

```mermaid
flowchart TB
    accTitle: Exchange tags select a parser in a flat assembly
    feeder["file_feeder"] --> router["market_data router"]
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

## Option 2 — Register child feeds with one replay source

```mermaid
flowchart TB
    accTitle: The replay source dispatches each record to one registered child feed
    source["File feeder with registered callbacks"] -->|okx_spot callback| okx
    source -->|deribit_perp callback| deribit
    subgraph handler["nom::feed_handler"]
        okx["OKX child<br/>feed_parser → ob_builder"] -->|via bridge| parent["Parent relay"]
        deribit["Deribit child<br/>feed_parser → ob_builder"] -->|via bridge| parent
    end
    parent --> out["Platform events"]
```

Use the [supported_feeds trait][traits] to select a family of simulated
exchange handlers. Each configured exchange gets a child assembly with its own
parser and builder. A replay input node takes the live subscriber's place.

1. During construction, each child's [sim_feed_input][input] registers a
   callback under its exchange. The source checks the routes at `app_start`.
2. For each record, the source calls the selected callback synchronously with
   the instrument and `market_data`. The child exposes the selected instrument
   through `feed_instrument()` before delivering the record to its parser.
3. The builder updates the native book owned by [nom::feed_handler][handler].
   The child's [bridge][bridge] provides access to those books and forwards
   platform events to the parent with the current instrument and receive time.

This keeps each parser's context local. The callbacks remain registered for
the lifetime of the assembly.

### Replay configuration and timing

In the [application configuration][config], add an entry under `feed_handler`
for each exchange. An empty object enables the child. Under `sim_feeder`, map
each qualified symbol to its capture folder. Several symbols can share a
folder. [Validation][validation] checks that each symbol appears in
`instruments` and that the input exchanges match the enabled children.
Additional instruments can remain unused.

`sim_feeder` and `file_feeder` share the per-symbol reader. Each runs its own
replay loop. At `app_start`, `sim_feeder` closes registration, checks the
routes and opens the streams. Startup fails if all streams are empty.
After startup the application calls `ctx.run_feeder()` once. The feeder sends
`feed_started` before the first record and `feed_finished` after the last.

Replay starts with the first record so each book receives its initial
snapshot. To limit replay, set `stop_after` to a positive whole number of
minutes or hours, such as `5m` or `2h`. All streams share one cutoff. If the
first record arrives at 09:00 and `stop_after` is `5m`, replay ends at 09:05
for every stream, including one that starts at 09:03. The feeder includes
records at the cutoff. Omit `stop_after` or set it to `null` to replay all
records.

## Recommendation for review

Start with option 2. It keeps the exchange parsers and builders unchanged
and lets `nom::feed_handler` own all native books, as it does for live feeds.
Reuse the file feeder's merge logic and deliver records through the registered
callbacks. This leaves `nom::feed_handler` as the sole provider of
`feed_instrument()` in the parent context.

In either design, one [simulation book builder][sim] reconstructs separate
books from the platform events. For a first check, interleave OKX spot and
Deribit perpetual captures, including records with equal receive times.
Verify that the merged order follows the feeder's tie rule, each native book
matches its simulated book after every update, and each instrument produces
the same events as in its standalone replay.

[app]: ../../apps/sim_feeder/main.cpp
[source]: ../../src/sim_feed_handler/sim_feeder.cppm
[replay]: ../../external/feed_handler/apps/okx/okx_feed_replay/main.cpp
[feeder]: ../../external/feed_handler/docs/feed_handler/README.md#feed-replay-workflow
[traits]: ../../external/feed_handler/src/feed_handler/traits.cppm
[input]: ../../src/sim_feed_handler/sim_feed_input.cppm
[handler]: ../../external/feed_handler/src/feed_handler/feed_handler.cppm
[bridge]: ../../src/sim_feed_handler/sim_feed_handler_bridge.cppm
[config]: ../../apps/sim_feeder/config/sim_feeder.json
[validation]: ../../apps/validate_sim_feeds.h
[sim]: ../../external/feed_handler/docs/feed_handler/README.md#simulation-book
