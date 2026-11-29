#pragma once

#include <cstddef>
#include <format>
#include <hive/types.hpp>
#include <map>
#include <optional>
#include <set>
#include <unordered_map>
#include <utils/format.hpp>
#include <vector>

namespace hive {

// A tile whose top piece is temporarily treated as absent.
using Lifted = std::optional<TilePointer>;

struct StackView {
  TilePointer ptr;
  std::vector<Piece> pieces;
};

class Board {
public:
  [[nodiscard]] Piece get_top(TilePointer ptr, Lifted lifted = {}) const;

  [[nodiscard]] bool is_empty() const;
  [[nodiscard]] bool is_empty(TilePointer ptr, Lifted lifted = {}) const;

  [[nodiscard]] std::vector<StackView> stacks() const;
  [[nodiscard]] std::vector<TilePointer> occupied_tiles() const;
  // Occupied tiles together with all of their neighbours.
  [[nodiscard]] std::set<TilePointer> tiles_around_hive() const;
  [[nodiscard]] std::optional<TilePointer> find_top(Piece piece) const;

  [[nodiscard]] PlayerPiecesMap remaining(Player player) const;
  [[nodiscard]] bool has_placed_queen(Player player) const;
  [[nodiscard]] bool can_player_place(Player player, PieceKind kind) const;
  [[nodiscard]] bool can_player_place_at(Player player, TilePointer ptr) const;
  [[nodiscard]] std::vector<TilePointer> valid_placements(Player player) const;

  [[nodiscard]] bool can_player_move(Player player, TilePointer ptr) const;
  [[nodiscard]] std::size_t surrounding_count(TilePointer ptr) const;

  [[nodiscard]] std::vector<Move>
  moves_for_piece(TilePointer pos, Piece piece) const;
  [[nodiscard]] std::vector<Move>
  moves_for_player(Player player, const PlayerPiecesMap &supply) const;

  [[nodiscard]] bool moving_breaks_hive(TilePointer ptr) const;

  void apply_move(Move move, Player player);
  void add_piece(TilePointer ptr, Piece piece);
  Piece remove_piece(TilePointer ptr);

private:
  [[nodiscard]] std::size_t height(TilePointer ptr, Lifted lifted) const;
  [[nodiscard]] bool has_neighbor(TilePointer cell, Lifted lifted) const;
  [[nodiscard]] bool has_neighbor_in_direction(
      TilePointer cell, Direction direction, Lifted lifted
  ) const;
  [[nodiscard]] bool can_move_to(
      TilePointer from, TilePointer to, bool can_leave, Lifted lifted
  ) const;
  [[nodiscard]] std::vector<TilePointer>
  valid_steps(TilePointer ptr, Lifted lifted, bool can_leave = false) const;

  [[nodiscard]] std::vector<TilePointer>
  destinations(TilePointer pos, PieceKind kind) const;
  [[nodiscard]] std::vector<TilePointer> queen_steps(TilePointer queen) const;
  [[nodiscard]] std::vector<TilePointer> beetle_steps(TilePointer beetle) const;
  [[nodiscard]] std::vector<TilePointer>
  grasshopper_steps(TilePointer grasshopper) const;
  [[nodiscard]] std::vector<TilePointer> spider_steps(TilePointer spider) const;
  [[nodiscard]] std::vector<TilePointer> ant_steps(TilePointer ant) const;

  std::unordered_map<TilePointer, std::vector<Piece>> data;

  static const PlayerPiecesMap DEFAULT_PLAYER_PIECES;

  std::map<Player, PlayerPiecesMap> player_pieces{
      {Player::White, DEFAULT_PLAYER_PIECES},
      {Player::Black, DEFAULT_PLAYER_PIECES},
  };

  friend std::formatter<Board>;
};

} // namespace hive

template <> struct std::formatter<hive::Board> : utils::formatter_base {
  static auto format(const hive::Board &obj, auto &ctx) {
    return std::format_to(ctx.out(), "{}", obj.data);
  }
};
