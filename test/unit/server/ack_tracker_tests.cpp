#include <chrono>
#include <gtest/gtest.h>
#include <memory>
#include <proto/message.hpp>
#include <server/ack_tracker.hpp>
#include <string>

namespace {

// Identity only: the tracker never sends to clients.
class Seat : public server::Client {
public:
  [[nodiscard]] std::string name() const override { return "seat"; }

  void send(const proto::Message & /*message*/) override {}
};

using namespace std::chrono_literals;

using server::AckTracker;

const AckTracker::TimePoint T0{};

} // namespace

TEST(AckTrackerTest, OverdueAckMarksClientAfk) {
  AckTracker acks;
  const Seat alice{};
  acks.expect(alice, T0);

  acks.check_and_mark_afk(T0 + AckTracker::TIMEOUT + 1ms);

  EXPECT_TRUE(acks.is_afk(alice));
}

TEST(AckTrackerTest, AckWithinTimeoutIsNotAfk) {
  AckTracker acks;
  const Seat alice{};
  acks.expect(alice, T0);

  acks.check_and_mark_afk(T0 + AckTracker::TIMEOUT - 1ms);

  EXPECT_FALSE(acks.is_afk(alice));
}

TEST(AckTrackerTest, AckBeforeDeadlineKeepsClientOff) {
  AckTracker acks;
  const Seat alice{};
  acks.expect(alice, T0);
  acks.acknowledge(alice);

  acks.check_and_mark_afk(T0 + AckTracker::TIMEOUT * 2);

  EXPECT_FALSE(acks.is_afk(alice));
}

TEST(AckTrackerTest, AcksAreMatchedInOrder) {
  AckTracker acks;
  const Seat alice{};
  acks.expect(alice, T0);
  acks.expect(alice, T0 + 5s);
  acks.acknowledge(alice);

  acks.check_and_mark_afk(T0 + AckTracker::TIMEOUT + 1s);
  EXPECT_FALSE(acks.is_afk(alice));

  acks.check_and_mark_afk(T0 + 5s + AckTracker::TIMEOUT + 1s);
  EXPECT_TRUE(acks.is_afk(alice));
}

TEST(AckTrackerTest, AckFromAfkClientClearsAfk) {
  AckTracker acks;
  const Seat alice{};
  acks.expect(alice, T0);
  acks.check_and_mark_afk(T0 + AckTracker::TIMEOUT + 1ms);

  acks.acknowledge(alice);

  EXPECT_FALSE(acks.is_afk(alice));
}

TEST(AckTrackerTest, UnsolicitedAckIsIgnored) {
  AckTracker acks;
  const Seat alice{};

  acks.acknowledge(alice);
  acks.check_and_mark_afk(T0 + AckTracker::TIMEOUT * 2);

  EXPECT_FALSE(acks.is_afk(alice));
}

TEST(AckTrackerTest, ForgottenClientIsNoLongerTracked) {
  AckTracker acks;
  const Seat alice{};
  acks.expect(alice, T0);
  acks.check_and_mark_afk(T0 + AckTracker::TIMEOUT + 1ms);

  acks.forget(alice);

  EXPECT_FALSE(acks.is_afk(alice));
}
