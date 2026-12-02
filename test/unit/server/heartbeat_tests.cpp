#include <chrono>
#include <gtest/gtest.h>
#include <memory>
#include <proto/message.hpp>
#include <server/heartbeat.hpp>
#include <string>

namespace {

// Identity only: the heartbeat reports pings instead of sending them.
class Seat : public server::Client {
public:
  [[nodiscard]] std::string name() const override { return "seat"; }

  void send(const proto::Message & /*message*/) override {}
};

using namespace std::chrono_literals;

using server::Heartbeat;

const Heartbeat::TimePoint T0{};

std::shared_ptr<Seat> make_seat() { return std::make_shared<Seat>(); }

} // namespace

TEST(HeartbeatTest, NoPingBeforeIdleLimit) {
  Heartbeat heartbeat;
  const auto alice = make_seat();
  heartbeat.connect(alice, T0);

  EXPECT_TRUE(heartbeat.due(T0 + Heartbeat::IDLE_LIMIT - 1ms).empty());
}

TEST(HeartbeatTest, IdleClientIsPingedOnce) {
  Heartbeat heartbeat;
  const auto alice = make_seat();
  heartbeat.connect(alice, T0);

  const auto pings = heartbeat.due(T0 + Heartbeat::IDLE_LIMIT);

  ASSERT_EQ(pings.size(), 1);
  EXPECT_EQ(pings.front().recipient, alice);
  EXPECT_EQ(pings.front().message, proto::Message{proto::Ping{}});
  EXPECT_TRUE(heartbeat.due(T0 + Heartbeat::IDLE_LIMIT * 2).empty());
}

TEST(HeartbeatTest, ReceivedMessageResetsIdlePeriod) {
  Heartbeat heartbeat;
  const auto alice = make_seat();
  heartbeat.connect(alice, T0);
  heartbeat.touch(*alice, T0 + 20s);

  EXPECT_TRUE(heartbeat.due(T0 + Heartbeat::IDLE_LIMIT).empty());
  EXPECT_EQ(heartbeat.due(T0 + 20s + Heartbeat::IDLE_LIMIT).size(), 1);
}

TEST(HeartbeatTest, MessageAfterPingStartsNewIdlePeriod) {
  Heartbeat heartbeat;
  const auto alice = make_seat();
  heartbeat.connect(alice, T0);
  heartbeat.due(T0 + Heartbeat::IDLE_LIMIT);
  heartbeat.touch(*alice, T0 + 35s);

  EXPECT_TRUE(heartbeat.due(T0 + 35s + Heartbeat::IDLE_LIMIT - 1ms).empty());
  EXPECT_EQ(heartbeat.due(T0 + 35s + Heartbeat::IDLE_LIMIT).size(), 1);
}

TEST(HeartbeatTest, DisconnectedClientIsNotPinged) {
  Heartbeat heartbeat;
  const auto alice = make_seat();
  heartbeat.connect(alice, T0);
  heartbeat.disconnect(*alice);

  EXPECT_TRUE(heartbeat.due(T0 + Heartbeat::IDLE_LIMIT * 2).empty());
}
