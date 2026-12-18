# SPDX-FileCopyrightText: 2026 Alexey Tkachenko
# SPDX-License-Identifier: LicenseRef-Sustainable-Use-1.0

import json
import subprocess
import sys
from pathlib import Path
from tempfile import TemporaryDirectory


def record(ms, channel, action=None, **fields):
    row = {"ts": str(3_610_000 + ms - 1), **fields}
    message = {"arg": {"channel": channel}, "data": [row]}
    if action:
        message["action"] = action
    return f"{3_610_000_000 + ms * 1000} {json.dumps(message)}\n"


def check_replay(binary, session):
    btc, eth = "okx_spot.BTC-USDT", "okx_spot.ETH-USDT"
    config = {
        "instruments": [
            {"symbol": btc, "tick_size": 0.1, "lot_size": 0.001, "min_ord_size": 0.001},
            {"symbol": eth, "tick_size": 0.25, "lot_size": 1, "min_ord_size": 1},
        ],
        "file_feeder": {btc: str(session), eth: str(session)},
    }
    config_path = session / "sim.json"
    config_path.write_text(json.dumps(config))
    files = [{"symbol": "BTC-USDT", "path": "btc"}, {"symbol": "ETH-USDT", "path": "eth"}]
    (session / "meta").mkdir()
    (session / "meta/index.json").write_text(json.dumps({"files": files}))

    # Each symbol's next row advances the clock and delivers the other symbol's pending quotes and trades.
    (session / "btc").write_text(
        record(1, "books", "snapshot", bids=[["100", "2"]], asks=[["101", "3"]])
        + record(2, "tickers", bidPx="100", bidSz="2", askPx="101", askSz="3")
        + record(3, "trades", tradeId="41", side="buy", px="101", sz="1.2")
        + record(8, "books", "update", bids=[], asks=[["101", "4.5"]])
        + record(9, "books", "snapshot", bids=[], asks=[])
    )
    (session / "eth").write_text(
        record(5, "tickers", bidPx="15", bidSz="2", askPx="15.25", askSz="4")
        + record(6, "trades", tradeId="42", side="sell", px="15", sz="2")
    )

    output = subprocess.check_output([binary, "--config", config_path], text=True)
    assert output.splitlines() == [
        f"1970-01-01 01:00:10.001000Z book {btc} spread:1.0 bids:100.0:2.000 asks:101.0:3.000",
        f"1970-01-01 01:00:10.002000Z ticker {btc} bid=100.0:2.000 ask=101.0:3.000",
        f"1970-01-01 01:00:10.003000Z trade {btc} id=41 side=buy level=101.0:1.200",
        f"1970-01-01 01:00:10.005000Z ticker {eth} bid=15.00:2 ask=15.25:4",
        f"1970-01-01 01:00:10.006000Z trade {eth} id=42 side=sell level=15.00:2",
        f"1970-01-01 01:00:10.008000Z book {btc} spread:1.0 bids:100.0:2.000 asks:101.0:4.500",
        f"1970-01-01 01:00:10.009000Z book {btc} spread:none bids:none asks:none",
    ], output


if __name__ == "__main__":
    with TemporaryDirectory() as directory:
        check_replay(sys.argv[1], Path(directory))
