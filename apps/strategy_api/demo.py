#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 Alexey Tkachenko
# SPDX-License-Identifier: LicenseRef-Sustainable-Use-1.0

"""Run poc_server in the background and web_client in this terminal."""

import argparse
import errno
import os
import queue
import shutil
import signal
import socket
import subprocess
import threading
from contextlib import contextmanager
from pathlib import Path
from urllib.parse import urlsplit


HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]


def port_in_use(port):
    with socket.socket() as probe:
        probe.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        try:
            probe.bind(("127.0.0.1", port))
        except OSError as error:
            if error.errno != errno.EADDRINUSE:
                raise
            return True
    return False


@contextmanager
def running(command, **kwargs):
    with subprocess.Popen(command, **kwargs) as process:
        try:
            yield process
        finally:
            if process.poll() is None:
                process.terminate()
                try:
                    process.wait(timeout=3)
                except subprocess.TimeoutExpired:
                    process.kill()


def listening_port(server):
    ready = queue.Queue()

    def forward_output():
        # Keep draining the log after startup so the replay cannot block on stdout.
        for line in server.stdout:
            print(line, end="", flush=True)
            if line.startswith("Listening on ws://"):
                ready.put(urlsplit(line.split()[-1]).port)
        ready.put(None)

    threading.Thread(target=forward_output, daemon=True).start()
    try:
        port = ready.get(timeout=15)
    except queue.Empty:
        raise SystemExit("Timed out waiting for poc_server to start")
    if not port:
        raise SystemExit("poc_server exited before announcing its WebSocket address")
    return port


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--preset", default="dev", help="CMake build preset (default dev)")
    parser.add_argument("--http-port", type=int, help="Web interface port (default 8765 if available)")
    parser.add_argument("--set", action="append", default=[], metavar="PATH=VALUE",
                        help="Forward a configuration override to poc_server (repeatable)")
    args = parser.parse_args()

    binary = ROOT / "build" / args.preset / "bin" / "poc_server"
    if not binary.is_file():
        parser.error(f"Missing {binary}. Build with cmake --build --preset {args.preset} --target strategy_api")
    client = shutil.which("web_client", path=str(HERE / ".venv/bin")) or shutil.which("web_client")
    if not client:
        parser.error("Install web_client in the strategy_api virtual environment as described in README.md")

    env = os.environ.copy()
    env.setdefault("NOM_CONFIG_DIR", "../config")
    env.setdefault("NOM_MD_DATA_DIR", str(ROOT / "external/feed_handler/external/example_data"))
    # Let the OS pick a free port when another demo owns a default port.
    if not any(item.startswith("/port=") for item in args.set) and port_in_use(8766):
        args.set.append("/port=0")
    command = [binary]
    for override in args.set:
        command.extend(["--set", override])

    with running(command, env=env, stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, text=True) as server:
        foreground = [client, "--port", str(listening_port(server))]
        if args.http_port is None and port_in_use(8765):
            args.http_port = 0
        if args.http_port is not None:
            foreground.extend(["--http-port", str(args.http_port)])
        with running(foreground) as monitor:
            while server.poll() is None:
                try:
                    return monitor.wait(timeout=0.5)
                except subprocess.TimeoutExpired:
                    pass
            # Keep the final snapshot available after a successful replay.
            return server.returncode or monitor.wait()


if __name__ == "__main__":
    signal.signal(signal.SIGTERM, signal.default_int_handler)
    try:
        raise SystemExit(main())
    except KeyboardInterrupt:
        pass
    except OSError as error:
        raise SystemExit(str(error))
