#include <gtest/gtest.h>
#include <hive/types.h>
#include <memory>
#include <optional>
#include <proto/message.h>
#include <server/lobby.h>
#include <string>
#include <utility>
#include <vector>

namespace {

class FakeClient : public server::Client {
public:
  void send(const proto::Message &message) override {
    messages_.push_back(message);
  }

  [[nodiscard]] const std::vector<proto::Message> &messages() const {
    return messages_;
  }

private:
  std::vector<proto::Message> messages_;
};

using FakeClientPtr = std::shared_ptr<FakeClient>;

FakeClientPtr make_client() { return std::make_shared<FakeClient>(); }

proto::Login login(const std::string &nick, const std::string &lobby = "demo") {
  return proto::Login{.nick = nick, .lobby = lobby};
}

proto::Message waiting() {
  return proto::Message{proto::LobbyStatus{
      .state = proto::LobbyState::Waiting,
      .position = std::nullopt,
  }};
}

proto::Message start(hive::Player color, const std::string &opponent) {
  return proto::Message{proto::GameStart{.color = color, .opponent = opponent}};
}

proto::Message rejection(proto::RejectCode code) {
  return proto::Message{proto::Reject{.code = code}};
}

proto::Message listing(std::vector<proto::LobbyEntry> entries) {
  return proto::Message{proto::LobbyList{.entries = std::move(entries)}};
}

} // namespace

TEST(LobbyManagerTest, FirstLoginWaitsForOpponent) {
  server::LobbyManager lobbies;
  const auto alice = make_client();

  lobbies.handle_login(alice, login("alice"));

  ASSERT_EQ(alice->messages().size(), 1);
  EXPECT_EQ(alice->messages().at(0), waiting());
}

TEST(LobbyManagerTest, SecondLoginStartsGameForBothPlayers) {
  server::LobbyManager lobbies;
  const auto alice = make_client();
  const auto bob = make_client();

  lobbies.handle_login(alice, login("alice"));
  lobbies.handle_login(bob, login("bob"));

  ASSERT_EQ(alice->messages().size(), 2);
  EXPECT_EQ(alice->messages().at(1), start(hive::Player::White, "bob"));

  ASSERT_EQ(bob->messages().size(), 1);
  EXPECT_EQ(bob->messages().at(0), start(hive::Player::Black, "alice"));
}

TEST(LobbyManagerTest, ThirdLoginIsRejected) {
  server::LobbyManager lobbies;
  const auto alice = make_client();
  const auto bob = make_client();
  const auto carol = make_client();

  lobbies.handle_login(alice, login("alice"));
  lobbies.handle_login(bob, login("bob"));
  lobbies.handle_login(carol, login("carol"));

  ASSERT_EQ(carol->messages().size(), 1);
  EXPECT_EQ(carol->messages().at(0), rejection(proto::RejectCode::BadState));
}

TEST(LobbyManagerTest, LobbiesAreIndependent) {
  server::LobbyManager lobbies;
  const auto alice = make_client();
  const auto bob = make_client();

  lobbies.handle_login(alice, login("alice", "first"));
  lobbies.handle_login(bob, login("bob", "second"));

  ASSERT_EQ(alice->messages().size(), 1);
  EXPECT_EQ(alice->messages().at(0), waiting());
  ASSERT_EQ(bob->messages().size(), 1);
  EXPECT_EQ(bob->messages().at(0), waiting());
}

TEST(LobbyManagerTest, LeavingWaitingLobbyFreesIt) {
  server::LobbyManager lobbies;
  const auto alice = make_client();
  const auto bob = make_client();

  lobbies.handle_login(alice, login("alice"));
  lobbies.handle_leave(*alice);
  lobbies.handle_login(bob, login("bob"));

  ASSERT_EQ(bob->messages().size(), 1);
  EXPECT_EQ(bob->messages().at(0), waiting());
}

TEST(LobbyManagerTest, LeavingActiveGameForfeitsToOpponent) {
  server::LobbyManager lobbies;
  const auto alice = make_client();
  const auto bob = make_client();

  lobbies.handle_login(alice, login("alice"));
  lobbies.handle_login(bob, login("bob"));
  lobbies.handle_leave(*bob);

  const proto::Message expected{proto::GameOver{
      .winner = hive::Player::White,
      .reason = proto::EndReason::Forfeit,
  }};

  ASSERT_EQ(alice->messages().size(), 3);
  EXPECT_EQ(alice->messages().at(2), expected);
}

TEST(LobbyManagerTest, ListWithoutLobbiesReturnsEmptyListing) {
  server::LobbyManager lobbies;
  const auto alice = make_client();

  lobbies.handle_list(alice);

  ASSERT_EQ(alice->messages().size(), 1);
  EXPECT_EQ(alice->messages().at(0), listing({}));
}

TEST(LobbyManagerTest, ListShowsWaitingLobbiesWithOccupants) {
  server::LobbyManager lobbies;
  const auto alice = make_client();
  const auto bob = make_client();
  const auto lister = make_client();

  lobbies.handle_login(alice, login("alice", "alpha"));
  lobbies.handle_login(bob, login("bob", "beta"));
  lobbies.handle_list(lister);

  ASSERT_EQ(lister->messages().size(), 1);
  EXPECT_EQ(
      lister->messages().at(0),
      listing({
          {.name = "alpha", .occupants = 1},
          {.name = "beta", .occupants = 1},
      })
  );
}

TEST(LobbyManagerTest, ListOmitsStartedLobbies) {
  server::LobbyManager lobbies;
  const auto alice = make_client();
  const auto bob = make_client();
  const auto carol = make_client();
  const auto lister = make_client();

  lobbies.handle_login(alice, login("alice", "played"));
  lobbies.handle_login(bob, login("bob", "played"));
  lobbies.handle_login(carol, login("carol", "waiting"));
  lobbies.handle_list(lister);

  ASSERT_EQ(lister->messages().size(), 1);
  EXPECT_EQ(
      lister->messages().at(0),
      listing({
          {.name = "waiting", .occupants = 1},
      })
  );
}

TEST(LobbyManagerTest, DuplicateLoginIsRejected) {
  server::LobbyManager lobbies;
  const auto alice = make_client();

  lobbies.handle_login(alice, login("alice"));
  lobbies.handle_login(alice, login("alice"));

  ASSERT_EQ(alice->messages().size(), 2);
  EXPECT_EQ(alice->messages().at(1), rejection(proto::RejectCode::BadState));
}

namespace {

proto::Message place_message(hive::TilePointer pos, hive::PieceKind piece) {
  return proto::Message{proto::Place{.pos = pos, .piece = piece}};
}

proto::Message game_over(hive::Player winner, proto::EndReason reason) {
  return proto::Message{proto::GameOver{.winner = winner, .reason = reason}};
}

struct Table {
  server::LobbyManager lobbies;
  FakeClientPtr white = make_client();
  FakeClientPtr black = make_client();

  Table() {
    lobbies.handle_login(white, login("alice"));
    lobbies.handle_login(black, login("bob"));
  }
};

} // namespace

TEST(LobbyPlayTest, AcceptedPlacementIsEchoedToBothPlayers) {
  Table table;
  const auto queen = place_message({0, 0}, hive::PieceKind::Queen);

  table.lobbies.handle_place(table.white, std::get<proto::Place>(queen));

  ASSERT_EQ(table.white->messages().size(), 3);
  EXPECT_EQ(table.white->messages().at(2), queen);
  ASSERT_EQ(table.black->messages().size(), 2);
  EXPECT_EQ(table.black->messages().at(1), queen);
}

TEST(LobbyPlayTest, PlayingOutOfTurnIsRejected) {
  Table table;

  table.lobbies.handle_place(
      table.black, proto::Place{.pos = {0, 0}, .piece = hive::PieceKind::Queen}
  );

  ASSERT_EQ(table.black->messages().size(), 2);
  EXPECT_EQ(
      table.black->messages().at(1), rejection(proto::RejectCode::NotYourTurn)
  );
}

TEST(LobbyPlayTest, IllegalPlacementIsRejectedWithoutRelay) {
  Table table;

  table.lobbies.handle_place(
      table.white, proto::Place{.pos = {1, 0}, .piece = hive::PieceKind::Queen}
  );

  ASSERT_EQ(table.white->messages().size(), 3);
  EXPECT_EQ(
      table.white->messages().at(2), rejection(proto::RejectCode::IllegalMove)
  );
  EXPECT_EQ(table.black->messages().size(), 1);
}

TEST(LobbyPlayTest, MovingFromEmptyTileIsIllegal) {
  Table table;

  table.lobbies.handle_move(
      table.white,
      proto::Move{.from = {0, 0}, .to = {1, 0}, .piece = hive::PieceKind::Ant}
  );

  EXPECT_EQ(
      table.white->messages().at(2), rejection(proto::RejectCode::IllegalMove)
  );
}

TEST(LobbyPlayTest, PlayingBeforeGameStartsIsRejected) {
  server::LobbyManager lobbies;
  const auto alice = make_client();
  lobbies.handle_login(alice, login("alice"));

  lobbies.handle_place(
      alice, proto::Place{.pos = {0, 0}, .piece = hive::PieceKind::Queen}
  );

  ASSERT_EQ(alice->messages().size(), 2);
  EXPECT_EQ(alice->messages().at(1), rejection(proto::RejectCode::BadState));
}

TEST(LobbyPlayTest, SurroundingQueenSendsGameOverAfterEcho) {
  Table table;
  const auto script = std::vector<std::pair<bool, proto::Message>>{
      {true, place_message({0, 0}, hive::PieceKind::Queen)},
      {false, place_message({1, 0}, hive::PieceKind::Queen)},
      {true, place_message({1, 1}, hive::PieceKind::Spider)},
      {false, place_message({2, 0}, hive::PieceKind::Ant)},
      {true, place_message({0, 1}, hive::PieceKind::Beetle)},
      {false, place_message({2, -1}, hive::PieceKind::Ant)},
      {true, place_message({1, -1}, hive::PieceKind::Ant)},
  };

  for (const auto &[is_white, message] : script) {
    const auto &sender = is_white ? table.white : table.black;
    table.lobbies.handle_place(sender, std::get<proto::Place>(message));
  }

  const auto over = game_over(hive::Player::White, proto::EndReason::Surround);
  EXPECT_EQ(table.white->messages().back(), over);
  EXPECT_EQ(table.black->messages().back(), over);
}

TEST(LobbyPlayTest, LeavingFinishedGameDoesNotForfeitAgain) {
  Table table;
  table.lobbies.handle_place(
      table.white, proto::Place{.pos = {0, 0}, .piece = hive::PieceKind::Queen}
  );
  table.lobbies.handle_place(
      table.black, proto::Place{.pos = {1, 0}, .piece = hive::PieceKind::Queen}
  );
  table.lobbies.handle_place(
      table.white, proto::Place{.pos = {1, 1}, .piece = hive::PieceKind::Spider}
  );
  table.lobbies.handle_place(
      table.black, proto::Place{.pos = {2, 0}, .piece = hive::PieceKind::Ant}
  );
  table.lobbies.handle_place(
      table.white, proto::Place{.pos = {0, 1}, .piece = hive::PieceKind::Beetle}
  );
  table.lobbies.handle_place(
      table.black, proto::Place{.pos = {2, -1}, .piece = hive::PieceKind::Ant}
  );
  table.lobbies.handle_place(
      table.white, proto::Place{.pos = {1, -1}, .piece = hive::PieceKind::Ant}
  );
  const auto black_messages = table.black->messages().size();

  table.lobbies.handle_leave(*table.white);

  EXPECT_EQ(table.black->messages().size(), black_messages);
}

namespace {

void play_scripted_game_to_surround(Table &table) {
  table.lobbies.handle_place(
      table.white, proto::Place{.pos = {0, 0}, .piece = hive::PieceKind::Queen}
  );
  table.lobbies.handle_place(
      table.black, proto::Place{.pos = {1, 0}, .piece = hive::PieceKind::Queen}
  );
  table.lobbies.handle_place(
      table.white, proto::Place{.pos = {1, 1}, .piece = hive::PieceKind::Spider}
  );
  table.lobbies.handle_place(
      table.black, proto::Place{.pos = {2, 0}, .piece = hive::PieceKind::Ant}
  );
  table.lobbies.handle_place(
      table.white, proto::Place{.pos = {0, 1}, .piece = hive::PieceKind::Beetle}
  );
  table.lobbies.handle_place(
      table.black, proto::Place{.pos = {2, -1}, .piece = hive::PieceKind::Ant}
  );
  table.lobbies.handle_place(
      table.white, proto::Place{.pos = {1, -1}, .piece = hive::PieceKind::Ant}
  );
}

// White has placed its whole supply and every white piece is covered by a
// black one, so after Black's next move White has no legal action and must
// pass.
hive::Game white_stuck_game() {
  constexpr std::array<hive::PieceKind, 9> kinds{
      hive::PieceKind::Queen,
      hive::PieceKind::Grasshopper,
      hive::PieceKind::Grasshopper,
      hive::PieceKind::Beetle,
      hive::PieceKind::Beetle,
      hive::PieceKind::Spider,
      hive::PieceKind::Spider,
      hive::PieceKind::Ant,
      hive::PieceKind::Ant,
  };
  hive::Board board;
  for (std::size_t i = 0; i < kinds.size(); ++i) {
    const hive::TilePointer tile{static_cast<hive::Coordinate>(i * 2), 0};
    board.apply_move(
        hive::make_placement(tile, kinds.at(i)), hive::Player::White
    );
    if (i + 1 < kinds.size()) {
      board.apply_move(
          hive::make_placement(tile, kinds.at(i)), hive::Player::Black
      );
    }
  }
  return hive::Game(board, hive::Player::Black);
}

} // namespace

TEST(LobbyPlayTest, StuckPlayerPassesAfterOpponentMove) {
  server::LobbyManager lobbies{[] { return white_stuck_game(); }};
  const auto white = make_client();
  const auto black = make_client();
  lobbies.handle_login(white, login("alice"));
  lobbies.handle_login(black, login("bob"));

  lobbies.handle_place(
      black, proto::Place{.pos = {-1, 0}, .piece = hive::PieceKind::Ant}
  );
  lobbies.handle_place(
      white, proto::Place{.pos = {-2, 0}, .piece = hive::PieceKind::Ant}
  );

  EXPECT_EQ(
      white->messages().back(), rejection(proto::RejectCode::NotYourTurn)
  );
}

TEST(LobbyPlayTest, PlayingAfterGameOverIsRejected) {
  Table table;
  play_scripted_game_to_surround(table);

  table.lobbies.handle_place(
      table.white, proto::Place{.pos = {-1, 0}, .piece = hive::PieceKind::Ant}
  );

  EXPECT_EQ(
      table.white->messages().back(), rejection(proto::RejectCode::BadState)
  );
}

TEST(LobbyPlayTest, PlayingAfterLeavingIsRejected) {
  Table table;
  table.lobbies.handle_leave(*table.black);

  table.lobbies.handle_place(
      table.white, proto::Place{.pos = {0, 0}, .piece = hive::PieceKind::Queen}
  );

  EXPECT_EQ(
      table.white->messages().back(), rejection(proto::RejectCode::BadState)
  );
}

TEST(LobbyPlayTest, MovingWithWrongPieceKindIsIllegal) {
  Table table;
  table.lobbies.handle_place(
      table.white, proto::Place{.pos = {0, 0}, .piece = hive::PieceKind::Queen}
  );
  table.lobbies.handle_place(
      table.black, proto::Place{.pos = {1, 0}, .piece = hive::PieceKind::Queen}
  );

  table.lobbies.handle_move(
      table.white,
      proto::Move{.from = {0, 0}, .to = {-1, 0}, .piece = hive::PieceKind::Ant}
  );

  EXPECT_EQ(
      table.white->messages().back(), rejection(proto::RejectCode::IllegalMove)
  );
}

TEST(LobbyPlayTest, MovingAnotherPlayersPieceIsIllegal) {
  Table table;
  table.lobbies.handle_place(
      table.white, proto::Place{.pos = {0, 0}, .piece = hive::PieceKind::Queen}
  );
  table.lobbies.handle_place(
      table.black, proto::Place{.pos = {1, 0}, .piece = hive::PieceKind::Queen}
  );

  table.lobbies.handle_move(
      table.white,
      proto::Move{.from = {1, 0}, .to = {2, 0}, .piece = hive::PieceKind::Queen}
  );

  EXPECT_EQ(
      table.white->messages().back(), rejection(proto::RejectCode::IllegalMove)
  );
}

TEST(LobbyPlayTest, ForfeitFreesLeftoverPlayerToJoinAnotherLobby) {
  Table table;
  table.lobbies.handle_leave(*table.black);
  const auto carol = make_client();

  table.lobbies.handle_login(table.white, login("alice", "fresh"));
  table.lobbies.handle_login(carol, login("carol", "fresh"));

  EXPECT_EQ(
      table.white->messages().back(), start(hive::Player::White, "carol")
  );
}

TEST(LobbyPlayTest, FinishedLobbyNameCanBeReusedAfterBothLeave) {
  Table table;
  play_scripted_game_to_surround(table);
  table.lobbies.handle_leave(*table.white);
  table.lobbies.handle_leave(*table.black);
  const auto carol = make_client();

  table.lobbies.handle_login(carol, login("carol"));

  EXPECT_EQ(carol->messages().back(), waiting());
}
