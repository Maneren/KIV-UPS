#include <cstddef>
#include <format>
#include <hive/board.hpp>
#include <hive/errors.hpp>
#include <hive/game.hpp>
#include <hive/types.hpp>
#include <nanobind/nanobind.h>
#include <utility>
#include <utils/match.hpp>
#include <vector>

namespace nb = nanobind;

namespace {

using hive::Board;
using hive::Coordinate;
using hive::Game;
using hive::GameResult;
using hive::Move;
using hive::Piece;
using hive::PieceKind;
using hive::Player;
using hive::TilePointer;

constexpr std::size_t MOVE_RECORD_SIZE = 6;
constexpr int PLACE = 0;
constexpr int MOVE = 1;
constexpr int MAX_PLAYER = 1;
constexpr int MAX_PIECE_KIND = static_cast<int>(hive::NUMBER_OF_PIECES) - 1;
constexpr int MAX_RESULT = static_cast<int>(GameResult::Draw);

template <typename T> T read_int(const nb::object &value, const char *what) {
  try {
    return nb::cast<T>(value);
  } catch (const nb::cast_error &) {
    throw nb::type_error(std::format("{} must be an integer", what).c_str());
  }
}

template <typename Enum>
Enum read_enum(const nb::object &value, int max, const char *what) {
  const auto raw = read_int<int>(value, what);
  if (raw < 0 || raw > max) {
    throw nb::value_error(
        std::format("{} must be between 0 and {}", what, max).c_str()
    );
  }
  return static_cast<Enum>(raw);
}

TilePointer read_tile(const nb::object &value) {
  return {
      .p = read_int<Coordinate>(value.attr("p"), "p"),
      .q = read_int<Coordinate>(value.attr("q"), "q"),
  };
}

Piece read_piece(const nb::object &value) {
  return {
      .kind = read_enum<PieceKind>(value.attr("kind"), MAX_PIECE_KIND, "kind"),
      .owner = read_enum<Player>(value.attr("owner"), MAX_PLAYER, "owner"),
  };
}

Move read_move(const nb::tuple &record) {
  if (record.size() != MOVE_RECORD_SIZE) {
    throw nb::value_error("move record must have 6 elements");
  }

  const auto type = read_int<int>(record[0], "move type");
  const auto from = TilePointer{
      .p = read_int<Coordinate>(record[1], "from_p"),
      .q = read_int<Coordinate>(record[2], "from_q"),
  };
  const auto to = TilePointer{
      .p = read_int<Coordinate>(record[3], "to_p"),
      .q = read_int<Coordinate>(record[4], "to_q"),
  };
  const auto kind =
      read_enum<PieceKind>(record[5], MAX_PIECE_KIND, "piece_kind");

  if (type == PLACE) {
    return hive::make_placement(to, kind);
  }
  if (type == MOVE) {
    return hive::make_move(from, to, kind);
  }

  throw nb::value_error("move type must be 0 (place) or 1 (move)");
}

template <typename Range, typename Convert>
nb::list to_list(const Range &range, const Convert &convert) {
  nb::list result;
  for (const auto &value : range) {
    result.append(convert(value));
  }
  return result;
}

class PyTypes {
public:
  PyTypes()
      : tile_pointer(import_attr("hive_client.domain.geometry", "TilePointer")),
        move(import_attr("hive_client.domain.moves", "Move")),
        piece(import_attr("hive_client.domain.pieces", "Piece")),
        piece_kind(import_attr("hive_client.domain.pieces", "PieceKind")),
        player(import_attr("hive_client.domain.pieces", "Player")),
        game_result(import_attr("hive_client.domain.game", "GameResult")) {}

  [[nodiscard]] nb::object make_tile(TilePointer ptr) const {
    return tile_pointer(ptr.p, ptr.q);
  }

  [[nodiscard]] nb::list
  make_tiles(const std::vector<TilePointer> &tiles) const {
    return to_list(tiles, [this](TilePointer ptr) { return make_tile(ptr); });
  }

  [[nodiscard]] nb::object make_player(Player value) const {
    return player(static_cast<int>(value));
  }

  [[nodiscard]] nb::object make_piece_kind(PieceKind value) const {
    return piece_kind(static_cast<int>(value));
  }

  [[nodiscard]] nb::object make_piece(const Piece &value) const {
    return piece(make_piece_kind(value.kind), make_player(value.owner));
  }

  [[nodiscard]] nb::object make_result(GameResult value) const {
    return game_result(static_cast<int>(value));
  }

  [[nodiscard]] nb::object make_move(const Move &value) const {
    return match::match(
        value,
        [this](const hive::PlacePiece &placement) {
          return move(
              PLACE,
              0,
              0,
              placement.pos.p,
              placement.pos.q,
              static_cast<int>(placement.piece_kind)
          );
        },
        [this](const hive::MovePiece &movement) {
          return move(
              MOVE,
              movement.from.p,
              movement.from.q,
              movement.to.p,
              movement.to.q,
              static_cast<int>(movement.piece_kind)
          );
        }
    );
  }

private:
  static nb::object import_attr(const char *module, const char *name) {
    return nb::module_::import_(module).attr(name);
  }

  nb::object tile_pointer;
  nb::object move;
  nb::object piece;
  nb::object piece_kind;
  nb::object player;
  nb::object game_result;
};

} // namespace

// NOLINTNEXTLINE(performance-unnecessary-value-param)
NB_MODULE(hive_native, m) {
  const PyTypes types;

  const auto hive_error =
      // NOLINTNEXTLINE(misc-include-cleaner)
      nb::exception<hive::HiveError>(m, "HiveError", PyExc_RuntimeError);
  [[maybe_unused]] const auto illegal_move_error =
      // NOLINTNEXTLINE(bugprone-unused-raii, bugprone-throw-keyword-missing)
      nb::exception<hive::IllegalMoveError>(m, "IllegalMoveError", hive_error);

  nb::class_<Game>(m, "Game")
      .def(nb::init<>())
      .def_prop_ro(
          "current_player",
          [types](const Game &game) {
            return types.make_player(game.current_player());
          }
      )
      .def_prop_ro(
          "result",
          [types](const Game &game) { return types.make_result(game.result()); }
      )
      .def(
          "stacks",
          [types](const Game &game) {
            return to_list(
                game.board().stacks(), [types](const hive::StackView &stack) {
                  return nb::make_tuple(
                      types.make_tile(stack.ptr),
                      to_list(stack.pieces, [types](const Piece &piece) {
                        return types.make_piece(piece);
                      })
                  );
                }
            );
          }
      )
      .def(
          "top",
          [types](const Game &game, const nb::object &tile) -> nb::object {
            const auto ptr = read_tile(tile);
            if (game.board().is_empty(ptr)) {
              return nb::none();
            }
            return types.make_piece(game.board().get_top(ptr));
          }
      )
      .def(
          "remaining",
          [types](const Game &game, const nb::object &player) {
            nb::dict result;
            const auto supply = game.board().remaining(
                read_enum<Player>(player, MAX_PLAYER, "player")
            );
            for (const auto &[kind, count] : supply) {
              result[types.make_piece_kind(kind)] = count;
            }
            return result;
          }
      )
      .def(
          "has_placed_queen",
          [](const Game &game, const nb::object &player) {
            return game.board().has_placed_queen(
                read_enum<Player>(player, MAX_PLAYER, "player")
            );
          }
      )
      .def(
          "can_place",
          [](const Game &game, const nb::object &kind) {
            return game.can_place(
                read_enum<PieceKind>(kind, MAX_PIECE_KIND, "piece_kind")
            );
          }
      )
      .def(
          "placement_targets",
          [types](const Game &game) {
            return types.make_tiles(game.placement_targets());
          }
      )
      .def(
          "clickable_tiles",
          [types](const Game &game) {
            return types.make_tiles(game.clickable_tiles());
          }
      )
      .def(
          "movable_tiles",
          [types](const Game &game) {
            return types.make_tiles(game.movable_tiles());
          }
      )
      .def(
          "moves_from",
          [types](const Game &game, const nb::object &tile) {
            return to_list(
                game.moves_from(read_tile(tile)),
                [types](const Move &move) { return types.make_move(move); }
            );
          }
      )
      .def(
          "submit",
          [](Game &game, const nb::tuple &record) {
            return game.submit(read_move(record));
          }
      )
      .def(
          "apply",
          [](Game &game, const nb::tuple &record) {
            game.apply(read_move(record));
          }
      )
      .def("pass_if_stuck", &Game::pass_if_stuck)
      .def("clone", &Game::clone)
      .def("reset", &Game::reset)
      .def(
          "set_result",
          [](Game &game, const nb::object &result) {
            game.set_result(
                read_enum<GameResult>(result, MAX_RESULT, "result")
            );
          }
      )
      .def_static(
          "from_snapshot",
          [](const nb::list &stacks,
             const nb::object &current_player,
             const nb::object &result,
             std::size_t white_turns,
             std::size_t black_turns) {
            Board board;
            for (const auto &raw_stack : stacks) {
              const auto stack = nb::cast<nb::tuple>(raw_stack);
              if (stack.size() != 2) {
                throw nb::value_error(
                    "each stack must be a (position, pieces) pair"
                );
              }
              const auto pos = read_tile(nb::borrow<nb::object>(stack[0]));
              for (const auto &raw_piece : nb::cast<nb::list>(stack[1])) {
                const auto piece =
                    read_piece(nb::borrow<nb::object>(raw_piece));
                board.apply_move(
                    hive::make_placement(pos, piece.kind), piece.owner
                );
              }
            }

            hive::GameSnapshot snapshot{
                .board = std::move(board),
                .current = read_enum<Player>(
                    current_player, MAX_PLAYER, "current_player"
                ),
                .result = read_enum<GameResult>(result, MAX_RESULT, "result"),
            };
            snapshot.turns.at(static_cast<std::size_t>(Player::White)) =
                white_turns;
            snapshot.turns.at(static_cast<std::size_t>(Player::Black)) =
                black_turns;
            return Game::from_snapshot(std::move(snapshot));
          }
      );
}
