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

```lpeg
digit     ::= [0-9]
-- Printable ASCII; interior names may contain a space.
name_char ::= [\x20-\x7E]
-- Printable ASCII excluding space for the first and last character.
edge_char ::= [\x21-\x7E]
sep       ::= " "

magic     ::= "HIVE" sep

nick_len  ::= digit digit -- 03-16
lobby_len ::= digit digit -- 03-32
uint      ::= digit+      -- variable-width unsigned: turns, counts, positions
queue_pos ::= uint        -- 1-based
nick      ::= SEQUENCE { nick_len, edge_char, name_char+, edge_char }
lobby     ::= SEQUENCE { lobby_len, edge_char, name_char+, edge_char }

coord     ::= SEQUENCE { ["-"], digit+ }   -- int32 range, variable width
-- tile position (p, q)
pos ::= SEQUENCE {
    coord,
    sep,
    coord
}
-- lobby entry: name + occupant count
lobby_entry ::= SEQUENCE {
    lobby,
    sep,
    uint
}
piece ::= "Q" -- queen
        / "S" -- spider
        / "B" -- beetle
        / "G" -- grasshopper
        / "A" -- ant
color ::= "W" / "B" -- white / black
rej_code ::= "BAD_SYNTAX"    -- malformed message, including invalid names
           / "NOT_YOUR_TURN" -- not your turn
           / "ILLEGAL_MOVE"  -- illegal place/move per rules
           / "BAD_STATE"     -- message illegal in this state
end_reason ::= "SURROUND"   -- queen surrounded
             / "FORFEIT"    -- voluntary forfeit, both players present
             / "DISCONNECT" -- opponent left / reconnect grace expired
result ::= "ONGOING" -- game still running
         / "WHITE"   -- white wins
         / "BLACK"   -- black wins
lobby_state ::= "WAITING"       -- host waiting for guest
              / "QUEUED"        -- queued, must carry `queue_pos`
              / "PROMOTED"      -- promoted queue -> active seat
              / "REMATCH_WAIT"  -- REMATCH vote recorded, wait opp.
opponent_state ::= "AWAY"       -- opponent disconnected or idle
                 / "BACK"       -- opponent reconnected

-- create/join lobby
login ::= SEQUENCE {
    "LOGIN",
    sep,
    nick,
    sep,
    lobby
}
-- resume a session whose TCP connection was lost
reconnect ::= SEQUENCE {
    "RECONNECT",
    sep,
    nick,
    sep,
    lobby
}
-- place at (p,q)
place ::= SEQUENCE {
    "PLACE",
    sep,
    pos,
    sep,
    piece
}
-- move (fp,fq)->(tp,tq); piece disambiguates stacks
move ::= SEQUENCE {
    "MOVE",
    sep,
    pos,
    sep,
    pos,
    sep,
    piece
}
rematch ::= "REMATCH"  -- vote play-again
leave ::= "LEAVE"      -- leave lobby / cancel wait
forfeit ::= "FORFEIT"  -- voluntary in-game forfeit
list_req ::= "LIST"    -- lobby-listing request

ack ::= "ACK"   -- generic accept
ping ::= "PING" -- server heartbeat; client must answer with ACK
-- reject, sender only
reject ::= SEQUENCE {
    "REJECT",
    sep,
    rej_code
}
-- game start: your color + opp nick
start ::= SEQUENCE {
    "START",
    sep,
    color,
    sep,
    nick
}
-- game end, expect REMATCH/LEAVE
over ::= SEQUENCE {
    "OVER",
    sep,
    color,
    sep,
    end_reason
}
-- full game state sent after RECONNECT; stacks are bottom-to-top
resume ::= SEQUENCE {
    "RESUME",
    sep,
    color,              -- reconnecting player's colour
    sep,
    nick,               -- opponent
    sep,
    color,              -- player to move
    sep,
    result,
    sep,
    uint,               -- turns taken by white
    sep,
    uint,               -- turns taken by black
    sep,
    uint,               -- number of stacks
    ( sep, pos, sep, uint, ( sep, piece, sep, color )* )*
}
-- status: QUEUED must carry a position; other states must not.
lobby_status ::= SEQUENCE {
    "LOBBY",
    sep,
    (
        "QUEUED", sep, queue_pos
      / "WAITING"
      / "PROMOTED"
      / "REMATCH_WAIT"
    )
}
-- opponent availability during an active game
opponent ::= SEQUENCE {
    "OPPONENT",
    sep,
    opponent_state
}
-- entries: lobby-name + nplayers each;
-- outer count = number of entries;
list_resp ::= SEQUENCE {
    "LOBBIES",
    sep,
    uint,
    ( sep, lobby_entry ) *
}

command ::= alternative {
  login, reconnect, place, move, rematch, leave, forfeit, list_req,
  ack, ping, reject, start, over, resume, lobby_status, opponent, list_resp
}

message ::= SEQUENCE { magic, command, "\n" }
```

`MAX_MESSAGE_SIZE` is 16384 bytes (16 KiB). The limit applies to one complete
message frame, excluding the trailing newline. A longer frame is rejected as a
bad frame. A message of exactly the limit is accepted.

### Game flow

#### Join or queue

`LOGIN` creates a new lobby, joins an open one, or queues the player when the
lobby is full or a game is in progress. Each queued player receives
`LOBBY QUEUED` with a 1-based, variable-width position bounded only by the
number of connected players. Leaving or expiring from the queue, or a player
ahead being promoted, renumbers the players behind. When a seat opens, the first
queued player receives `LOBBY PROMOTED` followed by `START`, while the others
receive updated `LOBBY QUEUED` positions.

#### Start and play

`START` is sent to both players with their own colour and the opponent's nick;
White always moves first. A valid `PLACE` or `MOVE` is answered with `ACK` to
the sender and relayed to the opponent as an echo. Messages with no other reply
are answered with `ACK` (e.g. `LEAVE`); login replies (`LOBBY`, `START`) are not
acked, and `REJECT` is sent only to the offending client. The server sends
`PING` after 10 seconds without receiving a message from a client. `START`,
`RESUME`, relayed moves, `OVER`, and `PING` must be answered with `ACK` within
5 seconds; a missed deadline marks the client AFK and closes its connection.

#### End and rematch

`OVER` carries the winning colour and an end reason: `SURROUND` (queen
surrounded), `FORFEIT` (voluntary, with both players present), or `DISCONNECT`
(opponent left or reconnect grace expired). A voluntary `FORFEIT` is valid only
in an active game; both players stay in the lobby and receive `OVER FORFEIT`,
and both may vote `REMATCH`. When an opponent disconnects for good or leaves an
active game, the survivor receives `OVER DISCONNECT` and stays on the end-game
screen; the survivor's `REMATCH` moves them to the waiting state and reopens
the lobby, promoting the first queued player if there is one.

#### Reconnect

A session is identified by its nick, not by the TCP connection. When the
connection closes, the server keeps the session for a 30-second grace period;
`RECONNECT` with the same nick and lobby within that window resumes it and
replies with `LOBBY` (still waiting) or `RESUME` (game started), and the client
must answer `RESUME` with `ACK`, like `START`. While an active game is held for
a disconnected player, the opponent receives `OPPONENT AWAY`; if the player
reconnects within the grace period, the opponent receives `OPPONENT BACK`
before the game continues. These notifications require no ACK. After the grace
period expires, the player leaves or forfeits as usual.

#### Lobby listing

`LIST` may be sent before or after `LOGIN`, while waiting, queued, in game, or
after a game ends, and always replies with `LOBBIES`.

### Session state machine

The first diagram is the normal client journey. The second adds rejection,
timeout, reconnect, and expiry paths. Transitions show the client action and
the server's reply; `←` marks a message sent by the server. Both diagrams follow
one session, so opponent-driven transitions are labelled accordingly. `LIST`
may be sent in any connected state, always replies with `LOBBIES`, and never
changes state.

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
