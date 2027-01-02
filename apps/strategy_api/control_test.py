# SPDX-FileCopyrightText: 2026 Alexey Tkachenko
# SPDX-License-Identifier: LicenseRef-Sustainable-Use-1.0

"""Exercise the private strategy API against a live, single-instrument replay."""

import json
import os
import subprocess
import unittest
from decimal import Decimal
from pathlib import Path

if __package__:
    from .stream_test import receive
    from .web_client.wire import SCHEMA, connect
else:
    from stream_test import receive
    from web_client.wire import SCHEMA, connect


class ControlTest(unittest.TestCase):
    def test_commands(self):
        env = dict(os.environ, NOM_CONFIG_DIR="../config")
        env.pop("NOM_CONFIG", None)
        server = subprocess.Popen([
            Path("build/dev/bin/poc_server"), "--set", "/port=0", "--set", "/sim_feed_handler/stop_after=1m",
            # Leave time to see the cancellation in flight before the terminal report arrives.
            "--set", "/sim_feed_handler/run_speed=2", "--set", "/order_delay/response_us=800000",
        ], env=env, stdout=subprocess.PIPE, text=True)
        self.addCleanup(server.stdout.close)
        self.addCleanup(server.wait, timeout=5)
        self.addCleanup(server.terminate)
        url = server.stdout.readline().strip().removeprefix("Listening on ")
        stream = self.enterContext(connect(url, proxy=None))
        control = self.enterContext(connect(url + "control", proxy=None))

        def until(predicate):
            for _ in range(50):
                view = receive(stream)
                if predicate(view):
                    return view
            self.fail(f"Unexpected status {view['status']} at revision {view['revision']}")

        first = until(lambda view: view["lastOrderSeq"] and Decimal(view["account"]["quote"]["locked"]) > 0)
        run = first["runId"]

        def request(key, kind, payload=None, target=run):
            packet = SCHEMA.Request.new_message(runId=target, requestId=key, **{kind: payload})
            control.send(packet.to_bytes())
            with SCHEMA.Response.from_bytes(control.recv(timeout=4)) as reply:
                self.assertEqual((reply.runId, reply.requestId), (run, key))
                return reply.to_dict()

        self.assertEqual(request("wrong", "stopStrategy", target=run - 1)["error"]["code"], "staleRun")
        stop = request("stop", "stopStrategy")
        self.assertIn("applied", stop)
        until(lambda v: v["status"] == "stopping")
        self.assertEqual(request("early", "startStrategy")["error"]["code"], "invalidState")
        stopped = until(lambda view: view["status"] == "stopped")
        self.assertEqual(Decimal(stopped["account"]["quote"]["locked"]), 0)
        later = until(lambda view: view["bookTimeUs"] > stopped["bookTimeUs"])
        self.assertEqual(later["lastOrderSeq"], stopped["lastOrderSeq"])
        self.assertEqual(later["account"], stopped["account"])

        before = request("read", "getStrategyConfig")
        self.assertEqual(json.loads(before["configJson"])["order_size"], 0.01)
        field = {"path": "/order_size", "valueJson": "0.02"}
        limit = {"path": "/limits/max_position", "valueJson": "0"}

        def update(key, fields):
            return request(key, "setStrategyConfig", {"expectedVersion": before["configVersion"], "fields": fields})

        invalid = {"path": "/account_manager", "valueJson": "{}"}
        self.assertEqual(update("bad", [field, invalid])["error"]["code"], "invalidConfig")
        self.assertEqual(update("lot", [dict(field, valueJson="0.015")])["error"]["code"], "invalidConfig")
        self.assertEqual(request("unchanged", "getStrategyConfig")["configJson"], before["configJson"])
        self.assertEqual(update("duplicate", [field, field])["error"]["code"], "invalidConfig")
        changed = update("change", [field, limit])
        self.assertIn("applied", changed)
        self.assertEqual(changed["configVersion"], before["configVersion"] + 1)
        self.assertEqual(update("change", [field, limit]), changed)
        self.assertEqual(update("change", [field])["error"]["code"], "invalidRequest")
        self.assertEqual(update("stale", [field])["error"]["code"], "staleConfig")
        current = json.loads(request("read-again", "getStrategyConfig")["configJson"])
        self.assertEqual(current, {"order_size": 0.02, "limits": {"max_position": 0}})

        self.assertIn("applied", request("start", "startStrategy"))
        blocked = until(lambda view: view["status"] == "nonTradable")
        self.assertEqual(blocked["lastOrderSeq"], stopped["lastOrderSeq"])
        unlocked = request("clear-limit", "setStrategyConfig", {
            "expectedVersion": changed["configVersion"], "fields": [dict(limit, valueJson="null")]
        })
        self.assertIn("applied", unlocked)
        resumed = until(lambda view: any(o["kind"] == "accepted" for o in view["orders"]))
        self.assertEqual(resumed["runId"], run)
        self.assertEqual(resumed["configVersion"], unlocked["configVersion"])
        self.assertEqual(resumed["orders"][0]["quantity"], "0.02")
        self.assertEqual(request("stop", "stopStrategy"), stop)
        self.assertEqual(until(lambda view: view["revision"] > resumed["revision"] + 2)["status"], "trading")


if __name__ == "__main__":
    unittest.main()
