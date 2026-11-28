# hive_client cleanup notes

Findings from a review of `apps/hive_client/src/hive_client` (excluding the
raylib UI, already restructured). Each item lists where it lives and the
planned fix. Items are grouped by the commit that resolves them.

## Group 1: dead code and unnecessary abstractions

- **Dead codec helpers.** `place_from_wire`, `place_to_wire`, `move_from_wire`,
  `move_to_wire`, and `PIECE_KIND_TO_LETTER` have no callers outside their
  re-exports. `HiveClient.receive()` in `wire/transport.py` is also unused.
  *Fix:* delete them and their re-exports.
- **Duplicate drag types.** `DragState` (`app/controller.py`) and `DragView`
  (`app/view.py`) have identical fields and `view()` copies one into the other.
  *Fix:* use one type for both.
- **Trivial controller wrappers.** `_top`, `_moves_from`, and
  `_placement_targets` in `app/controller.py` only forward one call.
  *Fix:* inline them.
- **Hand-rolled `TilePointer.__hash__`** (`domain/geometry.py`). XOR of the
  coordinates makes `(1, 2)` and `(2, 1)` collide. *Fix:* remove the override.
- **Parser dispatch rebuilt per call.** `wire/codec.parse_command` builds a
  dict of lambdas for every message. *Fix:* module-level table.

## Group 2: duplicated definitions and magic values

- **Lobby name rules defined three times.** `MAX_LOBBY_LENGTH = 32` in
  `app/network.py`, `ui/lobby_picker.py`, and `LOBBY_MAX_LENGTH` in `cli.py`;
  `_NAME_PATTERN` in both `cli.py` and `app/network.py`.
  *Fix:* one definition in `domain` or `wire`.
- **Piece letters defined twice.** `wire/codec.py` (Q/S/B/G/A to kinds) and
  `ui/theme.py` (kinds to display letters). *Fix:* single mapping in `domain`.
- **Server colour codes in `app/network.py`.** `_parse_colour` hardcodes
  `"W"`/`"B"`. *Fix:* move with the wire protocol.
- **Timeouts and buffer sizes.** `connect(timeout=5.0)` in `app/network.py`
  and `wire/transport.py`; `recv(4096)` in `wire/transport.py`; the 2-digit
  length prefix in `wire/codec._read_nick_or_lobby`.
  *Fix:* named constants.

## Group 3: move value types

- **Three "move" types.** `domain.moves.Move` (record), `wire.messages.Move`
  (command), and `WireMove` alias in `app/network.py`.
  *Fix:* rename the wire command to make its role clear and drop the alias.

## Group 4: responsibilities

- **Status text lives in the network layer.** `NetworkGame.status_text` and
  its `_*_text` helpers build user-facing strings. *Fix:* move them into the
  UI package, driven by a plain state snapshot.
- **`NetworkGame` writes controller internals.** It assigns `controller.game`,
  `controller.enabled`, and `controller.local_player` and duplicates the
  controller's enable rules in `_sync_input`. *Fix:* give the controller
  explicit methods for these transitions.
- **`GameController.view()` does six jobs.** Stacks, clickable tiles, movable
  tiles, drag, hover suppression, and remaining counts in one method.
  *Fix:* split into small helpers.
- **Hint text in the controller.** `_hover_hint` returns a user-facing string.
  *Fix:* move it to the UI layer.
- **`cli.main()` mixes concerns.** Argument parsing, nick defaulting, network
  creation, and running. `network.close()` is called twice on the network path.
  *Fix:* separate the parsing from the run and remove the duplicate close.

## Group 5: smaller items

- **Facade re-exports.** `wire/__init__.py`, `domain/__init__.py`, and
  `app/__init__.py` re-export many names that are mostly used through the
  package. *Fix:* keep only the names callers need.
- **`GameView.remaining_map` rebuilds a dict every frame.** *Fix:* store a
  mapping, or precompute it once per view.
- **Duplicated read loop.** `HiveClient.poll` and `receive` repeat the buffer
  logic. Resolved by removing `receive` in Group 1.

## Status

All groups are implemented. Each group is one commit:

| Group | Commit    | Summary                                                    |
|-------|-----------|------------------------------------------------------------|
| 1     | `c81059a` | Dead wire helpers, `receive()`, duplicate drag types, hash |
| 2     | `0b202da` | Name rules, piece letters, colour codes, timeouts          |
| 3     | `e29a8d0` | Wire commands renamed to `PlaceCommand` / `MoveCommand`    |
| 4a    | `8e5fca3` | Session status formatted in `ui/status.py`                 |
| 4b    | `2d3a513` | Single input gate, `Hint` enum, `view()` split             |
| 4c    | `aeb1fc7` | CLI split; CLI owns network close                          |
| 5     | `afa2b84` | Wire/app re-exports dropped; `remaining` is a mapping      |

Deviations from the plan:

- The controller keeps `enabled` and `local_player` as public fields. The
  network sets them, but the turn rule now lives in one place,
  `GameController.accepts_input()`.
- The `domain` package keeps its re-exports. It is the value-object namespace
  that most modules and tests import from.
- The `PLACE` / `MOVE` record codes in `domain/moves.py` stay duplicated with
  the native engine on purpose, since they are a binary contract.
