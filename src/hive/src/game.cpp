#include <hive/game.hpp>

#include <algorithm>
#include <cstddef>
#include <hive/board.hpp>
#include <hive/types.hpp>
#include <optional>
#include <ranges>
#include <utility>
#include <utils/match.hpp>
#include <vector>

namespace hive {

namespace {

Player other(Player player) {
  return player == Player::White ? Player::Black : Player::White;
}

} // namespace

Game::Game() = default;

Game::Game(Board board, Player current)
    : _board(std::move(board)), _current_player(current) {
  check_win();
}

Game Game::from_snapshot(GameSnapshot snapshot) {
  Game game(std::move(snapshot.board), snapshot.current);
  game._result = snapshot.result;
  game._turns = snapshot.turns;
  return game;
}

const Board &Game::board() const noexcept { return _board; }

Player Game::current_player() const noexcept { return _current_player; }

GameResult Game::result() const noexcept { return _result; }

bool Game::is_over() const noexcept { return _result != GameResult::Ongoing; }

std::optional<Player> Game::winner() const noexcept {
  if (_result == GameResult::WhiteWins) {
    return Player::White;
  }
  if (_result == GameResult::BlackWins) {
    return Player::Black;
  }
  return std::nullopt;
}

Game Game::clone() const { return *this; }

void Game::reset() {
  _board = Board{};
  _current_player = Player::White;
  _result = GameResult::Ongoing;
  _turns = {};
}

void Game::set_result(GameResult result) noexcept { _result = result; }

std::vector<Move> Game::legal_moves() const {
  auto moves = _board.moves_for_player(_current_player, placeable_pieces());
  std::ranges::sort(moves);
  return moves;
}

bool Game::has_legal_move() const {
  return !_board.moves_for_player(_current_player, placeable_pieces()).empty();
}

bool Game::queen_required() const {
  return !_board.has_placed_queen(_current_player) &&
         turns_taken(_current_player) + 1 >= QUEEN_DEADLINE_TURN;
}

PlayerPiecesMap Game::placeable_pieces() const {
  auto pieces = _board.remaining(_current_player);
  if (queen_required()) {
    for (auto &[kind, count] : pieces) {
      if (kind != PieceKind::Queen) {
        count = 0;
      }
    }
  }
  return pieces;
}

bool Game::can_place(PieceKind kind) const {
  return !is_over() && _board.can_player_place(_current_player, kind) &&
         (!queen_required() || kind == PieceKind::Queen);
}

bool Game::can_place_at(TilePointer ptr) const {
  if (is_over()) {
    return false;
  }
  if (_board.is_empty()) {
    return ptr == ORIGIN;
  }
  return _board.can_player_place_at(_current_player, ptr);
}

std::vector<TilePointer> Game::placement_targets() const {
  if (is_over()) {
    return {};
  }
  if (!_board.is_empty()) {
    return _board.valid_placements(_current_player);
  }

  const auto supply = _board.remaining(_current_player);
  const bool has_pieces = std::ranges::any_of(supply, [](const auto &entry) {
    return entry.second > 0;
  });
  return has_pieces ? std::vector{ORIGIN} : std::vector<TilePointer>{};
}

std::vector<TilePointer> Game::clickable_tiles() const {
  if (_board.is_empty()) {
    return {ORIGIN};
  }
  return std::ranges::to<std::vector>(_board.tiles_around_hive());
}

std::vector<TilePointer> Game::movable_tiles() const {
  const auto tiles = _board.occupied_tiles();
  return tiles | std::views::filter([this](TilePointer ptr) {
           return can_move_from(ptr);
         }) |
         std::ranges::to<std::vector>();
}

bool Game::can_move_from(TilePointer ptr) const {
  return !moves_from(ptr).empty();
}

std::vector<Move> Game::moves_from(TilePointer ptr) const {
  if (is_over() || !_board.can_player_move(_current_player, ptr)) {
    return {};
  }

  auto moves = _board.moves_for_piece(ptr, _board.get_top(ptr));
  std::ranges::sort(moves);
  return moves;
}

bool Game::is_legal(const Move &move) const {
  if (is_over()) {
    return false;
  }

  return match::match(
      move,
      [&](const PlacePiece &placement) {
        return can_place(placement.piece_kind) && can_place_at(placement.pos);
      },
      [&](const MovePiece &movement) {
        return std::ranges::contains(moves_from(movement.from), move);
      }
  );
}

bool Game::submit(const Move &move) {
  if (!is_legal(move)) {
    return false;
  }
  apply(move);
  return true;
}

void Game::apply(const Move &move) {
  _board.apply_move(move, _current_player);
  ++_turns.at(static_cast<std::size_t>(_current_player));
  _current_player = other(_current_player);
  check_win();
}

std::size_t Game::turns_taken(Player player) const noexcept {
  return _turns.at(static_cast<std::size_t>(player));
}

bool Game::pass_if_stuck() {
  if (is_over() || _board.is_empty() || has_legal_move()) {
    return false;
  }
  _current_player = other(_current_player);
  return true;
}

std::optional<TilePointer> Game::queen_position(Player player) const {
  return _board.find_top(Piece{.kind = PieceKind::Queen, .owner = player});
}

void Game::check_win() {
  for (const auto player : {Player::White, Player::Black}) {
    const auto queen = queen_position(player);
    if (queen && _board.surrounding_count(*queen) == DIRECTIONS.size()) {
      _result = player == Player::White ? GameResult::BlackWins
                                        : GameResult::WhiteWins;
      return;
    }
  }
}

} // namespace hive
