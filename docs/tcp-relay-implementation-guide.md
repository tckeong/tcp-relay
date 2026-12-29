# TCP Relay — Implementation Guide

## 1. Goal

Build a small TCP relay in C++23 on Linux, starting with blocking sockets and gradually extending it into a concurrent, event-driven program.

The primary goal is to understand Linux network programming and build the relay yourself, rather than maximize the number of features.

### Final MVP

- Listen on a configurable local address and port.
- Establish one upstream TCP connection for each accepted client.
- Forward arbitrary bytes in both directions.
- Support concurrent clients using nonblocking sockets and level-triggered `epoll`.
- Handle partial I/O, TCP half-closes, backpressure and connection cleanup.

Keep load balancing, health checks, TLS, advanced optimization and production deployment outside the MVP.

## 2. Mental model

```text
                    +----------- TCP relay -----------+
 Client <-- TCP A -->| client socket   upstream socket |<-- TCP B --> Backend
                    +---------------------------------+
```

Each relay session owns two connected sockets. The listening socket is separate and is used only to accept new clients.

The relay does not interpret HTTP or other application protocols. TCP provides an ordered byte stream, not message boundaries. A single read need not correspond to a single write by the peer.

Use loopback and a single fixed backend initially:

```text
127.0.0.1:8080 (relay) -> 127.0.0.1:9000 (backend)
```

## 3. Implementation stages

Complete each stage before introducing the next abstraction. Commit each working version so you can compare designs.

### Stage 0 — Set up

- [ ] Create an empty C++23 project with CMake.
- [ ] Build and run a minimal executable on Linux.
- [ ] Enable compiler warnings and debug symbols.

**Done when:** you can build, run and debug the executable with GDB.

### Stage 1 — Blocking TCP echo server

**Learn:** socket lifecycle, descriptors, blocking I/O and TCP byte streams.

- [ ] Create a TCP socket with `socket()`.
- [ ] Bind it with `bind()` and start listening with `listen()`.
- [ ] Accept a client with `accept()`.
- [ ] Receive bytes using `recv()` and echo them with `send()`.
- [ ] Handle short writes, interrupted calls, EOF and socket errors; use `MSG_NOSIGNAL` on sends to avoid termination by SIGPIPE, and close descriptors correctly.

**Experiment:** connect using `nc 127.0.0.1 8080`. Use `ss -tnp` to distinguish the listener from the connected socket. Observe the syscalls with `strace -f -e trace=network`.

**Done when:** a client can send text and binary data and receive exactly the same bytes.

### Stage 2 — Blocking TCP relay

**Learn:** outgoing connections and independent bidirectional streams.

- [ ] Accept one client as before.
- [ ] Create a separate socket and use `connect()` to reach the backend.
- [ ] Forward bytes from the client to the backend, handling partial writes.
- [ ] Add reverse forwarding. For this blocking experiment, use two threads, one per direction, so one blocked read cannot prevent traffic in the other direction.
- [ ] On EOF in one direction, forward all remaining bytes, then call `shutdown(destination, SHUT_WR)`. Keep the other direction alive.
- [ ] On fatal errors, coordinate shutdown of both sockets to unblock the workers; join them before releasing descriptors.

**Experiment:** start a local HTTP backend:

```sh
python3 -m http.server 9000 --bind 127.0.0.1
curl --max-time 5 http://127.0.0.1:8080/
```

Start the relay separately, listening on 8080 and targeting 9000. Run the HTTP server in a directory with no sensitive files.

**Done when:** a request reaches the backend and its response reaches the client through the relay. Also check an echo backend and a backend that sends data before the client sends anything.

### Stage 3 — Concurrent blocking relay

**Learn:** concurrency, ownership and the limitations of blocking I/O.

- [ ] Keep accepting clients while existing sessions are active.
- [ ] Give every session its own client and upstream sockets.
- [ ] Manage one session worker and its reverse-direction worker with clear ownership.
- [ ] Ensure completed workers are joined or otherwise reclaimed safely.

**Experiment:** open several connections concurrently. Leave one idle or deliberately slow and observe whether others still work. Inspect thread counts with `ps -T -p <pid>`.

**Done when:** concurrent clients receive their own correct responses, and finished sessions release their threads and descriptors.

### Stage 4 — Nonblocking event loop

**Learn:** nonblocking I/O, readiness, multiplexing and asynchronous connect.

Build this as a separate implementation or branch.

- [ ] Build a nonblocking echo server using `epoll_create1()`, `epoll_ctl()` and `epoll_wait()`.
- [ ] Make the listener nonblocking; use `accept4()` with `SOCK_NONBLOCK | SOCK_CLOEXEC`.
- [ ] Handle `EAGAIN` / `EWOULDBLOCK` without waiting or busy-looping.
- [ ] Add a session containing two nonblocking sockets.
- [ ] Handle upstream `connect()`: immediate success, `EINPROGRESS` or failure. Check `SO_ERROR` on connection-completion readiness.
- [ ] Forward data using independent queues; retain bytes that cannot yet be written.
- [ ] Use writable notifications only while connecting or while output is pending.
- [ ] Remove watches and release sessions safely. Use stable registration IDs so stale events cannot affect a reused descriptor.

**Experiment:** compare idle CPU usage and thread count with the blocking version. Deliberately connect to an unavailable backend.

**Done when:** one event-loop thread can relay multiple sessions without blocking on any client or backend.

### Stage 5 — Correctness and reliability

**Learn:** resource limits, lifecycle management and TCP closure semantics.

- [ ] Give each direction a bounded buffer, initially 32 KiB.
- [ ] Stop reading a source when its buffer is full; resume after the destination consumes bytes.
- [ ] Treat read EOF separately from fatal errors. Flush queued bytes before propagating an orderly FIN with `shutdown(SHUT_WR)`.
- [ ] Handle hangup/error events, preserving readable tail bytes. Confirm EOF with `recv()`, not just a readiness flag. Avoid spinning on persistent hangups when no progress is possible.
- [ ] Close a session on fatal errors, or normally when both directions finish.
- [ ] Limit concurrent sessions; handle upstream failures and clean up partial initialization.
- [ ] Use RAII for descriptors and keep one clear session cleanup path.

**Done when:** large transfers, slow readers, half-closed connections and failed backends are handled without corrupting data or leaking descriptors. Buffer size stays bounded even when a recipient stops reading.

This completes the MVP.

### Stage 6 — Optional improvements

Only after the MVP is understood and working:

- Add connection and idle timeouts.
- Handle graceful process shutdown.
- Add basic metrics and measure throughput, latency, CPU and memory.
- Compare the blocking and event-driven approaches on the same workloads.
- Explore multiple backends, round-robin selection and health checks.

## 4. Event-driven design reference

Use this only after implementing the blocking versions.

```text
          read             buffered bytes              write
 Client -------> [ Client-to-backend buffer ] ------------> Backend
 Client <------- [ Backend-to-client buffer ] <------------ Backend
          write                                            read
```

Each direction independently tracks its queue, source EOF and whether its destination write side has been shut down.

| Condition | Event-loop action |
|---|---|
| Source readable and queue has room | Read, append actual bytes received |
| Destination writable and queue has bytes | Send, remove only actual bytes sent |
| Queue full | Pause source reads |
| Queue has room again | Resume source reads |
| Queue empty | Disable destination write interest unless connecting |
| Source EOF and queue drained | Shut down destination write side |
| Both directions finished, or fatal error | Clean up session |

Keep readiness handling level-triggered initially. A readiness event is an opportunity to attempt I/O, not a guarantee that the operation will complete.

Possible components (introduce them only when useful):

| Component | Responsibility |
|---|---|
| `UniqueFd` | Own and close a file descriptor using RAII |
| `Listener` | Listen and accept clients |
| `Session` | Own both sockets and forwarding state |
| `Buffer` | Hold pending bytes in one direction |
| `EventLoop` | Manage epoll registrations, dispatch events and own sessions |

Start with just `src/main.cpp` and `CMakeLists.txt`. Extract components as real responsibilities become apparent.

## 5. Minimal verification checklist

Start with small manual experiments; automate important regressions once the behavior is understood.

| Test | Expected outcome |
|---|---|
| Text and binary echo | Exact byte-for-byte match |
| Backend sends first | Data arrives without a client request |
| Concurrent clients | No mixed or lost data |
| Payload larger than buffer | Entire stream arrives in order |
| Slow recipient | Memory is bounded; other sessions make progress |
| Client or backend sends FIN first | Remaining bytes and reverse traffic are preserved |
| Backend unavailable or disconnects unexpectedly | Affected session closes cleanly |
| Repeated short connections | FD and thread counts return to baseline |

## 6. Learning workflow

1. Read the relevant manual pages before implementing a new mechanism.
2. Sketch expected behavior and ownership in your own words.
3. Write the first implementation yourself.
4. Run an experiment and inspect what happens using GDB, strace, ss or tcpdump.
5. Ask AI for explanations, debugging hints or a code review, rather than a complete replacement.
6. Record what you learned in a short commit note.

Useful local references: `man 7 tcp`, `man 2 socket`, `man 2 bind`, `man 2 listen`, `man 2 accept`, `man 2 connect`, `man 2 recv`, `man 2 send`, `man 2 shutdown`, `man 7 epoll`, `man 2 epoll_ctl` and `man 2 getsockopt`.

**Success:** you can trace a byte from client to backend, explain why the relay needs two independent flows, debug failed connections and justify every major abstraction in your code.
