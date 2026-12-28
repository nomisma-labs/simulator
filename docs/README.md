# Documentation

- [Multi-exchange replay][replay] compares two routing designs and explains
  how `sim_feeder` sends each record to the child feed for its exchange.
- [Multi-exchange paper trading][paper] shows how to run `example_strategy`, follow a limit order
  through the gateway and interpret fills and cancellations.
- [Market data delay channel][md-delay] covers the `sim_okx_feeder` pipeline, order book
  batching, circular buffers and instrument selection during delayed delivery.
- [kit/][kit]: the docs every Nomisma repo shares: build, conventions, recipes, new repos
  and syncing, and the agent rules.

[replay]: simulator/sim_feed_handler_proposal.md
[paper]: simulator/paper_trading.md
[md-delay]: simulator/md_delay_channel.md
[kit]: kit/README.md
