# OKX replay and delayed market data

<!-- SPDX-FileCopyrightText: 2026 Alexey Tkachenko -->
<!-- SPDX-License-Identifier: LicenseRef-Sustainable-Use-1.0 -->

`sim_okx_feeder` replays OKX captures through the [delay channel][channel] in
`nom.feed_handler`. The native book reflects exchange activity. The simulated
book reflects the updates that have reached the strategy.

## Run

The [sample configuration][config] selects the first 20 records for BTC-USDT.
From the simulator repository, run the following commands.

```sh
cmake --preset dev
cmake --build --preset dev --target sim_okx_feeder
export NOM_MD_DATA_DIR="$PWD/external/feed_handler/external/example_data"
build/dev/bin/sim_okx_feeder --config build/dev/config/sim_okx_feeder/sim_okx_feeder.json
```

## Example pipeline in `sim_okx_feeder`

Read the [assembly declaration][app] from bottom to top for responses. The
relay selects the next node with a matching `on_response`. Solid arrows show
the data path and book access. Dashed arrows show clock and timer operations.

```mermaid
flowchart TB
    F["sim::file_feeder"] --> P["okx::feed_parser"]
    P -->|First event of a row| O["time_originator"]
    P -->|Levels and depth finish| N["okx::ob_builder"]
    O --> N
    O -. "update_time(orig_ts)" .-> T["time_service"]
    N -->|Normalized events| Q["feed_delay_channel"]
    N -->|Update| A["Native books"]
    Q -. "Arm for recv_ts" .-> T
    T -. "One callback per update" .-> Q
    Q -->|Book start and levels| S["sim::ob_builder"]
    Q -->|Finish, ticker or trade| R["ob_printer"]
    S -->|Write| B["Simulated books"]
    R -->|Read on finish| B
    classDef channel fill:#dbeeff,stroke:#24649a,color:#102d46
    class Q channel
    classDef book fill:#dcf5e9,stroke:#21816a,color:#144838
    class A,B book
```

The [file feeder][feeder] merges records by `recv_ts` and selects the source
instrument before handing each record to the parser. A record can contain
multiple rows. For each row, [time_originator][originator] calls
`ctx.update_time(orig_ts)` before forwarding the first event. Late rows
pass through at the current simulation time.

The [native builder][native] announces each book row before changing the book
and sends a finish when the row is complete. The assembly sets
`emit_ob_level_updates` to `true` to include individual level changes.
The [simulation builder][sim] consumes those events on delivery. The relay
routes the finish directly to the printer after the last level has been applied.

## Batch one logical update

The [event types][events] define the boundaries. Rows with the same receive
time, even within a single input message, remain separate updates.

| Logical update | Normalized sequence | Action on delivery |
| --- | --- | --- |
| Snapshot | `start_ob_snapshot` → levels → `finish_ob_update` | Clear the selected book, then apply the levels. |
| Incremental depth | `start_ob_update` → levels → `finish_ob_update` | Keep existing levels and apply the changes. |
| Ticker | `ticker` | Deliver the quote directly to the consumer. |
| Trade | `trade` | Deliver the trade directly to the consumer. |

Only the first event in each sequence carries `nom::distinct_event_tag`.
`detail::is_ob_event_header` also checks that the channel's `message` variant
can hold the event. This keeps raw parser events such as `okx::event::ticker`
out of the queue while accepting `nom::event::ticker`.

```mermaid
stateDiagram-v2
    state "Between updates" as Idle
    state "Collecting a book" as Open
    [*] --> Idle
    Idle --> Idle : Ticker or trade / enqueue immediately
    Idle --> Open : Book start / save header with count zero
    Open --> Open : Level / append and increment count
    Open --> Idle : Finish / enqueue completed header
```

The channel copies `ctx.feed_instrument()` and `ctx.feed_recv_ts()`
when it receives the first event. In [multi-exchange replay][multi], each
child of `nom::sim::feed_handler` advances exchange time first. Timers that
fire during that call still see the previous feed context in the parent.
The bridge publishes the new instrument and receive time on the first
normalized event.

A book header stays in `open_book_` until
the native builder sends `finish_ob_update`. Each `ob_level_update<Side>`
adds one level to the shared ring and increments the header's count. Its
quantity is the absolute resting quantity. Zero deletes the price. The
channel preserves the order of changes, including repeated edits to the
same price.

The incoming finish closes the batch. The channel generates a fresh
`finish_ob_update{}` on delivery, even when the count is zero. An empty
snapshot therefore clears the book and still notifies the strategy.
An 800-level snapshot takes **one timer callback** to relay all 802
notifications. No other timer can run between the header and finish.

## Two circular buffers, one delivery order

| Buffer | Initial slots | Contents of one slot |
| --- | ---: | --- |
| `headers_` | 128 | `recv_ts`, `instrument_ptr`, the first event and `level_count` |
| `levels_` | 1,024 | A buy or sell level update, including price and quantity |

Snapshots and incremental updates share the same storage. Tickers and trades
use a header only. The channel copies normalized values, including the
trade's ID string, so the parser can reuse its input. The instrument handle
is non-owning. The [instrument store][store] keeps the referenced instruments
alive through the final delivery.

**The next book header owns the next `level_count` unread levels.** The
producer finishes one batch before starting another, and the channel delivers
headers in first-in, first-out (FIFO) order across all symbols.

In this eight-slot illustration the first unread level is in slot 6.
The letters show which header owns each level. Only the headers store
instrument information.

```text
Header FIFO     [A BTC snapshot] [ETH trade] [B ETH update] [BTC snapshot]
level_count            3              0            2               0

Level ring       0       1       2       3      4      5      6       7
              [A ask] [B ask] [B bid] [free] [free] [free] [A bid] [A bid]
                                                              ↑
                                                           front()
Read order     A consumes 6 → 7 → 0      B consumes 1 → 2
```

The channel reads `front()` and pops one level at a time. The first
snapshot crosses the physical boundary, the trade consumes no levels,
and the final empty snapshot still clears BTC. No header stores a pointer
or offset into `levels_`, so its count remains valid if the ring grows
mid-batch. Interleaved unfinished books or reordered headers would break
this mapping.

### Why capacity grows independently

A burst of trades can fill the header ring while one large snapshot can
fill the level ring. Before pushing into a full `boost::circular_buffer`,
`grow_if_full` doubles its capacity with `set_capacity`. Otherwise the push
would overwrite the oldest unread entry. Both rings retain capacity after
delivery. Allocation failures propagate to the caller.

Growth moves the unread entries of that ring. In return, every later book
can reuse space previously occupied by a large snapshot. A pool of vectors
can retain a separate large allocation for each vector that held one.

The following storage comparison replays queue operations reconstructed
from OKX captures. The two peaks are independent. Retained slots measure
level capacity after one replay. The comparison pool cleared and reused
the most recently released vector.

| Feeds | Peak headers | Peak levels | Level slots retained by ring | Level slots retained by pool |
| --- | ---: | ---: | ---: | ---: |
| BTC spot | 306 | 811 | 1,024 | 1,536 |
| ETH spot | 128 | 800 | 1,024 | 1,024 |
| BTC and ETH spot | 434 | 1,611 | 2,048 | 3,072 |
| BTC and ETH perpetuals | 1,086 | 5,058 | 8,192 | 16,128 |
| All four | 568 | 2,455 | 4,096 | 13,312 |

The measurements used `example_data` at `d184a4b`, captures
`okx-spot-20261208-013645-781` and `okx-perp-20261208-013645-781`, with
GCC 16.0.1 and Boost 1.90. Each row represents a separate replay. An
additional feed can advance the shared clock sooner and reduce the backlog.

## Delivery and instrument context

The instrument store assigns each instrument an ID. Both builders index
their own array of books by that same ID. The channel selects the ID
indirectly by publishing the handle saved on the header.

| Context | Native side | Strategy side |
| --- | --- | --- |
| Selection | `feed_instrument()` from the current input record | `current_instrument()` from the front header |
| Book | `curr_native_ob()` | `curr_sim_ob()` |
| Event time | Recorded `feed_recv_ts()` | `current_time()` when the callback runs |

1. When the first completed header enters an empty queue, arm the timer
   for its `recv_ts`. Subsequent arrivals wait behind it.
2. At callback entry, copy the front header's instrument to
   `delivered_instrument_` **before** relaying the first event. A snapshot
   needs this selection immediately because the first action clears a book.
3. For a book, relay exactly `level_count` levels and a finish under the
   same selection. For a trade or ticker, the first event completes delivery.
4. Pop the header. If one remains, rearm for its `recv_ts` and return control
   to the scheduler, even for an equal or overdue deadline.

The channel publishes the instrument once per callback. Delivery is
sequential, so the selection stays in place until the next callback.
`current_instrument()` becomes valid on the first delivery. A strategy
timer that needs a specific symbol should call `get_sim_ob(id)`.

### Who advances time

The [time service][time] in `nom.sim_core` starts the clock on
`nom::event::sim::started`. Each row advances the clock to its exchange
timestamp. The [scheduler][scheduler] runs timers strictly before that time
and keeps the clock unchanged for a late row.

The relay delivers `nom::event::sim::finished` directly to the time service.
It runs timers through the later of `end_time` and the current simulation
time, including updates due at the cutoff. The printer receives those
updates before `run_feeder()` returns.

## Worked example with BTC and ETH

A single BTC feed always selects BTC on both sides. With two feeds, an
incoming ETH row can advance the clock far enough to deliver pending BTC
updates. Using `feed_instrument()` during delivery would then clear or
modify the ETH book with BTC levels.

This example uses `okx_spot.BTC-USDT` and `okx_spot.ETH-USDT` from the
8 December spot capture listed above. Times are milliseconds after 01:36:46 UTC
on that date. The first five headers below are queued when the feeder selects
the last row. Both tickers arrived with older exchange times, so the
clock is still at 307 ms.

| Input row | `orig_ts` | `recv_ts` | Levels |
| --- | ---: | ---: | ---: |
| ETH snapshot | 205 | 315.413 | 800 |
| BTC snapshot | 207 | 389.946 | 800 |
| BTC depth update | 307 | 389.997 | 11 |
| ETH ticker | 269 | 390.002 | 0 |
| BTC ticker | 272 | 390.006 | 0 |
| ETH depth update | 405 | 440.148 | 1 |

The first five headers account for **1,611 unread levels**. The level ring
grew from 1,024 to 2,048 slots during the BTC snapshot. Advancing to 405 ms
delivers all five updates. Only then does the native builder process the
new ETH row. The channel queues that update for 440.148 ms.

```mermaid
sequenceDiagram
    participant T as time_service
    participant Q as feed_delay_channel
    participant S as sim::ob_builder
    participant P as ob_printer
    Note over T,P: feed_instrument() stays ETH during update_time(405 ms)
    T->>Q: 315.413 ms
    Q->>S: ETH snapshot and 800 levels
    Q->>P: ETH finish
    T->>Q: 389.946 ms
    Q->>S: BTC snapshot and 800 levels
    Q->>P: BTC finish
    Note over S,P: ETH still shows the snapshot delivered at 315.413 ms
    T->>Q: 389.997 ms
    Q->>S: BTC update and 11 levels
    Q->>P: BTC finish
    T->>Q: 390.002 ms
    Q->>P: ETH ticker
    T->>Q: 390.006 ms
    Q->>P: BTC ticker
    Note over T,P: Clock reaches 405 ms. Input resumes with the ETH update.
```

### Reading consistent books

The [example printer][app] reads `curr_sim_ob()` at each finish. The book
formats prices and quantities using its instrument's tick and lot sizes.
Tickers and trades use `current_instrument()->format`.

For a cross-symbol view, read every simulated book by its store-issued ID
inside the same finish handler. Each book shows its latest delivered state.
At the BTC snapshot finish the BTC best bid is `46814.6` and the ETH best
bid is still `1433.90` from the earlier ETH snapshot.

```cpp
void on_response(const nom::event::finish_ob_update&) const
{
    const auto& ctx = nom::ctx(this);
    std::cout << nom::clock::format_utc(ctx.current_time()) << " after " << ctx.current_instrument()->symbol << '\n';
    for (const auto& instrument : ctx.instruments())
        std::cout << "  " << ctx.get_sim_ob(instrument.id) << '\n';
}
```

To track the last update time per instrument, save `ctx.current_time()`
under `ctx.current_instrument()->id` at each finish. Both book accessors
return live references, so copy any values needed after the callback.

## Verification

The four-feed capture produced 82,987 logical deliveries, including
23,882 book finishes. The batched and per-notification implementations
printed identical output. On the two spot feeds, the example handler
above showed each book's latest delivered state at all 11,895 finishes.

- [Channel tests][channel-tests] step the scheduler one callback at a time,
  check instrument selection, empty snapshots and repeated prices, and
  force wraparound and growth while another symbol's levels are pending.
- [Clock tests][clock-tests] cover equal deadlines, late rows, timers that
  rearm at the cutoff and the final clock tick.
- [Replay test][replay-test] checks the printed books, trades and tickers
  for two instruments with different price and quantity precision.
- [Multi-exchange test][multi-test] checks delivery while a second exchange
  advances the clock and the final book is still queued.

[channel]: https://github.com/nomisma-labs/feed_handler/blob/v0.18.0/docs/feed_handler/feed_delay_channel.md
[app]: ../../apps/okx/sim_okx_feeder/main.cpp
[config]: ../../apps/okx/sim_okx_feeder/config/sim_okx_feeder.json
[multi]: https://github.com/nomisma-labs/feed_handler/blob/v0.18.0/apps/sim_feeder/README.md#replay-assembly
[feeder]: https://github.com/nomisma-labs/feed_handler/blob/v0.18.0/src/feed_handler/sim/file_feeder.cppm
[originator]: https://github.com/nomisma-labs/feed_handler/blob/v0.18.0/src/feed_handler/sim/time_originator.cppm
[native]: https://github.com/nomisma-labs/feed_handler/blob/v0.18.0/src/feed_handler/okx/okx_ob_builder.cppm
[sim]: https://github.com/nomisma-labs/feed_handler/blob/v0.18.0/src/feed_handler/ob/sim/sim_ob_builder.cppm
[events]: https://github.com/nomisma-labs/feed_handler/blob/v0.18.0/src/feed_handler/ob_events.cppm
[store]: https://github.com/nomisma-labs/market/blob/v0.1.1/src/market/instrument_store.cppm
[scheduler]: https://github.com/nomisma-labs/sim_core/blob/v0.1.0/docs/sim_core/README.md#event-scheduler
[time]: https://github.com/nomisma-labs/sim_core/blob/v0.1.0/docs/sim_core/README.md#simulation-lifecycle
[channel-tests]: https://github.com/nomisma-labs/feed_handler/blob/v0.18.0/tests/unit/feed_delay_channel/feed_delay_channel_test.cxx
[clock-tests]: https://github.com/nomisma-labs/sim_core/blob/v0.1.0/tests/unit/time_service/time_service_test.cxx
[replay-test]: ../../tests/integration/sim_okx_feeder_test.py
[multi-test]: https://github.com/nomisma-labs/feed_handler/blob/v0.18.0/tests/unit/feed_delay_channel/replay_test.cxx
