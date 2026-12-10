#include "fake_connection.hpp"
#include <chrono>
#include <gtest/gtest.h>
#include <hive/types.hpp>
#include <memory>
#include <proto/message.hpp>
#include <server/clock.hpp>
#include <server/connection_registry.hpp>
#include <server/delivery.hpp>
#include <variant>
#include <vector>

namespace {

using server::deliver;
using server::watchdog::ConnectionRegistry;
using test_support::FakeConnectionPtr;
using test_support::make_connection;

} // namespace

TEST(DeliveryTest, FailingRecipientDoesNotAbortTheBatch) {
  ConnectionRegistry acks;
  const auto failing = make_connection("failing", true);
  const auto healthy = make_connection("healthy");

  deliver(
    acks,
    {
      {
        .recipient = failing,
        .message =
          proto::Place{
            .pos = {.p = 0, .q = 0},
            .piece = hive::PieceKind::Queen,
          },
      },
      {
        .recipient = healthy,
        .message = proto::Place{
          .pos = {.p = 1, .q = 0},
          .piece = hive::PieceKind::Queen,
        },
      },
    }
  );

  EXPECT_TRUE(failing->closed);
  const auto received = healthy->sent_messages();
  ASSERT_EQ(received.size(), 1);
  EXPECT_TRUE(std::holds_alternative<proto::Place>(received.front()));
}

TEST(DeliveryTest, FailedRecipientIsDroppedFromAckTracking) {
  ConnectionRegistry acks;
  const auto failing = make_connection("failing", true);

  deliver(acks, {{.recipient = failing, .message = proto::Ping{}}});
  (void)acks.check_and_mark_afk(
    server::Clock::now() + ConnectionRegistry::ACK_TIMEOUT +
    std::chrono::seconds(1)
  );

  EXPECT_FALSE(acks.is_afk(*failing));
}

TEST(DeliveryTest, AckRequiredMessagesAreTracked) {
  ConnectionRegistry acks;
  const auto healthy = make_connection();

  deliver(acks, {{.recipient = healthy, .message = proto::Ping{}}});

  EXPECT_FALSE(acks.is_afk(*healthy));
  const auto overdue = acks.check_and_mark_afk(
    server::Clock::now() + ConnectionRegistry::ACK_TIMEOUT +
    std::chrono::seconds(1)
  );
  ASSERT_EQ(overdue.size(), 1);
  EXPECT_EQ(overdue.front(), healthy);
  EXPECT_TRUE(acks.is_afk(*healthy));
}

TEST(DeliveryTest, AckClearsTracking) {
  ConnectionRegistry acks;
  const auto healthy = make_connection();

  deliver(acks, {{.recipient = healthy, .message = proto::Ping{}}});
  acks.acknowledge(*healthy);
  (void)acks.check_and_mark_afk(
    server::Clock::now() + ConnectionRegistry::ACK_TIMEOUT +
    std::chrono::seconds(1)
  );

  EXPECT_FALSE(acks.is_afk(*healthy));
}

TEST(DeliveryTest, MessagesWithoutAckRequirementAreNotTracked) {
  ConnectionRegistry acks;
  const auto healthy = make_connection();

  deliver(
    acks,
    {
      {
        .recipient = healthy,
        .message = proto::Reject{.code = proto::RejectCode::BadSyntax},
      },
    }
  );
  (void)acks.check_and_mark_afk(
    server::Clock::now() + ConnectionRegistry::ACK_TIMEOUT +
    std::chrono::seconds(1)
  );

  EXPECT_FALSE(acks.is_afk(*healthy));
}
