# example_strategy documentation journal

<!-- SPDX-FileCopyrightText: 2026 Alexey Tkachenko -->
<!-- SPDX-License-Identifier: LicenseRef-Sustainable-Use-1.0 -->

**Pending review.** Record documentation changes for `example_strategy` here.
Keep the repository guides and indexes unchanged until we review the journal together.

## 2026-12-26 — Account manager and replay logging

### Orders and balances

The [example assembly](apps/example_strategy/main.cpp) places
[nom::sim::account_manager](src/account_manager/account_manager.cppm)
between the order manager and the gateway. The exchange simulator handles
multiple markets. Each instrument has its own balances, even when two
instruments share an asset on the same exchange.

Update the event flow diagram and the module table in the paper-trading guide.

| Event | Path and effect |
| --- | --- |
| Delivered book | The account manager records the simulated book midpoint before the strategy receives the update. |
| Limit order | The order manager assigns an ID. The account manager reserves funds before forwarding the order to the gateway. |
| Insufficient funds | The account manager immediately returns `rejected` to the order manager. The request skips the gateway. |
| Execution report | The gateway delivers the report. The account manager settles it before the order manager updates the order and notifies the strategy. |

In the [example configuration](apps/example_strategy/config/example_strategy.json),
each qualified symbol under `account_manager.balances` needs `base_asset`,
`quote_asset`, `base_balance` and `quote_balance`. The strategy reads
`ctx.account(instrument_id)`. Available funds equal total minus locked.

- Buys lock limit price × quantity in quote currency. Sells lock the base quantity.
  The full amount must be available, including when other orders hold reservations.
- A buy for 2 BTC at a limit of 100 locks 200 USDT. A fill of 1 BTC at 99
  credits 1 BTC, debits 99 USDT and leaves 100 USDT locked.
- A cancellation request keeps the remaining reservation until confirmation.
  A rejected placement releases any reservation. A rejected cancellation keeps it.

**Demo assumptions.** All markets, including perpetuals, exchange base and quote
assets like spot markets. One unit of quantity represents one unit of the base
asset. The model omits margin, contract multipliers, fees and funding. The guide's
model limits should retain the queue-position limitation and drop the statement
that balances are unmodeled.

### Logging and closing report

| Log level | Replay output |
| --- | --- |
| `debug` | Includes accepted and cancelled orders in addition to the `info` messages. |
| `info` | Fills, rejections and one closing balance and P&L report. |
| `warn` | Suppresses the order and account messages above. |

The configured logger writes to the console or a file. Its prefix shows wall-clock
time. `sim_time` shows simulated UTC delivery time. `exchange_us` is the exchange
timestamp in microseconds since the Unix epoch. Local rejections use simulation
time for that field. `fill` gives execution price and quantity. On cancellation,
`remaining` gives the unfilled quantity.

Balances change throughout the replay. After the final gateway round trip,
`app_stop` logs the report once with `report=final`. Each asset shows initial,
total, locked and available funds. Resting orders keep their locks. All funds
count toward equity.

### Valuation

For each instrument, compare opening and closing equity in the quote asset.
Value the base inventory at the first and last valid midpoints delivered to
the strategy. Skip empty, locked and crossed books. If inventory needs a price
and no valid midpoint was delivered, both the instrument's `pnl` and
`total_pnl` are `unavailable`.

```text
pnl = (closing_quote + closing_base × last_mid
       − opening_quote − opening_base × first_mid) × conversion_rate
```

`account_manager.reporting_asset` sets the common currency for `pnl` and
`total_pnl`. Each other quote asset needs a positive fixed rate in
`account_manager.conversion_rates`. The reporting asset uses 1. Rates affect
the report only. With USD reporting, a rate of 0.99 converts 10 USDT to 9.90 USD.

### Examples to review

After building the app and setting `NOM_MD_DATA_DIR` as described in the
[run instructions](docs/simulator/paper_trading.md#run), try a one-minute replay.

```sh
build/dev/bin/example_strategy --config build/dev/config/example_strategy/example_strategy.json \
    --set /sim_feed_handler/stop_after=1m --set /log/level=info
```

- Switch to `--set /log/level=debug` to follow acceptances and cancellations.
- Append `--set /account_manager/balances/okx_perp.BTC-USDT-SWAP/quote_balance=0`
  to see local buy rejections. The strategy retries on each tradable OKX book
  update while the other instruments continue with their own funds.
- Append `--set /account_manager/conversion_rates/USDT=0.99` to check USD conversion.

### After review

- [Paper-trading guide](docs/simulator/paper_trading.md) — revise the run example,
  log fields, event flow, module table and model limits. Add a balances and P&L
  section with the reservation example and valuation rules.
- [Documentation index](docs/README.md) — mention balance configuration and P&L.
- [Table of contents](table_of_contents.md#orders-and-executions) — update the
  guide summary and link the new section once it exists.
