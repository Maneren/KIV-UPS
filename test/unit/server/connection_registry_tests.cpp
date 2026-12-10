#include <chrono>
#include <cstddef>
#include <generator>
#include <gtest/gtest.h>
#include <memory>
#include <net/error.hpp>
#include <proto/message.hpp>
#include <server/clock.hpp>
#include <server/connection.hpp>
#include <server/connection_registry.hpp>
#include <server/session.hpp>
#include <string>
#include <string_view>

namespace {

// Identity only: the registry never sends to clients.
class Seat : public server::Connection {
public:
  [[nodiscard]] std::string_view name() const override { return "seat"; }

  net::error::result<void> send(std::string_view /*frame*/) override {
    return {};
  }
  void close() override {}

  std::generator<server::IncomingFrame>
  frames(std::size_t /*max_size*/) override {
    co_return;
  }
};

using server::watchdog::ConnectionRegistry;

constexpr server::TimePoint T0{};

std::shared_ptr<Seat> make_seat() { return std::make_shared<Seat>(); }

} // namespace

TEST(ConnectionRegistryTest, OverdueAckMarksClientAfk) {
  ConnectionRegistry connections;
  const auto alice = make_seat();
  connections.expect(alice, T0);

  (void)connections.check_and_mark_afk(
    T0 + ConnectionRegistry::ACK_TIMEOUT + std::chrono::milliseconds(1)
  );

  EXPECT_TRUE(connections.is_afk(*alice));
}

TEST(ConnectionRegistryTest, AckWithinTimeoutIsNotAfk) {
  ConnectionRegistry connections;
  const auto alice = make_seat();
  connections.expect(alice, T0);

  (void)connections.check_and_mark_afk(
    T0 + ConnectionRegistry::ACK_TIMEOUT - std::chrono::milliseconds(1)
  );

  EXPECT_FALSE(connections.is_afk(*alice));
}

TEST(ConnectionRegistryTest, AckBeforeDeadlineKeepsClientOff) {
  ConnectionRegistry connections;
  const auto alice = make_seat();
  connections.expect(alice, T0);
  connections.acknowledge(*alice);

  (void)connections.check_and_mark_afk(
    T0 + ConnectionRegistry::ACK_TIMEOUT * 2
  );

  EXPECT_FALSE(connections.is_afk(*alice));
}

TEST(ConnectionRegistryTest, AcksAreMatchedInOrder) {
  ConnectionRegistry connections;
  const auto alice = make_seat();
  connections.expect(alice, T0);
  connections.expect(alice, T0 + ConnectionRegistry::ACK_TIMEOUT);
  connections.acknowledge(*alice);

  (void)connections.check_and_mark_afk(
    T0 + ConnectionRegistry::ACK_TIMEOUT + std::chrono::seconds(1)
  );
  EXPECT_FALSE(connections.is_afk(*alice));

  (void)connections.check_and_mark_afk(
    T0 + ConnectionRegistry::ACK_TIMEOUT + ConnectionRegistry::ACK_TIMEOUT +
    std::chrono::seconds(1)
  );
  EXPECT_TRUE(connections.is_afk(*alice));
}

TEST(ConnectionRegistryTest, AckFromAfkClientClearsAfk) {
  ConnectionRegistry connections;
  const auto alice = make_seat();
  connections.expect(alice, T0);
  (void)connections.check_and_mark_afk(
    T0 + ConnectionRegistry::ACK_TIMEOUT + std::chrono::milliseconds(1)
  );

  connections.acknowledge(*alice);

  EXPECT_FALSE(connections.is_afk(*alice));
}

TEST(ConnectionRegistryTest, UnsolicitedAckIsIgnored) {
  ConnectionRegistry connections;
  const auto alice = make_seat();

  connections.acknowledge(*alice);
  (void)connections.check_and_mark_afk(
    T0 + ConnectionRegistry::ACK_TIMEOUT * 2
  );

  EXPECT_FALSE(connections.is_afk(*alice));
}

TEST(ConnectionRegistryTest, OverdueClientsAreReportedOnce) {
  ConnectionRegistry connections;
  const auto alice = make_seat();
  connections.expect(alice, T0);

  const auto first = connections.check_and_mark_afk(
    T0 + ConnectionRegistry::ACK_TIMEOUT + std::chrono::milliseconds(1)
  );
  ASSERT_EQ(first.size(), 1);
  EXPECT_EQ(first.front(), alice);

  EXPECT_TRUE(connections
                .check_and_mark_afk(T0 + ConnectionRegistry::ACK_TIMEOUT * 2)
                .empty());
}

TEST(ConnectionRegistryTest, NoPingBeforeIdleLimit) {
  ConnectionRegistry connections;
  const auto alice = make_seat();
  connections.connect(alice, T0);

  EXPECT_TRUE(connections
                .due_pings(
                  T0 + ConnectionRegistry::IDLE_LIMIT -
                  std::chrono::milliseconds(1)
                )
                .empty());
}

TEST(ConnectionRegistryTest, IdleClientIsPingedOnce) {
  ConnectionRegistry connections;
  const auto alice = make_seat();
  connections.connect(alice, T0);

  const auto pings = connections.due_pings(T0 + ConnectionRegistry::IDLE_LIMIT);

  ASSERT_EQ(pings.size(), 1);
  EXPECT_EQ(pings.front().recipient, alice);
  EXPECT_EQ(pings.front().message, proto::Message{proto::Ping{}});
  EXPECT_TRUE(
    connections.due_pings(T0 + ConnectionRegistry::IDLE_LIMIT * 2).empty()
  );
}

TEST(ConnectionRegistryTest, ReceivedMessageResetsIdlePeriod) {
  ConnectionRegistry connections;
  const auto alice = make_seat();
  connections.connect(alice, T0);
  connections.touch(*alice, T0 + ConnectionRegistry::IDLE_LIMIT * 2);

  EXPECT_TRUE(
    connections.due_pings(T0 + ConnectionRegistry::IDLE_LIMIT).empty()
  );
  EXPECT_EQ(
    connections
      .due_pings(
        T0 + ConnectionRegistry::IDLE_LIMIT * 2 + ConnectionRegistry::IDLE_LIMIT
      )
      .size(),
    1
  );
}

TEST(ConnectionRegistryTest, RemovedClientIsNotPingedOrTracked) {
  ConnectionRegistry connections;
  const auto alice = make_seat();
  connections.connect(alice, T0);
  connections.expect(alice, T0);

  connections.remove(*alice);

  EXPECT_TRUE(
    connections.due_pings(T0 + ConnectionRegistry::IDLE_LIMIT * 2).empty()
  );
  EXPECT_FALSE(connections.is_afk(*alice));
  EXPECT_TRUE(connections.clients().empty());
}

TEST(ConnectionRegistryTest, BelowLimitDoesNotDisconnect) {
  ConnectionRegistry connections;
  const auto alice = make_seat();

  for (std::size_t i = 0; i < ConnectionRegistry::MAX_ERRORS; ++i) {
    EXPECT_FALSE(connections.record_error(alice, T0));
  }
}

TEST(ConnectionRegistryTest, GoingOverLimitDisconnects) {
  ConnectionRegistry connections;
  const auto alice = make_seat();

  for (std::size_t i = 0; i < ConnectionRegistry::MAX_ERRORS; ++i) {
    (void)connections.record_error(alice, T0);
  }

  EXPECT_TRUE(connections.record_error(alice, T0));
}

TEST(ConnectionRegistryTest, ErrorsOutsideWindowAreForgotten) {
  ConnectionRegistry connections;
  const auto alice = make_seat();

  for (std::size_t i = 0; i < ConnectionRegistry::MAX_ERRORS; ++i) {
    (void)connections.record_error(alice, T0);
  }

  EXPECT_FALSE(
    connections.record_error(alice, T0 + ConnectionRegistry::ERROR_WINDOW)
  );
}

TEST(ConnectionRegistryTest, WindowRollsPerError) {
  ConnectionRegistry connections;
  const auto alice = make_seat();

  for (std::size_t i = 0; i < ConnectionRegistry::MAX_ERRORS; ++i) {
    (void)connections.record_error(alice, T0 + i * std::chrono::seconds(1));
  }

  EXPECT_FALSE(
    connections.record_error(alice, T0 + ConnectionRegistry::ERROR_WINDOW)
  );
  EXPECT_TRUE(
    connections.record_error(alice, T0 + ConnectionRegistry::ERROR_WINDOW)
  );
}

TEST(ConnectionRegistryTest, ClientsAreTrackedIndependently) {
  ConnectionRegistry connections;
  const auto alice = make_seat();
  const auto bob = make_seat();

  for (std::size_t i = 0; i < ConnectionRegistry::MAX_ERRORS; ++i) {
    (void)connections.record_error(alice, T0);
  }

  EXPECT_FALSE(connections.record_error(bob, T0));
  EXPECT_TRUE(connections.record_error(alice, T0));
}

TEST(ConnectionRegistryTest, RemovedClientStartsFresh) {
  ConnectionRegistry connections;
  const auto alice = make_seat();

  for (std::size_t i = 0; i < ConnectionRegistry::MAX_ERRORS; ++i) {
    (void)connections.record_error(alice, T0);
  }

  connections.remove(*alice);

  EXPECT_FALSE(connections.record_error(alice, T0));
}

TEST(ConnectionRegistryTest, SessionCanBeAttachedAndDetached) {
  ConnectionRegistry connections;
  const auto alice = make_seat();
  const auto session = std::make_shared<server::Session>(server::Session{
    .nick = "alice",
    .lobby = "demo",
    .client = alice,
    .disconnected_since = {},
  });

  connections.attach_session(alice, session);
  EXPECT_EQ(connections.session_of(*alice), session);

  connections.detach_session(*alice);
  EXPECT_EQ(connections.session_of(*alice), nullptr);
}
