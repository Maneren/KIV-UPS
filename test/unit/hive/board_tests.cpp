#include "hive_fixtures.hpp"
#include <algorithm>
#include <gtest/gtest.h>
#include <hive/board.hpp>
#include <hive/errors.hpp>
#include <hive/types.hpp>
#include <set>
#include <utility>
#include <variant>
#include <vector>

namespace {

using namespace hive;
using test_support::hex_distance;
using test_support::move;
using test_support::place;
using test_support::tile;

using Coordinates = std::pair<Coordinate, Coordinate>;

std::set<Coordinates> destinations(const std::vector<Move> &moves) {
  std::set<Coordinates> result;
  for (const auto &entry : moves) {
    if (const auto *movement = std::get_if<MovePiece>(&entry)) {
      result.emplace(movement->to.p, movement->to.q);
    }
  }
  return result;
}

} // namespace

TEST(BoardTest, PlaceFirstPieceAtOrigin) {
  Board board;
  board.apply_move(place(0, 0, PieceKind::Queen), Player::White);

  EXPECT_TRUE(board.has_placed_queen(Player::White));
  EXPECT_EQ(
    board.get_top(tile(0, 0)),
    (Piece{.kind = PieceKind::Queen, .owner = Player::White})
  );
}

TEST(BoardTest, SupplyDecreasesOnPlacement) {
  Board board;
  const auto before = board.remaining(Player::White);

  board.apply_move(place(0, 0, PieceKind::Queen), Player::White);

  const auto after = board.remaining(Player::White);
  EXPECT_EQ(after.at(PieceKind::Queen), before.at(PieceKind::Queen) - 1);
}

TEST(BoardTest, CanPlayerPlaceTracksSupply) {
  Board board;
  EXPECT_TRUE(board.can_player_place(Player::White, PieceKind::Queen));

  board.apply_move(place(0, 0, PieceKind::Queen), Player::White);

  EXPECT_FALSE(board.can_player_place(Player::White, PieceKind::Queen));
  EXPECT_TRUE(board.can_player_place(Player::White, PieceKind::Ant));
}

TEST(BoardTest, EmptyBoardOnlyPlacesViaGame) {
  const Board board;
  EXPECT_TRUE(board.is_empty());
  EXPECT_FALSE(board.can_player_place_at(Player::White, tile(0, 0)));
  EXPECT_FALSE(board.can_player_place_at(Player::White, tile(3, 3)));
}

TEST(BoardTest, FirstPlacementAllowsAnyHiveAdjacentTile) {
  Board board;
  board.apply_move(place(0, 0, PieceKind::Queen), Player::White);

  EXPECT_TRUE(board.can_player_place_at(Player::Black, tile(1, 0)));
  EXPECT_TRUE(board.can_player_place_at(Player::Black, tile(0, 1)));
  EXPECT_FALSE(board.can_player_place_at(Player::Black, tile(3, 3)));

  std::set<Coordinates> targets;
  for (const auto ptr : board.valid_placements(Player::Black)) {
    targets.emplace(ptr.p, ptr.q);
  }
  EXPECT_EQ(targets.size(), DIRECTIONS.size());
}

TEST(BoardTest, LaterPlacementsMustTouchOnlyFriendlyPieces) {
  Board board;
  board.apply_move(place(0, 0, PieceKind::Queen), Player::White);
  board.apply_move(place(1, 0, PieceKind::Queen), Player::Black);

  EXPECT_TRUE(board.can_player_place_at(Player::White, tile(-1, 0)));
  EXPECT_FALSE(board.can_player_place_at(Player::White, tile(0, 1)));
  EXPECT_FALSE(board.can_player_place_at(Player::White, tile(1, 1)));
  EXPECT_FALSE(board.can_player_place_at(Player::White, tile(3, 3)));

  std::set<Coordinates> targets;
  for (const auto ptr : board.valid_placements(Player::White)) {
    targets.emplace(ptr.p, ptr.q);
  }
  EXPECT_TRUE(targets.contains(Coordinates{-1, 0}));
  EXPECT_FALSE(targets.contains(Coordinates{0, 1}));
  EXPECT_FALSE(targets.contains(Coordinates{1, 1}));
}

TEST(BoardTest, CannotMoveBeforeQueenPlaced) {
  Board board;
  board.apply_move(place(0, 0, PieceKind::Ant), Player::White);

  EXPECT_FALSE(board.can_player_move(Player::White, tile(0, 0)));
}

TEST(BoardTest, QueenCanMoveOneStep) {
  Board board;
  board.apply_move(place(0, 0, PieceKind::Queen), Player::White);
  board.apply_move(place(1, 0, PieceKind::Ant), Player::Black);

  const auto moves = destinations(
    board.moves_for_piece(tile(0, 0), board.get_top(tile(0, 0)))
  );
  ASSERT_FALSE(moves.empty());
  for (const auto &[p, q] : moves) {
    EXPECT_EQ(hex_distance(tile(0, 0), tile(p, q)), 1);
    EXPECT_TRUE(board.is_empty(tile(p, q)));
  }
}

TEST(BoardTest, AntCanMoveManySteps) {
  Board board;
  board.apply_move(place(0, 0, PieceKind::Ant), Player::White);
  board.apply_move(place(1, 0, PieceKind::Ant), Player::Black);
  board.apply_move(place(2, 0, PieceKind::Ant), Player::Black);

  const auto moves = destinations(
    board.moves_for_piece(tile(0, 0), board.get_top(tile(0, 0)))
  );
  ASSERT_FALSE(moves.empty());
  EXPECT_TRUE(std::ranges::any_of(moves, [&](const auto &destination) {
    return hex_distance(
             tile(0, 0), tile(destination.first, destination.second)
           ) > 1;
  }));
  for (const auto &[p, q] : moves) {
    EXPECT_TRUE(board.is_empty(tile(p, q)));
  }
}

TEST(BoardTest, SpiderMovesExactlyThreeSteps) {
  Board board;
  board.apply_move(place(0, 0, PieceKind::Spider), Player::White);
  board.apply_move(place(1, 0, PieceKind::Spider), Player::Black);
  board.apply_move(place(2, 0, PieceKind::Spider), Player::Black);

  const auto moves = destinations(
    board.moves_for_piece(tile(0, 0), board.get_top(tile(0, 0)))
  );
  ASSERT_FALSE(moves.empty());
  for (const auto &[p, q] : moves) {
    const auto distance = hex_distance(tile(0, 0), tile(p, q));
    EXPECT_LE(distance, 3);
    EXPECT_TRUE(board.is_empty(tile(p, q)));
  }
}

TEST(BoardTest, GrasshopperJumpsOverPieces) {
  Board board;
  board.apply_move(place(0, 0, PieceKind::Grasshopper), Player::White);
  board.apply_move(place(1, 0, PieceKind::Ant), Player::Black);
  board.apply_move(place(2, 0, PieceKind::Spider), Player::Black);
  board.apply_move(place(3, 0, PieceKind::Beetle), Player::Black);

  const auto moves = destinations(
    board.moves_for_piece(tile(0, 0), board.get_top(tile(0, 0)))
  );
  EXPECT_EQ(moves, (std::set<Coordinates>{{4, 0}}));
}

TEST(BoardTest, BeetleMovesOntoNeighbor) {
  Board board;
  board.apply_move(place(0, 0, PieceKind::Beetle), Player::White);
  board.apply_move(place(1, 0, PieceKind::Beetle), Player::Black);

  const auto moves = destinations(
    board.moves_for_piece(tile(0, 0), board.get_top(tile(0, 0)))
  );
  EXPECT_TRUE(moves.contains(Coordinates{1, 0}));
}

TEST(BoardTest, BeetleMovesToEmptyNeighborConnectedToHive) {
  Board board;
  board.apply_move(place(0, 0, PieceKind::Queen), Player::White);
  board.apply_move(place(1, 0, PieceKind::Ant), Player::Black);
  board.apply_move(place(0, 1, PieceKind::Beetle), Player::White);

  const auto moves = destinations(
    board.moves_for_piece(tile(0, 1), board.get_top(tile(0, 1)))
  );
  EXPECT_TRUE(moves.contains(Coordinates{1, 1}));
}

TEST(BoardTest, BeetleCannotMoveToDisconnectedEmptyNeighbor) {
  Board board;
  board.apply_move(place(0, 0, PieceKind::Queen), Player::White);
  board.apply_move(place(1, 0, PieceKind::Beetle), Player::Black);

  const auto moves = destinations(
    board.moves_for_piece(tile(1, 0), board.get_top(tile(1, 0)))
  );
  EXPECT_TRUE(moves.contains(Coordinates{0, 0}));
  EXPECT_FALSE(moves.contains(Coordinates{2, 0}));
}

TEST(BoardTest, BeetleMovesOffStackToEmptyNeighbor) {
  Board board;
  board.apply_move(place(0, 0, PieceKind::Queen), Player::White);
  board.apply_move(place(0, 0, PieceKind::Beetle), Player::White);
  board.apply_move(place(0, 1, PieceKind::Ant), Player::Black);

  const auto moves = destinations(
    board.moves_for_piece(tile(0, 0), board.get_top(tile(0, 0)))
  );
  EXPECT_TRUE(moves.contains(Coordinates{1, 0}));
}

TEST(BoardTest, BeetleClimbsOntoBeetleOnTopOfAnotherPiece) {
  Board board;
  board.add_piece(
    tile(0, 0), Piece{.kind = PieceKind::Queen, .owner = Player::Black}
  );
  board.add_piece(
    tile(0, 0), Piece{.kind = PieceKind::Beetle, .owner = Player::Black}
  );
  board.add_piece(
    tile(1, 0), Piece{.kind = PieceKind::Beetle, .owner = Player::White}
  );

  const auto moves = destinations(
    board.moves_for_piece(tile(1, 0), board.get_top(tile(1, 0)))
  );
  EXPECT_TRUE(moves.contains(Coordinates{0, 0}));
}

TEST(BoardTest, BeetleClimbsDirectlyOntoFivePieceStack) {
  Board board;
  board.add_piece(
    tile(0, 0), Piece{.kind = PieceKind::Queen, .owner = Player::Black}
  );
  for (int level = 0; level < 4; ++level) {
    board.add_piece(
      tile(0, 0), Piece{.kind = PieceKind::Beetle, .owner = Player::Black}
    );
  }
  board.add_piece(
    tile(1, 0), Piece{.kind = PieceKind::Beetle, .owner = Player::White}
  );

  ASSERT_EQ(board.stacks().at(0).pieces.size(), 5);
  const auto moves = destinations(
    board.moves_for_piece(tile(1, 0), board.get_top(tile(1, 0)))
  );
  EXPECT_TRUE(moves.contains(Coordinates{0, 0}));
}

TEST(BoardTest, BeetleClimbsDownFromTallStackToGround) {
  Board board;
  board.add_piece(
    tile(0, 0), Piece{.kind = PieceKind::Queen, .owner = Player::White}
  );
  for (int level = 0; level < 3; ++level) {
    board.add_piece(
      tile(0, 0), Piece{.kind = PieceKind::Beetle, .owner = Player::White}
    );
  }

  const auto moves = destinations(
    board.moves_for_piece(tile(0, 0), board.get_top(tile(0, 0)))
  );
  EXPECT_TRUE(moves.contains(Coordinates{1, 0}));
}

TEST(BoardTest, BeetleGroundMoveFollowsQueenSlidingRule) {
  Board board;
  board.add_piece(
    tile(0, 0), Piece{.kind = PieceKind::Beetle, .owner = Player::White}
  );
  board.add_piece(
    tile(1, -1), Piece{.kind = PieceKind::Ant, .owner = Player::Black}
  );
  board.add_piece(
    tile(0, 1), Piece{.kind = PieceKind::Ant, .owner = Player::Black}
  );

  const auto moves = destinations(
    board.moves_for_piece(tile(0, 0), board.get_top(tile(0, 0)))
  );
  EXPECT_FALSE(moves.contains(Coordinates{1, 0}));
}

TEST(BoardTest, BeetleGroundMoveAllowedThroughSingleGap) {
  Board board;
  board.add_piece(
    tile(0, 0), Piece{.kind = PieceKind::Beetle, .owner = Player::White}
  );
  board.add_piece(
    tile(1, -1), Piece{.kind = PieceKind::Ant, .owner = Player::Black}
  );

  const auto moves = destinations(
    board.moves_for_piece(tile(0, 0), board.get_top(tile(0, 0)))
  );
  EXPECT_TRUE(moves.contains(Coordinates{1, 0}));
}

TEST(BoardTest, BeetleClimbBlockedByTallerFlanks) {
  Board board;
  board.add_piece(
    tile(0, 0), Piece{.kind = PieceKind::Queen, .owner = Player::White}
  );
  board.add_piece(
    tile(0, 0), Piece{.kind = PieceKind::Beetle, .owner = Player::White}
  );
  board.add_piece(
    tile(1, 0), Piece{.kind = PieceKind::Ant, .owner = Player::Black}
  );
  board.add_piece(
    tile(1, -1), Piece{.kind = PieceKind::Queen, .owner = Player::Black}
  );
  board.add_piece(
    tile(1, -1), Piece{.kind = PieceKind::Beetle, .owner = Player::Black}
  );
  board.add_piece(
    tile(0, 1), Piece{.kind = PieceKind::Queen, .owner = Player::Black}
  );
  board.add_piece(
    tile(0, 1), Piece{.kind = PieceKind::Beetle, .owner = Player::Black}
  );

  const auto moves = destinations(
    board.moves_for_piece(tile(0, 0), board.get_top(tile(0, 0)))
  );
  EXPECT_FALSE(moves.contains(Coordinates{1, 0}));
}

TEST(BoardTest, BeetleClimbAllowedWhenFlankIsNotTaller) {
  Board board;
  board.add_piece(
    tile(0, 0), Piece{.kind = PieceKind::Queen, .owner = Player::White}
  );
  board.add_piece(
    tile(0, 0), Piece{.kind = PieceKind::Beetle, .owner = Player::White}
  );
  board.add_piece(
    tile(1, 0), Piece{.kind = PieceKind::Ant, .owner = Player::Black}
  );
  board.add_piece(
    tile(1, -1), Piece{.kind = PieceKind::Queen, .owner = Player::Black}
  );
  board.add_piece(
    tile(0, 1), Piece{.kind = PieceKind::Queen, .owner = Player::Black}
  );
  board.add_piece(
    tile(0, 1), Piece{.kind = PieceKind::Beetle, .owner = Player::Black}
  );
  board.add_piece(
    tile(0, 1), Piece{.kind = PieceKind::Beetle, .owner = Player::Black}
  );

  const auto moves = destinations(
    board.moves_for_piece(tile(0, 0), board.get_top(tile(0, 0)))
  );
  EXPECT_TRUE(moves.contains(Coordinates{1, 0}));
}

TEST(BoardTest, PlacementAllowedNextToOwnBeetleOnEnemyPiece) {
  Board board;
  board.apply_move(place(0, 2, PieceKind::Queen), Player::White);
  board.apply_move(place(0, 0, PieceKind::Queen), Player::Black);
  board.apply_move(place(0, 0, PieceKind::Beetle), Player::White);

  EXPECT_TRUE(board.can_player_place_at(Player::White, tile(1, 0)));
}

TEST(BoardTest, PlacementRejectedNextToEnemyTopPiece) {
  Board board;
  board.apply_move(place(0, 2, PieceKind::Queen), Player::White);
  board.apply_move(place(0, 0, PieceKind::Queen), Player::Black);
  board.apply_move(place(0, 0, PieceKind::Beetle), Player::Black);

  EXPECT_FALSE(board.can_player_place_at(Player::White, tile(1, 0)));
}

TEST(BoardTest, CannotPlaceOnOccupiedTile) {
  Board board;
  board.apply_move(place(0, 0, PieceKind::Queen), Player::White);
  board.apply_move(place(0, 0, PieceKind::Beetle), Player::White);

  EXPECT_FALSE(board.can_player_place_at(Player::White, tile(0, 0)));
}

TEST(BoardTest, MovingBreaksHiveDetected) {
  Board board;
  board.apply_move(place(0, 0, PieceKind::Queen), Player::White);
  board.apply_move(place(1, 0, PieceKind::Ant), Player::Black);
  board.apply_move(place(-1, 0, PieceKind::Spider), Player::Black);

  EXPECT_TRUE(board.moving_breaks_hive(tile(0, 0)));
  EXPECT_FALSE(board.can_player_move(Player::White, tile(0, 0)));
}

TEST(BoardTest, StackingRevealsCoveredPiece) {
  Board board;
  board.apply_move(place(0, 0, PieceKind::Queen), Player::White);
  board.apply_move(place(0, 0, PieceKind::Beetle), Player::Black);

  ASSERT_EQ(board.stacks().at(0).pieces.size(), 2);
  EXPECT_EQ(
    board.get_top(tile(0, 0)),
    (Piece{.kind = PieceKind::Beetle, .owner = Player::Black})
  );
  EXPECT_EQ(
    board.get_top(tile(0, 0), tile(0, 0)),
    (Piece{.kind = PieceKind::Queen, .owner = Player::White})
  );
  EXPECT_FALSE(board.moving_breaks_hive(tile(0, 0)));
}

TEST(BoardTest, StacksAndTilesAreSorted) {
  Board board;
  board.apply_move(place(2, 0, PieceKind::Ant), Player::White);
  board.apply_move(place(0, 0, PieceKind::Queen), Player::Black);
  board.apply_move(place(0, 0, PieceKind::Beetle), Player::White);

  const auto stacks = board.stacks();
  ASSERT_EQ(stacks.size(), 2);
  EXPECT_EQ(stacks.at(0).ptr, tile(0, 0));
  ASSERT_EQ(stacks.at(0).pieces.size(), 2);
  EXPECT_EQ(
    stacks.at(0).pieces.at(0),
    (Piece{.kind = PieceKind::Queen, .owner = Player::Black})
  );
  EXPECT_EQ(
    stacks.at(0).pieces.at(1),
    (Piece{.kind = PieceKind::Beetle, .owner = Player::White})
  );
  EXPECT_EQ(stacks.at(1).ptr, tile(2, 0));

  EXPECT_EQ(board.occupied_tiles(), (std::vector{tile(0, 0), tile(2, 0)}));
}

TEST(BoardTest, SurroundingCountCountsOccupiedNeighbors) {
  Board board;
  board.apply_move(place(0, 0, PieceKind::Queen), Player::White);
  board.apply_move(place(0, 1, PieceKind::Ant), Player::Black);
  board.apply_move(place(-1, 1, PieceKind::Spider), Player::Black);
  board.apply_move(place(-1, 0, PieceKind::Beetle), Player::Black);
  board.apply_move(place(0, -1, PieceKind::Grasshopper), Player::Black);
  board.apply_move(place(1, -1, PieceKind::Spider), Player::Black);

  EXPECT_EQ(board.surrounding_count(tile(0, 0)), 5);
}

TEST(BoardTest, MovingWrongKindDoesNotMutateBoard) {
  Board board;
  board.apply_move(place(0, 0, PieceKind::Queen), Player::White);

  EXPECT_THROW(
    board.apply_move(move(0, 0, 1, 0, PieceKind::Ant), Player::White),
    IllegalMoveError
  );
  EXPECT_EQ(board.stacks().at(0).pieces.size(), 1);
  EXPECT_TRUE(board.is_empty(tile(1, 0)));
}

TEST(BoardTest, MovingFromEmptyTileThrows) {
  Board board;
  EXPECT_THROW(
    board.apply_move(move(5, 5, 1, 0, PieceKind::Queen), Player::White),
    IllegalMoveError
  );
}

TEST(BoardTest, PlacementWithExhaustedSupplyThrows) {
  Board board;
  board.apply_move(place(0, 0, PieceKind::Queen), Player::White);

  EXPECT_THROW(
    board.apply_move(place(1, 0, PieceKind::Queen), Player::White),
    IllegalMoveError
  );
}

TEST(BoardTest, GetTopOnEmptyTileThrows) {
  const Board board;
  EXPECT_THROW((void)board.get_top(tile(0, 0)), EmptyTileError);
}

TEST(BoardTest, RemovingFromEmptyTileThrows) {
  Board board;
  EXPECT_THROW(board.remove_piece(tile(0, 0)), EmptyTileError);
}
