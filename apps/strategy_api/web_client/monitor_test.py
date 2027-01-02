# SPDX-FileCopyrightText: 2026 Alexey Tkachenko
# SPDX-License-Identifier: LicenseRef-Sustainable-Use-1.0

"""Exercise the browser view using the same binary schema as poc_server."""

import unittest

if __package__:
    from .monitor import HISTORY_LIMIT, ORDER_LIMIT, SCHEMA, Monitor
else:
    from monitor import HISTORY_LIMIT, ORDER_LIMIT, SCHEMA, Monitor


def frame(revision, seqs=(), **fields):
    snapshot = {
        "runId": 2**64 - 1,
        "revision": revision,
        "symbol": "okx_perp.BTC-USDT-SWAP",
        "status": "trading",
        "bookTimeUs": revision * 100_000,
        "bids": [{"price": "47785.30", "quantity": "1.20"}],
        "asks": [{"price": "47785.31", "quantity": "0.10"}],
        "orders": [{"seq": seq, "orderId": 2**63 + seq} for seq in seqs],
        "lastOrderSeq": seqs[-1] if seqs else 0,
    }
    return SCHEMA.Snapshot.new_message(**(snapshot | fields)).to_bytes()


class MonitorTest(unittest.TestCase):
    def setUp(self):
        self.monitor = Monitor()

    def test_book_and_decimal_precision(self):
        starting = SCHEMA.Snapshot.new_message(runId=2**64 - 1, revision=1, symbol="okx_perp.BTC-USDT-SWAP")
        view = self.monitor.receive(starting.to_bytes())
        self.assertEqual((view["orders"], view["history"], view["mid"]), ([], [], None))
        view = self.monitor.receive(frame(2, [1]))
        self.assertEqual(view["runId"], str(2**64 - 1))
        self.assertEqual(view["orders"][0]["orderId"], str(2**63 + 1))
        self.assertEqual((view["mid"], view["spread"]), ("47785.305", "0.01"))
        self.assertEqual(view["bids"][0]["quantity"], "1.20")
        view = self.monitor.receive(frame(3, bookTimeUs=200_000, lastOrderSeq=1))
        self.assertEqual(view["history"], [[200_000, "47785.305", None]])
        view = self.monitor.receive(frame(4, lastOrderSeq=1, status="nonTradable", asks=[]))
        self.assertEqual((view["asks"], view["mid"], view["spread"]), ([], None, None))
        self.assertEqual(view["history"][-1], [400_000, None, None])

    def test_pnl_and_price_share_book_time(self):
        first = self.monitor.receive(frame(1, pnl="0"))
        updated = self.monitor.receive(frame(2, bookTimeUs=100_000, pnl="-0.0005"))
        self.assertEqual(first["history"], [[100_000, "47785.305", "0"]])
        self.assertEqual(updated["history"], [[100_000, "47785.305", "-0.0005"]])
        self.monitor.receive(frame(3, status="stopped", asks=[], pnl="1.2500"))
        view = self.monitor.receive(frame(4, status="stopped"))
        self.assertEqual(view["history"], [
            [100_000, "47785.305", "-0.0005"],
            [300_000, None, "1.2500"],
            [400_000, "47785.305", None],
        ])
        reset = self.monitor.receive(frame(1, runId=42))
        self.assertEqual(reset["history"], [[100_000, "47785.305", None]])

    def test_reconnect_overlap_gaps_and_run_reset(self):
        self.monitor.receive(frame(10, [7, 8]))
        self.monitor.receive(frame(11, [7, 8, 9]))
        view = self.monitor.receive(frame(20, [12, 13], status="finished"))
        self.assertEqual([o["seq"] for o in view["orders"]], [7, 8, 9, 12, 13])
        self.assertEqual(view["missingOrders"], 8)
        view = self.monitor.receive(frame(1, [1], runId=42))
        self.assertEqual([o["seq"] for o in view["orders"]], [1])
        self.assertEqual(view["missingOrders"], 0)
        self.assertEqual(len(view["history"]), 1)

    def test_retention_is_distinct_from_missing_reports(self):
        for i in range(1, HISTORY_LIMIT + 4):
            view = self.monitor.receive(frame(i, [i]))
        self.assertEqual(len(view["history"]), HISTORY_LIMIT)
        self.assertEqual(len(view["orders"]), ORDER_LIMIT)
        self.assertEqual(view["orders"][0]["seq"], HISTORY_LIMIT + 4 - ORDER_LIMIT)
        self.assertEqual(view["missingOrders"], 0)

    def test_invalid_frames_leave_the_last_view_intact(self):
        valid = self.monitor.receive(frame(1, [1]))
        for bad in ("text", b"short", frame(2) * 2, frame(1), frame(2, [2, 2]),
                    frame(2, [2, 1]), frame(2, [2], lastOrderSeq=3)):
            with self.assertRaises(ValueError):
                self.monitor.receive(bad)
            self.assertIs(self.monitor.view, valid)


if __name__ == "__main__":
    unittest.main()
