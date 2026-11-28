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
