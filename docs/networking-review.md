# Networking review

Findings from reviewing the `net` and `server` modules after the error handling,
heartbeat/timeout and reconnect work. Items are ordered by severity. Line
references point at the code as of the review.

## High

### 1. `SIGPIPE` can terminate the server

`SocketConnection::send` writes through `TcpStream::write_all` and ultimately
`Socket::write`, which calls `::write` (`src/net/src/socket.cpp:280`). Writing to
a socket whose peer has gone away raises `SIGPIPE`, and its default action
terminates the process. Neither a `SIGPIPE` handler/signal ignore nor
`MSG_NOSIGNAL` exists anywhere in the repository.

One abrupt client disconnect can therefore kill the whole server.

Suggested fix: ignore `SIGPIPE` in `main`, or pass `MSG_NOSIGNAL` from the send
path. The existing but currently unused `Socket::send`/`TcpStream::send` pair can
carry the flag.

### 2. Blocking writes on the watchdog thread stall heartbeat for everyone

`Server::watchdog` delivers pings and expiry messages synchronously
(`src/server/src/server.cpp:121`). `deliver` calls `recipient->send(...)`
(`src/server/src/delivery.cpp:25`), which takes `write_mutex_` and then blocks in
`write_all` (`src/server/src/socket_connection.cpp:42`).

If a client stops reading, its worker blocks while holding `write_mutex_`. The
watchdog then blocks on that same mutex while trying to ping it, so pings, AFK
detection, session expiry and worker reaping stop for every client. No
`SO_SNDTIMEO` is set, so the block can last indefinitely.

Suggested fix: keep transport I/O off the watchdog (queue deliveries), or use
non-blocking writes with a deadline/send timeout. This is also where the unused
socket timeout API belongs.

## Medium

### 3. ACK timeout and AFK behavior contradict `PROTOCOL.md`

- The protocol document specifies a 10 s ACK deadline
  (`src/hive/PROTOCOL.md:165`), but `ACK_TIMEOUT` is 5 s
  (`src/server/include/server/connection_registry.hpp:24`).
- The document says a late client is "marked AFK until it sends an ACK"
  (`src/hive/PROTOCOL.md:166`), while the watchdog closes it immediately
  (`src/server/src/server.cpp:125`). The registry tests assert the recoverable
  semantics, but the running server never allows recovery.
- `PING` is missing from the protocol's command list, and the document
  contradicts itself about `START`: line 161 says login replies including
  `START` are not acked, line 165 says `START` must be acked. The code follows
  line 165, as does the Python client.

Decide which behavior is intended, then align code, tests and documentation.

### 4. Per-connection ACK queue has no message identity

`expect` appends deadlines and `acknowledge` pops the front without matching a
message (`src/server/src/connection_registry.cpp:72`). TCP ordering and the
current client make this work, but it is fragile: if a client ever skips or
coalesces one ACK, every later deadline shifts and it can be disconnected for
the wrong message.

Consider tagging ACKs with a sequence number, or documenting the strict
one-ACK-per-ack-required-message requirement.

### 5. `record_error` can register an entry with a null client

Unlike `expect` and `attach_session`, `record_error` uses
`connections_[&client]` directly (`src/server/src/connection_registry.cpp:137`).
The default-constructed entry has a null `client` and an epoch `last_received`,
so a later `due_pings` would pass the idle check and dereference the null client
(`src/server/src/connection_registry.cpp:65`).

Not reachable from the current server because connections are registered before
`serve`, but it is a latent crash and the tests call `record_error` with
unregistered connections. Route it through `entry(client)` or a checked lookup.

### 6. `accept_loop` stops permanently on resource exhaustion

`EMFILE`/`ENFILE`/`ENOSPC` map to `ErrorKind::StorageFull`
(`src/net/src/error.cpp:170`), which is not treated as transient, so the accept
loop breaks (`src/server/src/server.cpp:143`) and the server never accepts
again. Prefer a backoff-and-continue policy for resource exhaustion.

### 7. Reconnect has no authentication

`handle_reconnect` resumes a session from `nick` + `lobby` alone
(`src/server/src/lobby_manager.cpp:140`), so any client that knows a nick can
take over that session. Acceptable for the project if intentional, but should be
an explicit decision.

## Low

### 8. Exact-size frames are rejected

`SocketConnection::frames` rejects a line whose size equals `max_size`
(`src/server/src/socket_connection.cpp:34`), so a valid line of exactly
`MAX_LINE` bytes is treated as malformed. The same branch also logs empty lines
as "too long input". Harmless with `MAX_BODY_LEN` at 9999 versus a 16 KiB line
limit, but worth cleaning up.

### 9. Read errors are reported as EOF

`TcpStreambuf::underflow` turns every read error into `eof`
(`src/net/src/tcp_iostream.cpp:33`), so resets and timeouts look like clean
disconnects. If read timeouts are wired in, the stream layer must distinguish
`WouldBlock`/`TimedOut` from EOF.

### 10. Stale test comment and disabled sanitizers

The comment in `test/unit/server/lobby_tests.cpp:277` describes a
use-after-free in `handle_disconnect` that the current code no longer has:
`session_of` returns a `shared_ptr` by value and `detach_session` only resets the
slot. The built configuration has `SANITIZERS=OFF`; run once with ASan/UBSan to
confirm.

## Dead code after the networking work

Revived by the new server code:

- `Socket::shutdown` / `TcpStream::shutdown` / `Shutdown` —
  `SocketConnection::close`.
- `Socket::set_reuseaddr` — `TcpListener::bind_with_backlog`.
- `Socket::take_error` — only internally from `Socket::connect_timeout`.

Still without a production caller:

- `connect_timeout` (all `Socket`/`TcpStream`/host overloads) and `try_clone`.
- All socket timeout accessors on `Socket` and `TcpStream`: `set_read_timeout`,
  `read_timeout`, `set_write_timeout`, `write_timeout`.
- `set_nonblocking` on `Socket`/`TcpStream`/`TcpListener` — `NonblockingGuard`
  duplicates the `fcntl` logic directly.
- `TcpListener::duplicate`, `TcpListener::take_error`,
  `TcpListener::set_nonblocking`.
- `Socket::file_descriptor()` and `FileDescriptor::valid()`.
- `TcpStream::recv`/`send`/`peek`; `set_nodelay`/`nodelay` are test-only.
- `IoError::os_code()`, `IoError::data()`, `last_os_error()`.

In particular, the socket-level timeout machinery is not connected to anything.
The implemented timeout behavior is only the application-level PING/ACK
watchdog.
