# SPDX-FileCopyrightText: 2026 Alexey Tkachenko
# SPDX-License-Identifier: LicenseRef-Sustainable-Use-1.0

"""Exercise both C++ apps and decode the same run with the Python schema reader."""

import os
import subprocess
import sys
from decimal import Decimal
from pathlib import Path
from tempfile import TemporaryFile
from urllib.parse import urlsplit

if __package__:
    from .web_client.wire import SCHEMA, connect
else:
    from web_client.wire import SCHEMA, connect


def receive(socket):
    payload = socket.recv(timeout=5)
    assert isinstance(payload, bytes)
    with SCHEMA.Snapshot.from_bytes(payload) as snapshot:
        return snapshot.to_dict()


def check_book(view):
    for side in ("bids", "asks"):
        prices = [Decimal(level["price"]) for level in view[side]]
        assert len(prices) == SCHEMA.bookDepth == 10
        assert prices == sorted(set(prices), reverse=side == "bids")
        assert all(Decimal(level["quantity"]) > 0 for level in view[side])
    assert Decimal(view["bids"][0]["price"]) < Decimal(view["asks"][0]["price"])


def check_account(view):
    # This fixture starts with 5M USDT, no BTC and a 1:1 reporting rate.
    base, quote = view["account"]["base"], view["account"]["quote"]
    assert (base["asset"], quote["asset"], view["reportingAsset"]) == ("BTC", "USDT", "USDT")
    for funds in (base, quote):
        assert Decimal(funds["total"]) == Decimal(funds["available"]) + Decimal(funds["locked"])
    mid = (Decimal(view["bids"][0]["price"]) + Decimal(view["asks"][0]["price"])) / 2
    equity = Decimal(quote["total"]) + Decimal(base["total"]) * mid
    assert Decimal(view["equity"]) == equity
    assert Decimal(view["pnl"]) == equity - 5_000_000


def check_stream(url):
    kinds = set()
    cursor = revision = 0
    run = None
    with connect(url, proxy=None) as socket:
        while True:
            view = receive(socket)
            if run is None:
                run = view["runId"]
            assert view["runId"] == run and view["revision"] > revision
            revision = view["revision"]
            assert view["symbol"] == "okx_perp.BTC-USDT-SWAP"
            if view["status"] != "starting":
                check_book(view)
                check_account(view)
            for event in view["orders"]:
                assert event["seq"] == cursor + 1 and event["timeUs"] >= event["exchangeUs"]
                cursor = event["seq"]
                kinds.add(event["kind"])
            assert cursor == view["lastOrderSeq"]
            if view["status"] == "finished":
                break
    assert {"accepted", "fill", "cancelled"} <= kinds
    print(f"Run {run} finished at revision {revision} with {cursor} sequenced reports")
    return run, cursor


def check_apps(binaries):
    env = dict(os.environ, NOM_CONFIG_DIR="../config")
    env.pop("NOM_CONFIG", None)
    command = [
        binaries / "poc_server",
        "--set", "/port=0", "--set", "/sim_feed_handler/run_speed=15", "--set", "/sim_feed_handler/stop_after=1m",
    ]
    with subprocess.Popen(command, text=True, stdout=subprocess.PIPE, env=env) as server, TemporaryFile("w+") as output:
        try:
            url = server.stdout.readline().strip().removeprefix("Listening on ")
            assert url.startswith("ws://127.0.0.1:")
            client = [binaries / "poc_client", "--port", str(urlsplit(url).port)]
            with subprocess.Popen(client, stdout=output) as subscriber:
                try:
                    run, cursor = check_stream(url)
                    assert subscriber.wait(timeout=5) == 0
                finally:
                    if subscriber.poll() is None:
                        subscriber.terminate()
            assert server.wait(timeout=5) == 0
            output.seek(0)
            log = output.read()
            assert f"run={run} " in log and "status=finished" in log
            assert "bids[10]" in log and "asks[10]" in log
            assert "equity=" in log and "pnl=" in log and "locked=" in log
            assert log.count("  order ") == cursor
        finally:
            if server.poll() is None:
                server.terminate()


if __name__ == "__main__":
    check_apps(Path(sys.argv[1]) if len(sys.argv) > 1 else Path("build/dev/bin"))
