#!/usr/bin/env python3
"""Run small HTTP backends for trying out the relay. Press Ctrl+C to stop.

    python3 scripts/run_backends.py              # ports 8081, 8082 and 8083
    python3 scripts/run_backends.py 8081 8083    # leave one out, as if it were down
"""

import argparse
import threading
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

HOST = "127.0.0.1"
DEFAULT_PORTS = [8081, 8082, 8083]  # Must match include/backend_pool.hpp


class Handler(BaseHTTPRequestHandler):
    def do_GET(self):
        body = f"Hello from backend {self.server.server_port}\n".encode()
        self.send_response(200)
        self.send_header("Content-Type", "text/plain")
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)

    def log_message(self, format, *args):
        print(f"[{self.server.server_port}] {format % args}", flush=True)


def main():
    parser = argparse.ArgumentParser(description="Run small HTTP backends for the relay.")
    parser.add_argument("ports", nargs="*", type=int, default=DEFAULT_PORTS)
    ports = parser.parse_args().ports

    servers = []
    for port in ports:
        try:
            servers.append(ThreadingHTTPServer((HOST, port), Handler))
        except OSError as error:
            parser.exit(1, f"Cannot listen on {HOST}:{port}: {error.strerror}\n")

    for server in servers:
        threading.Thread(target=server.serve_forever, daemon=True).start()
        print(f"Backend listening on {HOST}:{server.server_port}", flush=True)

    try:
        threading.Event().wait()
    except KeyboardInterrupt:
        print("\nStopped")


if __name__ == "__main__":
    main()
