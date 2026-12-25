# SPDX-FileCopyrightText: 2026 Alexey Tkachenko
# SPDX-License-Identifier: LicenseRef-Sustainable-Use-1.0

import json
import subprocess
import sys
import time
from pathlib import Path
from tempfile import TemporaryDirectory

from sim_feeder_test import utc_timestamp, write_capture


def check_replay(binary, root):
    example = Path(__file__).resolve().parents[2] / "apps/examples/sync_sim_feeder/config/sync_sim_feeder.json"
    config = json.loads(example.read_text())
    symbol = config["instruments"][0]["symbol"]
    feeder = config["sim_feeder"]
    folder = root / "capture"
    feeder[symbol] = str(folder)
    config_file = root / "sync_sim_feeder.json"
    config_file.write_text(json.dumps(config))
    command = [binary, "--config", config_file]

    first = 3_625_000_000
    rows = [(first, "first"), (first + 40_000, "second"), (first + 40_000, "same time"),
            (first + 80_000, "last"), (first + 60_000_001, "past cutoff")]
    write_capture(folder, {symbol: rows})
    expected = [f"{utc_timestamp(ts)} {symbol} {payload}" for ts, payload in rows]

    # Test the lower bound only. A loaded host may deliver the wakeup late.
    for speed in (0.5, 1, 2):
        start = time.monotonic()
        output = subprocess.check_output([*command, "--set", f"/sim_feeder/run_speed={speed}"], text=True)
        elapsed = time.monotonic() - start
        assert elapsed >= 0.08 / speed, (speed, elapsed)
        assert output.splitlines() == expected[:-1], output

    # With pacing disabled, the minute-long gap should not cause a wait.
    cleared = [*command, "--set", "/sim_feeder/run_speed=null", "--set", "/sim_feeder/stop_after=null"]
    assert subprocess.check_output(cleared, text=True).splitlines() == expected
    del feeder["run_speed"], feeder["stop_after"]
    config_file.write_text(json.dumps(config))
    assert subprocess.check_output(command, text=True).splitlines() == expected

    for speed in (0, -1, True, "fast"):
        feeder["run_speed"] = speed
        config_file.write_text(json.dumps(config))
        result = subprocess.run([*command, "--check-config"], capture_output=True, text=True)
        assert result.returncode != 0, speed

    del feeder["run_speed"]
    feeder["okx_perp.ETH-USDT-SWAP"] = str(folder)
    config_file.write_text(json.dumps(config))
    result = subprocess.run([*command, "--check-config"], capture_output=True, text=True)
    assert result.returncode != 0 and "one matching" in result.stderr, result

    # The same binary must also register the exchange of a different configured symbol.
    spot = "deribit_spot.BTC_USDT"
    spot_folder = root / "spot"
    write_capture(spot_folder, {spot: [(first, "spot record")]})
    config["sim_feeder"] = {spot: str(spot_folder)}
    config_file.write_text(json.dumps(config))
    result = subprocess.run([*command, "--check-config"], capture_output=True, text=True)
    assert result.returncode != 0 and "one matching" in result.stderr, result

    config["instruments"][0]["symbol"] = spot
    config_file.write_text(json.dumps(config))
    output = subprocess.check_output(command, text=True)
    assert output.splitlines() == [f"{utc_timestamp(first)} {spot} spot record"], output


if __name__ == "__main__":
    with TemporaryDirectory() as directory:
        check_replay(sys.argv[1], Path(directory))
