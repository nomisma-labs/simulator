# Documentation

- [Strategy API demo][api] runs a strategy on an OKX perpetual. The browser shows
  the order book, execution reports, balances and P&L and lets you stop and restart quoting.
- [Multi-exchange paper trading][paper] follows a limit order from `example_strategy`
  through the gateway to the simulated exchange.
- [OKX replay][okx] shows how `sim_okx_feeder` delivers books, trades and tickers
  at their recorded receive times.
- [Multi-exchange replay][replay] uses `sim_feeder` from `feed_handler`. Its `--config`
  option accepts the [eight-feed configuration][config] for Deribit, Coinbase,
  Crypto.com and HTX spot and perpetual markets.
- [Build and development guides][kit] cover the shared Nomisma tools and conventions.

[api]: ../apps/strategy_api/README.md#start-the-demo
[paper]: simulator/paper_trading.md
[okx]: simulator/md_delay_channel.md
[replay]: https://github.com/nomisma-labs/feed_handler/blob/v0.18.0/apps/sim_feeder/README.md
[config]: simulator/multi_exchange_replay.json
[kit]: kit/README.md
