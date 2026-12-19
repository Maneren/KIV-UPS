# KIV/UPS Programmer Documentation

Implementation of the board game Hive: a C++23 game engine and networked
server in `src/`, and a Python/raylib client in `apps/hive_client`.

## Repository layout

| Path                                 | Contents                                                 |
| ------------------------------------ | -------------------------------------------------------- |
| `src/hive`                           | Rule engine: board, pieces, moves, game state            |
| `src/net`                            | POSIX TCP sockets, addresses, streams, iostream adapter  |
| `src/proto`                          | Message types, serialization, deserialization            |
| `src/server`                         | TCP server, connections, watchdog, lobbies, delivery     |
| `src/cli`                            | Command-line option parser                               |
| `src/utils`                          | Header-only helpers and polyfills                        |
| `apps/hive_server`                   | C++ server executable                                    |
| `apps/hive_client`                   | Python GUI client and native engine bindings             |
| `apps/{sample_client,sample_server}` | Bonus exercises                                          |
| `test`                               | C++ unit tests, Python tests, shell end-to-end tests     |
| `cmake`                              | CMake target templates and compiler/linker configuration |
| `justfile`                           | Build, run, test, lint, and format recipes               |

## Engine Representation

- Tiles use [axial hex coordinates](https://www.redblobgames.com/grids/hexagons/#coordinates-axial) `(p, q)`.
- `Board` is a sparse collection of cells, that each holds a stack of pieces, stored bottom-to-top.
- `Game` tracks the current player, result, per-player turn counts and a `Board`.
- `Game::submit` validates and applies a move. This is applied identically by
  the server and both clients.
- `GameResult` is `Ongoing`, `WhiteWins`, or `BlackWins`.
- `Game::from_snapshot` reconstructs a game from resume state (stacks and turn
  counters) for reconnect handling; `Game::clone` is used for optimistic
  rollback savepoints.

## Server architecture

![Hive Server Dependencies](assets/hive_server.dependencies.svg)

### Startup and connection lifecycle

1. `main` parses CLI arguments, binds the socket and starts the server.
2. `Server::run` starts a watchdog thread and enters the accept loop.
3. Each accepted connection is moved into a new `std::jthread` worker.
4. `Server::handle_client` creates a `SocketConnection`, registers it with
   `ConnectionRegistry`, and reads frames until EOF.
5. On exit, `LobbyManager::handle_disconnect` is called, other players are
   notified, the connection is removed from the registry and closed, and the
   worker exits.
6. `Server::~Server` closes all clients and joins worker threads.

### Message path

1. `SocketConnection::frames` splits the input stream on `\n` and rejects
   frames longer than `MAX_MESSAGE_SIZE`.
2. `serde::deserialize<proto::Message>` parses a complete frame to a message struct.
3. `Server::dispatch` maps the message to an operation, which returns a
   `Deliveries` vector containing recipient/message pairs.
4. `deliver` serializes each message, logs it, registers an ACK deadline
   when `proto::requires_ack` is true, and queues the frame in the recipient's
   `SocketConnection`.
5. `SocketConnection` has a writer thread that drains a bounded outbox and
   writes frames to the socket.

### Concurrency

| Thread                | Work                                                          |
| --------------------- | ------------------------------------------------------------- |
| Main thread           | `Server::run`, accept loop                                    |
| Per connection reader | Frame reading, deserialization, dispatch, disconnect handling |
| Per connection writer | Drains the connection outbox and writes to the socket         |
| Watchdog              | One tick per second: PING, AFK detection, session expiry      |

The two thread per connection model is used to prevent single slow client
blocking other players. For example, if player forfeits the game, the opponent
has to be notified. If the write was done from the player's reader thread, it
could block until the opponent reads the message or times out (potentially a
long time), preventing the player from starting a new game.

### Liveness and Errors

- The watchdog sends one `PING` after 10 seconds without input from a client.
- Every ACK-required message registers a deadline of five seconds.
- Missing an ACK marks the client AFK and closes its connection. The session
  remains reconnectable for the grace period.
- Malformed frames, oversized lines and semantic violations receive `REJECT`.
  Malformed-frame timestamps are kept in a 10-second window. More than five
  errors in that window closes the connection.
- Accepted messages reset the idle timer and pending ping state.

## Client architecture

### Runtime loop

1. `cli.main` parses arguments, configures logging, creates `NetworkGame`
   and calls `ui.app.run`.
2. Each frame calls `network.poll()`, which drains available frames with
   `select` without blocking the render loop.
3. UI input is converted to a domain move; `GameController` validates it
   against the native game and calls `NetworkGame.submit_move`.
4. `MoveSync` applies local moves optimistically with a savepoint, sends
   `PLACE` or `MOVE`, and rolls back on `REJECT`.
5. `ACK` confirms the pending move. Remote moves apply immediately, except
   while a local move is pending: a matching echo confirms it and other moves
   are deferred until it is settled.
6. `OVER` sets the result and end reason; the UI shows rematch and leave.

### Session states

`ConnectionState`: `CONNECTING`, `CHOOSING`, `LOBBY`, `PLAYING`, `FINISHED`,
`RECONNECTING`, `ERROR`. `START` enters `PLAYING`; `RESUME` enters `PLAYING`
for an ongoing game and `FINISHED` otherwise; `OVER` enters `FINISHED`.

`NetworkGame.view()` builds an immutable `ClientView` once per frame, holding
`SessionStatus` (connection, lobby, opponent availability, error, result) and
`GameView` (render-ready board and interaction data).

### Reconnect

- Transport failure in `CONNECTING`, `LOBBY`, `PLAYING` or `FINISHED` enters
  `RECONNECTING`; the client retries the same lobby with `RECONNECT` (backoff
  1–2 s) and abandons after 22 s.
- `RESUME` restores the board, turn, result and turn counts; an already
  finished game becomes `FINISHED`.
- An unconfirmed local move is re-applied and re-sent after `RESUME` if still
  legal and on the local player's turn; otherwise the server snapshot wins.
- `START` and `RESUME` are acknowledged with `ACK`.

## Protocol

<!-- TODO -->

## External dependencies

### C++

| Dependency                                         | Version | Use                            |
| -------------------------------------------------- | ------- | ------------------------------ |
| C++ standard library                               | C++23   | All modules                    |
| POSIX sockets                                      | system  | `net`                          |
| [spdlog](https://github.com/gabime/spdlog)         | v1.17.0 | Server logging                 |
| [GoogleTest](https://github.com/google/googletest) | v1.18.0 | C++ unit tests                 |
| [nanobind](https://github.com/wjakob/nanobind)     | v3.1.0  | `hive_native` Python extension |

### Python

| Dependency   | Version  | Use                                    |
| ------------ | -------- | -------------------------------------- |
| Python       | >= 3.12  | Client, tests and tooling              |
| `raylib`     | ~= 6.2   | raylib and raygui bindings for the GUI |
| `setuptools` | >= 77    | Python package build backend           |
| `pytest`     | ~= 9.1   | Python tests                           |
| `ruff`       | ~= 0.17  | Python formatting and linting          |
| `ty`         | ~= 0.0   | Python type checking                   |
| `hypothesis` | ~= 6.120 | Property-based tests                   |

## Build, run and test

### With `just`

```bash
just configure                  # configure ./build with Ninja Multi-Config
just build [Debug|Release] [target]
just run Debug hive_server [args...]
just run Debug hive_client [args...]
just test
just lint
just format
```

`just test` builds `all_tests` and runs `ctest` for the selected configuration.

### Without `just`

```bash
cmake -B build [-G "Ninja Multi-Config"] [-DBUILD_PYTHON=ON]
cmake --build build --config [Debug|Release] [--target target]
ctest --test-dir build -C [Debug|Release]
```

### Server

```text
Usage: hive_server [--max-players N] [--max-lobbies N] [address]
```

Default address: `[::]:8080`. If `--max-players` is omitted, the player limit
is unbounded. If `--max-lobbies` is omitted, the lobby limit is unbounded.

### Client

```text
Usage: hive_client [--host HOST] [--port PORT] [--nick NICK] [--lobby LOBBY] [--log-level LEVEL]
```

Default host: `127.0.0.1`, port: `8080`, nick: `$USER`, log level: `INFO`. If
`--lobby` is omitted, the lobby picker is shown. See the [root
README](../README.md) and [client README](../apps/hive_client/README.md) for
build, run and Windows details.
