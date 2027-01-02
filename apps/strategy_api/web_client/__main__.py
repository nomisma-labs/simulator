# SPDX-FileCopyrightText: 2026 Alexey Tkachenko
# SPDX-License-Identifier: LicenseRef-Sustainable-Use-1.0

"""Share the strategy stream and start/stop controls with local browser tabs."""

import argparse
import json
import re
import sys
import threading
from decimal import InvalidOperation
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from urllib.parse import urlsplit

if __package__:
    from .monitor import Monitor
    from .wire import SCHEMA, WebSocketException, capnp, connect
else:
    from monitor import Monitor  # Also allow running the source directory directly.
    from wire import SCHEMA, WebSocketException, capnp, connect


STATIC = Path(__file__).resolve().parent / "static"
ASSETS = {
    "/": ("index.html", "text/html"),
    "/static/app.js": ("app.js", "text/javascript"),
    "/static/style.css": ("style.css", "text/css"),
}


class Gateway:
    def __init__(self, url):
        self.url = url
        self.monitor = Monitor()
        self.changed = threading.Condition()
        self.stop = threading.Event()
        self.data = b'{"connection":"connecting"}'

    def publish(self, connection):
        data = json.dumps({**self.monitor.view, "connection": connection},
                          separators=(",", ":"), allow_nan=False).encode()
        with self.changed:
            self.data = data
            self.changed.notify_all()

    def command(self, data):
        if not isinstance(data, dict) or set(data) != {"runId", "requestId", "kind"}:
            raise ValueError("Expected runId, requestId and kind")
        key = data["requestId"]
        kind = data["kind"]
        if kind not in ("startStrategy", "stopStrategy"):
            raise ValueError("Only Start and Stop are available in the browser")
        if not isinstance(key, str) or not re.fullmatch(r"[a-zA-Z0-9_-]{1,128}", key):
            raise ValueError("Invalid requestId")
        view = json.loads(self.data)
        if view["connection"] != "live" or data["runId"] != view["runId"]:
            return 409, {"error": "No matching live run. Check the latest strategy status."}

        request = SCHEMA.Request.new_message(runId=int(view["runId"]), requestId=key, **{kind: None})
        with connect(self.url + "control", proxy=None, open_timeout=2, close_timeout=1, max_size=16384) as socket:
            socket.send(request.to_bytes())
            payload = socket.recv(timeout=5)
        if not isinstance(payload, bytes):
            raise ConnectionError("Expected a binary command reply")
        with SCHEMA.Response.from_bytes(payload) as response:
            if response.requestId != key or str(response.runId) != view["runId"]:
                raise ConnectionError("Reply belongs to another command or run")
            if response.which() == "error":
                return 409, {"error": response.error.detail, "requestId": key}
            if response.which() != "applied":
                raise ConnectionError("Unexpected reply")
        return 200, {"requestId": key, "status": "applied"}

    def follow(self):
        # All tabs share the same stream. Slow browsers skip to its most recent view.
        url = self.url
        last_error = None
        while not self.stop.is_set():
            try:
                with connect(url, proxy=None, open_timeout=3, close_timeout=1, max_size=1024 * 1024) as socket:
                    while not self.stop.is_set():
                        view = self.monitor.receive(socket.recv(timeout=5))
                        last_error = None
                        if view["status"] in ("finished", "failed"):
                            self.publish("ended")
                            break
                        self.publish("live")
            except (OSError, WebSocketException, capnp.KjException, ValueError, KeyError, InvalidOperation) as error:
                if self.monitor.view.get("status") not in ("finished", "failed") and str(error) != last_error:
                    print(f"Waiting for {url} ({error})", file=sys.stderr, flush=True)
                    self.publish("reconnecting" if self.monitor.view else "connecting")
                    last_error = str(error)
            # Keep the closing view visible and pick up the next run automatically.
            self.stop.wait(1)


class Handler(BaseHTTPRequestHandler):
    timeout = 5

    def local_request(self):
        host = self.headers.get("Host", "")
        origin = self.headers.get("Origin")
        return re.fullmatch(r"(localhost|127\.0\.0\.1)(:\d+)?", host) and origin in (None, "http://" + host)

    def do_POST(self):
        if not self.local_request():
            return self.send_error(403)
        if self.path != "/api/v1/commands":
            return self.send_error(404)
        if self.headers.get_content_type() != "application/json":
            return self.send_error(415)
        try:
            length = int(self.headers.get("Content-Length", "0"))
            if not 0 < length <= 1024:
                return self.send_error(413)
            data = json.loads(self.rfile.read(length))
            status, body = self.server.gateway.command(data)
        except ValueError as error:
            status, body = 400, {"error": str(error)}
        except (OSError, WebSocketException, capnp.KjException):
            status, body = 503, {"error": "Command outcome unknown. Check the latest strategy status."}
        self.reply("application/json", json.dumps(body).encode(), status)

    def do_GET(self):
        if not self.local_request():
            self.send_error(403)
            return
        path = urlsplit(self.path).path
        gateway = self.server.gateway
        if path in ASSETS:
            name, mime = ASSETS[path]
            self.reply(mime, (STATIC / name).read_bytes())
        elif path == "/api/v1/snapshot":
            self.reply("application/json", gateway.data)
        elif path == "/api/v1/stream":
            self.stream(gateway)
        else:
            self.send_error(404)

    def reply(self, mime, body, status=200):
        self.send_response(status)
        self.send_header("Content-Type", mime + "; charset=utf-8")
        self.send_header("Content-Length", str(len(body)))
        self.send_header("Cache-Control", "no-store")
        self.end_headers()
        self.wfile.write(body)

    def stream(self, gateway):
        self.send_response(200)
        self.send_header("Content-Type", "text/event-stream")
        self.send_header("Cache-Control", "no-cache")
        self.send_header("X-Accel-Buffering", "no")
        self.end_headers()
        previous = None
        try:
            while not gateway.stop.is_set():
                with gateway.changed:
                    gateway.changed.wait_for(lambda: previous is not gateway.data, timeout=3)
                    current = gateway.data
                if previous is current:
                    self.wfile.write(b": heartbeat\n\n")
                else:
                    self.wfile.write(b"event: snapshot\ndata: " + current + b"\n\n")
                    previous = current
        except (ConnectionError, TimeoutError):
            pass


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--host", default="127.0.0.1", help="poc_server host")
    parser.add_argument("--port", type=int, default=8766, help="poc_server WebSocket port (default 8766)")
    parser.add_argument("--http-port", type=int, default=8765, help="Local HTTP port (default 8765, 0 for automatic)")
    args = parser.parse_args()
    if not 1 <= args.port <= 65535 or not 0 <= args.http_port <= 65535:
        parser.error("Expected --port 1..65535 and --http-port 0..65535")

    url = f"ws://{args.host}:{args.port}/"
    try:
        server = ThreadingHTTPServer(("127.0.0.1", args.http_port), Handler)
    except OSError as error:
        parser.exit(1, f"Cannot open the local HTTP server ({error})\n")
    with server:
        gateway = server.gateway = Gateway(url)
        reader = threading.Thread(target=gateway.follow, daemon=True)
        reader.start()
        print(f"Strategy monitor http://127.0.0.1:{server.server_port}/  ←  {url}", flush=True)
        try:
            server.serve_forever()
        except KeyboardInterrupt:
            pass
        finally:
            gateway.stop.set()


if __name__ == "__main__":
    main()
