# KIV/UPS Programmer Documentation

Implementation of the board game Hive: a C++23 game engine and networked
server in `src/`, and a Python/raylib client in `apps/hive_client`.

## Repository layout

| Path | Contents |
| --- | --- |
| `src/hive` | Rule engine: board, pieces, moves, game state |
| `src/net` | POSIX TCP sockets, addresses, streams, iostream adapter |
| `src/proto` | Wire message types, serialization, deserialization |
| `src/server` | TCP server, connections, watchdog, lobbies, delivery |
| `src/cli` | Command-line option parser |
| `src/utils` | Header-only formatting, parsing, serde and range helpers |
| `apps/hive_server` | C++ server executable |
| `apps/hive_client` | Python GUI client and native engine bindings |
| `apps/sample_client`, `apps/sample_server` | Standalone network API examples |
| `test` | C++ unit tests, Python tests, shell end-to-end tests, fixtures, fuzz script |
| `cmake` | CMake target templates and compiler/linker configuration |
| `justfile` | Build, run, test, lint and format recipes |

## Game rules

Hive is a two-player abstract strategy game played with hexagonal tiles
representing various insects. There is no board: tiles are placed adjacent to
one another, forming a shared hive. The goal is to completely surround the
opponent's Queen Bee.

- Each player starts with one Queen Bee, two Ants, two Spiders, two Beetles and
  three Grasshoppers.
- On a turn, a player either places a new tile from their hand into the hive or
  moves a tile already in play.
- The Queen Bee must be placed within the player's first four turns.
- Queen Bees move one space at a time.
- Ants move anywhere around the hive.
- Spiders move around the hive, exactly three spaces.
- Beetles move one space at a time and can climb on top of other insects.
- Grasshoppers jump in a straight line to the first empty space.
- A tile may be moved only if it does not break the hive into separate pieces,
  it is the top-most insect at its tile, and it fits through the gaps between
  adjacent tiles. Beetles and Grasshoppers move over other insects.
- A player wins by surrounding the enemy Queen Bee with tiles of either colour.

Implemented piece set: Queen, Ant, Spider, Beetle and Grasshopper. Expansion
pieces are not implemented.

### Engine representation

- Tiles use axial hex coordinates `(p, q)`.
- A board cell holds a stack of pieces, stored bottom-to-top.
- `Game` tracks the current player, result, per-player turn counts and a
  `Board`.
- `Game::submit` validates and applies a move. `Game::pass_if_stuck` advances
  the turn when the next player has no legal move; this is applied identically
  by the server and both clients, so no `PASS` message exists on the wire.
- `GameResult` is `Ongoing`, `WhiteWins` or `BlackWins`.
- `Game::from_snapshot` reconstructs a game from stacks, current player,
  result and turn counts for reconnect handling.

## Server architecture

### Modules

| Module | Responsibility |
| --- | --- |
| `hive` | Piece types, board queries, move generation, move validation, win detection, snapshots |
| `net` | `Socket`, `TcpStream`, `TcpListener`, `SocketAddr`; non-blocking flags, timeouts, exact/all read/write, `TcpIostream` |
| `proto` | `Message` variant, message structs, keywords, reject/end/lobby enums, wire serde |
| `server` | `Server`, `SocketConnection`, `Connection`, `ConnectionRegistry`, `Lobby`, `LobbyManager`, `Session`, delivery and logging |
| `cli` | Short/long flags, long options, positional arguments |
| `apps/hive_server` | Argument parsing, address binding, `spdlog` setup, signal handling |

`server` publicly depends on `proto`, `net`, `utils` and `spdlog::spdlog`.
`proto` publicly depends on `hive` and `utils`. `hive` and `net` depend on
`utils`.

### Startup and connection lifecycle

1. `main` parses `--max-players`, `--max-lobbies` and an optional address.
   The default address is `[::]:8080`.
2. `net::TcpListener::bind` opens the listening socket. Failure terminates the
   process.
3. `Server::run` starts a watchdog thread and enters the accept loop.
4. Each accepted connection is moved into a new `std::jthread` worker.
5. `Server::handle_client` creates a `SocketConnection`, registers it with
   `ConnectionRegistry`, and reads frames until EOF.
6. On exit, `LobbyManager::handle_disconnect` is called, deliveries are sent,
   the connection is removed from the registry, and the worker exits.
7. `Server::~Server` closes all clients and joins worker threads.

### Message path

1. `SocketConnection::frames` splits the input stream on `\n` and enforces
   `MAX_MESSAGE_SIZE` per frame.
2. `serde::deserialize<proto::Message>` parses a complete frame.
3. `Server::dispatch` maps the message to a `LobbyManager` operation.
4. `LobbyManager` methods run under `LobbyManager::mutex_` and return a
   `Deliveries` vector containing recipient/message pairs.
5. `deliver` serializes each message, logs the frame, registers an ACK deadline
   when `proto::requires_ack` is true, and queues the frame in the recipient's
   `SocketConnection`.
6. `SocketConnection` has a writer thread that drains a bounded outbox and
   writes frames to the socket.

Only `LobbyManager` methods hold the lobby mutex. Transport I/O is performed
after the lock is released. A reconnecting connection that supersedes an older
one returns the older connection in `ReconnectOutcome::superseded`; the caller
closes it outside the lock.

### Concurrency

| Thread | Work |
| --- | --- |
| Main thread | `Server::run`, accept loop |
| Per connection | Frame reading, deserialization, dispatch, disconnect handling |
| Per connection writer | Drains the connection outbox and writes to the socket |
| Watchdog | One tick per second: PING, AFK detection, session expiry, worker reaping |

Shared state:

- `LobbyManager::mutex_` protects the lobby map and session membership.
- `ConnectionRegistry::mutex_` protects liveness timestamps, ACK deadlines,
  error history and the connection-to-session binding.
- `SocketConnection::outbox_mutex_` protects the output queue and its byte
  count. `outbox_cv_` wakes the writer thread.
- The outbox is limited to 1 MiB. A 5-second write timeout bounds blocked
  writes.
- Worker completion is reported through `std::atomic<bool>` and workers are
  joined by `reap_workers`.

### Lobby and session model

- `Lobby` has two seats (`MAX_PLAYERS = 2`), an optional active `hive::Game`,
  and a FIFO queue of additional sessions.
- `Session` stores nick, lobby name, optional connected client, disconnect
  timestamp, colour and rematch vote.
- `LobbyManager` owns all lobbies and the `ConnectionRegistry`.
- Player and lobby limits are configurable. Both default to `SIZE_MAX`
  (unbounded).
- Joining a full or in-progress lobby puts the session in that lobby's queue.
  Queue positions are 1-based and variable-width on the wire.
- `RECONNECT_GRACE` is 30 seconds. A disconnected session remains in its lobby
  until it reconnects or expires.
- `RECONNECT` reattaches a session by nick and lobby, including queued
  sessions. If the session was in an active game, the opponent receives
  `OPPONENT AWAY` on disconnect and `OPPONENT BACK` on reconnect.
- Expired waiting sessions are removed. Expired queued sessions are removed
  and later positions are renumbered. Expired in-game sessions forfeit, and
  the survivor receives `OVER DISCONNECT`.
- Rematch votes are stored per session. When all seated members vote, a new
  game starts in the same lobby. A lone survivor is returned to the waiting
  state and the first queued session is promoted.
- `LIST` returns open waiting lobbies. In-game and full lobbies are omitted.
  Results are sorted by lobby name.

### Liveness and errors

- The watchdog sends one `PING` after 10 seconds without input from a client.
- Every ACK-required message registers a 5-second deadline.
- Missing an ACK marks the client AFK and closes its connection. The session
  remains reconnectable for the grace period.
- Malformed frames, oversized lines and semantic violations receive `REJECT`.
  Malformed-frame timestamps are kept in a 10-second window. More than five
  errors in that window closes the connection.
- Accepted messages reset the idle timer and pending ping state.
- Server logs use `spdlog` with the pattern
  `[YYYY-MM-DD HH:MM:SS.mmm] [LEVEL] message`. The level is set to `debug` in
  `apps/hive_server/src/main.cpp`.

## Client architecture

### Modules

| Package | Responsibility |
| --- | --- |
| `hive_client.domain` | Python value types: pieces, players, coordinates, moves, game results, name validation |
| `hive_client.wire` | Message dataclasses, pure codec, buffered TCP transport |
| `hive_client.app` | Network session, controller, optimistic move sync, session state, view model |
| `hive_client.ui` | raylib render loop, input, renderer, layout, lobby picker, prompts, status line |
| `hive_client.logging` | Standard-library logging to stderr |
| `hive_client.cli` | Argument parsing, logging setup, application startup |
| `hive_client.native` | nanobind extension `hive_native` exposing the C++ rule engine |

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

The full grammar is in [`src/hive/PROTOCOL.md`](../src/hive/PROTOCOL.md).
`src/proto/include/proto/message.hpp` is the C++ definition and
`apps/hive_client/src/hive_client/wire` mirrors it in Python.

### Transport and framing

- TCP, one ASCII message per line, terminated by `\n`.
- Every message begins with the magic `HIVE` and a space.
- `MAX_MESSAGE_SIZE` is 16384 bytes for one frame, excluding the trailing
  newline. A longer frame is rejected; a frame of exactly the limit is
  accepted.
- Empty lines are ignored.
- Names are length-prefixed with two decimal digits. Nick length is 3-16,
  lobby name length is 3-32, and names consist of printable ASCII with no
  leading or trailing space; interior spaces are allowed.
- Positions use two decimal integers `p` and `q` separated by a space.
  Coordinates cover the int32 range and are variable-width.
- Counts in lobby lists, resume stacks, stack contents, lobby occupants and
  queue positions use variable-width unsigned decimals.

### Grammar excerpt

```lpeg
digit     ::= [0-9]
sep       ::= " "
name_char ::= [\x20-\x7E]
edge_char ::= [\x21-\x7E]
magic     ::= "HIVE" sep
nick_len  ::= digit digit -- 03-16
lobby_len ::= digit digit -- 03-32
uint      ::= digit+    -- variable-width unsigned: turns, counts, positions
queue_pos ::= uint      -- 1-based
nick      ::= SEQUENCE { nick_len, edge_char, name_char+, edge_char }
lobby     ::= SEQUENCE { lobby_len, edge_char, name_char+, edge_char }
coord     ::= SEQUENCE { ["-"], digit+ } -- int32 range, variable width
pos       ::= SEQUENCE { coord, sep, coord }
piece     ::= "Q" / "S" / "B" / "G" / "A"
color     ::= "W" / "B"
```

### Messages

| Message | Direction | Payload |
| --- | --- | --- |
| `LOGIN` | client to server | nick, lobby |
| `RECONNECT` | client to server | nick, lobby |
| `PLACE` | client to server | position, piece |
| `MOVE` | client to server | from position, to position, piece |
| `REMATCH` | client to server | none |
| `LEAVE` | client to server | none |
| `FORFEIT` | client to server | none |
| `LIST` | client to server | none |
| `ACK` | both | none |
| `PING` | server to client | none |
| `REJECT` | server to client | `BAD_SYNTAX`, `NOT_YOUR_TURN`, `ILLEGAL_MOVE` or `BAD_STATE` |
| `START` | server to client | colour, opponent nick |
| `OVER` | server to client | winning colour, `SURROUND`, `FORFEIT` or `DISCONNECT` |
| `RESUME` | server to client | colour, opponent, current player, result, turn counts, stacks (bottom-to-top) |
| `LOBBY` | server to client | `WAITING`, `QUEUED <position>`, `PROMOTED` or `REMATCH_WAIT` |
| `OPPONENT` | server to client | `AWAY` or `BACK` |
| `LOBBIES` | server to client | count, then lobby name and occupant count per entry |

Messages requiring an ACK: `PLACE`, `MOVE`, `PING`, `START`, `OVER` and
`RESUME`. The server registers a 5-second ACK deadline for each.

### Game flow

- A valid `PLACE` or `MOVE` is answered with `ACK` to the sender and relayed
  to the opponent as an echo.
- Messages with no other reply are answered with `ACK`, for example `LEAVE`.
  Login replies (`LOBBY`, `START`) are not acked. `REJECT` is sent only to the
  offending client.
- `START` is sent to each player with their own colour and the opponent's
  nick. White always moves first.
- `START`, `RESUME`, relayed moves, `OVER` and `PING` must be answered with
  `ACK` within 5 seconds.
- `OVER` carries the winning colour and end reason. `SURROUND` is a queen
  surround. `FORFEIT` is a voluntary forfeit with both players present.
  `DISCONNECT` means the opponent left or their reconnect grace expired.
- A voluntary `FORFEIT` is valid only in an active game. Both players stay in
  the lobby and receive `OVER FORFEIT`; both may vote `REMATCH`.
- Joining a full or in-progress lobby queues the player. Each queued player
  receives `LOBBY QUEUED` with a 1-based position. When a seat opens, the first
  queued player receives `LOBBY PROMOTED` followed by `START`; remaining queued
  players receive updated positions. Leaving or expiring out of the queue also
  renumbers the players behind.
- When an opponent disconnects for good or leaves an active game, the survivor
  receives `OVER DISCONNECT` and stays on the end-game screen. A survivor's
  `REMATCH` moves them to the waiting state and reopens the lobby, promoting
  the first queued player if present.
- A session is identified by its nick, not by the TCP connection. The server
  keeps a disconnected session for 30 seconds. `RECONNECT` with the same nick
  and lobby resumes it and replies with `LOBBY` (waiting or queued) or `RESUME`
  (game started). After the grace period the player leaves or forfeits.
- During an active game held for a disconnected player, the opponent receives
  `OPPONENT AWAY`. On reconnect, the opponent receives `OPPONENT BACK` before
  the game continues.
- `LIST` may be sent before or after `LOGIN`, while waiting, queued, in game,
  and after a game ends. The reply is always `LOBBIES`.

### Errors and limits

- Unknown or malformed commands produce `REJECT BAD_SYNTAX`.
- Moves outside an active game produce `REJECT BAD_STATE`.
- Moving on the wrong turn produces `REJECT NOT_YOUR_TURN`.
- Illegal placements or movements produce `REJECT ILLEGAL_MOVE`.
- Messages valid only for one direction are rejected by the server dispatcher
  with `REJECT BAD_STATE`.
- More than five malformed frames within 10 seconds closes the connection.
- A client that does not ACK within 5 seconds is marked AFK and disconnected.
- The client closes the transport and enters `ERROR` on a malformed frame, a
  message that is invalid in the current session state, or a native-engine
  conversion error. If it has a joined session, it attempts to send `LEAVE`
  before closing.

## External dependencies

### C++

| Dependency | Version | Use |
| --- | --- | --- |
| C++ standard library | C++23 | All modules |
| POSIX sockets | system | `net` |
| [spdlog](https://github.com/gabime/spdlog) | v1.17.0, FetchContent | Server logging |
| [GoogleTest](https://github.com/google/googletest) | v1.18.0, FetchContent | C++ unit tests |
| [nanobind](https://github.com/wjakob/nanobind) | v3.1.0, FetchContent | `hive_native` Python extension |

### Python

| Dependency | Version | Use |
| --- | --- | --- |
| Python | >= 3.12 | Client, tests and tooling |
| `raylib` | ~= 6.2 | raylib and raygui bindings for the GUI |
| `uv_build` | ~= 0.13 | Python package build backend |
| `pytest` | ~= 9.1 | Python tests |
| `ruff` | ~= 0.17 | Python formatting and linting |
| `ty` | ~= 0.0 | Python type checking |
| `hypothesis` | ~= 6.120 | Property-based tests |

### Build and test tools

| Tool | Use |
| --- | --- |
| CMake 3.31+ | Configure and build |
| C++23 compiler (GCC or Clang) | C++ compilation |
| Ninja Multi-Config | Default CMake generator used by `just` |
| Make or another CMake generator | Alternative build driver |
| `just` | Command runner; optional |
| `uv` | Python environment and dependency management; required by the CMake Python targets |
| Git | FetchContent dependency retrieval |
| `clang-format` | C++ formatting |
| `clang-tidy` | C++ static analysis |
| `gersemi` | CMake formatting |
| `nc` | End-to-end and fuzz scripts |
| `python3` | End-to-end limit test |

CMake options: `SANITIZERS` (default `ON`), `WERROR` (`OFF`), `THIN_ARCHIVE`
(`ON`), `USE_IPO` (`OFF`), `USE_CCACHE` (`ON`), `USE_PCH` (`ON`) and
`BUILD_TESTS` (`ON`).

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
cmake -B build [-G "Ninja Multi-Config"]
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

The CMake build runs `uv sync` for the client project and generates a launcher
at `build/bin/<Config>/hive_client`. The native extension is written to
`build/python/<Config>/hive_native`. The Python environment is stored in
`build/venvs/hive_client/.venv`.

## Tests

| Path | Contents |
| --- | --- |
| `test/unit/hive` | Board and game rule tests |
| `test/unit/net` | Address and stream tests |
| `test/unit/proto` | Message round-trip, wire corpus, malformed input |
| `test/unit/server` | Connection registry, delivery, lobby manager, socket connection |
| `test/unit/cli`, `test/unit/utils` | Parser and serde tests |
| `test/python/hive_client` | Codec, transport, controller, network session, UI geometry/text |
| `test/e2e` | Scripted two-client game and configurable-limit checks |
| `test/fuzz/fuzz_server.sh` | Manual staged socket fuzzing; checks that the server stays alive |
| `test/fixtures` | Shared wire, malformed and scripted-move data |

CTest labels: `gtest`, `python`, `e2e`. End-to-end tests require `nc`; the
limit test requires `python3`. The fuzz script is run manually and is not
registered with CTest.
