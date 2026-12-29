#!/usr/bin/env python3
"""End-to-end tests: start the real relay between test clients and test backends.

    make && python3 tests/test_relay.py -v

Set RELAY to test another binary. Ports 8081-8083 must be free, because the
backend addresses are fixed in include/backend_pool.hpp.
"""

import os
import pathlib
import socket
import socketserver
import struct
import subprocess
import threading
import time
import unittest
from concurrent.futures import ThreadPoolExecutor

ROOT = pathlib.Path(__file__).resolve().parent.parent
RELAY = os.environ.get("RELAY", str(ROOT / "build" / "tcp-relay"))
HOST = "127.0.0.1"
BACKEND_PORTS = (8081, 8082, 8083)
BULK = os.urandom(64 * 1024) * 256  # 16 MiB, more than the socket buffers hold


# Backend behaviours: each one handles a single connection.
def echo(conn):
    while data := conn.recv(65536):
        conn.sendall(data)


def bulk_or_echo(conn):
    data = conn.recv(65536)
    if data == b"bulk":
        conn.sendall(BULK)
        return
    conn.sendall(data)
    echo(conn)


def greet_first(conn):
    conn.sendall(b"hello\n")
    echo(conn)


def reply_after_eof(conn):
    size = 0
    while data := conn.recv(65536):
        size += len(data)
    conn.sendall(b"received %d bytes" % size)


def stay_silent(conn):
    while conn.recv(65536):
        pass


def close_early(conn):
    conn.recv(10)


class Backend(socketserver.ThreadingTCPServer):
    allow_reuse_address = True
    daemon_threads = True
    request_queue_size = 128

    def __init__(self, port, behaviour):
        self.behaviour = behaviour
        super().__init__((HOST, port), BackendHandler)


class BackendHandler(socketserver.BaseRequestHandler):
    def handle(self):
        try:
            self.server.behaviour(self.request)
        except OSError:
            pass  # The test closed the connection


class RelayTest(unittest.TestCase):
    def start(self, behaviour=echo, ports=BACKEND_PORTS):
        for port in ports:
            backend = Backend(port, behaviour)
            self.addCleanup(backend.server_close)
            threading.Thread(target=backend.serve_forever, args=(0.02,), daemon=True).start()
            self.addCleanup(backend.shutdown)

        with socket.create_server((HOST, 0)) as probe:
            self.port = probe.getsockname()[1]
        self.relay = subprocess.Popen(
            [RELAY, HOST, str(self.port)], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL
        )
        self.addCleanup(self.relay.wait)
        self.addCleanup(self.relay.kill)
        self.wait_until(self.is_listening, "the relay did not start listening")
        time.sleep(0.1)  # Let the session made by is_listening() close

    def wait_until(self, condition, message, timeout=3):
        deadline = time.monotonic() + timeout
        while not condition():
            if time.monotonic() > deadline:
                self.fail(message)
            time.sleep(0.02)

    def is_listening(self):
        try:
            socket.create_connection((HOST, self.port), timeout=1).close()
            return True
        except ConnectionRefusedError:
            return False

    def connect(self):
        client = socket.create_connection((HOST, self.port), timeout=3)
        self.addCleanup(client.close)
        return client

    def ask(self, client, message):
        client.sendall(message)
        return client.recv(65536)

    def read_all(self, client):
        received = bytearray()
        while data := client.recv(1 << 20):
            received += data
        return bytes(received)

    def exchange(self, payload):
        """Send payload, half-close, and return everything that comes back."""

        def send():
            try:
                client.sendall(payload)
                client.shutdown(socket.SHUT_WR)
            except OSError:
                pass  # The reply shows what went wrong

        with socket.create_connection((HOST, self.port), timeout=3) as client:
            sender = threading.Thread(target=send)
            sender.start()
            try:
                return self.read_all(client)
            finally:
                sender.join()

    def open_fds(self):
        return len(os.listdir(f"/proc/{self.relay.pid}/fd"))

    def cpu_use(self, seconds=0.5):
        """Fraction of one CPU core the relay uses."""

        def ticks():
            stat = pathlib.Path(f"/proc/{self.relay.pid}/stat").read_text()
            user, system = stat.rsplit(")", 1)[1].split()[11:13]
            return int(user) + int(system)

        before = ticks()
        time.sleep(seconds)
        return (ticks() - before) / os.sysconf("SC_CLK_TCK") / seconds

    def test_binary_data_is_unchanged(self):
        self.start()
        payload = bytes(range(256))
        self.assertEqual(self.exchange(payload), payload)

    def test_several_messages_on_one_connection(self):
        self.start()
        client = self.connect()
        for message in (b"one", b"two", b"three"):
            self.assertEqual(self.ask(client, message), message)

    def test_large_transfer(self):
        self.start()
        payload = os.urandom(4 << 20)
        self.assertTrue(self.exchange(payload) == payload, "data was lost or changed")

    def test_backend_can_speak_first(self):
        self.start(greet_first)
        self.assertEqual(self.connect().recv(100), b"hello\n")

    def test_reply_still_arrives_after_client_half_closes(self):
        self.start(reply_after_eof)
        self.assertEqual(self.exchange(b"x" * 100_000), b"received 100000 bytes")

    def test_idle_client_does_not_block_others(self):
        self.start()
        self.connect()
        self.assertEqual(self.ask(self.connect(), b"hi"), b"hi")

    def test_concurrent_clients_get_their_own_data(self):
        self.start()
        payloads = [bytes([i]) * 20_000 for i in range(50)]
        with ThreadPoolExecutor(len(payloads)) as pool:
            replies = list(pool.map(self.exchange, payloads))
        self.assertTrue(replies == payloads, "data was lost or mixed between clients")

    def test_slow_client_does_not_block_others(self):
        self.start(bulk_or_echo)
        slow = self.connect()
        slow.sendall(b"bulk")
        time.sleep(0.3)  # Not reading, so every buffer on the way fills up

        self.assertEqual(self.ask(self.connect(), b"hi"), b"hi")
        self.assertLess(self.cpu_use(), 0.2, "the relay is busy-looping")
        self.assertTrue(self.read_all(slow) == BULK, "data was lost or changed")

    def test_relay_survives_client_reset(self):
        self.start(stay_silent)
        before = self.open_fds()
        client = self.connect()
        client.sendall(b"x")
        time.sleep(0.1)
        client.setsockopt(socket.SOL_SOCKET, socket.SO_LINGER, struct.pack("ii", 1, 0))
        client.close()  # Sends RST instead of FIN
        self.wait_until(lambda: self.open_fds() == before, "the session was not closed")

    def test_relay_survives_backend_closing_early(self):
        self.start(close_early)
        for _ in range(10):
            client = self.connect()
            try:
                for _ in range(5):
                    client.sendall(b"x" * 1000)
                    time.sleep(0.005)
            except OSError:
                pass  # Expected: the relay passes the close on
        self.assertIsNone(self.relay.poll(), "the relay exited")

    def test_other_backends_work_when_two_are_down(self):
        self.start(ports=BACKEND_PORTS[:1])
        served = 0
        for _ in range(6):
            try:
                served += self.exchange(b"hi") == b"hi"
            except ConnectionResetError:
                pass  # Round robin picked a backend that is down
        self.assertEqual(served, 2)

    def test_finished_sessions_are_cleaned_up(self):
        self.start()
        before = self.open_fds()
        for _ in range(20):
            self.exchange(b"hi")
        self.wait_until(lambda: self.open_fds() == before, "the relay leaks fds")
        self.assertLess(self.cpu_use(), 0.2, "the relay is busy-looping")


if __name__ == "__main__":
    unittest.main()
