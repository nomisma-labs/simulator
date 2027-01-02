# SPDX-FileCopyrightText: 2026 Alexey Tkachenko
# SPDX-License-Identifier: LicenseRef-Sustainable-Use-1.0

import json
import os
import subprocess
import sys
from pathlib import Path
from tempfile import TemporaryDirectory

from sim_okx_feeder_test import record


def replay_lines(log):
    # Compare simulation events independently of the logger's wall clock and source locations.
    lines = []
    for line in log.splitlines():
        routine = " accepted id=" in line or " cancelled id=" in line
        assert (" DEBUG " if routine else " INFO ") in line, line
        if " sim_time=" in line:
            message = line.split(" sim_time=", 1)[1]
            lines.append(message.split(" report=final ", 1)[-1])
    return lines


def check_perp_feeds(binary, session):
    # Exercise the app's actual feed selection with a single snapshot per exchange.
    path = Path(__file__).resolve().parents[2] / "apps/example_strategy/config/example_strategy.json"
    config = json.loads(path.read_text())
    okx, htx, crypto = "okx_perp.BTC-USDT-SWAP", "htx_perp.BTC-USDT", "crypto_com_perp.BTCUSD-PERP"
    ts = 3_610_000
    snapshots = {
        okx: json.dumps({"arg": {"channel": "books", "instId": "BTC-USDT-SWAP"}, "action": "snapshot",
                         "data": [{"ts": str(ts), "bids": [["100", "2"]], "asks": [["101", "3"]]}]}),
        htx: json.dumps({"ch": "market.BTC-USDT.depth.step0",
                         "tick": {"ts": ts, "bids": [[110, 2]], "asks": [[111, 3]]}}),
        crypto: json.dumps({"result": {"channel": "book", "instrument_name": "BTCUSD-PERP", "data": [
            {"t": ts, "u": 1, "bids": [["120", "2"]], "asks": [["121", "3"]]},
        ]}}),
    }
    assert {i["symbol"] for i in config["instruments"]} == snapshots.keys()
    for symbol, payload in snapshots.items():
        exchange, name = symbol.split(".", 1)
        folder = session / Path(config["sim_feed_handler"][exchange][symbol]).name
        (folder / "meta").mkdir(parents=True)
        (folder / "meta/index.json").write_text(json.dumps({"files": [{"symbol": name, "path": "snapshot.dat"}]}))
        (folder / "snapshot.dat").write_text(f"{ts * 1000 + 1000} {payload}\n")

    env = {**os.environ, "NOM_MD_DATA_DIR": str(session)}
    command = [binary, "--config", path]
    assert subprocess.check_output([*command, "--set", "/log/level=warn"], text=True, env=env) == ""
    output = subprocess.check_output([*command, "--set", "/log/level=debug"], text=True, env=env)
    lines = replay_lines(output)
    reports = [line.split() for line in lines[:3]]
    assert [(row[2], row[3], row[6]) for row in reports] == [
        (okx, "accepted", "limit=100.0"),
        (htx, "accepted", "limit=110.0"),
        (crypto, "accepted", "limit=120.0"),
    ], output
    # The gateway must drain the last placements before app_stop logs the accounts.
    assert len(lines) == 13, output
    assert f"balance {okx} USDT initial=5000000 total=5000000 locked=1 available=4999999" in lines
    assert f"balance {htx} USDT initial=40000000 total=40000000 locked=110 available=39999890" in lines
    assert f"balance {crypto} USD initial=25000 total=25000 locked=0.012 available=24999.988" in lines
    assert lines[-1] == "total_pnl USD 0", output
    info = subprocess.check_output([*command, "--set", "/log/level=info"], text=True, env=env)
    assert replay_lines(info) == lines[3:], info


def check_strategy(binary, session):
    btc, eth = "okx_spot.BTC-USDT", "okx_spot.ETH-USDT"
    config = {
        "log": {"level": "debug"},
        "instruments": [
            {"symbol": btc, "tick_size": 0.1, "lot_size": 0.01, "min_ord_size": 2},
            {"symbol": eth, "tick_size": 0.25, "lot_size": 1, "min_ord_size": 1},
        ],
        "sim_feed_handler": {"okx_spot": {btc: str(session), eth: str(session)}, "run_speed": None},
        "order_delay": {"request_us": 1500, "response_us": 250},
        "account_manager": {
            "reporting_asset": "USD",
            "conversion_rates": {"USDT": 0.8},
            "balances": {
                btc: {"base_asset": "BTC", "quote_asset": "USDT", "base_balance": 1, "quote_balance": 500},
                eth: {"base_asset": "ETH", "quote_asset": "USDT", "base_balance": 2, "quote_balance": 100},
            },
        },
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
    paced = subprocess.check_output([binary, "--config", path, "--set", "/sim_feed_handler/run_speed=1"], text=True)
    assert replay_lines(paced) == replay_lines(output), paced

    def report(us, symbol, kind, order_id, limit, remaining, fill=""):
        return (
            f"1970-01-01 01:00:10.{us:06}Z {symbol} {kind} id={order_id} side=buy "
            f"limit={limit} remaining={remaining}{fill} exchange_us={3_610_000_000 + us - 250}"
        )

    assert replay_lines(output) == [
        report(2750, btc, "accepted", 1, "100.0", "2.00"),
        report(2750, btc, "fill", 1, "100.0", "0.00", " fill=99.0:2.00"),
        report(4750, btc, "accepted", 2, "98.0", "2.00"),
        report(5750, eth, "accepted", 3, "15.00", "1"),
        report(6250, btc, "fill", 2, "98.0", "1.75", " fill=98.0:0.25"),
        report(9750, btc, "cancelled", 2, "98.0", "1.75"),
        report(10750, eth, "cancelled", 3, "15.00", "1"),
        report(12750, btc, "accepted", 4, "97.0", "2.00"),
        f"balance {btc} BTC initial=1 total=3.25 locked=0 available=3.25",
        f"balance {btc} USDT initial=500 total=277.5 locked=194 available=83.5",
        f"pnl {btc} USD -3.6 rate=0.8 first_mid=100.5 last_mid=98",
        f"balance {eth} ETH initial=2 total=2 locked=0 available=2",
        f"balance {eth} USDT initial=100 total=100 locked=0 available=100",
        f"pnl {eth} USD 0 rate=0.8 first_mid=15.125 last_mid=15.125",
        "total_pnl USD -3.6",
    ], output

    # An unfunded BTC account cannot spend ETH's USDT, even on the same exchange.
    unfunded = subprocess.check_output([binary, "--config", path, "--set",
                                        f"/account_manager/balances/{btc}/quote_balance=0"], text=True)
    assert replay_lines(unfunded)[0].startswith(f"1970-01-01 01:00:10.001000Z {btc} rejected id=1 "), unfunded
    assert f"{btc} accepted" not in unfunded and f"{eth} accepted" in unfunded, unfunded
    assert f"balance {btc} USDT initial=0 total=0 locked=0 available=0" in unfunded, unfunded

    # Replay across several minute boundaries. Only the closing report should include account data.
    with (session / "btc").open("a") as feed:
        feed.write(record(60_000, "trades", tradeId="18", side="sell", px="97", sz="0.50"))
        feed.write(record(170_000, "tickers", bidPx="97", bidSz="1", askPx="99", askSz="3"))
    quiet = subprocess.check_output([binary, "--config", path, "--set", "/log/level=warn"], text=True)
    assert quiet == "", quiet
    log_file = session / "strategy.log"
    log_config = {"level": "info", "file": {"path": str(log_file)}}
    path.write_text(json.dumps({**config, "log": log_config}))
    assert subprocess.check_output([binary, "--config", path], text=True) == ""
    path.write_text(json.dumps(config))
    logged = log_file.read_text()
    lines = replay_lines(logged)
    assert len(lines) == 10 and logged.count(" report=final ") == 7, logged
    assert all(" fill id=" in line for line in lines[:3]), lines
    assert lines[3] == f"balance {btc} BTC initial=1 total=3.75 locked=0 available=3.75", lines
    assert lines[4] == f"balance {btc} USDT initial=500 total=229 locked=145.5 available=83.5", lines
    assert lines[-1] == "total_pnl USD -3.2", lines

    for pointer, value in [("conversion_rates/USDT", 0), (f"balances/{btc}/base_balance", -1)]:
        invalid = subprocess.run([binary, "--config", path, "--check-config", "--set",
                                  f"/account_manager/{pointer}={value}"], text=True, capture_output=True)
        assert invalid.returncode != 0 and pointer in invalid.stderr, invalid

    account = config["account_manager"]
    for section, key in [("conversion_rates", "USDT"), ("balances", eth)]:
        removed = account[section].pop(key)
        path.write_text(json.dumps(config))
        invalid = subprocess.run([binary, "--config", path, "--check-config"], text=True, capture_output=True)
        assert invalid.returncode != 0 and f"/account_manager/{section}/{key}" in invalid.stderr, invalid
        account[section][key] = removed

    config["order_delay"]["request_us"] = -1
    path.write_text(json.dumps(config))
    invalid = subprocess.run([binary, "--config", path, "--check-config"], text=True, capture_output=True)
    assert invalid.returncode != 0 and "request_us" in invalid.stderr, invalid

    # Without a BTC book, the opening BTC inventory cannot be valued, even when no conversion is needed.
    config["order_delay"]["request_us"] = 1500
    del config["sim_feed_handler"]["okx_spot"][btc]
    account["reporting_asset"] = "USDT"
    del account["conversion_rates"]
    path.write_text(json.dumps(config))
    unmarked = subprocess.check_output([binary, "--config", path], text=True)
    assert f"pnl {btc} USDT unavailable rate=1" in unmarked, unmarked
    assert unmarked.endswith("total_pnl USDT unavailable\n"), unmarked


if __name__ == "__main__":
    with TemporaryDirectory() as directory:
        check_perp_feeds(sys.argv[1], Path(directory))
        check_strategy(sys.argv[1], Path(directory))
