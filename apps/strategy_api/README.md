# Strategy WebSocket prototype

<!-- SPDX-FileCopyrightText: 2026 Alexey Tkachenko -->
<!-- SPDX-License-Identifier: LicenseRef-Sustainable-Use-1.0 -->

The C++ [server](poc_server/main.cpp) runs a controllable best-bid strategy on a single
recorded OKX BTC-USDT perpetual. The [C++ console client](poc_client/main.cpp) and
[Python web client](web_client/__main__.py) subscribe to the book the strategy sees,
its execution reports, account and status. The prototype uses loopback without
TLS or authentication. Any local client can control this simulated strategy.

## Start the demo

After the [C++ build](#run) and [Python setup](#web-client), run
[demo.py](demo.py) from the simulator repository.

```sh
./apps/strategy_api/demo.py
```

Open the HTTP address printed by `web_client`. The launcher runs `poc_server`
in the background and keeps the monitor in the foreground. The final snapshot
stays visible after a successful replay. **Ctrl+C** stops the demo.

The launcher finds the local `.venv` automatically and uses the `dev` build.
It defaults `NOM_CONFIG_DIR` to `../config` and `NOM_MD_DATA_DIR` to the bundled
example data if unset. If either default port (8766 or 8765) is busy, the
launcher requests a free port for that process. Use `--preset` for a different
build, `--http-port` for a fixed browser port and `--set` for server overrides.

```sh
./apps/strategy_api/demo.py --set /sim_feed_handler/stop_after=1m --set /sim_feed_handler/run_speed=2
```

## Run

From the simulator repository, use the usual toolchain plus the Cap’n Proto C++
library, CMake package and compiler (`capnp` and `capnpc-c++`). CMake generates
bindings from [strategy.capnp](strategy.capnp) in the build tree. Without Cap’n
Proto, CMake skips the strategy API apps.

```sh
cmake --preset dev
cmake --build --preset dev --target strategy_api -j2
export NOM_CONFIG_DIR=../config
export NOM_MD_DATA_DIR="$PWD/external/feed_handler/external/example_data"
build/dev/bin/poc_server
```

The `strategy_api` target builds both C++ apps and copies the [server configuration](poc_server/config/poc_server.json)
to `build/dev/config/poc_server/poc_server.json`. The server resolves a relative
`NOM_CONFIG_DIR` from its executable directory. Run `build/dev/bin/poc_server --check-config`
to see the selected file.

From another terminal in the same directory, follow the replay or print all levels
for just ten snapshots.

```sh
build/dev/bin/poc_client
# Or
build/dev/bin/poc_client --full --count 10
```

Replay starts immediately, continues across disconnects and ends at the last
record. Append `--set /sim_feed_handler/stop_after=1m --set /sim_feed_handler/run_speed=2` to
the server command to play one minute in 30 seconds. The server
defaults to real time. Change the port with `--set /port=9000` on the server and
`--port 9000` on either client.

## Web client

The web client and stream test share one Python project in this directory.
[pyproject.toml](pyproject.toml) declares the dependencies and the `web_client`
command. Use Python 3.11+ with `venv` and `pip` (on Ubuntu, install `python3-venv`).

From the simulator repository, set up the environment once.

```sh
cd apps/strategy_api
python3 -m venv .venv
source .venv/bin/activate
python -m pip install -e .
```

The editable install picks up changes to Python, the schema and browser assets
directly from the checkout. In a new terminal at the simulator root, activate
the environment and launch the monitor.

```sh
source apps/strategy_api/.venv/bin/activate
web_client
```

Open [http://127.0.0.1:8765/](http://127.0.0.1:8765/).
Start the monitor before `poc_server` to follow the run from the beginning.

Use `--host` and `--port` to select the strategy WebSocket, and `--http-port` to
change the local browser port. The monitor reconnects automatically. It keeps
the last snapshot visible after the replay ends and resets on a new `runId`.

- Trading starts automatically. **Stop strategy** blocks new bids and requests
  cancellation of the outstanding order. The state is `stopping` until the order
  settles, including any fills during cancellation. **Start strategy** resumes
  quoting on the next tradable book. All tabs control the same run.
- While stopped, book updates and valuation continue. Inventory, cash and order
  sequence carry over. The controls are disabled during a command, while
  disconnected and after replay ends.
- The account summary shows total P&L, equity, quote cash and base inventory.
  The balance table breaks down locked and available funds for each asset.
  The simulator uses spot-style balances even for this perpetual. Fees,
  funding, margin and contract multipliers are outside this model.
- The chart plots mid-price on the left axis and total P&L on the right. Both
  use the same 10, 30 or 60 seconds of simulated book time. Hover over or tap
  a point to see both values. A missing value leaves a gap in its line.
- The book shows size bars relative to the largest displayed level on either side.
- Order flow lists the latest 128 reports, newest first. Fill rows show fill price
  and size. Other rows show the original limit and size. Select a row to see all
  fields, including the delivery and exchange timestamps in UTC. The event
  filter applies to the latest reports as they arrive.
- The missing report count measures gaps in the upstream sequence, including
  history already unavailable when the client connected. Dropping old reports
  from the local window does not increase the count.

One Python process shares one streaming connection across browser tabs.
It loads [strategy.capnp](strategy.capnp) with `pycapnp` and builds a bounded
[view](web_client/monitor.py) in memory. The browser receives JSON snapshots
through Server-Sent Events at `GET /api/v1/stream` (event `snapshot`).
`GET /api/v1/snapshot` returns the same view once. The `history` field holds up
to 600 distinct `[bookTimeUs, mid, pnl]` samples. The timestamp is in Unix
microseconds. Mid-price and P&L are decimal strings or `null` if unavailable.
A later snapshot for the same book time replaces the last sample. HTTP binds to loopback.
The gateway accepts same-origin JSON at `POST /api/v1/commands`. Supply the
current `runId` as a string, a unique `requestId` and `kind` set to
`startStrategy` or `stopStrategy`. Only these two operations are exposed to the browser.

## Stream contract

Connect to `ws://127.0.0.1:8766/`. The server pushes one binary WebSocket message
every 100 ms of wall time. Each payload holds one unpacked `Snapshot` with
[Cap’n Proto stream framing](https://capnproto.org/encoding.html#serialization-over-a-stream).
The client sends no subscription message. There is no RPC layer.

- Replace both sides of the book on each snapshot. Each side contains up to 10
  levels, best first. Prices and sizes are decimal strings in the instrument’s
  display precision. `bookTimeUs` is the simulated delivery time of the latest
  complete book. A quiet market can repeat a book across revisions.
- `starting` precedes the first book. `trading` means the book satisfies the
  strategy's quoting condition. An empty side, nonpositive bid, locked or crossed
  book, or a binding position limit gives `nonTradable`. A valid book can still
  lead to rejected orders.
  The last update reports `finished` or `failed` before the server closes.
- `account.base` and `account.quote` each carry `asset`, `total`, `available` and
  `locked`. Equity includes locked funds. Cash plus inventory at the last valid
  midpoint gives equity in quote units. The reporting conversion rate applies
  to equity and to the account manager's change in value since the first mark
  (`pnl`). Both are decimal strings in `reportingAsset`. An absent valuation
  means the required mark is unavailable.
- `revision` counts publication ticks within a `runId`. Order `seq` counts
  individual reports starting at 1. `orderId` correlates acceptance, fills,
  cancellation or rejection. `timeUs` and `exchangeUs` are simulated delivery
  and exchange times in Unix microseconds. A fill gives its own price and size.
- On connection, `orders` contains the latest 128 reports or fewer. Later
  messages carry only new reports, oldest first. `lastOrderSeq` stays unchanged
  when there are none. On reconnect, deduplicate by `(runId, seq)`. If the next
  sequence exceeds the previous one by more than one, history was lost.
  The prototype has no durable journal.

The [monitor](poc_server/telemetry.cppm) copies a fixed-depth view and the bounded
order history into a single-producer, single-consumer buffer. The
[network thread](poc_server/websocket.cpp) samples it once per tick with viewers,
[encodes](poc_server/telemetry.cpp) each viewer's update and handles socket I/O.
A pending write skips intermediate samples for that viewer. The next sample
includes intervening reports within the retention limit.

## Control contract

Use `ws://127.0.0.1:8766/control` on the same port as the stream. Send one
unpacked binary [Request](strategy.capnp) and read one `Response` per operation.
The connection can be reused. The snapshot stream at `/` remains read-only.

Use the observed `runId` and a unique `requestId` (1–128 bytes). Mutations
take effect on the replay thread at a book boundary. A reply of `applied`
acknowledges the change. Follow `Snapshot.status` to see when cancellation
completes. One mutation can be pending at a time. A second request can
receive `busy`. If the outcome is unknown, retry the identical message with
the same ID. The server retains the last 128 completed mutation results per run.

| Operation | Request value | Successful reply |
|---|---|---|
| `startStrategy` | Void | `applied` |
| `stopStrategy` | Void | `applied` |
| `getStrategyConfig` | Void | `configJson` and `configVersion` |
| `setStrategyConfig` | `expectedVersion` and `fields` | `applied` and the new `configVersion` |

Configuration is available only through the local control socket. Each field
has a JSON Pointer `path` and a `valueJson` string containing one JSON value.
The example starts with the instrument minimum as `/order_size` and no
`/limits/max_position` cap. The current configuration looks like this.

```json
{"order_size": 0.01, "limits": {"max_position": null}}
```

Order size must meet the minimum and align with the lot size. A non-negative
position limit is in base units and blocks a bid that could take inventory
above it. Set it to JSON `null` to clear the cap. Reducing the limit never
liquidates inventory. A size change cancels a mismatched quote before replacing it.

The server validates all replacements against one candidate. Unknown paths,
duplicate paths, invalid values and stale versions leave the state unchanged.
A successful edit advances `configVersion` once. Changes last for this run
only. Server settings, account configuration and files remain untouched.
See [control_test.py](control_test.py) for a Python example.

## Checks

The [view tests](web_client/monitor_test.py) exercise the binary decoder, quote
precision, bounded history, gaps and reconnects. The [interoperability test](stream_test.py)
starts both C++ programs and checks book depth, balances, equity, P&L and order
sequence. The [control test](control_test.py) exercises cancellation, restart,
configuration updates and retries. Run them from the simulator repository with `NOM_MD_DATA_DIR` set as above.

```sh
source apps/strategy_api/.venv/bin/activate
python -m unittest strategy_api.web_client.monitor_test
python -m strategy_api.stream_test
python -m strategy_api.control_test
```
