#include "hive_fixtures.hpp"
#include <algorithm>
#include <array>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <gtest/gtest.h>
#include <hive/board.hpp>
#include <hive/game.hpp>
#include <hive/types.hpp>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace {

using namespace hive;
using test_support::NEIGHBORS;
using test_support::place;
using test_support::surrounded_queen_board;
using test_support::tile;
using test_support::turn_counts;

PieceKind piece_kind(std::string_view letter) {
  constexpr std::pair<std::string_view, PieceKind> TABLE[] = {
    {"Q", PieceKind::Queen},
    {"S", PieceKind::Spider},
    {"B", PieceKind::Beetle},
    {"G", PieceKind::Grasshopper},
    {"A", PieceKind::Ant},
  };
  for (const auto &[name, kind] : TABLE) {
    if (name == letter) {
      return kind;
    }
  }
  throw std::invalid_argument{"unknown piece letter in scripted moves"};
}

// Shared with the Python suite via test/fixtures/scripted_moves.txt.
std::vector<Move> load_scripted_moves() {
  const auto path = std::filesystem::path{TEST_FIXTURES_DIR} /
                    "scripted_moves.txt";
  std::ifstream file{path};
  if (!file.is_open()) {
    throw std::runtime_error{"cannot open scripted move corpus"};
  }

  std::vector<Move> moves;
  std::string line;
  while (std::getline(file, line)) {
    if (line.empty() || line.starts_with('#')) {
      continue;
    }

    std::istringstream fields{line};
    char op{};
    Coordinate p{};
    Coordinate q{};
    std::string piece;
    fields >> op >> p >> q >> piece;
    if (op != 'P') {
      throw std::runtime_error{"unsupported scripted move kind"};
    }
    moves.push_back(place(p, q, piece_kind(piece)));
  }
  return moves;
}

} // namespace

TEST(GameTest, InitialState) {
  const Game game;

  EXPECT_EQ(game.result(), GameResult::Ongoing);
  EXPECT_EQ(game.current_player(), Player::White);
  EXPECT_TRUE(game.board().is_empty());
  EXPECT_FALSE(game.is_over());
  EXPECT_FALSE(game.winner().has_value());
}

TEST(GameTest, EmptyBoardOpeningPlacement) {
  const Game game;

  EXPECT_TRUE(game.can_place(PieceKind::Queen));
  EXPECT_TRUE(game.can_place_at(tile(0, 0)));
  EXPECT_FALSE(game.can_place_at(tile(1, 0)));
  EXPECT_EQ(game.placement_targets(), (std::vector{tile(0, 0)}));
  EXPECT_TRUE(game.legal_moves().empty());
  EXPECT_FALSE(game.has_legal_move());
}

TEST(GameTest, SubmitRejectsPlacementAwayFromOrigin) {
  Game game;

  EXPECT_FALSE(game.submit(place(1, 0, PieceKind::Queen)));
  EXPECT_EQ(game.current_player(), Player::White);
  EXPECT_TRUE(game.board().is_empty());

  EXPECT_TRUE(game.submit(place(0, 0, PieceKind::Queen)));
  EXPECT_EQ(game.current_player(), Player::Black);
}

TEST(GameTest, ApplySwitchesPlayer) {
  Game game;
  game.apply(place(0, 0, PieceKind::Queen));

  EXPECT_EQ(game.current_player(), Player::Black);
  EXPECT_EQ(game.result(), GameResult::Ongoing);
}

TEST(GameTest, FirstPlacementAfterOpeningIsAvailable) {
  Game game;
  game.apply(place(0, 0, PieceKind::Queen));

  EXPECT_TRUE(game.can_place_at(tile(1, 0)));
  EXPECT_TRUE(game.can_place_at(tile(0, 1)));
  EXPECT_FALSE(game.can_place_at(tile(3, 3)));
  EXPECT_FALSE(game.placement_targets().empty());
  EXPECT_TRUE(game.has_legal_move());
  EXPECT_FALSE(game.legal_moves().empty());
}

TEST(GameTest, LaterPlacementAdjacentToEnemyIsRejected) {
  Game game;
  game.apply(place(0, 0, PieceKind::Queen));
  game.apply(place(1, 0, PieceKind::Queen));

  EXPECT_FALSE(game.submit(place(1, 1, PieceKind::Spider)));
  EXPECT_EQ(game.current_player(), Player::White);
  EXPECT_TRUE(game.submit(place(-1, 0, PieceKind::Spider)));
  EXPECT_EQ(game.current_player(), Player::Black);
}

TEST(GameTest, FirstPlacementMayTouchEnemy) {
  Game game;
  game.apply(place(0, 0, PieceKind::Queen));

  EXPECT_TRUE(game.submit(place(1, 0, PieceKind::Queen)));
}

TEST(GameTest, QueenMustBePlacedByFourthTurn) {
  Game game;
  game.apply(place(0, 0, PieceKind::Beetle));
  game.apply(place(1, 0, PieceKind::Grasshopper));
  game.apply(place(-1, 0, PieceKind::Beetle));
  game.apply(place(2, 0, PieceKind::Grasshopper));
  game.apply(place(-2, 0, PieceKind::Grasshopper));
  game.apply(place(3, 0, PieceKind::Beetle));

  EXPECT_TRUE(game.queen_required());
  EXPECT_FALSE(game.can_place(PieceKind::Grasshopper));
  EXPECT_FALSE(game.submit(place(-3, 0, PieceKind::Grasshopper)));
  EXPECT_TRUE(game.submit(place(-3, 0, PieceKind::Queen)));
}

TEST(GameTest, ScriptedPlacementSequenceFollowsRules) {
  Game game;
  const auto moves = load_scripted_moves();
  ASSERT_FALSE(moves.empty());

  for (const auto &move : moves) {
    EXPECT_TRUE(game.submit(move));
  }

  EXPECT_FALSE(game.is_over());
  EXPECT_EQ(game.current_player(), Player::Black);
  EXPECT_EQ(game.board().stacks().size(), moves.size());
}

TEST(GameTest, MovingLastPieceSurroundsEnemyQueen) {
  Board board;
  board.apply_move(place(0, 0, PieceKind::Queen), Player::Black);
  board.apply_move(place(1, 0, PieceKind::Queen), Player::White);
  board.apply_move(place(0, 1, PieceKind::Ant), Player::White);
  board.apply_move(place(-1, 1, PieceKind::Ant), Player::White);
  board.apply_move(place(-1, 0, PieceKind::Spider), Player::White);
  board.apply_move(place(0, -1, PieceKind::Beetle), Player::White);
  board.apply_move(place(2, -1, PieceKind::Beetle), Player::White);
  Game game(board, Player::White);

  EXPECT_TRUE(
    game.submit(make_move(tile(2, -1), tile(1, -1), PieceKind::Beetle))
  );

  EXPECT_EQ(game.result(), GameResult::WhiteWins);
}

TEST(GameTest, CloneIsIndependent) {
  Game game;
  game.apply(place(0, 0, PieceKind::Queen));

  auto copy = game.clone();
  ASSERT_TRUE(copy.submit(place(1, 0, PieceKind::Ant)));

  EXPECT_EQ(game.current_player(), Player::Black);
  EXPECT_TRUE(game.board().is_empty(tile(1, 0)));
  EXPECT_FALSE(copy.board().is_empty(tile(1, 0)));
}

TEST(GameTest, ResetRestoresOpeningState) {
  Game game;
  game.apply(place(0, 0, PieceKind::Queen));
  game.set_result(GameResult::BlackWins);

  game.reset();

  EXPECT_EQ(game.result(), GameResult::Ongoing);
  EXPECT_EQ(game.current_player(), Player::White);
  EXPECT_TRUE(game.board().is_empty());
  EXPECT_EQ(game.placement_targets(), (std::vector{tile(0, 0)}));
}

TEST(GameTest, SetResultOverridesOutcome) {
  Game game;

  game.set_result(GameResult::WhiteWins);
  EXPECT_TRUE(game.is_over());
  EXPECT_EQ(game.winner(), Player::White);

  game.set_result(GameResult::BlackWins);
  EXPECT_EQ(game.result(), GameResult::BlackWins);
  EXPECT_EQ(game.winner(), Player::Black);

  game.set_result(GameResult::Ongoing);
  EXPECT_FALSE(game.is_over());
  EXPECT_FALSE(game.winner().has_value());
}

TEST(GameTest, FromSnapshotRestoresBoardAndMetadata) {
  Board board;
  board.apply_move(place(0, 0, PieceKind::Queen), Player::White);
  board.apply_move(place(0, 0, PieceKind::Beetle), Player::Black);

  const auto game = Game::from_snapshot(
    GameSnapshot{
      .board = std::move(board),
      .current = Player::White,
      .result = GameResult::BlackWins,
      .turns = turn_counts(3, 2),
    }
  );

  EXPECT_EQ(game.current_player(), Player::White);
  EXPECT_EQ(game.result(), GameResult::BlackWins);
  EXPECT_EQ(game.turns_taken(Player::White), 3);
  EXPECT_EQ(game.turns_taken(Player::Black), 2);
  EXPECT_EQ(game.board().get_top(tile(0, 0)).owner, Player::Black);
  EXPECT_EQ(game.board().get_top(tile(0, 0)).kind, PieceKind::Beetle);
}

TEST(GameTest, FromSnapshotRestoresTurnLimit) {
  const auto game = Game::from_snapshot(
    GameSnapshot{
      .board = Board{},
      .current = Player::White,
      .result = GameResult::Ongoing,
      .turns = turn_counts(3, 2),
    }
  );

  EXPECT_TRUE(game.queen_required());
  EXPECT_TRUE(game.can_place(PieceKind::Queen));
  EXPECT_FALSE(game.can_place(PieceKind::Ant));
}

TEST(GameTest, CannotMoveBeforeQueenPlaced) {
  Game game;
  game.apply(place(0, 0, PieceKind::Ant));
  game.apply(place(1, 0, PieceKind::Ant));

  EXPECT_EQ(game.current_player(), Player::White);
  EXPECT_FALSE(game.can_move_from(tile(0, 0)));
  EXPECT_TRUE(game.moves_from(tile(0, 0)).empty());
}

TEST(GameTest, OpeningRestrictionIsNotEnforcedByApply) {
  Game game;
  game.apply(place(1, 0, PieceKind::Queen));

  EXPECT_EQ(game.current_player(), Player::Black);
  EXPECT_EQ(game.board().get_top(tile(1, 0)).owner, Player::White);
}

TEST(GameTest, LegalMovesAreSortedAndStable) {
  Game game;
  game.apply(place(0, 0, PieceKind::Queen));

  const auto first = game.legal_moves();
  const auto second = game.legal_moves();
  const auto supply = game.board().remaining(Player::Black);
  const auto available_kinds = static_cast<std::size_t>(std::ranges::count_if(
    supply, [](const auto &entry) { return entry.second > 0; }
  ));

  EXPECT_EQ(first, second);
  EXPECT_TRUE(std::ranges::is_sorted(first));
  EXPECT_EQ(first.size(), NEIGHBORS.size() * available_kinds);
  EXPECT_TRUE(std::ranges::all_of(first, [](const Move &move) {
    return std::holds_alternative<PlacePiece>(move);
  }));
}

TEST(GameTest, SubmitRejectsIllegalMove) {
  Game game;
  game.apply(place(0, 0, PieceKind::Queen));
  game.apply(place(1, 0, PieceKind::Queen));

  EXPECT_FALSE(
    game.submit(make_move(tile(0, 0), tile(2, 0), PieceKind::Queen))
  );
  EXPECT_EQ(game.current_player(), Player::White);
}

TEST(GameTest, QueenSurroundedMeansOpponentWins) {
  const auto board = surrounded_queen_board(Player::White);
  const Game game(board);

  EXPECT_TRUE(game.is_over());
  EXPECT_EQ(game.result(), GameResult::BlackWins);
  EXPECT_EQ(game.winner(), Player::Black);
}

TEST(GameTest, BlackQueenSurroundedMeansWhiteWins) {
  const auto board = surrounded_queen_board(Player::Black);
  const Game game(board);

  EXPECT_TRUE(game.is_over());
  EXPECT_EQ(game.result(), GameResult::WhiteWins);
  EXPECT_EQ(game.winner(), Player::White);
}

TEST(GameTest, QueenPosition) {
  const auto board = surrounded_queen_board(Player::White);
  const Game game(board);

  EXPECT_EQ(game.queen_position(Player::White), tile(0, 0));
  EXPECT_FALSE(game.queen_position(Player::Black).has_value());
}

TEST(GameTest, PassIfStuckOnEmptyBoard) {
  Game game;
  EXPECT_FALSE(game.pass_if_stuck());
  EXPECT_EQ(game.current_player(), Player::White);
}

TEST(GameTest, PassIfStuckWhenLegalMovesExist) {
  Game game;
  game.apply(place(0, 0, PieceKind::Queen));

  EXPECT_FALSE(game.pass_if_stuck());
  EXPECT_EQ(game.current_player(), Player::Black);
}

TEST(GameTest, PassIfStuckSwitchesPlayer) {
  Game game{test_support::covered_white_board(true), Player::White};
  ASSERT_FALSE(game.is_over());
  ASSERT_FALSE(game.has_legal_move());

  EXPECT_TRUE(game.pass_if_stuck());
  EXPECT_EQ(game.current_player(), Player::Black);
}

TEST(GameTest, WedgedQueenIsNotMovable) {
  Board board;
  board.apply_move(place(0, 0, PieceKind::Queen), Player::White);
  const std::array<TilePointer, 5> blockers{
    tile(0, 1),
    tile(-1, 1),
    tile(-1, 0),
    tile(0, -1),
    tile(1, -1),
  };
  const std::array<PieceKind, 5> kinds{
    PieceKind::Ant,
    PieceKind::Ant,
    PieceKind::Spider,
    PieceKind::Spider,
    PieceKind::Beetle,
  };
  for (std::size_t i = 0; i < blockers.size(); ++i) {
    board.apply_move(
      make_placement(blockers.at(i), kinds.at(i)), Player::Black
    );
  }

  const Game game(board, Player::White);

  EXPECT_TRUE(game.moves_from(tile(0, 0)).empty());
  EXPECT_FALSE(game.can_move_from(tile(0, 0)));
  EXPECT_TRUE(game.movable_tiles().empty());
}
