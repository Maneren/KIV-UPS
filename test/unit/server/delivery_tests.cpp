#include <chrono>
#include <gtest/gtest.h>
#include <hive/types.hpp>
#include <memory>
#include <proto/message.hpp>
#include <server/ack_tracker.hpp>
#include <server/client.hpp>
#include <server/clock.hpp>
#include <server/delivery.hpp>
#include <stdexcept>
#include <string>
#include <utility>
#include <variant>
#include <vector>

namespace {

class Seat : public server::Client {
public:
  explicit Seat(std::string name, bool fails = false)
      : name_(std::move(name)), fails_(fails) {}

  [[nodiscard]] std::string name() const override { return name_; }

  void send(const proto::Message &message) override {
    if (fails_) {
      throw std::runtime_error("write failed");
    }
    messages.push_back(message);
  }

  void close() override { closed = true; }

  std::vector<proto::Message> messages;
  bool closed = false;

private:
  std::string name_;
  bool fails_;
};

using server::deliver;
using server::requires_ack;
using server::watchdog::AckTracker;

} // namespace

TEST(DeliveryTest, RequiresAckClassifiesProtocolMessages) {
  EXPECT_TRUE(requires_ack(proto::Ping{}));
  EXPECT_TRUE(requires_ack(proto::Place{}));
  EXPECT_TRUE(requires_ack(proto::Move{}));
  EXPECT_TRUE(requires_ack(proto::Resume{}));
  EXPECT_TRUE(requires_ack(proto::GameOver{}));

  EXPECT_FALSE(requires_ack(proto::Ack{}));
  EXPECT_FALSE(requires_ack(proto::Reject{}));
  EXPECT_FALSE(requires_ack(proto::LobbyList{}));
}

TEST(DeliveryTest, FailingRecipientDoesNotAbortTheBatch) {
  AckTracker acks;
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
  AckTracker acks;
  const auto failing = std::make_shared<Seat>("failing", true);

  deliver(acks, {{.recipient = failing, .message = proto::Ping{}}});
  acks.check_and_mark_afk(
      server::Clock::now() + AckTracker::TIMEOUT + std::chrono::seconds(1)
  );

  EXPECT_FALSE(acks.is_afk(*failing));
}

TEST(DeliveryTest, MessagesWithoutAckRequirementAreNotTracked) {
  AckTracker acks;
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
  acks.check_and_mark_afk(
      server::Clock::now() + AckTracker::TIMEOUT + std::chrono::seconds(1)
  );

  EXPECT_FALSE(acks.is_afk(*healthy));
}
