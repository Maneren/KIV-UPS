#include "fake_connection.hpp"
#include "hive_fixtures.hpp"
#include <chrono>
#include <cstddef>
#include <gtest/gtest.h>
#include <hive/game.hpp>
#include <hive/types.hpp>
#include <memory>
#include <optional>
#include <proto/message.hpp>
#include <server/clock.hpp>
#include <server/connection.hpp>
#include <server/lobby.hpp>
#include <string>
#include <type_traits>
#include <unordered_map>
#include <utility>
#include <utils/serde.hpp>
#include <variant>
#include <vector>

namespace {

using Seat = test_support::FakeConnection;
using SeatPtr = test_support::FakeConnectionPtr;
using server::TimePoint;

const TimePoint T0{};
constexpr auto GRACE = server::LobbyManager::RECONNECT_GRACE;

SeatPtr make_seat() { return test_support::make_connection(); }

// Records every delivery the lobby requests, so tests can inspect what each
// seat would receive.
class Lobbies {
public:
  explicit Lobbies(
    server::LobbyManager::GameFactory make_game = [] { return hive::Game{}; }
  )
      : manager_(std::move(make_game)) {}

  void handle_login(const SeatPtr &seat, const proto::Login &login) {
    record(manager_.handle_login(seat, login));
  }

  void handle_place(const SeatPtr &seat, const proto::Place &place) {
    record(manager_.handle_place(seat, place));
  }

  void handle_move(const SeatPtr &seat, const proto::Move &move) {
    record(manager_.handle_move(seat, move));
  }

  void
  handle_reconnect(const SeatPtr &seat, const proto::Reconnect &reconnect) {
    auto outcome = manager_.handle_reconnect(seat, reconnect);
    if (outcome.superseded) {
      outcome.superseded->close();
    }
    record(std::move(outcome.deliveries));
  }

  void handle_rematch(const SeatPtr &seat) {
    record(manager_.handle_rematch(seat));
  }

  void handle_forfeit(const SeatPtr &seat) {
    record(manager_.handle_forfeit(seat));
  }

  void handle_leave(const SeatPtr &seat) {
    record(manager_.handle_leave(seat));
  }

  void handle_disconnect(const SeatPtr &seat, TimePoint now = T0) {
    // Disconnect notifications are part of the requirements, but the manager
    // currently drops them. Accept either signature so the test can go red
    // without breaking compilation of the rest of the suite.
    record_disconnect([&] { return manager_.handle_disconnect(seat, now); });
  }

  void expire_disconnected(TimePoint now = T0) {
    record(manager_.expire_disconnected(now));
  }

  void handle_list(const SeatPtr &seat) { record(manager_.handle_list(seat)); }

  void set_player_count_limit(std::size_t limit) {
    manager_.set_player_count_limit(limit);
  }

  void set_lobby_count_limit(std::size_t limit) {
    manager_.set_lobby_count_limit(limit);
  }

  [[nodiscard]] std::vector<proto::Message>
  messages_for(const SeatPtr &seat) const {
    std::vector<proto::Message> out;
    for (const auto &delivery : log_) {
      if (delivery.recipient == seat) {
        out.push_back(delivery.message);
      }
    }
    return out;
  }

  // Messages delivered to `seat` since the previous call, independent of
  // messages sent to other seats.
  [[nodiscard]] std::vector<proto::Message> take_new(const SeatPtr &seat) {
    std::vector<proto::Message> out;
    auto &cursor = cursors_[seat.get()];
    for (; cursor < log_.size(); ++cursor) {
      if (log_.at(cursor).recipient == seat) {
        out.push_back(log_.at(cursor).message);
      }
    }
    return out;
  }

private:
  template <typename Call> void record_disconnect(Call &&call) {
    using Result = std::invoke_result_t<Call>;
    if constexpr (std::is_void_v<Result>) {
      std::forward<Call>(call)();
    } else {
      record(std::forward<Call>(call)());
    }
  }

  void record(server::Deliveries deliveries) {
    for (auto &delivery : deliveries) {
      EXPECT_NE(delivery.recipient, nullptr);
      log_.push_back(std::move(delivery));
    }
  }

  server::LobbyManager manager_;
  server::Deliveries log_;
  std::unordered_map<const server::Connection *, std::size_t> cursors_;
};

proto::Login login(const std::string &nick, const std::string &lobby = "demo") {
  return proto::Login{.nick = nick, .lobby = lobby};
}

proto::Reconnect
reconnect(const std::string &nick, const std::string &lobby = "demo") {
  return proto::Reconnect{.nick = nick, .lobby = lobby};
}

proto::Message waiting() {
  return proto::LobbyStatus{
    .state = proto::LobbyState::Waiting,
    .position = std::nullopt,
  };
}

proto::Message queued(unsigned position) {
  return proto::LobbyStatus{
    .state = proto::LobbyState::Queued,
    .position = position,
  };
}

proto::Message promoted() {
  return proto::LobbyStatus{
    .state = proto::LobbyState::Promoted,
    .position = std::nullopt,
  };
}

proto::Message start(hive::Player color, const std::string &opponent) {
  return proto::GameStart{.color = color, .opponent = opponent};
}

proto::Message rejection(proto::RejectCode code) {
  return proto::Reject{.code = code};
}

proto::Message listing(std::vector<proto::LobbyEntry> entries) {
  return proto::LobbyList{.entries = std::move(entries)};
}

proto::Message ack() { return proto::Ack{}; }

} // namespace

TEST(LobbyManagerTest, FirstLoginWaitsForOpponent) {
  Lobbies lobbies;
  const auto alice = make_seat();

  lobbies.handle_login(alice, login("alice"));

  EXPECT_EQ(lobbies.messages_for(alice), std::vector{waiting()});
}

TEST(LobbyManagerTest, SecondLoginStartsGameForBothPlayers) {
  Lobbies lobbies;
  const auto alice = make_seat();
  const auto bob = make_seat();

  lobbies.handle_login(alice, login("alice"));
  lobbies.handle_login(bob, login("bob"));

  EXPECT_EQ(
    lobbies.messages_for(alice),
    (std::vector{waiting(), start(hive::Player::White, "bob")})
  );
  EXPECT_EQ(
    lobbies.messages_for(bob), std::vector{start(hive::Player::Black, "alice")}
  );
}

TEST(LobbyManagerTest, ThirdLoginIsQueued) {
  Lobbies lobbies;
  const auto alice = make_seat();
  const auto bob = make_seat();
  const auto carol = make_seat();

  lobbies.handle_login(alice, login("alice"));
  lobbies.handle_login(bob, login("bob"));
  lobbies.handle_login(carol, login("carol"));

  EXPECT_EQ(lobbies.messages_for(carol), std::vector{queued(1)});
}

TEST(LobbyManagerTest, QueuedPlayersReceiveSequentialPositions) {
  Lobbies lobbies;
  const auto alice = make_seat();
  const auto bob = make_seat();
  const auto carol = make_seat();
  const auto dave = make_seat();

  lobbies.handle_login(alice, login("alice"));
  lobbies.handle_login(bob, login("bob"));
  lobbies.handle_login(carol, login("carol"));
  lobbies.handle_login(dave, login("dave"));

  EXPECT_EQ(lobbies.messages_for(carol), std::vector{queued(1)});
  EXPECT_EQ(lobbies.messages_for(dave), std::vector{queued(2)});
}

TEST(LobbyManagerTest, QueuedPlayerIsPromotedWhenSeatOpens) {
  Lobbies lobbies;
  const auto alice = make_seat();
  const auto bob = make_seat();
  const auto carol = make_seat();

  lobbies.handle_login(alice, login("alice"));
  lobbies.handle_login(bob, login("bob"));
  lobbies.handle_login(carol, login("carol"));

  lobbies.handle_leave(bob);
  lobbies.handle_rematch(alice);

  EXPECT_EQ(
    lobbies.take_new(carol),
    (std::vector{queued(1), promoted(), start(hive::Player::Black, "alice")})
  );
  EXPECT_EQ(
    lobbies.take_new(alice).back(), start(hive::Player::White, "carol")
  );
}

TEST(LobbyManagerTest, QueuePositionsExceedTwoDigits) {
  Lobbies lobbies;
  lobbies.handle_login(make_seat(), login("alice"));
  lobbies.handle_login(make_seat(), login("bob"));

  SeatPtr last;
  for (unsigned i = 1; i <= 100; ++i) {
    last = make_seat();
    lobbies.handle_login(last, login("user" + std::to_string(i)));
  }

  EXPECT_EQ(lobbies.messages_for(last), std::vector{queued(100)});
}

TEST(LobbyManagerTest, LeavingQueueRenumbersFollowingPlayers) {
  Lobbies lobbies;
  const auto alice = make_seat();
  const auto bob = make_seat();
  const auto carol = make_seat();
  const auto dave = make_seat();

  lobbies.handle_login(alice, login("alice"));
  lobbies.handle_login(bob, login("bob"));
  lobbies.handle_login(carol, login("carol"));
  lobbies.handle_login(dave, login("dave"));

  lobbies.handle_leave(carol);

  EXPECT_EQ(lobbies.take_new(dave).back(), queued(1));
  EXPECT_EQ(lobbies.messages_for(carol), (std::vector{queued(1), ack()}));
}

TEST(LobbyManagerTest, QueuedPlayerCanReconnect) {
  Lobbies lobbies;
  const auto alice = make_seat();
  const auto bob = make_seat();
  const auto carol = make_seat();

  lobbies.handle_login(alice, login("alice"));
  lobbies.handle_login(bob, login("bob"));
  lobbies.handle_login(carol, login("carol"));
  lobbies.handle_disconnect(carol, T0);

  const auto carol_again = make_seat();
  lobbies.handle_reconnect(carol_again, reconnect("carol"));

  EXPECT_EQ(lobbies.messages_for(carol_again), std::vector{queued(1)});
}

TEST(LobbyManagerTest, ExpiredQueuedPlayerRenumbersFollowingPlayers) {
  Lobbies lobbies;
  const auto alice = make_seat();
  const auto bob = make_seat();
  const auto carol = make_seat();
  const auto dave = make_seat();

  lobbies.handle_login(alice, login("alice"));
  lobbies.handle_login(bob, login("bob"));
  lobbies.handle_login(carol, login("carol"));
  lobbies.handle_login(dave, login("dave"));
  lobbies.handle_disconnect(carol, T0);
  lobbies.expire_disconnected(T0 + GRACE);

  EXPECT_EQ(lobbies.take_new(dave).back(), queued(1));
}

TEST(LobbyManagerTest, StrandedQueueFormsNewLobbyWhenAllMembersLeave) {
  Lobbies lobbies;
  const auto alice = make_seat();
  const auto bob = make_seat();
  const auto carol = make_seat();
  const auto dave = make_seat();

  lobbies.handle_login(alice, login("alice"));
  lobbies.handle_login(bob, login("bob"));
  lobbies.handle_login(carol, login("carol"));
  lobbies.handle_login(dave, login("dave"));

  lobbies.handle_leave(bob);
  lobbies.handle_leave(alice);

  EXPECT_EQ(lobbies.take_new(carol).back(), start(hive::Player::White, "dave"));
  EXPECT_EQ(lobbies.take_new(dave).back(), start(hive::Player::Black, "carol"));
}

TEST(LobbyManagerTest, StrandedQueuePromotesToWaitingWhenAlone) {
  Lobbies lobbies;
  const auto alice = make_seat();
  const auto bob = make_seat();
  const auto carol = make_seat();

  lobbies.handle_login(alice, login("alice"));
  lobbies.handle_login(bob, login("bob"));
  lobbies.handle_login(carol, login("carol"));

  lobbies.handle_leave(bob);
  lobbies.handle_leave(alice);

  EXPECT_EQ(lobbies.take_new(carol).back(), waiting());
}

TEST(LobbyManagerTest, LobbiesAreIndependent) {
  Lobbies lobbies;
  const auto alice = make_seat();
  const auto bob = make_seat();

  lobbies.handle_login(alice, login("alice", "first"));
  lobbies.handle_login(bob, login("bob", "second"));

  EXPECT_EQ(lobbies.messages_for(alice), std::vector{waiting()});
  EXPECT_EQ(lobbies.messages_for(bob), std::vector{waiting()});
}

TEST(LobbyManagerTest, LeavingWaitingLobbyFreesIt) {
  Lobbies lobbies;
  const auto alice = make_seat();
  const auto bob = make_seat();

  lobbies.handle_login(alice, login("alice"));
  lobbies.handle_leave(alice);
  lobbies.handle_login(bob, login("bob"));

  EXPECT_EQ(lobbies.messages_for(bob), std::vector{waiting()});
}

TEST(LobbyManagerTest, LeavingActiveGameForfeitsToOpponentAndAcksLeaver) {
  Lobbies lobbies;
  const auto alice = make_seat();
  const auto bob = make_seat();

  lobbies.handle_login(alice, login("alice"));
  lobbies.handle_login(bob, login("bob"));
  lobbies.handle_leave(bob);

  const proto::Message forfeit{proto::GameOver{
    .winner = hive::Player::White,
    .reason = proto::EndReason::Disconnect,
  }};

  EXPECT_EQ(
    lobbies.messages_for(alice),
    (std::vector{
      waiting(),
      start(hive::Player::White, "bob"),
      forfeit,
    })
  );
  EXPECT_EQ(
    lobbies.messages_for(bob),
    (std::vector{start(hive::Player::Black, "alice"), ack()})
  );
}

TEST(LobbyManagerTest, LeavingWaitingLobbyIsAcked) {
  Lobbies lobbies;
  const auto alice = make_seat();

  lobbies.handle_login(alice, login("alice"));
  lobbies.handle_leave(alice);

  EXPECT_EQ(lobbies.messages_for(alice), (std::vector{waiting(), ack()}));
}

TEST(LobbyManagerTest, LeavingWithoutLobbyIsAcked) {
  Lobbies lobbies;
  const auto alice = make_seat();

  lobbies.handle_leave(alice);

  EXPECT_EQ(lobbies.messages_for(alice), std::vector{ack()});
}

TEST(LobbyManagerTest, DisconnectKeepsGameUntilGraceExpires) {
  Lobbies lobbies;
  const auto alice = make_seat();
  const auto bob = make_seat();

  lobbies.handle_login(alice, login("alice"));
  lobbies.handle_login(bob, login("bob"));
  lobbies.handle_disconnect(bob, T0);

  EXPECT_EQ(
    lobbies.messages_for(bob), std::vector{start(hive::Player::Black, "alice")}
  );
  const auto after_disconnect = lobbies.take_new(alice);
  ASSERT_EQ(after_disconnect.size(), 3);
  EXPECT_EQ(serde::serialize(after_disconnect.back()), "HIVE OPPONENT AWAY\n");
  lobbies.expire_disconnected(T0 + GRACE - std::chrono::milliseconds(1));
  EXPECT_TRUE(lobbies.take_new(alice).empty());
}

TEST(LobbyManagerTest, ReconnectWithinGraceNotifiesSurvivor) {
  Lobbies lobbies;
  const auto alice = make_seat();
  const auto bob = make_seat();

  lobbies.handle_login(alice, login("alice"));
  lobbies.handle_login(bob, login("bob"));
  lobbies.handle_disconnect(bob, T0);
  (void)lobbies.take_new(alice);

  const auto bob_again = make_seat();
  lobbies.handle_reconnect(bob_again, reconnect("bob"));

  const auto notification = lobbies.take_new(alice);
  ASSERT_EQ(notification.size(), 1);
  EXPECT_EQ(serde::serialize(notification.front()), "HIVE OPPONENT BACK\n");
}

TEST(LobbyManagerTest, ExpiredDisconnectForfeitsWithoutReplyingToLeaver) {
  Lobbies lobbies;
  const auto alice = make_seat();
  const auto bob = make_seat();

  lobbies.handle_login(alice, login("alice"));
  lobbies.handle_login(bob, login("bob"));
  lobbies.handle_disconnect(bob, T0);
  lobbies.expire_disconnected(T0 + GRACE);

  const proto::Message forfeit{proto::GameOver{
    .winner = hive::Player::White,
    .reason = proto::EndReason::Disconnect,
  }};
  EXPECT_EQ(lobbies.take_new(alice).back(), forfeit);
  EXPECT_EQ(
    lobbies.take_new(bob).size(),
    1 // only the initial START; the leaver is not notified again
  );
}

TEST(LobbyManagerTest, ReconnectWithinGraceResumesColourAndBoard) {
  Lobbies lobbies;
  const auto alice = make_seat();
  const auto bob = make_seat();

  lobbies.handle_login(alice, login("alice"));
  lobbies.handle_login(bob, login("bob"));
  lobbies.handle_place(
    alice,
    proto::Place{.pos = {.p = 0, .q = 0}, .piece = hive::PieceKind::Queen}
  );
  lobbies.handle_disconnect(bob, T0);

  const auto bob_again = make_seat();
  lobbies.handle_reconnect(bob_again, reconnect("bob"));

  const auto &messages = lobbies.messages_for(bob_again);
  ASSERT_EQ(messages.size(), 1);
  const auto *resume = std::get_if<proto::Resume>(&messages.front());
  ASSERT_NE(resume, nullptr);
  EXPECT_EQ(resume->color, hive::Player::Black);
  EXPECT_EQ(resume->opponent, "alice");
  EXPECT_EQ(resume->current, hive::Player::Black);
  EXPECT_EQ(resume->result, hive::GameResult::Ongoing);
  EXPECT_EQ(resume->white_turns, 1);
  EXPECT_EQ(resume->black_turns, 0);
  ASSERT_EQ(resume->stacks.size(), 1);
  EXPECT_EQ(
    resume->stacks.front().pieces,
    (std::vector{
      hive::Piece{.kind = hive::PieceKind::Queen, .owner = hive::Player::White}
    })
  );
}

TEST(LobbyManagerTest, ReconnectedPlayerCanKeepPlaying) {
  Lobbies lobbies;
  const auto alice = make_seat();
  const auto bob = make_seat();

  lobbies.handle_login(alice, login("alice"));
  lobbies.handle_login(bob, login("bob"));
  lobbies.handle_place(
    alice,
    proto::Place{.pos = {.p = 0, .q = 0}, .piece = hive::PieceKind::Queen}
  );
  lobbies.handle_disconnect(bob, T0);

  const auto bob_again = make_seat();
  lobbies.handle_reconnect(bob_again, reconnect("bob"));
  lobbies.handle_place(
    bob_again,
    proto::Place{.pos = {.p = 1, .q = 0}, .piece = hive::PieceKind::Queen}
  );

  EXPECT_EQ(lobbies.take_new(bob_again).back(), ack());
  EXPECT_EQ(
    lobbies.take_new(alice).back(),
    (proto::Message{
      proto::Place{.pos = {1, 0}, .piece = hive::PieceKind::Queen}
    })
  );
}

TEST(LobbyManagerTest, ReconnectAfterGraceExpiredIsRejected) {
  Lobbies lobbies;
  const auto alice = make_seat();
  const auto bob = make_seat();

  lobbies.handle_login(alice, login("alice"));
  lobbies.handle_login(bob, login("bob"));
  lobbies.handle_disconnect(bob, T0);
  lobbies.expire_disconnected(T0 + GRACE);

  const auto bob_again = make_seat();
  lobbies.handle_reconnect(bob_again, reconnect("bob"));

  EXPECT_EQ(
    lobbies.messages_for(bob_again),
    std::vector{rejection(proto::RejectCode::BadState)}
  );
}

TEST(LobbyManagerTest, ReconnectToWrongLobbyIsRejected) {
  Lobbies lobbies;
  const auto alice = make_seat();
  const auto bob = make_seat();

  lobbies.handle_login(alice, login("alice"));
  lobbies.handle_login(bob, login("bob"));
  lobbies.handle_disconnect(bob, T0);

  const auto bob_again = make_seat();
  lobbies.handle_reconnect(bob_again, reconnect("bob", "elsewhere"));

  EXPECT_EQ(
    lobbies.messages_for(bob_again),
    std::vector{rejection(proto::RejectCode::BadState)}
  );
}

TEST(LobbyManagerTest, ReconnectTakesOverLiveConnection) {
  Lobbies lobbies;
  const auto alice = make_seat();
  const auto bob = make_seat();

  lobbies.handle_login(alice, login("alice"));
  lobbies.handle_login(bob, login("bob"));

  const auto bob_again = make_seat();
  lobbies.handle_reconnect(bob_again, reconnect("bob"));

  EXPECT_TRUE(bob->is_closed());
  EXPECT_EQ(
    lobbies.take_new(bob).size(),
    1 // only the initial START
  );
  ASSERT_EQ(lobbies.take_new(bob_again).size(), 1);
  EXPECT_TRUE(
    std::holds_alternative<proto::Resume>(
      lobbies.messages_for(bob_again).front()
    )
  );

  // The stale connection's cleanup must not detach the new connection.
  lobbies.handle_disconnect(bob, T0);
  lobbies.handle_place(
    alice,
    proto::Place{.pos = {.p = 0, .q = 0}, .piece = hive::PieceKind::Queen}
  );
  lobbies.handle_place(
    bob_again,
    proto::Place{.pos = {.p = 1, .q = 0}, .piece = hive::PieceKind::Queen}
  );
  EXPECT_EQ(lobbies.take_new(bob_again).back(), ack());
}

TEST(LobbyManagerTest, JoiningDetachedHostStartsGameForGuest) {
  Lobbies lobbies;
  const auto alice = make_seat();
  const auto bob = make_seat();

  lobbies.handle_login(alice, login("alice"));
  lobbies.handle_disconnect(alice, T0);
  lobbies.handle_login(bob, login("bob"));

  EXPECT_EQ(
    lobbies.messages_for(bob), std::vector{start(hive::Player::Black, "alice")}
  );

  const auto alice_again = make_seat();
  lobbies.handle_reconnect(alice_again, reconnect("alice"));
  const auto &messages = lobbies.messages_for(alice_again);
  ASSERT_EQ(messages.size(), 1);
  const auto *resume = std::get_if<proto::Resume>(&messages.front());
  ASSERT_NE(resume, nullptr);
  EXPECT_EQ(resume->color, hive::Player::White);
  EXPECT_EQ(resume->opponent, "bob");
}

TEST(LobbyManagerTest, ExpiringBothDisconnectedPlayersClosesLobby) {
  Lobbies lobbies;
  const auto alice = make_seat();
  const auto bob = make_seat();

  lobbies.handle_login(alice, login("alice"));
  lobbies.handle_login(bob, login("bob"));
  lobbies.handle_disconnect(alice, T0);
  lobbies.handle_disconnect(bob, T0);
  lobbies.expire_disconnected(T0 + GRACE);

  const auto carol = make_seat();
  lobbies.handle_login(carol, login("carol"));

  EXPECT_EQ(lobbies.messages_for(carol), std::vector{waiting()});
}

TEST(LobbyManagerTest, ExpiredWaitingSessionFreesLobby) {
  Lobbies lobbies;
  const auto alice = make_seat();
  const auto bob = make_seat();

  lobbies.handle_login(alice, login("alice"));
  lobbies.handle_disconnect(alice, T0);
  lobbies.expire_disconnected(T0 + GRACE);

  lobbies.handle_login(bob, login("bob"));

  EXPECT_EQ(lobbies.messages_for(bob), std::vector{waiting()});
}

TEST(LobbyManagerTest, RejectedLoginDoesNotReserveNickOrConnection) {
  Lobbies lobbies;
  constexpr std::size_t LOBBY_CAP = 100;
  lobbies.set_lobby_count_limit(LOBBY_CAP);
  std::vector<SeatPtr> seats;
  seats.reserve(LOBBY_CAP);

  for (std::size_t i = 0; i < LOBBY_CAP; ++i) {
    auto seat = make_seat();
    const auto suffix = std::to_string(i);
    lobbies.handle_login(seat, login("user" + suffix, "lobby" + suffix));
    seats.push_back(std::move(seat));
  }

  const auto overflow = make_seat();
  lobbies.handle_login(overflow, login("overflow", "overflow"));

  EXPECT_EQ(
    lobbies.messages_for(overflow),
    std::vector{rejection(proto::RejectCode::BadState)}
  );

  // Freeing a slot must also free the rejected nick, which was never
  // registered in the first place.
  lobbies.handle_leave(seats.front());

  const auto retry = make_seat();
  lobbies.handle_login(retry, login("overflow", "overflow"));

  EXPECT_EQ(lobbies.messages_for(retry), std::vector{waiting()});
}

TEST(LobbyManagerTest, PlayerLimitRejectsLoginBeyondConfiguredTotal) {
  Lobbies lobbies;
  lobbies.set_player_count_limit(2);
  const auto alice = make_seat();
  const auto bob = make_seat();
  const auto carol = make_seat();

  lobbies.handle_login(alice, login("alice", "alpha"));
  lobbies.handle_login(bob, login("bob", "beta"));
  lobbies.handle_login(carol, login("carol", "gamma"));

  EXPECT_EQ(
    lobbies.messages_for(carol),
    std::vector{rejection(proto::RejectCode::BadState)}
  );
}

TEST(LobbyManagerTest, PlayerLimitAppliesToJoiningExistingLobby) {
  Lobbies lobbies;
  lobbies.set_player_count_limit(1);
  const auto alice = make_seat();
  const auto bob = make_seat();

  lobbies.handle_login(alice, login("alice"));
  lobbies.handle_login(bob, login("bob"));

  EXPECT_EQ(
    lobbies.messages_for(bob),
    std::vector{rejection(proto::RejectCode::BadState)}
  );
}

TEST(LobbyManagerTest, LeavingFreesPlayerSlotUnderLimit) {
  Lobbies lobbies;
  lobbies.set_player_count_limit(1);
  const auto alice = make_seat();
  const auto bob = make_seat();

  lobbies.handle_login(alice, login("alice"));
  lobbies.handle_leave(alice);
  lobbies.handle_login(bob, login("bob"));

  EXPECT_EQ(lobbies.messages_for(bob), std::vector{waiting()});
}

TEST(LobbyManagerTest, LobbyLimitRejectsNewLobby) {
  Lobbies lobbies;
  lobbies.set_lobby_count_limit(1);
  const auto alice = make_seat();
  const auto bob = make_seat();

  lobbies.handle_login(alice, login("alice", "alpha"));
  lobbies.handle_login(bob, login("bob", "beta"));

  EXPECT_EQ(
    lobbies.messages_for(bob),
    std::vector{rejection(proto::RejectCode::BadState)}
  );
}

TEST(LobbyManagerTest, ListWithoutLobbiesReturnsEmptyListing) {
  Lobbies lobbies;
  const auto alice = make_seat();

  lobbies.handle_list(alice);

  EXPECT_EQ(lobbies.messages_for(alice), std::vector{listing({})});
}

TEST(LobbyManagerTest, ListShowsWaitingLobbiesWithOccupants) {
  Lobbies lobbies;
  const auto alice = make_seat();
  const auto bob = make_seat();
  const auto lister = make_seat();

  lobbies.handle_login(alice, login("alice", "alpha"));
  lobbies.handle_login(bob, login("bob", "beta"));
  lobbies.handle_list(lister);

  EXPECT_EQ(
    lobbies.messages_for(lister),
    std::vector{listing({
      {.name = "alpha", .occupants = 1},
      {.name = "beta", .occupants = 1},
    })}
  );
}

TEST(LobbyManagerTest, ListIncludesStartedLobbiesSoPlayersCanQueue) {
  Lobbies lobbies;
  const auto alice = make_seat();
  const auto bob = make_seat();
  const auto carol = make_seat();
  const auto lister = make_seat();

  lobbies.handle_login(alice, login("alice", "played"));
  lobbies.handle_login(bob, login("bob", "played"));
  lobbies.handle_login(carol, login("carol", "waiting"));
  lobbies.handle_list(lister);

  EXPECT_EQ(
    lobbies.messages_for(lister),
    std::vector{listing({
      {.name = "played", .occupants = 2},
      {.name = "waiting", .occupants = 1},
    })}
  );
}

// List counts are variable-width, so listings with more than 99 entries must
// not be truncated.
TEST(LobbyManagerTest, ListIncludesMoreThanNinetyNineLobbies) {
  Lobbies lobbies;
  const auto lister = make_seat();

  constexpr std::size_t LOBBY_COUNT = 101;
  for (std::size_t i = 0; i < LOBBY_COUNT; ++i) {
    const auto name = std::to_string(i);
    lobbies.handle_login(make_seat(), login("u" + name, "l" + name));
  }
  lobbies.handle_list(lister);

  const auto &messages = lobbies.messages_for(lister);
  ASSERT_EQ(messages.size(), 1);
  const auto *list = std::get_if<proto::LobbyList>(&messages.front());
  ASSERT_NE(list, nullptr);
  EXPECT_EQ(list->entries.size(), LOBBY_COUNT);
}

TEST(LobbyManagerTest, DuplicateLoginIsRejected) {
  Lobbies lobbies;
  const auto alice = make_seat();

  lobbies.handle_login(alice, login("alice"));
  lobbies.handle_login(alice, login("alice"));

  EXPECT_EQ(
    lobbies.messages_for(alice),
    (std::vector{waiting(), rejection(proto::RejectCode::BadState)})
  );
}

namespace {

proto::Message place_message(hive::TilePointer pos, hive::PieceKind piece) {
  return proto::Place{.pos = pos, .piece = piece};
}

proto::Message game_over(hive::Player winner, proto::EndReason reason) {
  return proto::GameOver{.winner = winner, .reason = reason};
}

proto::Message rematch_wait() {
  return proto::LobbyStatus{
    .state = proto::LobbyState::RematchWait,
    .position = std::nullopt,
  };
}

struct Table {
  Lobbies lobbies;
  SeatPtr white = make_seat();
  SeatPtr black = make_seat();

  explicit Table(
    server::LobbyManager::GameFactory factory = [] { return hive::Game{}; }
  )
      : lobbies(std::move(factory)) {
    lobbies.handle_login(white, login("alice"));
    lobbies.handle_login(black, login("bob"));
  }
};

using test_support::surround_ready_game;
using test_support::white_stuck_game;

void surround_black_queen(Table &table) {
  table.lobbies.handle_move(
    table.white,
    proto::Move{
      .from = {.p = 2, .q = -1},
      .to = {.p = 1, .q = -1},
      .piece = hive::PieceKind::Beetle,
    }
  );
}

} // namespace

TEST(LobbyPlayTest, AcceptedPlacementIsAckedToSenderAndEchoedToOpponent) {
  Table table;
  const auto queen = place_message({.p = 0, .q = 0}, hive::PieceKind::Queen);

  table.lobbies.handle_place(table.white, std::get<proto::Place>(queen));

  EXPECT_EQ(table.lobbies.take_new(table.white).back(), ack());
  EXPECT_EQ(table.lobbies.take_new(table.black).back(), queen);
}

TEST(LobbyPlayTest, PlayingOutOfTurnIsRejected) {
  Table table;

  table.lobbies.handle_place(
    table.black,
    proto::Place{.pos = {.p = 0, .q = 0}, .piece = hive::PieceKind::Queen}
  );

  EXPECT_EQ(
    table.lobbies.take_new(table.black).back(),
    rejection(proto::RejectCode::NotYourTurn)
  );
}

TEST(LobbyPlayTest, IllegalPlacementIsRejectedWithoutRelay) {
  Table table;

  table.lobbies.handle_place(
    table.white,
    proto::Place{.pos = {.p = 1, .q = 0}, .piece = hive::PieceKind::Queen}
  );

  EXPECT_EQ(
    table.lobbies.take_new(table.white).back(),
    rejection(proto::RejectCode::IllegalMove)
  );
  EXPECT_EQ(table.lobbies.take_new(table.black).size(), 1);
}

TEST(LobbyPlayTest, MovingFromEmptyTileIsIllegal) {
  Table table;

  table.lobbies.handle_move(
    table.white,
    proto::Move{
      .from = {.p = 0, .q = 0},
      .to = {.p = 1, .q = 0},
      .piece = hive::PieceKind::Ant
    }
  );

  EXPECT_EQ(
    table.lobbies.take_new(table.white).back(),
    rejection(proto::RejectCode::IllegalMove)
  );
}

TEST(LobbyPlayTest, PlayingBeforeGameStartsIsRejected) {
  Lobbies lobbies;
  const auto alice = make_seat();
  lobbies.handle_login(alice, login("alice"));

  lobbies.handle_place(
    alice,
    proto::Place{.pos = {.p = 0, .q = 0}, .piece = hive::PieceKind::Queen}
  );

  EXPECT_EQ(
    lobbies.take_new(alice).back(), rejection(proto::RejectCode::BadState)
  );
}

TEST(LobbyPlayTest, SurroundingQueenSendsGameOverAfterAckAndEcho) {
  Table table{surround_ready_game};

  surround_black_queen(table);

  const auto over = game_over(hive::Player::White, proto::EndReason::Surround);
  EXPECT_EQ(table.lobbies.take_new(table.white).back(), over);
  EXPECT_EQ(table.lobbies.take_new(table.black).back(), over);
}

TEST(LobbyPlayTest, LeavingFinishedGameMovesSurvivorToWaiting) {
  Table table{surround_ready_game};
  surround_black_queen(table);

  table.lobbies.handle_leave(table.white);

  EXPECT_EQ(table.lobbies.take_new(table.white).back(), ack());
  EXPECT_EQ(table.lobbies.take_new(table.black).back(), waiting());
}

TEST(LobbyPlayTest, FirstRematchVoteWaitsForOpponent) {
  Table table{surround_ready_game};
  surround_black_queen(table);
  (void)table.lobbies.take_new(table.black);

  table.lobbies.handle_rematch(table.white);

  EXPECT_EQ(table.lobbies.take_new(table.white).back(), rematch_wait());
  EXPECT_TRUE(table.lobbies.take_new(table.black).empty());
}

TEST(LobbyPlayTest, BothRematchVotesRestartTheGame) {
  bool first_game = true;
  Table table{[&first_game] {
    if (first_game) {
      first_game = false;
      return surround_ready_game();
    }
    return hive::Game{};
  }};
  surround_black_queen(table);

  table.lobbies.handle_rematch(table.white);
  table.lobbies.handle_rematch(table.black);

  EXPECT_EQ(
    table.lobbies.take_new(table.white).back(),
    start(hive::Player::White, "bob")
  );
  EXPECT_EQ(
    table.lobbies.take_new(table.black).back(),
    start(hive::Player::Black, "alice")
  );

  table.lobbies.handle_place(
    table.white,
    proto::Place{.pos = {.p = 0, .q = 0}, .piece = hive::PieceKind::Queen}
  );

  EXPECT_EQ(table.lobbies.take_new(table.white).back(), ack());
}

TEST(LobbyPlayTest, RematchBeforeGameOverIsRejected) {
  Table table;

  table.lobbies.handle_rematch(table.white);

  EXPECT_EQ(
    table.lobbies.take_new(table.white).back(),
    rejection(proto::RejectCode::BadState)
  );
}

TEST(LobbyPlayTest, RematchAfterLeavingIsRejected) {
  Table table{surround_ready_game};
  surround_black_queen(table);
  table.lobbies.handle_leave(table.white);

  table.lobbies.handle_rematch(table.white);

  EXPECT_EQ(
    table.lobbies.take_new(table.white).back(),
    rejection(proto::RejectCode::BadState)
  );
}

TEST(LobbyPlayTest, StuckPlayerPassesAfterOpponentMove) {
  Lobbies lobbies{[] { return white_stuck_game(); }};
  const auto white = make_seat();
  const auto black = make_seat();
  lobbies.handle_login(white, login("alice"));
  lobbies.handle_login(black, login("bob"));

  lobbies.handle_place(
    black, proto::Place{.pos = {.p = -1, .q = 0}, .piece = hive::PieceKind::Ant}
  );

  // White is stuck, so the server automatically passes back to Black.
  lobbies.handle_place(
    white, proto::Place{.pos = {.p = -2, .q = 0}, .piece = hive::PieceKind::Ant}
  );
  EXPECT_EQ(
    lobbies.take_new(white).back(), rejection(proto::RejectCode::NotYourTurn)
  );

  // Black's turn continued; the rejection is about the move, not the turn.
  lobbies.handle_place(
    black, proto::Place{.pos = {.p = -2, .q = 0}, .piece = hive::PieceKind::Ant}
  );
  EXPECT_NE(
    lobbies.take_new(black).back(), rejection(proto::RejectCode::NotYourTurn)
  );
}

TEST(LobbyPlayTest, PlayingAfterGameOverIsRejected) {
  Table table{surround_ready_game};
  surround_black_queen(table);

  table.lobbies.handle_place(
    table.white,
    proto::Place{.pos = {.p = -1, .q = 0}, .piece = hive::PieceKind::Ant}
  );

  EXPECT_EQ(
    table.lobbies.take_new(table.white).back(),
    rejection(proto::RejectCode::BadState)
  );
}

TEST(LobbyPlayTest, PlayingAfterLeavingIsRejected) {
  Table table;
  table.lobbies.handle_leave(table.black);

  table.lobbies.handle_place(
    table.white,
    proto::Place{.pos = {.p = 0, .q = 0}, .piece = hive::PieceKind::Queen}
  );

  EXPECT_EQ(
    table.lobbies.take_new(table.white).back(),
    rejection(proto::RejectCode::BadState)
  );
}

TEST(LobbyPlayTest, MovingWithWrongPieceKindIsIllegal) {
  Table table;
  table.lobbies.handle_place(
    table.white,
    proto::Place{.pos = {.p = 0, .q = 0}, .piece = hive::PieceKind::Queen}
  );
  table.lobbies.handle_place(
    table.black,
    proto::Place{.pos = {.p = 1, .q = 0}, .piece = hive::PieceKind::Queen}
  );

  table.lobbies.handle_move(
    table.white,
    proto::Move{
      .from = {.p = 0, .q = 0},
      .to = {.p = -1, .q = 0},
      .piece = hive::PieceKind::Ant
    }
  );

  EXPECT_EQ(
    table.lobbies.take_new(table.white).back(),
    rejection(proto::RejectCode::IllegalMove)
  );
}

TEST(LobbyPlayTest, MovingAnotherPlayersPieceIsIllegal) {
  Table table;
  table.lobbies.handle_place(
    table.white,
    proto::Place{.pos = {.p = 0, .q = 0}, .piece = hive::PieceKind::Queen}
  );
  table.lobbies.handle_place(
    table.black,
    proto::Place{.pos = {.p = 1, .q = 0}, .piece = hive::PieceKind::Queen}
  );

  table.lobbies.handle_move(
    table.white,
    proto::Move{
      .from = {.p = 1, .q = 0},
      .to = {.p = 2, .q = 0},
      .piece = hive::PieceKind::Queen
    }
  );

  EXPECT_EQ(
    table.lobbies.take_new(table.white).back(),
    rejection(proto::RejectCode::IllegalMove)
  );
}

TEST(LobbyPlayTest, SurvivorMustLeaveBeforeJoiningAnotherLobby) {
  Table table;
  table.lobbies.handle_leave(table.black);

  // The survivor stays in the finished lobby, so a fresh LOGIN is rejected.
  table.lobbies.handle_login(table.white, login("alice", "fresh"));
  EXPECT_EQ(
    table.lobbies.take_new(table.white).back(),
    rejection(proto::RejectCode::BadState)
  );

  table.lobbies.handle_leave(table.white);
  const auto carol = make_seat();
  table.lobbies.handle_login(table.white, login("alice", "fresh"));
  table.lobbies.handle_login(carol, login("carol", "fresh"));

  EXPECT_EQ(
    table.lobbies.take_new(table.white).back(),
    start(hive::Player::White, "carol")
  );
}

TEST(LobbyPlayTest, ManualForfeitEndsGameForBothAndKeepsLobby) {
  Table table;

  table.lobbies.handle_forfeit(table.white);

  const auto over = game_over(hive::Player::Black, proto::EndReason::Forfeit);
  EXPECT_EQ(table.lobbies.take_new(table.white).back(), over);
  EXPECT_EQ(table.lobbies.take_new(table.black).back(), over);

  table.lobbies.handle_rematch(table.white);
  EXPECT_EQ(table.lobbies.take_new(table.white).back(), rematch_wait());
  table.lobbies.handle_rematch(table.black);
  EXPECT_EQ(
    table.lobbies.take_new(table.white).back(),
    start(hive::Player::White, "bob")
  );
}

TEST(LobbyPlayTest, ForfeitOutsideActiveGameIsRejected) {
  Lobbies lobbies;
  const auto alice = make_seat();
  lobbies.handle_login(alice, login("alice"));

  lobbies.handle_forfeit(alice);

  EXPECT_EQ(
    lobbies.take_new(alice).back(), rejection(proto::RejectCode::BadState)
  );
}

TEST(LobbyPlayTest, SurvivorRematchAfterDisconnectMovesToWaiting) {
  Table table;
  table.lobbies.handle_leave(table.black);

  table.lobbies.handle_rematch(table.white);

  EXPECT_EQ(table.lobbies.take_new(table.white).back(), waiting());
}

TEST(LobbyPlayTest, ReopenedLobbyAcceptsNewOpponent) {
  Table table;
  table.lobbies.handle_leave(table.black);
  table.lobbies.handle_rematch(table.white);
  const auto carol = make_seat();

  table.lobbies.handle_login(carol, login("carol"));

  EXPECT_EQ(
    table.lobbies.take_new(table.white).back(),
    start(hive::Player::White, "carol")
  );
  EXPECT_EQ(
    table.lobbies.take_new(carol).back(), start(hive::Player::Black, "alice")
  );
}

TEST(LobbyPlayTest, BothPlayersCanLeaveFinishedGame) {
  Table table{surround_ready_game};
  surround_black_queen(table);

  table.lobbies.handle_leave(table.white);
  table.lobbies.handle_leave(table.black);

  EXPECT_EQ(table.lobbies.take_new(table.white).back(), ack());
  EXPECT_EQ(table.lobbies.take_new(table.black).back(), ack());
}

TEST(LobbyPlayTest, FinishedLobbyNameCanBeReusedAfterBothLeave) {
  Table table{surround_ready_game};
  surround_black_queen(table);
  table.lobbies.handle_leave(table.white);
  table.lobbies.handle_leave(table.black);
  const auto carol = make_seat();

  table.lobbies.handle_login(carol, login("carol"));

  EXPECT_EQ(table.lobbies.messages_for(carol), std::vector{waiting()});
}
