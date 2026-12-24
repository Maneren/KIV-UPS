# KIV/UPS Programmer Documentation

This project implements the [Hive board game](<https://en.wikipedia.org/wiki/Hive_(game)>)
over network. The game engine and server are written in C++ 23 and the client is in Python
with the raylib graphics library.

## Repository layout

| Path                                 | Contents                             |
| ------------------------------------ | ------------------------------------ |
| `src/hive`                           | game rules and engine                |
| `src/net`                            | TCP sockets and streams              |
| `src/proto`                          | message types and serialization      |
| `src/server`                         | server, connections, and lobbies     |
| `src/utils`                          | small helpers                        |
| `apps/hive_server`                   | server executable                    |
| `apps/hive_client`                   | Python GUI client                    |
| `apps/{sample_client,sample_server}` | bonus exercises                      |
| `test`                               | C++/Python unit and end-to-end tests |
| `cmake`                              | CMake helpers                        |
| `justfile`                           | build and test recipes               |
| `docs`                               | documentation and diagrams           |

## Engine Representation

- Tiles use [axial hex coordinates](https://www.redblobgames.com/grids/hexagons/#coordinates-axial)
  `(p, q)`.
- `Board` is a sparse map of coordinates to stacks of pieces, stored from bottom to top.
- `Game` stores the current player, `GameResult` (`Ongoing`, `WhiteWins`, or
  `BlackWins`), turn counts and the board. `Game::submit` validates and applies moves.
- `Game::from_snapshot` rebuilds a game for reconnect (`RESUME`), and
  `Game::clone` is used for rollback.

## Server architecture

![Hive Server Dependencies](assets/hive_server.dependencies.svg)

`main` parses the command line, binds the socket and starts `Server::run`.
It starts the watchdog and accepts connections. Each client gets two threads:
a reader for its incoming frames and a writer for its outgoing messages. When
the connection ends, the session is detached and cleaned up through
`LobbyManager::handle_disconnect`.

Incoming data is split on `\n` into frames and parsed with
`serde::deserialize<proto::Message>`. `Server::dispatch` handles the message and
returns a list of `Responses` (`Deliveries`), and lastly `server::deliver` logs
it, sets an ACK deadline when `proto::requires_ack` is true, and adds it to the
recipient's outbox. The connection's writer thread drains the outbox independently
of others, so a slow client does not block other players.

| Thread                | Work                                                   |
| --------------------- | ------------------------------------------------------ |
| Main thread           | `Server::run`, accept loop                             |
| Per connection reader | reads frames, parses, and dispatches messages          |
| Per connection writer | sends frames from the outbox                           |
| Watchdog              | once per second: PING, ACK timeouts and session expiry |

The watchdog sends `PING` after 10 seconds without input from a client – any
accepted message resets this timer. Messages that need an ACK have a five-second
deadline; missing it marks the client AFK and closes the connection, but the
session can be resumed within the grace period. Bad frames or commands get
`REJECT`; more than five malformed frames in 10 seconds closes the connection.

## Client architecture

The client starts in `cli.main`, creates `NetworkGame` and runs `ui.app.run`.
Every frame calls `network.poll()`, which reads available messages without
blocking the render loop. Input is checked by `GameController` using the native
engine, then `MoveSync` applies the move locally and sends `PLACE` or `MOVE`;
it rolls back on `REJECT`. `ACK` confirms a local move, opponent moves are
applied as they arrive, and `OVER` sets the result and shows the rematch/leave
screen.

`ConnectionState` has the states `CONNECTING`, `CHOOSING`, `LOBBY`, `PLAYING`,
`FINISHED`, `RECONNECTING` and `ERROR`. `NetworkGame.view()` creates a
`ClientView` once per frame with the current session and game data for the UI.

If the connection fails, the client enters `RECONNECTING` and retries
`RECONNECT` for the same lobby with a short backoff, giving up after about 22
seconds. Connect attempts are non-blocking, so the render loop stays
interactive throughout. `RESUME` restores the board, turn, and result; an
unconfirmed local move is resent if it is still legal, otherwise the server
snapshot is used. Moves made while reconnecting are applied optimistically and
held until `RESUME`, so the player can keep playing through a short outage.
`START` and `RESUME` are answered with `ACK`.

## Protocol

Grammar: [`assets/protocol.lpeg`](assets/protocol.lpeg).

`MAX_MESSAGE_SIZE` is 16384 bytes (16 KiB) per frame, not counting the final
newline. Longer frames are rejected; a frame exactly at the limit is accepted.
Nicks and lobby names share one limit: 3 to 32 printable ASCII characters, with
no leading or trailing space and interior spaces allowed.

### Game flow

- `LOGIN` creates or joins a lobby. If it is full or already has a game, the
  player is queued and gets `LOBBY QUEUED <position>` with a one-based position.
  Every `LOBBY` frame carries a position; non-queued states use `0`. When a seat
  opens, the first queued player gets `LOBBY PROMOTED 0` and then `START`; others
  get new queue positions. Leaving or expiry also renumbers the queue.
- `START` sends each player their colour and opponent nick; White starts. A
  valid `PLACE` or `MOVE` gets `ACK` and is echoed to the opponent. Messages
  without another reply get `ACK`, login replies are not acked, and `REJECT`
  goes only to the sender.
- The server sends `PING` after 10 seconds without a message from a client.
  `START`, `RESUME`, relayed moves, `OVER` and `PING` need an `ACK` within five
  seconds or the connection is closed and the session held for reconnect.
- `OVER` gives the winner and reason: `SURROUND`, `FORFEIT` or `DISCONNECT`.
  `FORFEIT` only works in an active game; both stay in the lobby and can vote
  `REMATCH`. If the opponent leaves or disconnects for good, the survivor gets
  `OVER DISCONNECT`; their `REMATCH` reopens the lobby and promotes the queue.
- A session belongs to a nick, not the TCP connection, and is kept for 30
  seconds after disconnect. `RECONNECT` with the same nick and lobby returns
  `LOBBY` or `RESUME` (which must be acknowledged). During an active game the opponent
  gets `OPPONENT AWAY` and `OPPONENT BACK`; these need no ACK. If the grace
  period expires, the player leaves or forfeits.
- `LIST` can be sent in any state and always returns `LOBBIES`.

### Session state machine

The first diagram is the basic flow, the second adds errors, timeouts, and
reconnects. Arrows show client actions and server replies (`←` comes from the
server). `LIST` works in any state and does not change it.

#### Happy path

![Hive session state machine — happy path](assets/hive_session_happy_path.svg)

Source: [`assets/hive_session_happy_path.mmd`](assets/hive_session_happy_path.mmd).

#### Error handling and recovery

![Hive session state machine — error handling and recovery](assets/hive_session_error_handling.svg)

Source: [`assets/hive_session_error_handling.mmd`](assets/hive_session_error_handling.mmd).

## External dependencies

### C++

| Dependency                                         | Version | Use                            |
| -------------------------------------------------- | ------- | ------------------------------ |
| C++ standard library                               | C++23   | All modules                    |
| POSIX sockets                                      | system  | `net`                          |
| [spdlog](https://github.com/gabime/spdlog)         | v1.17.0 | Server logging (std::format)   |
| [CLI11](https://github.com/CLIUtils/CLI11)         | v2.7.2  | Command-line parsing           |
| [GoogleTest](https://github.com/google/googletest) | v1.18.0 | C++ unit tests                 |
| [nanobind](https://github.com/wjakob/nanobind)     | v3.1.0  | `hive_native` Python extension |

### Python

| Dependency   | Version  | Use                                    |
| ------------ | -------- | -------------------------------------- |
| Python       | >= 3.12  | Client, tests, and tooling             |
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

The default address is `[::]:8080`; player and lobby limits are unlimited unless
set with `--max-players` or `--max-lobbies`.

### Client

```text
Usage: hive_client [--host HOST] [--port PORT] [--nick NICK] [--lobby LOBBY] [--log-level LEVEL]
```

Default host is `127.0.0.1`, port `8080`, nick `$USER`, log level `INFO`.
Without `--lobby` the lobby picker opens. See the [root README](../README.md)
and [client README](../apps/hive_client/README.md) for more details.
