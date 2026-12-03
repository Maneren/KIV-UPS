# Hive client (Python)

uv-managed Python app, built via CMake (`cmake/PythonAppTemplate.cmake`).
GUI via the [`raylib`](https://pypi.org/project/raylib/) package (Python
bindings for raylib 6, incl. raygui) — `from pyray import ...`.

```bash
just build                   # runs `uv sync` for the client, builds the native engine
just run Debug hive_client --nick alice --lobby demo   # network game
PYTHONPATH=build/python/Debug uv run --project apps/hive_client --group dev pytest test/python
```

`hive_client` opens the game window (needs a display).

## Network mode

The client connects to a server by default. `--nick` selects the player name
and `--lobby` optionally selects a lobby; both accept 1-16 (nick) or 1-32
(lobby) characters from `[A-Za-z0-9_-]`. Without `--lobby`, the client asks the
server for open lobbies and shows a picker: choose a listed lobby, or type a
new name to create one.

Remote moves are applied through the native engine, which stays the single
source of truth for the board and turn state. Local moves are validated by the
native engine and applied optimistically; the client rolls them back if the
server rejects them with `REJECT`.

If the TCP connection drops during a lobby or game, the client reconnects
automatically for up to 25 seconds (the server keeps the session for 30). It
sends `RECONNECT` with the same nick and lobby, then restores the game from the
server's `RESUME` snapshot. If the session cannot be resumed, the client returns
to the lobby picker instead of silently starting a new session or requiring a
restart.

## Architecture

Game rules live in C++ (`src/hive`) and are exposed to Python through the
`hive_native` extension module. The Python package is split into layers so that
the GUI, the terminal, and the network stay independent of the engine:

| Package | Responsibility | Depends on |
| --- | --- | --- |
| `hive_native` | Canonical Hive engine: board state, legal moves, turn/win logic. | — |
| `hive_client.domain` | Value objects shared by the app, UI, and wire layers; the native engine returns and accepts these directly. | — |
| `hive_client.app` | UI-agnostic interaction: `GameController` calls `hive_native.Game` directly; `GameView` is the immutable render model. | domain, `hive_native` |
| `hive_client.ui` | raylib only: pixel geometry, layout, theme, input hit-testing, renderer, window loop. | app, domain |
| `hive_client.wire` | Wire protocol: message dataclasses, pure codec, TCP transport. | domain |

Importing `hive_client` itself does not import raylib; the GUI is loaded
lazily from `hive_client.cli`.

All game-rule mutations go through `hive_native.Game.submit()`. In particular,
the GUI never sets `current_player`, computes forced passes, or checks move
legality itself; those queries are answered by the native engine.
