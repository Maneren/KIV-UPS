# KIV/UPS — Requirements Checklist

Source: `docs/PozadavkyUPS.pdf`.

Colour legend from the assignment: **red** = failing this returns the work,
**orange** = mandatory but may not fail immediately, **blue** = the
"won't be returned" items.

Status: `[x]` done, `[/]` partial, `[ ]` missing.

## Protocol (uncoloured, mandatory)

- [x] **Text protocol over TCP** — line-based ASCII, `HIVE` magic, newline framing. See `docs/documentation.md#protocol`.
- [x] **No encryption** — plain TCP, `src/net/`.
- [x] **Idle means no traffic (except periodic ping)** — server sends `PING` after 10 s idle. See `docs/documentation.md#game-flow`.
- [x] **Every request gets a reply** — `ACK`/`REJECT`/`LOBBY`/`START`/`LOBBIES`.
- [x] **Transparent/defensive framing** — max 16 KiB frame, too-long/empty/ malformed handling. See `src/proto/include/proto/message.hpp`.
- [x] **Different protocol from other students in the same exercise** — cannot be verified from the repository; confirm with the instructor.

## Applications

- [x] **RED — built by a standard build tool** — CMake; `just` is only a wrapper, the Python client is driven by CMake.
- [x] **RED — no networking or serialization libraries** — server uses BSD sockets, client uses Python `socket`; the wire codec is hand-written.
- [x] **ORANGE — modular structure** — `src/{hive,net,proto,server,utils}` and client `{app,domain,ui,wire}`.
- [x] **ORANGE — reasonably commented** — header comments and client docstrings; sparse in places.
- [x] **RED — stable, exceptions handled, no obvious deadlocks** — sanitizers enabled by default, `jthread` workers, mutex-guarded lobby, top-level `try/catch`. Static evidence only; no soak/valgrind run.
- [x] **RED — player count limited only by game rules / playable by 2** — Hive is exactly two players (`Lobby::MAX_PLAYERS`).
- [x] **ORANGE — lobby with rooms, choose room, join under limit, otherwise queue** — listings, picker, join under the configured limit, and a FIFO queue for full or in-progress lobbies (`LOBBY QUEUED`/`PROMOTED`).
- [x] **RED — recovery after client crash / short and long network outage** — 30 s session grace, automatic reconnect with backoff, `RESUME` restores the board, survivor gets `OVER DISCONNECT`, long-term failure shows an error and returns to the lobby. The opponent receives `OPPONENT AWAY`/`BACK` during the grace period.
- [x] **ORANGE — players return to lobby after game** — end prompt leads to `LEAVE`/`REMATCH`; the survivor re-enters the waiting lobby.
- [x] **RED — both apps run without restart across games** — rematch and leave/rejoin paths exist.
- [x] **RED — both apps handle invalid network messages and disconnect** — the server validates syntax, semantics and state, counts errors and disconnects. The client validates server messages against the session state, guards native-engine calls, and disconnects on malformed or out-of-state messages.
- [x] **BLUE — invalid-message counter, disconnect after ~3** — the server disconnects after 5 errors; the client aborts the connection on the first invalid message, which is stricter than the threshold.
- [x] **BLUE — server has logging** — spdlog with connection/game/error events.
- [x] **BLUE — client has logging** — stdlib logging to stderr, configurable with `--log-level`; state transitions and errors are logged once per event, not per frame.

## Server

- [x] **RED — serves several rooms in parallel without interference** — per-client worker threads and per-lobby game state.
- [x] **BLUE — room limit configurable at startup/config** — `--max-lobbies N`, unlimited by default.
- [x] **BLUE — total player limit configurable** — `--max-players N`, unlimited by default.
- [x] **ORANGE — IP and port configurable, not hardcoded** — single `[address]` argument, e.g. `127.0.0.1:10000`.

## Client

- [x] **RED — graphical UI (not console)** — raylib/raygui window.
- [x] **ORANGE — enter address (IP/hostname) and port** — CLI `--host` and `--port`; not exposed in the GUI itself.
- [/] **ORANGE — UI independent of server response** — render loop polls without blocking, but the initial connect can block up to 5 s and each reconnect attempt up to 1 s.
- [x] **RED — player identified by nick** — carried through `LOGIN`/`RECONNECT`.
- [x] **RED — all user inputs validated, including moves** — nick/lobby validation, integer port parsing, native engine rejects illegal moves with optimistic rollback.
- [x] **ORANGE — client always shows current state** — board, opponent nick, turn, timers, result and opponent availability are shown.
- [x] **ORANGE — visibly informs about server unavailability** — status line and "Connection lost" end screen.
- [x] **ORANGE — visibly informs about opponent unavailability in game** — `OPPONENT AWAY`/`BACK` notifications and an "opponent unavailable" status line.

## Documentation

- [x] **ORANGE — short game description** — `README.md`.
- [x] **ORANGE — protocol description** — `docs/documentation.md#protocol` and `docs/assets/hive_session_*.svg`.
- [x] **ORANGE — protocol input constraints/validation** - documented in `docs/documentation.md#protocol`.
- [x] **ORANGE — implementation documentation** — `docs/documentation.md` covers rules, module decomposition, layering, dependencies, build tools and parallelization.
- [x] **ORANGE — build/run requirements and build steps** — `README.md` and `pyproject.toml`.
- [ ] **ORANGE — conclusion / evaluation of results** — missing.

## Final submission logistics

- [ ] Build verified on both required platforms (Linux server, Linux/Windows clients)
- [ ] Full clean game demo, outage simulation, invalid-data simulation
- [ ] Resource-usage check
- [ ] Demo in lab UC-326

## Gap summary

1. **Configurable room limit and total player limit** (blue).
2. **Programmer documentation and conclusion** (orange).
3. **Windows client verification** — verify raylib client on Windows.
