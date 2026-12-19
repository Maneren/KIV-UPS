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
- `Game::from_snapshot` reconstructs a game from stacks and turn counters for reconnect handling.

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

### Modules

| Package               | Responsibility                                                                         |
| --------------------- | -------------------------------------------------------------------------------------- |
| `hive_client.domain`  | Python value types: pieces, players, coordinates, moves, game results, name validation |
| `hive_client.wire`    | Message dataclasses, pure codec, buffered TCP transport                                |
| `hive_client.app`     | Network session, controller, optimistic move sync, session state, view model           |
| `hive_client.ui`      | raylib render loop, input, renderer, layout, lobby picker, prompts, status line        |
| `hive_client.logging` | Standard-library logging to stderr                                                     |
| `hive_client.cli`     | Argument parsing, logging setup, application startup                                   |
| `hive_client.native`  | nanobind extension `hive_native` exposing the C++ rule engine                          |

Python dependencies are declared in `apps/hive_client/pyproject.toml`. The
native extension links only `hive` and imports Python domain classes for
return values and arguments.

### Layering

- `domain` contains no raylib, socket or engine code.
- `wire.codec` is pure: it converts complete frame strings to message
  dataclasses and client commands back to strings.
- `wire.transport.HiveClient` owns the TCP socket and its target address,
  buffers received text, and returns parsed messages. It raises `ValueError`
  on malformed frames and `ConnectionError` on EOF. Its TCP socket enables aggressive keepalive
  (5-second idle, 3 probes every 2 seconds) and a 15-second `TCP_USER_TIMEOUT`
  so a pulled cable surfaces as a socket error instead of hanging.
- `app.network.NetworkGame` owns the transport, `Session`, `MoveSync` and a
  `GameController` around `hive_native.Game`. It handles all server messages
  and delegates session state changes to `Session` transition methods. Message types are checked against the session
  state, native-engine calls are guarded, and a malformed or out-of-state
  message closes the transport and enters `ERROR`.
- `app.controller.GameController` converts UI intents into validated moves.
  It contains no raylib or windowing code.
- `app.view` produces immutable `GameView` snapshots consumed by the renderer.
- `ui.app.run` is the raylib loop and is the only layer that reads input and
  draws. Modal panels share drawing helpers and the lobby picker owns its
  field buffers, action requests and validation error.

### Runtime loop

1. `cli.main` parses arguments, configures logging, creates `NetworkGame`
   without connecting, and calls `ui.app.run`.
2. The render loop targets 60 FPS. Each frame calls `network.poll()`.
3. The picker starts with the server address, nick and optional lobby
   prefilled. Editing the server field and pressing Connect (or joining)
   calls `NetworkGame.connect_to`, which opens a new transport to that
   endpoint without restarting the client. Returning to the picker from an
   error closes the old transport and requires an explicit reconnect.
4. `poll` drains all available frames using `select`; it does not block the
   render loop. A local UI action is submitted through the controller.
5. UI input is converted to a domain move; `GameController` validates it
   against the native game and calls `NetworkGame.submit_move`.
6. `MoveSync.submit` applies the move optimistically to the native game and
   stores a snapshot. The client sends `PLACE` or `MOVE`.
7. The server replies with `ACK` to the sender and relays the move to the
   opponent. `Ack` confirms the pending local move. A remote move is applied
   immediately; if a local move is pending, a matching echo confirms it and
   other moves are deferred until the pending move is settled.
8. `REJECT` rolls back the pending move to its snapshot, then applies any
   deferred remote moves.
9. `OVER` sets the result and end reason. The UI displays rematch and leave
   actions.

### Session states

`ConnectionState` contains `CONNECTING`, `CHOOSING`, `LOBBY`, `PLAYING`,
`FINISHED`, `RECONNECTING` and `ERROR`.

- `CHOOSING` is entered when no lobby was supplied; `LIST` requests populate
  the lobby picker.
- `START` enters `PLAYING`. `RESUME` enters `PLAYING` for an ongoing game and
  `FINISHED` otherwise. `OVER` enters `FINISHED`.
- `SessionStatus` is a read-only snapshot used by the status line and end
  prompts. It includes connection state, lobby information, opponent,
  opponent availability, error and result fields.

### Reconnect

- A transport failure while in `CONNECTING`, `LOBBY`, `PLAYING` or `FINISHED`
  closes the transport and enters `RECONNECTING`.
- The client reconnects to the same lobby and sends `RECONNECT` with its nick.
- Retry delay starts at 1 second and doubles up to 2 seconds.
- The client abandons reconnection 22 seconds after detecting the failure. TCP
  keepalive detects a dead link in about 11 seconds, so a cable replugged at
  around 30 seconds still reconnects, while a long outage shows the error
  screen near 33 seconds. The server grace period is 30 seconds from
  detection.
- `RESUME` restores the board snapshot, current player, result and turn
  counts. A game already over becomes `FINISHED`.
- An unconfirmed local move survives the reconnect. After `RESUME` it is
  re-applied and re-sent if it is still legal and it is the local player's
  turn; otherwise the server snapshot is accepted (the move was already
  applied or superseded).
- `RESUME` and `START` are acknowledged with `ACK`.

### UI and logging

- The UI uses raylib and raygui through the `raylib` Python package.
- Rendering is separated into a renderer, geometry/layout helpers, status line,
  lobby picker, forfeit prompt and end prompt.
- Client logging uses Python's standard `logging` module under the
  `hive_client` logger. Default output is `INFO` and above to stderr;
  `--log-level` selects `DEBUG`, `INFO`, `WARNING`, `ERROR` or `CRITICAL`.
- Logging occurs on message handling and state transitions, not on every
  render frame. `DEBUG` adds wire frames sent and received, moves, pings,
  acknowledgements, drags and drops.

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
| `uv_build`   | ~= 0.13  | Python package build backend           |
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
usage: hive_client [-h] [--host HOST] [--port PORT] [--nick NICK]
                   [--lobby LOBBY] [--log-level LEVEL]

--host HOST        server host (default: 127.0.0.1)
--port PORT        server port (default: 8080)
--nick NICK        player nick (default: $USER)
--lobby LOBBY      lobby name (default: choose from a list)
--log-level LEVEL  DEBUG, INFO, WARNING, ERROR or CRITICAL (default: INFO)
```

The Python client is built only when `BUILD_PYTHON` is enabled (`just
configure` enables it). Its environment variables are declared in `python.env` and
resolved relative to the build directory. The CMake build runs `uv sync
--no-editable` for the client project and generates a relocatable launcher at
the executable target location
(`build/bin/hive_client` for single-config generators or
`build/bin/<Config>/hive_client` for multi-config generators). The launcher
uses the build-local Python runtime and venv, so `uv` is not needed at runtime
and the client also runs outside a build container. The native extension is
written to `build/python/<Config>/hive_native`. The Python runtime is stored in
`build/python-runtime` and the Python environment in
`build/venvs/hive_client/.venv`.
