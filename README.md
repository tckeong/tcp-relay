# TCP Relay

A simple TCP relay in C++23 for Linux, and an MVP for a load balancer. Built with
help from Claude Code.

It accepts TCP clients, connects each one to a backend, and forwards bytes in both
directions. One thread serves all clients, using nonblocking sockets and `epoll`.

## Features

- Round-robin choice of backend for each new client
- A slow or idle client doesn't hold up the others
- Bounded memory: 32 KiB per direction, and at most 500 sessions at once
- Half-closed connections keep working in the other direction

## Build

You need Linux, `make` or CMake 3.20+, and a compiler with C++23 `<print>` support.
It has been tested with GCC 15.

```sh
make
```

Or with CMake:

```sh
cmake -S . -B build
cmake --build build
```

## Run

```sh
./build/tcp-relay <IP_ADDRESS> <PORT>
```

This is the address the relay listens on. The backends are `127.0.0.1` ports 8081,
8082 and 8083; change them in `include/backend_pool.hpp`.

## Try it

Start three small HTTP backends:

```sh
python3 scripts/run_backends.py
```

In a second terminal, start the relay:

```sh
./build/tcp-relay 127.0.0.1 8080
```

In a third, run this a few times. Each request goes to the next backend:

```sh
curl http://127.0.0.1:8080/
```

To see what happens when a backend is down, leave out its port:

```sh
python3 scripts/run_backends.py 8081 8083
```

Press Ctrl+C to stop the relay or the backends.

## Test

The tests need Python 3.8+ and free ports 8081-8083, so stop the demo backends first.

```sh
make
python3 tests/test_relay.py -v
```

To test a build with sanitizers:

```sh
make SANITIZE=address,undefined
RELAY=build/address,undefined/tcp-relay python3 tests/test_relay.py -v
```

## Limitations

- IPv4 only, with no TLS
- If the chosen backend is down, the client is disconnected; no other backend is tried
- No connection or idle timeouts
