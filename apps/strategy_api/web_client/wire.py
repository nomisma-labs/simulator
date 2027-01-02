# SPDX-FileCopyrightText: 2026 Alexey Tkachenko
# SPDX-License-Identifier: LicenseRef-Sustainable-Use-1.0

"""Shared Cap’n Proto schema and WebSocket runtime for the Python client and tests."""

from importlib import import_module
from pathlib import Path


# The Python client is optional. Only its own environment needs these packages.
try:
    capnp = import_module("capnp")
    connect = import_module("websockets.sync.client").connect
    WebSocketException = import_module("websockets.exceptions").WebSocketException
except ModuleNotFoundError as error:
    raise ModuleNotFoundError(
        f"Missing {error.name}. Activate the strategy_api .venv and install the project with python -m pip install -e ."
    ) from error

SCHEMA = capnp.load(str(Path(__file__).resolve().parents[1] / "strategy.capnp"))
