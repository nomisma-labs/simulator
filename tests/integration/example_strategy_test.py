# SPDX-FileCopyrightText: 2026 Alexey Tkachenko
# SPDX-License-Identifier: LicenseRef-Sustainable-Use-1.0

import json
import os
import subprocess
import sys
from pathlib import Path
from tempfile import TemporaryDirectory

from sim_feeder_test import okx_message, write_capture
from sim_okx_feeder_test import record


def check_perp_feeds(binary, session):
    # Exercise the app's actual feed selection with a single snapshot per exchange.
    path = Path(__file__).resolve().parents[2] / "apps/example_strategy/config/example_strategy.json"
    config = json.loads(path.read_text())
    okx, htx, crypto = "okx_perp.BTC-USDT-SWAP", "htx_perp.BTC-USDT", "crypto_com_perp.BTCUSD-PERP"
    ts = 3_610_000
    snapshots = {
        okx: okx_message("books", [{"ts": str(ts), "bids": [["100", "2"]], "asks": [["101", "3"]]}],
                         inst_id="BTC-USDT-SWAP", action="snapshot"),
        htx: json.dumps({"ch": "market.BTC-USDT.depth.step0",
                         "tick": {"ts": ts, "bids": [[110, 2]], "asks": [[111, 3]]}}),
        crypto: json.dumps({"result": {"channel": "book", "instrument_name": "BTCUSD-PERP", "data": [
            {"t": ts, "u": 1, "bids": [["120", "2"]], "asks": [["121", "3"]]},
        ]}}),
    }
    assert {i["symbol"] for i in config["instruments"]} == snapshots.keys()
    for symbol, payload in snapshots.items():
        folder = session / Path(config["sim_feeder"][symbol]).name
        write_capture(folder, {symbol: [(ts * 1000 + 1000, payload)]})

    output = subprocess.check_output([binary, "--config", path], text=True,
                                     env={**os.environ, "NOM_MD_DATA_DIR": str(session)})
    reports = [line.split() for line in output.splitlines()]
    assert [(row[2], row[3], row[6]) for row in reports] == [
        (okx, "accepted", "limit=100.0"),
        (htx, "accepted", "limit=110.0"),
        (crypto, "accepted", "limit=120.0"),
    ], output


def check_strategy(binary, session):
    btc, eth = "okx_spot.BTC-USDT", "okx_spot.ETH-USDT"
    config = {
        "log": {"level": "error"},
        "instruments": [
            {"symbol": btc, "tick_size": 0.1, "lot_size": 0.01, "min_ord_size": 2},
            {"symbol": eth, "tick_size": 0.25, "lot_size": 1, "min_ord_size": 1},
        ],
        "sim_feeder": {btc: str(session), eth: str(session), "run_speed": None},
        "feed_handler": {"okx_spot": {}},
        "order_delay": {"request_us": 1500, "response_us": 250},
    }
    path = session / "strategy.json"
    path.write_text(json.dumps(config))
    (session / "meta").mkdir()
    files = [{"symbol": "BTC-USDT", "path": "btc"}, {"symbol": "ETH-USDT", "path": "eth"}]
    (session / "meta/index.json").write_text(json.dumps({"files": files}))

    # A bid at 100 leaves the strategy at 1 ms. The exchange sees the new ask at 2 ms,
    # before the order arrives at 2.5 ms and before the strategy sees the change at 3 ms.
    (session / "btc").write_text(
        record(1, "books", "snapshot", bids=[["100", "2"]], asks=[["101", "3"]])
        + record(3, "books", "snapshot", bids=[["98", "2"]], asks=[["99", "3"]])
        + record(7, "trades", tradeId="17", side="sell", px="98", sz="0.25")
        + record(8, "books", "update", bids=[["98", "0"], ["97", "2"]], asks=[])
        + record(11, "books", "update", bids=[["97", "1"]], asks=[])
    )
    (session / "eth").write_text(
        record(4, "books", "snapshot", bids=[["15", "3"]], asks=[["15.25", "4"]])
        + record(5, "tickers", bidPx="15", bidSz="3", askPx="15.25", askSz="4")
        + record(9, "books", "snapshot", bids=[], asks=[])
    )

    output = subprocess.check_output([binary, "--config", path], text=True)
    paced = subprocess.check_output([binary, "--config", path, "--set", "/sim_feeder/run_speed=1"], text=True)
    assert paced == output, paced

    def report(us, symbol, kind, order_id, limit, remaining, fill=""):
        return (
            f"1970-01-01 01:00:10.{us:06}Z {symbol} {kind} id={order_id} side=buy "
            f"limit={limit} remaining={remaining}{fill} exchange_us={3_610_000_000 + us - 250}"
        )

    assert output.splitlines() == [
        report(2750, btc, "accepted", 1, "100.0", "2.00"),
        report(2750, btc, "fill", 1, "100.0", "0.00", " fill=99.0:2.00"),
        report(4750, btc, "accepted", 2, "98.0", "2.00"),
        report(5750, eth, "accepted", 3, "15.00", "1"),
        report(6250, btc, "fill", 2, "98.0", "1.75", " fill=98.0:0.25"),
        report(9750, btc, "cancelled", 2, "98.0", "1.75"),
        report(10750, eth, "cancelled", 3, "15.00", "1"),
        report(12750, btc, "accepted", 4, "97.0", "2.00"),
    ], output

    config["order_delay"]["request_us"] = -1
    path.write_text(json.dumps(config))
    invalid = subprocess.run([binary, "--config", path, "--check-config"], text=True, capture_output=True)
    assert invalid.returncode != 0 and "request_us" in invalid.stderr, invalid


if __name__ == "__main__":
    with TemporaryDirectory() as directory:
        check_perp_feeds(sys.argv[1], Path(directory))
        check_strategy(sys.argv[1], Path(directory))
