#include <chrono>
#include <expected>
#include <gtest/gtest.h>
#include <hive/types.hpp>
#include <memory>
#include <net/error.hpp>
#include <proto/message.hpp>
#include <server/clock.hpp>
#include <server/connection.hpp>
#include <server/connection_registry.hpp>
#include <server/delivery.hpp>
#include <string>
#include <string_view>
#include <utility>
#include <utils/serde.hpp>
#include <variant>
#include <vector>

namespace {

class Seat : public server::Connection {
public:
  explicit Seat(std::string name, bool fails = false)
      : name_(std::move(name)), fails_(fails) {}

  [[nodiscard]] std::string_view name() const override { return name_; }

  net::error::result<void> send(std::string_view frame) override {
    if (fails_) {
      return std::unexpected(net::error::Os{});
    }
    auto message = serde::deserialize<proto::Message>(frame);
    if (!message) {
      return std::unexpected(net::error::Os{});
    }
    messages.push_back(std::move(*message));
    return {};
  }

  server::ReadResult read_frame(std::size_t /*max_size*/) override {
    return server::Closed{};
  }

  void close() override { closed = true; }

  std::vector<proto::Message> messages;
  bool closed = false;

private:
  std::string name_;
  bool fails_;
};

using server::deliver;
using server::watchdog::ConnectionRegistry;

} // namespace

TEST(DeliveryTest, FailingRecipientDoesNotAbortTheBatch) {
  ConnectionRegistry acks;
  const auto failing = std::make_shared<Seat>("failing", true);
  const auto healthy = std::make_shared<Seat>("healthy");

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
  ASSERT_EQ(healthy->messages.size(), 1);
  EXPECT_TRUE(std::holds_alternative<proto::Place>(healthy->messages.front()));
}

TEST(DeliveryTest, FailedRecipientIsDroppedFromAckTracking) {
  ConnectionRegistry acks;
  const auto failing = std::make_shared<Seat>("failing", true);

  deliver(acks, {{.recipient = failing, .message = proto::Ping{}}});
  (void)acks.check_and_mark_afk(
    server::Clock::now() + ConnectionRegistry::ACK_TIMEOUT +
    std::chrono::seconds(1)
  );

  EXPECT_FALSE(acks.is_afk(*failing));
}

TEST(DeliveryTest, MessagesWithoutAckRequirementAreNotTracked) {
  ConnectionRegistry acks;
  const auto healthy = std::make_shared<Seat>("healthy");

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
