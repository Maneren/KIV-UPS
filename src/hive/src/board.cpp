#include <algorithm>
#include <array>
#include <cstddef>
#include <format>
#include <hive/board.hpp>
#include <hive/errors.hpp>
#include <hive/types.hpp>
#include <iterator>
#include <optional>
#include <ranges>
#include <set>
#include <unordered_set>
#include <utility>
#include <utils/match.hpp>
#include <vector>

namespace ranges = std::ranges;
namespace views = std::views;

namespace hive {

namespace {

constexpr std::size_t SPIDER_STEPS = 3;

auto around(TilePointer ptr) {
  return views::transform(DIRECTIONS, [ptr](Direction dir) {
    return ptr + dir;
  });
}

} // namespace

Piece Board::get_top(TilePointer ptr, Lifted lifted) const {
  const auto count = height(ptr, lifted);
  if (count == 0) {
    throw EmptyTileError(std::format("No pieces at position {}", ptr));
  }
  return data.at(ptr)[count - 1];
}

bool Board::is_empty() const { return data.empty(); }

bool Board::is_empty(TilePointer ptr, Lifted lifted) const {
  return height(ptr, lifted) == 0;
}

std::vector<StackView> Board::stacks() const {
  auto result = data | views::transform([](const auto &entry) {
                  return StackView{.ptr = entry.first, .pieces = entry.second};
                }) |
                ranges::to<std::vector>();

  ranges::sort(result, {}, &StackView::ptr);
  return result;
}

std::vector<TilePointer> Board::occupied_tiles() const {
  auto tiles = data | views::keys | ranges::to<std::vector>();
  ranges::sort(tiles);
  return tiles;
}

std::set<TilePointer> Board::tiles_around_hive() const {
  std::set<TilePointer> tiles;
  for (const auto ptr : data | views::keys) {
    tiles.insert(ptr);
    for (const auto around_ptr : around(ptr)) {
      tiles.insert(around_ptr);
    }
  }
  return tiles;
}

std::optional<TilePointer> Board::find_top(Piece piece) const {
  const auto it = ranges::find(data, piece, [](const auto &entry) {
    return entry.second.back();
  });
  if (it == data.end()) {
    return std::nullopt;
  }
  return it->first;
}

PlayerPiecesMap Board::remaining(Player player) const {
  return player_pieces.at(player);
}

bool Board::has_placed_queen(Player player) const {
  return remaining(player).at(PieceKind::Queen) == 0;
}

bool Board::can_player_place(Player player, PieceKind kind) const {
  return remaining(player).at(kind) > 0;
}

bool Board::can_player_place_at(Player player, TilePointer ptr) const {
  const auto touches_hive = ranges::any_of(around(ptr), [this](TilePointer n) {
    return !is_empty(n);
  });
  const auto only_friends = ranges::all_of(
    around(ptr), [this, player](TilePointer n) {
      return is_empty(n) || get_top(n).owner == player;
    }
  );
  const auto unplaced = player_pieces.at(player) == DEFAULT_PLAYER_PIECES;

  return is_empty(ptr) && touches_hive && (unplaced || only_friends);
}

std::vector<TilePointer> Board::valid_placements(Player player) const {
  const auto tiles = tiles_around_hive();
  return tiles | views::filter([this, player](TilePointer ptr) {
           return can_player_place_at(player, ptr);
         }) |
         ranges::to<std::vector>();
}

bool Board::can_player_move(Player player, TilePointer ptr) const {
  return !is_empty(ptr) && has_placed_queen(player) &&
         get_top(ptr).owner == player && !moving_breaks_hive(ptr);
}

std::size_t Board::surrounding_count(TilePointer ptr) const {
  return static_cast<std::size_t>(ranges::count_if(
    around(ptr), [this](TilePointer n) { return !is_empty(n); }
  ));
}

std::vector<Move> Board::moves_for_piece(TilePointer pos, Piece piece) const {
  const auto targets = destinations(pos, piece.kind);
  return targets | views::transform([pos, piece](TilePointer to) {
           return make_move(pos, to, piece.kind);
         }) |
         ranges::to<std::vector>();
}

std::vector<Move>
Board::moves_for_player(Player player, const PlayerPiecesMap &supply) const {
  std::vector<Move> moves;

  for (const auto ptr : valid_placements(player)) {
    for (const auto &[kind, count] : supply) {
      if (count > 0) {
        moves.push_back(make_placement(ptr, kind));
      }
    }
  }

  if (!has_placed_queen(player)) {
    return moves;
  }

  for (const auto &[pos, stack] : data) {
    const auto piece = stack.back();
    if (piece.owner != player || moving_breaks_hive(pos)) {
      continue;
    }
    const auto piece_moves = moves_for_piece(pos, piece);

    for (const auto move : piece_moves) {
      moves.push_back(move);
    }
  }

  return moves;
}

void Board::apply_move(Move move, Player player) {
  match::match(
    move,
    [this, player](const PlacePiece &placement) {
      auto &available = player_pieces.at(player).at(placement.piece_kind);
      if (available == 0) {
        throw IllegalMoveError("Attempted to add piece when no pieces left");
      }

      --available;
      add_piece(placement.pos, {.kind = placement.piece_kind, .owner = player});
    },
    [this](const MovePiece &movement) {
      if (is_empty(movement.from)) {
        throw IllegalMoveError(
          std::format("No piece to move at {}", movement.from)
        );
      }
      if (get_top(movement.from).kind != movement.piece_kind) {
        throw IllegalMoveError("Tried to move piece of different kind");
      }

      add_piece(movement.to, remove_piece(movement.from));
    }
  );
}

void Board::add_piece(TilePointer ptr, Piece piece) {
  data[ptr].push_back(piece);
}

Piece Board::remove_piece(TilePointer ptr) {
  if (is_empty(ptr)) {
    throw EmptyTileError("Tried to remove piece from empty tile");
  }

  auto &stack = data.at(ptr);
  const auto piece = stack.back();
  stack.pop_back();

  if (stack.empty()) {
    data.erase(ptr);
  }

  return piece;
}

std::size_t Board::height(TilePointer ptr, Lifted lifted) const {
  const auto it = data.find(ptr);
  if (it == data.end()) {
    return 0;
  }
  return it->second.size() - std::size_t{lifted == ptr};
}

bool Board::moving_breaks_hive(TilePointer ptr) const {
  if (data.size() <= MAX_STACK_IGNORE || data.at(ptr).size() > 1) {
    return false;
  }

  std::unordered_set<TilePointer> visited;
  std::vector<TilePointer> pending;

  // Flood from a single neighbour: any other piece left unreached is cut off.
  for (const auto neighbor : around(ptr)) {
    if (!is_empty(neighbor, ptr)) {
      pending.push_back(neighbor);
      break;
    }
  }

  while (!pending.empty()) {
    const auto current = pending.back();
    pending.pop_back();

    if (!visited.insert(current).second) {
      continue;
    }
    for (const auto neighbor : around(current)) {
      if (!is_empty(neighbor, ptr)) {
        pending.push_back(neighbor);
      }
    }
  }

  return ranges::any_of(data | views::keys, [&](TilePointer other) {
    return other != ptr && !visited.contains(other);
  });
}

bool Board::has_neighbor_in_direction(
  TilePointer cell, Direction direction, Lifted lifted
) const {
  const std::array sides{
    direction.rotate_left(),
    direction.rotate_right(),
    direction,
  };
  return ranges::any_of(sides, [this, cell, lifted](Direction side) {
    return !is_empty(cell + side, lifted);
  });
}

bool Board::can_move_to(
  TilePointer from, // NOLINT(bugprone-easily-swappable-parameters)
  TilePointer to,
  bool can_leave,
  Lifted lifted
) const {
  const auto dir = to - from;
  const auto left_empty = is_empty(from + dir.rotate_left(), lifted);
  const auto right_empty = is_empty(from + dir.rotate_right(), lifted);

  const bool has_gap = left_empty != right_empty;
  const bool both_empty_and_can_leave = left_empty && right_empty && can_leave;

  return has_gap || (both_empty_and_can_leave &&
                     has_neighbor_in_direction(to, dir, lifted));
}

std::vector<TilePointer>
Board::valid_steps(TilePointer ptr, Lifted lifted, bool can_leave) const {
  return around(ptr) |
         views::filter([this, ptr, lifted, can_leave](TilePointer n) {
           return is_empty(n, lifted) && can_move_to(ptr, n, can_leave, lifted);
         }) |
         ranges::to<std::vector>();
}

std::vector<TilePointer>
Board::destinations(TilePointer pos, PieceKind kind) const {
  switch (kind) {
  case PieceKind::Queen:
    return queen_steps(pos);
  case PieceKind::Spider:
    return spider_steps(pos);
  case PieceKind::Beetle:
    return beetle_steps(pos);
  case PieceKind::Grasshopper:
    return grasshopper_steps(pos);
  case PieceKind::Ant:
    return ant_steps(pos);
  }
  std::unreachable();
}

std::vector<TilePointer> Board::queen_steps(TilePointer queen) const {
  return valid_steps(queen, queen, true);
}

std::vector<TilePointer> Board::beetle_steps(TilePointer beetle) const {
  const auto lifted_height = height(beetle, beetle);

  return around(beetle) |
         views::filter([this, beetle, lifted_height](TilePointer target) {
           const auto target_height = height(target, std::nullopt);
           if (lifted_height == 0 && target_height == 0) {
             // Ground-to-ground movement follows the Queen Bee sliding rules.
             return can_move_to(beetle, target, true, beetle);
           }

           // Climbing is blocked when both flanking stacks are strictly taller
           // than the source and destination stacks.
           const auto dir = target - beetle;
           const auto left_height = height(
             beetle + dir.rotate_left(), std::nullopt
           );
           const auto right_height = height(
             beetle + dir.rotate_right(), std::nullopt
           );
           const bool blocked = lifted_height < left_height &&
                                lifted_height < right_height &&
                                target_height < left_height &&
                                target_height < right_height;
           return !blocked;
         }) |
         ranges::to<std::vector>();
}

std::vector<TilePointer>
Board::grasshopper_steps(TilePointer grasshopper) const {
  std::vector<TilePointer> targets;

  for (const auto dir : DIRECTIONS) {
    auto current = grasshopper + dir;
    if (is_empty(current, grasshopper)) {
      continue;
    }
    while (!is_empty(current, grasshopper)) {
      current += dir;
    }
    targets.push_back(current);
  }

  return targets;
}

std::vector<TilePointer> Board::spider_steps(TilePointer spider) const {
  std::unordered_set<TilePointer> visited{spider};
  std::unordered_set<TilePointer> frontier{spider};

  for (std::size_t step = 0; step < SPIDER_STEPS && !frontier.empty(); ++step) {
    std::unordered_set<TilePointer> next;
    for (const auto ptr : frontier) {
      for (const auto target : valid_steps(ptr, spider)) {
        if (!visited.contains(target)) {
          next.insert(target);
        }
      }
    }
    for (const auto next_ptr : next) {
      visited.insert(next_ptr);
    }
    frontier = std::move(next);
  }

  return {frontier.begin(), frontier.end()};
}

std::vector<TilePointer> Board::ant_steps(TilePointer ant) const {
  std::unordered_set<TilePointer> visited{ant};
  std::vector<TilePointer> pending = valid_steps(ant, ant);
  std::vector<TilePointer> targets;

  while (!pending.empty()) {
    const auto current = pending.back();
    pending.pop_back();

    if (!visited.insert(current).second) {
      continue;
    }
    targets.push_back(current);
    ranges::copy(valid_steps(current, ant), std::back_inserter(pending));
  }

  return targets;
}

// NOLINTNEXTLINE(bugprone-throwing-static-initialization)
const PlayerPiecesMap Board::DEFAULT_PLAYER_PIECES = {
  {PieceKind::Queen, 1},
  {PieceKind::Grasshopper, 3},
  {PieceKind::Beetle, 2},
  {PieceKind::Spider, 2},
  {PieceKind::Ant, 3},
};

} // namespace hive
