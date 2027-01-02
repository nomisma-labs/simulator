# Multi-exchange paper trading

<!-- SPDX-FileCopyrightText: 2026 Alexey Tkachenko -->
<!-- SPDX-License-Identifier: LicenseRef-Sustainable-Use-1.0 -->

[example_strategy][app] replays BTC perpetuals from OKX, HTX and Crypto.com on one
simulation clock. OKX and HTX quote in USDT. The Crypto.com capture uses BTCUSD-PERP
quoted in USD. The demonstration strategy treats each book independently.

It places one minimum-size limit buy per instrument at the best bid. It cancels
when that bid moves or the book becomes empty, locked or crossed. After a
terminal report it waits for the next complete book before placing another order.

## Run

From the simulator repository, point `NOM_MD_DATA_DIR` at the folder containing
the captures named in the [example configuration][config].

```sh
cmake --preset dev
cmake --build --preset dev --target example_strategy -j1
export NOM_MD_DATA_DIR="$PWD/external/feed_handler/external/example_data"
build/dev/bin/example_strategy --config build/dev/config/example_strategy/example_strategy.json
```

Append `--set /sim_feed_handler/stop_after=1m` to replay just the first minute.
Replay runs at full speed by default. Use `--set /sim_feed_handler/run_speed=1`
for real time or `--set /sim_feed_handler/run_speed=2` for double speed.

Each line starts with the UTC time when the strategy receives the report.
`exchange_us` gives the exchange event time in microseconds since the Unix epoch.
`fill` gives the price and quantity of that execution. On cancellation,
`remaining` is the unfilled quantity that was cancelled.

## Event flow

```mermaid
flowchart LR
    subgraph handler ["nom::sim::feed_handler"]
        F[Capture streams] -->|Route by exchange| P
        P[Exchange parser] --> T[time_originator] --> B[Native book]
    end
    B -->|Completed books and trades| X[Exchange simulator]
    B -->|Headers, levels and tickers| D[feed_delay_channel]
    X -->|Forward market data| D
    D --> S[Simulated book] -->|Book complete| A[Strategy]
    A -->|Place or cancel| M[Order manager]
    M -->|Requests| G[order_delay_channel]
    G -->|request_us| X
    X -->|Execution reports| G
    G -->|response_us| M
    M -->|Order updates| A
```

The [market data channel][md] delivers each book at its recorded receive time.
The exchange sees the native book before delivery. For example, the strategy
sees a bid of 100 at 1 ms and sends a buy. The native ask falls to 99 at
2 ms. With a 1.5 ms request delay the order reaches the exchange at 2.5 ms
and fills at 99. The strategy sees the changed book at 3 ms. The [replay
test][test] checks this sequence with a second instrument advancing the clock.

| Module | Responsibility |
| --- | --- |
| [nom.strategy][strategy] | Read `curr_sim_ob()` on book completion and track the active bid for each instrument. |
| [nom.order_manager][manager] | Allocate IDs, track outstanding quantities and pending cancellations, and publish order snapshots. |
| [nom.order_gateway][gateway] | Queue requests and reports independently in FIFO order. Each direction uses one timer even at zero delay. |
| [nom.exchange_simulator][exchange] | Match against `get_native_ob(instrument_id)` at arrival and process later book updates and trades. |

`nom.order_manager` exports the [order events][events] that carry values across
timer callbacks. The manager applies each report before notifying the strategy.
A partial fill leaves a pending cancellation in place. If the last fill beats the
cancellation, a late cancel rejection cannot reopen the order.

## Model limits

- Incoming orders sweep visible levels through the limit price. Remaining size
  rests in price and arrival order. A resting order fills at its own price.
  An unchanged book level cannot supply the same quantity twice.
- A public trade can fill resting orders on the opposite side of the taker.
  The model treats trades and depth changes independently. It does not estimate
  queue position among other market participants, fees or account balances.
- At end of input the gateway allows one round trip for the last market data
  decisions. It reports an error if messages remain in transit. Resting paper
  orders expire with the simulation without a synthetic cancellation.

[app]: ../../apps/example_strategy/main.cpp
[config]: ../../apps/example_strategy/config/example_strategy.json
[md]: md_delay_channel.md
[test]: ../../tests/integration/example_strategy_test.py
[strategy]: ../../src/strategy/strategy.cppm
[manager]: ../../src/order_manager/order_manager.cppm
[gateway]: ../../src/order_gateway/order_gateway.cppm
[exchange]: ../../src/exchange_simulator/exchange_simulator.cppm
[events]: ../../src/order_manager/order_events.cppm
