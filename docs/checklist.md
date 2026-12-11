# KIV/UPS — Requirements Checklist

Source: `docs/PozadavkyUPS.pdf`.

Colour legend from the assignment: **red** = failing this returns the work,
**orange** = mandatory but may not fail immediately, **blue** = the
"won't be returned" items.

Status: `[x]` done, `[/]` partial, `[ ]` missing.

## Protocol (uncoloured, mandatory)

- [x] **Text protocol over TCP** — line-based ASCII, `HIVE` magic, newline framing. See `src/hive/PROTOCOL.md`.
- [x] **No encryption** — plain TCP, `src/net/`.
- [x] **Idle means no traffic (except periodic ping)** — server sends `PING` after 10 s idle. See `PROTOCOL.md`.
- [x] **Every request gets a reply** — `ACK`/`REJECT`/`LOBBY`/`START`/`LOBBIES`.
- [x] **Transparent/defensive framing** — max 16 KiB frame, too-long/empty/ malformed handling. See `src/proto/include/proto/message.hpp`.
- [x] **Different protocol from other students in the same exercise** — cannot be verified from the repository; confirm with the instructor.

## Applications

- [x] **RED — built by a standard build tool** — CMake; `just` is only a wrapper, the Python client is driven by CMake/uv.
- [x] **RED — no networking or serialization libraries** — server uses BSD sockets, client uses Python `socket`; the wire codec is hand-written.
- [x] **ORANGE — modular structure** — `src/{hive,net,proto,server,utils}` and client `{app,domain,ui,wire}`.
- [x] **ORANGE — reasonably commented** — header comments and client docstrings; sparse in places.
- [x] **RED — stable, exceptions handled, no obvious deadlocks** — sanitizers enabled by default, `jthread` workers, mutex-guarded lobby, top-level `try/catch`. Static evidence only; no soak/valgrind run.
- [x] **RED — player count limited only by game rules / playable by 2** — Hive is exactly two players (`Lobby::MAX_PLAYERS`).
- [/] **ORANGE — lobby with rooms, choose room, join under limit, otherwise queue** — listings, picker, join and full/limit rejection exist; the queue is explicitly deferred (`lobby_manager.cpp`, "Future queue").
- [/] **RED — recovery after client crash / short and long network outage** — 30 s session grace, automatic reconnect with backoff, `RESUME` restores the board, survivor gets `OVER DISCONNECT`, long-term failure shows an error and returns to the lobby. Missing: the opponent is not told about the short-term outage.
- [x] **ORANGE — players return to lobby after game** — end prompt leads to `LEAVE`/`REMATCH`; the survivor re-enters the waiting lobby.
- [x] **RED — both apps run without restart across games** — rematch and leave/rejoin paths exist.
- [/] **RED — both apps handle invalid network messages and disconnect** — the server validates syntax, semantics and state, counts errors and disconnects. The client rejects malformed frames but does not validate server messages against the current state, and native-engine errors are not caught.
- [/] **BLUE — invalid-message counter, disconnect after ~3** — server disconnects after 5 errors; the client has no counter.
- [x] **BLUE — server has logging** — spdlog with connection/game/error events.
- [ ] **BLUE — client has logging** — no logging anywhere in `apps/hive_client`.

## Server

- [x] **RED — serves several rooms in parallel without interference** — per-client worker threads and per-lobby game state.
- [x] **BLUE — room limit configurable at startup/config** — `--max-lobbies N`, defaults to `proto::MAX_LOBBY_COUNT` (99).
- [x] **BLUE — total player limit configurable** — `--max-players N`, unlimited by default.
- [x] **ORANGE — IP and port configurable, not hardcoded** — single `[address]` argument, e.g. `127.0.0.1:10000`.

## Client

- [x] **RED — graphical UI (not console)** — raylib/raygui window.
- [x] **ORANGE — enter address (IP/hostname) and port** — CLI `--host` and `--port`; not exposed in the GUI itself.
- [/] **ORANGE — UI independent of server response** — render loop polls without blocking, but the initial connect can block up to 5 s and each reconnect attempt up to 1 s.
- [x] **RED — player identified by nick** — carried through `LOGIN`/`RECONNECT`.
- [x] **RED — all user inputs validated, including moves** — nick/lobby validation, integer port parsing, native engine rejects illegal moves with optimistic rollback.
- [/] **ORANGE — client always shows current state** — board, opponent nick, turn, timers and result are shown; "player unavailable" is not.
- [x] **ORANGE — visibly informs about server unavailability** — status line and "Connection lost" end screen.
- [ ] **ORANGE — visibly informs about opponent unavailability in game** — neither the server nor the UI reports it.

## Documentation

- [x] **ORANGE — short game description** — `README.md`.
- [x] **ORANGE — protocol description** — `src/hive/PROTOCOL.md` and `docs/state-diagram.svg`.
- [/] **ORANGE — protocol input constraints/validation** — lengths and frame limit documented; coordinate/stack/count limits partly only in code.
- [ ] **ORANGE — implementation documentation** — no module decomposition, layering, library/version list, or parallelization description.
- [x] **ORANGE — build/run requirements and build steps** — `README.md` and `pyproject.toml`.
- [ ] **ORANGE — conclusion / evaluation of results** — missing.

## Final submission logistics

- [ ] Build verified on both required platforms (Linux server, Linux/Windows clients)
- [ ] Full clean game demo, outage simulation, invalid-data simulation
- [ ] Resource-usage check
- [ ] Demo in lab UC-326

## Gap summary

1. **Client logging** (blue) — nothing implemented.
2. **Opponent-outage visibility** (orange, part of red recovery) — server should notify the opponent on short-term disconnect/reconnect and the client should display it.
3. **Configurable room limit and total player limit** (blue).
4. **Lobby queue** (orange, part of lobby requirement).
5. **Programmer documentation and conclusion** (orange).
6. **Client-side invalid-message handling** — state validation, error counter, guarded native-engine calls.
7. **Windows client verification** — verify raylib client on Windows.
