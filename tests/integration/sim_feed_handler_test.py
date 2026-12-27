# SPDX-FileCopyrightText: 2026 Alexey Tkachenko
# SPDX-License-Identifier: LicenseRef-Sustainable-Use-1.0

import json
import subprocess
import sys
import tempfile
from datetime import datetime, timedelta, timezone
from decimal import Decimal
from pathlib import Path


def okx_message(channel, rows, *, inst_id="BTC-USDT", **fields):
    return json.dumps({"arg": {"channel": channel, "instId": inst_id}, **fields, "data": rows})


def utc_timestamp(microseconds):
    received_at = datetime(1970, 1, 1, tzinfo=timezone.utc) + timedelta(microseconds=microseconds)
    return received_at.strftime("%Y-%m-%d %H:%M:%S.%fZ")


def expected_finish(last_recv_ts):
    return f"{last_recv_ts} feed_finished {utc_timestamp(last_recv_ts)}"


def expected_book(received_at, symbol, spread, *, asks, bids, price_places=1, size_places=8):
    def side_rows(levels):
        return [
            (f"{Decimal(price):.{price_places}f}", f"{Decimal(size):.{size_places}f}") for price, size in levels
        ] or [("-", "-")]

    rows = [("Ask price", "Size"), *side_rows(asks), ("Bid price", "Size"), *side_rows(bids)]
    if spread != "none":
        spread = f"{Decimal(spread):.{price_places}f}"
    return [
        f"{utc_timestamp(received_at)} {symbol} finish_ob_update {received_at} spread:{spread}",
        *(f"{price:>24} | {size:>24}" for price, size in rows),
    ]


def subscription(channel, data):
    params = {"channel": f"{channel}.100ms", "data": data}
    return json.dumps({"jsonrpc": "2.0", "method": "subscription", "params": params})


def book(name, timestamp, change_id, bids, asks, previous=None):
    data = {"instrument_name": name, "timestamp": timestamp, "change_id": change_id,
            "type": "snapshot" if previous is None else "change", "bids": bids, "asks": asks}
    if previous is not None:
        data["prev_change_id"] = previous
    return subscription(f"book.{name}", data)


def write_capture(folder, streams):
    (folder / "meta").mkdir(parents=True)
    files = []
    for symbol, rows in streams.items():
        name = symbol.split(".", 1)[1]
        files.append({"symbol": name, "path": f"{name}.dat"})
        (folder / f"{name}.dat").write_text("".join(f"{ts} {payload}\n" for ts, payload in rows))
    (folder / "meta/index.json").write_text(json.dumps({"files": files}))


def check_replay(binary, root):
    btc, eth = "okx_spot.BTC-USDT", "okx_spot.ETH-USDT"
    perp = "deribit_perp.BTC-PERPETUAL"
    unused = "okx_perp.BTC-USDT-SWAP"
    okx, deribit = root / "okx", root / "deribit"
    config = {
        "log": {"level": "error"},
        # An unused instrument leaves a gap in the IDs of the three active streams.
        "instruments": [
            {"symbol": symbol, "tick_size": 0.1, "lot_size": 1e-8, "min_ord_size": 1e-5}
            for symbol in (eth, unused, perp, btc)
        ],
        "sim_feed_handler": {
            "okx_spot": {btc: str(okx), eth: str(okx)},
            "deribit_perp": {perp: str(deribit)},
        },
    }
    config_file = root / "sim_feed_handler.json"
    command = [binary, "--config", config_file]
    config_file.write_text(json.dumps(config))
    checked = json.loads(subprocess.check_output([*command, "--check-config=view"], text=True))
    assert "feed_handler" not in checked and "sim_feeder" not in checked, checked
    handler = checked["sim_feed_handler"]
    assert handler["okx_spot"] == {btc: str(okx), eth: str(okx)}, handler
    assert handler["deribit_perp"] == {perp: str(deribit)}, handler
    assert "feeds" not in handler, handler

    # Start in a positive scheduler hour. Each row originates 1 ms before receipt.
    first = 3_610_000_000
    minute = first + 60_000_000
    hour = first + 3_600_000_000

    def exchange_ms(recv_ts):
        return recv_ts // 1000 - 1

    btc_snapshot = okx_message("books", [{"ts": str(exchange_ms(first)), "bids": [["100", "2"]], "asks": [["101", "1"]]}],
                               action="snapshot")
    eth_snapshot = okx_message("books", [{"ts": str(exchange_ms(first)), "bids": [["10", "3"]], "asks": [["12", "4"]]}],
                               inst_id="ETH-USDT", action="snapshot")
    btc_change = okx_message("books", [{"ts": str(exchange_ms(minute)), "bids": [["100", "6"]], "asks": []}],
                             action="update")
    eth_change = okx_message("books", [{"ts": str(exchange_ms(hour)), "bids": [], "asks": [["12", "7"]]}],
                             inst_id="ETH-USDT", action="update")
    ticker = okx_message("tickers", [{"ts": str(exchange_ms(hour)), "bidPx": "100", "bidSz": "6",
                                      "askPx": "101", "askSz": "1"}])
    write_capture(okx, {
        btc: [(first, btc_snapshot), (minute, btc_change), (hour + 1, ticker)],
        eth: [(first, eth_snapshot), (hour, eth_change)],
    })
    snapshot = book("BTC-PERPETUAL", exchange_ms(first), 201, [["new", 200, 10]], [["new", 201, 20]])
    change = book("BTC-PERPETUAL", exchange_ms(minute), 203, [["delete", 200, 0], ["new", 199, 5]], [], previous=201)
    trade = subscription("trades.BTC-PERPETUAL", [
        {"timestamp": exchange_ms(hour), "trade_id": "43", "direction": "sell", "price": 199, "amount": 5},
    ])
    write_capture(deribit, {perp: [(first, snapshot), (minute, change), (hour + 2, trade)]})

    # Ties follow instrument IDs across exchanges. Each change keeps its own untouched side.
    result = subprocess.run(command, capture_output=True, text=True)
    assert result.returncode == 0, result.stderr
    lines = result.stdout.splitlines()
    assert lines == [
        "3600000000 feed_started 1970-01-01 01:00:00.000000Z",
        *expected_book(first, eth, 2, asks=[(12, 4)], bids=[(10, 3)]),
        *expected_book(first, perp, 1, asks=[(201, 20)], bids=[(200, 10)]),
        *expected_book(first, btc, 1, asks=[(101, 1)], bids=[(100, 2)]),
        *expected_book(minute, perp, 2, asks=[(201, 20)], bids=[(199, 5)]),
        *expected_book(minute, btc, 1, asks=[(101, 1)], bids=[(100, 6)]),
        *expected_book(hour, eth, 2, asks=[(12, 7)], bids=[(10, 3)]),
        f"{utc_timestamp(hour + 1)} {btc} ticker {hour + 1} bid=100:6 ask=101:1",
        f"{utc_timestamp(hour + 2)} {perp} trade {hour + 2} id=43 side=sell level=199:5",
        expected_finish(hour + 2),
    ], result.stdout

    # Both exchanges have an update exactly one minute after the first record.
    config["sim_feed_handler"]["stop_after"] = "1m"
    config["sim_feed_handler"]["run_speed"] = None
    config_file.write_text(json.dumps(config))
    limited = subprocess.run(command, capture_output=True, text=True, check=True)
    end = next(i for i, line in enumerate(lines) if f"{eth} finish_ob_update {hour}" in line)
    assert limited.stdout.splitlines() == [*lines[:end], expected_finish(minute)], limited.stdout

    # Compress the minute into 10 ms while preserving the order and cutoff across exchanges.
    paced = subprocess.check_output([*command, "--set", "/sim_feed_handler/run_speed=6000"], text=True)
    assert paced == limited.stdout, paced

    # The record one microsecond past the hour is excluded.
    through_hour = [*command, "--set", "/sim_feed_handler/stop_after=1h"]
    result = subprocess.run(through_hour, capture_output=True, text=True, check=True)
    assert result.stdout.splitlines() == [*lines[:-3], expected_finish(hour)], result.stdout

    cleared = subprocess.run([*command, "--set", "/sim_feed_handler/stop_after=null"],
                             capture_output=True, text=True, check=True)
    assert cleared.stdout.splitlines() == lines, cleared.stdout

    # Durations beyond the clock range allow the complete capture to replay.
    for duration in ("999999999999h", "18446744073709551616m", None):
        config["sim_feed_handler"]["stop_after"] = duration
        config_file.write_text(json.dumps(config))
        unlimited = subprocess.run(command, capture_output=True, text=True, check=True)
        assert unlimited.stdout.splitlines() == lines, unlimited.stdout

    # A gap in one child interrupts the whole replay before any later records.
    gap = book("BTC-PERPETUAL", exchange_ms(hour), 206, [], [], previous=205)
    with (deribit / "BTC-PERPETUAL.dat").open("a") as stream:
        stream.write(f"{hour + 3} {gap}\n")
    with (okx / "BTC-USDT.dat").open("a") as stream:
        stream.write(f"{hour + 4} {ticker}\n")
    failed = subprocess.run(command, capture_output=True, text=True)
    assert failed.returncode != 0 and "book gap before change 206" in failed.stderr, failed
    # Without feed_finished the last three records are still waiting for delivery.
    assert failed.stdout.splitlines() == lines[:end], failed.stdout

    for duration in ("", "0m", "-1h", "1.5h", "30s", "1h30m", "10", 1):
        config["sim_feed_handler"]["stop_after"] = duration
        config_file.write_text(json.dumps(config))
        result = subprocess.run([*command, "--check-config"], capture_output=True, text=True)
        assert result.returncode != 0 and "stop_after" in result.stderr, result
    del config["sim_feed_handler"]["stop_after"]

    unsupported = "binance_spot.BTCUSDT"
    for invalid, diagnostic in (
        ({"sim_feed_handler": {"stop_after": "2m"}}, "/sim_feed_handler"),
        ({"sim_feed_handler": {**config["sim_feed_handler"], "run_speed": 0}}, "run_speed"),
        ({"sim_feed_handler": {**config["sim_feed_handler"], "run_speed": -1}}, "run_speed"),
        ({"sim_feed_handler": {**config["sim_feed_handler"], "okx_spot": {}}}, "okx_spot"),
        ({"sim_feed_handler": {"okx_spot": {btc: ""}}}, btc),
        ({"sim_feed_handler": {"okx_spot": {perp: str(deribit)}}}, perp),
        ({"instruments": config["instruments"][:-1]}, btc),
        ({
            "instruments": [{**config["instruments"][0], "symbol": unsupported}],
            "sim_feed_handler": {"binance_spot": {unsupported: str(okx)}},
        }, "binance_spot"),
    ):
        config_file.write_text(json.dumps({**config, **invalid}))
        result = subprocess.run([*command, "--check-config"], capture_output=True, text=True)
        assert result.returncode != 0 and diagnostic in result.stderr, result


if __name__ == "__main__":
    with tempfile.TemporaryDirectory() as folder:
        check_replay(sys.argv[1], Path(folder))
