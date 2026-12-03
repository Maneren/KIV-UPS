#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <hive/board.hpp>
#include <hive/types.hpp>
#include <optional>
#include <vector>

namespace hive {

enum class GameResult : std::uint8_t {
  Ongoing = 0,
  WhiteWins = 1,
  BlackWins = 2,
  Draw = 3,
};

struct GameSnapshot {
  Board board;
  Player current{Player::White};
  GameResult result{GameResult::Ongoing};
  std::array<std::size_t, 2> turns{};
};

class Game {
public:
  Game();
  explicit Game(Board board, Player current = Player::White);

  [[nodiscard]] static Game from_snapshot(GameSnapshot snapshot);

  [[nodiscard]] const Board &board() const noexcept;
  [[nodiscard]] Player current_player() const noexcept;
  [[nodiscard]] GameResult result() const noexcept;
  [[nodiscard]] std::size_t turns_taken(Player player) const noexcept;
  [[nodiscard]] bool is_over() const noexcept;
  [[nodiscard]] std::optional<Player> winner() const noexcept;

  [[nodiscard]] Game clone() const;
  void reset();
  void set_result(GameResult result) noexcept;

  [[nodiscard]] std::vector<Move> legal_moves() const;
  [[nodiscard]] bool has_legal_move() const;
  [[nodiscard]] bool queen_required() const;
  [[nodiscard]] bool can_place(PieceKind kind) const;
  [[nodiscard]] bool can_place_at(TilePointer ptr) const;
  [[nodiscard]] std::vector<TilePointer> placement_targets() const;
  [[nodiscard]] std::vector<TilePointer> clickable_tiles() const;
  [[nodiscard]] std::vector<TilePointer> movable_tiles() const;
  [[nodiscard]] bool can_move_from(TilePointer ptr) const;
  [[nodiscard]] std::vector<Move> moves_from(TilePointer ptr) const;
  [[nodiscard]] bool is_legal(const Move &move) const;

  bool submit(const Move &move);
  void apply(const Move &move);
  bool pass_if_stuck();

  [[nodiscard]] std::optional<TilePointer> queen_position(Player player) const;

private:
  // A player must have placed their Queen by this turn (1-based).
  static constexpr std::size_t QUEEN_DEADLINE_TURN = 4;

  void check_win();

  [[nodiscard]] PlayerPiecesMap placeable_pieces() const;

  Board _board;
  Player _current_player{Player::White};
  GameResult _result{GameResult::Ongoing};
  std::array<std::size_t, 2> _turns{};
};

} // namespace hive
