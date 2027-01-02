# SPDX-FileCopyrightText: 2026 Alexey Tkachenko
# SPDX-License-Identifier: LicenseRef-Sustainable-Use-1.0

"""Assemble a bounded browser view from the strategy's binary snapshots."""

from decimal import Decimal, InvalidOperation

if __package__:
    from .wire import SCHEMA
else:
    from wire import SCHEMA


ORDER_LIMIT = 128
HISTORY_LIMIT = 600


def quotes(bids, asks):
    if not bids or not asks:
        return None, None
    bid = Decimal(bids[0]["price"])
    ask = Decimal(asks[0]["price"])
    if not bid.is_finite() or not ask.is_finite():
        raise InvalidOperation("Non-finite quote")
    mid = (bid + ask) / 2 if 0 < bid < ask else None
    return (format(mid, "f") if mid is not None else None), format(ask - bid, "f")


class Monitor:
    def __init__(self):
        self.view = {}

    def receive(self, payload):
        if not isinstance(payload, bytes) or not payload or len(payload) % 8:
            raise ValueError("Expected a binary Cap’n Proto snapshot")
        # Require exactly one framed message, including when the lists are empty.
        (message,) = SCHEMA.Snapshot.read_multiple_bytes(payload)
        view = message.to_dict(verbose=True)

        # Keep 64-bit identifiers exact when the browser parses JSON.
        view["runId"] = str(view["runId"])
        previous = self.view if self.view.get("runId") == view["runId"] else {}
        if previous and view["revision"] <= previous["revision"]:
            raise ValueError("Snapshot revision did not advance")

        cursor = previous.get("lastOrderSeq", 0)
        missing = previous.get("missingOrders", 0)
        orders = previous.get("orders", []).copy()
        last_in_batch = 0
        for order in view["orders"]:
            seq = order["seq"]
            if seq <= last_in_batch:
                raise ValueError("Out-of-order execution report")
            last_in_batch = seq
            if seq <= cursor:
                continue  # Reconnecting to the same run can repeat the retained tail.
            missing += seq - cursor - 1
            cursor = seq
            order["orderId"] = str(order["orderId"])
            orders.append(order)
        if cursor != view["lastOrderSeq"]:
            raise ValueError("Order cursor does not match the snapshot")

        mid, spread = quotes(view["bids"], view["asks"])
        time_us = view["bookTimeUs"]
        history = previous.get("history", [])
        if time_us:
            point = [time_us, mid, view["pnl"] or None]
            # Fills can change P&L before the next book arrives.
            if history and history[-1][0] == time_us:
                if history[-1] != point:
                    history = [*history[:-1], point]
            else:
                history = [*history[-(HISTORY_LIMIT - 1):], point]

        view.update(orders=orders[-ORDER_LIMIT:], missingOrders=missing,
                    mid=mid, spread=spread, history=history)
        self.view = view
        return view
