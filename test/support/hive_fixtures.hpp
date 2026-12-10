#pragma once

#include <array>
#include <cstddef>
#include <cstdlib>
#include <hive/board.hpp>
#include <hive/game.hpp>
#include <hive/types.hpp>
#include <utility>
#include <vector>

namespace test_support {

using hive::Coordinate;
using hive::Move;
using hive::PieceKind;
using hive::Player;
using hive::TilePointer;

constexpr TilePointer tile(Coordinate p, Coordinate q) {
  return {.p = p, .q = q};
}

inline Move place(Coordinate p, Coordinate q, PieceKind kind) {
  return hive::make_placement(tile(p, q), kind);
}

inline Move move(
  Coordinate from_p,
  Coordinate from_q,
  Coordinate to_p,
  Coordinate to_q,
  PieceKind kind
) {
  return hive::make_move(tile(from_p, from_q), tile(to_p, to_q), kind);
}

constexpr std::array<TilePointer, 6> NEIGHBORS{
  tile(1, 0),
  tile(0, 1),
  tile(-1, 1),
  tile(-1, 0),
  tile(0, -1),
  tile(1, -1),
};

inline int hex_distance(TilePointer from, TilePointer to) {
  const auto dp = std::abs(from.p - to.p);
  const auto dq = std::abs(from.q - to.q);
  const auto dr = std::abs(from.p - to.p + from.q - to.q);
  return (dp + dq + dr) / 2;
}

// GameSnapshot indexes turns by Player, whose enum order is Black, White.
inline std::array<std::size_t, 2>
turn_counts(std::size_t white, std::size_t black) {
  return {black, white};
}

// `queen_owner`'s queen sits at the origin, ringed by six opposing pieces.
inline hive::Board surrounded_queen_board(Player queen_owner) {
  hive::Board board;
  board.apply_move(place(0, 0, PieceKind::Queen), queen_owner);

  const std::array<PieceKind, 6> kinds{
    PieceKind::Ant,
    PieceKind::Ant,
    PieceKind::Spider,
    PieceKind::Spider,
    PieceKind::Beetle,
    PieceKind::Beetle,
  };
  const auto other = queen_owner == Player::White ? Player::Black
                                                  : Player::White;

  for (std::size_t i = 0; i < NEIGHBORS.size(); ++i) {
    board.apply_move(hive::make_placement(NEIGHBORS.at(i), kinds.at(i)), other);
  }

  return board;
}

// Black's queen is ringed by five white pieces; the white Beetle on (2, -1)
// can step onto the last free neighbour and surround it.
inline hive::Game surround_ready_game() {
  hive::Board board;
  board.apply_move(place(0, 0, PieceKind::Queen), Player::Black);
  board.apply_move(place(1, 0, PieceKind::Queen), Player::White);
  board.apply_move(place(0, 1, PieceKind::Ant), Player::White);
  board.apply_move(place(-1, 1, PieceKind::Ant), Player::White);
  board.apply_move(place(-1, 0, PieceKind::Spider), Player::White);
  board.apply_move(place(0, -1, PieceKind::Beetle), Player::White);
  board.apply_move(place(2, -1, PieceKind::Beetle), Player::White);
  return hive::Game(board, Player::White);
}

constexpr std::size_t TOTAL_PIECES = 11;

inline std::array<PieceKind, TOTAL_PIECES> all_piece_kinds() {
  return {
    PieceKind::Queen,
    PieceKind::Grasshopper,
    PieceKind::Grasshopper,
    PieceKind::Grasshopper,
    PieceKind::Beetle,
    PieceKind::Beetle,
    PieceKind::Spider,
    PieceKind::Spider,
    PieceKind::Ant,
    PieceKind::Ant,
    PieceKind::Ant,
  };
}

// White places its whole supply. If `cover_last` is set, every white piece is
// covered by a black piece; otherwise the final white piece stays uncovered.
inline hive::Board covered_white_board(bool cover_last = true) {
  const auto kinds = all_piece_kinds();
  hive::Board board;

  for (std::size_t i = 0; i < kinds.size(); ++i) {
    const TilePointer ptr{.p = static_cast<Coordinate>(i * 2), .q = 0};
    board.apply_move(hive::make_placement(ptr, kinds.at(i)), Player::White);
    if (cover_last || i + 1 < kinds.size()) {
      board.apply_move(hive::make_placement(ptr, kinds.at(i)), Player::Black);
    }
  }

  return board;
}

// White has no legal action and the turn belongs to Black.
inline hive::Game white_stuck_game() {
  return hive::Game(covered_white_board(false), Player::Black);
}

} // namespace test_support
